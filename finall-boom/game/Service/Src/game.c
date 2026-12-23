/* Boom 3x3 game, based on joker-v1. Operator menus and device handling retained. */
#include "game.h"
#include "account.h"
#include "award_lamp.h"
#include "audio_manager.h"
#include "coin.h"
#include "eye.h"
#include "fault.h"
#include "gift_light.h"
#include "gtim.h"
#include "key.h"
#include "jackpot.h"
#include "jackpot_display.h"
#include "meter.h"
#include "lottery.h"
#include "machine_address.h"
#include "machine_lock.h"
#include "product_variant.h"
#include "motor.h"
#include "payout.h"
#include "pcf8563.h"
#include "segment.h"
#include "score.h"
#include "remote_config.h"
#include "self_test.h"
#ifdef BOOT_APP_BASE
#include "boot_contract.h"
#endif
#include "setting.h"
#include "shake.h"
#include "solenoid.h"
#include "standby.h"
#include "ticket.h"
#include "wiper_motor.h"
#include <string.h>
#ifdef BOOM_SCREEN_GAME
#include "boom_award.h"
#include "boom_screen.h"
static uint8_t s_boom_screen_started, s_boom_chosen, s_boom_output_started;
static void Game_BoomTask(void);
#endif
#define GAME_SCORE_CHANNEL_MASK       SCORE_GRID_MASK
#define GAME_SOLENOID_PULSE_MS        500U
#define GAME_DROP_CHANNEL_JAM_MS      15000U
#define GAME_TICKET_SHOW_HOLD_MS      1200U
#define GAME_TICKET_CLEAR_HOLD_MS     5000U
#define GAME_CREDIT_TRANSFER_STEP_MS   250U
#define GAME_LINE7_AUTO_PAYOUT_MS  60000U
#define GAME_FAIL_BLINK_TOTAL_MS       800U
#define GAME_FAIL_BLINK_STEP_MS       200U
#define GAME_MENU_BLINK_MS            500U
#define GAME_SETTING_ACTION_ACK_MS   3000U
#define GAME_E14_BLINK_PERIOD_MS     2000U
#define GAME_E14_VISIBLE_MS          1000U
#define GAME_SETTING_ACTION_ACK_NONE 0xFFU
#define GAME_SETTING_VALUE_MAX        9999U
#ifdef BOOM_SCREEN_GAME
#define GAME_SETTING_PAGE_COUNT        23U
#define GAME_ACCOUNT_PAGE_COUNT        94U
#else
#define GAME_SETTING_PAGE_COUNT        26U
#define GAME_ACCOUNT_PAGE_COUNT        15U
#endif
#define GAME_ACCOUNT_DATE_PAGE_INDEX   0xFFU
#define GAME_ACCOUNT_CLOCK_PAGE_INDEX  10U
#define GAME_ACCOUNT_TIME_READ_MS      1000U
#define GAME_RTC_UART_DEBUG_ENABLE     0U
#define GAME_RTC_UART_PRINT_MS         1000U
#define GAME_RTC_BACKUP_CHECK_MS       1000U
#define GAME_ACCOUNT_TIME_FIELD_COUNT  3U
#define GAME_RTC_DEFAULT_YEAR          2026U
#define GAME_RTC_DEFAULT_MONTH         7U
#define GAME_RTC_DEFAULT_DAY           7U
#define GAME_RTC_DEFAULT_HOUR          10U
#define GAME_RTC_DEFAULT_MINUTE        30U
#define GAME_RTC_DEFAULT_SECOND        0U
#define GAME_AUDIO_BACK_IDLE           1U
#define GAME_AUDIO_BACK_LINE7       2U
#define GAME_AUDIO_TRIG_EXCHANGE       1U
#define GAME_AUDIO_TRIG_DROP           2U
#define GAME_AUDIO_TRIG_HIT_CHANNEL    3U
#define GAME_AUDIO_TRIG_COIN_IN        4U
#define GAME_AUDIO_TRIG_ENTER_SETTING  5U
#define GAME_AUDIO_TRIG_FAIL           6U
#define GAME_AUDIO_TRIG_NO_COIN        10U
#define GAME_AUDIO_TRIG_LINE_WIN       11U
#define GAME_AUDIO_TRIG_LINE5          17U
#define GAME_AUDIO_TRIG_LINE6          18U
#define GAME_AUDIO_TRIG_LINE7          19U
#define GAME_AUDIO_TRIG_JACKPOT_QUARTER 25U
#define GAME_AUDIO_TRIG_JACKPOT_HALF    26U
#define GAME_AUDIO_TRIG_JACKPOT_ALL     27U
typedef enum
{
    GAME_FAIL_SEQUENCE_NONE = 0U,
    GAME_FAIL_SEQUENCE_BLINK,
    GAME_FAIL_SEQUENCE_SOLENOID
} Game_FailSequence;
typedef enum
{
    GAME_JACKPOT_SETTLEMENT_NONE = 0U,
    GAME_JACKPOT_SETTLEMENT_BASE_PAYOUT,
    GAME_JACKPOT_SETTLEMENT_AWARD_WAIT,
    GAME_JACKPOT_SETTLEMENT_BONUS_PAYOUT
} Game_JackpotSettlementPhase;
static volatile Game_Mode s_game_mode = GAME_MODE_POST;
static volatile Game_Mode s_fault_resume_mode = GAME_MODE_IDLE;
static volatile uint8_t s_fault_game_motor_was_running = 0U;
static volatile uint8_t s_fault_payout_motor_was_running = 0U;
static volatile uint8_t s_fault_ticket_was_running = 0U;
static volatile uint8_t s_fault_wiper_was_running = 0U;
static volatile uint16_t s_game_score = 0U;
static volatile uint16_t s_game_prize = 0U;
static volatile uint16_t s_game_coin = 0U;
static volatile uint16_t s_coins_in_channel_mask = 0U;
static uint8_t s_transit_mask;
static uint16_t s_transit_count[2];
static void Game_UpdatePlayDisplay(void);
static uint8_t Game_OutputBusy(void);
static volatile uint32_t s_state_start_ms = 0U;
static volatile uint16_t s_line_payout_pending = 0U;
static volatile uint32_t s_ticket_display_remaining = 0U;
static volatile uint32_t s_ticket_clear_hold_start_ms = 0U;
static volatile uint8_t s_ticket_clear_hold_active = 0U;
static volatile uint8_t s_ticket_clear_wait_release = 0U;
static uint32_t s_credit_transfer_ms;
static void Game_EnterIdleOrReady(void);
static void Game_UpdateCreditTransfer(void)
{
    if ((Account_IsCreditTransfer() == 0U) ||
        
        (s_game_mode == GAME_MODE_POST) ||
        (s_game_mode == GAME_MODE_STANDBY) ||
        (s_game_mode == GAME_MODE_SETTING) ||
        (s_game_mode == GAME_MODE_ACCOUNT) ||
        (s_game_mode == GAME_MODE_FAULT) ||
        (s_game_mode == GAME_MODE_TICKET_HOLD) ||
        (s_game_mode == GAME_MODE_TICKET_SKIP_HOLD) ||
        (Gtim_IsElapsed(s_credit_transfer_ms,
                        GAME_CREDIT_TRANSFER_STEP_MS) == 0U))
    {
        return;
    }
    
    if (s_game_coin >= 9999U)
    {
        return;
    }
    s_credit_transfer_ms = Gtim_NowMs();
    
    Game_SetPrize((uint16_t)(s_game_prize - 1U));
    Game_SetCoin((uint16_t)(s_game_coin + 1U));
    if (s_game_prize == 0U)
    {
        Account_SetCreditTransfer(0U);
        
        if ((s_game_mode == GAME_MODE_IDLE) ||
            (s_game_mode == GAME_MODE_READY))
        {
            Game_EnterIdleOrReady();
        }
    }
}




static volatile uint32_t s_card_payout_remaining = 0U;
static volatile uint16_t s_card_payout_x = 0U;
static volatile uint16_t s_card_payout_y = 0U;
static volatile uint8_t s_card_payout_requested = 0U;
static volatile uint8_t s_redeeming_credits = 0U;
static volatile uint32_t s_line_payout_hold_start_ms = 0U;
static volatile uint8_t s_line7_lock_active = 0U;
static volatile uint8_t s_line7_settlement_started = 0U;
static volatile uint32_t s_line7_hold_start_ms = 0U;
static volatile uint16_t s_fail_eye_blink_mask = 0U;
static volatile uint8_t s_fail_eye_blink_visible = 0U;
static volatile uint32_t s_fail_eye_blink_start_ms = 0U;
static volatile uint32_t s_fail_eye_blink_last_ms = 0U;
static volatile uint8_t s_drop_result_waiting = 0U;
static volatile uint32_t s_drop_result_wait_start_ms = 0U;
static volatile uint16_t s_drop_start_active_mask = 0U;
static volatile uint8_t s_setting_page_index = 0U;
static volatile uint8_t s_setting_value_selected = 0U;
static volatile uint8_t s_setting_action_ack_param = GAME_SETTING_ACTION_ACK_NONE;
static volatile uint32_t s_setting_action_ack_start_ms = 0U;
static volatile uint8_t s_account_page_index = 0U;
static Pcf8563_Time s_account_time_cache = {0U};
static uint8_t s_account_time_valid = 0U;
static uint32_t s_account_time_last_read_ms = 0U;
static volatile uint8_t s_account_time_edit_active = 0U;
static volatile uint8_t s_account_time_field_index = 0U;
static volatile uint16_t s_coin_input_remainder = 0U;
static uint8_t s_audio_back_index = 0U;
static uint8_t s_e15_background_stopped = 0U;
static uint8_t s_e14_blink_active = 0U;
static uint32_t s_e14_blink_start_ms = 0U;
static uint8_t s_award_lamp_payout_started = 0U;
static uint8_t s_lottery_award_output_active = 0U;
static Game_FailSequence s_fail_sequence = GAME_FAIL_SEQUENCE_NONE;
static uint8_t s_round_has_gift_light = 0U;
static Game_JackpotSettlementPhase s_jackpot_settlement_phase =
    GAME_JACKPOT_SETTLEMENT_NONE;
static uint8_t s_jackpot_tier_pending = 0U;
static uint8_t s_jackpot_round_had_gift = 0U;
static uint8_t s_jackpot_recovery_tier = 0U;
static uint8_t s_settlement_checkpoint_pending;
#if (GAME_RTC_UART_DEBUG_ENABLE != 0U)
static uint32_t s_rtc_uart_last_print_ms = 0U;
#endif
static uint32_t s_rtc_backup_last_check_ms = 0U;
static uint32_t s_rtc_backup_last_minute_stamp = 0xFFFFFFFFUL;
static const uint8_t s_setting_page_to_param[GAME_SETTING_PAGE_COUNT] =
{
    SETTING_PARAM_AWARD_MODE,
    SETTING_PARAM_COINS_PER_POINT,
    SETTING_PARAM_LOTTERY_PAYOUT_PERCENT,
    SETTING_PARAM_TICKETS_PER_COIN,
    SETTING_PARAM_LOTTERY_DIFFICULTY,
    SETTING_PARAM_CLEAR_ACCOUNT,
    SETTING_PARAM_FACTORY_RESET,
    SETTING_PARAM_VOLUME,
    SETTING_PARAM_JACKPOT_BASE,
    SETTING_PARAM_CARD_RATIO,
    SETTING_PARAM_STANDBY_SOUND_ENABLE,
    SETTING_PARAM_JACKPOT_COINS_PER_POINT,
#ifdef BOOM_SCREEN_GAME
    SETTING_PARAM_RS485_ADDRESS,
    100U,101U,102U,103U,104U,105U,106U,107U,
    SETTING_PARAM_RECOVERY_DROP,
    108U /* Fixed manual ordinary-line collection, displayed as 0. */
#else
    SETTING_PARAM_GIFT_CONTROL_MODE,
    SETTING_PARAM_GIFT_AWARD_INTENSITY,
    SETTING_PARAM_GIFT_1_TENDENCY,
    SETTING_PARAM_GIFT_2_TENDENCY,
    SETTING_PARAM_GIFT_3_TENDENCY,
    SETTING_PARAM_COIN_10_TENDENCY,
    SETTING_PARAM_COIN_5_TENDENCY,
    SETTING_PARAM_COIN_3_TENDENCY,
    SETTING_PARAM_ADJACENT_GIFT_TENDENCY,
    SETTING_PARAM_GIFT_MAX_DIRECT_LINE,
    SETTING_PARAM_HIGH_LINE_TENDENCY,
    SETTING_PARAM_RS485_ADDRESS,
    SETTING_PARAM_IMMEDIATE_AWARD,
    SETTING_PARAM_RECOVERY_DROP
#endif
};
static uint32_t Game_CalcTicketPulseCount(uint16_t prize_count);
static uint8_t Game_StartCardPayout(void);
static void Game_HandleTicketKey(void);
static uint8_t Game_AddLinePrizeAndHold(uint16_t line_prize,
                                        uint16_t jackpot_prize);
static uint8_t Game_BeginLineSettlement(void);
static uint8_t Game_CompleteLineSettlement(uint16_t line_prize,
                                           uint16_t jackpot_prize);
