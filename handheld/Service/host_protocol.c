#include "host_app_internal.h"

/* 本文件负责应用帧编解码以及各类同步命令交互 */

/**
  * @brief  根据分包数量生成接收完成掩码
  * @param  count 分包数量
  * @retval 低count位为1的掩码
  */
uint8_t MakePartMask(uint8_t count)
{
    if (count == 0U) {
        return 0U;
    }
    if (count >= 8U) {
        return 0xFFU;
    }
    return (uint8_t)((1U << count) - 1U);
}

uint8_t IsExpectedDevice(uint8_t rxDevice, uint8_t expectedDevice)
{
return (rxDevice == expectedDevice || rxDevice == 0xFFU) ? 1U : 0U;
}


void DrainMasterRx(void)
{
uint8_t deviceIndex;
    uint8_t data[32];
    uint8_t len;
    uint8_t count;

    for (count = 0U; count < 8U; count++) {
        len = 0U;
        if (NRF24L01_MasterRecv(&deviceIndex, data, sizeof(data), &len) == 0U) {
            break;
        }
    }
}

/*
 * 等待无线层出现接收事件，同时定期运行无线服务函数。这样主循环不会完全卡死，超时后可以进入重试流程。
 */
uint8_t WaitForRadioEvent(uint32_t startTick, uint16_t timeoutMs)
{
uint32_t elapsed;
    uint16_t waitMs;

    if (NRF24L01_IRQ_Pending() != 0U) {
        return 1U;
    }

    while (1) {
        elapsed = (uint32_t)(g_TickMs - startTick);
        if (elapsed >= timeoutMs) {
            return NRF24L01_IRQ_Pending();
        }

        waitMs = (uint16_t)(timeoutMs - elapsed);
        if (waitMs > RADIO_WAIT_POLL_MS) {
            waitMs = RADIO_WAIT_POLL_MS;
        }

        if (NRF24L01_WaitIRQ(waitMs) != 0U) {
            return 1U;
        }

        Host_CaptureKeyEvent();
    }
}
/*
 * 计算应用层校验值。发送前把校验放入帧尾，接收后重新计算，用来发现空中干扰造成的数据错误。
 */
/**
  * @brief  计算应用数据的CRC16校验值
  * @param  data 待校验数据
  * @param  len 数据长度
  * @retval CRC16校验值
  */
uint16_t App_Crc16(const uint8_t *data, uint8_t len)
{
uint16_t crc;
    uint8_t i;
    uint8_t bit;

    crc = 0xFFFFU;
    /*
     * 校验从全1开始，逐字节异或进低8位。
     * crc & 1U用于取当前最低位；若最低位为1，右移后再异或0xA001完成多项式反馈。
     * crc >> 1U表示按低位优先算法推进一位，循环8次刚好处理完一个字节。
     */
    for (i = 0U; i < len; i++) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; bit++) {
            if ((crc & 1U) != 0U) {
                crc = (uint16_t)((crc >> 1U) ^ 0xA001U);
            } else {
                crc >>= 1U;
            }
        }
    }

    return crc;
}

uint8_t App_NextSeq(void)
{
AppTxSeq++;
    if (AppTxSeq == 0U) {
        AppTxSeq = 1U;
    }
    return AppTxSeq;
}

/*
 * 组装应用层数据帧。帧内包含命令、序号、长度、数据和校验，序号用于识别重发和重复回复。
 */
