#include "host_app_internal.h"

/* 本文件处理机台 P1~P15、C1~C8 的编辑、切页和按键事件。 */

uint8_t Host_ParamHasMiddle(uint8_t index)
{
    return (index == PARAM_NETWORK || index == PARAM_VOLUME || index == PARAM_CARD_RATIO) ? 1U : 0U;
}

uint16_t Host_GetParamMiddleDefault(uint8_t index)
{
    if (index == PARAM_VOLUME) {
        return 2U;    /* P14中值：背景音量出厂2 */
    }
    if (index == PARAM_CARD_RATIO) {
        return 10U;   /* P9中值：x币出厂10 */
    }
    if (index == PARAM_NETWORK) return 0U;
    return APP_PARAM_EMPTY_MIDDLE;
}

static uint16_t Host_GetParamMiddleMin(uint8_t index)
{
    if (index == PARAM_VOLUME) {
        return 0U;
    }
    if (index == PARAM_CARD_RATIO) {
        return 1U;
    }
    if (index == PARAM_NETWORK) return 0U;
    return APP_PARAM_EMPTY_MIDDLE;
}

static uint16_t Host_GetParamMiddleMax(uint8_t index)
{
    if (index == PARAM_VOLUME) {
        return 30U;
    }
    if (index == PARAM_CARD_RATIO) {
        return 99U;
    }
    if (index == PARAM_NETWORK) return 1U;
    return APP_PARAM_EMPTY_MIDDLE;
}

/* 无线可写范围与现有主机的校验保持一致。 */
int16_t Host_GetParamMin(uint8_t index)
{
    if (index >= HOST_PARAM_COUNT) {
        return 0;
    }
    return s_ParamInfo[index].min;
}

int16_t Host_GetParamMax(uint8_t index)
{
    if (index >= HOST_PARAM_COUNT) {
        return 0;
    }
    return s_ParamInfo[index].max;
}

int16_t Host_ClampParamValue(uint8_t index, int16_t value)
{
    int16_t minValue;
    int16_t maxValue;

    minValue = Host_GetParamMin(index);
    maxValue = Host_GetParamMax(index);

    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
}

uint16_t Host_ClampParamMiddleValue(uint8_t index, uint16_t value)
{
    uint16_t minValue;
    uint16_t maxValue;

    if (Host_ParamHasMiddle(index) == 0U) {
        return APP_PARAM_EMPTY_MIDDLE;
    }

    minValue = Host_GetParamMiddleMin(index);
    maxValue = Host_GetParamMiddleMax(index);

    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
}

/**
  * @brief  将指定设备的参数缓存恢复为出厂值
  * @param  deviceIndex 设备在在线列表中的索引
  * @retval 无
  */
void Host_LoadFactoryDefaults(uint8_t deviceIndex)
{
    uint8_t i;

    if (deviceIndex >= MAX_DEVICES) {
        return;
    }

    for (i = 0U; i < HOST_PARAM_COUNT; i++) {
        DeviceParamMiddle[deviceIndex][i] = Host_GetParamMiddleDefault(i);
        DeviceParams[deviceIndex][i] = s_ParamInfo[i].factoryValue;
    }
}

/**
  * @brief  从在线列表中移除掉线设备
  * @param  deviceIndex 待移除设备索引
  * @retval 无
  */
