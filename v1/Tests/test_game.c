#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "boom_award.h"
#include "boom_screen.h"
#include "../Service/Src/game.c"

static uint32_t now_ms;
static uint16_t keys, fake_drop, fake_active, shown[3], shown_grid, paid;
static uint8_t fake_transit, request_tier, have_award, payout_busy;
static uint16_t fake_pool = 321U;
static uint32_t motor_pulses;
static Motor_Direction motor_direction;
static unsigned line_account, jackpot_account, game_use;
static uint8_t card_mode;
static uint16_t saved_grid, saved_reward, saved_credits, shown_eyes;
static uint32_t cards;
#ifdef BOOM_SCREEN_GAME
static Account_Data boom_data;
static BoomAward_Result boom_result;
static uint8_t boom_phase, screen_finished, screen_started, screen_chosen, select_failed;
void BoomAward_Init(void){boom_phase=screen_finished=screen_started=screen_chosen=0;memset(&boom_data,0,sizeof(boom_data));}
uint8_t BoomAward_OnStake(void){return 1;}
uint8_t BoomAward_Begin(uint8_t input){(void)input;boom_phase=1;return 1;}
uint8_t BoomAward_Busy(void){return boom_phase!=0;}
uint8_t BoomAward_Error(void){return 0;}
uint8_t BoomAward_Select(uint16_t grid,uint16_t score,uint8_t failed){select_failed=failed;boom_phase=2;boom_result.grid=grid;boom_result.score=score;boom_result.serial=boom_data.lottery_count_total+1;return 1;}
uint8_t BoomAward_GetPending(BoomAward_Result *r){if(boom_phase!=2)return 0;*r=boom_result;return 1;}
uint8_t BoomAward_Complete(void){boom_phase=0;return 1;}
void BoomScreen_Start(void){screen_started++;}
void BoomScreen_Choose(uint8_t result){(void)result;screen_chosen++;}
uint8_t BoomScreen_Finished(void){return screen_finished;}
void Account_GetData(Account_Data *d){*d=boom_data;}
void Account_AddLotteryCount(uint32_t n){boom_data.lottery_count_total+=n;}
void Account_AddLotteryPayout(uint32_t n){boom_data.lottery_payout_total+=n;}
#else
void Account_GetData(Account_Data *d){memset(d,0,sizeof(*d));}
#endif
GPIO_TypeDef test_ports[9];

uint32_t Gtim_NowMs(void) { return now_ms; }
uint8_t Gtim_IsElapsed(uint32_t start_ms, uint32_t period_ms) { return now_ms - start_ms >= period_ms; }
uint8_t SelfTest_IsDone(void) { return 1U; }
uint8_t Key_TakePress(Key_Id key) { uint16_t bit = (uint16_t)(1U << key); uint8_t yes = (keys & bit) != 0; keys &= ~bit; return yes; }
uint16_t Eye_TakeChannelTriggerMask(void) { uint16_t value = fake_drop; fake_drop = 0U; return value; }
uint16_t Eye_GetChannelActiveMask(void) { return fake_active; }
uint8_t Eye_TakeTransitTriggerMask(void) { uint8_t value = fake_transit; fake_transit = 0U; return value; }
uint32_t Eye_TakeCounter(Eye_Counter counter) { uint32_t value = motor_pulses; if (counter != EYE_COUNTER_GAME_MOTOR) return 0U; motor_pulses = 0U; return value; }
Motor_Direction Motor_GetDirection(Motor_Id motor) { (void)motor; return motor_direction; }
void Motor_RunForward(Motor_Id motor) { (void)motor; motor_direction = MOTOR_DIR_FORWARD; }
void Motor_Stop(Motor_Id motor) { (void)motor; motor_direction = MOTOR_DIR_STOP; }
uint8_t Setting_IsCoinPayoutEnabled(void) { return 1U; }
uint8_t Setting_IsCardPayoutEnabled(void) { return card_mode; }
uint16_t Setting_GetCardCoinsPerBatch(void) { return 10U; }
uint16_t Setting_GetCardsPerBatch(void) { return 1U; }
uint8_t Ticket_Add(uint32_t count) { cards+=count; return 1U; }
uint8_t Setting_IsImmediateAwardEnabled(void) { return 1U; }
uint16_t Setting_GetCoinsPerPoint(void) { return 1U; }
uint16_t Setting_GetCoinToPoint(void) { return 1U; }
uint8_t Account_SaveNow(void) { return 1U; }
void Account_GetGameState(uint16_t *score, uint16_t *prize, uint16_t *coin) { *score=saved_reward; *prize=0U; *coin=saved_credits; }
uint16_t Account_GetGridMask(void) { return saved_grid; }
void Account_GetCardPayoutPending(uint32_t *count, uint16_t *x, uint16_t *y) { *count = *x = *y = 0U; }
void Account_GetRtcTime(Account_RtcTime *time) { memset(time, 0, sizeof(*time)); }
void Account_AddLineTicket(uint32_t count) { line_account += count; }
void Account_AddGameUse(uint32_t count) { game_use += count; }
void Jackpot_AddLocalPayout(uint32_t count) { jackpot_account += count; }
uint16_t Jackpot_GetCurrent(void) { return fake_pool; }
uint8_t Jackpot_RequestAward(uint8_t tier) { request_tier = tier; have_award = 1U; return 1U; }
uint8_t Jackpot_PeekAward(uint16_t *award) { *award = fake_pool; return have_award; }
uint8_t Jackpot_ConfirmAward(void) { have_award = 0U; return 1U; }
uint8_t Payout_IsBusy(void) { return payout_busy; }
uint8_t Payout_AddPrize(uint16_t count) { payout_busy = count != 0U; return 1U; }
uint16_t Payout_TakePaidCount(void) { uint16_t value = paid; paid = 0U; return value; }
void Segment_SetLeftNumber(uint16_t value) { shown[0] = value; }
void Segment_SetMiddleNumber(uint16_t value) { shown[1] = value; }
void Segment_SetRightNumber(uint16_t value) { shown[2] = value; }
void Segment_GridShowMask(uint16_t mask) { shown_grid = mask; }
void Segment_EyeLedClearAll(void) { shown_eyes=0U; }
void Segment_EyeLedSetChannelMask(uint16_t mask) { shown_eyes|=mask; }

