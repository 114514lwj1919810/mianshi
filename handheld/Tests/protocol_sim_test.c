/*
 * protocol_sim_test.c  --  PC-side simulation test for the handheld radio protocol.
 *
 * It compiles the REAL handheld Service/host_protocol.c against stub headers,
 * then feeds it frames built exactly like the master firmware 11230001
 * (joker-v1 Service/Src/remote_config.c) builds them:
 *   - parameter snapshot: 12 items, 3 packets of 4
 *   - account snapshot:   14 items, 4 packets (4/4/4/2)
 *   - SET_PARAM payload:  cmd,index,middle_u16,right_u16
 *   - EXIT command 0x18 / response 0x98
 *
 * Build (from the folder containing this file):
 *   gcc -std=c99 -Wall -Wextra -finput-charset=GBK ^
 *       -I stub -I "..\User" -I "..\Service" ^
 *       protocol_sim_test.c "..\Service\host_protocol.c" -o protocol_sim_test.exe
 *
 * ASCII-only source on purpose: project sources are GBK encoded.
 */
#include <stdio.h>
#include <string.h>
#include "host_app_internal.h"

/* defined in the real host_protocol.c, not listed in the internal header */
uint8_t DecodeParameterPacket(uint8_t deviceIndex,
                              const uint8_t *payload,
                              uint8_t payloadLen);
uint8_t DecodeAccountPacket(const uint8_t *payload, uint8_t payloadLen);

/* ---- globals referenced by host_protocol.c ---- */
volatile uint32_t g_TickMs = 0U;
uint8_t g_DeviceCount = 1U;
DeviceInfo g_Devices[MAX_DEVICES];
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
uint8_t SelectedDevice;

/* ---- driver stubs (never exercised by the pure-frame tests) ---- */
uint8_t NRF24L01_IRQ_Pending(void) { return 0U; }
uint8_t NRF24L01_WaitIRQ(uint16_t timeoutMs) { (void)timeoutMs; return 0U; }
uint8_t NRF24L01_MasterSend(uint8_t deviceIndex, uint8_t *data, uint8_t len)
{ (void)deviceIndex; (void)data; (void)len; return 0U; }
uint8_t NRF24L01_MasterRecv(uint8_t *deviceIndex, uint8_t *data,
                            uint8_t capacity, uint8_t *len)
{ (void)deviceIndex; (void)data; (void)capacity; (void)len; return 0U; }
void Delay_ms(uint32_t ms) { (void)ms; }

/* helpers from host_state.c / host_event.c needed by host_protocol.c;
 * Host_ParamHasMiddle mirrors the real implementation exactly. */
void Host_CaptureKeyEvent(void) {}
uint8_t Host_ParamHasMiddle(uint8_t index)
{
    return (index == PARAM_NETWORK || index == PARAM_VOLUME || index == PARAM_CARD_RATIO) ? 1U : 0U;
}

/* ---- master-side frame builder, mirrors Remote_BuildFrame/Remote_Crc16 ---- */
static uint16_t master_crc16(const uint8_t *data, uint8_t len)
{
    uint16_t crc = 0xFFFFU;
    uint8_t bit;
    while (len != 0U) {
        crc ^= (uint16_t)(*data++);
        for (bit = 0U; bit < 8U; bit++) {
            if ((crc & 0x0001U) != 0U) crc = (uint16_t)((crc >> 1) ^ 0xA001U);
            else crc >>= 1;
        }
        len--;
    }
    return crc;
}

static uint8_t master_build_frame(uint8_t type, uint8_t seq,
                                  const uint8_t *payload, uint8_t payloadLen,
                                  uint8_t *frame, uint8_t *frameLen)
{
    uint16_t crc;
    uint8_t total;
    if (payloadLen > APP_FRAME_MAX_PAYLOAD) return 0U;
    total = (uint8_t)(payloadLen + APP_FRAME_OVERHEAD);
    frame[0] = APP_FRAME_SOF;
    frame[1] = type;
    frame[2] = seq;
    frame[3] = payloadLen;
    if (payloadLen != 0U) memcpy(&frame[4], payload, payloadLen);
    /* master Remote_BuildFrame: CRC covers SOF+type+seq+len+payload (4+len bytes) */
    crc = master_crc16(frame, (uint8_t)(payloadLen + 4U));
    frame[4U + payloadLen] = (uint8_t)(crc & 0xFFU);
    frame[5U + payloadLen] = (uint8_t)(crc >> 8);
    *frameLen = total;
    return 1U;
}