void Host_RemoveDevice(uint8_t deviceIndex)
{
    uint8_t i;
    uint8_t j;
    uint8_t removedSelected;

    if (deviceIndex >= g_DeviceCount) {
        return;
    }

    removedSelected = (deviceIndex == SelectedDevice) ? 1U : 0U;

    for (i = deviceIndex; (uint8_t)(i + 1U) < g_DeviceCount; i++) {
        g_Devices[i] = g_Devices[i + 1U];
        g_Devices[i].index = i;

        for (j = 0U; j < HOST_PARAM_COUNT; j++) {
            DeviceParamMiddle[i][j] = DeviceParamMiddle[i + 1U][j];
            DeviceParams[i][j] = DeviceParams[i + 1U][j];
        }
        DeviceParamParts[i] = DeviceParamParts[i + 1U];
        DeviceFaultCode[i] = DeviceFaultCode[i + 1U];
        DeviceLinkMisses[i] = DeviceLinkMisses[i + 1U];
    }

    g_DeviceCount--;
    g_Devices[g_DeviceCount].isActive = 0U;
    g_Devices[g_DeviceCount].index = g_DeviceCount;
    DeviceParamParts[g_DeviceCount] = 0U;
    DeviceFaultCode[g_DeviceCount] = APP_FAULT_UNKNOWN;
    DeviceLinkMisses[g_DeviceCount] = 0U;

    if (SelectedDevice > deviceIndex) {
        SelectedDevice--;
    } else if (SelectedDevice >= g_DeviceCount && g_DeviceCount > 0U) {
        SelectedDevice = (uint8_t)(g_DeviceCount - 1U);
    } else if (g_DeviceCount == 0U) {
        SelectedDevice = 0U;
    }

    if (UiCurrentPage != UI_BROADCAST) {
        SetStatusColored("未连接", RED);
        if (g_DeviceCount == 0U) {
            Host_EnterPage(UI_BROADCAST);
        } else if (removedSelected != 0U &&
                   UiCurrentPage != UI_DEVICE_LIST) {
            Host_EnterPage(UI_DEVICE_LIST);
        } else {
            Host_RequestFullRedraw();
        }
    }
}

void Host_LoadSelectedParamEdit(void)
{
    if (SelectedDevice >= MAX_DEVICES || SelectedProperty >= HOST_PARAM_COUNT) {
        return;
    }

    /* 机台本地允许的部分值超出无线可写范围，原样显示回读值。 */
    EditValue = DeviceParams[SelectedDevice][SelectedProperty];

    if (Host_ParamHasMiddle(SelectedProperty) != 0U) {
        EditMiddleValue = Host_ClampParamMiddleValue(
            SelectedProperty,
            DeviceParamMiddle[SelectedDevice][SelectedProperty]);
        if (SelectedParamField != PARAM_FIELD_MIDDLE &&
            SelectedParamField != PARAM_FIELD_RIGHT) {
            SelectedParamField = PARAM_FIELD_RIGHT;
        }
    } else {
        EditMiddleValue = APP_PARAM_EMPTY_MIDDLE;
        SelectedParamField = PARAM_FIELD_RIGHT;
    }
}

void Host_SelectParamField(uint8_t field)
{
    const char *fieldText;

    if (Host_ParamHasMiddle(SelectedProperty) == 0U) {
        SelectedParamField = PARAM_FIELD_RIGHT;
        return;
    }

    SelectedParamField = (field == PARAM_FIELD_MIDDLE) ?
                         PARAM_FIELD_MIDDLE : PARAM_FIELD_RIGHT;

    if (SelectedProperty == PARAM_NETWORK) {
        fieldText = (SelectedParamField == PARAM_FIELD_MIDDLE) ? "联机" : "机台号";
    } else if (SelectedProperty == PARAM_VOLUME) {
        fieldText = (SelectedParamField == PARAM_FIELD_MIDDLE) ?
                    "背景" : "音效";
    } else {
        fieldText = (SelectedParamField == PARAM_FIELD_MIDDLE) ?
                    "币数" : "卡数";
    }
    SetStatusColored(fieldText, BLUE);
    Host_RequestValueRedraw();
}

/* 光标移到新参数时，在状态行提示取值范围或双值切换方法 */
void Host_ShowParamHint(void)
{
    char buf[24];

    if (Host_ParamWireIndex(SelectedProperty) == HOST_WIRE_UNAVAILABLE) {
        SetStatusColored("主机无数据", BLUE);
        return;
    }

    if (SelectedProperty == PARAM_AWARD_MODE) {
        SetStatusColored("1币2票3双4卡", BLUE);
        return;
    }

    if (SelectedProperty == PARAM_VOLUME) {
        SetStatusColored("K5:背景/音效", BLUE);
        return;
    }

    if (SelectedProperty == PARAM_NETWORK) {
        SetStatusColored("K5:联机/机号", BLUE);
        return;
    }
    if (SelectedProperty == PARAM_CARD_RATIO) {
        SetStatusColored("K5:币数/卡数", BLUE);
        return;
    }

    sprintf(buf, "可改:%d-%d",
            (int)Host_GetParamMin(SelectedProperty),
            (int)Host_GetParamMax(SelectedProperty));
    SetStatusColored(buf, BLUE);
}

