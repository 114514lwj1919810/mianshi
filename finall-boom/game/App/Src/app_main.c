/* AUTO-FILE-DOC
 * 文件职责：应用初始化与主循环。
 * 阅读方法：函数注释列出直接调用者、参数/指针方向和关键位运算；文件级变量的完整引用位置见工程根目录《代码阅读说明.md》。
 * 范围声明：本注释描述当前源码，不替代原理图、电气极性和硬件实测。
 */
#include "app_main.h"
#ifdef BOOT_APP_BASE
#include "boot_contract.h"
#endif

#define APP_UART_DEBUG_ENABLE 0U
#ifdef BOOM_SCREEN_GAME
#define APP_TJC_ROLL_TEST_ENABLE 0U
#include "boom_screen.h"
#else
#define APP_TJC_ROLL_TEST_ENABLE 1U
#endif
#define APP_TJC_BAUDRATE 115200U
#define APP_TJC_FIRST_TRIGGER_MS 1500U
#define APP_TJC_REPEAT_MS 25000U

#if (APP_UART_DEBUG_ENABLE != 0U)
#include <stdio.h>
#endif

#include "audio_manager.h"
#include "app_watchdog.h"
#include "award_lamp.h"
#include "coin.h"
#include "eeprom.h"
#include "eye.h"
#include "game.h"
#include "gtim.h"
#include "iic.h"
#include "interrupt.h"
#include "jackpot_display.h"
#include "key.h"
#include "jackpot.h"
#include "machine_address.h"
#include "meter.h"
#include "motor.h"
#include "pcf8563.h"
#include "remote_config.h"
#include "segment.h"
#include "shake.h"
#include "solenoid.h"
#include "gd32f407.h"
#include "wiper_motor.h"
#include "./MODBUS/modbus.h"
#include "./RS485/rs485.h"
#include "./SYSTEM/usart/usart.h"

#define APP_RS485_BAUDRATE       19200U

#if (APP_TJC_ROLL_TEST_ENABLE != 0U)
static uint32_t s_tjc_next_trigger_ms;

static void AppTjcRollTest_Init(void)
{
    tjc_usart_init(APP_TJC_BAUDRATE);
    s_tjc_next_trigger_ms = HAL_GetTick() + APP_TJC_FIRST_TRIGGER_MS;
}

static void AppTjcRollTest_Task(void)
{
    uint32_t now = HAL_GetTick();

    if ((int32_t)(now - s_tjc_next_trigger_ms) < 0)
    {
        return;
    }

    /* TJC commands must end in FF FF FF; the driver appends them. */
    tjc_usart_send_command("page lottery");
    s_tjc_next_trigger_ms = now + APP_TJC_REPEAT_MS;
}
#endif

/**
 * @brief 应用层总初始化入口。
 *
 * 上电后只调用一次。先初始化核心、串口和显示硬件，再初始化输入输出、
 * 中断与游戏状态机。彩金板在 Game_Init() 加载彩池记录后立即显示当前值。
 */
/**
 * @brief 应用初始化与主循环：初始化（对应符号 App_Init）。
 * @调用关系 直接调用者：main.c:main。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
void App_Init(void)
{
    GD32F407_Init();
    AppWatchdog_Init();
    audio_usart_init(9600U);
    Audio_Init();
    Rs485_Init(APP_RS485_BAUDRATE);
#if (APP_TJC_ROLL_TEST_ENABLE != 0U)
    AppTjcRollTest_Init();
#endif
    MachineAddress_Init();

    /*
     * UART5_TX=PC12、UART5_RX=PD2、硬件自动收发方向、19200。
     * UART5 当前承载 Modbus RTU，因此默认关闭 printf 调试，避免污染总线。
     */
#if (APP_UART_DEBUG_ENABLE != 0U)
    printf("\r\nBoom Gamer main start\r\n");
#endif

    Gtim_Init();

    Segment_ClearAll();
    Segment_Init();
    Segment_ClearAll();
    JackpotDisplay_Init();

    Iic_Init();
    Pcf8563_Init();
#if (APP_UART_DEBUG_ENABLE != 0U)
    printf("RTC init ready=%u err=%u\r\n",
           (unsigned int)Pcf8563_IsReady(),
           (unsigned int)Pcf8563_GetLastErrorCode());
#endif
    Eeprom_Init();
    MachineAddress_Load();
    /* P29中屏=0时彻底关闭485角色；中屏=1时才按右屏0~7加入总线。 */
    Modbus_Init((MachineAddress_IsNetworkEnabled() != 0U) ?
                MachineAddress_Read() : 0xFFU);

    Solenoid_Init();
    Motor_Init();
    WiperMotor_Init();
    AwardLamp_Init();
    Meter_Init();
    Key_Init();
    Coin_Init();
    Eye_Init();
    Shake_Init();
    RemoteConfig_Init();

    Interrupt_Init();
    Gtim_Start();

    Game_Init();
#ifdef BOOM_SCREEN_GAME
    BoomScreen_Init();
#endif
    JackpotDisplay_SetValue(Jackpot_GetCurrent());
    JackpotDisplay_Task();
}

/**
 * @brief 应用层主循环单次入口。
 *
 * 先处理 Modbus 和共享彩池，使从机收到主机新彩金后在同一轮循环更新
 * 独立彩金板；随后再运行游戏状态机。
 */
/**
 * @brief 应用初始化与主循环：执行内部处理（对应符号 App_Loop）。
 * @调用关系 直接调用者：main.c:main。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
void App_Loop(void)
{
    AppWatchdog_Feed();
#ifdef BOOT_APP_BASE
    BootApp_CheckDeadline(HAL_GetTick());
#endif
    Modbus_Task();
    Jackpot_Task();
    JackpotDisplay_SetValue(Jackpot_GetCurrent());
    JackpotDisplay_Task();
    Game_Task();
#ifdef BOOM_SCREEN_GAME
    BoomScreen_Task();
#endif
#if (APP_TJC_ROLL_TEST_ENABLE != 0U)
    AppTjcRollTest_Task();
#endif
}