/* master Remote_FillParameterItem for firmware 11230001, test values */
static void master_fill_param(uint8_t index, uint16_t *middle, uint16_t *right)
{
    static const uint16_t mid[APP_PARAM_COUNT] = {
        0xFFFFU,0xFFFFU,0xFFFFU,0xFFFFU,0xFFFFU,0xFFFFU,
        0xFFFFU,0xFFFFU,10U,0xFFFFU,0xFFFFU,0xFFFFU,0U,2U,0xFFFFU
    };
    static const uint16_t rgt[APP_PARAM_COUNT] = {
        1U,1U,8U,99U,35U,0U,0U,10U,1U,1U,30U,3U,0U,10U,1U
    };
    *middle = mid[index];
    *right = rgt[index];
}

static uint8_t master_send_params(uint8_t seq, uint8_t frames[][APP_FRAME_MAX_LEN],
                                  uint8_t lens[])
{
    uint8_t part;
    for (part = 0U; part < APP_PARAM_PART_COUNT; part++) {
        uint8_t payload[APP_PARAM_PACKET_LEN];
        uint8_t i;
        uint8_t start = (uint8_t)(part * APP_PARAMS_PER_PACKET);
        uint8_t count = (uint8_t)(APP_PARAM_COUNT - start);
        uint8_t offset = 4U;
        if (count > APP_PARAMS_PER_PACKET) count = APP_PARAMS_PER_PACKET;
        payload[0] = APP_RSP_PARAMS;
        payload[1] = part;
        payload[2] = start;
        payload[3] = count;
        for (i = 0U; i < count; i++) {
            uint16_t m, r;
            master_fill_param((uint8_t)(start + i), &m, &r);
            payload[offset++] = (uint8_t)(m & 0xFFU);
            payload[offset++] = (uint8_t)(m >> 8);
            payload[offset++] = (uint8_t)(r & 0xFFU);
            payload[offset++] = (uint8_t)(r >> 8);
        }
        if (master_build_frame(APP_RSP_PARAMS, seq, payload, offset,
                               frames[part], &lens[part]) == 0U) return 0U;
    }
    return 1U;
}

static const uint32_t master_account[APP_ACCOUNT_COUNT] = {
        100000UL,104000UL,(uint32_t)(int32_t)-4000,1234UL,77UL,1000UL,960UL,96UL
    };

static uint8_t master_send_account(uint8_t seq, uint8_t frames[][APP_FRAME_MAX_LEN],
                                   uint8_t lens[])
{
    uint8_t part;
    for (part = 0U; part < APP_ACCOUNT_PART_COUNT; part++) {
        uint8_t payload[4U + APP_ACCOUNT_PER_PACKET * 4U];
        uint8_t i;
        uint8_t start = (uint8_t)(part * APP_ACCOUNT_PER_PACKET);
        uint8_t count = (uint8_t)(APP_ACCOUNT_COUNT - start);
        uint8_t offset = 4U;
        if (count > APP_ACCOUNT_PER_PACKET) count = APP_ACCOUNT_PER_PACKET;
        payload[0] = APP_RSP_ACCOUNT;
        payload[1] = part;
        payload[2] = start;
        payload[3] = count;
        for (i = 0U; i < count; i++) {
            uint32_t v = master_account[start + i];
            payload[offset++] = (uint8_t)(v & 0xFFU);
            payload[offset++] = (uint8_t)((v >> 8) & 0xFFU);
            payload[offset++] = (uint8_t)((v >> 16) & 0xFFU);
            payload[offset++] = (uint8_t)((v >> 24) & 0xFFU);
        }
        if (master_build_frame(APP_RSP_ACCOUNT, seq, payload, offset,
                               frames[part], &lens[part]) == 0U) return 0U;
    }
    return 1U;
}

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("PASS  %s\n", msg); } \
    else { printf("FAIL  %s\n", msg); failures++; } \
} while (0)