void Host_CancelConfirm(void)
{
    ConfirmPending = 0U;
}

void Host_RequestRedraw(void)
{
    if (UiNeedRedraw != UI_REDRAW_FULL) {
        UiNeedRedraw = UI_REDRAW_QUICK;
    }
}

void Host_RequestFullRedraw(void)
{
    UiNeedRedraw = UI_REDRAW_FULL;
}

void Host_RequestValueRedraw(void)
{
    if (UiNeedRedraw != UI_REDRAW_FULL) {
        UiNeedRedraw = UI_REDRAW_VALUE;
    }
}

/**
  * @brief  切换当前页面并请求完整重绘
  * @param  page 目标页面
  * @retval 无
  */
void Host_EnterPage(UiPage page)
{
    UiCurrentPage = page;
    Host_RequestFullRedraw();
}

/**
  * @brief  将底层按键编号转换为界面事件
  * @param  key 按键编号
  * @retval 对应的HostEvent事件
  */
HostEvent Host_KeyToEvent(uint8_t key)
{
    switch (key) {
    case 1U:
        return HOST_EVENT_UP;

    case 4U:
        return HOST_EVENT_DOWN;

    case 2U:
        return HOST_EVENT_DEC;

    case 3U:
        return HOST_EVENT_INC;

    case 5U:
        return HOST_EVENT_FIELD;

    case 7U:
        return HOST_EVENT_OK;

    case 6U:
        return HOST_EVENT_BACK;

    default:
        return HOST_EVENT_NONE;
    }
}

void Host_RunDiscover(void)
{
    uint8_t i;
    uint8_t count;

    SetStatusColored("正在扫描", BLUE);
    DrawHeader("正在扫描");
    lcd_big_show_line(3U, "设备扫描", RED, WHITE);

    LED1_ON();
    CommunicationBusy = 1U;
    count = NRF24L01_MasterDiscover(400U);
    CommunicationBusy = 0U;
    LED1_OFF();

    for (i = 0U; i < MAX_DEVICES; i++) {
        DeviceParamParts[i] = 0U;
        DeviceFaultCode[i] = APP_FAULT_UNKNOWN;
        DeviceLinkMisses[i] = 0U;
    }

    i = 0U;
    while (i < count) {
        if (FetchDeviceParameters(i) == APP_OP_OK) {
            DeviceLinkMisses[i] = 0U;
            i++;
        } else {
            Host_RemoveDevice(i);
            count = g_DeviceCount;
        }
    }

    if (count > 0U) {
        SelectedDevice = 0U;
        SetStatusColored("K7:选中", BLUE);
        Host_EnterPage(UI_DEVICE_LIST);
    } else {
        SetStatusColored("未找到设备", RED);
        Host_RequestFullRedraw();
    }
}

/*
 * 打开选中的从机。
 * 参数和故障信息仍在进入菜单前读取，界面首先显示设备功能菜单，
 * 用户选择“参数设置”后才进入 P1～P15 页面。
 */
void Host_OpenSelectedDevice(void)
{
    AppOpResult result;

    if (g_DeviceCount == 0U || SelectedDevice >= g_DeviceCount) {
        return;
    }

    if (DeviceParamParts[SelectedDevice] != MakePartMask(APP_PARAM_PART_COUNT)) {
        result = FetchDeviceParameters(SelectedDevice);
        if (result != APP_OP_OK) {
            SetOperationStatus(result, "参数读完", "读取失败");
            Host_RemoveDevice(SelectedDevice);
            return;
        }
    }

    (void)FetchDeviceFault(SelectedDevice);

    SelectedDeviceMenu = DEVICE_MENU_BASIC_INDEX;
    SelectedProperty = 0U;
    SelectedParamField = PARAM_FIELD_RIGHT;
    Host_LoadSelectedParamEdit();
    SetStatusColored("设备设置", BLUE);
    Host_EnterPage(UI_PROPERTIES);
}

void Host_MoveDeviceSelection(int8_t step)
{
    if (g_DeviceCount == 0U) {
        return;
    }

    if (step < 0) {
        SelectedDevice = (SelectedDevice == 0U) ?
                         (uint8_t)(g_DeviceCount - 1U) :
                         (uint8_t)(SelectedDevice - 1U);
    } else {
        SelectedDevice = (uint8_t)((SelectedDevice + 1U) % g_DeviceCount);
    }

    SetStatusColored("K7:选中", BLUE);
    Host_RequestRedraw();
}

