#ifndef __HOST_APP_INTERNAL_H
#define __HOST_APP_INTERNAL_H

#include "stm32f10x.h"
#include "Key.h"
#include "LCD.h"
#include "NRF24L01.h"
#include "Delay.h"
#include "SPI.h"
#include "AppProtocol.h"
#include "LED.h"
#include "stdio.h"
#include "string.h"

/* LCD大字显示与局部重绘级别 */
#define LCD_BIG_MAX_CELLS          10U
#define LCD_BIG_MAX_BYTES          30U
#define LCD_BIG_LINE_COUNT         7U
#define LCD_BIG_LINE_STEP          34U
#define UI_VISIBLE_ROWS            5U
#define UI_FIRST_ROW_LINE          1U
#define UI_STATUS_LINE             6U
#define UI_REDRAW_NONE             0U
#define UI_REDRAW_QUICK            1U
#define UI_REDRAW_FULL             2U
#define UI_REDRAW_VALUE            3U

/* 设备菜单项下标与总数。 */
#define DEVICE_MENU_BASIC_INDEX      0U
#define DEVICE_MENU_FAULT_INDEX      1U
#define DEVICE_MENU_ACCOUNT_INDEX    2U
#define DEVICE_MENU_COUNT            3U

/* 任务周期、按键长按和通信超时常量，单位毫秒 */
#define LED_TASK_PERIOD_MS         20U
#define LED_BLINK_TOGGLE_MS        300U
#define KEY_LONG_PRESS_MS          260U
#define KEY_LONG_REPEAT_MS         60U
#define KEY_LONG_EDIT_STEP         5

#define APP_COMMAND_RETRY_COUNT    3U
#define APP_RETRY_GAP_MS           5U
#define PARAM_REPLY_TIMEOUT_MS     800U
#define PARAM_READ_TIMEOUT_MS      1200U
#define ACCOUNT_READ_TIMEOUT_MS    1800U
#define HEARTBEAT_PERIOD_MS        500U
#define DEVICE_OFFLINE_MISSES      3U
#define FAULT_POLL_PERIOD_MS       1000U
#define FAULT_POLL_TIMEOUT_MS      180U
#define PARAM_VERIFY_DELAY_MS      80U
#define TASK_IDLE_DELAY_MS         2U
#define RADIO_WAIT_POLL_MS         2U
#define CONFIRM_TIMEOUT_MS         3000U
#define EXIT_REPLY_TIMEOUT_MS      250U
#define EXIT_RETRY_COUNT           2U

/* 机台显示页数独立于现有无线协议的字段数量。 */
#define HOST_PARAM_COUNT      15U
#define HOST_ACCOUNT_COUNT     8U
#define HOST_WIRE_UNAVAILABLE 0xFFU

/* 手持缓存以机台 P1~P15 下标存放。 */
#define PARAM_AWARD_MODE         0U   /* P1 出奖方式 */
#define PARAM_CLEAR_ACCOUNT      5U   /* P6 清账 */
#define PARAM_FACTORY_RESET      6U   /* P7 恢复默认 */
#define PARAM_CARD_RATIO         8U   /* P9 出卡比例 */
#define PARAM_JACKPOT_GROW      10U   /* P11 公共彩金增长门槛 */
#define PARAM_NETWORK           12U
#define PARAM_VOLUME            13U   /* P14 双音量 */

/* 一个参数项含中间值和右侧值两个可编辑字段 */
#define PARAM_FIELD_MIDDLE      0U
#define PARAM_FIELD_RIGHT       1U
#define APP_PARAM_EMPTY_MIDDLE  APP_PARAM_VALUE_UNUSED

/* 出奖模式 */
#define PRIZE_MODE_COIN         1
#define PRIZE_MODE_TICKET       2
#define PRIZE_MODE_BOTH         3
#define PRIZE_MODE_CARD         4

/* 有特殊显示格式的账目下标。 */
#define ACCOUNT_RETURN_RATE      7U   /* C8 返奖率，整数百分比 */

/* 一次通信操作的统一结果 */
typedef enum {
    APP_OP_OK = 0,
    APP_OP_TX_FAILED,
    APP_OP_TIMEOUT,
    APP_OP_UNCONFIRMED,
    APP_OP_BAD_REPLY,
    APP_OP_REMOTE_BAD_PARAM,
    APP_OP_REMOTE_BAD_VALUE,
    APP_OP_REMOTE_FAILED
} AppOpResult;

/* LCD当前显示页面 */
typedef enum {
    UI_INIT = 0,
    UI_BROADCAST,
    UI_DEVICE_LIST,
    UI_PROPERTIES,
    UI_BASIC,
    UI_ACCOUNT
} UiPage;

/* 按键转换后的界面事件 */
typedef enum {
    HOST_EVENT_NONE = 0,
    HOST_EVENT_UP,
    HOST_EVENT_DOWN,
    HOST_EVENT_DEC,
    HOST_EVENT_INC,
    HOST_EVENT_FIELD,
    HOST_EVENT_OK,
    HOST_EVENT_BACK
} HostEvent;

/* 参数名称、出厂值、上下限和单次调节步长 */
typedef struct {
    const char *name;
    int16_t factoryValue;
    int16_t min;
    int16_t max;
    int16_t step;
} HostParamInfo;

