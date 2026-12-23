/**
 * @file NRF24L01.c
 * @brief STM32F103 主机端 nRF24L01 驱动和一主多从轮询协议实现。
 *
 * F103 固定作为唯一主机。发现阶段通过广播收集从机信息，随后逐台完成
 * CONNECT/CONNECT_ACK；运行阶段每次只访问一台从机。IRQ 中只置位标志，
 * SPI 访问均在普通函数上下文执行，避免与共用 SPI1 的 TFT 发生总线冲突。
 *
 * 文件编码：GB2312/GBK，便于当前 Keil 工程直接显示中文注释。
 */
#include "stm32f10x.h"
#include "NRF24L01.h"
#include "NRF24L01_Define.h"
#include "Delay.h"
#include "SPI.h"


#ifndef NULL
#define NULL ((void *)0)
#endif


#define NRF24_CSN_PORT        GPIOA
#define NRF24_CSN_PIN         GPIO_Pin_3
#define NRF24_CE_PORT         GPIOA
#define NRF24_CE_PIN          GPIO_Pin_4
#define NRF24_IRQ_PORT        GPIOB
#define NRF24_IRQ_PIN         GPIO_Pin_0


#define NRF24_TFT_CS_PORT     GPIOA
#define NRF24_TFT_CS_PIN      GPIO_Pin_1

#define NRF24_CONFIG_TX      0x0E    /* CONFIG=0x0E：[3]EN_CRC=1，[2]CRCO=1(2字节CRC)，[1]PWR_UP=1，[0]PRIM_RX=0，表示上电发送配置。 */
#define NRF24_CONFIG_RX      0x0F    /* CONFIG=0x0F 在 TX 配置基础上置 PRIM_RX=1，芯片进入接收配置；CE 拉高后才真正监听空中包。 */
    

#define NRF24_STATUS_RX_DR   0x40    /* STATUS[6]，RX FIFO 收到新包后硬件置 1，写 1 清除。 */
#define NRF24_STATUS_TX_DS   0x20    /* STATUS[5]，发送成功并收到 ACK 后硬件置 1，写 1 清除。 */
#define NRF24_STATUS_MAX_RT  0x10    /* STATUS[4]，达到自动重发上限后置 1，必须清除后才能继续发送。 */
#define NRF24_STATUS_ALL     0x70    /* 清除 RX_DR/TX_DS/MAX_RT 三个中断源的组合掩码。 */

#define NRF24_FIFO_RX_EMPTY  0x01    /* FIFO_STATUS[0]，为 1 表示 RX FIFO 为空。 */


#define NRF24_DATA_HEAD_LEN  6    /* DATA 包头长度：类型、负载长度和 4 字节设备 ID。 */
#define NRF24_USER_DATA_MAX  (PACKET_SIZE - NRF24_DATA_HEAD_LEN)    /* 32 字节固定载荷扣除包头后的最大应用负载。 */


/*
 * 无线全局状态说明：
 * g_RunMode表示当前驱动作为主机、从机还是未初始化。
 * g_MyID是本机四字节身份号，所有发现、连接和数据包都用它区分设备。
 * g_Devices是主机发现到的从机表，里面保存从机身份、私有地址、私有频道和有效标志。
 * g_SlaveAddr和g_SlaveChannel在从机模式下使用，主机模式下主要用s_MasterRxAddr接收回复。
 * g_TxPacket和g_RxPacket是调试缓存，不作为长期队列使用。
 */
RunMode      g_RunMode = MODE_UNINIT;
SlaveState   g_SlaveState = SLAVE_IDLE;
uint8_t      g_MyID[DEVICE_ID_LEN] = {0};
uint8_t      g_DeviceCount = 0;
DeviceInfo   g_Devices[MAX_DEVICES];
uint8_t      g_SlaveAddr[5] = {0};
uint8_t      g_SlaveChannel = BROADCAST_CHANNEL;
uint32_t     g_SlaveLastActivity = 0;
uint8_t      g_TxPacket[PACKET_SIZE];
uint8_t      g_RxPacket[PACKET_SIZE];


volatile uint8_t g_NRF24L01_IrqPending = 0U;
static uint8_t s_RxFifoPending = 0U;


/*
 * 地址和频道变量说明：
 * s_BroadcastAddr是所有设备开机监听的公共地址，只用于发现阶段。
 * s_MasterRxAddr和s_MasterRxChannel是主机自己的接收地址，连接确认和普通回复发到这里。
 * s_CurrentAddr和s_CurrentChannel记录当前芯片寄存器里配置的地址和频道，避免重复配置。
 * s_IsRxMode表示当前是否处于接收模式，s_IsBroadcastRx表示当前是否正在监听广播地址。
 */
static uint8_t s_BroadcastAddr[5] = {
    BROADCAST_ADDR_0,
    BROADCAST_ADDR_1,
    BROADCAST_ADDR_2,
    BROADCAST_ADDR_3,
    BROADCAST_ADDR_4
};


static uint8_t s_MasterRxAddr[5] = {0};
static uint8_t s_MasterRxChannel = BROADCAST_CHANNEL;


static uint8_t s_RemoteMasterAddr[5] = {0};
static uint8_t s_RemoteMasterChannel = BROADCAST_CHANNEL;

static uint8_t s_CurrentAddr[5] = {0};
static uint8_t s_CurrentChannel = BROADCAST_CHANNEL;
static uint8_t s_IsRxMode = 0;
static uint8_t s_IsBroadcastRx = 0;


