#ifndef GAME_H
#define GAME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 保留原工程枚举值，便于沿用故障、兑奖与菜单流程。 */
typedef enum
{
    GAME_MODE_POST = 0U,          /* 上电自检 */
    GAME_MODE_IDLE,             /* 无剩余局数 */
    GAME_MODE_STANDBY,          /* 待机，仍显示真实彩金/局数/奖励 */
    GAME_MODE_READY,            /* 等待开始或领取奖励 */
    GAME_MODE_START,            /* 等待电机计数及九路最终落点 */
    GAME_MODE_LUCKY,            /* 旧兼容值；新玩法不进入 */
    GAME_MODE_ONLINE,           /* 旧兼容值 */
    GAME_MODE_LINE7_HOLD,       /* 旧名称；现在表示九格全亮、八线待领取 */
    GAME_MODE_JACKPOT_WAIT,     /* 等待持久化结算及彩金应答 */
    GAME_MODE_TICKET_HOLD,      /* 领取后短暂显示，再启动吐币 */
    GAME_MODE_TICKET_SKIP_HOLD,
    GAME_MODE_OVER,             /* 重复落点失败及清场 */
    GAME_MODE_SETTING,
    GAME_MODE_ACCOUNT,
    GAME_MODE_FAULT
} Game_Mode;

/* App_Init 调用一次，恢复账目/九宫格并启动自检。 */
void Game_Init(void);
/* App_Loop 持续调用；推进输入、游戏、兑奖、账目及故障处理。 */
void Game_Task(void);
Game_Mode Game_GetMode(void);

/* 当前或最近一次落币：bit0=IN15，bit1=IN16；接受新开始时清零。
 * Count 的 input 参数为 0/1，返回经过消抖的触发次数。
 * 当前只记录，尚未定义附加效果。 */
uint8_t Game_GetTransitMask(void);
uint16_t Game_GetTransitCount(uint8_t input);
/* bit0..8 对应九宫格 1..9。 */
uint16_t Game_GetGridMask(void);

/* 保留原账目字段含义，避免改变掉电余额；显示统一由主任务刷新。
 * 左屏=彩金，中央=剩余局数，右屏=当前奖励/兑奖余量。 */
void Game_SetScore(uint16_t value); /* 本轮未领取连线奖励 */
void Game_SetPrize(uint16_t value); /* 已领取、待支付的余额 */
void Game_SetCoin(uint16_t value);  /* 剩余开始次数 */

#ifdef __cplusplus
}
#endif

#endif