static void Game_UpdateJackpotSettlement(void);
static uint8_t Game_TrySkipTicketOutput(void);
static void Game_UpdateTicketClearHold(void);
static void Game_StopJackpotLinePresentation(void);
static void Game_FinishLineRound(void);
static void Game_StartFailEyeBlink(uint16_t eye_mask);
static void Game_UpdateE14Display(void);
static void Game_UpdateFailEyeBlink(void);
static void Game_PlayJackpotAwardAudio(uint8_t tier);
static void Game_AudioSetBack(uint8_t index);
static void Game_AudioUpdateBack(void);
static void Game_EnterIdleOrReady(void);
static void Game_ProcessCoinCount(uint32_t coin_count);
static void Game_ResetDropResultWait(void);
static void Game_StartLine7Settlement(void);
static void Game_UpdateLine7Settlement(void);
static uint8_t Game_MenuBlinkVisible(void);
static void Game_DiscardMenuPlayInputs(void);
static void Game_RestoreGameDisplay(void);
static void Game_RestoreOutputsAfterFault(void);
static void Game_EnterSettingMode(void);
static void Game_EnterAccountMode(void);
static void Game_EnterAccountPage(uint8_t page_number);
static void Game_LeaveMenuMode(void);
static void Game_ShowValueOnMiddleRight(uint32_t value);
static void Game_ShowActualCoinDifference(void);
static uint8_t Game_GetSettingParamIndex(void);
static uint32_t Game_GetAccountPageValue(uint8_t page_index);
static uint16_t Game_CalcCreditFromCoinPulse(uint32_t coin_count);
static void Game_ProcessClearAccountRequest(void);
static void Game_ApplySettingExitActions(void);
static void Game_UpdateSettingActionAcknowledge(uint8_t param_index);
static void Game_ShowSettingPage(void);
static void Game_ShowAccountPage(void);
static void Game_TaskSettingMode(void);
static void Game_TaskAccountMode(void);
#if (GAME_RTC_UART_DEBUG_ENABLE != 0U)
static void Game_PrintRtcToUart(void);
#endif
static uint8_t Game_IsAccountTimePage(void);
static uint8_t Game_IsPcfTimeUsable(const Pcf8563_Time *time);
static void Game_FillDefaultRtcTime(Pcf8563_Time *time);
static void Game_AccountTimeToPcf(const Account_RtcTime *saved_time, Pcf8563_Time *rtc_time);
static void Game_SaveRtcTimeToAccount(const Pcf8563_Time *time);
static uint8_t Game_LoadAccountTimeForDisplay(void);
static void Game_RestoreRtcFromAccount(void);
static void Game_RtcBackupTask(void);
static uint8_t Game_DaysInMonth(uint16_t year, uint8_t month);
static void Game_ClampAccountTimeCacheDay(void);
static void Game_AdjustAccountTime(uint8_t increase);
#if (GAME_RTC_UART_DEBUG_ENABLE != 0U)
static void Game_PrintRtcToUart(void)
{
    Pcf8563_Time now;
    if (Gtim_IsElapsed(s_rtc_uart_last_print_ms, GAME_RTC_UART_PRINT_MS) == 0U)
    {
        return;
    }
    s_rtc_uart_last_print_ms = Gtim_NowMs();
    if (Pcf8563_ReadTime(&now) != 0U)
    {
        printf("RTC=PCF8563 %04u-%02u-%02u %02u:%02u:%02u VL=%u err=%u ready=%u\r\n",
               (unsigned int)now.year,
               (unsigned int)now.month,
               (unsigned int)now.day,
               (unsigned int)now.hour,
               (unsigned int)now.minute,
               (unsigned int)now.second,
               (unsigned int)now.voltage_low,
               (unsigned int)Pcf8563_GetLastErrorCode(),
               (unsigned int)Pcf8563_IsReady());
    }
    else
    {
        printf("RTC=PCF8563 read_fail err=%u ready=%u\r\n",
               (unsigned int)Pcf8563_GetLastErrorCode(),
               (unsigned int)Pcf8563_IsReady());
    }
}
#endif
static uint8_t Game_IsAccountTimePage(void)
{
    return ((s_account_page_index == GAME_ACCOUNT_DATE_PAGE_INDEX) ||
            (s_account_page_index == GAME_ACCOUNT_CLOCK_PAGE_INDEX)) ? 1U : 0U;
}
static uint8_t Game_IsPcfTimeUsable(const Pcf8563_Time *time)
{
    return Pcf8563_IsTimeValidValue(time);
}
static void Game_FillDefaultRtcTime(Pcf8563_Time *time)
{
    if (time == 0)
    {
        return;
    }
    time->year = GAME_RTC_DEFAULT_YEAR;
    time->month = GAME_RTC_DEFAULT_MONTH;
    time->day = GAME_RTC_DEFAULT_DAY;
    time->weekday = 0U;
    time->hour = GAME_RTC_DEFAULT_HOUR;
    time->minute = GAME_RTC_DEFAULT_MINUTE;
    time->second = GAME_RTC_DEFAULT_SECOND;
    time->voltage_low = 0U;
}
static void Game_AccountTimeToPcf(const Account_RtcTime *saved_time, Pcf8563_Time *rtc_time)
{
    if ((saved_time == 0) || (rtc_time == 0))
    {
        return;
    }
    rtc_time->year = saved_time->year;
    rtc_time->month = saved_time->month;
    rtc_time->day = saved_time->day;
    rtc_time->weekday = 0U;
    rtc_time->hour = saved_time->hour;
    rtc_time->minute = saved_time->minute;
    rtc_time->second = saved_time->second;
    rtc_time->voltage_low = 0U;
}
static void Game_SaveRtcTimeToAccount(const Pcf8563_Time *time)
{
    Account_RtcTime saved_time;
    if (Game_IsPcfTimeUsable(time) == 0U)
    {
        return;
    }
    saved_time.year = time->year;
    saved_time.month = time->month;
    saved_time.day = time->day;
    saved_time.hour = time->hour;
    saved_time.minute = time->minute;
    saved_time.second = time->second;
    saved_time.valid = 1U;
    Account_SetRtcTime(&saved_time);
}
static uint8_t Game_LoadAccountTimeForDisplay(void)
{
    Account_RtcTime saved_time;
    if ((s_account_time_valid != 0U) &&
        (Game_IsPcfTimeUsable(&s_account_time_cache) != 0U))
    {
        return 1U;
    }
    if (Pcf8563_ReadTime(&s_account_time_cache) != 0U)
    {
        if (Game_IsPcfTimeUsable(&s_account_time_cache) != 0U)
        {
            s_account_time_valid = 1U;
            return 1U;
        }
    }
    Account_GetRtcTime(&saved_time);
    if (saved_time.valid != 0U)
    {
        Game_AccountTimeToPcf(&saved_time, &s_account_time_cache);
        s_account_time_valid = 1U;
        return 1U;
    }
    Game_FillDefaultRtcTime(&s_account_time_cache);
    s_account_time_valid = 1U;
    return 1U;
}
static void Game_RestoreRtcFromAccount(void)
{
    Account_RtcTime saved_time;
    Pcf8563_Time rtc_time;
    Account_GetRtcTime(&saved_time);
    if (saved_time.valid == 0U)
    {
        if (Pcf8563_ReadTime(&rtc_time) != 0U)
        {
            if (Game_IsPcfTimeUsable(&rtc_time) != 0U)
            {
                Game_SaveRtcTimeToAccount(&rtc_time);
            }
        }
        return;
    }
    Game_AccountTimeToPcf(&saved_time, &rtc_time);
    if (Pcf8563_SetTime(&rtc_time) != 0U)
    {
        s_account_time_cache = rtc_time;
        s_account_time_valid = 1U;
        s_account_time_last_read_ms = Gtim_NowMs();
        s_rtc_backup_last_minute_stamp = 0xFFFFFFFFUL;
    }
}
static void Game_RtcBackupTask(void)
{
    Account_RtcTime saved_time;
    Pcf8563_Time now;
    uint32_t minute_stamp;
    if (Gtim_IsElapsed(s_rtc_backup_last_check_ms, GAME_RTC_BACKUP_CHECK_MS) == 0U)
    {
        return;
    }
    s_rtc_backup_last_check_ms = Gtim_NowMs();
    if (Pcf8563_ReadTime(&now) == 0U)
    {
        return;
    }
    if (Game_IsPcfTimeUsable(&now) != 0U)
    {
        minute_stamp = ((uint32_t)now.year * 100000000UL) +
                       ((uint32_t)now.month * 1000000UL) +
                       ((uint32_t)now.day * 10000UL) +
                       ((uint32_t)now.hour * 100UL) +
                       (uint32_t)now.minute;
        if (minute_stamp != s_rtc_backup_last_minute_stamp)
        {
            s_rtc_backup_last_minute_stamp = minute_stamp;
            Game_SaveRtcTimeToAccount(&now);
        }
        return;
    }
    Account_GetRtcTime(&saved_time);
    if (saved_time.valid != 0U)
    {
        Game_AccountTimeToPcf(&saved_time, &now);
        (void)Pcf8563_SetTime(&now);
        s_account_time_cache = now;
        s_account_time_valid = 1U;
    }
}
static uint8_t Game_DaysInMonth(uint16_t year, uint8_t month)
{
    if ((month == 4U) || (month == 6U) || (month == 9U) || (month == 11U))
    {
        return 30U;
    }
    if (month == 2U)
    {
        if (((year % 400U) == 0U) ||
            (((year % 4U) == 0U) && ((year % 100U) != 0U)))
        {
            return 29U;
        }
        return 28U;
    }
    return 31U;
}
static void Game_ClampAccountTimeCacheDay(void)
{
    uint8_t max_day;
    max_day = Game_DaysInMonth(s_account_time_cache.year, s_account_time_cache.month);
    if (s_account_time_cache.day > max_day)
    {
        s_account_time_cache.day = max_day;
    }
}
static void Game_AdjustAccountTime(uint8_t increase)
{
    if (Game_LoadAccountTimeForDisplay() == 0U)
    {
        return;
    }
    if (s_account_page_index == GAME_ACCOUNT_DATE_PAGE_INDEX)
    {
        if (s_account_time_field_index == 0U)
        {
            if (increase != 0U)
            {
                s_account_time_cache.year = (s_account_time_cache.year >= 2099U) ? 2024U : (uint16_t)(s_account_time_cache.year + 1U);
            }
            else
            {
                s_account_time_cache.year = (s_account_time_cache.year <= 2024U) ? 2099U : (uint16_t)(s_account_time_cache.year - 1U);
            }
            Game_ClampAccountTimeCacheDay();
        }
        else if (s_account_time_field_index == 1U)
        {
            if (increase != 0U)
            {
                s_account_time_cache.month = (s_account_time_cache.month >= 12U) ? 1U : (uint8_t)(s_account_time_cache.month + 1U);
            }
            else
            {
                s_account_time_cache.month = (s_account_time_cache.month <= 1U) ? 12U : (uint8_t)(s_account_time_cache.month - 1U);
            }
            Game_ClampAccountTimeCacheDay();
        }
        else
        {
            if (increase != 0U)
            {
                s_account_time_cache.day++;
                if (s_account_time_cache.day > Game_DaysInMonth(s_account_time_cache.year, s_account_time_cache.month))
                {
                    s_account_time_cache.day = 1U;
                }
            }
            else
            {
                if (s_account_time_cache.day <= 1U)
                {
                    s_account_time_cache.day = Game_DaysInMonth(s_account_time_cache.year, s_account_time_cache.month);
                }
                else
                {
                    s_account_time_cache.day--;
                }
            }
        }
    }
    else
    {
        if (s_account_time_field_index == 0U)
        {
            if (increase != 0U)
            {
                s_account_time_cache.hour = (s_account_time_cache.hour >= 23U) ? 0U : (uint8_t)(s_account_time_cache.hour + 1U);
            }
            else
            {
                s_account_time_cache.hour = (s_account_time_cache.hour == 0U) ? 23U : (uint8_t)(s_account_time_cache.hour - 1U);
            }
        }
        else if (s_account_time_field_index == 1U)
        {
            if (increase != 0U)
            {
                s_account_time_cache.minute = (s_account_time_cache.minute >= 59U) ? 0U : (uint8_t)(s_account_time_cache.minute + 1U);
            }
            else
            {
                s_account_time_cache.minute = (s_account_time_cache.minute == 0U) ? 59U : (uint8_t)(s_account_time_cache.minute - 1U);
            }
        }
        else
        {
            if (increase != 0U)
            {
                s_account_time_cache.second = (s_account_time_cache.second >= 59U) ? 0U : (uint8_t)(s_account_time_cache.second + 1U);
            }
            else
            {
                s_account_time_cache.second = (s_account_time_cache.second == 0U) ? 59U : (uint8_t)(s_account_time_cache.second - 1U);
            }
        }
    }
    s_account_time_cache.weekday = 0U;
    s_account_time_cache.voltage_low = 0U;
    if (Pcf8563_SetTime(&s_account_time_cache) != 0U)
    {
        Game_SaveRtcTimeToAccount(&s_account_time_cache);
        (void)Account_SaveNow();
        s_account_time_valid = 1U;
        s_account_time_last_read_ms = Gtim_NowMs();
        s_rtc_backup_last_minute_stamp = 0xFFFFFFFFUL;
    }
}
static uint32_t Game_CalcTicketPulseCount(uint16_t prize_count)
{
    uint32_t ticket_count;
    if (prize_count == 0U)
    {
        return 0U;
    }
    ticket_count = (uint32_t)prize_count * (uint32_t)Setting_GetTicketsPerCoin();
    if (ticket_count > TICKET_PENDING_MAX)
    {
        ticket_count = TICKET_PENDING_MAX;
    }
    return ticket_count;
}
static void Game_RecordReturnCommitment(uint16_t prize_count)
{
    uint32_t output_count;
    if (s_redeeming_credits != 0U) return;
    output_count = 0U;
    if (Setting_IsCoinPayoutEnabled() != 0U)
    {
        output_count++;
    }
    if (Setting_IsTicketPayoutEnabled() != 0U)
    {
        output_count++;
    }
    if (Setting_IsCardPayoutEnabled() != 0U)
    {
        output_count++;
    }
    Account_AddReturnCommitment((uint32_t)prize_count * output_count);
}


