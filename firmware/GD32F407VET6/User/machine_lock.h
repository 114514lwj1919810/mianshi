#ifndef MACHINE_LOCK_H
#define MACHINE_LOCK_H

#include <stdint.h>

typedef struct {
    uint32_t h1_minutes;
    uint32_t h2_coin_in;
    uint32_t h3_coin_out;
    uint32_t h4_check;
    int64_t h5_profit;
    uint32_t h6_count;
} MachineLockChallenge;

typedef struct {
    uint32_t interval_minutes;
    uint32_t profit_coins;
    uint32_t mode;
    uint32_t revision;
    uint32_t total_minutes;
    uint32_t cycle_minutes;
    uint8_t locked;
    MachineLockChallenge challenge;
} MachineLockStatus;

uint8_t MachineLock_Init(uint32_t now_ms);
uint8_t MachineLock_Tick(uint32_t now_ms, uint8_t safe_to_save);
uint8_t MachineLock_SetConfig(uint32_t mode, uint32_t minutes, uint32_t coins, int64_t net_coins);
uint32_t MachineLock_CycleProfitCoins(int64_t net_coins);
uint8_t MachineLock_TryLock(uint8_t safe_to_stop, int64_t profit, int64_t net_coins,
                            uint64_t coin_in, uint64_t coin_out, uint32_t entropy);
uint8_t MachineLock_Unlock(uint32_t code, int64_t net_coins);
uint8_t MachineLock_CompleteReport(int64_t net_coins);
uint8_t MachineLock_ResetAccounting(void);
uint8_t MachineLock_Rebase(int64_t baseline);
uint32_t MachineLock_Calculate(const MachineLockChallenge *challenge);
void MachineLock_GetStatus(MachineLockStatus *status);

#endif
