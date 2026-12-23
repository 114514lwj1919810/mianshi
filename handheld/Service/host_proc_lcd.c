#include "host_app_internal.h"

/**
  * @brief  处理待响应按键并刷新LCD界面
  * @param  无
  * @retval 无
  */
void lcd_proc(void)
{
    HostEvent event;

    /* 清账/恢复默认的二次确认超时自动取消，恢复范围提示 */
    if (ConfirmPending != 0U &&
        (uint32_t)(g_TickMs - ConfirmTick) >= CONFIRM_TIMEOUT_MS) {
        Host_CancelConfirm();
        if (UiCurrentPage == UI_BASIC) {
            Host_ShowParamHint();
            Host_RequestRedraw();
        }
    }

    event = Host_KeyToEvent(KeyNum);
    if (event != HOST_EVENT_NONE) {
        KeyNum = 0U;
        Host_DispatchEvent(event);
    }

    Host_RedrawCurrentPage();
}