static void NRF24L01_CSN_SettleDelay(void)
{
    volatile uint16_t i;
    for (i = 0; i < 120; i++) {
        __NOP();
    }
}

static void NRF24L01_DeselectOtherSpiDevices(void)
{
NRF24_TFT_CS_PORT->BSRR = NRF24_TFT_CS_PIN;
    NRF24L01_CSN_SettleDelay();
}

void NRF24L01_W_CE(uint8_t BitValue)
{
if (BitValue) {
        NRF24_CE_PORT->BSRR = NRF24_CE_PIN;
    } else {
        NRF24_CE_PORT->BRR = NRF24_CE_PIN;
    }
}

void NRF24L01_W_CSN(uint8_t BitValue)
{
if (BitValue == 0) {
        NRF24L01_DeselectOtherSpiDevices();
        
        NRF24_CSN_PORT->BRR = NRF24_CSN_PIN;
        NRF24L01_CSN_SettleDelay();
    } else {
        NRF24L01_CSN_SettleDelay();
        
        NRF24_CSN_PORT->BSRR = NRF24_CSN_PIN;
        NRF24L01_CSN_SettleDelay();
    }
}

uint8_t NRF24L01_ReadCSNLevel(void)
{
    return GPIO_ReadInputDataBit(NRF24_CSN_PORT, NRF24_CSN_PIN);
}

uint8_t NRF24L01_R_IRQ(void)
{
    return GPIO_ReadInputDataBit(NRF24_IRQ_PORT, NRF24_IRQ_PIN);
}

void NRF24L01_IRQ_Init(void)
{
EXTI_InitTypeDef EXTI_InitStructure;
    NVIC_InitTypeDef NVIC_InitStructure;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO, ENABLE);

    GPIO_EXTILineConfig(GPIO_PortSourceGPIOB, GPIO_PinSource0);

    EXTI_InitStructure.EXTI_Line = EXTI_Line0;
    EXTI_InitStructure.EXTI_Mode = EXTI_Mode_Interrupt;
    EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Falling;
    EXTI_InitStructure.EXTI_LineCmd = ENABLE;
    EXTI_Init(&EXTI_InitStructure);

    EXTI_ClearITPendingBit(EXTI_Line0);
    g_NRF24L01_IrqPending = 0U;

    NVIC_InitStructure.NVIC_IRQChannel = EXTI0_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1U;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0U;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);
}

void EXTI0_IRQHandler(void)
{
if (EXTI_GetITStatus(EXTI_Line0) != RESET) {
        g_NRF24L01_IrqPending = 1U;
        EXTI_ClearITPendingBit(EXTI_Line0);
    }
}

uint8_t NRF24L01_IRQ_Pending(void)
{
if (g_NRF24L01_IrqPending != 0U ||
        s_RxFifoPending != 0U ||
        NRF24L01_R_IRQ() == 0U) {
        return 1U;
    }

    return 0U;
}

uint8_t NRF24L01_WaitIRQ(uint16_t timeoutMs)
{
uint32_t startTick;

    if (NRF24L01_IRQ_Pending() != 0U) {
        return 1U;
    }

    if (timeoutMs == 0U) {
        return 0U;
    }

    startTick = g_TickMs;

    while ((uint32_t)(g_TickMs - startTick) < timeoutMs) {
        if (NRF24L01_IRQ_Pending() != 0U) {
            return 1U;
        }

        __WFI();
    }

    return NRF24L01_IRQ_Pending();
}

void NRF24L01_GPIO_Init(void)
{
GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA |
                           RCC_APB2Periph_GPIOB |
                           RCC_APB2Periph_AFIO,
                           ENABLE);

    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Pin = NRF24_TFT_CS_PIN | NRF24_CSN_PIN | NRF24_CE_PIN;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_InitStructure.GPIO_Pin = NRF24_IRQ_PIN;
    GPIO_Init(NRF24_IRQ_PORT, &GPIO_InitStructure);

    NRF24L01_IRQ_Init();

    
    NRF24L01_DeselectOtherSpiDevices();
    NRF24L01_W_CE(0);
    NRF24L01_W_CSN(1);
    Delay_ms(2);
}


void NRF24L01_WriteReg(uint8_t RegAddress, uint8_t Data)
{
NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_W_REGISTER | RegAddress);
    SPI1_WriteByte(Data);
    NRF24L01_W_CSN(1);
}

uint8_t NRF24L01_ReadReg(uint8_t RegAddress)
{
uint8_t Data;

    NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_R_REGISTER | RegAddress);
    Data = SPI1_WriteByte(NRF24L01_NOP);
    NRF24L01_W_CSN(1);

    return Data;
}

void NRF24L01_WriteRegs(uint8_t RegAddress, uint8_t *DataArray, uint8_t Count)
{
    NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_W_REGISTER | RegAddress);
    SPI1_TransferDMA(DataArray, 0, Count);
    NRF24L01_W_CSN(1);
}

void NRF24L01_ReadRegs(uint8_t RegAddress, uint8_t *DataArray, uint8_t Count)
{
    NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_R_REGISTER | RegAddress);
    SPI1_TransferDMA(0, DataArray, Count);
    NRF24L01_W_CSN(1);
}

void NRF24L01_WriteTxPayload(uint8_t *DataArray, uint8_t Count)
{
    NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_W_TX_PAYLOAD);
    SPI1_TransferDMA(DataArray, 0, Count);
    NRF24L01_W_CSN(1);
}