/*
 * 移动设备功能菜单光标。
 */
void Host_MoveDeviceMenuSelection(int8_t step)
{
    if (step < 0) {
        SelectedDeviceMenu = (SelectedDeviceMenu == 0U) ?
                             (uint8_t)(DEVICE_MENU_COUNT - 1U) :
                             (uint8_t)(SelectedDeviceMenu - 1U);
    } else {
        SelectedDeviceMenu =
            (uint8_t)((SelectedDeviceMenu + 1U) % DEVICE_MENU_COUNT);
    }

    Host_RequestRedraw();
}

/*
 * 移动“参数设置”页面中的 P 参数光标。
 * 每次切换参数时，把从机缓存值装入 EditValue，避免上一项编辑值串到下一项。
 */
void Host_MovePropertySelection(int8_t step)
{
    Host_CancelConfirm();

    if (step < 0) {
        SelectedProperty = (SelectedProperty == 0U) ?
                           (uint8_t)(HOST_PARAM_COUNT - 1U) :
                           (uint8_t)(SelectedProperty - 1U);
    } else {
        SelectedProperty =
            (uint8_t)((SelectedProperty + 1U) % HOST_PARAM_COUNT);
    }

    Host_LoadSelectedParamEdit();
    Host_ShowParamHint();
    Host_RequestRedraw();
}

void Host_AdjustEditValue(int8_t step)
{
    int16_t delta;
    uint16_t middleDelta;

    if (Host_ParamWireIndex(SelectedProperty) == HOST_WIRE_UNAVAILABLE || step == 0) {
        return;
    }

    Host_CancelConfirm();

    delta = (int16_t)(s_ParamInfo[SelectedProperty].step *
                      (int16_t)((step < 0) ? -step : step));

    if (Host_ParamHasMiddle(SelectedProperty) != 0U &&
        SelectedParamField == PARAM_FIELD_MIDDLE) {
        middleDelta = (uint16_t)delta;
        if (step < 0) {
            EditMiddleValue = (EditMiddleValue > middleDelta) ?
                (uint16_t)(EditMiddleValue - middleDelta) : 0U;
        } else {
            EditMiddleValue = (uint16_t)(EditMiddleValue + middleDelta);
        }
        EditMiddleValue = Host_ClampParamMiddleValue(SelectedProperty,
                                                     EditMiddleValue);
    } else {
        if (step < 0) {
            EditValue = Host_ClampParamValue(
                SelectedProperty,
                (int16_t)(EditValue - delta));
        } else {
            EditValue = Host_ClampParamValue(
                SelectedProperty,
                (int16_t)(EditValue + delta));
        }
    }

    Host_RequestValueRedraw();
}

/*
 * 执行设备功能菜单中当前选中的功能。
 */
void Host_RunDeviceMenuCommand(void)
{
    AppOpResult result;

    if (SelectedDeviceMenu == DEVICE_MENU_BASIC_INDEX) {
        result = FetchDeviceParameters(SelectedDevice);
        if (result != APP_OP_OK) {
            SetOperationStatus(result, "参数读完", "读取失败");
            Host_RequestRedraw();
            return;
        }
        SelectedProperty = 0U;
        SelectedParamField = PARAM_FIELD_RIGHT;
        Host_LoadSelectedParamEdit();
        Host_ShowParamHint();
        Host_EnterPage(UI_BASIC);
        return;
    }

    if (SelectedDeviceMenu == DEVICE_MENU_FAULT_INDEX) {
        result = ClearDeviceFault();
        SetOperationStatus(result, "故障已清", "清除失败");
        Host_RequestRedraw();
        return;
    }

    lcd_big_show_message("查看账目", "正在读取", BLUE);
    result = FetchAccountData();
    if (result == APP_OP_OK) {
        SelectedAccount = 0U;
        SetStatusColored("K7:重读", BLUE);
        Host_EnterPage(UI_ACCOUNT);
        return;
    }
    SetOperationStatus(result, "接收成功", "读取失败");
    Host_RequestRedraw();
}

