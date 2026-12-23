#ifndef _GAME_AUTHORITY_H
#define _GAME_AUTHORITY_H

#include <stdint.h>
#include "account_ledger.h"
#ifdef ELEVEN_HOST_TEST
#define RACE_TEMP_JACKPOT_TEST 1
#else
#define RACE_TEMP_JACKPOT_TEST 0
#endif
void WinnerControl_TestJackpot(uint8_t enabled);

#define GAME_AUTHORITY_ANIMAL_COUNT        6U
#define GAME_AUTHORITY_DEFAULT_COIN        10U
#define GAME_AUTHORITY_DEFAULT_BET         10U
#define GAME_AUTHORITY_DEFAULT_MAX_BET     1000U
#define GAME_AUTHORITY_DEFAULT_PAYOUT_UNIT 100U
#define GAME_AUTHORITY_SETTINGS_COUNT      37U
#define GAME_AUTHORITY_COLLECT_INTERVAL_MS     1000U
#define GAME_AUTHORITY_COLLECT_POINTS_PER_TICK 10U
#define GAME_AUTHORITY_COLLECT_POINTS_PER_SECOND 10U

typedef enum
{
    GAME_STATE_IDLE = 0,
    GAME_STATE_BETTING,
    GAME_STATE_RACE_PREPARE,
    GAME_STATE_WAIT_RACE_OVER,
    GAME_STATE_RESULT,
    GAME_STATE_WAIT_RESULT_OVER,
    GAME_STATE_WIN_WAIT_START,
    GAME_STATE_WIN_COLLECTING,
    GAME_STATE_SETTING,
    GAME_STATE_PAYOUT,
    GAME_STATE_FAULT
} GameState;

typedef struct
{
    uint32_t race_duration_ms;
    uint32_t result_duration_ms;
    uint32_t coin_credit_points;
    uint32_t bet_points;
    uint32_t max_round_bet;
    uint32_t payout_unit_points;
    uint32_t target_rtp_bp;
    uint32_t base_odds[GAME_AUTHORITY_ANIMAL_COUNT];
    uint32_t volume_percent;
    uint32_t device_id;
    uint32_t serial_debug_enabled;
    uint32_t control_level;
    uint32_t small_pace_percent; /* Legacy field: maximum eligible jackpot wait in rounds. */
    uint32_t multiplier_mode;
    uint32_t lion_max_bet;
    uint32_t other_max_bet;
    uint32_t ticket_coins; /* Historical field name: tickets per one coin, 1..100. */
    uint32_t machine_mode;
    uint32_t branch_number;
    uint32_t branch_volume;
    uint32_t branch_type;
    uint32_t branch_source;
    uint32_t acceptor_type;
    uint32_t acceptor_source; /* Schema 7: local control mode, 0 joystick / 1 six buttons. */
    uint32_t running_minutes;
    uint32_t system_formula;
    uint32_t system_password;
    uint32_t max_round_award;
    uint32_t return_band_bp;
    uint32_t coin_input;
    uint32_t payout_input;
    uint32_t payout_output;
} GameSettings;

typedef struct
{
    uint64_t coin_in_count, coin_in_value;
    uint64_t commitment, payout_count, payout_value;
    uint64_t bet_total, rounds, jackpot_count, ticket_count;
    uint64_t runtime_seconds;
    uint64_t report_coin_in, report_coin_out, report_in_value, report_out_value;
    uint32_t report_count;
} AccountData;

typedef struct
{
    /* Fixed EEPROM layout: pace_scaled is points accrued since the last jackpot;
     * jackpot_debt counts eligible rounds deferred by the return-rate guard. */
    uint64_t pace_scaled;
    uint32_t rng, tie_seed, jackpot_debt;
    uint8_t remaining[5];
    uint8_t token, token_valid, odds_mode;
    uint8_t miss_streak, guarantee_threshold, accounting_version, recovery_active;
} WinnerControlState;

typedef struct
{
    uint32_t award;
    int64_t headroom;
    uint8_t winner, tier, paced, valid;
} WinnerPlan;

