/*
 * integration_sim_test.c -- full handheld logic simulation on PC.
 *
 * Compiles the REAL firmware modules:
 *   host_state.c + host_event.c + host_ui.c + host_protocol.c + host_proc_lcd.c
 * against stub drivers. A scripted "master" answers every radio command exactly
 * like joker-v1 firmware 11230001 (remote_config.c), and the LCD stub records
 * what would be shown on screen, so page navigation, the two-step confirm for
 * P6/P7, EXIT-on-back, account mapping and display content are all asserted.
 *
 * Build (Tests dir):
 *   gcc -std=c99 -Wall -Wextra -finput-charset=GBK -fexec-charset=GBK
 *       -I stub -I ..\User -I ..\Service
 *       integration_sim_test.c ..\Service\host_state.c ..\Service\host_event.c
 *       ..\Service\host_ui.c ..\Service\host_protocol.c ..\Service\host_proc_lcd.c
 *       -o integration_sim_test.exe
 *
 * Source is GBK encoded (Chinese literals); -fexec-charset=GBK keeps string
 * literals in GBK exactly like the ARMCC firmware build, so the real
 * lcd_big_clip_text (2-byte Chinese assumption) behaves identically.
 */
#include <stdio.h>
#include <string.h>
#include "host_app_internal.h"

/* ================= driver stubs ================= */

volatile uint32_t g_TickMs = 0U;
uint8_t g_DeviceCount = 0U;
DeviceInfo g_Devices[MAX_DEVICES];

/* ---- LCD: record text per line ---- */
static char screen[7][96];

void LCD_Clear(uint16_t color)
{
    (void)color;
    memset(screen, 0, sizeof(screen));
}

void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    (void)color;
    if (x == 0U && w == LCD_WIDTH && h == LCD_FONT32_HEIGHT &&
        (y % LCD_BIG_LINE_STEP) == 0U && (y / LCD_BIG_LINE_STEP) < 7U) {
        screen[y / LCD_BIG_LINE_STEP][0] = '\0';
    }
}

static void screen_append(uint16_t y, const char *text)
{
    uint16_t line = (uint16_t)(y / LCD_BIG_LINE_STEP);
    if (line < 7U && text != 0) {
        size_t used = strlen(screen[line]);
        if (used < 90U) {
            strncat(screen[line], text, 90U - used);
        }
    }
}

void LCD_ShowText32(uint16_t x, uint16_t y, const char *text,
                    uint16_t foreground, uint16_t background)
{
    (void)x; (void)foreground; (void)background;
    screen_append(y, text);
}

void LCD_ShowValue32(uint16_t x, uint16_t y, const char *text, uint16_t cellWidth,
                     uint16_t fg, uint16_t bg)
{
    uint16_t line = y / LCD_BIG_LINE_STEP;
    (void)fg; (void)bg;
    if (line >= 7U || y % LCD_BIG_LINE_STEP || cellWidth < 8U || cellWidth > 32U ||
        x + strlen(text) * cellWidth != LCD_WIDTH - 4U ||
        x < LCD_GetTextPixelWidth32(screen[line]) + 6U) {
        printf("FAIL value layout\n");
        return;
    }
    screen_append(y, text);
}

void LCD_ShowString(uint16_t x, uint16_t y, const char *text,
                    uint16_t foreground, uint16_t background)
{
    (void)x; (void)foreground; (void)background;
    screen_append(y, text);
}

uint16_t LCD_GetTextPixelWidth32(const char *text)
{
    uint16_t cells = 0U;
    const uint8_t *p = (const uint8_t *)text;
    if (text == 0) return 0U;
    while (*p != 0U) {
        if (*p < 0x80U) { p++; } else { p += 2; }  /* GBK: 2 bytes per Chinese char */
        cells++;
    }
    return (uint16_t)(cells * 32U);
}

/* ---- keys ---- */
static uint8_t scriptedKey;
uint8_t Key_GetNum(void)
{
    uint8_t k = scriptedKey;
    scriptedKey = 0U;
    return k;
}
uint8_t Key_GetRaw(void) { return 0U; }

/* ---- scripted master ---- */
static uint16_t m_mid[APP_PARAM_COUNT];
static uint16_t m_right[APP_PARAM_COUNT];
static uint32_t m_account[APP_ACCOUNT_COUNT];
static uint8_t m_fault = 5U;
static uint8_t m_jackpot_editable = 1U;

