/** @file Delay.h @brief 基于 SysTick 毫秒节拍的延时接口，协议超时和按键消抖依赖 g_TickMs。 */

#ifndef __DELAY_H
#define __DELAY_H

extern volatile uint32_t g_TickMs;

void Delay_us(uint32_t us);
void Delay_ms(uint32_t ms);
void Delay_s(uint32_t s);

#endif