/*
 * 写入“参数设置”页面当前选中的 P 参数。
 * P6清账、P7恢复默认属于破坏性一次性操作：第一次按K7只给出黄色确认提示，
 * 3秒内再按一次K7才真正发送；期间移动光标、改值或返回都会取消确认。
 */
void Host_RunPropertyCommand(void)
{
    AppOpResult result;
    uint16_t middle;
    uint16_t right;
    uint8_t isConfirmParam;

    if (Host_ParamWireIndex(SelectedProperty) == HOST_WIRE_UNAVAILABLE ||
        EditValue < Host_GetParamMin(SelectedProperty) ||
        EditValue > Host_GetParamMax(SelectedProperty)) {
        Host_ShowParamHint();
        Host_RequestRedraw();
        return;
    }

    isConfirmParam = ((SelectedProperty == PARAM_CLEAR_ACCOUNT) ||
                      (SelectedProperty == PARAM_FACTORY_RESET)) ? 1U : 0U;

    if (isConfirmParam != 0U && EditValue == 1) {
        if (ConfirmPending == 0U) {
            ConfirmPending = 1U;
            ConfirmTick = g_TickMs;
            SetStatusColored((SelectedProperty == PARAM_CLEAR_ACCOUNT) ?
                             "K7确认清账" : "K7确认恢复", YELLOW);
            Host_RequestRedraw();
            return;
        }
        ConfirmPending = 0U;
    }

    middle = (Host_ParamHasMiddle(SelectedProperty) != 0U) ?
             EditMiddleValue : APP_PARAM_EMPTY_MIDDLE;
    right = (uint16_t)EditValue;

    result = WriteParameter(SelectedProperty, middle, right);

    if (result == APP_OP_OK) {
        DeviceParamMiddle[SelectedDevice][SelectedProperty] = middle;
        DeviceParams[SelectedDevice][SelectedProperty] = (int16_t)right;

        if (SelectedProperty == PARAM_CLEAR_ACCOUNT ||
            SelectedProperty == PARAM_FACTORY_RESET) {
            /* 一次性请求可能延后执行，后续页面读取主机实际保存的值。 */
            DeviceParams[SelectedDevice][SelectedProperty] = 0;
            if (SelectedProperty == PARAM_FACTORY_RESET) {
                (void)FetchDeviceParameters(SelectedDevice);
            }
        }
        Host_LoadSelectedParamEdit();

        if (SelectedProperty == PARAM_CLEAR_ACCOUNT) {
            SetStatusColored((LastWriteVerifiedByReadback != 0U) ?
                             "清账已完成" : "清账已发送", GREEN);
        } else if (SelectedProperty == PARAM_FACTORY_RESET) {
            SetStatusColored((LastWriteVerifiedByReadback != 0U) ?
                             "恢复已完成" : "恢复已发送", GREEN);
        } else if (LastWriteVerifiedByReadback != 0U) {
            SetStatusColored("写入已确认", GREEN);
        } else {
            SetStatusColored("写入成功", GREEN);
        }
    } else if (result == APP_OP_UNCONFIRMED) {
        Host_LoadSelectedParamEdit();
        SetStatusColored("写入未确认", YELLOW);
    } else if (SelectedProperty == PARAM_JACKPOT_GROW &&
               result == APP_OP_REMOTE_FAILED) {
        Host_LoadSelectedParamEdit();
        SetStatusColored("仅主机可改", RED);
    } else {
        SetOperationStatus(result, "写入成功", "写入失败");
    }

    Host_RequestRedraw();
}

void Host_MoveAccountSelection(int8_t step)
{
    if (step < 0) {
        SelectedAccount = (SelectedAccount == 0U) ?
                          (uint8_t)(HOST_ACCOUNT_COUNT - 1U) :
                          (uint8_t)(SelectedAccount - 1U);
    } else {
        SelectedAccount = (uint8_t)((SelectedAccount + 1U) % HOST_ACCOUNT_COUNT);
    }

    SetStatusColored("K7:重读", BLUE);
    Host_RequestRedraw();
}

/* 账目页按K7重新读取最新账目 */
void Host_RefreshAccount(void)
{
    AppOpResult result;

    lcd_big_show_message("查看账目", "正在读取", BLUE);
    result = FetchAccountData();
    if (result == APP_OP_OK) {
        SetStatusColored("已重读", GREEN);
    } else {
        SetOperationStatus(result, "已重读", "重读失败");
    }
    Host_RequestFullRedraw();
}