static struct { uint8_t data[32]; uint8_t len; } rxq[24];
static uint8_t rxq_head, rxq_count;

static uint8_t last_tx_type;
static uint8_t last_tx_payload[APP_FRAME_MAX_PAYLOAD];
static uint8_t last_tx_plen;
static int tx_count;

static uint16_t sim_crc16(const uint8_t *data, uint8_t len)
{
    uint16_t crc = 0xFFFFU;
    uint8_t bit;
    while (len != 0U) {
        crc ^= (uint16_t)(*data++);
        for (bit = 0U; bit < 8U; bit++) {
            crc = (crc & 1U) ? (uint16_t)((crc >> 1) ^ 0xA001U) : (uint16_t)(crc >> 1);
        }
        len--;
    }
    return crc;
}

static void queue_frame(uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t plen)
{
    uint8_t *f;
    uint16_t crc;
    if (rxq_count >= 24U) return;
    f = rxq[(rxq_head + rxq_count) % 24U].data;
    f[0] = APP_FRAME_SOF; f[1] = type; f[2] = seq; f[3] = plen;
    memcpy(&f[4], payload, plen);
    crc = sim_crc16(f, (uint8_t)(4U + plen));
    f[4U + plen] = (uint8_t)crc;
    f[5U + plen] = (uint8_t)(crc >> 8);
    rxq[(rxq_head + rxq_count) % 24U].len = (uint8_t)(plen + 6U);
    rxq_count++;
}