uint8_t App_BuildFrame(uint8_t type,
                              uint8_t seq,
                              const uint8_t *payload,
                              uint8_t payloadLen,
                              uint8_t *frame,
                              uint8_t *frameLen)
{
uint16_t crc;
    uint8_t i;

    if (frame == 0 || frameLen == 0 ||
        payloadLen > APP_FRAME_MAX_PAYLOAD ||
        payloadLen == 0U || payload == 0) {
        return 0U;
    }

    frame[0] = APP_FRAME_SOF;
    frame[1] = type;
    frame[2] = seq;
    frame[3] = payloadLen;
    /*
     * 帧头四字节固定为：起始字节、命令类型、序号、负载长度。
     * 负载从frame[4]开始连续存放，校验覆盖帧头和负载，不覆盖校验自身。
     */

    for (i = 0U; i < payloadLen; i++) {
        frame[4U + i] = payload[i];
    }

    crc = App_Crc16(frame, (uint8_t)(4U + payloadLen));
    /*
     * 校验值按小端序写入：低字节先放，高字节通过右移8位取得。
     * 这样从机按同样规则还原时，低字节或高字节任意一位出错都会导致校验失败。
     */
    frame[4U + payloadLen] = (uint8_t)crc;
    frame[5U + payloadLen] = (uint8_t)(crc >> 8U);
	
	*frameLen = (uint8_t)(APP_FRAME_OVERHEAD + payloadLen);

    return 1U;
}

/*
 * 解析并校验应用层数据帧。长度或校验不正确时直接丢弃，避免错误数据进入业务逻辑。
 */
uint8_t App_ParseFrame(const uint8_t *frame,
                              uint8_t frameLen,
                              uint8_t expectedType,
                              uint8_t expectedSeq,
                              uint8_t *payload,
                              uint8_t *payloadLen)
{
uint8_t len;
    uint16_t crcExpected;
    uint16_t crcActual;
    uint8_t i;

    if (frame == 0 || frameLen < APP_FRAME_OVERHEAD ||
        frame[0] != APP_FRAME_SOF ||
        frame[1] != expectedType ||
        frame[2] != expectedSeq) {
        return 0U;
    }

    len = frame[3];
    if (len == 0U || len > APP_FRAME_MAX_PAYLOAD ||
        frameLen != (uint8_t)(APP_FRAME_OVERHEAD + len)) {
        return 0U;
    }

    /*
     * 校验字段位于负载后两字节。
     * frame[4+len]是低字节，frame[5+len]左移8位后成为高字节，再用按位或合成16位校验值。
     */
    crcExpected = (uint16_t)frame[4U + len] |
                  ((uint16_t)frame[5U + len] << 8U);
    crcActual = App_Crc16(frame, (uint8_t)(4U + len));
    if (crcExpected != crcActual) {
        return 0U;
    }

    if (frame[4] != expectedType) {
        return 0U;
    }

    if (payload != 0) {
        for (i = 0U; i < len; i++) {
            payload[i] = frame[4U + i];
        }
    }

    if (payloadLen != 0) {
        *payloadLen = len;
    }

    return 1U;
}

/* 现有主机的无线索引映射到机台页索引，0xFF 表示现场菜单无此项。 */
static const uint8_t s_ParamWireToPage[APP_PARAM_COUNT] = {
    0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U
};
static const uint8_t s_AccountPageToWire[HOST_ACCOUNT_COUNT] = {
    0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U
};

/**
 * @brief 取得机台 P 页对应的无线索引。
 * @param index 机台 P1~P15 的零基下标。
 * @retval 现有无线参数下标；越界或无法远程读取时为 HOST_WIRE_UNAVAILABLE。
 */
uint8_t Host_ParamWireIndex(uint8_t index)
{
    uint8_t wireIndex; // 无线参数下标。
    if (index >= HOST_PARAM_COUNT) {
        return HOST_WIRE_UNAVAILABLE;
    }
    for (wireIndex = 0U; wireIndex < APP_PARAM_COUNT; wireIndex++) {
        if (s_ParamWireToPage[wireIndex] == index) {
            return wireIndex;
        }
    }
    return HOST_WIRE_UNAVAILABLE;
}

/**
 * @brief 检查机台账目页是否可通过当前协议读取。
 * @param index 机台 C1~C8 的零基下标。
 * @retval 1 有同义的无线字段；0 无同义字段或下标越界。
 */
uint8_t Host_AccountAvailable(uint8_t index)
{
    return (index < HOST_ACCOUNT_COUNT &&
            s_AccountPageToWire[index] != HOST_WIRE_UNAVAILABLE) ? 1U : 0U;
}