static uint8_t Game_AddLinePrizeAndHold(uint16_t line_prize,
                                        uint16_t jackpot_prize)
{
    uint32_t next_pending;
    uint32_t ticket_count;
    uint32_t next_prize;
    uint32_t total_prize;
    uint16_t prize_count;
    total_prize = (uint32_t)line_prize + jackpot_prize;
    if (total_prize > 65535U)
    {
        total_prize = 65535U;
        if (line_prize >= 65535U)
        {
            jackpot_prize = 0U;
        }
        else
        {
            jackpot_prize = (uint16_t)(65535U - line_prize);
        }
    }
    prize_count = (uint16_t)total_prize;
    if (prize_count == 0U)
    {
        return 0U;
    }
    if (Setting_IsCardPayoutEnabled() != 0U)
    {
        if (s_redeeming_credits == 0U)
        {
            Account_AddLineTicket(line_prize);
            Jackpot_AddLocalPayout(jackpot_prize);
        }
        Game_RecordReturnCommitment(prize_count);
        next_prize = (uint32_t)s_game_prize + prize_count;
        if (next_prize > 65535U)
        {
            next_prize = 65535U;
        }
        Game_SetPrize((uint16_t)next_prize);
        s_line_payout_pending = 0U;
        s_ticket_display_remaining = 0U;
        Game_EnterIdleOrReady();
        return 1U;
    }
    ticket_count = 0U;
    if (Setting_IsTicketPayoutEnabled() != 0U)
    {
        ticket_count = Game_CalcTicketPulseCount(prize_count);
        if ((ticket_count == 0U) || (Ticket_Add(ticket_count) == 0U))
        {
            return 0U;
        }
    }
    if (s_redeeming_credits == 0U)
    {
        Account_AddLineTicket(line_prize);
        Jackpot_AddLocalPayout(jackpot_prize);
    }
    Game_RecordReturnCommitment(prize_count);
    if (Setting_IsCoinPayoutEnabled() == 0U)
    {
        next_prize = (uint32_t)s_game_prize + ticket_count;
        if (next_prize > 65535U)
        {
            next_prize = 65535U;
        }
        s_ticket_display_remaining += ticket_count;
        if (s_ticket_display_remaining > 65535U)
        {
            s_ticket_display_remaining = 65535U;
        }
        Game_SetPrize((uint16_t)next_prize);
        s_line_payout_pending = 0U;
        s_line_payout_hold_start_ms = Gtim_NowMs();
        Game_EnterIdleOrReady();
        return 1U;
    }
    next_prize = (uint32_t)s_game_prize + prize_count;
    if (next_prize > 65535U)
    {
        next_prize = 65535U;
    }
    Game_SetPrize((uint16_t)next_prize);
    s_ticket_display_remaining = 0U;
    next_pending = (uint32_t)s_line_payout_pending + prize_count;
    if (next_pending > 65535U)
    {
        next_pending = 65535U;
    }
    s_line_payout_pending = (uint16_t)next_pending;
    s_line_payout_hold_start_ms = Gtim_NowMs();
    if (s_line7_lock_active != 0U)
    {
        s_line_payout_hold_start_ms -= GAME_TICKET_SHOW_HOLD_MS;
    }
    s_state_start_ms = s_line_payout_hold_start_ms;
    s_game_mode = GAME_MODE_TICKET_HOLD;
    return 1U;
}
static void Game_FinishLineRound(void)
{
    Solenoid_Pulse(GAME_SOLENOID_PULSE_MS);
    Account_AddGameRound(1U);
    s_coins_in_channel_mask = 0U;
    s_round_has_gift_light = 0U;
    Game_SetScore(0U);
    Segment_EyeLedClearAll();
    Segment_GridShowMask(0U);
}

static uint8_t Game_StartCardPayout(void)
{
    uint16_t coins_per_batch;
    uint16_t cards_per_batch;
    uint32_t batch_count;
    uint32_t card_count;
    uint16_t score_remainder;
    if ((Account_IsCreditTransfer() != 0U) ||
        (Setting_IsCardPayoutEnabled() == 0U) ||
        (s_card_payout_remaining != 0U))
    {
        return 0U;
    }
    coins_per_batch = Setting_GetCardCoinsPerBatch();
    cards_per_batch = Setting_GetCardsPerBatch();
    if ((coins_per_batch == 0U) || (cards_per_batch == 0U) ||
        (s_game_prize < coins_per_batch))
    {
        return 0U;
    }
    batch_count = (uint32_t)s_game_prize / coins_per_batch;
    card_count = batch_count * cards_per_batch;
    score_remainder = (uint16_t)((uint32_t)s_game_prize % coins_per_batch);
    if ((card_count == 0U) || (Ticket_Add(card_count) == 0U))
    {
        return 0U;
    }
    s_card_payout_remaining = card_count;
    s_card_payout_x = coins_per_batch;
    s_card_payout_y = cards_per_batch;
    Game_SetPrize(score_remainder);
    Account_SetCardPayoutPending(card_count, coins_per_batch, cards_per_batch);
    (void)Account_SaveNow();
    Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_LINE_WIN);
    return 1U;
}
static void Game_HandleTicketKey(void)
{
    if (Game_OutputBusy() != 0U) return;
    if ((s_game_score == 0U) &&
        (Score_GetJackpotTier(s_coins_in_channel_mask) == 0U))
    {
        (void)Game_StartCardPayout();
        return;
    }
    s_card_payout_requested = Setting_IsCardPayoutEnabled();
    (void)Game_BeginLineSettlement();
}





static uint8_t Game_CompleteLineSettlement(uint16_t line_prize,
                                           uint16_t jackpot_prize)
{
    uint32_t total_prize;
    if (Game_AddLinePrizeAndHold(line_prize, jackpot_prize) == 0U)
    {
        return 0U;
    }
    if (s_round_has_gift_light != 0U)
    {
        total_prize = (uint32_t)line_prize + jackpot_prize;
        Account_AddGiftWinValue(total_prize);
    }
    Game_FinishLineRound();
    if ((s_card_payout_requested != 0U) &&
        (Setting_IsCardPayoutEnabled() != 0U))
    {
        s_card_payout_requested = 0U;
        (void)Game_StartCardPayout();
    }
    return 1U;
}
static uint8_t Game_BeginLineSettlement(void)
{
    if (Game_OutputBusy() != 0U) return 0U;
    if (Score_GetJackpotTier(s_coins_in_channel_mask) == 0U)
        return Game_CompleteLineSettlement(s_game_score, 0U);

    /* Save ordinary award plus the durable 100%-pool claim together. */
#ifdef BOOM_SCREEN_GAME
    if (Game_AddLinePrizeAndHold(100U, 0U) == 0U) return 0U;
#endif
    s_jackpot_tier_pending = 7U;
    s_jackpot_round_had_gift = 0U;
    s_jackpot_settlement_phase = GAME_JACKPOT_SETTLEMENT_BASE_PAYOUT;
    s_line7_settlement_started = 1U;
    Game_FinishLineRound();
    Account_SetJackpotSettlement((uint8_t)s_jackpot_settlement_phase, 7U, 0U);
    s_settlement_checkpoint_pending = 1U;
    s_game_mode = GAME_MODE_JACKPOT_WAIT;
#ifdef BOOM_SCREEN_GAME
    /* Drain the 100-coin base queue before requesting the pool award. */
    if(s_line_payout_pending)s_game_mode=GAME_MODE_TICKET_HOLD;
#endif
    return 1U;
}



static void Game_StopJackpotLinePresentation(void)
{
    JackpotDisplay_SetBlink(0U);
}
static uint8_t Game_IsJackpotOutputComplete(void)
{
    if (s_ticket_clear_wait_release != 0U) return 0U;
    if (Account_IsCreditTransfer() != 0U) return 0U;
    if ((s_line_payout_pending != 0U) ||
        (Payout_IsBusy() != 0U) ||
        (Ticket_IsBusy() != 0U) ||
        (s_card_payout_remaining != 0U))
    {
        return 0U;
    }
    if ((Setting_IsCardPayoutEnabled() == 0U) &&
        (s_game_prize != 0U) &&
        (Ticket_HasFault() == 0U))
    {
        return 0U;
    }
    return 1U;
}
static uint8_t Game_TrySkipTicketOutput(void)
{
    uint32_t skipped_count;
    uint32_t skipped_coin = Payout_SkipRemaining();
    uint16_t real_coin = Payout_TakePaidCount();
    skipped_coin += s_line_payout_pending;
    s_line_payout_pending = 0U;
    if ((skipped_coin != 0U) || (real_coin != 0U))
    {
        Account_AddTotalPayout((uint32_t)skipped_coin + real_coin);
        if (real_coin != 0U) Meter_AddPulse(METER_PAYOUT_OUT, real_coin);
        Game_SetPrize(0U);
    }
    if ((Setting_IsTicketPayoutEnabled() == 0U) ||
        (Setting_IsCardPayoutEnabled() != 0U) ||
        (Ticket_GetRemaining() == 0U))
    {
        Game_EnterIdleOrReady();
        return (skipped_coin != 0U) ? 1U : 0U;
    }
    skipped_count = Ticket_SkipRemaining();
    if (skipped_count == 0U)
    {
        return 0U;
    }
    Account_AddTicketOut(skipped_count, Setting_GetTicketsPerCoin());
    s_ticket_display_remaining = 0U;
    Game_SetPrize(0U);
    Game_EnterIdleOrReady();
    return 1U;
}
static void Game_UpdateTicketClearHold(void)
{
    uint8_t ticket_batch_active;
    if (s_ticket_clear_wait_release != 0U)
    {
        if (Key_IsPressed(KEY_CLEAR) == 0U)
        {
            s_ticket_clear_wait_release = 0U;
            (void)Key_TakePress(KEY_CLEAR);
        }
        return;
    }
    ticket_batch_active =
        (((s_game_mode == GAME_MODE_IDLE) ||
          (s_game_mode == GAME_MODE_READY) ||
          (s_game_mode == GAME_MODE_JACKPOT_WAIT) ||
          (s_game_mode == GAME_MODE_TICKET_HOLD)) &&
         (Setting_IsCardPayoutEnabled() == 0U) &&
         (Account_IsCreditTransfer() == 0U) &&
         ((Ticket_GetRemaining() != 0U) || (Payout_GetRemaining() != 0U) ||
          (s_line_payout_pending != 0U))) ? 1U : 0U;
    if (ticket_batch_active == 0U)
    {
        if (s_ticket_clear_hold_active != 0U)
        {
            Ticket_Resume();
            Payout_Resume();
        }
        s_ticket_clear_hold_active = 0U;
        s_ticket_clear_hold_start_ms = 0U;
        return;
    }
    if (Key_IsPressed(KEY_CLEAR) != 0U)
    {
        if (s_ticket_clear_hold_active == 0U)
        {
            s_ticket_clear_hold_active = 1U;
            s_ticket_clear_hold_start_ms = Gtim_NowMs();
            Ticket_Pause();
            Payout_Pause();
        }
        else if (Gtim_IsElapsed(s_ticket_clear_hold_start_ms,
                                GAME_TICKET_CLEAR_HOLD_MS) != 0U)
        {
            s_ticket_clear_hold_active = 0U;
            s_ticket_clear_hold_start_ms = 0U;
            s_ticket_clear_wait_release = 1U;
            (void)Key_TakePress(KEY_CLEAR);
            (void)Game_TrySkipTicketOutput();
        }
        return;
    }
    if (s_ticket_clear_hold_active != 0U)
    {
        s_ticket_clear_hold_active = 0U;
        s_ticket_clear_hold_start_ms = 0U;
        (void)Key_TakePress(KEY_CLEAR);
        Ticket_Resume();
        Payout_Resume();
    }
}
static uint8_t Game_SettlementCheckpointReady(void)
{
    if (s_settlement_checkpoint_pending == 0U) return 1U;
    if (Account_SaveNow() == 0U) return 0U;
    if (((s_jackpot_settlement_phase == GAME_JACKPOT_SETTLEMENT_BONUS_PAYOUT) ||
         (s_jackpot_settlement_phase == GAME_JACKPOT_SETTLEMENT_NONE)) &&
        (Jackpot_ConfirmAward() == 0U)) return 0U;
    s_settlement_checkpoint_pending = 0U;
    return 1U;
}
static uint8_t Game_RestoreJackpotSettlement(void)
{
    uint8_t tier;
    uint8_t had_gift;
    uint8_t phase = Account_GetJackpotSettlement(&tier, &had_gift);
    if (phase == 0U) return 0U;
    s_jackpot_tier_pending = tier;
    s_jackpot_round_had_gift = had_gift;
    s_jackpot_recovery_tier = 0U;
    if ((phase == GAME_JACKPOT_SETTLEMENT_BASE_PAYOUT) &&
        (Jackpot_GetPendingTier() == tier))
    {
        phase = GAME_JACKPOT_SETTLEMENT_AWARD_WAIT;
    }
    s_jackpot_settlement_phase = (Game_JackpotSettlementPhase)phase;
    Account_SetJackpotSettlement(phase, tier, had_gift);
    s_settlement_checkpoint_pending = 1U;
    s_line7_lock_active = (tier == 7U) ? 1U : 0U;
    s_line7_settlement_started = s_line7_lock_active;
    JackpotDisplay_SetBlink((phase != GAME_JACKPOT_SETTLEMENT_BONUS_PAYOUT) ? 1U : 0U);
    s_game_mode = GAME_MODE_JACKPOT_WAIT;
    s_state_start_ms = Gtim_NowMs();
    return 1U;
}
static void Game_UpdateJackpotSettlement(void)
{
    if (s_settlement_checkpoint_pending != 0U) return;
    if (s_jackpot_settlement_phase ==
        GAME_JACKPOT_SETTLEMENT_BASE_PAYOUT)
    {
        if (Game_IsJackpotOutputComplete() == 0U)
        {
            return;
        }
        if (Account_SaveNow() == 0U) return;
        if (Jackpot_RequestAward(s_jackpot_tier_pending) != 0U)
        {
            s_jackpot_settlement_phase =
                GAME_JACKPOT_SETTLEMENT_AWARD_WAIT;
            Account_SetJackpotSettlement((uint8_t)s_jackpot_settlement_phase,
                                        s_jackpot_tier_pending, s_jackpot_round_had_gift);
            s_settlement_checkpoint_pending = 1U;
            s_state_start_ms = Gtim_NowMs();
            s_game_mode = GAME_MODE_JACKPOT_WAIT;
        }
        return;
    }
    if (s_jackpot_settlement_phase ==
        GAME_JACKPOT_SETTLEMENT_BONUS_PAYOUT)
    {
        if (Game_IsJackpotOutputComplete() == 0U)
        {
            return;
        }
        s_jackpot_settlement_phase = GAME_JACKPOT_SETTLEMENT_NONE;
        s_jackpot_tier_pending = 0U;
        s_jackpot_round_had_gift = 0U;
        Account_SetJackpotSettlement(0U, 0U, 0U);
        s_settlement_checkpoint_pending = 1U;
        Game_EnterIdleOrReady();
    }
}
static void Game_StartFailEyeBlink(uint16_t eye_mask)
{
    eye_mask &= GAME_SCORE_CHANNEL_MASK;
    if (eye_mask == 0U)
    {
        return;
    }
    s_fail_eye_blink_mask = eye_mask;
    s_fail_eye_blink_visible = 1U;
    s_fail_eye_blink_start_ms = Gtim_NowMs();
    s_fail_eye_blink_last_ms = s_fail_eye_blink_start_ms;
    Segment_EyeLedClearAll();
    Segment_EyeLedSetChannelMask(s_fail_eye_blink_mask);
}
static void Game_UpdateFailEyeBlink(void)
{
    if (s_fail_eye_blink_mask == 0U)
    {
        return;
    }
    if (Gtim_IsElapsed(s_fail_eye_blink_start_ms, GAME_FAIL_BLINK_TOTAL_MS) != 0U)
    {
        Segment_EyeLedClearChannelMask(s_fail_eye_blink_mask);
        s_fail_eye_blink_mask = 0U;
        s_fail_eye_blink_visible = 0U;
        return;
    }
    if (Gtim_IsElapsed(s_fail_eye_blink_last_ms, GAME_FAIL_BLINK_STEP_MS) == 0U)
    {
        return;
    }
    s_fail_eye_blink_last_ms = Gtim_NowMs();
    if (s_fail_eye_blink_visible != 0U)
    {
        Segment_EyeLedClearChannelMask(s_fail_eye_blink_mask);
        s_fail_eye_blink_visible = 0U;
    }
    else
    {
        Segment_EyeLedSetChannelMask(s_fail_eye_blink_mask);
        s_fail_eye_blink_visible = 1U;
    }
}
static void Game_PlayJackpotAwardAudio(uint8_t tier)
{
    uint8_t audio_index = 0U;
    if (tier == 5U)
    {
        audio_index = GAME_AUDIO_TRIG_JACKPOT_QUARTER;
    }
    else if (tier == 6U)
    {
        audio_index = GAME_AUDIO_TRIG_JACKPOT_HALF;
    }
    else if (tier == 7U)
    {
        audio_index = GAME_AUDIO_TRIG_JACKPOT_ALL;
    }
    if (audio_index != 0U)
    {
        (void)Audio_PlayLoudIndexOn(AUDIO_CHIP_1, audio_index, 0U);
    }
}
static void Game_AudioSetBack(uint8_t index)
{
    if ((index == 0U) || (s_audio_back_index == index))
    {
        return;
    }
    s_audio_back_index = index;
    Audio_LoopIndexOn(AUDIO_CHIP_2, index);
}
static void Game_AudioUpdateBack(void)
{
    if ((s_game_mode == GAME_MODE_POST) ||
        (s_game_mode == GAME_MODE_FAULT))
    {
        return;
    }
    if (s_line7_lock_active != 0U)
    {
        Game_AudioSetBack(GAME_AUDIO_BACK_LINE7);
    }
    else
    {
        Game_AudioSetBack(GAME_AUDIO_BACK_IDLE);
    }
}
static void Game_EnterIdleOrReady(void)
{
    s_state_start_ms = Gtim_NowMs();
    if (s_jackpot_settlement_phase != GAME_JACKPOT_SETTLEMENT_NONE)
        s_game_mode = GAME_MODE_JACKPOT_WAIT;
    else if (Score_GetJackpotTier(s_coins_in_channel_mask) != 0U)
        s_game_mode = GAME_MODE_LINE7_HOLD;
    else
        s_game_mode = (s_game_coin != 0U) ? GAME_MODE_READY : GAME_MODE_IDLE;
}