static void master_answer(uint8_t seq, const uint8_t *p, uint8_t plen)
{
    uint8_t cmd = p[0];
    uint8_t i;

    if (cmd == APP_CMD_GET_PARAMS && plen == 1U) {
        for (i = 0U; i < APP_PARAM_PART_COUNT; i++) {
            uint8_t pkt[20];
            uint8_t start = (uint8_t)(i * 4U);
            uint8_t count = (uint8_t)(APP_PARAM_COUNT - start);
            uint8_t j, off = 4U;
            if (count > 4U) count = 4U;
            pkt[0] = APP_RSP_PARAMS; pkt[1] = i; pkt[2] = start; pkt[3] = count;
            for (j = 0U; j < count; j++) {
                pkt[off++] = (uint8_t)(m_mid[start + j] & 0xFFU);
                pkt[off++] = (uint8_t)(m_mid[start + j] >> 8);
                pkt[off++] = (uint8_t)(m_right[start + j] & 0xFFU);
                pkt[off++] = (uint8_t)(m_right[start + j] >> 8);
            }
            queue_frame(APP_RSP_PARAMS, seq, pkt, off);
        }
        return;
    }
    if (cmd == APP_CMD_GET_ACCOUNT && plen == 1U) {
        for (i = 0U; i < APP_ACCOUNT_PART_COUNT; i++) {
            uint8_t pkt[20];
            uint8_t start = (uint8_t)(i * 4U);
            uint8_t count = (uint8_t)(APP_ACCOUNT_COUNT - start);
            uint8_t j, off = 4U;
            if (count > 4U) count = 4U;
            pkt[0] = APP_RSP_ACCOUNT; pkt[1] = i; pkt[2] = start; pkt[3] = count;
            for (j = 0U; j < count; j++) {
                uint32_t v = m_account[start + j];
                pkt[off++] = (uint8_t)v;
                pkt[off++] = (uint8_t)(v >> 8);
                pkt[off++] = (uint8_t)(v >> 16);
                pkt[off++] = (uint8_t)(v >> 24);
            }
            queue_frame(APP_RSP_ACCOUNT, seq, pkt, off);
        }
        return;
    }
    if (cmd == APP_CMD_GET_FAULT && plen == 1U) {
        uint8_t rsp[3];
        rsp[0] = APP_RSP_FAULT; rsp[1] = APP_STATUS_OK; rsp[2] = m_fault;
        queue_frame(APP_RSP_FAULT, seq, rsp, 3U);
        return;
    }
    if (cmd == APP_CMD_CLEAR_FAULT && plen == 1U) {
        uint8_t rsp[2];
        m_fault = 0U;
        rsp[0] = APP_RSP_CLEAR_FAULT; rsp[1] = APP_STATUS_OK;
        queue_frame(APP_RSP_CLEAR_FAULT, seq, rsp, 2U);
        return;
    }
    if (cmd == APP_CMD_SET_PARAM && plen == 6U) {
        uint8_t idx = p[1];
        uint16_t mid = (uint16_t)(p[2] | ((uint16_t)p[3] << 8));
        uint16_t right = (uint16_t)(p[4] | ((uint16_t)p[5] << 8));
        uint8_t status = APP_STATUS_OK;
        uint8_t rsp[3];
        if (idx >= APP_PARAM_COUNT) {
            status = APP_STATUS_BAD_PARAM;
        } else if (idx == 13U) {
            if (mid > 30U || right > 30U) status = APP_STATUS_BAD_VALUE;
        } else if (idx == 8U) {
            if (mid < 1U || mid > 99U || right < 1U || right > 99U)
                status = APP_STATUS_BAD_VALUE;
        } else if (idx == 12U) {
            if (mid>1U || right>7U) status=APP_STATUS_BAD_VALUE;
        } else if (mid != APP_PARAM_VALUE_UNUSED) {
            status = APP_STATUS_BAD_VALUE;
        } else if ((idx == 10U) && m_jackpot_editable == 0U) {
            status = APP_STATUS_FAILED;
        } else {
            switch (idx) {
            case 0U: if (right < 1U || right > 4U) status = APP_STATUS_BAD_VALUE; break;
            case 1U: case 2U: if (right<1U || right>10U) status=APP_STATUS_BAD_VALUE; break;
            case 3U: if (right<80U || right>99U) status=APP_STATUS_BAD_VALUE; break;
            case 4U: if (right<1U || right>50U) status=APP_STATUS_BAD_VALUE; break;
            case 5U: case 6U: case 9U: case 14U: if (right>1U) status=APP_STATUS_BAD_VALUE; break;
            case 7U: if (right<1U || right>20U) status=APP_STATUS_BAD_VALUE; break;
            case 11U: if (right<1U || right>5U) status=APP_STATUS_BAD_VALUE; break;
            case 10U:
                if (right < 30U || right > 100U || (right % 10U) != 0U)
                    status = APP_STATUS_BAD_VALUE;
                break;
            default: status = APP_STATUS_BAD_PARAM; break;
            }
        }
        if (status == APP_STATUS_OK) {
            m_mid[idx] = mid;
            m_right[idx] = right;
            if (idx == 5U || idx == 6U) m_right[idx] = 0U; /* one-shot auto reset */
        }
        rsp[0] = APP_RSP_SET_PARAM; rsp[1] = idx; rsp[2] = status;
        queue_frame(APP_RSP_SET_PARAM, seq, rsp, 3U);
        return;
    }
    if (cmd == APP_CMD_EXIT && plen == 1U) {
        uint8_t rsp[2];
        rsp[0] = APP_RSP_EXIT; rsp[1] = APP_STATUS_OK;
        queue_frame(APP_RSP_EXIT, seq, rsp, 2U);
        return;
    }
    /* HEARTBEAT: acknowledged, no reply */
}

uint8_t NRF24L01_MasterSend(uint8_t deviceIndex, uint8_t *data, uint8_t len)
{
    uint8_t plen;
    uint16_t crc;
    (void)deviceIndex;
    if (len < 6U || data[0] != APP_FRAME_SOF) return 0U;
    plen = data[3];
    if (plen == 0U || plen > APP_FRAME_MAX_PAYLOAD || len != plen + 6U) return 0U;
    crc = sim_crc16(data, (uint8_t)(4U + plen));
    if (crc != (uint16_t)(data[4U + plen] | ((uint16_t)data[5U + plen] << 8)))
        return 0U;
    if (data[1] != data[4]) return 0U;
    last_tx_type = data[1];
    last_tx_plen = plen;
    memcpy(last_tx_payload, &data[4], plen);
    tx_count++;
    master_answer(data[2], &data[4], plen);
    return 1U;
}

uint8_t NRF24L01_MasterRecv(uint8_t *deviceIndex, uint8_t *data,
                            uint8_t capacity, uint8_t *len)
{
    if (rxq_count == 0U) return 0U;
    if (capacity < rxq[rxq_head].len) return 0U;
    memcpy(data, rxq[rxq_head].data, rxq[rxq_head].len);
    *len = rxq[rxq_head].len;
    *deviceIndex = 0U;
    rxq_head = (uint8_t)((rxq_head + 1U) % 24U);
    rxq_count--;
    return 1U;
}

