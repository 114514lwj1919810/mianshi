#include "host_app_internal.h"

/* 本文件负责文本裁剪、状态提示以及各页面的LCD绘制。
 * 屏幕方向保持LCD_DIR_CCW90横屏不变；每行最多10个32px字符单元。
 * 选中行使用浅灰底红字光标；账目数值用32px高ASCII右对齐，
 * 保证大数值和负数不会被行宽裁剪。 */

void lcd_big_clip_text(char *dst, const char *src)
{
    const uint8_t *p;
    uint8_t cells;
    uint8_t bytes;
    uint8_t charBytes;
    uint8_t i;

    if (dst == 0) {
        return;
    }

    dst[0] = '\0';
    if (src == 0) {
        return;
    }

    p = (const uint8_t *)src;
    cells = 0U;
    bytes = 0U;

    while (*p != 0U && cells < LCD_BIG_MAX_CELLS) {
        if (*p < 0x80U) {
            charBytes = 1U;
        } else {
            if (p[1] == 0U) {
                break;
            }
            charBytes = 2U;
        }

        if ((uint16_t)bytes + charBytes > LCD_BIG_MAX_BYTES) {
            break;
        }

        for (i = 0U; i < charBytes; i++) {
            dst[bytes++] = (char)p[i];
        }

        p += charBytes;
        cells++;
    }

    dst[bytes] = '\0';
}

void lcd_big_show_line(uint8_t line, const char *text,
                              uint16_t foreground, uint16_t background)
{
    char clipped[LCD_BIG_MAX_BYTES + 1U];
    uint16_t width;
    uint16_t x;
    uint16_t y;

    if (line >= LCD_BIG_LINE_COUNT) {
        return;
    }

    lcd_big_clip_text(clipped, text);

    y = (uint16_t)line * LCD_BIG_LINE_STEP;
    LCD_FillRect(0U, y, LCD_WIDTH, LCD_FONT32_HEIGHT, background);

    width = LCD_GetTextPixelWidth32(clipped);
    x = (width < LCD_WIDTH) ? (uint16_t)((LCD_WIDTH - width) / 2U) : 0U;
    LCD_ShowText32(x, y, clipped, foreground, background);
}

/**
  * @brief  绘制页面标题栏和返回提示
  * @param  title 标题文字
  * @retval 无
  */
void DrawHeader(const char *title)
{
    if (UiRedrawFull != 0U) {
        LCD_Clear(WHITE);
        lcd_big_show_line(0U, title, WHITE, BLUE);
    }
}

void lcd_big_show_message(const char *title, const char *message,
                                 uint16_t messageColor)
{
    DrawHeader(title);
    lcd_big_show_line(3U, message, messageColor, WHITE);
}

/**
  * @brief  更新底部状态文字及颜色
  * @param  text 状态文字
  * @param  color RGB565颜色
  * @retval 无
  */
void SetStatusColored(const char *text, uint16_t color)
{
    strncpy(UiStatus, text, sizeof(UiStatus) - 1U);
    UiStatus[sizeof(UiStatus) - 1U] = '\0';
    UiStatusColor = color;
}

void SetOperationStatus(AppOpResult result,
                               const char *okText,
                               const char *failedPrefix)
{
    (void)failedPrefix;

    if (result == APP_OP_OK) {
        SetStatusColored(okText, GREEN);
        return;
    }

    switch (result) {
    case APP_OP_TX_FAILED:
        SetStatusColored("发送失败", RED);
        break;

    case APP_OP_TIMEOUT:
        SetStatusColored("接收超时", RED);
        break;

    case APP_OP_UNCONFIRMED:
        SetStatusColored("未确认", YELLOW);
        break;

    case APP_OP_BAD_REPLY:
        SetStatusColored("响应错误", RED);
        break;

    case APP_OP_REMOTE_BAD_PARAM:
        SetStatusColored("参数错误", RED);
        break;

    case APP_OP_REMOTE_BAD_VALUE:
        SetStatusColored("数值错误", RED);
        break;

    case APP_OP_REMOTE_FAILED:
    default:
        SetStatusColored("设备失败", RED);
        break;
    }
}

