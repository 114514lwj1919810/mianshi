#ifndef W25Q128_H
#define W25Q128_H

#include <stdint.h>

#define W25_CAPACITY 0x1000000UL // Flash总容量，单位：字节
#define W25_SECTOR_SIZE 4096U // 最小擦除扇区大小，单位：字节

typedef struct {
    uint32_t jedec; // 实际JEDEC芯片ID，24位无量纲
    uint32_t liveJedec; // 擦写前重新读取的现场JEDEC ID，24位无量纲
    uint32_t address; // 当前操作或失败字节地址，单位：字节
    uint8_t operation; // 0初始化、1擦除、2编程，无量纲
    uint8_t error; // 0成功、1总线、2写使能、3忙超时、4擦除校验、5编程校验、6保护解除、7参数、8响应异常，无量纲
    uint8_t sr[3]; // 最近读取的SR1、SR2、SR3状态寄存器，位掩码
    uint8_t statusValid; // 三个状态寄存器均成功读取的标志，无量纲
    uint8_t protectionChanged; // 本次启动临时解除过保护的标志，无量纲
    uint8_t expected; // 校验失败的预期字节，无量纲
    uint8_t actual; // 校验失败的实际字节，无量纲
} W25Diagnostic;

/**
 * @brief  获取芯片ID及最近一次擦写操作的详细结果
 * @param  无
 * @retval 只读诊断指针，始终非空
 */
const W25Diagnostic *w25Diagnostic(void);

/**
 * @brief  初始化共享SPI0及PB0片选，检查华邦128Mbit芯片
 * @param  无
 * @retval 0 成功；1 总线、芯片ID或忙状态错误
 */
uint8_t w25Init(void);
/**
 * @brief  从Flash读取指定范围，不关闭音频中断
 * @param  address 起始地址，单位：字节；范围须在W25_CAPACITY内
 * @param  buffer 输出缓冲区，length非0时不能为空
 * @param  length 读取长度，单位：字节；0立即成功
 * @retval 0 成功；1 参数或总线错误
 */
uint8_t w25Read(uint32_t address, void *buffer, uint32_t length);
/**
 * @brief  擦除一个4KiB扇区并等待完成，仅用于停止播放后的导入
 * @param  address 起始地址，须按W25_SECTOR_SIZE对齐并在Flash范围内，单位：字节
 * @retval 0 完成；1 地址、总线、写使能、保护、超时或读回错误，详情见w25Diagnostic
 */
uint8_t w25Erase(uint32_t address);
/**
 * @brief  自动分割页边界写入数据并逐页读回比较
 * @param  address 起始地址，目标须已擦除，单位：字节
 * @param  buffer 输入缓冲区，length非0时不能为空
 * @param  length 写入长度，范围须在Flash内，单位：字节；0立即成功
 * @retval 0 写入并校验成功；1 参数、总线、保护、超时或校验错误，详情见w25Diagnostic
 */
uint8_t w25Write(uint32_t address, const void *buffer, uint32_t length);

#endif
