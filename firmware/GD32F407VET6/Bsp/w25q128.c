#include "w25q128.h"

#include <string.h>
#include "gd32f4xx.h"
#include "spi0.h"
#include "systick.h"
#include "audio_store.h"

#define W25_PAGE_SIZE 256U // 页编程边界，单位：字节
#ifdef __clang__
#define W25_IMPORT_SIZE __attribute__((minsize))
#else
#define W25_IMPORT_SIZE
#endif
static W25Diagnostic diagnostic; // Flash最近操作及保护状态，无量纲

/**
 * @brief  有限轮询完成一次SPI字节收发
 * @param  tx 发送字节，无量纲
 * @param  rx 接收字节输出指针，不能为空
 * @retval 0 成功；1 外设标志等待超时
 */
static uint8_t transferByte(uint8_t tx, uint8_t *rx)
{
    uint32_t timeout = 100000U; // 外设标志轮询上限，单位：轮询次数

    while (spi_i2s_flag_get(SPI0, SPI_FLAG_TBE) == RESET) {
        if (--timeout == 0U) { return 1U; }
    }
    spi_i2s_data_transmit(SPI0, tx);
    timeout = 100000U;
    while (spi_i2s_flag_get(SPI0, SPI_FLAG_RBNE) == RESET) {
        if (--timeout == 0U) { return 1U; }
    }
    *rx = (uint8_t)spi_i2s_data_receive(SPI0);
    timeout = 100000U;
    while (spi_i2s_flag_get(SPI0, SPI_FLAG_TRANS) != RESET) {
        if (--timeout == 0U) { return 1U; }
    }
    return 0U;
}

/**
 * @brief  控制Flash片选，选中前释放其他设备并发送总线空闲时钟
 * @param  active 0释放Flash；1选中Flash，无量纲
 * @retval None
 */
static void selectFlash(uint8_t active)
{
    uint8_t unused; // 所有片选为高时接收的总线释放字节，无量纲

    gpio_bit_set(GPIOE, GPIO_PIN_8);
    gpio_bit_set(GPIOC, GPIO_PIN_3);
    gpio_bit_reset(GPIOC, GPIO_PIN_4);
    if (active != 0U) {
        gpio_bit_set(GPIOB, GPIO_PIN_0);
        (void)transferByte(0xFFU, &unused); // 让TF在CS为高时完成MISO释放
        gpio_bit_reset(GPIOB, GPIO_PIN_0);
    } else {
        gpio_bit_set(GPIOB, GPIO_PIN_0);
    }
}

/**
 * @brief  每次跨设备访问恢复Flash的SPI模式0和时钟，保持全部片选为高
 * @param  无
 * @retval 0 配置完成；1 上次传输持续忙，未修改SPI配置
 */
static uint8_t acquireBus(void)
{
    uint32_t timeout = 100000U; // 等待前一设备最后一个时钟完成，单位：轮询次数

    selectFlash(0U);
    while (spi_i2s_flag_get(SPI0, SPI_FLAG_TRANS) != RESET) {
        if (--timeout == 0U) { return 1U; }
    }
    SPI0_SetClock(SPI_PSC_16);
    return 0U;
}

/**
 * @brief  重新读取现场JEDEC ID，确认TF操作后仍在访问同一Flash
 * @param  无
 * @retval 0 ID与初始化时一致；1 SPI失败或ID不一致
 */
static uint8_t probeIdentity(void)
{
    uint8_t id[3]; // 现场JEDEC字节，无量纲
    uint8_t unused; // 指令阶段接收字节，无量纲
    uint8_t i; // ID字节下标，数组下标

    diagnostic.liveJedec = 0U;
    selectFlash(1U);
    if (transferByte(0x9FU, &unused) != 0U) { selectFlash(0U); return 1U; }
    for (i = 0U; i < sizeof(id); ++i) {
        if (transferByte(0xFFU, &id[i]) != 0U) { selectFlash(0U); return 1U; }
        diagnostic.liveJedec = (diagnostic.liveJedec << 8U) | id[i];
    }
    selectFlash(0U);
    return (diagnostic.liveJedec == diagnostic.jedec) ? 0U : 1U;
}