/**
 * @brief 将一个参数分包按机台页序写入缓存。
 * @param deviceIndex 设备下标，范围 0~MAX_DEVICES-1。
 * @param data 输入分包负载，不可为空。
 * @param len 分包负载长度，单位为字节。
 * @retval 1 已接收；0 分包格式非法。
 */
uint8_t DecodeParameterPacket(uint8_t deviceIndex,
                                     const uint8_t *data,
                                     uint8_t len)
{
    uint8_t part;
    uint8_t start;
    uint8_t count;
    uint8_t i;
    uint8_t pos;
    uint16_t middle;
    uint16_t right;
    uint8_t page; // 机台 P 页零基下标。

    if (deviceIndex >= MAX_DEVICES ||
        data == 0 ||
        len < 4U ||
        data[0] != APP_RSP_PARAMS) {
        return 0U;
    }

    part = data[1];
    start = data[2];
    count = data[3];

    if (part >= APP_PARAM_PART_COUNT ||
        start != part * APP_PARAMS_PER_PACKET ||
        count != ((APP_PARAM_COUNT - start < APP_PARAMS_PER_PACKET) ?
                  APP_PARAM_COUNT - start : APP_PARAMS_PER_PACKET) ||
        len != (uint8_t)(4U + count * 4U)) {
        return 0U;
    }

    for (i = 0U; i < count; i++) {
        page = s_ParamWireToPage[start + i];
        if (page == HOST_WIRE_UNAVAILABLE) {
            continue;
        }
        pos = (uint8_t)(4U + i * 4U);
        middle = (uint16_t)data[pos] |
                 ((uint16_t)data[pos + 1U] << 8U);
        right = (uint16_t)data[pos + 2U] |
                ((uint16_t)data[pos + 3U] << 8U);

        DeviceParamMiddle[deviceIndex][page] = middle;
        DeviceParams[deviceIndex][page] = (int16_t)right;
    }

    DeviceParamParts[deviceIndex] |= (uint8_t)(1U << part);
    return 1U;
}


/**
 * @brief 解包并缓存与现场账目同义的字段。
 * @param data 输入账目分包，不可为空。
 * @param len 分包负载长度，单位为字节。
 * @retval 1 已接收；0 分包格式非法。
 */
uint8_t DecodeAccountPacket(const uint8_t *data, uint8_t len)
{
    uint8_t part;
    uint8_t start;
    uint8_t count;
    uint8_t i;
    uint8_t pos;

    if (data == 0 || len < 4U || data[0] != APP_RSP_ACCOUNT) {
        return 0U;
    }

    part = data[1];
    start = data[2];
    count = data[3];

    if (part >= APP_ACCOUNT_PART_COUNT ||
        start != part * APP_ACCOUNT_PER_PACKET ||
        count != ((APP_ACCOUNT_COUNT - start < APP_ACCOUNT_PER_PACKET) ?
                  APP_ACCOUNT_COUNT - start : APP_ACCOUNT_PER_PACKET) ||
        len != (uint8_t)(4U + count * 4U)) {
        return 0U;
    }

    for (i = 0U; i < HOST_ACCOUNT_COUNT; i++) {
        uint8_t wireIndex = s_AccountPageToWire[i]; // 当前账目页的无线字段下标。
        uint32_t value; // 账目数值，C8 为整数百分比。
        if (wireIndex < start || wireIndex >= (uint8_t)(start + count)) {
            continue;
        }
        pos = (uint8_t)(4U + (wireIndex - start) * 4U);
        value = (uint32_t)data[pos] |
                ((uint32_t)data[pos + 1U] << 8U) |
                ((uint32_t)data[pos + 2U] << 16U) |
                ((uint32_t)data[pos + 3U] << 24U);
        /* C3 uses signed two's complement. Preserve its sign bit. */
        AccountData[i] = (i != 2U && value > 99999999UL) ? 99999999UL : value;
    }

    AccountParts |= (uint8_t)(1U << part);
    return 1U;
}





/*
 * 读取指定从机的全部参数。主机会等待所有分包到齐，失败时返回超时或校验错误，界面据此提示。
 */