/* Appended to the EEPROM state so V3/V4 offsets remain unchanged. */
typedef struct
{
    uint64_t pool_points;
    uint64_t net_loss_points;
    uint32_t reserve_remainder;
    uint32_t eligible_misses;
    uint32_t reserve_every_coins;
    uint32_t pool_threshold_coins;
    /* Legacy field names retain the V6 EEPROM layout and protocol indexes.
     * Units now are: miss rounds, min interval rounds, lion-only %, small %, small cap points. */
    uint32_t small_loss_coins;
    uint32_t target_profit_bp;
    uint32_t jackpot_base_percent;
    uint32_t jackpot_step_percent;
    uint32_t jackpot_cap_percent;
    uint8_t partner_id;
    uint8_t planned_partner_id;
    uint8_t planned_jackpot;
    uint8_t planned_small;
} GameRewardState;

typedef struct
{
    uint32_t wins[GAME_AUTHORITY_ANIMAL_COUNT];
    uint64_t bets[GAME_AUTHORITY_ANIMAL_COUNT];
    uint64_t awards[GAME_AUTHORITY_ANIMAL_COUNT];
    uint64_t jackpot_paid_points;
    uint64_t small_paid_points;
    uint32_t small_count;
    uint32_t bonus_hits; /* Previous four bytes of tail padding; unchanged EEPROM size. */
} GameStatistics;

typedef struct {
    AccountData account;
    AccountLedger ledger;
    GameStatistics statistics;
    uint64_t service_in,service_out,double_paid;
    uint32_t outcomes[11];
    int64_t lock_base;
} ModeAccount;

typedef struct {
    uint32_t scheme_id, scheme_version, locked_id, locked_version, table_crc;
    uint32_t counts[11];
    uint64_t double_paid;
    uint8_t outcome, mask, legacy_pending, reserved;
} ElevenState;

typedef struct {
    uint32_t epoch, round, seed;
    uint8_t phase, outcome, members, seconds;
} LinkJournal;

typedef struct
{
    GameState state;
    GameSettings settings;
    uint8_t setting_index;
    uint32_t round_id;
    uint32_t balance_points;
    uint32_t bets[GAME_AUTHORITY_ANIMAL_COUNT];
    uint32_t odds[GAME_AUTHORITY_ANIMAL_COUNT];
    uint32_t locked_bets[GAME_AUTHORITY_ANIMAL_COUNT];
    uint8_t selected_id;
    uint8_t winner_id;
    uint32_t win_points;
    uint32_t win_total_points;
    uint32_t win_remaining_points;
    uint32_t last_win_points;
    uint32_t pending_payout_coins;
    uint32_t fault_code;
    uint32_t seq;
    uint32_t race_seq;
    uint32_t result_seq;
    uint32_t race_deadline_tick;
    uint32_t result_deadline_tick;
    uint32_t collect_seq;
    uint32_t collect_next_tick;
    uint32_t collect_deadline_tick;
    uint32_t collect_last_delta;
    uint8_t collect_fast_done;
    uint8_t race_result_credited;
    uint32_t locked_odds[GAME_AUTHORITY_ANIMAL_COUNT];
    uint32_t committed_award;
    uint32_t settings_revision;
    uint32_t payout_target, payout_done, payout_unit_locked;
    uint32_t last_settings_request, last_settings_base;
    uint32_t last_report_request;
    AccountData account;
    WinnerControlState control;
    WinnerPlan plan;
    uint32_t plan_dirty;
    GameRewardState reward;
    GameStatistics statistics;
    ElevenState eleven;
    uint32_t bonus_points;
    uint8_t bonus_active;
    LinkJournal link;
    uint16_t repeat_bets[GAME_AUTHORITY_ANIMAL_COUNT];
    uint64_t service_credit_in,service_credit_out;
    uint8_t setting_resume_state;
    uint32_t bonus_display;
    uint8_t bonus_formula_version,bonus_multiplier;
    uint8_t audio_levels[4]; /* Runtime mirror; separate audio EEPROM journal. */
    AccountLedger ledger;
    ModeAccount other_account;
    uint32_t clear_host,clear_epoch;
    uint8_t account_mode;
    uint8_t combo_wait[2]; /* Saturating counters for standalone and linked rounds. */
    int64_t lock_base;
    uint8_t retry_multiplier, retry_valid; /* RAM only, interrupted linked save. */
} GameAuthorityState;