void NRF24L01_ReadRxPayload(uint8_t *DataArray, uint8_t Count)
{
    NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_R_RX_PAYLOAD);
    SPI1_TransferDMA(0, DataArray, Count);
    NRF24L01_W_CSN(1);
}

void NRF24L01_FlushTx(void)
{
    NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_FLUSH_TX);
    NRF24L01_W_CSN(1);
}

void NRF24L01_FlushRx(void)
{
    NRF24L01_W_CSN(0);
    SPI1_WriteByte(NRF24L01_FLUSH_RX);
    NRF24L01_W_CSN(1);
}

uint8_t NRF24L01_ReadStatus(void)
{
    uint8_t Status;

    NRF24L01_W_CSN(0);
    Status = SPI1_WriteByte(NRF24L01_NOP);
    NRF24L01_W_CSN(1);

    return Status;
}

static void NRF24L01_ClearIRQ(void)
{
NRF24L01_WriteReg(NRF24L01_STATUS, NRF24_STATUS_ALL);
    g_NRF24L01_IrqPending = 0U;
    s_RxFifoPending = 0U;
    EXTI_ClearITPendingBit(EXTI_Line0);
}

static void NRF24L01_Copy5(uint8_t *dst, const uint8_t *src)
{
    uint8_t i;
    for (i = 0; i < 5; i++) {
        dst[i] = src[i];
    }
}

static void NRF24L01_ClearPacket(uint8_t *packet)
{
    uint8_t i;
    for (i = 0; i < PACKET_SIZE; i++) {
        packet[i] = 0;
    }
}