/**
  * @brief  读取指定设备的全部参数
  * @param  deviceIndex 设备索引
  * @retval 应用操作结果
  */
AppOpResult FetchDeviceParameters(uint8_t deviceIndex)
{
    uint8_t request[1];
    uint8_t txFrame[APP_FRAME_MAX_LEN];
    uint8_t txLen;
    uint8_t seq;
    uint8_t rxDevice;
    uint8_t rxLen;
    uint8_t rxFrame[32];
    uint8_t rxPayload[APP_FRAME_MAX_PAYLOAD];
    uint8_t rxPayloadLen;
    uint8_t attempt;
    uint8_t sentAtLeastOnce;
    uint8_t expectedMask;
    uint32_t startTick;

    if (deviceIndex >= g_DeviceCount) {
        return APP_OP_BAD_REPLY;
    }

    request[0] = APP_CMD_GET_PARAMS;
    seq = App_NextSeq();
    if (App_BuildFrame(APP_CMD_GET_PARAMS, seq, request,
                       (uint8_t)sizeof(request), txFrame, &txLen) == 0U) {
        return APP_OP_BAD_REPLY;
    }

    expectedMask = MakePartMask(APP_PARAM_PART_COUNT);
    DeviceParamParts[deviceIndex] = 0U;
    sentAtLeastOnce = 0U;
    CommunicationBusy = 1U;
    DrainMasterRx();

    for (attempt = 0U; attempt < APP_COMMAND_RETRY_COUNT; attempt++) {
        if (NRF24L01_MasterSend(deviceIndex, txFrame, txLen) != 0U) {
            sentAtLeastOnce = 1U;
        }

        startTick = g_TickMs;
        while ((uint32_t)(g_TickMs - startTick) < PARAM_READ_TIMEOUT_MS) {
            if (NRF24L01_IRQ_Pending() == 0U &&
                WaitForRadioEvent(startTick, PARAM_READ_TIMEOUT_MS) == 0U) {
                break;
            }

            rxLen = 0U;
            if (NRF24L01_MasterRecv(&rxDevice, rxFrame, sizeof(rxFrame), &rxLen) != 0U &&
                IsExpectedDevice(rxDevice, deviceIndex) != 0U) {
                rxPayloadLen = 0U;
                if (App_ParseFrame(rxFrame, rxLen, APP_RSP_PARAMS, seq,
                                   rxPayload, &rxPayloadLen) != 0U) {
                    (void)DecodeParameterPacket(deviceIndex,
                                                rxPayload,
                                                rxPayloadLen);
                    if (DeviceParamParts[deviceIndex] == expectedMask) {
                        CommunicationBusy = 0U;
                        return APP_OP_OK;
                    }
                }
            }
        }

        Delay_ms(APP_RETRY_GAP_MS);
    }

    CommunicationBusy = 0U;
    if (sentAtLeastOnce == 0U) {
        return APP_OP_TX_FAILED;
    }
    return (DeviceParamParts[deviceIndex] != 0U) ?
           APP_OP_BAD_REPLY : APP_OP_TIMEOUT;
}

AppOpResult MapRemoteStatus(uint8_t status)
{
    if (status == APP_STATUS_OK) {
        return APP_OP_OK;
    }
    if (status == APP_STATUS_BAD_PARAM) {
        return APP_OP_REMOTE_BAD_PARAM;
    }
    if (status == APP_STATUS_BAD_VALUE) {
        return APP_OP_REMOTE_BAD_VALUE;
    }
    return APP_OP_REMOTE_FAILED;
}


/**
  * @brief  写入当前设备的一个参数并回读确认
  * @param  paramIndex 对应机台页的零基下标，范围 0~HOST_PARAM_COUNT-1
  * @param  middle 参数中间字段
  * @param  right 参数右侧字段
  * @retval 应用操作结果
  */