void GameAuthority_AccountSync(GameAuthorityState *s);
void GameAuthority_AccountView(GameAuthorityState *s,uint8_t mode);
void GameAuthority_ClearAccount(GameAuthorityState *s,uint8_t mode);
void GameAuthority_ResetActiveAccount(GameAuthorityState *s);
void GameAuthority_ResetUpgradeAccounts(GameAuthorityState *s);

typedef uint8_t (*WinnerRandomSource)(uint32_t *value);
uint8_t WinnerControl_Pick(uint32_t scheme,uint8_t *outcome);
void WinnerControl_Adjust(const GameSettings *,const uint32_t [6],uint64_t,uint64_t,uint32_t,uint32_t [6]);
uint8_t WinnerControl_PickSnapshot(const GameAuthorityState *,const uint32_t [6],uint64_t,uint64_t,uint8_t *);
uint8_t WinnerControl_PickRound(const GameAuthorityState *s,uint8_t *outcome);
uint32_t WinnerControl_ComboPpm(uint8_t misses);
void WinnerControl_AdvanceCombo(GameAuthorityState *s,uint8_t outcome);
void WinnerControl_CommitOutcome(GameAuthorityState *s,uint8_t outcome);
uint8_t GameAuthority_PrepareLinked(GameAuthorityState *s,uint8_t outcome,uint32_t now);
uint8_t GameAuthority_RepeatBet(GameAuthorityState *s);
uint8_t GameAuthority_ServiceCredit(GameAuthorityState *s,uint8_t add);
uint8_t GameAuthority_ReportUnlock(GameAuthorityState *s,uint32_t lock_count,uint32_t request);
uint8_t GameAuthority_ReportBegin(GameAuthorityState *s,uint32_t lock_count,uint32_t request);
uint8_t GameAuthority_CancelBets(GameAuthorityState *s);
uint8_t GameAuthority_CycleBet(GameAuthorityState *s);
uint32_t GameAuthority_RepeatTotal(const GameAuthorityState *s);
uint8_t GameAuthority_CollectLinked(GameAuthorityState *s,uint32_t now);
void WinnerControl_SetRandomSource(WinnerRandomSource source);
uint8_t WinnerControl_Draw(uint32_t total, uint32_t *draw);
uint8_t WinnerControl_LockBonus(GameAuthorityState *state,uint32_t total_lion);
uint8_t WinnerControl_ValidateJournal(const GameAuthorityState *state);
uint32_t WinnerControl_TableCrc(uint32_t scheme_id);
uint32_t WinnerControl_Weight(uint32_t scheme_id, uint8_t outcome);
uint8_t WinnerControl_OutcomeMask(uint8_t outcome);
uint8_t WinnerControl_ApplyScheme(GameAuthorityState *state, uint32_t scheme_id);
uint8_t WinnerControl_NewRound(GameAuthorityState *state);
uint32_t WinnerControl_ConfigId(const GameSettings *settings);
uint32_t WinnerControl_TableOdds(uint32_t id,uint8_t animal);
uint8_t GameAuthority_PlaceAnimalBet(GameAuthorityState *state,uint8_t animal);

#define PLAN_DIRTY_BET        1U
#define PLAN_DIRTY_ODDS       2U
#define PLAN_DIRTY_COIN_IN    4U
#define PLAN_DIRTY_PAYOUT     8U
#define PLAN_DIRTY_COMMITMENT 16U
#define PLAN_DIRTY_POOL       32U
#define PLAN_DIRTY_SETTINGS   64U