uint8_t NRF24L01_IRQ_Pending(void) { return (rxq_count > 0U) ? 1U : 0U; }
uint8_t NRF24L01_WaitIRQ(uint16_t timeoutMs)
{
    g_TickMs += timeoutMs;
    return (rxq_count > 0U) ? 1U : 0U;
}
void Delay_ms(uint32_t ms) { g_TickMs += ms; }

static uint8_t m_code_broadcast = 1U; // 1 模拟带机器码扩展的应答，0 模拟旧应答。

/**
 * @brief 构造扫描结果并调用固件相同的机器码解包逻辑。
 * @param timeoutMs 模拟扫描窗口，单位为毫秒，桩不消耗等待时间。
 * @retval 1 台可连接的模拟主机。
 */
uint8_t NRF24L01_MasterDiscover(uint16_t timeoutMs)
{
    uint8_t response[PACKET_SIZE] = {0U}; // 模拟主机发现应答，32 字节。
    (void)timeoutMs;
    g_DeviceCount = 1U;
    memset(&g_Devices[0], 0, sizeof(g_Devices[0]));
    g_Devices[0].isActive = 1U;
    g_Devices[0].index = 0U;
    memset(g_Devices[0].id, 0xE7, DEVICE_ID_LEN);
    response[0] = 0x02U;
    if (m_code_broadcast != 0U) {
        response[11] = 0x4EU;
        response[12] = 1U;
        memcpy(&response[13], "143-001", MACHINE_CODE_LEN);
    }
    NRF24L01_DecodeMachineCode(g_Devices[0].machineCode, response);
    return 1U;
}

/* ================= test helpers ================= */

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("PASS  %s\n", msg); } \
    else { printf("FAIL  %s\n", msg); failures++; } \
} while (0)

static void press(uint8_t key)
{
    scriptedKey = key;
    Host_CaptureKeyEvent();
    lcd_proc();
}

static int screen_has(const char *text)
{
    int i;
    for (i = 0; i < 7; i++) {
        if (strstr(screen[i], text) != 0) return 1;
    }
    return 0;
}

static void master_init(void)
{
    static const uint16_t mid_def[APP_PARAM_COUNT] = {
        0xFFFFU,0xFFFFU,0xFFFFU,0xFFFFU,0xFFFFU,0xFFFFU,
        0xFFFFU,0xFFFFU,10U,0xFFFFU,0xFFFFU,0xFFFFU,0U,2U,0xFFFFU
    };
    static const uint16_t right_def[APP_PARAM_COUNT] = {
        1U,1U,8U,96U,35U,0U,0U,10U,1U,1U,30U,3U,0U,10U,1U
    };
    static const uint32_t acc_def[APP_ACCOUNT_COUNT] = {
        100000UL,104000UL,(uint32_t)(int32_t)-4000,1234UL,77UL,1000UL,960UL,96UL
    };
    memcpy(m_mid, mid_def, sizeof(m_mid));
    memcpy(m_right, right_def, sizeof(m_right));
    memcpy(m_account, acc_def, sizeof(m_account));
}