AppOpResult WriteParameter(uint8_t paramIndex, uint16_t middle, uint16_t right)
{
    uint8_t request[APP_SET_PARAM_PAYLOAD_LEN];
    uint8_t txFrame[APP_FRAME_MAX_LEN];
    uint8_t txLen;
    uint8_t seq;
    uint8_t rxDevice;
    uint8_t rxLen;
    uint8_t rxFrame[32];
    uint8_t rxPayload[APP_FRAME_MAX_PAYLOAD];
    uint8_t rxPayloadLen;
    uint8_t attempt;
    uint8_t sentAtLeastOnce = 0U;
    uint8_t txAck;
    uint32_t startTick;
    AppOpResult verifyResult;

    uint8_t wireIndex = Host_ParamWireIndex(paramIndex); // 当前机台页对应的无线参数下标。

    if (SelectedDevice >= g_DeviceCount || wireIndex == HOST_WIRE_UNAVAILABLE) {
        return APP_OP_BAD_REPLY;
    }

    if (Host_ParamHasMiddle(paramIndex) == 0U) {
        middle = APP_PARAM_EMPTY_MIDDLE;
    }

    request[0] = APP_CMD_SET_PARAM;
    request[1] = wireIndex;
    request[2] = (uint8_t)middle;
    request[3] = (uint8_t)(middle >> 8U);
    request[4] = (uint8_t)right;
    request[5] = (uint8_t)(right >> 8U);

    seq = App_NextSeq();
    if (App_BuildFrame(APP_CMD_SET_PARAM,
                       seq,
                       request,
                       (uint8_t)sizeof(request),
                       txFrame,
                       &txLen) == 0U) {
        return APP_OP_BAD_REPLY;
    }

    LastWriteVerifiedByReadback = 0U;
    CommunicationBusy = 1U;
    DrainMasterRx();

    for (attempt = 0U;
         attempt < APP_COMMAND_RETRY_COUNT;
         attempt++) {

        txAck = NRF24L01_MasterSend(SelectedDevice,
                                    txFrame,
                                    txLen);
        if (txAck != 0U) {
            sentAtLeastOnce = 1U;
        }

        startTick = g_TickMs;

        while ((uint32_t)(g_TickMs - startTick) <
               PARAM_REPLY_TIMEOUT_MS) {

            if (NRF24L01_IRQ_Pending() == 0U &&
                WaitForRadioEvent(startTick,
                                  PARAM_REPLY_TIMEOUT_MS) == 0U) {
                break;
            }

            rxLen = 0U;
            if (NRF24L01_MasterRecv(&rxDevice,
                                    rxFrame,
                                    sizeof(rxFrame),
                                    &rxLen) != 0U &&
                IsExpectedDevice(rxDevice,
                                 SelectedDevice) != 0U) {

                rxPayloadLen = 0U;
                if (App_ParseFrame(rxFrame,
                                   rxLen,
                                   APP_RSP_SET_PARAM,
                                   seq,
                                   rxPayload,
                                   &rxPayloadLen) != 0U &&
                    rxPayloadLen >= 3U &&
                    rxPayload[0] == APP_RSP_SET_PARAM &&
                    rxPayload[1] == wireIndex) {

                    CommunicationBusy = 0U;
                    return MapRemoteStatus(rxPayload[2]);
                }
            }
        }

        if ((uint8_t)(attempt + 1U) <
            APP_COMMAND_RETRY_COUNT) {
            Delay_ms(APP_RETRY_GAP_MS);
        }
    }

    CommunicationBusy = 0U;

    Delay_ms(PARAM_VERIFY_DELAY_MS);
    verifyResult = FetchDeviceParameters(SelectedDevice);

    if (verifyResult == APP_OP_OK) {
        if (paramIndex == PARAM_CLEAR_ACCOUNT ||
            paramIndex == PARAM_FACTORY_RESET) {
            if (right == 1U &&
                DeviceParams[SelectedDevice][paramIndex] == 0) {
                LastWriteVerifiedByReadback = 1U;
                return APP_OP_OK;
            }
        } else if ((uint16_t)DeviceParams[SelectedDevice][paramIndex] == right) {
            if (Host_ParamHasMiddle(paramIndex) == 0U ||
                DeviceParamMiddle[SelectedDevice][paramIndex] == middle) {
                LastWriteVerifiedByReadback = 1U;
                return APP_OP_OK;
            }
        }
    }

    return (sentAtLeastOnce != 0U) ?
           APP_OP_UNCONFIRMED : APP_OP_TX_FAILED;
}

