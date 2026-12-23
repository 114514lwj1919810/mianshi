/**
 * @file LED.c
 * @brief STM32F103 板载状态灯 GPIO 驱动。
 *
 * 硬件资源：PC13 推挽输出。多数 F103 小板 PC13 LED 为低电平点亮，所以下层函数 ON 写 0，OFF 写 1。
 * 调用上下文：可在主循环任务中调用；若在中断里调用应避免和主循环同时快速翻转同一灯。
 */
#include "stm32f10x.h"

/*LED初始化*/
/**
  * 函    数：LED初始化
  * 参    数：无
  * 返 回 值：无
  */
void LED_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);

    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_13;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOC, &GPIO_InitStructure);

    GPIO_SetBits(GPIOC, GPIO_Pin_13);
}

/*LED控制函数*/
/**
  * 函    数：LED1开启
  * 参    数：无
  * 返 回 值：无
  */
void LED1_ON(void)
{
GPIO_ResetBits(GPIOC, GPIO_Pin_13);
}

/**
  * 函    数：LED1关闭
  * 参    数：无
  * 返 回 值：无
  */
void LED1_OFF(void)
{
GPIO_SetBits(GPIOC, GPIO_Pin_13);
}

/**
  * 函    数：LED1状态翻转
  * 参    数：无
  * 返 回 值：无
  */
void LED1_Turn(void)
{
if (GPIO_ReadOutputDataBit(GPIOC, GPIO_Pin_13) == 0) {
        GPIO_SetBits(GPIOC, GPIO_Pin_13);
    } else {
        GPIO_ResetBits(GPIOC, GPIO_Pin_13);
    }
}