static void Game_ProcessCoinCount(uint32_t coin_count)
{
    uint32_t next_coin;
    uint16_t credit_count;
    if (coin_count == 0U)
    {
        return;
    }
    Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_COIN_IN);
    credit_count = Game_CalcCreditFromCoinPulse(coin_count);
    if (credit_count != 0U)
    {
        next_coin = (uint32_t)s_game_coin + credit_count;
        if (next_coin > 9999U)
        {
            next_coin = 9999U;
        }
        Game_SetCoin((uint16_t)next_coin);
    }
    Account_AddCoinIn(coin_count);
    Jackpot_AddLocalCoins(coin_count);
    Meter_AddPulse(METER_COIN_IN, coin_count);
}
static void Game_ResetDropResultWait(void)
{
    s_drop_result_waiting = 0U;
    s_drop_result_wait_start_ms = 0U;
    s_drop_start_active_mask = 0U;
}
static void Game_StartLine7Settlement(void)
{
    if ((s_line7_lock_active == 0U) ||
        (s_line7_settlement_started != 0U))
    {
        return;
    }
    if (Setting_IsCardPayoutEnabled() != 0U)
    {
        s_card_payout_requested = 1U;
    }
    s_line7_settlement_started = 1U;
    if (Game_BeginLineSettlement() == 0U)
    {
        s_line7_settlement_started = 0U;
        s_card_payout_requested = 0U;
    }
}
static void Game_UpdateLine7Settlement(void)
{
    if ((s_line7_lock_active == 0U) ||
        (s_line7_settlement_started == 0U) ||
        (s_jackpot_settlement_phase != GAME_JACKPOT_SETTLEMENT_NONE) ||
        (Account_IsCreditTransfer() != 0U) ||
        (s_line_payout_pending != 0U) ||
        (Payout_IsBusy() != 0U) ||
        (Ticket_IsBusy() != 0U) ||
        (s_card_payout_remaining != 0U) ||
        ((s_game_prize != 0U) && (Ticket_HasFault() == 0U)))
    {
        return;
    }
    s_line7_lock_active = 0U;
    s_line7_settlement_started = 0U;
    s_line7_hold_start_ms = 0U;
    (void)Key_TakePress(KEY_GAME);
    Game_EnterIdleOrReady();
}
static uint8_t Game_MenuBlinkVisible(void)
{
    return (((Gtim_NowMs() / GAME_MENU_BLINK_MS) & 1U) == 0U) ? 1U : 0U;
}
static void Game_DiscardMenuPlayInputs(void)
{
    uint8_t counter_index;
    (void)Key_TakePress(KEY_EXCHANGE);
    (void)Key_TakePress(KEY_TICKET);
    (void)Key_TakePress(KEY_GAME);
    (void)Key_TakePress(KEY_CLEAR);
    (void)Eye_TakeChannelTriggerMask();
    (void)Eye_TakeCounterEventMask();
    for (counter_index = 0U; counter_index < (uint8_t)EYE_COUNTER_COUNT; counter_index++)
    {
        if ((counter_index != (uint8_t)EYE_COUNTER_TICKET_OUT) ||
            (s_card_payout_remaining == 0U))
        {
            (void)Eye_TakeCounter((Eye_Counter)counter_index);
        }
    }
}
static void Game_RestoreGameDisplay(void)
{
    Segment_ClearAll();
    Game_UpdatePlayDisplay();
    Segment_EyeLedClearAll();
    Segment_EyeLedSetChannelMask(s_coins_in_channel_mask);
}

static void Game_UpdateE14Display(void)
{
    uint32_t elapsed_ms;
    if (Fault_GetCode() != FAULT_CODE_E14)
    {
        if (s_e14_blink_active != 0U)
        {
            s_e14_blink_active = 0U;
            s_e14_blink_start_ms = 0U;
            if ((s_game_mode != GAME_MODE_POST) &&
                (s_game_mode != GAME_MODE_SETTING) &&
                (s_game_mode != GAME_MODE_ACCOUNT) &&
                (s_game_mode != GAME_MODE_FAULT))
            {
                Game_UpdatePlayDisplay();
            }
        }
        return;
    }
    if ((s_game_mode == GAME_MODE_POST) ||
        (s_game_mode == GAME_MODE_SETTING) ||
        (s_game_mode == GAME_MODE_ACCOUNT) ||
        (s_game_mode == GAME_MODE_FAULT))
    {
        return;
    }
    if (s_e14_blink_active == 0U)
    {
        s_e14_blink_active = 1U;
        s_e14_blink_start_ms = Gtim_NowMs();
    }
    elapsed_ms = Gtim_NowMs() - s_e14_blink_start_ms;
    if ((elapsed_ms % GAME_E14_BLINK_PERIOD_MS) < GAME_E14_VISIBLE_MS)
    {
        Segment_SetRightENumber((uint8_t)FAULT_CODE_E14);
    }
    else
    {
        Segment_SetRightNumber(s_game_prize);
    }
}
static void Game_RestoreOutputsAfterFault(void)
{
    if (s_fault_wiper_was_running != 0U)
    {
        WiperMotor_Run();
    }
    if (s_fault_game_motor_was_running != 0U)
    {
        Motor_RunForward(MOTOR_GAME_COIN);
    }
    if (s_fault_payout_motor_was_running != 0U)
    {
        Motor_RunForward(MOTOR_WIN_PRIZE);
    }
    if (s_fault_ticket_was_running != 0U)
    {
        Ticket_Resume();
    }
    s_fault_game_motor_was_running = 0U;
    s_fault_payout_motor_was_running = 0U;
    s_fault_ticket_was_running = 0U;
    s_fault_wiper_was_running = 0U;
}
static void Game_EnterSettingMode(void)
{
    Game_DiscardMenuPlayInputs();
    s_setting_page_index = 0U;
    s_setting_value_selected = 0U;
    s_state_start_ms = Gtim_NowMs();
    s_game_mode = GAME_MODE_SETTING;
    Segment_ClearAll();
    Game_ShowSettingPage();
    Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_ENTER_SETTING);
}
static void Game_EnterAccountMode(void)
{
    Game_EnterAccountPage(1U);
}
static void Game_EnterAccountPage(uint8_t page_number)
{
    if (s_game_mode == GAME_MODE_STANDBY)
    {
        Standby_Stop();
    }
    if ((page_number == 0U) || (page_number > GAME_ACCOUNT_PAGE_COUNT))
    {
        page_number = 1U;
    }
    Game_DiscardMenuPlayInputs();
    s_account_page_index = (uint8_t)(page_number - 1U);
    s_account_time_valid = 0U;
    s_account_time_edit_active = 0U;
    s_account_time_field_index = 0U;
    s_account_time_last_read_ms = 0U;
    s_state_start_ms = Gtim_NowMs();
    s_game_mode = GAME_MODE_ACCOUNT;
    Segment_ClearAll();
    Game_ShowAccountPage();
}
static void Game_LeaveMenuMode(void)
{
    Game_DiscardMenuPlayInputs();
    s_account_time_edit_active = 0U;
    Game_RestoreGameDisplay();
    Game_EnterIdleOrReady();
}
static void Game_ShowValueOnMiddleRight(uint32_t value)
{
    uint32_t high;
    uint16_t low;
    if (value > 99999999UL)
    {
        value = 99999999UL;
    }
    high = value / 10000UL;
    low = (uint16_t)(value % 10000UL);
    if (high == 0U)
    {
        Segment_ClearMiddle();
        Segment_SetRightNumber(low);
    }
    else
    {
        Segment_SetMiddleNumber((uint16_t)high);
        Segment_SetRightFixed4(low);
    }
}
static void Game_ShowActualCoinDifference(void)
{
    Account_Data data;
    int64_t difference;
    Account_GetData(&data);
    if (data.coin_in_total >= data.payout_total)
    {
        difference = (int64_t)(data.coin_in_total - data.payout_total);
    }
    else
    {
        difference = -(int64_t)(data.payout_total - data.coin_in_total);
    }
    Segment_SetMiddleRightSigned(difference);
}
static uint8_t Game_GetSettingParamIndex(void)
{
    if (s_setting_page_index >= GAME_SETTING_PAGE_COUNT)
    {
        return SETTING_PARAM_AWARD_MODE;
    }
    return s_setting_page_to_param[s_setting_page_index];
}
static uint32_t Game_GetAccountPageValue(uint8_t page_index)
{
    Account_Data data;
    uint64_t payout_rate;
    Account_GetData(&data);
#ifdef BOOM_SCREEN_GAME
    if(page_index>=15U && page_index<65U)return BoomAward_Account(page_index-15U);
    if(page_index>=65U && page_index<70U)return BoomScreen_Status(page_index-65U);
    if(page_index>=70U && page_index<85U)return BoomAward_Account(page_index-20U);
    if(page_index==85U)return data.game_coin;
    if(page_index==86U)return s_coins_in_channel_mask;
    if(page_index==87U)return Score_CountLines(s_coins_in_channel_mask);
    if(page_index==88U)return data.power_on_total;
    if(page_index==89U)return data.game_use_total;
    if(page_index==90U)return data.return_commitment_total;
    if(page_index==91U)return (uint32_t)(data.ticket_payout_value_scaled/10000ULL);
    if(page_index==92U)return (uint32_t)(data.card_payout_value_scaled/10000ULL);
    if(page_index==93U)return s_jackpot_settlement_phase;
#endif
    switch (page_index)
    {
        case 0U:
            return data.coin_in_total;
        case 1U:
            return data.payout_total;
        case 2U:
            return 0U; 
        case 3U:
            return data.ticket_out_total;
        case 4U:
            return data.line_ticket_total;
        case 5U:
            return data.game_round_total;
        case 6U:
            return data.card_out_total;
        case 7U:
            return data.lottery_count_total;
        case 8U:
            return data.lottery_payout_total;
        case 9U:
            if (data.coin_in_total == 0U)
            {
                return 0U;
            }
            payout_rate = Account_CalcPayoutRatePercent(&data);
            if (payout_rate > 99999999ULL)
            {
                payout_rate = 99999999ULL;
            }
            return (uint32_t)payout_rate;
        case 11U:
            return Jackpot_GetLocalPayoutTotal();
        case 12U:
            return Jackpot_GetCurrent();
        case 13U:
            return data.gift_light_total;
        case 14U:
            return data.gift_win_value_total;
        default:
            return 0U;
    }
}
static uint16_t Game_CalcCreditFromCoinPulse(uint32_t coin_count)
{
    uint16_t coin_to_point;
    uint16_t coins_per_point;
    uint32_t total_coin;
    uint32_t credit_count;
    if (coin_count == 0U)
    {
        return 0U;
    }
    coin_to_point = Setting_GetCoinToPoint();
    coins_per_point = Setting_GetCoinsPerPoint();
    if (coin_to_point > 1U)
    {
        s_coin_input_remainder = 0U;
        credit_count = coin_count * (uint32_t)coin_to_point;
    }
    else if (coins_per_point > 1U)
    {
        total_coin = (uint32_t)s_coin_input_remainder + coin_count;
        credit_count = total_coin / (uint32_t)coins_per_point;
        s_coin_input_remainder = (uint16_t)(total_coin % (uint32_t)coins_per_point);
    }
    else
    {
        s_coin_input_remainder = 0U;
        credit_count = coin_count;
    }
    return (credit_count > 9999U) ? 9999U : (uint16_t)credit_count;
}