AppOpResult ClearDeviceFault(void)
{
    uint8_t request[1];
    uint8_t txFrame[APP_FRAME_MAX_LEN];
    uint8_t txLen;
    uint8_t seq;
    uint8_t rxDevice;
    uint8_t rxLen;
    uint8_t rxFrame[32];
    uint8_t rxPayload[APP_FRAME_MAX_PAYLOAD];
    uint8_t rxPayloadLen;
    uint8_t attempt;
    uint8_t sentAtLeastOnce = 0U;
    uint32_t startTick;

    request[0] = APP_CMD_CLEAR_FAULT;
    seq = App_NextSeq();
    if (App_BuildFrame(APP_CMD_CLEAR_FAULT, seq, request,
                       (uint8_t)sizeof(request), txFrame, &txLen) == 0U) {
        return APP_OP_BAD_REPLY;
    }

    CommunicationBusy = 1U;
    DrainMasterRx();

    for (attempt = 0U; attempt < APP_COMMAND_RETRY_COUNT; attempt++) {
        if (NRF24L01_MasterSend(SelectedDevice, txFrame, txLen) != 0U) {
            sentAtLeastOnce = 1U;
        }

        startTick = g_TickMs;
        while ((uint32_t)(g_TickMs - startTick) < PARAM_REPLY_TIMEOUT_MS) {
            if (NRF24L01_IRQ_Pending() == 0U &&
                WaitForRadioEvent(startTick, PARAM_REPLY_TIMEOUT_MS) == 0U) {
                break;
            }

            rxLen = 0U;
            if (NRF24L01_MasterRecv(&rxDevice, rxFrame, sizeof(rxFrame), &rxLen) != 0U &&
                IsExpectedDevice(rxDevice, SelectedDevice) != 0U) {
                rxPayloadLen = 0U;
                if (App_ParseFrame(rxFrame, rxLen, APP_RSP_CLEAR_FAULT, seq,
                                   rxPayload, &rxPayloadLen) != 0U &&
                    rxPayloadLen >= 2U &&
                    rxPayload[0] == APP_RSP_CLEAR_FAULT) {
                    CommunicationBusy = 0U;
                    if (rxPayload[1] == APP_STATUS_OK) {
                        DeviceFaultCode[SelectedDevice] = APP_FAULT_NONE;
                    } else if (rxPayloadLen >= 3U) {
                        DeviceFaultCode[SelectedDevice] = rxPayload[2];
                    }
                    return MapRemoteStatus(rxPayload[1]);
                }
            }
        }

        Delay_ms(APP_RETRY_GAP_MS);
    }

    CommunicationBusy = 0U;
    return (sentAtLeastOnce != 0U) ? APP_OP_TIMEOUT : APP_OP_TX_FAILED;
}


