/**
 * @file AppProtocol.h
 * @brief 手持端与从机应用层命令、响应和分包定义。
 *
 * 本头文件只定义无线 DATA 包内部的业务协议，不直接操作 nRF24L01 寄存器。
 * 参数使用 int16_t 小端编码，账户/统计数值使用 uint32_t 小端编码。
 * 修改命令或分包数量时，必须保证与从机主工程 app_protocol.h 完全同步。
 *
 * P1~P15、C1~C8 按页面顺序传输，C3 按有符号 32 位解读。
 */

#ifndef __APP_PROTOCOL_H
#define __APP_PROTOCOL_H

#include "stdint.h"

/* Separate commands prevent legacy devices from writing mismatched P pages. */
#define APP_CMD_GET_PARAMS      0x19
#define APP_RSP_PARAMS          0x99
#define APP_CMD_SET_PARAM       0x1A
#define APP_RSP_SET_PARAM       0x9A
#define APP_CMD_CLEAR_FAULT     0x13
#define APP_RSP_CLEAR_FAULT     0x93
#define APP_CMD_GET_ACCOUNT     0x1B
#define APP_RSP_ACCOUNT         0x9B
#define APP_CMD_HEARTBEAT       0x15
#define APP_CMD_GET_FAULT       0x16
#define APP_RSP_FAULT           0x96
#define APP_CMD_EXIT            0x18
#define APP_RSP_EXIT            0x98

#define APP_PARAM_COUNT         15
#define APP_PARAM_VALUES_PER_ITEM 2
#define APP_PARAM_VALUE_LEN     2
#define APP_PARAM_ITEM_LEN      (APP_PARAM_VALUES_PER_ITEM * APP_PARAM_VALUE_LEN)
#define APP_PARAMS_PER_PACKET   4
#define APP_PARAM_PART_COUNT    4
#define APP_PARAM_PACKET_LEN    (4 + APP_PARAMS_PER_PACKET * APP_PARAM_ITEM_LEN)
#define APP_PARAM_VALUE_UNUSED  0xFFFF
#define APP_SET_PARAM_PAYLOAD_LEN 6

#define APP_ACCOUNT_COUNT       8
#define APP_ACCOUNT_PER_PACKET  4
#define APP_ACCOUNT_PART_COUNT  2

#define APP_FAULT_NONE          0
#define APP_FAULT_UNKNOWN       0xFF

#define APP_FRAME_SOF           0xA5
#define APP_FRAME_OVERHEAD      6
#define APP_FRAME_MAX_PAYLOAD   20
#define APP_FRAME_MAX_LEN       26

#define APP_STATUS_OK           0x00
#define APP_STATUS_BAD_PARAM    0x01
#define APP_STATUS_BAD_VALUE    0x02
#define APP_STATUS_FAILED       0x03

#endif
