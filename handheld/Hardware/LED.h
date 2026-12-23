/** @file LED.h @brief 状态灯接口；底层已处理低电平点亮硬件差异。 */

#ifndef __LED_H
#define __LED_H

/*LED初始化与状态控制接口*/
void LED_Init(void);
void LED1_ON(void);
void LED1_OFF(void);
void LED1_Turn(void);


#endif