#include "auto_stubs.inc"

static void reset_game(void)
{
    keys = fake_drop = fake_active = paid = 0U;
    fake_transit = request_tier = have_award = payout_busy = 0U;
    motor_pulses = now_ms = 0U;
    line_account = jackpot_account = game_use = 0U;
    card_mode=0U; cards=0U;
    saved_grid=saved_reward=saved_credits=0U;
    motor_direction = MOTOR_DIR_STOP;
    Game_Init();
    Game_SetCoin(20U);
    s_game_mode = GAME_MODE_READY;
}
static void start_drop(void)
{
    keys = 1U << KEY_GAME;
    Game_Task();
    assert(Game_GetMode() == GAME_MODE_START);
}
static void land(unsigned eye)
{
    motor_pulses = 1U;
    Game_Task();
    assert(motor_direction == MOTOR_DIR_STOP);
    fake_drop = (uint16_t)(1U << (eye - 1U));
    Game_Task();
}
int main(void)
{
    unsigned i;
    reset_game();
    start_drop();
    fake_transit = 1U; Game_Task();
    fake_transit = 2U; Game_Task();
    fake_transit = 1U; Game_Task();
    assert(Game_GetMode() == GAME_MODE_START && Game_GetGridMask() == 0U);
    assert(Game_GetTransitMask() == 3U && Game_GetTransitCount(0U) == 2U);
    land(1U);
    assert(Game_GetGridMask() == 1U && s_game_score == 0U);
    assert(shown[0] == 321U && shown[1] == 19U && shown[2] == 0U);
    start_drop(); land(2U);
    start_drop(); land(3U);
    assert(s_game_score == 5U && shown_grid == 7U && shown[2] == 5U);
    start_drop(); land(4U);
    start_drop(); land(5U);
    start_drop(); land(6U);
    assert(s_game_score == 10U && game_use == 6U);
    start_drop(); land(1U);
    assert(Game_GetMode() == GAME_MODE_OVER);
    assert(Game_GetGridMask() == 0U && shown[2] == 0U && shown[1] == 13U);
    assert(line_account == 0U && payout_busy == 0U);

    reset_game();
    start_drop(); land(1U); start_drop(); land(2U); start_drop(); land(3U);
    keys = 1U << KEY_EXCHANGE; Game_Task();
    assert(s_game_score == 0U && s_game_prize == 5U && s_game_coin == 17U);
    assert(line_account == 5U && Game_GetGridMask() == 0U && shown[2] == 5U);
    now_ms += 1500U; Game_Task();
    keys = 1U << KEY_GAME; Game_Task();
    assert(s_game_coin == 17U && payout_busy != 0U);
    paid = 5U; payout_busy = 0U; Game_Task();
    assert(s_game_prize == 0U);

    reset_game();
    for (i = 1U; i <= 9U; ++i) { start_drop(); land(i); }
    assert(Game_GetGridMask() == 511U && Game_GetMode() == GAME_MODE_LINE7_HOLD);
    assert(shown[2] == 321U && request_tier == 0U);
    now_ms += 120000U; keys = 1U << KEY_GAME; Game_Task();
    assert(Game_GetMode() == GAME_MODE_LINE7_HOLD && s_game_coin == 11U);
    keys = 1U << KEY_TICKET; Game_Task();
    Game_Task();
    Game_Task(); /* Persist the request phase before accepting its reply. */
    assert(request_tier == 7U && jackpot_account == 321U && line_account == 0U);
    assert(s_game_prize == 321U && Game_GetGridMask() == 0U);
    now_ms += 1500U; Game_Task();
    paid = 321U; payout_busy = 0U; Game_Task(); Game_Task();
    assert(s_game_prize == 0U && s_line7_lock_active == 0U);
    assert(s_game_coin == 11U && Game_GetMode() == GAME_MODE_READY);
    /* A saved board is restored after self-test, including the lower lamps. */
    reset_game(); saved_grid=7U; saved_reward=5U; saved_credits=4U;
    Game_Init(); Game_Task();
    assert(Game_GetGridMask()==7U && shown_grid==7U && shown_eyes==7U);
    assert(shown[1]==4U && shown[2]==5U && Game_GetMode()==GAME_MODE_READY);
    saved_grid=511U; saved_reward=0U;
    Game_Init(); Game_Task();
    assert(Game_GetMode()==GAME_MODE_LINE7_HOLD && shown[2]==321U);
    /* Card balance remains claimable and combines with the next round. */
    reset_game(); card_mode=1U; Game_SetPrize(3U);
    start_drop(); land(1U); start_drop(); land(2U); start_drop(); land(3U);
    assert(shown[2]==8U);
    keys=1U<<KEY_EXCHANGE; Game_Task();
    assert(s_game_prize==8U && cards==0U && Game_GetGridMask()==0U);
    Game_SetPrize(12U); keys=1U<<KEY_EXCHANGE; Game_Task();
    assert(cards==1U && s_card_payout_remaining==1U && s_game_prize==2U);
    puts("PASS: actual Game_Task transit, failure, manual payout, displays, full jackpot");
    return 0;
}