int main(void)
{
    int tx_before;

    master_init();
    Host_EnterPage(UI_BROADCAST);
    lcd_proc();

    /* S1: scan and connect */
    press(7U);
    CHECK(UiCurrentPage == UI_DEVICE_LIST, "S1 scan -> device list");
    CHECK(screen_has("1:143-001") && !screen_has("E7E7E7E7"),
          "S1 device list displays machine code instead of chip-derived ID");
    CHECK(DeviceParamParts[0] == MakePartMask(APP_PARAM_PART_COUNT),
          "S1 param 4-part mask complete");
    CHECK(DeviceParams[0][3] == 96, "S1 P4 factory value 96 from master");
    CHECK(strcmp(UiStatus, "K7:选中") == 0, "S1 status hint K7:选中");

    /* S2: open device -> properties menu, fault fetched */
    press(7U);
    CHECK(UiCurrentPage == UI_PROPERTIES, "S2 open -> properties menu");
    CHECK(DeviceFaultCode[0] == 5U, "S2 fault code fetched (E05)");
    CHECK(screen_has("故障:E05查卡币"), "S2 fault row shows code + hint");

    /* S3: enter parameter page */
    press(7U);
    CHECK(UiCurrentPage == UI_BASIC, "S3 enter parameter page");
    CHECK(screen_has("P1出奖模式"), "S3 P1 label rendered");
    press(4U);
    CHECK(screen_has("P2一币几分"), "S3 P2 label");
    press(3U); press(7U);
    CHECK(m_right[1]==2U,"S3 P2 saved");
    press(4U); press(3U); press(7U);
    CHECK(m_right[2]==9U,"S3 P3 redemption ratio above 5 saved");
    press(4U);                          /* P3 -> P4 */
    CHECK(SelectedProperty == 3U, "S4 cursor on P4");
    CHECK(strcmp(UiStatus, "可改:80-99") == 0, "S4 range hint for P4");
    press(3U);                          /* 96 -> 97 */
    CHECK(EditValue == 97, "S4 edit value 97");
    CHECK(screen_has("97*"), "S4 pending-write star shown");
    tx_before = tx_count;
    press(7U);
    CHECK(tx_count == tx_before + 1 && last_tx_type == APP_CMD_SET_PARAM &&
          last_tx_payload[1] == 3U && last_tx_payload[4] == 97U,
          "S4 SET_PARAM idx3 right97 sent");
    CHECK(strcmp(UiStatus, "写入成功") == 0, "S4 status 写入成功");
    CHECK(screen_has("97") && !screen_has("97*"),
          "S4 star cleared after write");
    CHECK(m_right[3] == 97U, "S4 master store updated");

    /* S5: P6 clear-account two-step confirm */
    press(4U); press(4U);              /* P4 -> P6 */
    CHECK(SelectedProperty == 5U, "S5 cursor on P6");
    press(3U);                          /* 0 -> 1 */
    tx_before = tx_count;
    press(7U);
    CHECK(ConfirmPending == 1U, "S5 first K7 arms confirm");
    CHECK(tx_count == tx_before, "S5 first K7 sends nothing");
    CHECK(strcmp(UiStatus, "K7确认清账") == 0, "S5 confirm prompt shown");
    press(7U);
    CHECK(ConfirmPending == 0U && tx_count == tx_before + 1 &&
          last_tx_type == APP_CMD_SET_PARAM &&
          last_tx_payload[1] == 5U && last_tx_payload[4] == 1U,
          "S5 second K7 sends SET_PARAM idx5 right1");
    CHECK(strcmp(UiStatus, "清账已发送") == 0, "S5 status 清账已发送");
    CHECK(DeviceParams[0][5] == 0, "S5 local P6 cache reset to 0");

    /* S6: moving cursor cancels confirm */
    press(3U);                          /* P6: 0 -> 1 */
    press(7U);                          /* arm */
    CHECK(ConfirmPending == 1U, "S6 confirm armed again");
    press(4U);                          /* move to P7 */
    CHECK(ConfirmPending == 0U, "S6 cursor move cancels confirm");

    /* S7: confirm timeout cancels */
    press(1U);                          /* back to P6 */
    press(3U);                          /* 0 -> 1 */
    press(7U);                          /* arm */
    CHECK(ConfirmPending == 1U, "S7 confirm armed");
    g_TickMs += CONFIRM_TIMEOUT_MS + 100U;
    lcd_proc();
    CHECK(ConfirmPending == 0U, "S7 timeout cancels confirm");

    /* S8: 从机台 P 页写入现有主机协议中的对应参数。 */
    {
        static const uint8_t pages[] = {1,3,5,8,9,10,11,12,13,14,15};
        static const uint8_t slots[] = {0,2,4,7,8,9,10,11,12,13,14};
        static const uint16_t middle[] = {65535,65535,65535,65535,11,65535,65535,65535,1,3,65535};
        static const uint8_t right[] = {2,10,36,11,2,0,40,4,1,11,0};
        size_t k; // 写入用例下标。
        for (k = 0; k < sizeof(pages); ++k) {
            uint8_t index = (uint8_t)(pages[k] - 1U); // 机台参数下标。
            while (SelectedProperty != index) press(4U);
            if (middle[k] != 0xFFFFU) {
                press(5U);
                CHECK(SelectedParamField == PARAM_FIELD_MIDDLE, "S8 K5 selects middle");
                press(3U);
                press(5U);
            }
            press((right[k] >= (uint16_t)EditValue) ? 3U : 2U);
            press(7U);
            CHECK(last_tx_type == APP_CMD_SET_PARAM && last_tx_payload[1] == slots[k],
                  "S8 correct wire index for the selected machine page");
            CHECK(m_mid[slots[k]] == middle[k] && m_right[slots[k]] == right[k],
                  "S8 paired parameter changed on master");
        }
    }

    /* S9: P11 公共彩金门槛仍执行机台联机写入限制。 */
    m_jackpot_editable = 0U;
    while (SelectedProperty != PARAM_JACKPOT_GROW) press(1U);
    press(7U);
    CHECK(strcmp(UiStatus, "仅主机可改") == 0, "S9 P11 blocked on network slave");
    m_jackpot_editable = 1U;

    /* S10: back navigation sends EXIT */
    press(6U);
    CHECK(UiCurrentPage == UI_PROPERTIES, "S10 back -> properties");
    press(6U);
    CHECK(UiCurrentPage == UI_DEVICE_LIST, "S10 back -> device list");
    CHECK(last_tx_type == APP_CMD_EXIT && last_tx_plen == 1U,
          "S10 EXIT command sent on leave");

    /* S11: account page */
    press(7U);                          /* open device again */
    CHECK(!screen_has("时间设置"), "S11 no time setup menu");
    press(4U); press(4U);              /* menu -> 查账 */
    CHECK(SelectedDeviceMenu == DEVICE_MENU_ACCOUNT_INDEX, "S11 menu on 查账");
    press(7U);
    CHECK(UiCurrentPage == UI_ACCOUNT, "S11 enter account page");
    CHECK(AccountParts == MakePartMask(APP_ACCOUNT_PART_COUNT),
          "S11 account 4-part mask complete");
    CHECK(screen_has("C3机器赢币") && screen_has("-4000"),"S11 signed C3");
    CHECK(screen_has("C4吐彩票数") && screen_has("1234"),"S11 tickets");
    CHECK(screen_has("C5吐卡数") && screen_has("77"),"S11 cards");
    CHECK(AccountData[5]==1000U && AccountData[6]==960U,"S11 epoch totals");

    /* S12: 机台最后一项是 C8，从这里可直接重读。 */
    press(1U);
    CHECK(SelectedAccount == 7U, "S12 C1 wraps to C8");
    CHECK(screen_has("C8返奖率") && screen_has("96%"), "S12 C8 percentage");
    CHECK(!screen_has("时间"), "S12 no time row");

    /* S13: account refresh with K7 */
    tx_before = tx_count;
    press(7U);
    CHECK(tx_count > tx_before && last_tx_type == APP_CMD_GET_ACCOUNT,
          "S13 K7 re-fetches account");
    CHECK(strcmp(UiStatus, "已重读") == 0, "S13 status 已重读");
    CHECK(screen_has("C8返奖率") && screen_has("96%"),
          "S13 C8 rate with percent rendered");

    /* S14: clear fault from menu */
    press(6U);                          /* -> properties */
    press(1U);                          /* menu 2 -> menu 1 (fault) */
    CHECK(SelectedDeviceMenu == DEVICE_MENU_FAULT_INDEX, "S14 menu on fault");
    press(7U);
    CHECK(strcmp(UiStatus, "故障已清") == 0, "S14 status 故障已清");
    CHECK(DeviceFaultCode[0] == 0U, "S14 fault code cleared");
    CHECK(screen_has("故障:无"), "S14 fault row shows 故障:无");

    /* 模拟重新扫描到不带机器码扩展的主机。 */
    press(6U);                         /* 设备列表 */
    press(6U);                         /* 扫描页 */
    m_code_broadcast = 0U;
    press(7U);
    CHECK(UiCurrentPage == UI_DEVICE_LIST && screen_has("1:--") &&
          !screen_has("143-001") && !screen_has("E7E7E7E7"),
          "rescan displays an empty code without stale label or radio ID");

    printf("\n%s (%d failure(s))\n",
           failures == 0 ? "ALL INTEGRATION TESTS PASSED" : "INTEGRATION TESTS FAILED",
           failures);
    return failures == 0 ? 0 : 1;
}