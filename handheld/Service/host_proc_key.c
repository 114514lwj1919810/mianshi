#include "host_app_internal.h"

/**
  * @brief  处理参数编辑页面的按键长按连调
  * @param  rawKey 当前仍按下的原始按键编号
  * @retval 无
  */
static void Host_ProcessEditLongPress(uint8_t rawKey)
{
    static uint8_t holdKey;
    static uint32_t nextRepeatTick;
    int8_t step;

    if (UiCurrentPage != UI_BASIC || (rawKey != 2U && rawKey != 3U)) {
        holdKey = 0U;
        nextRepeatTick = 0U;
        return;
    }

    if (rawKey != holdKey) {
        holdKey = rawKey;
        nextRepeatTick = g_TickMs + KEY_LONG_PRESS_MS;
        return;
    }

    if ((int32_t)(g_TickMs - nextRepeatTick) < 0) {
        return;
    }

    nextRepeatTick = g_TickMs + KEY_LONG_REPEAT_MS;
    step = (rawKey == 2U) ? (int8_t)(-KEY_LONG_EDIT_STEP) :
                            (int8_t)KEY_LONG_EDIT_STEP;
    Host_AdjustEditValue(step);
}
/**
  * @brief  扫描按键并监测K7输入电平
  * @param  无
  * @retval 无
  */
void key_proc(void)
{
    uint8_t level;
    uint8_t rawKey;

    Host_CaptureKeyEvent();
    rawKey = Key_GetRaw();
    Host_ProcessEditLongPress(rawKey);

    level = (GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_9) == Bit_SET) ? 1U : 0U;
    if (level != K7PinLevel) {
        K7PinLevel = level;
        if (UiCurrentPage == UI_BROADCAST) {
            Host_RequestRedraw();
        }
    }
}
