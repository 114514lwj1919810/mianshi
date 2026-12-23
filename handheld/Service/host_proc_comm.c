#include "host_app_internal.h"

/**
  * @brief  处理设备心跳、掉线检测和故障轮询
  * @param  无
  * @retval 无
  * @note   由主循环反复调用，内部时间戳用于非阻塞周期调度
  */
void comm_proc(void)
{
    static uint32_t lastHeartbeatTick;
    static uint32_t lastFaultPollTick;
    static uint8_t heartbeatDevice;
    static uint8_t lastFaultPollDevice = 0xFFU;
    static UiPage lastHeartbeatPage = UI_INIT;
    uint8_t heartbeat[2];
    uint8_t txFrame[APP_FRAME_MAX_LEN];
    uint8_t txLen;
    uint8_t seq;
    uint8_t selectedActive;
    uint8_t previousFault;
    uint8_t currentDevice;
    uint8_t txOk;
    AppOpResult result;

    /* 同步读写进行期间暂停后台通信，避免争用无线模块 */
    if (CommunicationBusy != 0U) {
        return;
    }

    /* 扫描页面或无在线设备时，仅复位调度状态 */
    if (UiCurrentPage == UI_BROADCAST || g_DeviceCount == 0U) {
        heartbeatDevice = 0U;
        lastHeartbeatTick = g_TickMs;
        lastFaultPollTick = g_TickMs;
        lastFaultPollDevice = 0xFFU;
        lastHeartbeatPage = UiCurrentPage;
        return;
    }

    /* 进入设备相关页面后，通知被选设备进入活动状态 */
    selectedActive =
        (UiCurrentPage == UI_PROPERTIES || UiCurrentPage == UI_BASIC ||
         UiCurrentPage == UI_ACCOUNT) ?
        1U : 0U;

    heartbeat[0] = APP_CMD_HEARTBEAT;

    /* 页面切换时立即向当前设备发送一次状态心跳 */
    if (UiCurrentPage != lastHeartbeatPage) {
        lastHeartbeatPage = UiCurrentPage;

        if (SelectedDevice < g_DeviceCount) {
            heartbeat[1] = selectedActive;
            seq = App_NextSeq();
            if (App_BuildFrame(APP_CMD_HEARTBEAT, seq, heartbeat,
                               (uint8_t)sizeof(heartbeat),
                               txFrame, &txLen) != 0U) {
                txOk = NRF24L01_MasterSend(SelectedDevice, txFrame, txLen);
                if (txOk != 0U) {
                    DeviceLinkMisses[SelectedDevice] = 0U;
                }
            }
        }

        lastHeartbeatTick = g_TickMs;
        lastFaultPollTick = g_TickMs;
        lastFaultPollDevice = 0xFFU;
        heartbeatDevice = 0U;
        return;
    }

    /* 属性页每秒轮询一次故障码，变化后请求界面刷新 */
    if (UiCurrentPage == UI_PROPERTIES && SelectedDevice < g_DeviceCount) {
        if (lastFaultPollDevice != SelectedDevice) {
            lastFaultPollDevice = SelectedDevice;
            lastFaultPollTick = g_TickMs;
        } else if ((uint32_t)(g_TickMs - lastFaultPollTick) >=
                   FAULT_POLL_PERIOD_MS) {
            lastFaultPollTick = g_TickMs;
            previousFault = DeviceFaultCode[SelectedDevice];
            result = PollDeviceFault(SelectedDevice);
            if (DeviceFaultCode[SelectedDevice] != previousFault) {
                Host_RequestRedraw();
            }
            (void)result;
            return;
        }
    } else {
        lastFaultPollDevice = 0xFFU;
        lastFaultPollTick = g_TickMs;
    }

    /* 尚未到达心跳周期时直接返回，保持主循环非阻塞 */
    if ((uint32_t)(g_TickMs - lastHeartbeatTick) < HEARTBEAT_PERIOD_MS) {
        return;
    }

    lastHeartbeatTick = g_TickMs;

    /* 在线设备采用轮询方式逐个发送心跳 */
    if (heartbeatDevice >= g_DeviceCount) {
        heartbeatDevice = 0U;
    }

    heartbeat[1] =
        (selectedActive != 0U && heartbeatDevice == SelectedDevice) ?
        1U : 0U;

    currentDevice = heartbeatDevice;
    seq = App_NextSeq();
    if (App_BuildFrame(APP_CMD_HEARTBEAT, seq, heartbeat,
                       (uint8_t)sizeof(heartbeat),
                       txFrame, &txLen) != 0U) {
        txOk = NRF24L01_MasterSend(currentDevice, txFrame, txLen);
        if (txOk != 0U) {
            DeviceLinkMisses[currentDevice] = 0U;
        } else {
            /* 连续丢失指定次数后，将设备移出在线列表 */
            if (DeviceLinkMisses[currentDevice] < DEVICE_OFFLINE_MISSES) {
                DeviceLinkMisses[currentDevice]++;
            }

            if (DeviceLinkMisses[currentDevice] >= DEVICE_OFFLINE_MISSES) {
                Host_RemoveDevice(currentDevice);
                heartbeatDevice = currentDevice;
                if (heartbeatDevice >= g_DeviceCount) {
                    heartbeatDevice = 0U;
                }
                return;
            }
        }
    }

    heartbeatDevice++;
}