static void Game_ProcessClearAccountRequest(void)
{
    uint8_t clear_requested;
    uint8_t factory_requested;
    clear_requested = (Setting_GetValue(SETTING_PARAM_CLEAR_ACCOUNT) != 0U) ? 1U : 0U;
    factory_requested = (Setting_GetValue(SETTING_PARAM_FACTORY_RESET) != 0U) ? 1U : 0U;
    if ((clear_requested == 0U) && (factory_requested == 0U))
    {
        return;
    }
    if ((s_game_mode == GAME_MODE_POST) ||
#ifdef BOOM_SCREEN_GAME
        (BoomAward_Busy() != 0U) ||
#endif
        (s_game_mode == GAME_MODE_FAULT) ||
        (Lottery_IsBusy() != 0U) ||
        (GiftLight_IsBusy() != 0U) ||
        (Payout_IsBusy() != 0U) ||
        (Ticket_IsBusy() != 0U) ||
        (s_line_payout_pending != 0U) ||
        (s_jackpot_settlement_phase != GAME_JACKPOT_SETTLEMENT_NONE) ||
        (s_ticket_display_remaining != 0U) ||
        (s_card_payout_requested != 0U) ||
        (s_card_payout_remaining != 0U) ||
        (s_game_prize != 0U) ||
        (s_line7_lock_active != 0U) ||
        (s_line7_settlement_started != 0U))
    {
        return;
    }
    if (Lottery_ResetForAccountClear() == 0U)
    {
        return;
    }
    Account_ClearBookData();
    if (Account_IsReady() == 0U)
    {
        return;
    }
    if (factory_requested != 0U)
    {
        Setting_RestoreDefault();
#if (MACHINE_LOCK_FEATURE_ENABLE != 0U)
        MachineLock_ResetStaffPassword();
#endif
    }
    else
    {
        Setting_SetValue(SETTING_PARAM_CLEAR_ACCOUNT, 0U);
    }
#ifdef BOOM_SCREEN_GAME
    (void)BoomAward_Reset();
    if(factory_requested)(void)BoomAward_Defaults();
#endif
}
static void Game_ApplySettingExitActions(void)
{
    Game_ProcessClearAccountRequest();
    s_setting_action_ack_param = GAME_SETTING_ACTION_ACK_NONE;
    s_coin_input_remainder = 0U;
}
static void Game_UpdateSettingActionAcknowledge(uint8_t param_index)
{
    if ((param_index != SETTING_PARAM_CLEAR_ACCOUNT) &&
        (param_index != SETTING_PARAM_FACTORY_RESET))
    {
        return;
    }
    if (Setting_GetValue(param_index) != 0U)
    {
        s_setting_action_ack_param = param_index;
        s_setting_action_ack_start_ms = Gtim_NowMs();
    }
    else if (s_setting_action_ack_param == param_index)
    {
        s_setting_action_ack_param = GAME_SETTING_ACTION_ACK_NONE;
    }
}
static void Game_ShowSettingPage(void)
{
    uint8_t blink_visible;
    uint8_t param_index;
    uint8_t action_ack_visible;
    blink_visible = Game_MenuBlinkVisible();
    param_index = Game_GetSettingParamIndex();
    action_ack_visible = 0U;
    if (s_setting_action_ack_param != GAME_SETTING_ACTION_ACK_NONE)
    {
        if (Gtim_IsElapsed(s_setting_action_ack_start_ms,
                           GAME_SETTING_ACTION_ACK_MS) != 0U)
        {
            s_setting_action_ack_param = GAME_SETTING_ACTION_ACK_NONE;
        }
        else if (s_setting_action_ack_param == param_index)
        {
            action_ack_visible = 1U;
        }
    }
    if ((s_setting_value_selected == 0U) && (blink_visible == 0U))
    {
        Segment_ClearLeft();
    }
    else
    {
        Segment_SetLeftPNumber((uint8_t)(s_setting_page_index + 1U));
    }
    if (param_index == SETTING_PARAM_VOLUME)
    {
        if ((s_setting_value_selected == 1U) && (blink_visible == 0U))
        {
            Segment_ClearMiddle();
        }
        else
        {
            Segment_SetMiddleNumber(Setting_GetBackgroundVolume());
        }
        if ((s_setting_value_selected == 2U) && (blink_visible == 0U))
        {
            Segment_ClearRight();
        }
        else
        {
            Segment_SetRightNumber(Setting_GetEffectVolume());
        }
        return;
    }
    if (param_index == SETTING_PARAM_CARD_RATIO)
    {
        if ((s_setting_value_selected == 1U) && (blink_visible == 0U))
        {
            Segment_ClearMiddle();
        }
        else
        {
            Segment_SetMiddleNumber(Setting_GetCardCoinsPerBatch());
        }
        if ((s_setting_value_selected == 2U) && (blink_visible == 0U))
        {
            Segment_ClearRight();
        }
        else
        {
            Segment_SetRightNumber(Setting_GetCardsPerBatch());
        }
        return;
    }
    if (param_index == SETTING_PARAM_RS485_ADDRESS)
    {
        if ((s_setting_value_selected == 1U) && (blink_visible == 0U))
        {
            Segment_ClearMiddle();
        }
        else
        {
            Segment_SetMiddleNumber(Setting_IsNetworkEnabled());
        }
        if ((s_setting_value_selected == 2U) && (blink_visible == 0U))
        {
            Segment_ClearRight();
        }
        else
        {
            Segment_SetRightNumber(Setting_GetMachineId());
        }
        return;
    }
    Segment_ClearMiddle();
#ifdef BOOM_SCREEN_GAME
    if(param_index>=100U) {
        if(s_setting_value_selected && !blink_visible) Segment_ClearRight();
        else Segment_SetRightNumber(param_index==108U?0U:BoomAward_Config(param_index-100U));
        return;
    }
#endif
    if (action_ack_visible != 0U)
    {
        Segment_SetRightNumber(1U);
    }
    else if ((s_setting_value_selected != 0U) && (blink_visible == 0U))
    {
        Segment_ClearRight();
    }
    else
    {
        Segment_SetRightNumber(Setting_GetValue(param_index));
    }
}
static void Game_ShowAccountPage(void)
{
    uint8_t blink_visible;
    uint8_t show_middle;
    uint8_t show_right;
    uint16_t month_day;
    uint16_t hour_minute;
    blink_visible = Game_MenuBlinkVisible();
    show_middle = 1U;
    show_right = 1U;
    if ((s_account_time_edit_active == 0U) && (blink_visible == 0U))
    {
        Segment_ClearLeft();
    }
    else
    {
        Segment_SetLeftCNumber((uint8_t)(s_account_page_index + 1U));
    }
    if (Game_IsAccountTimePage() != 0U)
    {
        if ((s_account_time_valid == 0U) ||
            ((s_account_time_edit_active == 0U) &&
             (Gtim_IsElapsed(s_account_time_last_read_ms, GAME_ACCOUNT_TIME_READ_MS) != 0U)))
        {
            s_account_time_last_read_ms = Gtim_NowMs();
            (void)Game_LoadAccountTimeForDisplay();
        }
        if (s_account_time_valid == 0U)
        {
            Segment_SetMiddleFixed4(0U);
            Segment_SetRightFixed4(Pcf8563_GetLastErrorCode());
            return;
        }
        if ((s_account_time_edit_active != 0U) && (blink_visible == 0U))
        {
            if (s_account_page_index == GAME_ACCOUNT_DATE_PAGE_INDEX)
            {
                if (s_account_time_field_index == 0U)
                {
                    show_middle = 0U;
                }
                else
                {
                    show_right = 0U;
                }
            }
            else
            {
                if (s_account_time_field_index == 2U)
                {
                    show_right = 0U;
                }
                else
                {
                    show_middle = 0U;
                }
            }
        }
        if (s_account_page_index == GAME_ACCOUNT_DATE_PAGE_INDEX)
        {
            month_day = (uint16_t)(((uint16_t)s_account_time_cache.month * 100U) +
                                   s_account_time_cache.day);
            if (show_middle != 0U)
            {
                Segment_SetMiddleFixed4(s_account_time_cache.year);
            }
            else
            {
                Segment_ClearMiddle();
            }
            if (show_right != 0U)
            {
                Segment_SetRightFixed4(month_day);
            }
            else
            {
                Segment_ClearRight();
            }
        }
        else
        {
            hour_minute = (uint16_t)(((uint16_t)s_account_time_cache.hour * 100U) +
                                     s_account_time_cache.minute);
            if (show_middle != 0U)
            {
                Segment_SetMiddleFixed4(hour_minute);
            }
            else
            {
                Segment_ClearMiddle();
            }
            if (show_right != 0U)
            {
                Segment_SetRightFixed4((uint16_t)s_account_time_cache.second);
            }
            else
            {
                Segment_ClearRight();
            }
        }
        return;
    }
    if (s_account_page_index == 2U)
    {
        Game_ShowActualCoinDifference();
        return;
    }
    Game_ShowValueOnMiddleRight(Game_GetAccountPageValue(s_account_page_index));
}
static void Game_TaskSettingMode(void)
{
    uint8_t param_index;
    Game_DiscardMenuPlayInputs();
    param_index = Game_GetSettingParamIndex();
    if (Key_TakePress(KEY_SET) != 0U)
    {
        Game_ApplySettingExitActions();
        Game_LeaveMenuMode();
        return;
    }
    if (Key_TakePress(KEY_ACCOUNT) != 0U)
    {
        Game_ApplySettingExitActions();
        Game_EnterAccountMode();
        return;
    }
    if (Key_TakePress(KEY_LEFT) != 0U)
    {
        if ((param_index == SETTING_PARAM_VOLUME) ||
            (param_index == SETTING_PARAM_CARD_RATIO) ||
            (param_index == SETTING_PARAM_RS485_ADDRESS))
        {
            s_setting_value_selected =
                (s_setting_value_selected == 1U) ? 0U : 1U;
        }
        else
        {
            s_setting_value_selected = 0U;
        }
    }
    if (Key_TakePress(KEY_RIGHT) != 0U)
    {
        if ((param_index == SETTING_PARAM_VOLUME) ||
            (param_index == SETTING_PARAM_CARD_RATIO) ||
            (param_index == SETTING_PARAM_RS485_ADDRESS))
        {
            s_setting_value_selected =
                (s_setting_value_selected == 2U) ? 0U : 2U;
        }
        else
        {
            s_setting_value_selected = 1U;
        }
    }
    if (Key_TakePress(KEY_UP) != 0U)
    {
        if (s_setting_value_selected == 0U)
        {
            if (s_setting_page_index == 0U)
            {
                s_setting_page_index = (uint8_t)(GAME_SETTING_PAGE_COUNT - 1U);
            }
            else
            {
                s_setting_page_index--;
            }
        }
        else
        {
            if (param_index == SETTING_PARAM_VOLUME)
            {
                if (s_setting_value_selected == 1U)
                {
                    Setting_AdjustBackgroundVolume(0U);
                }
                else
                {
                    (void)Setting_AdjustValue(SETTING_PARAM_VOLUME, 0U);
                }
            }
            else if (param_index == SETTING_PARAM_CARD_RATIO)
            {
                Setting_AdjustCardRatio(
                    (s_setting_value_selected == 2U) ? 1U : 0U,
                    0U);
            }
            else if (param_index == SETTING_PARAM_RS485_ADDRESS)
            {
                if (s_setting_value_selected == 1U)
                {
                    Setting_SetNetworkConfig(
                        (Setting_IsNetworkEnabled() == 0U) ? 1U : 0U,
                        Setting_GetMachineId());
                }
                else
                {
                    Setting_SetNetworkConfig(
                        Setting_IsNetworkEnabled(),
                        (Setting_GetMachineId() == 0U) ?
                        MACHINE_ADDRESS_MAX_ID :
                        (uint8_t)(Setting_GetMachineId() - 1U));
                }
            }
            else if (((param_index != SETTING_PARAM_JACKPOT_BASE) &&
                      (param_index != SETTING_PARAM_JACKPOT_COINS_PER_POINT)) ||
                (Jackpot_IsBaseEditable() != 0U))
            {
#ifdef BOOM_SCREEN_GAME
                if(param_index>=100U) BoomAward_Adjust(param_index-100U,0U);
                else
#endif
                (void)Setting_AdjustValue(param_index, 0U);
                Game_UpdateSettingActionAcknowledge(param_index);
            }
        }
    }
    if (Key_TakePress(KEY_DOWN) != 0U)
    {
        if (s_setting_value_selected == 0U)
        {
            s_setting_page_index++;
            if (s_setting_page_index >= GAME_SETTING_PAGE_COUNT)
            {
                s_setting_page_index = 0U;
            }
        }
        else
        {
            if (param_index == SETTING_PARAM_VOLUME)
            {
                if (s_setting_value_selected == 1U)
                {
                    Setting_AdjustBackgroundVolume(1U);
                }
                else
                {
                    (void)Setting_AdjustValue(SETTING_PARAM_VOLUME, 1U);
                }
            }
            else if (param_index == SETTING_PARAM_CARD_RATIO)
            {
                Setting_AdjustCardRatio(
                    (s_setting_value_selected == 2U) ? 1U : 0U,
                    1U);
            }
            else if (param_index == SETTING_PARAM_RS485_ADDRESS)
            {
                if (s_setting_value_selected == 1U)
                {
                    Setting_SetNetworkConfig(
                        (Setting_IsNetworkEnabled() == 0U) ? 1U : 0U,
                        Setting_GetMachineId());
                }
                else
                {
                    Setting_SetNetworkConfig(
                        Setting_IsNetworkEnabled(),
                        (Setting_GetMachineId() >= MACHINE_ADDRESS_MAX_ID) ?
                        0U : (uint8_t)(Setting_GetMachineId() + 1U));
                }
            }
            else if (((param_index != SETTING_PARAM_JACKPOT_BASE) &&
                      (param_index != SETTING_PARAM_JACKPOT_COINS_PER_POINT)) ||
                (Jackpot_IsBaseEditable() != 0U))
            {
#ifdef BOOM_SCREEN_GAME
                if(param_index>=100U) BoomAward_Adjust(param_index-100U,1U);
                else
#endif
                (void)Setting_AdjustValue(param_index, 1U);
                Game_UpdateSettingActionAcknowledge(param_index);
            }
        }
    }
    Game_ShowSettingPage();
}
static void Game_TaskAccountMode(void)
{
    uint8_t time_page;
    Game_DiscardMenuPlayInputs();
    time_page = Game_IsAccountTimePage();
    if (Key_TakePress(KEY_ACCOUNT) != 0U)
    {
        s_account_time_edit_active = 0U;
        Game_LeaveMenuMode();
        return;
    }
    if (Key_TakePress(KEY_SET) != 0U)
    {
        s_account_time_edit_active = 0U;
        Game_EnterSettingMode();
        return;
    }
    if (time_page != 0U)
    {
        if (Key_TakePress(KEY_LEFT) != 0U)
        {
            if (s_account_time_edit_active == 0U)
            {
                s_account_time_edit_active = 1U;
                s_account_time_field_index = 0U;
            }
            else if (s_account_time_field_index == 0U)
            {
                s_account_time_edit_active = 0U;
            }
            else
            {
                s_account_time_field_index--;
            }
        }
        if (Key_TakePress(KEY_RIGHT) != 0U)
        {
            if (s_account_time_edit_active == 0U)
            {
                s_account_time_edit_active = 1U;
                s_account_time_field_index = 0U;
            }
            else
            {
                s_account_time_field_index++;
                if (s_account_time_field_index >= GAME_ACCOUNT_TIME_FIELD_COUNT)
                {
                    s_account_time_edit_active = 0U;
                    s_account_time_field_index = 0U;
                }
            }
        }
    }
    else
    {
        (void)Key_TakePress(KEY_LEFT);
        (void)Key_TakePress(KEY_RIGHT);
        s_account_time_edit_active = 0U;
    }
    if (Key_TakePress(KEY_UP) != 0U)
    {
        if ((time_page != 0U) && (s_account_time_edit_active != 0U))
        {
            Game_AdjustAccountTime(0U);
        }
        else
        {
            if (s_account_page_index == 0U)
            {
                s_account_page_index = (uint8_t)(GAME_ACCOUNT_PAGE_COUNT - 1U);
            }
            else
            {
                s_account_page_index--;
            }
            s_account_time_valid = 0U;
            s_account_time_edit_active = 0U;
            s_account_time_field_index = 0U;
        }
    }
    if (Key_TakePress(KEY_DOWN) != 0U)
    {
        if ((time_page != 0U) && (s_account_time_edit_active != 0U))
        {
            Game_AdjustAccountTime(1U);
        }
        else
        {
            s_account_page_index++;
            if (s_account_page_index >= GAME_ACCOUNT_PAGE_COUNT)
            {
                s_account_page_index = 0U;
            }
            s_account_time_valid = 0U;
            s_account_time_edit_active = 0U;
            s_account_time_field_index = 0U;
        }
    }
    Game_ShowAccountPage();
}
void Game_Init(void)
{
    uint16_t saved_score;
    uint16_t saved_prize;
    uint16_t saved_coin;
    uint32_t saved_card_count;
    uint16_t saved_card_x;
    uint16_t saved_card_y;
    Account_Init();
    Setting_Init();
    Account_SetTicketConversionP6(Setting_GetTicketsPerCoin());
    Jackpot_Init();
#if (MACHINE_LOCK_FEATURE_ENABLE != 0U)
    MachineLock_Init();
#endif
    s_jackpot_recovery_tier = Jackpot_GetPendingTier();
    Game_RestoreRtcFromAccount();
    Account_GetGameState(&saved_score, &saved_prize, &saved_coin);
    Account_GetCardPayoutPending(&saved_card_count,
                                 &saved_card_x,
                                 &saved_card_y);
    /* Preserve account balances; optional grid bits use the reserved field. */
    s_coins_in_channel_mask = Account_GetGridMask();
    s_game_score = saved_score;
    s_transit_mask = 0U;
    s_transit_count[0] = s_transit_count[1] = 0U;
    s_game_prize = saved_prize;
    s_game_coin = saved_coin;
    s_card_payout_remaining = saved_card_count;
    s_card_payout_x = saved_card_x;
    s_card_payout_y = saved_card_y;
    WiperMotor_Stop();
    Ticket_Init();
    Score_Init();
    Lottery_Init();
#ifdef BOOM_SCREEN_GAME
    BoomAward_Init();
    s_boom_screen_started=s_boom_chosen=s_boom_output_started=0;
#endif
    GiftLight_Init();
    Payout_Init();
    Fault_Init();
    s_line_payout_pending = 0U;
    s_ticket_display_remaining = 0U;
    s_ticket_clear_hold_start_ms = 0U;
    s_ticket_clear_hold_active = 0U;
    s_ticket_clear_wait_release = 0U;
    s_card_payout_requested = 0U;
    s_line_payout_hold_start_ms = 0U;
    s_line7_lock_active = (s_coins_in_channel_mask == SCORE_GRID_MASK) ? 1U : 0U;
    s_line7_settlement_started = 0U;
    s_line7_hold_start_ms = 0U;
    s_setting_action_ack_param = GAME_SETTING_ACTION_ACK_NONE;
    s_setting_action_ack_start_ms = 0U;
    s_fail_eye_blink_mask = 0U;
    s_fail_eye_blink_visible = 0U;
    s_fail_eye_blink_start_ms = 0U;
    s_fail_eye_blink_last_ms = 0U;
    Game_ResetDropResultWait();

    s_state_start_ms = Gtim_NowMs();
    s_game_mode = GAME_MODE_POST;
    s_fault_resume_mode = GAME_MODE_IDLE;
    s_fault_game_motor_was_running = 0U;
    s_fault_payout_motor_was_running = 0U;
    s_fault_ticket_was_running = 0U;
    s_fault_wiper_was_running = 0U;
    s_audio_back_index = 0U;
    s_e15_background_stopped = 0U;
    s_award_lamp_payout_started = 0U;
    s_lottery_award_output_active = 0U;
    s_fail_sequence = GAME_FAIL_SEQUENCE_NONE;
    s_round_has_gift_light = 0U;
    s_jackpot_settlement_phase = GAME_JACKPOT_SETTLEMENT_NONE;
    s_jackpot_tier_pending = 0U;
    s_jackpot_round_had_gift = 0U;
    s_settlement_checkpoint_pending = 0U;
    JackpotDisplay_SetBlink(0U);
    Standby_Init();
    Segment_ClearAll();
    Segment_EyeLedClearAll();
    SelfTest_Init();
}
void Game_Task(void)
{
    uint8_t counter_index;
    uint32_t coin_count;
    uint32_t motor_count;
    uint16_t drop_mask;
    uint16_t active_drop_mask;
    uint16_t middle_drop_mask;
    uint16_t line_score;
    uint16_t jackpot_award;
    uint16_t paid_count;
    uint32_t ticket_count;
    uint32_t motor_start_primask;
    uint8_t transit_events;
    uint8_t transit_index;
    uint8_t remote_command_enable;
    uint8_t remote_account_page;
    uint8_t remote_fault_clear_request;
#if (MACHINE_LOCK_FEATURE_ENABLE != 0U)
    uint8_t machine_lock_safe;
    uint8_t machine_lock_was_blocking;
    uint8_t machine_lock_blocking;
#endif
    Gtim_Task();
    Segment_Task();
    Audio_Task();
    AwardLamp_Task();
#if (GAME_RTC_UART_DEBUG_ENABLE != 0U)
    Game_PrintRtcToUart();
#endif
    Game_RtcBackupTask();
    remote_command_enable =
        ((s_game_mode == GAME_MODE_IDLE) ||
         (s_game_mode == GAME_MODE_STANDBY) ||
         (s_game_mode == GAME_MODE_READY) ||
         (s_game_mode == GAME_MODE_SETTING) ||
         (s_game_mode == GAME_MODE_ACCOUNT)) ? 1U : 0U;
    RemoteConfig_Task(remote_command_enable);
    if (RemoteConfig_TakeExitRequest() != 0U)
    {
        if (s_game_mode == GAME_MODE_SETTING)
        {
            Game_ApplySettingExitActions();
            Game_LeaveMenuMode();
        }
        else if (s_game_mode == GAME_MODE_ACCOUNT)
        {
            Game_LeaveMenuMode();
        }
        else if ((s_game_mode == GAME_MODE_IDLE) ||
                 (s_game_mode == GAME_MODE_READY))
        {
            Game_RestoreGameDisplay();
        }
    }
    remote_account_page = RemoteConfig_TakeAccountPageRequest();
    remote_fault_clear_request = 0U;
    if (remote_account_page != 0U)
    {
        Game_EnterAccountPage(remote_account_page);
    }
    if (Gtim_Take2msFlag() != 0U)
    {
        Eye_ScanChannels2ms();
    }
    if (Gtim_Take10msFlag() != 0U)
    {
        Key_Scan10ms();
    }
    Coin_Task();
    Eye_ExtiTask();
    Shake_Task();
    transit_events = Eye_TakeTransitTriggerMask();
    if (s_game_mode == GAME_MODE_START)
    {
#ifdef BOOM_SCREEN_GAME
        if(transit_events && !s_transit_mask && !BoomAward_Busy()) {
            if(BoomAward_Begin((transit_events&1U)?0U:1U)) {
                BoomScreen_Start();s_boom_screen_started=1;s_boom_chosen=0;
            } else Fault_Report(FAULT_CODE_E16);
        }
#endif
        s_transit_mask |= transit_events;
        for (transit_index = 0U; transit_index < 2U; ++transit_index)
            if (((transit_events & (1U << transit_index)) != 0U) &&
                (s_transit_count[transit_index] != 65535U))
                ++s_transit_count[transit_index];
    }
    Solenoid_Task();
    Motor_Task();
    WiperMotor_Task();
    Meter_Task();
    Ticket_Task();

    ticket_count = Ticket_TakeDispensedCount();
    if (ticket_count != 0U)
    {
        Meter_AddPulse(METER_TICKET_OUT, ticket_count);
    }
    if ((ticket_count != 0U) && (s_card_payout_remaining != 0U))
    {
        uint32_t card_confirmed;
        card_confirmed = ticket_count;
        if (card_confirmed > s_card_payout_remaining)
        {
            card_confirmed = s_card_payout_remaining;
        }
        Account_AddCardOut(card_confirmed, s_card_payout_x, s_card_payout_y);
        s_card_payout_remaining -= card_confirmed;
        if (s_card_payout_remaining == 0U)
        {
            s_card_payout_x = 0U;
            s_card_payout_y = 0U;
        }
        Account_SetCardPayoutPending(s_card_payout_remaining,
                                     s_card_payout_x,
                                     s_card_payout_y);
        ticket_count = 0U;
    }
    if ((ticket_count != 0U) &&
        (Setting_IsTicketPayoutEnabled() != 0U))
    {
        Account_AddTicketOut(ticket_count, Setting_GetTicketsPerCoin());
    }
    if ((ticket_count != 0U) && (s_ticket_display_remaining != 0U))
    {
        if (ticket_count > s_ticket_display_remaining)
        {
            ticket_count = s_ticket_display_remaining;
        }
        s_ticket_display_remaining -= ticket_count;
        if (ticket_count >= s_game_prize)
        {
            Game_SetPrize(0U);
        }
        else
        {
            Game_SetPrize((uint16_t)(s_game_prize - ticket_count));
        }
    }
    if ((Payout_IsBusy() != 0U) &&
        (s_award_lamp_payout_started == 0U))
    {
        s_award_lamp_payout_started = 1U;
        if (Setting_IsAmbientLedFlashEnabled(s_game_prize) != 0U)
        {
            AwardLamp_StartBlinkContinuous();
        }
    }
    Payout_Task();
    paid_count = Payout_TakePaidCount();
    if (paid_count != 0U)
    {
        if (paid_count >= s_game_prize)
        {
            Game_SetPrize(0U);
        }
        else
        {
            Game_SetPrize((uint16_t)(s_game_prize - paid_count));
        }
        Account_AddTotalPayout(paid_count);
        Meter_AddPulse(METER_PAYOUT_OUT, paid_count);
    }
    if (Payout_IsBusy() == 0U)
    {
        if (s_award_lamp_payout_started != 0U)
        {
            AwardLamp_Stop();
        }
        s_award_lamp_payout_started = 0U;
    }
    if ((s_lottery_award_output_active != 0U) &&
        (Payout_IsBusy() == 0U) &&
        (Ticket_IsBusy() == 0U) &&
        (s_card_payout_remaining == 0U) &&
        ((s_game_prize == 0U) ||
         (Setting_IsCardPayoutEnabled() != 0U) ||
         (Ticket_HasFault() != 0U)))
    {
        s_lottery_award_output_active = 0U;
        Lottery_NotifyAwardComplete();
    }
    if ((SelfTest_IsDone() != 0U) && (Game_SettlementCheckpointReady() != 0U))
    {
        /* Recovery only. New Boom rounds never convert rewards to credits. */
        Game_UpdateCreditTransfer();
        Game_UpdateJackpotSettlement();
        Game_UpdateLine7Settlement();
    }
#ifdef BOOM_SCREEN_GAME
    Game_BoomTask();
    if(BoomAward_Busy()) {
        (void)Key_TakePress(KEY_SET);(void)Key_TakePress(KEY_ACCOUNT);
        (void)Key_TakePress(KEY_TICKET);(void)Key_TakePress(KEY_EXCHANGE);
    }
#endif
    Game_ProcessClearAccountRequest();
    Account_Task();
    Game_UpdateFailEyeBlink();
#if (MACHINE_LOCK_FEATURE_ENABLE != 0U)
    machine_lock_safe =
        (((s_game_mode == GAME_MODE_IDLE) ||
          (s_game_mode == GAME_MODE_STANDBY) ||
          (s_game_mode == GAME_MODE_READY) ||
          (s_game_mode == GAME_MODE_SETTING) ||
          (s_game_mode == GAME_MODE_ACCOUNT)) &&
         (Payout_IsBusy() == 0U) &&
         (Ticket_IsBusy() == 0U) &&
         (Lottery_IsBusy() == 0U) &&
         (GiftLight_IsBusy() == 0U) &&
         (s_card_payout_remaining == 0U) &&
         (Account_IsCreditTransfer() == 0U) &&
         (s_ticket_clear_wait_release == 0U) &&
         (s_line7_lock_active == 0U) &&
         (s_jackpot_settlement_phase == GAME_JACKPOT_SETTLEMENT_NONE)) ? 1U : 0U;
    machine_lock_was_blocking =
        (SelfTest_IsDone() != 0U) ? MachineLock_IsBlocking() : 0U;
    machine_lock_blocking = MachineLock_Task(SelfTest_IsDone(),
                                             machine_lock_safe);
    if ((machine_lock_was_blocking == 0U) &&
        (machine_lock_blocking != 0U))
    {
        if (s_game_mode == GAME_MODE_STANDBY)
        {
            Standby_Stop();
        }
        if ((s_game_mode == GAME_MODE_STANDBY) ||
            (s_game_mode == GAME_MODE_SETTING) ||
            (s_game_mode == GAME_MODE_ACCOUNT))
        {
            s_account_time_edit_active = 0U;
            Game_EnterIdleOrReady();
        }
    }
    else if ((machine_lock_was_blocking != 0U) &&
             (machine_lock_blocking == 0U))
    {
        if (s_game_mode == GAME_MODE_SETTING)
        {
            Game_ShowSettingPage();
        }
        else if (s_game_mode == GAME_MODE_ACCOUNT)
        {
            Game_ShowAccountPage();
        }
        else
        {
            Game_RestoreGameDisplay();
        }
        s_state_start_ms = Gtim_NowMs();
    }
    if (machine_lock_blocking != 0U)
    {
        (void)Coin_TakeCount();
        Motor_StopAll();
        Ticket_Pause();
        WiperMotor_Stop();
        Solenoid_Release();
        Key_UpdateLampBlink(0U, 0U, 0U);
        return;
    }
#endif
    if (s_game_mode != GAME_MODE_POST)
    {
        if (s_game_mode == GAME_MODE_FAULT)
        {
            remote_fault_clear_request =
                RemoteConfig_TakeFaultClearRequest();
        }
        else if (Fault_IsActive() == 0U)
        {
            (void)RemoteConfig_TakeFaultClearRequest();
        }
        if ((s_game_mode == GAME_MODE_FAULT) &&
            ((Key_TakePress(KEY_CLEAR) != 0U) ||
             (remote_fault_clear_request != 0U)))
        {
            if (Fault_GetCode() == FAULT_CODE_E14)
            {
                Ticket_ClearFault();
            }
            else if ((Fault_GetCode() == FAULT_CODE_E11) ||
                     (Fault_GetCode() == FAULT_CODE_E12) ||
                     (Fault_GetCode() == FAULT_CODE_E16))
            {
                if (Fault_GetCode() == FAULT_CODE_E16)
                {
                    s_drop_result_waiting = 1U;
                    s_drop_result_wait_start_ms = Gtim_NowMs();
                }
                Fault_Clear();
            }
            else if (remote_fault_clear_request != 0U)
            {
                Fault_Clear();
            }
        }
        Fault_Task();
        if ((Fault_IsActive() != 0U) &&
            (Fault_GetCode() != FAULT_CODE_E14))
        {
            if (Fault_GetCode() == FAULT_CODE_E15)
            {
                s_e15_background_stopped = 1U;
            }
            if (s_game_mode != GAME_MODE_FAULT)
            {
                s_fault_resume_mode = s_game_mode;
                s_fault_game_motor_was_running = (Motor_GetDirection(MOTOR_GAME_COIN) != MOTOR_DIR_STOP) ? 1U : 0U;
                s_fault_payout_motor_was_running = ((Payout_IsBusy() != 0U) && (Payout_GetRemaining() != 0U) &&
                                                     (Motor_GetDirection(MOTOR_WIN_PRIZE) != MOTOR_DIR_STOP)) ? 1U : 0U;
                s_fault_ticket_was_running = Ticket_IsBusy();
                s_fault_wiper_was_running = WiperMotor_IsRunning();
                if (s_game_mode == GAME_MODE_STANDBY)
                {
                    Standby_Stop();
                }
                (void)Key_TakePress(KEY_CLEAR);
            }
            s_game_mode = GAME_MODE_FAULT;
        }
        else if (s_game_mode == GAME_MODE_FAULT)
        {
            Game_RestoreGameDisplay();
            Game_RestoreOutputsAfterFault();
            s_state_start_ms = Gtim_NowMs();
            if ((s_fault_resume_mode == GAME_MODE_POST) || (s_fault_resume_mode == GAME_MODE_FAULT))
            {
                Game_EnterIdleOrReady();
            }
            else if (s_fault_resume_mode == GAME_MODE_STANDBY)
            {
                Standby_Start();
                s_game_mode = GAME_MODE_STANDBY;
            }
            else
            {
                s_game_mode = s_fault_resume_mode;
            }
            if (s_e15_background_stopped != 0U)
            {
                s_audio_back_index = 0U;
                s_e15_background_stopped = 0U;
            }
        }
        if ((Fault_GetCode() == FAULT_CODE_E14) &&
            ((Key_TakePress(KEY_CLEAR) != 0U) ||
             (RemoteConfig_TakeFaultClearRequest() != 0U)))
        {
            Ticket_ClearFault();
            Fault_Clear();
            Game_RestoreGameDisplay();
        }
        if ((Fault_GetCode() == FAULT_CODE_E14) &&
            (s_game_mode == GAME_MODE_STANDBY))
        {
            Standby_Stop();
            Game_EnterIdleOrReady();
        }
    }
    coin_count = Coin_TakeCount();
    if (coin_count != 0U)
    {
        if ((s_game_mode != GAME_MODE_POST) &&
            (s_game_mode != GAME_MODE_SETTING) &&
            (s_game_mode != GAME_MODE_FAULT))
        {
            if (s_game_mode == GAME_MODE_STANDBY)
            {
                Standby_Stop();
            }
            Game_ProcessCoinCount(coin_count);
            if (s_game_mode == GAME_MODE_STANDBY)
            {
                Game_RestoreGameDisplay();
                Game_EnterIdleOrReady();
            }
            else if (s_game_mode == GAME_MODE_ACCOUNT)
            {
                s_account_time_edit_active = 0U;
                Game_RestoreGameDisplay();
                Game_EnterIdleOrReady();
            }
            else if (s_game_mode == GAME_MODE_IDLE)
            {
                s_state_start_ms = Gtim_NowMs();
                if (s_game_coin != 0U)
                {
                    s_game_mode = GAME_MODE_READY;
                }
            }
        }
    }
    Game_UpdateTicketClearHold();
    switch (s_game_mode)
    {
        case GAME_MODE_POST:
            SelfTest_Task();
            if (SelfTest_IsDone() != 0U)
            {
#ifdef BOOT_APP_BASE
                BootApp_Confirm();
#endif
                Jackpot_SetOperational(1U);
                Key_ClearEvents();
                (void)Eye_TakeChannelTriggerMask();
                (void)Eye_TakeCounterEventMask();
                Shake_Clear();
                for (counter_index = 0U; counter_index < (uint8_t)EYE_COUNTER_COUNT; counter_index++)
                {
                    (void)Eye_TakeCounter((Eye_Counter)counter_index);
                }
                Game_SetScore(s_game_score);
                Game_SetPrize(s_game_prize);
                Game_SetCoin(s_game_coin);
                Game_RestoreGameDisplay();
                if (s_card_payout_remaining != 0U)
                {
                    (void)Ticket_Add(s_card_payout_remaining);
                }
#ifdef BOOM_SCREEN_GAME
                else if (BoomAward_Busy())
                {
                    BoomAward_Result r;
                    memset(&r,0,sizeof(r));
                    (void)BoomAward_GetPending(&r);
                    /* Only direct screen coins override P1; character rewards
                     * remain collectable ordinary scores. */
                    if(r.coins && s_game_prize>r.prize_before)
                        (void)Payout_AddPrize(s_game_prize-r.prize_before);
                }
#endif
                else if ((Account_IsCreditTransfer() == 0U) &&
                         (s_game_prize != 0U) &&
                         (Setting_IsCardPayoutEnabled() == 0U))
                {
                    if (Setting_IsCoinPayoutEnabled() != 0U)
                    {
                        (void)Payout_AddPrize(s_game_prize);
                    }
                    if (Setting_IsTicketPayoutEnabled() != 0U)
                    {
                        ticket_count = (Setting_IsCoinPayoutEnabled() != 0U) ?
                                       Game_CalcTicketPulseCount(s_game_prize) : (uint32_t)s_game_prize;
                        if (Setting_IsCoinPayoutEnabled() == 0U)
                        {
                            s_ticket_display_remaining = s_game_prize;
                        }
                        (void)Ticket_Add(ticket_count);
                    }
                }
                if (Game_RestoreJackpotSettlement() != 0U)
                {
                }
                else if ((s_jackpot_recovery_tier >= 5U) &&
                    (s_jackpot_recovery_tier <= 7U))
                {
                    s_jackpot_tier_pending = s_jackpot_recovery_tier;
                    s_jackpot_recovery_tier = 0U;
                    s_jackpot_settlement_phase =
                        GAME_JACKPOT_SETTLEMENT_AWARD_WAIT;
                    s_jackpot_round_had_gift = 0U;
                    Account_SetJackpotSettlement((uint8_t)s_jackpot_settlement_phase,
                                                s_jackpot_tier_pending, 0U);
                    s_settlement_checkpoint_pending = 1U;
                    s_state_start_ms = Gtim_NowMs();
                    JackpotDisplay_SetBlink(1U);
                    s_game_mode = GAME_MODE_JACKPOT_WAIT;
                }
                else
                {
                    Game_EnterIdleOrReady();
                }
            }
            break;
        case GAME_MODE_IDLE:
            (void)Eye_TakeChannelTriggerMask();
            if (Key_TakePress(KEY_SET) != 0U)
            {
                Game_EnterSettingMode();
                break;
            }
            if (Key_TakePress(KEY_ACCOUNT) != 0U)
            {
                Game_EnterAccountMode();
                break;
            }
            if (Lottery_BlocksGameKeys() != 0U)
            {
                (void)Key_TakePress(KEY_TICKET);
                (void)Key_TakePress(KEY_GAME);
                (void)Key_TakePress(KEY_EXCHANGE);
                break;
            }
            if (Lottery_IsBusy() != 0U)
            {
                (void)Key_TakePress(KEY_TICKET);
                (void)Key_TakePress(KEY_EXCHANGE);
            }
            if (Key_TakePress(KEY_TICKET) != 0U)
            {
                Game_HandleTicketKey();
                break;
            }
            if (Key_TakePress(KEY_GAME) != 0U)
            {
                if ((s_line7_lock_active != 0U) ||
                    (Lottery_BlocksGameKeys() != 0U))
                {
                    break;
                }
                Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_NO_COIN);
            }
            if (Key_TakePress(KEY_EXCHANGE) != 0U)
            {
                Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_EXCHANGE);
                Game_HandleTicketKey();
            }
            if (Standby_CanStart(s_state_start_ms,
                                 s_game_coin,
                                 s_coins_in_channel_mask) != 0U)
            {
                Standby_Start();
                s_game_mode = GAME_MODE_STANDBY;
            }
            break;
        case GAME_MODE_STANDBY:
            (void)Eye_TakeChannelTriggerMask();
            if (Key_TakePress(KEY_SET) != 0U)
            {
                Standby_Stop();
                Game_EnterSettingMode();
                break;
            }
            if (Key_TakePress(KEY_ACCOUNT) != 0U)
            {
                Standby_Stop();
                Game_EnterAccountMode();
                break;
            }
            if (Key_TakePress(KEY_TICKET) != 0U)
            {
                Standby_Stop();
                Game_RestoreGameDisplay();
                Game_HandleTicketKey();
                if (s_game_mode == GAME_MODE_STANDBY)
                {
                    Game_EnterIdleOrReady();
                }
                break;
            }
            if (Key_TakePress(KEY_GAME) != 0U)
            {
                if (Setting_IsStandbySoundEnabled() != 0U)
                {
                    Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_NO_COIN);
                }
            }
            if (Key_TakePress(KEY_EXCHANGE) != 0U)
            {
                if (Setting_IsStandbySoundEnabled() != 0U)
                {
                    Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_EXCHANGE);
                }
                Game_HandleTicketKey();
            }
            Standby_Task();
            break;
        case GAME_MODE_READY:
            (void)Eye_TakeChannelTriggerMask();
            if (Key_TakePress(KEY_SET) != 0U)
            {
                Game_EnterSettingMode();
                break;
            }
            if (Key_TakePress(KEY_ACCOUNT) != 0U)
            {
                Game_EnterAccountMode();
                break;
            }
            if (Lottery_BlocksGameKeys() != 0U)
            {
                (void)Key_TakePress(KEY_TICKET);
                (void)Key_TakePress(KEY_GAME);
                (void)Key_TakePress(KEY_EXCHANGE);
                break;
            }
            if (Lottery_IsBusy() != 0U)
            {
                (void)Key_TakePress(KEY_TICKET);
                (void)Key_TakePress(KEY_EXCHANGE);
            }
            if (Key_TakePress(KEY_TICKET) != 0U)
            {
                Game_HandleTicketKey();
                break;
            }
            if (Key_TakePress(KEY_EXCHANGE) != 0U)
            {
                Game_HandleTicketKey();
            }
            if (Key_TakePress(KEY_GAME) != 0U)
            {
                if (s_line7_lock_active != 0U)
                {
                    break;
                }
                if (s_game_coin == 0U)
                {
                    Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_NO_COIN);
                    Game_EnterIdleOrReady();
                    break;
                }
                if ((Game_OutputBusy() != 0U) || (Solenoid_IsBusy() != 0U) ||
                    ((s_game_score != 0U) && (s_coins_in_channel_mask == 0U)))
                    break;
                s_transit_mask = 0U;
                s_transit_count[0] = s_transit_count[1] = 0U;
                (void)Eye_TakeTransitTriggerMask();
                Game_SetCoin((uint16_t)(s_game_coin - 1U));
                Account_AddGameUse(1U);