static uint8_t NRF24L01_IDEqual(const uint8_t *a, const uint8_t *b)
{
    uint8_t i;
    for (i = 0; i < DEVICE_ID_LEN; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

static uint8_t NRF24L01_AddrEqual5(const uint8_t *a, const uint8_t *b)
{
    uint8_t i;
    for (i = 0; i < 5; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

static void NRF24L01_GenerateDeviceID(void)
{
uint32_t uid0 = *(uint32_t *)0x1FFFF7E8;
    uint32_t uid1 = *(uint32_t *)0x1FFFF7EC;
    uint32_t uid2 = *(uint32_t *)0x1FFFF7F0;

    g_MyID[0] = (uint8_t)(uid0 & 0xFF);
    g_MyID[1] = (uint8_t)((uid1 >> 8) & 0xFF);
    g_MyID[2] = (uint8_t)((uid2 >> 16) & 0xFF);
    g_MyID[3] = (uint8_t)(((uid0 >> 24) ^ uid1 ^ uid2) & 0xFF);
}

static uint8_t NRF24L01_MakeChannelFromID(const uint8_t *id, uint8_t offset)
{
uint16_t sum;
    uint8_t ch;

    sum = (uint16_t)id[0] + id[1] + id[2] + id[3] + offset;
    ch = (uint8_t)(2 + (sum % 100));       
    if (ch == BROADCAST_CHANNEL) {
        ch++;
    }
    return ch;
}

/*
 * 地址生成目的：把四字节设备身份号和一个前缀拼成五字节无线地址。
 * 前缀用于区分主机接收地址和从机私有地址，避免同一个身份号在不同角色下地址冲突。
 */
static void NRF24L01_MakeAddrFromID(uint8_t *addr, const uint8_t *id, uint8_t prefix)
{
addr[0] = prefix;
    addr[1] = (uint8_t)(id[0] ^ 0xA5);
    addr[2] = (uint8_t)(id[1] ^ 0x5A);
    addr[3] = (uint8_t)(id[2] ^ 0x3C);
    addr[4] = (uint8_t)(id[3] ^ 0xC3);
}

/*
 * 写入无线模块公共配置。这里统一设置地址宽度、自动重发、固定载荷长度和射频参数。
 */
static void NRF24L01_WriteCommonRegs(uint8_t enableAA)
{
NRF24L01_WriteReg(NRF24L01_EN_AA, enableAA ? 0x01 : 0x00);
    NRF24L01_WriteReg(NRF24L01_EN_RXADDR, 0x01);
    NRF24L01_WriteReg(NRF24L01_SETUP_AW, 0x03);      
    NRF24L01_WriteReg(NRF24L01_SETUP_RETR, 0x2F);    
    NRF24L01_WriteReg(NRF24L01_RF_SETUP, 0x06);      
    NRF24L01_WriteReg(NRF24L01_RX_PW_P0, PACKET_SIZE);
    NRF24L01_WriteReg(NRF24L01_DYNPD, 0x00);         
    NRF24L01_WriteReg(NRF24L01_FEATURE, 0x00);
}

/*
 * 切换到接收模式。进入该模式前会刷新缓存并写入接收地址和频道，随后拉高使能脚开始监听。
 */
static void NRF24L01_SetRxMode(uint8_t *addr, uint8_t channel, uint8_t enableAA)
{
NRF24L01_W_CE(0);

    NRF24L01_WriteCommonRegs(enableAA);
    NRF24L01_WriteReg(NRF24L01_RF_CH, channel);
    NRF24L01_WriteRegs(NRF24L01_RX_ADDR_P0, addr, 5);
    NRF24L01_WriteRegs(NRF24L01_TX_ADDR, addr, 5);
    NRF24L01_ClearIRQ();
    NRF24L01_FlushRx();
    NRF24L01_FlushTx();

    NRF24L01_WriteReg(NRF24L01_CONFIG, NRF24_CONFIG_RX);
    Delay_ms(2);
    NRF24L01_W_CE(1);

    NRF24L01_Copy5(s_CurrentAddr, addr);
    s_CurrentChannel = channel;
    s_IsRxMode = 1;
    s_IsBroadcastRx = NRF24L01_AddrEqual5(addr, s_BroadcastAddr);
}

/*
 * 切换到发送模式。发送前根据目标从机写入地址和频道，保证数据只发给当前选中的设备。
 */
static void NRF24L01_SetTxMode(uint8_t *addr, uint8_t channel, uint8_t enableAA)
{
NRF24L01_W_CE(0);

    NRF24L01_WriteCommonRegs(enableAA);
    NRF24L01_WriteReg(NRF24L01_RF_CH, channel);
    NRF24L01_WriteRegs(NRF24L01_TX_ADDR, addr, 5);
    
    NRF24L01_WriteRegs(NRF24L01_RX_ADDR_P0, addr, 5);
    NRF24L01_ClearIRQ();
    NRF24L01_FlushTx();

    NRF24L01_WriteReg(NRF24L01_CONFIG, NRF24_CONFIG_TX);
    Delay_ms(2);

    NRF24L01_Copy5(s_CurrentAddr, addr);
    s_CurrentChannel = channel;
    s_IsRxMode = 0;
    s_IsBroadcastRx = 0;
}

/*
 * 发送一个无线包并等待芯片层确认。失败时返回给上层，由上层决定是否按应用协议重试。
 */
static uint8_t NRF24L01_SendPacket(uint8_t *addr, uint8_t channel, uint8_t enableAA, uint8_t *packet, uint16_t timeoutMs)
{
uint8_t status;
    uint8_t clearMask;
    uint32_t startTick;
    uint32_t elapsed;
    uint16_t remaining;

    NRF24L01_SetTxMode(addr, channel, enableAA);
    NRF24L01_WriteTxPayload(packet, PACKET_SIZE);

    g_NRF24L01_IrqPending = 0U;
    EXTI_ClearITPendingBit(EXTI_Line0);

    NRF24L01_W_CE(1);
    startTick = g_TickMs;

    while ((uint32_t)(g_TickMs - startTick) < timeoutMs) {
        elapsed = (uint32_t)(g_TickMs - startTick);
        remaining = (elapsed < timeoutMs) ?
                    (uint16_t)(timeoutMs - elapsed) : 0U;

        if (NRF24L01_WaitIRQ(remaining) == 0U) {
            break;
        }

        g_NRF24L01_IrqPending = 0U;
        status = NRF24L01_ReadStatus();

        if (status == 0xFFU) {
            NRF24L01_W_CE(0);
            NRF24L01_FlushTx();
            return 0U;
        }

        clearMask = (uint8_t)(status & NRF24_STATUS_ALL);
        if (clearMask != 0U) {
            NRF24L01_WriteReg(NRF24L01_STATUS, clearMask);
        }
        EXTI_ClearITPendingBit(EXTI_Line0);

        if ((status & NRF24_STATUS_TX_DS) != 0U) {
            NRF24L01_W_CE(0);
            NRF24L01_FlushTx();
            return 1U;
        }

        if ((status & NRF24_STATUS_MAX_RT) != 0U) {
            NRF24L01_W_CE(0);
            NRF24L01_FlushTx();
            return 0U;
        }
    }

    NRF24L01_W_CE(0);
    NRF24L01_FlushTx();
    g_NRF24L01_IrqPending = 0U;
    EXTI_ClearITPendingBit(EXTI_Line0);
    return 0U;
}

/*
 * 从接收缓存取出一个无线包。读取后清除中断标志，并继续检查是否还有排队数据。
 */
static uint8_t NRF24L01_ReadPacket(uint8_t *packet)
{
uint8_t status;
    uint8_t fifo;
    uint8_t clearMask;

    if (NRF24L01_IRQ_Pending() == 0U) {
        return 0U;
    }

    g_NRF24L01_IrqPending = 0U;

    status = NRF24L01_ReadStatus();
    if (status == 0xFFU) {
        s_RxFifoPending = 0U;
        return 0U;
    }

    fifo = NRF24L01_ReadReg(NRF24L01_FIFO_STATUS);

    if ((status & NRF24_STATUS_RX_DR) != 0U ||
        (fifo & NRF24_FIFO_RX_EMPTY) == 0U) {
        NRF24L01_ReadRxPayload(packet, PACKET_SIZE);

        clearMask = (uint8_t)(status & NRF24_STATUS_ALL);
        if (clearMask != 0U) {
            NRF24L01_WriteReg(NRF24L01_STATUS, clearMask);
        } else {
            NRF24L01_WriteReg(NRF24L01_STATUS, NRF24_STATUS_RX_DR);
        }

        fifo = NRF24L01_ReadReg(NRF24L01_FIFO_STATUS);
        s_RxFifoPending =
            ((fifo & NRF24_FIFO_RX_EMPTY) == 0U) ? 1U : 0U;

        EXTI_ClearITPendingBit(EXTI_Line0);
        return 1U;
    }

    clearMask = (uint8_t)(status & NRF24_STATUS_ALL);
    if (clearMask != 0U) {
        NRF24L01_WriteReg(NRF24L01_STATUS, clearMask);
    }

    s_RxFifoPending = 0U;
    EXTI_ClearITPendingBit(EXTI_Line0);
    return 0U;
}

static uint8_t NRF24L01_FindDeviceByID(uint8_t *id)
{
uint8_t i;

    for (i = 0; i < g_DeviceCount; i++) {
        if (g_Devices[i].isActive && NRF24L01_IDEqual(g_Devices[i].id, id)) {
            return i;
        }
    }

    return 0xFF;
}

/*
 * 数据包格式说明：
 * 第0字节为包类型
 * 第1字节为应用负载长度
 * 第2到第5字节为发送方身份号。
 * 第6字节以后才是应用层帧，因此NRF24_DATA_HEAD_LEN固定为6。
 */
static void NRF24L01_PrepareDataPacket(uint8_t *packet, uint8_t *data, uint8_t len)
{
uint8_t i;

    NRF24L01_ClearPacket(packet);
    packet[0] = PACKET_TYPE_DATA;
    packet[1] = len;
    for (i = 0; i < DEVICE_ID_LEN; i++) {
        packet[2 + i] = g_MyID[i];
    }
    for (i = 0; i < len; i++) {
        packet[NRF24_DATA_HEAD_LEN + i] = data[i];
    }
}

static uint8_t NRF24L01_ParseDataPacket(uint8_t *packet,
                                        uint8_t *senderIndex,
                                        uint8_t *data,
                                        uint8_t capacity,
                                        uint8_t *len)
{
uint8_t i;
    uint8_t payloadLen;
    uint8_t idx;

    if (packet[0] != PACKET_TYPE_DATA) {
        return 0U;
    }

    payloadLen = packet[1];
    if (payloadLen > NRF24_USER_DATA_MAX) {
        return 0U;
    }

    idx = NRF24L01_FindDeviceByID(&packet[2]);
    if (idx == 0xFFU) {
        return 0U;
    }

    /*
     * 即使调用者不需要复制payload，也要先把真实长度返回出去。
     * 上层依赖这个长度判断应用帧是否完整，不能省略。
     */
    if (len != NULL) {
        *len = payloadLen;
    }

    if (data != NULL) {
        if (payloadLen > capacity) {
            return 0U;
        }
        for (i = 0U; i < payloadLen; i++) {
            data[i] = packet[NRF24_DATA_HEAD_LEN + i];
        }
    }

    /*
     * senderIndex是设备表索引，不是无线包里的原始身份号。
     * 上层用它判断数据来自哪一台已连接从机。
     */
    if (senderIndex != NULL) {
        *senderIndex = idx;
    }

    return 1U;
}

/*
 * 主机向一台已发现从机建立软件层连接。
 *
 * 硬件 TX_DS 只表示从机无线芯片收到 CONNECT，不能证明从机 MCU 已接受连接；
 * 因此主机随后切回自己的公共回传地址，等待从机返回 CONNECT_ACK。
 * 为抵抗 ACK 丢失，主机最多重复发送 CONNECT_RETRY_COUNT 次。每次重发的
 * CONNECT 内容保持不变，从机应把重复 CONNECT 视为幂等请求并重新发送 ACK。
 */
static uint8_t NRF24L01_MasterConnect(uint8_t deviceIndex)
{
    uint8_t connectPacket[PACKET_SIZE];
    uint8_t rxPacket[PACKET_SIZE];
    uint8_t attempt;
    uint8_t i;
    uint8_t txAck;
    uint32_t startTick;
    uint32_t elapsed;
    uint16_t remaining;

    if (deviceIndex >= g_DeviceCount ||
        g_Devices[deviceIndex].isActive == 0U) {
        return 0U;
    }

    /* CONNECT 固定字段：主机 ID、目标从机 ID、主机回传地址和频道。 */
    NRF24L01_ClearPacket(connectPacket);
    connectPacket[0] = PACKET_TYPE_CONNECT;

    for (i = 0U; i < DEVICE_ID_LEN; i++) {
        connectPacket[1U + i] = g_MyID[i];
        connectPacket[5U + i] = g_Devices[deviceIndex].id[i];
    }

    for (i = 0U; i < 5U; i++) {
        connectPacket[9U + i] = s_MasterRxAddr[i];
    }
    connectPacket[14U] = s_MasterRxChannel;

    for (attempt = 0U; attempt < CONNECT_RETRY_COUNT; attempt++) {
        /*
         * 先向当前从机私有地址发送 CONNECT，并记录芯片层 ACK 结果。
         * 这里不能因为 txAck=0 就立刻跳过软件 ACK 等待：MAX_RT 只说明主机
         * 没看到硬件 ACK，不能证明从机没有收到 CONNECT。若从机已经开始回
         * CONNECT_ACK，主机马上再次切到 TX 会把这次软件确认直接错过。
         */
        txAck = NRF24L01_SendPacket(g_Devices[deviceIndex].addr,
                                    g_Devices[deviceIndex].channel,
                                    1U,
                                    connectPacket,
                                    CONNECT_TX_TIMEOUT_MS);
        (void)txAck;

        /*
         * 无论硬件 ACK 是否可见，都切回主机公共回传地址等待 CONNECT_ACK。
         * 从机端对重复 CONNECT 采用幂等处理，因此软件 ACK 丢失后下一轮重试
         * 仍可再次获得确认，不会把重复 CONNECT 当成普通 DATA 丢弃。
         */
        NRF24L01_SetRxMode(s_MasterRxAddr,
                           s_MasterRxChannel,
                           1U);
        startTick = g_TickMs;

        while ((uint32_t)(g_TickMs - startTick) <
               CONNECT_ACK_TIMEOUT_MS) {
            elapsed = (uint32_t)(g_TickMs - startTick);
            remaining =
                (elapsed < CONNECT_ACK_TIMEOUT_MS) ?
                (uint16_t)(CONNECT_ACK_TIMEOUT_MS - elapsed) :
                0U;

            if (NRF24L01_IRQ_Pending() == 0U &&
                NRF24L01_WaitIRQ(remaining) == 0U) {
                break;
            }

            while (NRF24L01_ReadPacket(rxPacket) != 0U) {
                if (rxPacket[0] != PACKET_TYPE_CONNECT_ACK) {
                    /* 建网期间收到其他包不作为当前连接成功依据。 */
                    continue;
                }

                if (rxPacket[9U] == STATUS_OK &&
                    NRF24L01_IDEqual(
                        &rxPacket[1U],
                        g_Devices[deviceIndex].id) != 0U &&
                    NRF24L01_IDEqual(
                        &rxPacket[5U],
                        g_MyID) != 0U) {
                    return 1U;
                }
            }
        }
    }

    /* 所有尝试均失败，保持主机公共回传接收模式并报告连接失败。 */
    NRF24L01_SetRxMode(s_MasterRxAddr,
                       s_MasterRxChannel,
                       1U);
    return 0U;
}

void NRF24L01_PowerDown(void)
{
    uint8_t Config;

    NRF24L01_W_CE(0);
    Config = NRF24L01_ReadReg(NRF24L01_CONFIG);
    if (Config == 0xFF) {
        return;
    }
    Config &= (uint8_t)~0x02;
    NRF24L01_WriteReg(NRF24L01_CONFIG, Config);
}

void NRF24L01_StandbyI(void)
{
    uint8_t Config;

    NRF24L01_W_CE(0);
    Config = NRF24L01_ReadReg(NRF24L01_CONFIG);
    if (Config == 0xFF) {
        return;
    }
    Config |= 0x02;
    NRF24L01_WriteReg(NRF24L01_CONFIG, Config);
}

void NRF24L01_RxMode(void)
{
    NRF24L01_SetRxMode(s_CurrentAddr, s_CurrentChannel, s_IsBroadcastRx ? 0 : 1);
}

void NRF24L01_TxMode(void)
{
    NRF24L01_SetTxMode(s_CurrentAddr, s_CurrentChannel, s_IsBroadcastRx ? 0 : 1);
}


void NRF24L01_Init(RunMode mode)
{
    uint8_t i;

    /*
     * 本文件只用于 F103 主机。保留 mode 参数是为了兼容旧调用代码，
     * 但传入非 MODE_MASTER 时不会启用旧版从机流程。
     */
    SPI1_Init();
    NRF24L01_GPIO_Init();
    NRF24L01_W_CE(0U);
    NRF24L01_W_CSN(1U);
    Delay_ms(100U);
    NRF24L01_GenerateDeviceID();

    g_DeviceCount = 0U;
    g_SlaveState = SLAVE_IDLE;
    g_SlaveLastActivity = g_TickMs;

    for (i = 0U; i < MAX_DEVICES; i++) {
        g_Devices[i].index = i;
        g_Devices[i].isActive = 0U;
    }

    /* 主机公共回传地址由主机 ID 唯一推导，所有从机均向该地址回包。 */
    NRF24L01_MakeAddrFromID(s_MasterRxAddr,
                            g_MyID,
                            0xA7U);
    s_MasterRxChannel =
        NRF24L01_MakeChannelFromID(g_MyID, 17U);

    NRF24L01_W_CE(0U);
    NRF24L01_WriteReg(NRF24L01_CONFIG,
                      NRF24_CONFIG_TX);
    NRF24L01_WriteCommonRegs(0U);
    NRF24L01_ClearIRQ();
    NRF24L01_FlushTx();
    NRF24L01_FlushRx();
    Delay_ms(2U);

    if (mode != MODE_MASTER) {
        g_RunMode = MODE_UNINIT;
        NRF24L01_PowerDown();
        return;
    }

    g_RunMode = MODE_MASTER;
    NRF24L01_SetRxMode(s_MasterRxAddr,
                       s_MasterRxChannel,
                       1U);
}

uint8_t NRF24L01_Check(void)
{
uint8_t test_buf[5] = {0xA5, 0xA5, 0xA5, 0xA5, 0xA5};
    uint8_t read_buf[5] = {0, 0, 0, 0, 0};
    uint8_t i;

    
    SPI1_Init();
    NRF24L01_GPIO_Init();
    NRF24L01_W_CE(0);
    NRF24L01_W_CSN(1);
    Delay_ms(10);

    NRF24L01_WriteRegs(NRF24L01_TX_ADDR, test_buf, 5);
    Delay_ms(2);
    NRF24L01_ReadRegs(NRF24L01_TX_ADDR, read_buf, 5);

    for (i = 0; i < 5; i++) {
        if (test_buf[i] != read_buf[i]) {
            return 1;       
        }
    }
    return 0;               
}

/**
 * @brief 广播发现设备，保存机器码并按无线 ID 建立连接。
 * @param timeoutMs 扫描窗口长度，单位为毫秒。
 * @retval 成功连接的设备数，范围 0~MAX_DEVICES。
 */
uint8_t NRF24L01_MasterDiscover(uint16_t timeoutMs)
{
    uint8_t discoverPacket[PACKET_SIZE];
    uint8_t rxPacket[PACKET_SIZE];
    uint8_t i;
    uint8_t idx;
    uint8_t writeIndex;
    uint8_t connectedCount;
    uint32_t startTick;
    uint32_t now;
    uint32_t elapsed;
    uint32_t nextDiscoverTick;
    uint32_t untilRepeat;
    uint16_t remaining;
    uint16_t waitMs;

    if (g_RunMode != MODE_MASTER) {
        NRF24L01_Init(MODE_MASTER);
    }

    g_DeviceCount = 0U;
    for (i = 0U; i < MAX_DEVICES; i++) {
        g_Devices[i].isActive = 0U;
        g_Devices[i].machineCode[0] = '\0';
        g_Devices[i].index = i;
    }

    NRF24L01_ClearPacket(discoverPacket);
    discoverPacket[0] = PACKET_TYPE_DISCOVER;
    for (i = 0U; i < DEVICE_ID_LEN; i++) {
        discoverPacket[1U + i] = g_MyID[i];
    }
    for (i = 0U; i < 5U; i++) {
        discoverPacket[5U + i] = s_MasterRxAddr[i];
    }
    discoverPacket[10] = s_MasterRxChannel;

    /*
     * 扫描开始时先广播一次 DISCOVER。后续在同一个扫描窗口内按
     * DISCOVER_REPEAT_MS 周期重发，降低多个从机同时回复发生碰撞时的漏发现。
     * discoverPacket 与 rxPacket 分开保存，避免读取响应后把下一次广播内容覆盖。
     */
    (void)NRF24L01_SendPacket(s_BroadcastAddr,
                              BROADCAST_CHANNEL,
                              0U,
                              discoverPacket,
                              DATA_TIMEOUT_MS);
    NRF24L01_SetRxMode(s_BroadcastAddr, BROADCAST_CHANNEL, 0U);

    startTick = g_TickMs;
    nextDiscoverTick = startTick + DISCOVER_REPEAT_MS;

    while ((uint32_t)(g_TickMs - startTick) < timeoutMs) {
        /*
         * 每轮先尽量取空 RX FIFO，再决定是否重发 DISCOVER。这样可避免为了
         * 新一轮广播切换收发模式时，把已经到达但尚未读取的发现响应清掉。
         */
        while (NRF24L01_ReadPacket(rxPacket) != 0U) {
            if (rxPacket[0] != PACKET_TYPE_RESPONSE) {
                continue;
            }

            idx = NRF24L01_FindDeviceByID(&rxPacket[1]);
            if (idx == 0xFFU && g_DeviceCount < MAX_DEVICES) {
                for (i = 0U; i < DEVICE_ID_LEN; i++) {
                    g_Devices[g_DeviceCount].id[i] = rxPacket[1U + i];
                }
                for (i = 0U; i < 5U; i++) {
                    g_Devices[g_DeviceCount].addr[i] = rxPacket[5U + i];
                }

                g_Devices[g_DeviceCount].channel = rxPacket[10];
                NRF24L01_DecodeMachineCode(g_Devices[g_DeviceCount].machineCode, rxPacket);
                g_Devices[g_DeviceCount].index = g_DeviceCount;
                g_Devices[g_DeviceCount].isActive = 1U;
                g_DeviceCount++;
            }
        }

        now = g_TickMs;
        elapsed = (uint32_t)(now - startTick);
        if (elapsed >= timeoutMs) {
            break;
        }

        if ((int32_t)(now - nextDiscoverTick) >= 0) {
            /*
             * 重发前已经取空 RX FIFO。发送结束立即恢复广播接收；从机采用
             * 随机延时回复，因此通常不会在这几毫秒收发切换期间回包。
             */
            (void)NRF24L01_SendPacket(s_BroadcastAddr,
                                      BROADCAST_CHANNEL,
                                      0U,
                                      discoverPacket,
                                      DATA_TIMEOUT_MS);
            NRF24L01_SetRxMode(s_BroadcastAddr,
                               BROADCAST_CHANNEL,
                               0U);
            nextDiscoverTick = now + DISCOVER_REPEAT_MS;
            continue;
        }

        remaining = (uint16_t)(timeoutMs - elapsed);
        untilRepeat = (uint32_t)(nextDiscoverTick - now);
        waitMs = remaining;
        if (untilRepeat < (uint32_t)waitMs) {
            waitMs = (uint16_t)untilRepeat;
        }

        if (waitMs == 0U) {
            continue;
        }

        if (NRF24L01_IRQ_Pending() == 0U) {
            (void)NRF24L01_WaitIRQ(waitMs);
        }
    }

    connectedCount = 0U;
    writeIndex = 0U;
    for (i = 0U; i < g_DeviceCount; i++) {
        if (NRF24L01_MasterConnect(i) != 0U) {
            if (writeIndex != i) {
                g_Devices[writeIndex] = g_Devices[i];
                g_Devices[writeIndex].index = writeIndex;
            }
            connectedCount++;
            writeIndex++;
        } else {
            g_Devices[i].isActive = 0U;
        }
    }

    g_DeviceCount = connectedCount;

    NRF24L01_SetRxMode(s_MasterRxAddr, s_MasterRxChannel, 1U);
    return g_DeviceCount;
}

/*
 * 主机发送应用数据。函数会封装设备编号和长度，底层负责无线包发送。
 */
uint8_t NRF24L01_MasterSend(uint8_t deviceIndex, uint8_t *data, uint8_t len)
{
uint8_t packet[PACKET_SIZE];
    uint8_t ok;

    if (g_RunMode != MODE_MASTER) {
        return 0;
    }
    if (data == NULL ||
        len == 0U ||
        len > NRF24_USER_DATA_MAX) {
        return 0;
    }
    if (deviceIndex >= g_DeviceCount) {
        return 0;
    }
    if (g_Devices[deviceIndex].isActive == 0) {
        return 0;
    }

    NRF24L01_PrepareDataPacket(packet, data, len);
    ok = NRF24L01_SendPacket(g_Devices[deviceIndex].addr,
                             g_Devices[deviceIndex].channel,
                             1,
                             packet,
                             DATA_TIMEOUT_MS);

    NRF24L01_SetRxMode(s_MasterRxAddr, s_MasterRxChannel, 1);
    return ok;
}

/*
 * 主机接收应用数据。
 *
 * 函数会尽量取完当前 RX FIFO，直到找到一个来自已连接设备且长度合法的 DATA 包。
 * 未知设备、控制包或长度异常包会被忽略，不会覆盖调用者缓冲区。
 */
uint8_t NRF24L01_MasterRecv(uint8_t *deviceIndex,
                            uint8_t *data,
                            uint8_t capacity,
                            uint8_t *len)
{
    uint8_t packet[PACKET_SIZE];
    uint8_t idx;

    if (g_RunMode != MODE_MASTER) {
        return 0U;
    }

    if (data == NULL || len == NULL || capacity == 0U) {
        return 0U;
    }

    if (s_IsRxMode == 0U ||
        s_CurrentChannel != s_MasterRxChannel) {
        NRF24L01_SetRxMode(s_MasterRxAddr,
                           s_MasterRxChannel,
                           1U);
    }

    while (NRF24L01_ReadPacket(packet) != 0U) {
        if (NRF24L01_ParseDataPacket(packet,
                                     &idx,
                                     data,
                                     capacity,
                                     len) == 0U) {
            continue;
        }

        if (deviceIndex != NULL) {
            *deviceIndex = idx;
        }
        return 1U;
    }

    return 0U;
}

/*
 * 完成一次严格的单对单请求/响应事务。
 *
 * 该函数只接受目标 deviceIndex 的回复；其他设备的数据即使合法也不能结束当前事务。
 * 无线驱动只能核对来源设备，应用层仍需在返回后核对命令类型和 seq。
 */
uint8_t NRF24L01_MasterExchange(uint8_t deviceIndex,
                                uint8_t *txData,
                                uint8_t txLen,
                                uint8_t *rxData,
                                uint8_t rxCapacity,
                                uint8_t *rxLen,
                                uint16_t responseTimeoutMs)
{
    uint8_t sourceIndex;
    uint8_t txAck;
    uint32_t startTick;
    uint32_t elapsed;
    uint16_t remaining;

    if (txData == NULL ||
        rxData == NULL ||
        rxLen == NULL ||
        rxCapacity == 0U ||
        responseTimeoutMs == 0U) {
        return 0U;
    }

    /*
     * 记录硬件 ACK，但不把 txAck=0 直接当作事务失败。MAX_RT 只表示主机
     * 没看到硬件 ACK；从机仍可能已收到请求并正在返回应用响应。继续等待
     * 可以避免“从机已执行、主机却立即判失败”的误判。
     */
    txAck = NRF24L01_MasterSend(deviceIndex,
                                txData,
                                txLen);
    (void)txAck;

    startTick = g_TickMs;

    while ((uint32_t)(g_TickMs - startTick) <
           responseTimeoutMs) {
        while (NRF24L01_MasterRecv(&sourceIndex,
                                   rxData,
                                   rxCapacity,
                                   rxLen) != 0U) {
            if (sourceIndex == deviceIndex) {
                return 1U;
            }

            /*
             * 按协议其他从机不应在此时主动发送。若仍收到其他设备数据，
             * 只丢弃该包并继续等待当前目标，不切换通信对象。
             */
        }

        elapsed = (uint32_t)(g_TickMs - startTick);
        remaining =
            (elapsed < responseTimeoutMs) ?
            (uint16_t)(responseTimeoutMs - elapsed) :
            0U;

        if (remaining == 0U) {
            break;
        }

        if (NRF24L01_IRQ_Pending() == 0U &&
            NRF24L01_WaitIRQ(remaining) == 0U) {
            break;
        }
    }

    return 0U;
}

/*
 * F103 在当前项目中固定作为主机，没有后台从机状态机。
 * 保留空实现可避免旧主循环因仍调用 NRF24L01_Run 而产生链接错误。
 */
void NRF24L01_Run(void)
{
    /* 主机接口均为同步调用，此处无需推进状态。 */
}

/* 兼容旧接口：主机工程不支持从机发送。 */
uint8_t NRF24L01_SlaveSend(uint8_t *data, uint8_t len)
{
    (void)data;
    (void)len;
    return 0U;
}

/* 兼容旧接口：主机工程不支持从机接收。 */
uint8_t NRF24L01_SlaveRecv(uint8_t *data, uint8_t *len)
{
    (void)data;
    (void)len;
    return 0U;
}

const char *NRF24L01_GetStateString(void)
{
    (void)s_RemoteMasterAddr;
    (void)s_RemoteMasterChannel;

    if (g_RunMode == MODE_MASTER) {
        return "MASTER_READY";
    }

    return "UNINIT";
}