/**
 * @brief  发出带24位地址的指令，保持片选供调用方传输数据
 * @param  command 指令字节，有效值：0x03读取、0x02页编程、0x20擦除、0x3D读锁、0x39解锁
 * @param  address 24位Flash地址，单位：字节
 * @retval 0 成功；1 总线错误
 */
static uint8_t sendAddress(uint8_t command, uint32_t address)
{
    uint8_t unused; // 丢弃的全双工接收字节，无量纲

    selectFlash(1U);
    if ((transferByte(command, &unused) != 0U) ||
        (transferByte((uint8_t)(address >> 16U), &unused) != 0U) ||
        (transferByte((uint8_t)(address >> 8U), &unused) != 0U) ||
        (transferByte((uint8_t)address, &unused) != 0U)) {
        selectFlash(0U);
        return 1U;
    }
    return 0U;
}

/**
 * @brief  读取一个Flash寄存器
 * @param  command 0x05读取SR1、0x35读取SR2、0x15读取SR3，无量纲
 * @param  status 输出状态字节，不能为空
 * @retval 0 成功；1 总线错误
 */
static uint8_t readRegister(uint8_t command, uint8_t *status)
{
    uint8_t unused; // 指令阶段的接收字节，无量纲
    uint8_t result; // SPI收发结果，无量纲

    selectFlash(1U);
    result = transferByte(command, &unused);
    if (result == 0U) { result = transferByte(0xFFU, status); }
    selectFlash(0U);
    return result;
}

/**
 * @brief  等待Flash内部擦写完成，保持CPU中断响应
 * @param  timeoutMs 等待上限，范围：1~UINT32_MAX，单位：ms
 * @retval 0 空闲；1 总线错误或超时
 */
static uint8_t waitReady(uint32_t timeoutMs)
{
    uint8_t status; // Flash忙位所在状态字节，无量纲
    uint8_t sr2; // 辅助确认全FF响应的状态寄存器2，位掩码
    uint8_t sr3; // 辅助确认全FF响应的状态寄存器3，位掩码

    while (timeoutMs-- != 0U) {
        audioStoreService();
        if (readRegister(0x05U, &status) != 0U) { return 1U; }
        if (status == 0xFFU) {
            if ((readRegister(0x35U, &sr2) != 0U) || (readRegister(0x15U, &sr3) != 0U)) { return 1U; }
            if ((sr2 == 0xFFU) && (sr3 == 0xFFU)) { diagnostic.error = 8U; return 1U; }
        }
        if ((status & 1U) == 0U) { return 0U; }
        delay_1ms(1U);
    }
    return 1U;
}

/**
 * @brief  设置并确认写使能锁存位，不修改芯片保护配置
 * @param  无
 * @retval 0 已使能；1 总线或写使能错误
 */
static uint8_t writeEnable(void)
{
    uint8_t status; // Flash写使能状态，无量纲
    uint8_t result; // 指令发送结果，无量纲

    selectFlash(1U);
    result = transferByte(0x06U, &status);
    selectFlash(0U);
    if ((result != 0U) || (readRegister(0x05U, &status) != 0U)) { return 1U; }
    return ((status & 3U) == 2U) ? 0U : 1U;
}

/**
 * @brief  记录错误并读取SR1至SR3，保留首次失败的操作地址
 * @param  error 1总线、2写使能、3忙超时、4擦除校验、5编程校验、6保护解除、7参数、8响应异常，无量纲
 * @retval 1 操作失败
 */