#ifdef BOOM_SCREEN_GAME
                if(!Account_SaveNow() || !BoomAward_OnStake()) {
                    Fault_Report(FAULT_CODE_E16);break;
                }
#endif
                (void)Eye_TakeChannelTriggerMask();
                Game_ResetDropResultWait();
                s_drop_start_active_mask = Eye_GetChannelActiveMask();
                motor_start_primask = __get_PRIMASK();
                __disable_irq();
                Eye_ClearCounter(EYE_COUNTER_GAME_MOTOR);
                Motor_RunForward(MOTOR_GAME_COIN);
                if (motor_start_primask == 0U)
                {
                    __enable_irq();
                }
                Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_DROP);
                Game_AudioSetBack(GAME_AUDIO_BACK_IDLE);
                s_state_start_ms = Gtim_NowMs();
                s_game_mode = GAME_MODE_START;
            }
            break;
        case GAME_MODE_START:
            s_drop_start_active_mask &= Eye_GetChannelActiveMask();
            drop_mask = 0U;
            if (Motor_GetDirection(MOTOR_GAME_COIN) != MOTOR_DIR_STOP)
            {
                motor_count = Eye_TakeCounter(EYE_COUNTER_GAME_MOTOR);
                if ((motor_count != 0U) &&
                    (s_drop_result_waiting == 0U))
                {
                    Motor_Stop(MOTOR_GAME_COIN);
                    s_drop_result_waiting = 1U;
                    s_drop_result_wait_start_ms = Gtim_NowMs();
                }
                (void)Key_TakePress(KEY_GAME);
                break;
            }
            drop_mask = Eye_TakeChannelTriggerMask();
            if (drop_mask == 0U)
            {
                active_drop_mask =
                    (uint16_t)(Eye_GetChannelActiveMask() &
                               (uint16_t)(~s_drop_start_active_mask));
                if (active_drop_mask != 0U)
                {
                    drop_mask = active_drop_mask;
                }
                else
                {
                    if ((s_drop_result_waiting != 0U) &&
                        (Gtim_IsElapsed(s_drop_result_wait_start_ms,
                                        GAME_DROP_CHANNEL_JAM_MS) != 0U))
                    {
                        Motor_Stop(MOTOR_GAME_COIN);
                        (void)Key_TakePress(KEY_GAME);
                        Fault_Report(FAULT_CODE_E16);
                    }
                    (void)Key_TakePress(KEY_GAME);
                    break;
                }
            }
            (void)Key_TakePress(KEY_GAME);
            Game_ResetDropResultWait();
            Segment_EyeLedSetChannelMask(drop_mask);
            middle_drop_mask = (uint16_t)(drop_mask & GAME_SCORE_CHANNEL_MASK);
            if ((middle_drop_mask & s_coins_in_channel_mask) != 0U)
            {
                Game_StartFailEyeBlink(middle_drop_mask & s_coins_in_channel_mask);
                Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_FAIL);
                s_coins_in_channel_mask = 0U;
                Game_SetScore(0U);
                Segment_GridShowMask(0U);
                s_fail_sequence = GAME_FAIL_SEQUENCE_BLINK;
                s_state_start_ms = Gtim_NowMs();
                s_game_mode = GAME_MODE_OVER;
