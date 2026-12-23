/**
 * @file NRF24L01_Define.h
 * @brief STM32F103 主机端 nRF24L01 寄存器、空中包类型和超时参数定义。
 *
 * 网络模型：一个主机、最多八个从机。发现阶段允许多个从机随机延时应答；
 * 建网完成后由主机逐台轮询，任意时刻只与一台从机进行请求/响应通信。
 */

#ifndef __NRF24L01_DEFINE_H
#define __NRF24L01_DEFINE_H

/*============================== nRF24L01 寄存器 ==============================*/
#define NRF24L01_CONFIG             0x00U
#define NRF24L01_EN_AA              0x01U
#define NRF24L01_EN_RXADDR          0x02U
#define NRF24L01_SETUP_AW           0x03U
#define NRF24L01_SETUP_RETR         0x04U
#define NRF24L01_RF_CH              0x05U
#define NRF24L01_RF_SETUP           0x06U
#define NRF24L01_STATUS             0x07U
#define NRF24L01_OBSERVE_TX         0x08U
#define NRF24L01_CD                 0x09U
#define NRF24L01_RX_ADDR_P0         0x0AU
#define NRF24L01_RX_ADDR_P1         0x0BU
#define NRF24L01_RX_ADDR_P2         0x0CU
#define NRF24L01_RX_ADDR_P3         0x0DU
#define NRF24L01_RX_ADDR_P4         0x0EU
#define NRF24L01_RX_ADDR_P5         0x0FU
#define NRF24L01_TX_ADDR            0x10U
#define NRF24L01_RX_PW_P0           0x11U
#define NRF24L01_RX_PW_P1           0x12U
#define NRF24L01_RX_PW_P2           0x13U
#define NRF24L01_RX_PW_P3           0x14U
#define NRF24L01_RX_PW_P4           0x15U
#define NRF24L01_RX_PW_P5           0x16U
#define NRF24L01_FIFO_STATUS        0x17U
#define NRF24L01_DYNPD              0x1CU
#define NRF24L01_FEATURE            0x1DU

/*=============================== SPI 指令 ===================================*/
#define NRF24L01_R_REGISTER         0x00U
#define NRF24L01_W_REGISTER         0x20U
#define NRF24L01_R_RX_PAYLOAD       0x61U
#define NRF24L01_W_TX_PAYLOAD       0xA0U
#define NRF24L01_FLUSH_TX           0xE1U
#define NRF24L01_FLUSH_RX           0xE2U
#define NRF24L01_REUSE_TX_PL        0xE3U
#define NRF24L01_NOP                0xFFU

/*=============================== 广播参数 ===================================*/
#define NRF24L01_BROADCAST_ADDR     {0xE7U, 0xE7U, 0xE7U, 0xE7U, 0xE7U}
#define NRF24L01_BROADCAST_CHANNEL  0x4CU

/*=============================== 空中包类型 =================================*/
#define PACKET_TYPE_DISCOVER        0x01U  /* 主机广播发现。 */
#define PACKET_TYPE_RESPONSE        0x02U  /* 从机广播发现应答。 */
#define PACKET_TYPE_CONNECT         0x03U  /* 主机向指定从机发起连接。 */
#define PACKET_TYPE_DATA            0x04U  /* 连接后的应用数据。 */
#define PACKET_TYPE_CONNECT_ACK     0x06U  /* 从机软件层确认 CONNECT。 */

/*=============================== 通用状态码 =================================*/
#define STATUS_OK                   0x00U
#define STATUS_TIMEOUT              0x01U
#define STATUS_ERROR                0x02U
#define STATUS_MAX_DEVICES          0x03U

/*=============================== 协议容量 ===================================*/
#define PACKET_SIZE                 32U
#define MAX_DEVICES                 8U
#define DEVICE_ID_LEN               4U

/*=============================== 时间参数 ===================================*/
#define HEARTBEAT_TIMEOUT_MS        5000U
#define DISCOVER_TIMEOUT_MS         300U

/*
 * 主机在一次扫描窗口内周期性重发 DISCOVER。
 * 配合从机“发现响应结束后保留短广播监听窗口”的机制，可降低多从机响应
 * 碰撞后某台从机长时间停在私有频道、立即重扫仍发现不到的概率。
 */
#define DISCOVER_REPEAT_MS          40U

/*
 * CONNECT 使用两个不同超时：
 * 1. CONNECT_TX_TIMEOUT_MS：等待硬件 TX_DS/MAX_RT；
 * 2. CONNECT_ACK_TIMEOUT_MS：切回主机接收地址后，等待从机 MCU 返回 CONNECT_ACK。
 *
 * 主机最多重发 CONNECT_RETRY_COUNT 次。从机等待 CONNECT 的总窗口必须覆盖主机
 * 逐台连接全部从机的最坏耗时，因此从机侧使用更长的 WAIT_CONNECT_TIMEOUT_MS。
 */
#define CONNECT_TX_TIMEOUT_MS       200U
#define CONNECT_ACK_TIMEOUT_MS      500U
#define CONNECT_RETRY_COUNT         2U
#define WAIT_CONNECT_TIMEOUT_MS     15000U

/* 普通 DATA 包等待硬件发送结果的超时。 */
#define DATA_TIMEOUT_MS             200U

/* 兼容旧代码：旧名称等价于软件层 CONNECT_ACK 等待超时。 */
#define CONNECT_TIMEOUT_MS          CONNECT_ACK_TIMEOUT_MS

#endif