static uint8_t failOperation(uint8_t error)
{
    if (diagnostic.error != 8U) { diagnostic.error = error; }
    diagnostic.statusValid = 0U;
    if ((readRegister(0x05U, &diagnostic.sr[0]) == 0U) &&
        (readRegister(0x35U, &diagnostic.sr[1]) == 0U) &&
        (readRegister(0x15U, &diagnostic.sr[2]) == 0U)) {
        diagnostic.statusValid = ((diagnostic.sr[0] == 0xFFU) &&
            (diagnostic.sr[1] == 0xFFU) && (diagnostic.sr[2] == 0xFFU)) ? 0U : 1U;
    }
    return 1U;
}

/**
 * @brief  临时修改一个保护寄存器并读回确认，不烧写非易失状态位
 * @param  command 0x01写SR1或0x31写SR2，无量纲
 * @param  value 保留其他寄存器位后的目标值，位掩码
 * @retval 0 修改成功；1 总线或读回错误
 */
static uint8_t writeVolatileStatus(uint8_t command, uint8_t value)
{
    uint8_t unused; // 指令阶段接收字节，无量纲
    uint8_t actual; // 状态寄存器读回值，位掩码
    uint8_t result; // SPI收发结果，无量纲

    selectFlash(1U);
    result = transferByte(0x50U, &unused);
    selectFlash(0U);
    if (result != 0U) { return 1U; }
    selectFlash(1U);
    result = transferByte(command, &unused);
    if (result == 0U) { result = transferByte(value, &unused); }
    selectFlash(0U);
    delay_1ms(1U);
    if ((result != 0U) || (readRegister(command == 0x01U ? 0x05U : 0x35U, &actual) != 0U)) { return 1U; }
    return ((actual & (command == 0x01U ? 0xFCU : 0xFFU)) ==
            (value & (command == 0x01U ? 0xFCU : 0xFFU))) ? 0U : 1U;
}

/**
 * @brief  检查写保护，按实际状态临时清除BP/CMP或解锁目标区块
 * @param  address 已通过范围检查的音频目标地址，单位：字节
 * @retval 0 可继续擦写；1 保护状态读取或解除失败
 * @note  仅对已确认的EF4018芯片执行自动保护调整，其他型号保留原配置。
 */
static uint8_t prepareWrite(uint32_t address)
{
    uint8_t sr1; // BP保护位所在寄存器，位掩码
    uint8_t sr2; // CMP保护反相位所在寄存器，位掩码
    uint8_t sr3; // WPS独立区块锁选择位所在寄存器，位掩码
    uint8_t lock; // 目标区块锁状态，位掩码

    if ((readRegister(0x05U, &sr1) != 0U) ||
        (readRegister(0x35U, &sr2) != 0U) || (readRegister(0x15U, &sr3) != 0U)) { return 1U; }
    if (diagnostic.jedec != 0xEF4018UL) { return 0U; }
    if ((sr3 & 0x04U) != 0U) {
        if (sendAddress(0x3DU, address) != 0U) { return 1U; }
        if (transferByte(0xFFU, &lock) != 0U) { selectFlash(0U); return 1U; }
        selectFlash(0U);
        if ((lock & 1U) == 0U) { return 0U; }
        if ((writeEnable() != 0U) || (sendAddress(0x39U, address) != 0U)) { return 1U; }
        selectFlash(0U);
        if ((waitReady(20U) != 0U) || (sendAddress(0x3DU, address) != 0U)) { return 1U; }
        if (transferByte(0xFFU, &lock) != 0U) { selectFlash(0U); return 1U; }
        selectFlash(0U);
        if ((lock & 1U) != 0U) { return 1U; }
        diagnostic.protectionChanged = 1U;
    } else {
        if ((sr1 & 0x1CU) != 0U) {
            if (writeVolatileStatus(0x01U, (uint8_t)(sr1 & ~0x1CU)) != 0U) { return 1U; }
            diagnostic.protectionChanged = 1U;
        }
        if ((sr2 & 0x40U) != 0U) {
            if (writeVolatileStatus(0x31U, (uint8_t)(sr2 & ~0x40U)) != 0U) { return 1U; }
            diagnostic.protectionChanged = 1U;
        }
    }
    return 0U;
}