#ifdef BOOM_SCREEN_GAME
                if(BoomAward_Busy() && !BoomAward_Select(0U,0U,1U))
                    Fault_Report(FAULT_CODE_E16);
#endif
                break;
            }
            /* A coin has exactly one final pocket. Multiple simultaneous
             * fresh pockets are ambiguous: stop and ask the existing E16 path
             * to recover, rather than awarding multiple cells. */
            if ((middle_drop_mask == 0U) ||
                ((middle_drop_mask & (middle_drop_mask - 1U)) != 0U))
            {
                Fault_Report(FAULT_CODE_E16);
                break;
            }
            s_coins_in_channel_mask |= middle_drop_mask;
            line_score = Score_CalcLineScore(s_coins_in_channel_mask);
#ifdef BOOM_SCREEN_GAME
            if(s_coins_in_channel_mask==SCORE_GRID_MASK)line_score=100U;
#endif
            if (line_score != s_game_score)
                Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_LINE_WIN);
            else
                Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_HIT_CHANNEL);
            Game_SetScore(line_score);
#ifdef BOOM_SCREEN_GAME
            if(!Account_SaveNow()) {Fault_Report(FAULT_CODE_E16);break;}
            if(BoomAward_Busy() && !BoomAward_Select(s_coins_in_channel_mask,s_game_score,0U)) {
                Fault_Report(FAULT_CODE_E16);break;
            }