static AppOpResult RequestDeviceFault(uint8_t deviceIndex,
                                      uint16_t timeoutMs,
                                      uint8_t retryCount,
                                      uint8_t markUnknownOnFailure)
{
    uint8_t request[1];
    uint8_t txFrame[APP_FRAME_MAX_LEN];
    uint8_t txLen;
    uint8_t seq;
    uint8_t rxDevice;
    uint8_t rxLen;
    uint8_t rxFrame[32];
    uint8_t rxPayload[APP_FRAME_MAX_PAYLOAD];
    uint8_t rxPayloadLen;
    uint8_t attempt;
    uint8_t sentAtLeastOnce = 0U;
    uint32_t startTick;

    if (deviceIndex >= g_DeviceCount) {
        return APP_OP_BAD_REPLY;
    }

    request[0] = APP_CMD_GET_FAULT;
    seq = App_NextSeq();
    if (App_BuildFrame(APP_CMD_GET_FAULT, seq, request,
                       (uint8_t)sizeof(request), txFrame, &txLen) == 0U) {
        return APP_OP_BAD_REPLY;
    }

    CommunicationBusy = 1U;
    DrainMasterRx();

    for (attempt = 0U; attempt < retryCount; attempt++) {
        if (NRF24L01_MasterSend(deviceIndex, txFrame, txLen) != 0U) {
            sentAtLeastOnce = 1U;
        }

        startTick = g_TickMs;
        while ((uint32_t)(g_TickMs - startTick) < timeoutMs) {
            if (NRF24L01_IRQ_Pending() == 0U &&
                WaitForRadioEvent(startTick, timeoutMs) == 0U) {
                break;
            }

            rxLen = 0U;
            if (NRF24L01_MasterRecv(&rxDevice, rxFrame, sizeof(rxFrame), &rxLen) != 0U &&
                IsExpectedDevice(rxDevice, deviceIndex) != 0U) {
                rxPayloadLen = 0U;
                if (App_ParseFrame(rxFrame, rxLen, APP_RSP_FAULT, seq,
                                   rxPayload, &rxPayloadLen) != 0U &&
                    rxPayloadLen >= 3U &&
                    rxPayload[0] == APP_RSP_FAULT) {
                    DeviceFaultCode[deviceIndex] = rxPayload[2];
                    CommunicationBusy = 0U;
                    return MapRemoteStatus(rxPayload[1]);
                }
            }
        }

        Delay_ms(APP_RETRY_GAP_MS);
    }

    CommunicationBusy = 0U;
    if (markUnknownOnFailure != 0U) {
        DeviceFaultCode[deviceIndex] = APP_FAULT_UNKNOWN;
    }
    return (sentAtLeastOnce != 0U) ? APP_OP_TIMEOUT : APP_OP_TX_FAILED;
}

AppOpResult FetchDeviceFault(uint8_t deviceIndex)
{
    return RequestDeviceFault(deviceIndex,
                              PARAM_REPLY_TIMEOUT_MS,
                              APP_COMMAND_RETRY_COUNT,
                              1U);
}

AppOpResult PollDeviceFault(uint8_t deviceIndex)
{
    return RequestDeviceFault(deviceIndex,
                              FAULT_POLL_TIMEOUT_MS,
                              1U,
                              0U);
}

AppOpResult SendDeviceExit(void)
{
    uint8_t request[1];
    uint8_t txFrame[APP_FRAME_MAX_LEN];
    uint8_t txLen;
    uint8_t seq;
    uint8_t rxDevice;
    uint8_t rxLen;
    uint8_t rxFrame[32];
    uint8_t rxPayload[APP_FRAME_MAX_PAYLOAD];
    uint8_t rxPayloadLen;
    uint8_t attempt;
    uint8_t sentAtLeastOnce = 0U;
    uint32_t startTick;

    if (SelectedDevice >= g_DeviceCount) {
        return APP_OP_BAD_REPLY;
    }

    request[0] = APP_CMD_EXIT;
    seq = App_NextSeq();
    if (App_BuildFrame(APP_CMD_EXIT, seq, request,
                       (uint8_t)sizeof(request), txFrame, &txLen) == 0U) {
        return APP_OP_BAD_REPLY;
    }

    CommunicationBusy = 1U;
    DrainMasterRx();

    for (attempt = 0U; attempt < EXIT_RETRY_COUNT; attempt++) {
        if (NRF24L01_MasterSend(SelectedDevice, txFrame, txLen) != 0U) {
            sentAtLeastOnce = 1U;
        }

        startTick = g_TickMs;
        while ((uint32_t)(g_TickMs - startTick) < EXIT_REPLY_TIMEOUT_MS) {
            if (NRF24L01_IRQ_Pending() == 0U &&
                WaitForRadioEvent(startTick, EXIT_REPLY_TIMEOUT_MS) == 0U) {
                break;
            }

            rxLen = 0U;
            if (NRF24L01_MasterRecv(&rxDevice, rxFrame, sizeof(rxFrame), &rxLen) != 0U &&
                IsExpectedDevice(rxDevice, SelectedDevice) != 0U) {
                rxPayloadLen = 0U;
                if (App_ParseFrame(rxFrame, rxLen, APP_RSP_EXIT, seq,
                                   rxPayload, &rxPayloadLen) != 0U &&
                    rxPayloadLen >= 2U &&
                    rxPayload[0] == APP_RSP_EXIT) {
                    CommunicationBusy = 0U;
                    return MapRemoteStatus(rxPayload[1]);
                }
            }
        }

        Delay_ms(APP_RETRY_GAP_MS);
    }

    CommunicationBusy = 0U;
    return (sentAtLeastOnce != 0U) ? APP_OP_TIMEOUT : APP_OP_TX_FAILED;
}