/**
 * @brief  初始化共享SPI0及PB0片选，检查华邦128Mbit芯片
 * @param  无
 * @retval 0 成功；1 总线、芯片ID或忙状态错误
 */
uint8_t w25Init(void)
{
    uint8_t id[3]; // JEDEC厂商、类型和容量字节，无量纲
    uint8_t unused; // 指令阶段的接收字节，无量纲
    uint8_t i; // JEDEC字节下标，数组下标

    memset(&diagnostic, 0, sizeof(diagnostic));
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOE);
    gpio_bit_set(GPIOB, GPIO_PIN_0);
    gpio_bit_set(GPIOC, GPIO_PIN_3);
    gpio_bit_reset(GPIOC, GPIO_PIN_4);
    gpio_bit_set(GPIOE, GPIO_PIN_8);
    gpio_mode_set(GPIOB, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, GPIO_PIN_0);
    gpio_mode_set(GPIOC, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, GPIO_PIN_3 | GPIO_PIN_4);
    gpio_mode_set(GPIOE, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, GPIO_PIN_8);
    gpio_output_options_set(GPIOB, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_0);
    gpio_output_options_set(GPIOC, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_3 | GPIO_PIN_4);
    gpio_output_options_set(GPIOE, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_8);
    SPI0_Init();
    SPI0_SetClock(SPI_PSC_16);
    selectFlash(1U);
    if (transferByte(0xABU, &unused) != 0U) { selectFlash(0U); return 1U; }
    selectFlash(0U);
    delay_1ms(1U);
    if (waitReady(1000U) != 0U) { return 1U; }
    selectFlash(1U);
    if (transferByte(0x9FU, &unused) != 0U) { selectFlash(0U); return 1U; }
    for (i = 0U; i < 3U; ++i) {
        if (transferByte(0xFFU, &id[i]) != 0U) { selectFlash(0U); return 1U; }
    }
    selectFlash(0U);
    diagnostic.jedec = ((uint32_t)id[0] << 16U) | ((uint32_t)id[1] << 8U) | id[2];
    return ((id[0] == 0xEFU) && (id[2] == 0x18U) &&
            ((id[1] == 0x40U) || (id[1] == 0x60U) || (id[1] == 0x70U))) ? 0U : 1U;
}

/**
 * @brief  从Flash读取指定范围，不关闭音频中断
 * @param  address 起始地址，单位：字节；范围须在W25_CAPACITY内
 * @param  buffer 输出缓冲区，length非0时不能为空
 * @param  length 读取长度，单位：字节；0立即成功
 * @retval 0 成功；1 参数或总线错误
 */
uint8_t w25Read(uint32_t address, void *buffer, uint32_t length)
{
    uint8_t *bytes = buffer; // 接收缓冲区游标，单位：字节

    if ((address > W25_CAPACITY) || (length > W25_CAPACITY - address) ||
        ((length != 0U) && (buffer == 0))) { return 1U; }
    if (length == 0U) { return 0U; }
    if (acquireBus() != 0U) { return 1U; }
    if (sendAddress(0x03U, address) != 0U) { return 1U; }
    while (length-- != 0U) {
        if (transferByte(0xFFU, bytes++) != 0U) { selectFlash(0U); return 1U; }
    }
    selectFlash(0U);
    return 0U;
}

/**
 * @brief  擦除一个4KiB扇区并等待完成，仅用于停止播放后的导入
 * @param  address 起始地址，须按W25_SECTOR_SIZE对齐并在Flash范围内，单位：字节
 * @retval 0 完成；1 地址、总线、写使能、保护、超时或读回错误，详情见w25Diagnostic
 */