void Host_HandleBroadcastState(HostEvent event)
{
    if (event == HOST_EVENT_OK) {
        Host_RunDiscover();
    }
}

void Host_HandleDeviceListState(HostEvent event)
{
    switch (event) {
    case HOST_EVENT_UP:
        Host_MoveDeviceSelection(-1);
        break;

    case HOST_EVENT_DOWN:
        Host_MoveDeviceSelection(1);
        break;

    case HOST_EVENT_OK:
        Host_OpenSelectedDevice();
        break;

    case HOST_EVENT_BACK:
        /* 离开设备前通知主机释放远程页面；失败也不阻塞返回 */
        (void)SendDeviceExit();
        SetStatusColored("K7:扫描", BLUE);
        Host_EnterPage(UI_BROADCAST);
        break;

    default:
        break;
    }
}

/*
 * 设备功能菜单按键处理。
 * 上下键选择功能，确认键进入或执行，返回键回到从机列表。
 */
void Host_HandlePropertiesState(HostEvent event)
{
    switch (event) {
    case HOST_EVENT_UP:
        Host_MoveDeviceMenuSelection(-1);
        break;

    case HOST_EVENT_DOWN:
        Host_MoveDeviceMenuSelection(1);
        break;

    case HOST_EVENT_OK:
        Host_RunDeviceMenuCommand();
        break;

    case HOST_EVENT_BACK:
        /* 退出设备时发送EXIT，主机屏幕立即回到游戏，不再占用5秒 */
        (void)SendDeviceExit();
        SetStatusColored("K7:选中", BLUE);
        Host_EnterPage(UI_DEVICE_LIST);
        break;

    default:
        break;
    }
}

/*
 * “参数设置”页面按键处理。
 * 上下键选择 P1～P15，左右键修改数值，K5切换双值字段，
 * 确认键发送（清账/恢复默认需二次确认），返回键回设备功能菜单。
 */
void Host_HandleBasicState(HostEvent event)
{
    switch (event) {
    case HOST_EVENT_UP:
        Host_MovePropertySelection(-1);
        break;

    case HOST_EVENT_DOWN:
        Host_MovePropertySelection(1);
        break;

    case HOST_EVENT_DEC:
        Host_AdjustEditValue(-1);
        break;

    case HOST_EVENT_INC:
        Host_AdjustEditValue(1);
        break;

    case HOST_EVENT_FIELD:
        Host_SelectParamField((SelectedParamField == PARAM_FIELD_MIDDLE) ?
                              PARAM_FIELD_RIGHT : PARAM_FIELD_MIDDLE);
        break;

    case HOST_EVENT_OK:
        Host_RunPropertyCommand();
        break;

    case HOST_EVENT_BACK:
        Host_CancelConfirm();
        SetStatusColored("设备设置", BLUE);
        Host_EnterPage(UI_PROPERTIES);
        break;

    default:
        break;
    }
}

void Host_HandleAccountState(HostEvent event)
{
    switch (event) {
    case HOST_EVENT_UP:
        Host_MoveAccountSelection(-1);
        break;

    case HOST_EVENT_DOWN:
        Host_MoveAccountSelection(1);
        break;

    case HOST_EVENT_OK:
        Host_RefreshAccount();
        break;

    case HOST_EVENT_BACK:
        SetStatusColored("设备设置", BLUE);
        Host_EnterPage(UI_PROPERTIES);
        break;

    default:
        break;
    }
}


/**
  * @brief  根据当前页面分发按键事件
  * @param  event 待处理事件
  * @retval 无
  */
void Host_DispatchEvent(HostEvent event)
{
    switch (UiCurrentPage) {
    case UI_BROADCAST:
        Host_HandleBroadcastState(event);
        break;

    case UI_DEVICE_LIST:
        Host_HandleDeviceListState(event);
        break;

    case UI_PROPERTIES:
        Host_HandlePropertiesState(event);
        break;

    case UI_BASIC:
        Host_HandleBasicState(event);
        break;

    case UI_ACCOUNT:
        Host_HandleAccountState(event);
        break;

    case UI_INIT:
    default:
        break;
    }
}
