/**
 * @file stm32f10x_it.c
 * @brief STM32F103 异常和 SysTick 中断入口。
 *
 * 模块角色：保留 Cortex-M3 异常处理入口，并在 SysTick_Handler 中维护全局毫秒节拍 g_TickMs。
 * 硬件资源：SysTick 由启动/系统初始化配置为 1ms 周期；nRF24L01 的 EXTI0 中断在 NRF24L01.c 中实现。
 * ISR 原则：本文件中断处理尽量短，SysTick 只做自增，不调用 LCD/SPI/无线协议函数。
 */
#include "stm32f10x_it.h"













void NMI_Handler(void)
{
}

void HardFault_Handler(void)
{
while (1)
  {
  }
}

void MemManage_Handler(void)
{
while (1)
  {
  }
}

void BusFault_Handler(void)
{
while (1)
  {
  }
}

void UsageFault_Handler(void)
{
while (1)
  {
  }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

#include "Delay.h" 
void SysTick_Handler(void)
{
g_TickMs++;    /* g_TickMs 为 32 位无符号计数，约 49.7 天回绕；代码中用差值比较处理回绕。 */
}











 