W25_IMPORT_SIZE uint8_t w25Erase(uint32_t address)
{
    uint8_t verify[W25_PAGE_SIZE]; // 擦除读回缓冲，单位：字节
    uint32_t offset; // 扇区内校验偏移，单位：字节
    uint32_t i; // 校验缓冲下标，数组下标

    diagnostic.operation = 1U;
    diagnostic.address = address;
    diagnostic.error = 0U;
    if ((address >= W25_CAPACITY) || ((address % W25_SECTOR_SIZE) != 0U)) { return failOperation(7U); }
    if (acquireBus() != 0U) { return failOperation(1U); }
    if (probeIdentity() != 0U) { return failOperation(8U); }
    if (waitReady(1000U) != 0U) { return failOperation(3U); }
    if (prepareWrite(address) != 0U) { return failOperation(6U); }
    if (writeEnable() != 0U) { return failOperation(2U); }
    if (sendAddress(0x20U, address) != 0U) { return failOperation(1U); }
    selectFlash(0U);
    if (waitReady(1000U) != 0U) { return failOperation(3U); }
    for (offset = 0U; offset < W25_SECTOR_SIZE; offset += sizeof(verify)) {
        if (w25Read(address + offset, verify, sizeof(verify)) != 0U) { return failOperation(1U); }
        for (i = 0U; i < sizeof(verify); ++i) {
            if (verify[i] != 0xFFU) {
                diagnostic.address = address + offset + i;
                diagnostic.expected = 0xFFU;
                diagnostic.actual = verify[i];
                return failOperation(4U);
            }
        }
    }
    return 0U;
}

/**
 * @brief  自动分割页边界写入数据并逐页读回比较
 * @param  address 起始地址，目标须已擦除，单位：字节
 * @param  buffer 输入缓冲区，length非0时不能为空
 * @param  length 写入长度，范围须在Flash内，单位：字节；0立即成功
 * @retval 0 写入并校验成功；1 参数、总线、保护、超时或校验错误，详情见w25Diagnostic
 */
W25_IMPORT_SIZE uint8_t w25Write(uint32_t address, const void *buffer, uint32_t length)
{
    const uint8_t *bytes = buffer; // 待写入数据游标，单位：字节
    uint8_t verify[W25_PAGE_SIZE]; // 页读回校验缓冲，单位：字节
    uint8_t unused; // 编程阶段丢弃的接收字节，无量纲
    uint32_t chunk; // 当前页写入长度，单位：字节
    uint32_t i; // 页内字节下标，数组下标

    diagnostic.operation = 2U;
    diagnostic.address = address;
    diagnostic.error = 0U;
    if ((address > W25_CAPACITY) || (length > W25_CAPACITY - address) ||
        ((length != 0U) && (buffer == 0))) { return failOperation(7U); }
    if (length == 0U) { return 0U; }
    if (acquireBus() != 0U) { return failOperation(1U); }
    if (probeIdentity() != 0U) { return failOperation(8U); }
    if (waitReady(1000U) != 0U) { return failOperation(3U); }
    if (prepareWrite(address) != 0U) { return failOperation(6U); }
    while (length != 0U) {
        chunk = W25_PAGE_SIZE - (address % W25_PAGE_SIZE);
        if (chunk > length) { chunk = length; }
        diagnostic.address = address;
        if (writeEnable() != 0U) { return failOperation(2U); }
        if (sendAddress(0x02U, address) != 0U) { return failOperation(1U); }
        for (i = 0U; i < chunk; ++i) {
            if (transferByte(bytes[i], &unused) != 0U) { selectFlash(0U); return failOperation(1U); }
        }
        selectFlash(0U);
        if (waitReady(20U) != 0U) { return failOperation(3U); }
        if (w25Read(address, verify, chunk) != 0U) { return failOperation(1U); }
        for (i = 0U; i < chunk; ++i) {
            if (bytes[i] != verify[i]) {
                diagnostic.address = address + i;
                diagnostic.expected = bytes[i];
                diagnostic.actual = verify[i];
                return failOperation(5U);
            }
        }
        address += chunk;
        bytes += chunk;
        length -= chunk;
    }
    return 0U;
}

/**
 * @brief  获取芯片ID及最近一次擦写操作的详细结果
 * @param  无
 * @retval 只读诊断指针，始终非空
 */
const W25Diagnostic *w25Diagnostic(void)
{
    return &diagnostic;
}
