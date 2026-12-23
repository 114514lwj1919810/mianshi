#ifndef BOOM_AWARD_H
#define BOOM_AWARD_H
#include <stdint.h>
/* IDs 0..8 characters, 9/10/11 = 3/5/10 coins, 12 = no award. */
typedef struct {
    uint32_t serial;
    uint16_t grid, score, coins, prize_before;
    uint8_t result, source;
} BoomAward_Result;
void BoomAward_Init(void);
uint8_t BoomAward_OnStake(void);
uint8_t BoomAward_Begin(uint8_t input);
uint8_t BoomAward_Select(uint16_t grid, uint16_t score, uint8_t failed);
uint8_t BoomAward_GetPending(BoomAward_Result *result);
uint8_t BoomAward_Complete(void);
uint8_t BoomAward_Busy(void);
uint8_t BoomAward_Reset(void);
uint8_t BoomAward_Defaults(void);
uint16_t BoomAward_Config(uint8_t index);
void BoomAward_Adjust(uint8_t index, uint8_t increase);
uint32_t BoomAward_Account(uint8_t index);
uint8_t BoomAward_Error(void);
#endif