uint8_t WindowStart(uint8_t selected, uint8_t count)
{
    if (count <= UI_VISIBLE_ROWS || selected < UI_VISIBLE_ROWS) {
        return 0U;
    }
    if (selected >= (uint8_t)(count - 1U)) {
        return (uint8_t)(count - UI_VISIBLE_ROWS);
    }
    return (uint8_t)(selected - UI_VISIBLE_ROWS + 1U);
}

/*
 * 故障码附简短处理提示，文案与主工程10300001说明书E故障表一致：
 * E01~E09落币光眼卡币，E10电磁铁，E11上币，E12吐币，E13投币输入，
 * E14缺票，E15防摇，E16落币无结果，E17联机彩金超时。
 */
void FormatFaultText(char *buf, uint8_t faultCode)
{
    const char *hint;

    if (faultCode == APP_FAULT_UNKNOWN) {
        strcpy(buf, "故障:未知");
        return;
    }
    if (faultCode == APP_FAULT_NONE) {
        strcpy(buf, "故障:无");
        return;
    }

    if (faultCode <= 9U) {
        hint = "查卡币";
    } else {
        switch (faultCode) {
        case 10U:
            hint = "查磁铁";
            break;
        case 11U:
            hint = "查币道";
            break;
        case 12U:
            hint = "查吐币";
            break;
        case 13U:
            hint = "查币信号";
            break;
        case 14U:
            hint = "加票";
            break;
        case 15U:
            hint = "查异常";
            break;
        case 16U:
            hint = "查币道";
            break;
        case 17U:
            hint = "查主机";
            break;
        default:
            hint = 0;
            break;
        }
    }

    if (hint != 0) {
        sprintf(buf, "故障:E%02u%s", (unsigned int)faultCode, hint);
    } else {
        sprintf(buf, "故障:E%02u", (unsigned int)faultCode);
    }
}

void DrawBroadcastPage(void)
{
    char buf[32];

    DrawHeader("设备扫描");

    lcd_big_show_line(2U, "K7:扫描", BLACK, WHITE);

    sprintf(buf, "设备:%u", (unsigned int)g_DeviceCount);
    lcd_big_show_line(3U, buf,
                      g_DeviceCount > 0U ? GREEN : BLACK, WHITE);

    lcd_big_show_line(4U, "V12.14.3", GRAY, WHITE);

    lcd_big_show_line(UI_STATUS_LINE, UiStatus,
                      UiStatusColor, WHITE);
}

/**
 * @brief 显示扫描到的机台机器码并高亮当前选项。
 * @param 无
 * @retval 无
 */
void DrawDevicePage(void)
{
    uint8_t i;
    uint8_t first;
    uint8_t row;
    char buf[32];

    DrawHeader("设备选择");
    first = WindowStart(SelectedDevice, g_DeviceCount);

    for (row = 0U; row < UI_VISIBLE_ROWS; row++) {
        i = (uint8_t)(first + row);
        if (i >= g_DeviceCount) {
            break;
        }

        sprintf(buf, "%u:%s", (unsigned int)(i + 1U),
                g_Devices[i].machineCode[0] ? g_Devices[i].machineCode : "--");

        lcd_big_show_line((uint8_t)(UI_FIRST_ROW_LINE + row),
                          buf,
                          i == SelectedDevice ? RED : BLACK,
                          i == SelectedDevice ? LGRAY : WHITE);
    }

    lcd_big_show_line(UI_STATUS_LINE, UiStatus,
                      UiStatusColor, WHITE);
}