int main(void)
{
    uint8_t frames[8][APP_FRAME_MAX_LEN];
    uint8_t lens[8];
    uint8_t payload[APP_FRAME_MAX_PAYLOAD];
    uint8_t payloadLen;
    uint8_t frame[APP_FRAME_MAX_LEN];
    uint8_t frameLen;
    uint8_t seq = 0x5AU;
    uint8_t i;

    CHECK(APP_PARAM_COUNT == 15 && APP_PARAM_PART_COUNT == 4,
          "protocol constants: 15 wire params / 4 parts");
    CHECK(APP_ACCOUNT_COUNT == 8 && APP_ACCOUNT_PART_COUNT == 2,
          "protocol constants: 8 wire accounts / 2 parts");
    CHECK(APP_PARAM_PACKET_LEN == 20 &&
          APP_PARAM_PACKET_LEN + APP_FRAME_OVERHEAD <= PACKET_SIZE,
          "param packet fits nRF 32-byte payload");

    /* 1. master parameter snapshot -> handheld decode */
    memset(DeviceParamParts, 0, sizeof(DeviceParamParts));
    CHECK(master_send_params(seq, frames, lens) != 0U, "master built 4 param frames");
    for (i = 0U; i < APP_PARAM_PART_COUNT; i++) {
        payloadLen = 0U;
        if (App_ParseFrame(frames[i], lens[i], APP_RSP_PARAMS, seq,
                           payload, &payloadLen) == 0U ||
            DecodeParameterPacket(0U, payload, payloadLen) == 0U) {
            CHECK(0, "handheld decoded param part");
            return 1;
        }
    }
    CHECK(DeviceParamParts[0] == MakePartMask(APP_PARAM_PART_COUNT),
          "param part mask complete after 3 packets");
    {
        static const uint8_t expected_wire[] = {
            0U,1U,2U,3U,4U,5U,6U,7U,8U,9U,10U,11U,12U,13U,14U};
        uint8_t matches = 1U; // 各显示页的参数映射是否正确。
        for (i = 0U; i < HOST_PARAM_COUNT; i++) {
            uint8_t slot = Host_ParamWireIndex(i); // 接收协议下标。
            if (slot != expected_wire[i]) matches = 0U;
            if (slot != HOST_WIRE_UNAVAILABLE) {
                uint16_t middle, right; // 对应协议项的中值及右值。
                master_fill_param(slot, &middle, &right);
                if (DeviceParamMiddle[0][i] != middle ||
                    (uint16_t)DeviceParams[0][i] != right) matches = 0U;
            }
        }
        CHECK(matches, "all P1-P15 page mappings match the physical menu");
        CHECK(DeviceParams[0][2] == 8 && DeviceParams[0][3] == 99,
              "local values above the remote write limits remain readable");
    }

    /* 2. master account snapshot -> handheld decode */
    AccountParts = 0U;
    memset(AccountData, 0, sizeof(AccountData));
    CHECK(master_send_account(seq, frames, lens) != 0U, "master built 2 account frames");
    for (i = 0U; i < APP_ACCOUNT_PART_COUNT; i++) {
        payloadLen = 0U;
        if (App_ParseFrame(frames[i], lens[i], APP_RSP_ACCOUNT, seq,
                           payload, &payloadLen) == 0U ||
            DecodeAccountPacket(payload, payloadLen) == 0U) {
            CHECK(0, "handheld decoded account part");
            return 1;
        }
    }
    CHECK(AccountParts == MakePartMask(APP_ACCOUNT_PART_COUNT),
          "account part mask complete after 4 packets");
    {
        static const uint8_t expected[] = {1U,1U,1U,1U,1U,1U,1U,1U};
        uint8_t matches = 1U; // 账目页可读状态是否与主机一致。
        for (i = 0U; i < HOST_ACCOUNT_COUNT; i++) {
            if (Host_AccountAvailable(i) != expected[i]) matches = 0U;
        }
        CHECK(matches, "C1-C8 visibility matches the available wire data");
        CHECK(memcmp(AccountData,master_account,sizeof(master_account)) == 0,"all 8 values including signed C3");
    }

    /* 3. handheld SET_PARAM frame -> master-side parse */
    {
        uint8_t req[APP_SET_PARAM_PAYLOAD_LEN];
        req[0] = APP_CMD_SET_PARAM;
        req[1] = 13U;            /* P14 volume */
        req[2] = 2U; req[3] = 0U;   /* middle = 2 */
        req[4] = 10U; req[5] = 0U;  /* right = 10 */
        CHECK(App_BuildFrame(APP_CMD_SET_PARAM, seq, req, sizeof(req),
                             frame, &frameLen) != 0U && frameLen == 12U,
              "SET_PARAM frame built, len=12");
        CHECK(frame[0] == APP_FRAME_SOF && frame[1] == APP_CMD_SET_PARAM &&
              frame[2] == seq && frame[3] == 6U &&
              master_crc16(frame, 10U) ==
                  (uint16_t)(frame[10] | ((uint16_t)frame[11] << 8)),
              "SET_PARAM frame CRC valid for master parser");
    }

    /* 4. EXIT command and response */
    {
        uint8_t req[1];
        uint8_t rsp[2];
        req[0] = APP_CMD_EXIT;
        CHECK(App_BuildFrame(APP_CMD_EXIT, seq, req, 1U, frame, &frameLen) != 0U &&
              frameLen == 7U, "EXIT frame built, len=7");
        rsp[0] = APP_RSP_EXIT;
        rsp[1] = APP_STATUS_OK;
        CHECK(master_build_frame(APP_RSP_EXIT, seq, rsp, 2U, frame, &frameLen) != 0U,
              "master built EXIT response");
        payloadLen = 0U;
        CHECK(App_ParseFrame(frame, frameLen, APP_RSP_EXIT, seq,
                             payload, &payloadLen) != 0U &&
              payloadLen == 2U && payload[0] == APP_RSP_EXIT &&
              payload[1] == APP_STATUS_OK, "handheld parsed EXIT response");
    }

    /* 5. corrupted frame must be rejected */
    (void)master_send_params(seq, frames, lens);
    frames[0][5] ^= 0x01U;
    payloadLen = 0U;
    CHECK(App_ParseFrame(frames[0], lens[0], APP_RSP_PARAMS, seq,
                         payload, &payloadLen) == 0U,
          "corrupted frame rejected by CRC");

    /* 6. wrong sequence must be rejected */
    (void)master_send_params(seq, frames, lens);
    payloadLen = 0U;
    CHECK(App_ParseFrame(frames[0], lens[0], APP_RSP_PARAMS, (uint8_t)(seq + 1U),
                         payload, &payloadLen) == 0U,
          "wrong sequence rejected");

    /* 验证现有主机发送的第三包及不可写页。 */
    (void)master_send_params(seq, frames, lens);
    CHECK(lens[3] == 22U, "final parameter frame carries three items");
    CHECK(App_ParseFrame(frames[3], lens[3], APP_RSP_PARAMS, seq,
                         payload, &payloadLen) != 0U, "final frame parses");
    payload[2] = 7U;
    CHECK(DecodeParameterPacket(0U, payload, payloadLen) == 0U,
          "misaligned parameter part is rejected");
    CHECK(WriteParameter(15U, 0xFFFFU, 1U) != APP_OP_OK,
          "invalid P16 cannot send a write");

    /* 从同一接收缓冲区重新解码，确认异常应答不会沿用上次机器码。 */
    {
        uint8_t response[PACKET_SIZE] = {0U}; // 32 字节无线发现响应。
        char code[MACHINE_CODE_LEN + 1U]; // 7 个字符和终止符。
        response[0] = 0x02U;
        response[11] = 0x4EU;
        response[12] = 1U;
        memcpy(&response[13], "007-001", MACHINE_CODE_LEN);
        NRF24L01_DecodeMachineCode(code, response);
        CHECK(strcmp(code, "007-001") == 0, "valid machine code preserves the leading zeros");
        response[16] = '0';
        NRF24L01_DecodeMachineCode(code, response);
        CHECK(code[0] == '\0', "machine code requires the separator");
        response[16] = '-';
        response[19] = 'Z';
        NRF24L01_DecodeMachineCode(code, response);
        CHECK(code[0] == '\0', "machine code requires numeric characters");
        response[19] = '1';
        response[12] = 2U;
        NRF24L01_DecodeMachineCode(code, response);
        CHECK(code[0] == '\0', "unsupported machine code version is ignored");
        response[12] = 1U;
        response[11] = 0U;
        NRF24L01_DecodeMachineCode(code, response);
        CHECK(code[0] == '\0', "missing machine code extension gives an empty label");
    }

    printf("\n%s (%d failure(s))\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED",
           failures);
    return failures == 0 ? 0 : 1;
}