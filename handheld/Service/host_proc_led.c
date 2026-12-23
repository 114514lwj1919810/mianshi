#include "host_app_internal.h"

/**
  * @brief  根据页面和设备连接状态更新指示灯
  * @param  无
  * @retval 无
  * @note   扫描页熄灭，设备操作页常亮，设备列表页闪烁
  */
void led_proc(void)
{
    static uint8_t blinkOn = 0U;
    static uint32_t lastBlinkTick = 0U;
    uint32_t now;

    now = g_TickMs;

    /* 无设备或处于扫描页面时关闭指示灯 */
    if (g_DeviceCount == 0U || UiCurrentPage == UI_BROADCAST) {
        LED1_OFF();
        blinkOn = 0U;
        lastBlinkTick = now;
        return;
    }

    /* 进入具体设备功能页面后保持常亮 */
    if (UiCurrentPage == UI_PROPERTIES || UiCurrentPage == UI_BASIC ||
        UiCurrentPage == UI_ACCOUNT) {
        LED1_ON();
        blinkOn = 1U;
        lastBlinkTick = now;
        return;
    }

    /* 设备列表页面按固定周期翻转灯状态 */
    if ((uint32_t)(now - lastBlinkTick) >= LED_BLINK_TOGGLE_MS) {
        lastBlinkTick = now;
        blinkOn ^= 1U;
    }

    if (blinkOn != 0U) {
        LED1_ON();
    } else {
        LED1_OFF();
    }
}