void DrawPropertyPage(void)
{
    uint8_t i;
    uint8_t first;
    uint8_t row;
    char buf[32];

    DrawHeader("设备设置");
    first = WindowStart(SelectedDeviceMenu, DEVICE_MENU_COUNT);

    for (row = 0U; row < UI_VISIBLE_ROWS; row++) {
        i = (uint8_t)(first + row);
        if (i >= DEVICE_MENU_COUNT) {
            break;
        }

        if (i == DEVICE_MENU_BASIC_INDEX) {
            strcpy(buf, "参数设置");
        } else if (i == DEVICE_MENU_FAULT_INDEX) {
            /*
             * 故障菜单直接显示当前故障码和处理提示。
             * 进入设备时已主动查询一次；按确认键执行清除故障命令。
             */
            FormatFaultText(buf, DeviceFaultCode[SelectedDevice]);
        } else {
            strcpy(buf, "查账");
        }

        lcd_big_show_line((uint8_t)(UI_FIRST_ROW_LINE + row),
                          buf,
                          i == SelectedDeviceMenu ? RED : BLACK,
                          i == SelectedDeviceMenu ? LGRAY : WHITE);
    }

    lcd_big_show_line(UI_STATUS_LINE, UiStatus,
                      UiStatusColor, WHITE);
}

/**
 * @brief 左侧绘制 32px 菜单名称，右侧绘制 32px 数值。
 * @param row 菜单窗口内行号，0~4。
 * @param label 输入的 GBK 菜单标签，不可为空。
 * @param value 输入的 ASCII 数值，可含符号或百分号，不可为空。
 * @param selected 1 选中；0 普通。
 * @retval 无
 */
static void DrawMenuValueRow(uint8_t row, const char *label,
                             const char *value, uint8_t selected)
{
    uint16_t y = (uint16_t)(UI_FIRST_ROW_LINE + row) * LCD_BIG_LINE_STEP; // 像素行。
    uint16_t bg = selected ? LGRAY : WHITE; // RGB565 背景色。
    uint16_t fg = selected ? RED : BLACK; // RGB565 字体颜色。
    uint16_t left = LCD_GetTextPixelWidth32(label) + 6U;
    uint16_t count = (uint16_t)strlen(value);
    uint16_t cellWidth;

    LCD_FillRect(0U, y, LCD_WIDTH, LCD_FONT32_HEIGHT, bg);
    LCD_ShowText32(2U, y, label, fg, bg);
    if (count == 0U || left + 4U >= LCD_WIDTH) return;
    cellWidth = (uint16_t)((LCD_WIDTH - left - 4U) / count);
    if (cellWidth > 32U) cellWidth = 32U;
    LCD_ShowValue32((uint16_t)(LCD_WIDTH - 4U - cellWidth * count),
                    y, value, cellWidth, fg, bg);
}

/**
 * @brief 绘制一项机台 P 参数的名称、当前值和未提交标记。
 * @param index P1~P15 的零基下标；非可见行不绘制。
 * @retval 无
 */
void DrawBasicRow(uint8_t index)
{
    uint8_t first = WindowStart(SelectedProperty, HOST_PARAM_COUNT); // 窗口首行下标。
    uint8_t selected = (index == SelectedProperty); // 当前光标标志。
    int16_t value; // 机台右值。
    uint16_t middle; // 机台中值。
    uint8_t pending; // 编辑后尚未写入主机的标志。
    char label[24]; // P 编号和参数名称，GBK 字符串。
    char valueText[16]; // 显示值及未提交标记，ASCII。

    if (index >= HOST_PARAM_COUNT ||
        index < first || index >= (uint8_t)(first + UI_VISIBLE_ROWS)) {
        return;
    }

    value = selected ? EditValue : DeviceParams[SelectedDevice][index];
    middle = selected ? EditMiddleValue : DeviceParamMiddle[SelectedDevice][index];
    pending = selected && (value != DeviceParams[SelectedDevice][index] ||
                          middle != DeviceParamMiddle[SelectedDevice][index]);
    sprintf(label, "P%u%s", (unsigned int)(index + 1U), s_ParamInfo[index].name);
    if (Host_ParamWireIndex(index) == HOST_WIRE_UNAVAILABLE) {
        DrawMenuValueRow((uint8_t)(index - first), label, "--", selected);
        return;
    }
    if (Host_ParamHasMiddle(index) != 0U) {
        sprintf(valueText, "%u/%d%s", (unsigned int)middle, (int)value,
                pending ? "*" : "");
    } else {
        sprintf(valueText, "%d%s", (int)value, pending ? "*" : "");
    }
    DrawMenuValueRow((uint8_t)(index - first), label, valueText, selected);
}

