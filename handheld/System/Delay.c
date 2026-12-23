/**
 * @file Delay.c
 * @brief STM32F103 毫秒节拍和简单忙等待延时函数。
 *
 * 硬件资源：g_TickMs 由 SysTick_Handler 每 1ms 自增；Delay_ms 使用该节拍判断超时。
 * 时序说明：Delay_ms 采用无符号减法比较时间差，32 位 tick 回绕时仍能正确工作。
 * 限制：Delay_us 通过空循环粗略延时，和编译优化、主频有关，只适合片选稳定等短等待。
 */
#include "stm32f10x.h"
#include "NRF24L01.h"  


volatile uint32_t g_TickMs = 0;




void Delay_ms(uint32_t xms)
{
    uint32_t start = g_TickMs;
    /* 使用 uint32_t 自然回绕特性计算经过时间，g_TickMs 溢出时仍能得到正确差值。 */
    while((g_TickMs - start) < xms);
}




void Delay_us(uint32_t xus)
{
for(volatile uint32_t i = 0; i < xus * 8; i++);
}




void Delay_s(uint32_t xs)
{
    while(xs--)
    {
        Delay_ms(1000);
    }
}
