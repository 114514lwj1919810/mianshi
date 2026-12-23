#include "host_app_internal.h"

/* 界面选择、编辑值和重绘标志 */
uint8_t KeyNum;
uint8_t K7PinLevel = 1U;
UiPage UiCurrentPage = UI_INIT;
uint8_t UiNeedRedraw = UI_REDRAW_FULL;
uint8_t UiRedrawFull = 1U;
uint8_t SelectedDevice;
uint8_t SelectedDeviceMenu;  /* 设备功能菜单当前光标。 */
uint8_t SelectedProperty;    /* 参数设置页面中的 P1～P15 光标。 */
uint8_t SelectedAccount;
uint8_t SelectedParamField = PARAM_FIELD_RIGHT;
int16_t EditValue;
uint16_t EditMiddleValue = APP_PARAM_EMPTY_MIDDLE;
char UiStatus[48];
uint16_t UiStatusColor = BLUE;

/* 清账/恢复默认的二次确认状态：第一次按K7只提示，再按一次才执行 */
uint8_t ConfirmPending;
uint32_t ConfirmTick;

/*
 * 主机缓存区说明：
 * DeviceParams按“设备号、参数号”保存按机台页序映射的可读参数。
 * DeviceParamParts是参数分包接收位图，第0位代表第0包，第1位代表第1包。
 * AccountData保存账户或统计值，AccountParts同样用位图标记账户分包是否到齐。
 * CommunicationBusy用于避免页面刷新和按键逻辑在通信过程中重复发起新命令。
 * LastWriteVerifiedByReadback为1表示写参数确认包丢失，但回读后确认从机已经写入。
 * AppTxSeq是应用层序号，主机每发一条可靠命令递增一次，从机回复时原样带回。
 */
uint16_t DeviceParamMiddle[MAX_DEVICES][HOST_PARAM_COUNT];
int16_t DeviceParams[MAX_DEVICES][HOST_PARAM_COUNT];
uint8_t DeviceParamParts[MAX_DEVICES];
uint8_t DeviceFaultCode[MAX_DEVICES];
uint8_t DeviceLinkMisses[MAX_DEVICES];
uint32_t AccountData[HOST_ACCOUNT_COUNT];
uint8_t AccountParts;

uint8_t CommunicationBusy;

uint8_t LastWriteVerifiedByReadback;
uint8_t AppTxSeq;

/**
  * @brief  捕获一个尚未处理的按键事件
  * @param  无
  * @retval 无
  * @note   已有按键等待处理时不会被新按键覆盖
  */
void Host_CaptureKeyEvent(void)
{
    uint8_t key;

    key = Key_GetNum();
    if (KeyNum == 0U && key != 0U) {
        KeyNum = key;
    }
}

/* 现场 P1~P15 的名称、默认右值、无线可写范围与调节步长。 */
const HostParamInfo s_ParamInfo[HOST_PARAM_COUNT] = {
    {"出奖模式",  1,  1,   4,  1},
    {"一币几分",  1,  1,  10,  1},
    {"几分一币",  1,  1,  10,  1},
    {"返奖率", 96, 80,  99,  1},
    {"一币几票", 35,  1,  50,  1},
    {"清除账目",      0,  0,   1,  1},
    {"恢复出厂",  0,  0,   1,  1},
    {"币票同出", 10,  1,  20,  1},
    {"出卡比例",  1,  1,  99,  1},
    {"奖励下发",  1,  0,   1,  1},
    {"彩金间隔", 30, 30, 100, 10},
    {"起伏度",    3,  1,   5,  1},
    {"联机机号",0,  0,   7,  1},
    {"双音量",   10,  0,  30,  1},
    {"待机音效",  1,  0,   1,  1}
};

/* 机台 C1~C8 的显示名称。 */
const char *s_AccountNames[HOST_ACCOUNT_COUNT] = {
    "投币数", "吐币数", "机器赢币", "吐彩票数",
    "吐卡数", "总押分", "总中分", "返奖率"
};
