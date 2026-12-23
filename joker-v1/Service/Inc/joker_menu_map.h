#ifndef JOKER_MENU_MAP_H
#define JOKER_MENU_MAP_H
#include "setting.h"
/* Shared by the cabinet and the radio. Only page indices are zero based. */
static const uint8_t s_setting_page_to_param[15] =
{
    SETTING_PARAM_AWARD_MODE,
    SETTING_PARAM_COIN_TO_POINT,
    SETTING_PARAM_COINS_PER_POINT,
    SETTING_PARAM_LOTTERY_PAYOUT_PERCENT,
    SETTING_PARAM_TICKETS_PER_COIN,
    SETTING_PARAM_CLEAR_ACCOUNT,
    SETTING_PARAM_FACTORY_RESET,
    SETTING_PARAM_COMBINED_TICKETS_PER_COIN,
    SETTING_PARAM_CARD_RATIO,
    SETTING_PARAM_IMMEDIATE_AWARD,
    SETTING_PARAM_JACKPOT_COINS_PER_POINT,
    SETTING_PARAM_MAJOR_POOL_STAKE_INTERVAL,
    SETTING_PARAM_RS485_ADDRESS,
    SETTING_PARAM_VOLUME,
    SETTING_PARAM_STANDBY_SOUND_ENABLE
};
static const uint8_t s_major_pool_interval_by_tier[5] = {30U, 20U, 15U, 10U, 5U};

static uint8_t Menu_GetMajorPoolTier(void)
{
    uint8_t i;
    uint16_t interval = Setting_GetValue(SETTING_PARAM_MAJOR_POOL_STAKE_INTERVAL);
    for (i = 0U; i < 5U; i++)
        if (interval == s_major_pool_interval_by_tier[i]) return (uint8_t)(i + 1U);
    return 3U;
}

#endif