/* 读取完整账目分包，刷新时保留最后一次完整账目。 */
/**
  * @brief  读取当前设备的账目数据
  * @param  无
  * @retval 应用操作结果
  */
AppOpResult FetchAccountData(void)
{
    uint8_t request[1];
    uint8_t txFrame[APP_FRAME_MAX_LEN];
    uint8_t txLen;
    uint8_t seq;
    uint8_t rxDevice;
    uint8_t rxLen;
    uint8_t rxFrame[32];
    uint8_t rxPayload[APP_FRAME_MAX_PAYLOAD];
    uint8_t rxPayloadLen;
    uint8_t attempt;
    uint8_t expectedMask;
    uint8_t sentAtLeastOnce = 0U;
    uint32_t startTick;

    uint32_t previous[HOST_ACCOUNT_COUNT]; // 上次成功读取的机台账目。
    uint8_t previousParts = AccountParts; // 上次完成状态的分包掩码。
    AppOpResult failure; // 本次账目未读完的原因。

    request[0] = APP_CMD_GET_ACCOUNT;
    seq = App_NextSeq();
    if (App_BuildFrame(APP_CMD_GET_ACCOUNT, seq, request,
                       (uint8_t)sizeof(request), txFrame, &txLen) == 0U) {
        return APP_OP_BAD_REPLY;
    }

    memcpy(previous, AccountData, sizeof(previous));
    expectedMask = MakePartMask(APP_ACCOUNT_PART_COUNT);
    AccountParts = 0U;
    CommunicationBusy = 1U;
    DrainMasterRx();

    for (attempt = 0U; attempt < APP_COMMAND_RETRY_COUNT; attempt++) {
        if (NRF24L01_MasterSend(SelectedDevice, txFrame, txLen) != 0U) {
            sentAtLeastOnce = 1U;
        }

        startTick = g_TickMs;
        while ((uint32_t)(g_TickMs - startTick) < ACCOUNT_READ_TIMEOUT_MS) {
            if (NRF24L01_IRQ_Pending() == 0U &&
                WaitForRadioEvent(startTick, ACCOUNT_READ_TIMEOUT_MS) == 0U) {
                break;
            }

            rxLen = 0U;
            if (NRF24L01_MasterRecv(&rxDevice, rxFrame, sizeof(rxFrame), &rxLen) != 0U &&
                IsExpectedDevice(rxDevice, SelectedDevice) != 0U) {
                rxPayloadLen = 0U;
                if (App_ParseFrame(rxFrame, rxLen, APP_RSP_ACCOUNT, seq,
                                   rxPayload, &rxPayloadLen) != 0U) {
                    (void)DecodeAccountPacket(rxPayload, rxPayloadLen);
                    if (AccountParts == expectedMask) {
                        CommunicationBusy = 0U;
                        return APP_OP_OK;
                    }
                }
            }
        }

        Delay_ms(APP_RETRY_GAP_MS);
    }

    CommunicationBusy = 0U;
    failure = (AccountParts != 0U) ? APP_OP_BAD_REPLY : APP_OP_TIMEOUT;
    memcpy(AccountData, previous, sizeof(previous));
    AccountParts = previousParts;
    return (sentAtLeastOnce == 0U) ? APP_OP_TX_FAILED : failure;
}
