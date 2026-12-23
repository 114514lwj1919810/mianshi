#include "host_app_internal.h"
#include "host_app.h"

/**
  * @brief  初始化手持主机应用
  * @param  无
  * @retval 无
  */
void HostApp_Init(void)
{
uint32_t t0;
    uint8_t check;

    /* 配置1ms系统节拍，供延时、按键和周期任务使用 */
    SysTick_Config(SystemCoreClock / 1000U);

    /* 初始化状态指示灯，并默认熄灭 */
    LED_Init();
    LED1_OFF();

    /* 初始化SPI与LCD，设置横屏方向和默认颜色 */
    SPI1_Init();
    LCD_Init();
    LCD_SetDirection(LCD_DIR_CCW90);
    LCD_SetColors(BLACK, WHITE);

    lcd_big_show_message("主机", "初始化", BLACK);

    /* 检查系统节拍是否按预期运行，异常时点亮LED并停机 */
    t0 = g_TickMs;
    Delay_ms(500U);
    if ((uint32_t)(g_TickMs - t0) < 400U ||
        (uint32_t)(g_TickMs - t0) > 600U) {
        lcd_big_show_message("时钟", "错误", RED);
        LED1_ON();
        while (1) {
        }
    }

    /* 初始化并自检NRF24L01，自检失败时闪灯提示 */
    NRF24L01_Init(MODE_MASTER);
    check = NRF24L01_Check();
    if (check != 0U) {
        lcd_big_show_message("无线", "错误", RED);
        while (1) {
            LED1_Turn();
            Delay_ms(200U);
        }
    }
    NRF24L01_Init(MODE_MASTER);

    /* 最后初始化按键，避免上电过程中的误触发 */
    Key_Init();

    /* 上电时各设备故障状态均设为未知，等待通信更新 */
    for (check = 0U; check < MAX_DEVICES; check++) {
        DeviceFaultCode[check] = APP_FAULT_UNKNOWN;
    }

    SetStatusColored("K7:扫描", BLUE);
    UiCurrentPage = UI_BROADCAST;
    UiNeedRedraw = UI_REDRAW_FULL;
}

/**
  * @brief  执行一次应用任务调度
  * @param  无
  * @retval 无
  */
void HostApp_RunOnce(void)
{
    task_proc();
}