/* 应用共享状态，定义在Service各模块中 */
extern uint8_t KeyNum;
extern uint8_t K7PinLevel;
extern UiPage UiCurrentPage;
extern uint8_t UiNeedRedraw;
extern uint8_t UiRedrawFull;
extern uint8_t SelectedDevice;
extern uint8_t SelectedDeviceMenu;
extern uint8_t SelectedProperty;
extern uint8_t SelectedAccount;
extern uint8_t SelectedParamField;
extern int16_t EditValue;
extern uint16_t EditMiddleValue;
extern char UiStatus[48];
extern uint16_t UiStatusColor;
extern uint16_t DeviceParamMiddle[MAX_DEVICES][HOST_PARAM_COUNT];
extern int16_t DeviceParams[MAX_DEVICES][HOST_PARAM_COUNT];
extern uint8_t DeviceParamParts[MAX_DEVICES];
extern uint8_t DeviceFaultCode[MAX_DEVICES];
extern uint8_t DeviceLinkMisses[MAX_DEVICES];
extern uint32_t AccountData[HOST_ACCOUNT_COUNT];
extern uint8_t AccountParts;
extern uint8_t CommunicationBusy;
extern uint8_t LastWriteVerifiedByReadback;
extern uint8_t AppTxSeq;
extern uint8_t ConfirmPending;
extern uint32_t ConfirmTick;
extern const HostParamInfo s_ParamInfo[HOST_PARAM_COUNT];
extern const char *s_AccountNames[HOST_ACCOUNT_COUNT];

/* 状态、协议、界面和任务内部接口 */
void Host_CaptureKeyEvent(void);
uint8_t MakePartMask(uint8_t count);
uint8_t IsExpectedDevice(uint8_t rxDevice, uint8_t expectedDevice);
void lcd_big_show_line(uint8_t line, const char *text,
                       uint16_t foreground, uint16_t background);
void DrawHeader(const char *title);
void lcd_big_show_message(const char *title, const char *message,
                          uint16_t messageColor);
void SetStatusColored(const char *text, uint16_t color);
void SetOperationStatus(AppOpResult result,
                        const char *okText,
                        const char *failedPrefix);
uint8_t WindowStart(uint8_t selected, uint8_t count);
void DrainMasterRx(void);
uint8_t WaitForRadioEvent(uint32_t startTick, uint16_t timeoutMs);
uint8_t App_NextSeq(void);
uint8_t App_BuildFrame(uint8_t type,
                       uint8_t seq,
                       const uint8_t *payload,
                       uint8_t payloadLen,
                       uint8_t *frame,
                       uint8_t *frameLen);
uint8_t App_ParseFrame(const uint8_t *frame,
                       uint8_t frameLen,
                       uint8_t expectedType,
                       uint8_t expectedSeq,
                       uint8_t *payload,
                       uint8_t *payloadLen);
AppOpResult FetchDeviceParameters(uint8_t deviceIndex);
AppOpResult MapRemoteStatus(uint8_t status);
void FormatFaultText(char *buf, uint8_t faultCode);
AppOpResult WriteParameter(uint8_t paramIndex, uint16_t middle, uint16_t right);
AppOpResult ClearDeviceFault(void);
AppOpResult FetchDeviceFault(uint8_t deviceIndex);
AppOpResult PollDeviceFault(uint8_t deviceIndex);
AppOpResult SendDeviceExit(void);
AppOpResult FetchAccountData(void);
void DrawBroadcastPage(void);
void DrawDevicePage(void);
/**
 * @brief 查询机台 P 页对应的现有无线参数下标。
 * @param index 机台 P1~P15 的零基下标。
 * @retval 无线下标；主机无线未开放此页时为 HOST_WIRE_UNAVAILABLE。
 */
uint8_t Host_ParamWireIndex(uint8_t index);

/**
 * @brief 判断主机无线是否发送与机台 C 页同义的字段。
 * @param index 机台 C1~C8 的零基下标。
 * @retval 1 可读取；0 无对应无线字段。
 */
uint8_t Host_AccountAvailable(uint8_t index);
uint8_t Host_ParamHasMiddle(uint8_t index);
uint16_t Host_GetParamMiddleDefault(uint8_t index);
uint16_t Host_ClampParamMiddleValue(uint8_t index, uint16_t value);
void Host_LoadSelectedParamEdit(void);
void Host_SelectParamField(uint8_t field);
int16_t Host_GetParamMin(uint8_t index);
int16_t Host_GetParamMax(uint8_t index);
int16_t Host_ClampParamValue(uint8_t index, int16_t value);
void Host_LoadFactoryDefaults(uint8_t deviceIndex);
void Host_RemoveDevice(uint8_t deviceIndex);
void Host_ShowParamHint(void);
void Host_CancelConfirm(void);
void Host_RefreshAccount(void);
void DrawPropertyPage(void);
void DrawBasicCurrentValue(void);
void DrawBasicPage(void);
void DrawAccountPage(void);
void Host_RequestRedraw(void);
void Host_RequestFullRedraw(void);
void Host_RequestValueRedraw(void);
void Host_EnterPage(UiPage page);
HostEvent Host_KeyToEvent(uint8_t key);
void Host_AdjustEditValue(int8_t step);
void Host_DispatchEvent(HostEvent event);
void Host_RedrawCurrentPage(void);

void lcd_proc(void);
void key_proc(void);
void comm_proc(void);
void led_proc(void);
void task_proc(void);

#endif