void DrawBasicCurrentValue(void)
{
    DrawBasicRow(SelectedProperty);
}

void DrawBasicPage(void)
{
    uint8_t i;
    uint8_t first;
    uint8_t row;

    DrawHeader("参数设置");
    first = WindowStart(SelectedProperty, HOST_PARAM_COUNT);

    for (row = 0U; row < UI_VISIBLE_ROWS; row++) {
        i = (uint8_t)(first + row);
        if (i >= HOST_PARAM_COUNT) {
            break;
        }

        DrawBasicRow(i);
    }

    lcd_big_show_line(UI_STATUS_LINE, UiStatus,
                      UiStatusColor, WHITE);
}

/**
 * @brief 绘制 C1~C8 中指定行的机台账目。
 * @param row 机台 C 页的零基下标；非可见行不绘制。
 * @retval 无
 */
static void DrawAccountRow(uint8_t row)
{
    uint8_t first = WindowStart(SelectedAccount, HOST_ACCOUNT_COUNT); // 窗口首行下标。
    char label[24]; // C 编号和账目名称，GBK 字符串。
    char value[16]; // 数值，含负号或百分比单位。

    if (row >= HOST_ACCOUNT_COUNT ||
        row < first || row >= (uint8_t)(first + UI_VISIBLE_ROWS)) {
        return;
    }

    sprintf(label, "C%u%s", (unsigned int)(row + 1U), s_AccountNames[row]);
    if (Host_AccountAvailable(row) == 0U) {
        strcpy(value, "--");
    } else if (row == 2U) {
        sprintf(value, "%ld", (long)(int32_t)AccountData[row]);
    } else if (row == ACCOUNT_RETURN_RATE) {
        sprintf(value, "%lu%%", (unsigned long)AccountData[row]);
    } else {
        sprintf(value, "%lu", (unsigned long)AccountData[row]);
    }
    DrawMenuValueRow((uint8_t)(row - first), label, value, row == SelectedAccount);
}

void DrawAccountPage(void)
{
    uint8_t i;
    uint8_t first;
    uint8_t row;

    DrawHeader("查看账目");
    first = WindowStart(SelectedAccount, HOST_ACCOUNT_COUNT);

    for (row = 0U; row < UI_VISIBLE_ROWS; row++) {
        i = (uint8_t)(first + row);
        if (i >= HOST_ACCOUNT_COUNT) {
            break;
        }

        DrawAccountRow(i);
    }

    lcd_big_show_line(UI_STATUS_LINE, UiStatus,
                      UiStatusColor, WHITE);
}


/**
  * @brief  根据重绘请求刷新当前页面
  * @param  无
  * @retval 无
  */
void Host_RedrawCurrentPage(void)
{
    uint8_t redrawMode;

    if (UiNeedRedraw == UI_REDRAW_NONE) {
        return;
    }

    redrawMode = UiNeedRedraw;
    UiNeedRedraw = UI_REDRAW_NONE;
    UiRedrawFull = (redrawMode == UI_REDRAW_FULL) ? 1U : 0U;

    if (redrawMode == UI_REDRAW_VALUE && UiCurrentPage == UI_BASIC) {
        DrawBasicCurrentValue();
        UiRedrawFull = 1U;
        return;
    }

    switch (UiCurrentPage) {
    case UI_BROADCAST:
        DrawBroadcastPage();
        break;

    case UI_DEVICE_LIST:
        DrawDevicePage();
        break;

    case UI_PROPERTIES:
        DrawPropertyPage();
        break;

    case UI_BASIC:
        DrawBasicPage();
        break;

    case UI_ACCOUNT:
        DrawAccountPage();
        break;

    case UI_INIT:
    default:
        break;
    }

    UiRedrawFull = 1U;
}
