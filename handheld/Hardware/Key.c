/**
 * @file Key.c
 * @brief STM32F103 按键 GPIO 初始化和软件消抖扫描。
 *
 * 硬件资源：PB3/PB4/PB5/PB15、PA8/PA11/PA12 上拉输入，按下时被外部按键拉低。
 * 特别说明：PB3/PB4 默认复用为 JTAG，需要关闭 JTAG 保留 SWD，否则按键输入读不到真实电平。
 * 消抖策略：原始键值稳定 KEY_DEBOUNCE_MS 后才上报，并且按住不重复触发，松开后允许下一次上报。
 */
#include "stm32f10x.h"
#include "Delay.h"

#define KEY_DEBOUNCE_MS  8

/*按键GPIO初始化*/
/**
  * 函    数：按键初始化
  * 参    数：无
  * 返 回 值：无
  */
void Key_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);

    
    GPIO_PinRemapConfig(GPIO_Remap_SWJ_JTAGDisable, ENABLE);
    /* 释放 PB3/PB4 给普通 GPIO；如果不关闭 JTAG，这两个脚仍被调试口占用。 */

    GPIO_SetBits(GPIOB, GPIO_Pin_3 | GPIO_Pin_4 | GPIO_Pin_5 | GPIO_Pin_15);
    gpio.GPIO_Pin = GPIO_Pin_3 | GPIO_Pin_4 | GPIO_Pin_5 | GPIO_Pin_15;
    gpio.GPIO_Mode = GPIO_Mode_IPU;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &gpio);

    GPIO_SetBits(GPIOA, GPIO_Pin_8 |GPIO_Pin_11 | GPIO_Pin_12);
    gpio.GPIO_Pin = GPIO_Pin_8 |GPIO_Pin_11 | GPIO_Pin_12;
    GPIO_Init(GPIOA, &gpio);
}

/*按键扫描与软件消抖*/
/**
  * 函    数：读取按键原始键码
  * 参    数：无
  * 返 回 值：按键键码，0表示无按键，1～7表示对应按键按下
  */
static uint8_t Key_ReadRaw(void)
{
if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_5) == Bit_RESET) return 1;
    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_4) == Bit_RESET) return 2;
    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_3) == Bit_RESET) return 3;
    if (GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_12) == Bit_RESET) return 4;
    if (GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_11) == Bit_RESET) return 5;
    if (GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_8) == Bit_RESET) return 6;
    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_15) == Bit_RESET) return 7;
    return 0;
}

uint8_t Key_GetRaw(void)
{
    return Key_ReadRaw();
}

/**
  * 函    数：获取消抖后的按键键码
  * 参    数：无
  * 返 回 值：按键键码，0表示无新按键，1～7表示对应按键触发
  */
uint8_t Key_GetNum(void)
{
static uint8_t lastRaw;
    static uint8_t reported;
    static uint32_t changeTick;
    uint8_t raw = Key_ReadRaw();

    if (raw != lastRaw) {
        lastRaw = raw;
        changeTick = g_TickMs;
        return 0;
    }

    /* 无符号差值比较可跨越 g_TickMs 回绕；只有电平稳定超过消抖时间才确认按键。 */
    if ((uint32_t)(g_TickMs - changeTick) < KEY_DEBOUNCE_MS) {
        return 0;
    }

    if (raw == 0) {
        reported = 0;
        return 0;
    }

    if (!reported) {
        reported = 1;
        return raw;
    }

    return 0;
}