#endif
            Segment_GridShowMask(s_coins_in_channel_mask);
            if (Score_GetJackpotTier(s_coins_in_channel_mask) != 0U)
            {
                s_line7_lock_active = 1U;
                s_line7_settlement_started = 0U;
                JackpotDisplay_SetBlink(1U);
            }
            Game_EnterIdleOrReady();
            break;

        case GAME_MODE_LUCKY:
            (void)Key_TakePress(KEY_GAME);
            if (Lottery_IsBusy() == 0U)
            {
                Game_EnterIdleOrReady();
            }
            break;
        case GAME_MODE_ONLINE:
            (void)Key_TakePress(KEY_GAME);
            Game_EnterIdleOrReady();
            break;
        case GAME_MODE_LINE7_HOLD:
            (void)Key_TakePress(KEY_GAME);
            if ((Key_TakePress(KEY_TICKET) != 0U) ||
                (Key_TakePress(KEY_EXCHANGE) != 0U))
                Game_StartLine7Settlement();
            break;

        case GAME_MODE_JACKPOT_WAIT:
            (void)Key_TakePress(KEY_GAME);
            (void)Key_TakePress(KEY_TICKET);
            (void)Key_TakePress(KEY_EXCHANGE);
            if (s_settlement_checkpoint_pending != 0U) break;
            if ((s_jackpot_settlement_phase ==
                 GAME_JACKPOT_SETTLEMENT_AWARD_WAIT) &&
                (Jackpot_PeekAward(&jackpot_award) != 0U))
            {
                Game_StopJackpotLinePresentation();
                if (jackpot_award == 0U)
                {
                    s_jackpot_settlement_phase =
                        GAME_JACKPOT_SETTLEMENT_NONE;
                    s_jackpot_tier_pending = 0U;
                    s_jackpot_round_had_gift = 0U;
                    Account_SetJackpotSettlement(0U, 0U, 0U);
                    s_settlement_checkpoint_pending = 1U;
                    (void)Game_SettlementCheckpointReady();
                    Game_EnterIdleOrReady();
                    break;
                }
                if (Game_AddLinePrizeAndHold(0U, jackpot_award) != 0U)
                {
                    Game_PlayJackpotAwardAudio(s_jackpot_tier_pending);
                    if (s_jackpot_round_had_gift != 0U)
                    {
                        Account_AddGiftWinValue(jackpot_award);
                    }
                    if ((Setting_IsCardPayoutEnabled() != 0U) &&
                        (Account_IsCreditTransfer() == 0U))
                    {
                        (void)Game_StartCardPayout();
                    }
                    if (s_game_mode == GAME_MODE_TICKET_HOLD)
                    {
                        s_line_payout_hold_start_ms = Gtim_NowMs();
                        s_state_start_ms = s_line_payout_hold_start_ms;
                    }
                    s_jackpot_settlement_phase =
                        GAME_JACKPOT_SETTLEMENT_BONUS_PAYOUT;
                    Account_SetJackpotSettlement((uint8_t)s_jackpot_settlement_phase,
                                                s_jackpot_tier_pending,
                                                s_jackpot_round_had_gift);
                    s_settlement_checkpoint_pending = 1U;
                    (void)Game_SettlementCheckpointReady();
                }
            }
            break;
        case GAME_MODE_TICKET_HOLD:
            if (s_ticket_clear_hold_active != 0U) break;
            if (Gtim_IsElapsed(s_line_payout_hold_start_ms, GAME_TICKET_SHOW_HOLD_MS) == 0U)
            {
                break;
            }
            if ((s_jackpot_settlement_phase ==
                 GAME_JACKPOT_SETTLEMENT_BONUS_PAYOUT) &&
                (Audio_IsLoudSequenceBusy() != 0U))
            {
                break;
            }
            if (s_line_payout_pending != 0U)
            {
                if (Setting_IsCoinPayoutEnabled() != 0U)
                {
                    if (Payout_AddPrize(s_line_payout_pending) != 0U)
                    {
                        Audio_PlayIndexOn(AUDIO_CHIP_1, GAME_AUDIO_TRIG_LINE_WIN);
                    }
                }
                s_line_payout_pending = 0U;
            }
            Game_EnterIdleOrReady();
            break;
        case GAME_MODE_OVER:
            (void)Key_TakePress(KEY_GAME);
            if (s_fail_sequence == GAME_FAIL_SEQUENCE_BLINK)
            {
                if (s_fail_eye_blink_mask != 0U)
                {
                    break;
                }
                Solenoid_Pulse(GAME_SOLENOID_PULSE_MS);
                s_fail_sequence = GAME_FAIL_SEQUENCE_SOLENOID;
                break;
            }
            if ((s_fail_sequence == GAME_FAIL_SEQUENCE_SOLENOID) &&
                (Solenoid_IsBusy() != 0U))
            {
                break;
            }
            s_fail_sequence = GAME_FAIL_SEQUENCE_NONE;
            Account_AddGameRound(1U);
            s_coins_in_channel_mask = 0U;
            s_round_has_gift_light = 0U;
            Game_SetScore(0U);
            Game_StopJackpotLinePresentation();
            Segment_EyeLedClearAll();
            Game_EnterIdleOrReady();
            break;
        case GAME_MODE_SETTING:
            Game_TaskSettingMode();
            break;
        case GAME_MODE_ACCOUNT:
            Game_TaskAccountMode();
            break;
        case GAME_MODE_FAULT:
        default:
            Motor_StopAll();
            Ticket_Pause();
            WiperMotor_Stop();
            Solenoid_Release();
            Segment_SetFaultCode((uint8_t)Fault_GetCode());
            break;
    }
    if ((s_game_mode != GAME_MODE_POST) &&
        (s_game_mode != GAME_MODE_SETTING) &&
        (s_game_mode != GAME_MODE_ACCOUNT) &&
        (s_game_mode != GAME_MODE_FAULT))
        Game_UpdatePlayDisplay();
    Game_UpdateE14Display();
    Game_AudioUpdateBack();
    if (s_game_mode == GAME_MODE_FAULT)
    {
        Key_UpdateLampBlink(0U, 0U, 0U);
    }
    else if (s_game_mode == GAME_MODE_STANDBY)
    {
        Standby_UpdateKeyLamps();
    }
    else if ((s_game_mode == GAME_MODE_SETTING) ||
             (s_game_mode == GAME_MODE_ACCOUNT))
    {
        Key_UpdateLampBlink(0U, 0U, Lottery_IsBusy());
    }
    else if (s_line7_lock_active != 0U)
    {
        Key_UpdateLampBlink(0U,
                            (s_line7_settlement_started == 0U) ? 1U : 0U,
                            Lottery_IsBusy());
    }
    else
    {
        Key_UpdateLampBlink((s_game_coin != 0U) ? 1U : 0U,
                            ((s_game_score != 0U) ||
                             ((Setting_IsCardPayoutEnabled() != 0U) &&
                              (s_game_prize >= Setting_GetCardCoinsPerBatch()))) ? 1U : 0U,
                            Lottery_IsBusy());
    }
}
Game_Mode Game_GetMode(void)
{
    return s_game_mode;
}
void Game_SetScore(uint16_t value)
{
    s_game_score = value;

    Account_SetGridMask(s_coins_in_channel_mask);
    Account_SetGameState(s_game_score, s_game_prize, s_game_coin);
}
void Game_SetPrize(uint16_t value)
{
    s_game_prize = value;
    Account_SetGridMask(s_coins_in_channel_mask);
    Account_SetGameState(s_game_score, s_game_prize, s_game_coin);
}
void Game_SetCoin(uint16_t value)
{
    uint16_t old_coin;
    old_coin = s_game_coin;
    s_game_coin = value;

    Account_SetGridMask(s_coins_in_channel_mask);
    Account_SetGameState(s_game_score, s_game_prize, s_game_coin);
    if (s_game_coin != 0U)
    {
        WiperMotor_Run();
    }
    else if (old_coin != 0U)
    {
        WiperMotor_StopAfter(WIPER_MOTOR_ZERO_DELAY_MS);
    }
    else
    {
    }
}

/* Physical displays are jackpot / remaining starts / collectable reward.
 * During payout the right display shows the existing output queue balance. */
static void Game_UpdatePlayDisplay(void)
{
    uint32_t reward = s_game_score;
    if (Score_GetJackpotTier(s_coins_in_channel_mask) != 0U)
#ifdef BOOM_SCREEN_GAME
        reward = (uint32_t)Jackpot_GetCurrent()+100U;
#else
        reward = Jackpot_GetCurrent();
#endif
    if (Setting_IsCardPayoutEnabled() != 0U)
        reward += s_game_prize;
    else if (s_game_prize != 0U)
        reward = s_game_prize;
    if (reward > 65535U) reward = 65535U;
    Segment_SetLeftNumber(Jackpot_GetCurrent());
    Segment_SetMiddleNumber(s_game_coin);
    Segment_SetRightNumber((uint16_t)reward);
    Segment_GridShowMask(s_coins_in_channel_mask);
}

static uint8_t Game_OutputBusy(void)
{
#ifdef BOOM_SCREEN_GAME
    if(BoomAward_Busy() || BoomAward_Error())return 1U;
#endif
    return (((s_game_prize != 0U) && (Setting_IsCardPayoutEnabled() == 0U)) ||
            (Account_IsCreditTransfer() != 0U) ||
            (s_line_payout_pending != 0U) ||
            (Payout_IsBusy() != 0U) || (Ticket_IsBusy() != 0U) ||
            (s_card_payout_remaining != 0U) ||
            (s_jackpot_settlement_phase != GAME_JACKPOT_SETTLEMENT_NONE));
}

uint8_t Game_GetTransitMask(void) { return s_transit_mask; }
uint16_t Game_GetTransitCount(uint8_t input)
{
    return (input < 2U) ? s_transit_count[input] : 0U;
}
uint16_t Game_GetGridMask(void) { return s_coins_in_channel_mask; }

#ifdef BOOM_SCREEN_GAME
/* The pending journal owns a direct COIN award, independent of P1. Main
 * lottery_count_total and game_prize are saved in the same 64-byte record.
 * Queue hardware only after that delivery marker is durably saved. */
static void Game_BoomTask(void)
{
    BoomAward_Result r; Account_Data a;
    if(!SelfTest_IsDone() || s_game_mode==GAME_MODE_POST || s_game_mode==GAME_MODE_FAULT)return;
    if(!BoomAward_Busy())return;
    if(!s_boom_screen_started) {
        BoomScreen_Start();s_boom_screen_started=1;s_boom_chosen=0;
        /* Interrupted transit before final detection cannot award a lamp. */
        if(!BoomAward_GetPending(&r)) {
            if(!BoomAward_Select(s_coins_in_channel_mask,s_game_score,1U))return;
        }
    }
    if(!BoomAward_GetPending(&r))return;
    if(!s_boom_chosen){BoomScreen_Choose(r.result);s_boom_chosen=1;}
    if(!BoomScreen_Finished() || s_game_mode==GAME_MODE_OVER)return;
    Account_GetData(&a);
    if(a.lottery_count_total<r.serial) {
        if((uint32_t)s_game_prize+r.coins>65535U) {Fault_Report(FAULT_CODE_E16);return;}
        s_coins_in_channel_mask=r.grid;Game_SetScore(r.score);
        if(r.coins){Game_SetPrize(s_game_prize+r.coins);Account_AddLotteryPayout(r.coins);}
        Account_AddLotteryCount(1U);
        if(r.result<9){s_round_has_gift_light=1;Account_AddGiftLightCount(1U);}
    }
    if(!Account_SaveNow())return;
    if(r.coins && !s_boom_output_started) {
        /* Reboot recovery already queued game_prize in POST; do not add twice. */
        if(!Payout_IsBusy() && s_game_prize>r.prize_before) {
            if(!Payout_AddPrize(s_game_prize-r.prize_before))return;
        }
        s_boom_output_started=1;
    }
    if(r.coins && (Payout_IsBusy() || s_game_prize>r.prize_before))return;
    if(!BoomAward_Complete())return;
    s_boom_screen_started=s_boom_chosen=s_boom_output_started=0;
    if(r.grid==SCORE_GRID_MASK) {
        s_line7_lock_active=1;s_line7_settlement_started=0;JackpotDisplay_SetBlink(1);
    }
    Segment_GridShowMask(s_coins_in_channel_mask);
    Segment_EyeLedSetChannelMask(s_coins_in_channel_mask);
    Game_EnterIdleOrReady();
}
#endif