void GameSettings_Default(GameSettings *settings);
uint8_t GameSettings_ApplyPreset(GameSettings *settings, uint8_t mode);
uint8_t GameSettings_Validate(const GameSettings *settings);
uint8_t GameSettings_RequiresEmptyBalance(const GameSettings *current,const GameSettings *next);
uint32_t GameSettings_Get(const GameSettings *settings, uint8_t index);
uint8_t GameSettings_Set(GameSettings *settings, uint8_t index, uint32_t value);
void WinnerControl_Begin(GameAuthorityState *state);
void WinnerControl_Evaluate(GameAuthorityState *state);
void WinnerControl_Commit(GameAuthorityState *state);
uint8_t WinnerControl_Migrate(GameAuthorityState *state);
uint8_t GameAuthority_ConfirmPayout(GameAuthorityState *state, uint32_t count);
void GameAuthority_RestoreTimers(GameAuthorityState *state, uint32_t now);

void GameAuthority_Init(GameAuthorityState *state);
uint32_t GameAuthority_TotalBet(const GameAuthorityState *state);
uint32_t GameAuthority_DisplayCredit(const GameAuthorityState *state);
void GameAuthority_UpdateOdds(GameAuthorityState *state);
uint8_t GameAuthority_AddCoin(GameAuthorityState *state);
uint8_t GameAuthority_SelectPrevious(GameAuthorityState *state);
uint8_t GameAuthority_SelectNext(GameAuthorityState *state);
uint8_t GameAuthority_PlaceBet(GameAuthorityState *state);
uint8_t GameAuthority_CanPrepareRace(const GameAuthorityState *state);
uint8_t GameAuthority_PrepareRace(GameAuthorityState *state, uint32_t now_tick);
uint8_t GameAuthority_HandleRaceOver(GameAuthorityState *state, uint32_t seq, uint32_t round, uint32_t now_tick);
uint8_t GameAuthority_HandleRaceTimeout(GameAuthorityState *state, uint32_t now_tick);
uint8_t GameAuthority_HandleResultOver(GameAuthorityState *state, uint32_t seq, uint32_t round);
uint8_t GameAuthority_HandleResultTimeout(GameAuthorityState *state, uint32_t now_tick);
uint8_t GameAuthority_StartWinCollect(GameAuthorityState *state, uint32_t now_tick);
uint8_t GameAuthority_PollWinCollect(GameAuthorityState *state, uint32_t now_tick);
uint8_t GameAuthority_FastFinishWinCollect(GameAuthorityState *state);
uint8_t GameAuthority_SettleLinked(GameAuthorityState *state);
uint8_t GameAuthority_OpenLinked(GameAuthorityState *state);
uint8_t GameAuthority_ReturnNoWin(GameAuthorityState *state);
uint8_t GameAuthority_ToggleSetting(GameAuthorityState *state);
uint8_t GameAuthority_SettingPrevious(GameAuthorityState *state);
uint8_t GameAuthority_SettingNext(GameAuthorityState *state);
uint8_t GameAuthority_SettingAdjustDown(GameAuthorityState *state);
uint8_t GameAuthority_SettingAdjustUp(GameAuthorityState *state);
uint8_t GameAuthority_StartPayout(GameAuthorityState *state);
uint8_t GameAuthority_RetryPayout(GameAuthorityState *state);
uint8_t GameAuthority_ClearPayoutFaultForUpgrade(GameAuthorityState *state);
uint8_t GameAuthority_PayoutTimeout(GameAuthorityState *state,uint32_t now,uint32_t last_pulse);
uint8_t GameAuthority_FinishPayout(GameAuthorityState *state);
uint8_t GameAuthority_ServiceReset(GameAuthorityState *state);
uint32_t GameAuthority_NextSequence(GameAuthorityState *state);
const char *GameAuthority_StateName(GameState state);
uint32_t GameAuthority_SettingValue(const GameAuthorityState *state, uint8_t index);
const char *GameAuthority_SettingItemName(uint8_t index);
uint32_t GameAuthority_SettingMinimum(uint8_t index);
uint32_t GameAuthority_SettingMaximum(uint8_t index);

#endif
