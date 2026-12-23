/**
 * @file NRF24L01.h
 * @brief STM32F103 主机端 nRF24L01 驱动公开接口。
 *
 * 本工程中的 F103 固定作为主机使用。网络支持最多八个从机，但运行阶段采用严格轮询：
 * 任意时刻只向一台从机发送请求，并等待该从机响应后再访问下一台。
 */

#ifndef __NRF24L01_H
#define __NRF24L01_H

#include "stdint.h"

#define PACKET_SIZE        32U
#define MAX_DEVICES        8U
#define DEVICE_ID_LEN      4U
#define MACHINE_CODE_LEN   7U

#define BROADCAST_ADDR_0   0xE7U
#define BROADCAST_ADDR_1   0xE7U
#define BROADCAST_ADDR_2   0xE7U
#define BROADCAST_ADDR_3   0xE7U
#define BROADCAST_ADDR_4   0xE7U
#define BROADCAST_CHANNEL  0x4CU

typedef enum {
    MODE_UNINIT = 0,
    MODE_MASTER,
    MODE_SLAVE          /* 仅为兼容旧工程保留，当前 F103 驱动不再支持从机模式。 */
} RunMode;

typedef enum {
    SLAVE_IDLE = 0,
    SLAVE_LISTEN_BROADCAST,
    SLAVE_WAIT_CONNECT,
    SLAVE_CONNECTED
} SlaveState;

/** 主机设备表中的一条从机记录。 */
typedef struct {
    uint8_t id[DEVICE_ID_LEN];  /* 无线寻址用的四字节身份号。 */
    char machineCode[MACHINE_CODE_LEN + 1U]; /* 主机广播的机器码；空串表示缺失。 */
    uint8_t addr[5];            /* 从机私有接收地址。 */
    uint8_t channel;            /* 从机私有频道。 */
    uint8_t index;              /* 在 g_Devices 中的索引。 */
    uint8_t isActive;           /* 1 表示发现和 CONNECT_ACK 均成功。 */
} DeviceInfo;

/**
 * @brief 从 32 字节扫描响应中读取 NNN-NNN 格式的机器码。
 * @param machineCode 输出缓冲区，至少 8 字节，不可为 NULL；无效时写空串。
 * @param packet 输入扫描包，固定 32 字节，不可为 NULL。
 * @retval 无
 */
static __inline void NRF24L01_DecodeMachineCode(
    char machineCode[MACHINE_CODE_LEN + 1U], const uint8_t packet[PACKET_SIZE])
{
    uint8_t i; // 机器码字符下标，范围 0~6。

    machineCode[0] = '\0';
    /* 扫描应答的扩展字段为标记 N、版本 1 和 7 个 ASCII 字符。 */
    if (packet[0] != 0x02U || packet[11] != 0x4EU || packet[12] != 1U) {
        return;
    }

    for (i = 0U; i < MACHINE_CODE_LEN; i++) {
        uint8_t ch = packet[13U + i]; // 待校验的 ASCII 字符。
        if (i == 3U ? (ch != '-') : (ch < '0' || ch > '9')) {
            return;
        }
    }

    for (i = 0U; i < MACHINE_CODE_LEN; i++) {
        machineCode[i] = (char)packet[13U + i];
    }
    machineCode[MACHINE_CODE_LEN] = '\0';
}

extern volatile uint32_t g_TickMs;
extern RunMode g_RunMode;
extern SlaveState g_SlaveState;
extern uint8_t g_MyID[DEVICE_ID_LEN];
extern uint8_t g_DeviceCount;
extern DeviceInfo g_Devices[MAX_DEVICES];
extern uint8_t g_SlaveAddr[5];
extern uint8_t g_SlaveChannel;
extern uint32_t g_SlaveLastActivity;
extern uint8_t g_TxPacket[PACKET_SIZE];
extern uint8_t g_RxPacket[PACKET_SIZE];
extern volatile uint8_t g_NRF24L01_IrqPending;

void NRF24L01_IRQ_Init(void);
uint8_t NRF24L01_IRQ_Pending(void);
uint8_t NRF24L01_WaitIRQ(uint16_t timeoutMs);

/** 初始化 F103 主机驱动。mode 应传 MODE_MASTER。 */
void NRF24L01_Init(RunMode mode);

/** 检查 SPI 地址寄存器读写是否正常，返回 0 表示正常。 */
uint8_t NRF24L01_Check(void);

/** 广播发现从机并逐台完成 CONNECT/CONNECT_ACK，返回成功连接数量。 */
uint8_t NRF24L01_MasterDiscover(uint16_t timeoutMs);

/** 向指定从机发送一个 DATA 包。成功仅表示无线硬件已收到 ACK。 */
uint8_t NRF24L01_MasterSend(uint8_t deviceIndex, uint8_t *data, uint8_t len);

/** 从主机公共回传地址读取一个 DATA 包，并返回来源从机索引。 */
uint8_t NRF24L01_MasterRecv(uint8_t *deviceIndex,
                            uint8_t *data,
                            uint8_t capacity,
                            uint8_t *len);

/**
 * 完成一次单对单请求/响应事务。
 *
 * 函数先向 deviceIndex 指定的从机发送请求，再等待同一从机返回一个 DATA 包。
 * 即使芯片层没有观察到硬件 ACK，也仍会等待应用响应，因为从机可能已经收到请求。
 * 返回成功后，上层仍应检查应用层 type、命令字和 seq，确认响应确实对应本次请求。
 */
uint8_t NRF24L01_MasterExchange(uint8_t deviceIndex,
                                uint8_t *txData,
                                uint8_t txLen,
                                uint8_t *rxData,
                                uint8_t rxCapacity,
                                uint8_t *rxLen,
                                uint16_t responseTimeoutMs);

/** F103 当前没有后台状态机，该函数保留用于兼容旧主循环。 */
void NRF24L01_Run(void);

/*
 * 下列两个接口只为兼容旧工程保留。F103 作为主机时始终返回 0，
 * 不应在本项目中调用，也不会与 H743 从机驱动形成第二套从机协议。
 */
uint8_t NRF24L01_SlaveSend(uint8_t *data, uint8_t len);
uint8_t NRF24L01_SlaveRecv(uint8_t *data, uint8_t *len);

const char *NRF24L01_GetStateString(void);

#endif
