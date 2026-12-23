#include "game_authority.h"
#include <string.h>
#include <limits.h>

void GameAuthority_AccountView(GameAuthorityState *s,uint8_t mode)
{
    ModeAccount old;
    mode=!!mode;
    if(s->account_mode==mode) return;
    memset(&old,0,sizeof(old));
    old.account=s->account; old.ledger=s->ledger; old.statistics=s->statistics;
    old.service_in=s->service_credit_in; old.service_out=s->service_credit_out;
    old.double_paid=s->eleven.double_paid; memcpy(old.outcomes,s->eleven.counts,sizeof(old.outcomes));
    old.lock_base=s->lock_base;
    s->account=s->other_account.account; s->ledger=s->other_account.ledger;
    s->statistics=s->other_account.statistics;
    s->service_credit_in=s->other_account.service_in; s->service_credit_out=s->other_account.service_out;
    s->eleven.double_paid=s->other_account.double_paid;
    memcpy(s->eleven.counts,s->other_account.outcomes,sizeof(s->eleven.counts));
    s->lock_base=s->other_account.lock_base;
    s->other_account=old; s->account_mode=mode;
}
void GameAuthority_AccountSync(GameAuthorityState *s) { GameAuthority_AccountView(s,(uint8_t)s->settings.machine_mode); }
void GameAuthority_ClearAccount(GameAuthorityState *s,uint8_t mode)
{
    uint8_t active=s->account_mode;
    GameAuthority_AccountView(s,mode);
    memset(&s->account,0,sizeof(s->account)); memset(&s->ledger,0,sizeof(s->ledger));
    memset(&s->statistics,0,sizeof(s->statistics)); memset(s->eleven.counts,0,sizeof(s->eleven.counts));
    s->eleven.double_paid=s->service_credit_in=s->service_credit_out=0U;
    s->lock_base=0;
    GameAuthority_AccountView(s,active);
}
void GameAuthority_ResetActiveAccount(GameAuthorityState *s)
{
    GameAuthorityState n;
    GameAuthority_Init(&n); n.settings=s->settings; n.account_mode=s->account_mode;
    n.other_account=s->other_account; n.clear_host=s->clear_host; n.clear_epoch=s->clear_epoch;
    n.link.epoch=s->link.epoch; n.link.round=s->link.round; n.link.seconds=s->link.seconds;
    n.round_id=s->round_id; n.seq=s->seq; n.settings_revision=s->settings_revision;
    n.state=s->state==GAME_STATE_SETTING?GAME_STATE_SETTING:GAME_STATE_IDLE;
    n.setting_resume_state=GAME_STATE_IDLE; n.control.rng=s->control.rng;
    memcpy(n.audio_levels,s->audio_levels,4U); GameAuthority_UpdateOdds(&n);
    *s=n;
}

void GameAuthority_ResetUpgradeAccounts(GameAuthorityState *s)
{
    uint32_t active_seconds=s->account.runtime_seconds,other_seconds=s->other_account.account.runtime_seconds;
    GameRewardState config=s->reward;
    GameAuthority_ResetActiveAccount(s);
    memset(&s->other_account,0,sizeof(s->other_account));
    s->account.runtime_seconds=active_seconds;
    s->other_account.account.runtime_seconds=other_seconds;
    s->reward.reserve_every_coins=config.reserve_every_coins;
    s->reward.pool_threshold_coins=config.pool_threshold_coins;
    s->reward.small_loss_coins=config.small_loss_coins;
    s->reward.target_profit_bp=config.target_profit_bp;
    s->reward.jackpot_base_percent=config.jackpot_base_percent;
    s->reward.jackpot_step_percent=config.jackpot_step_percent;
    s->reward.jackpot_cap_percent=config.jackpot_cap_percent;
    s->state=GAME_STATE_IDLE; s->setting_resume_state=GAME_STATE_IDLE;
}

void GameAuthority_Init(GameAuthorityState *s)
{
    memset(s,0,sizeof(*s)); GameSettings_Default(&s->settings);
    s->selected_id=1; s->settings_revision=1; s->control.rng=0x13572468;
    s->link.seconds=20U;
    s->audio_levels[0]=100U; s->audio_levels[1]=30U;
    s->audio_levels[2]=s->audio_levels[3]=70U;
    s->reward.reserve_every_coins=10U;
    s->reward.pool_threshold_coins=100U;
    s->reward.small_loss_coins=5U;
    s->reward.target_profit_bp=3U;
    s->reward.jackpot_base_percent=50U;
    s->reward.jackpot_step_percent=25U;
    s->reward.jackpot_cap_percent=300U;
    GameAuthority_UpdateOdds(s);
}
uint32_t GameAuthority_TotalBet(const GameAuthorityState *s)
{
    uint8_t i; uint32_t total=0;
    for(i=0;i<6;i++) total+=s->bets[i];
    return total;
}
uint8_t GameAuthority_AddCoin(GameAuthorityState *s)
{
    GameAuthority_AccountSync(s);
    uint64_t reserved=(s->state==GAME_STATE_PAYOUT)?(uint64_t)s->pending_payout_coins*s->payout_unit_locked:
        ((s->state==GAME_STATE_WAIT_RACE_OVER || s->state==GAME_STATE_RACE_PREPARE)?s->committed_award:s->win_remaining_points);
    if((uint64_t)s->balance_points+reserved+s->settings.coin_credit_points>INT32_MAX) return 0;
    if(s->account.coin_in_value>INT64_MAX-1000000ULL || s->account.coin_in_count==UINT64_MAX) return 0;
    s->balance_points+=s->settings.coin_credit_points;
    s->account.coin_in_count++; s->account.coin_in_value+=s->settings.coin_credit_points;
    if(s->state==GAME_STATE_IDLE) s->state=GAME_STATE_BETTING;
    s->plan_dirty|=PLAN_DIRTY_COIN_IN;
    return 1;
}
uint8_t GameAuthority_SelectPrevious(GameAuthorityState *s)
{
    if(s->state!=GAME_STATE_BETTING) return 0;
    s->selected_id=s->selected_id<=1?6:s->selected_id-1; return 1;
}
uint8_t GameAuthority_SelectNext(GameAuthorityState *s)
{
    if(s->state!=GAME_STATE_BETTING) return 0;
    s->selected_id=s->selected_id>=6?1:s->selected_id+1; return 1;
}
uint8_t GameAuthority_PlaceBet(GameAuthorityState *s)
{
    uint8_t i,j; uint32_t next,limit; uint64_t maximum,other=0U;
    if(s->state!=GAME_STATE_BETTING || s->selected_id<1 || s->selected_id>6 ||
        s->balance_points<s->settings.bet_points) return 0;
    i=s->selected_id-1; next=s->bets[i]+s->settings.bet_points;
    limit=i==0?s->settings.lion_max_bet:s->settings.other_max_bet;
    if(next< s->bets[i] || next>limit ||
       (uint64_t)GameAuthority_TotalBet(s)+s->settings.bet_points>s->settings.max_round_bet) return 0;
    for(j=1U;j<6U;j++) {
        uint64_t award=(uint64_t)(j==i?next:s->bets[j])*s->odds[j];
        if(award>other) other=award;
    }
    maximum=(uint64_t)(i==0U?next:s->bets[0])*(s->odds[0]+16U)+other;
    if(maximum>INT32_MAX || (uint64_t)s->balance_points-s->settings.bet_points+maximum>INT32_MAX ||
       s->account.commitment>INT64_MAX-maximum) return 0;
    s->balance_points-=s->settings.bet_points; s->bets[i]=next;
    GameAuthority_UpdateOdds(s); s->plan_dirty|=PLAN_DIRTY_BET; return 1;
}
uint8_t GameAuthority_ServiceCredit(GameAuthorityState *s,uint8_t add)
{
    uint8_t racing=s->state==GAME_STATE_WAIT_RACE_OVER;
    GameAuthority_AccountSync(s);
    GameAuthorityState next=*s;
    if((!racing && s->state!=GAME_STATE_IDLE && s->state!=GAME_STATE_BETTING) || s->fault_code) return 0U;
    if(add) {
        uint32_t reserved=racing?s->committed_award:0U;
        if((uint64_t)s->balance_points+reserved+100U>INT32_MAX || s->service_credit_in>UINT64_MAX-100U) return 0U;
        if(!s->settings.coin_credit_points || (100*ACCOUNT_UNITS_PER_COIN)%s->settings.coin_credit_points ||
           !AccountLedger_Add(&next.ledger.service_in,100*ACCOUNT_UNITS_PER_COIN/s->settings.coin_credit_points)) return 0U;
        next.balance_points+=100U; next.service_credit_in+=100U;
        if(!racing) {
            next.state=GAME_STATE_BETTING;
            if(GameAuthority_TotalBet(s) && !GameAuthority_CanPrepareRace(&next)) return 0U;
        }
    } else {
        if(s->balance_points<100U || s->service_credit_out>UINT64_MAX-100U) return 0U;
        if(!s->settings.coin_credit_points || (100*ACCOUNT_UNITS_PER_COIN)%s->settings.coin_credit_points ||
           !AccountLedger_Add(&next.ledger.service_out,100*ACCOUNT_UNITS_PER_COIN/s->settings.coin_credit_points)) return 0U;
        next.balance_points-=100U; next.service_credit_out+=100U;
        if(!racing && !next.balance_points && !GameAuthority_TotalBet(s)) next.state=GAME_STATE_IDLE;
    }
    *s=next; return 1U;
}
uint8_t GameAuthority_ReportUnlock(GameAuthorityState *s,uint32_t lock_count,uint32_t request)
{
    GameAuthorityState next;
    if(s->ledger.reported_lock==lock_count) return 1U;
    if(s->account.report_count==UINT32_MAX) return 0U;
    next=*s;
    if(!AccountLedger_Report(&next.ledger)) return 0U;
    next.account.report_count++;
    next.ledger.reported_lock=lock_count;
    next.account.report_coin_in=next.account.coin_in_count;
    next.account.report_coin_out=next.account.payout_count;
    next.account.report_in_value=next.account.coin_in_value;
    next.account.report_out_value=next.account.payout_value;
    next.last_report_request=request;
    *s=next; return 1U;
}
uint8_t GameAuthority_ReportBegin(GameAuthorityState *s,uint32_t lock_count,uint32_t request)
{
    GameAuthorityState next;
    if(!request || s->ledger.flags || s->account.report_count==UINT32_MAX) return 0U;
    next=*s;
    if(!AccountLedger_Report(&next.ledger)) return 0U;
    next.account.report_count++;
    if(lock_count) next.ledger.reported_lock=lock_count;
    next.account.report_coin_in=next.account.coin_in_count;
    next.account.report_coin_out=next.account.payout_count;
    next.account.report_in_value=next.account.coin_in_value;
    next.account.report_out_value=next.account.payout_value;
    next.last_report_request=request;
    next.ledger.flags|=ACCOUNT_REPORT_PENDING;
    *s=next; return 1U;
}
uint8_t GameAuthority_CancelBets(GameAuthorityState *s)
{
    uint32_t total=GameAuthority_TotalBet(s);
    if(s->state!=GAME_STATE_BETTING || !total || s->fault_code || s->balance_points>INT32_MAX-total) return 0U;
    s->balance_points+=total; memset(s->bets,0,sizeof(s->bets));
    WinnerControl_Evaluate(s); return 1U;
}
uint8_t GameAuthority_CycleBet(GameAuthorityState *s)
{
    const uint32_t steps[]={1U,10U,50U}; unsigned i;
    if(s->settings.machine_mode && s->settings.branch_number!=1U) return 0U;
    if((s->state!=GAME_STATE_IDLE && s->state!=GAME_STATE_BETTING) || s->fault_code || s->settings_revision==UINT32_MAX) return 0U;
    for(i=0;i<3U;i++) if(s->settings.bet_points==steps[i]) break;
    s->settings.bet_points=steps[i<3U?(i+1U)%3U:1U]; s->settings_revision++; return 1U;
}
uint8_t GameAuthority_CanPrepareRace(const GameAuthorityState *s)
{
    uint8_t i; uint64_t maximum=0U,other=0U; uint32_t total=GameAuthority_TotalBet(s);
    if(s->state!=GAME_STATE_BETTING || s->fault_code || !total || !GameSettings_Validate(&s->settings) ||
       s->eleven.scheme_id!=WinnerControl_ConfigId(&s->settings) || s->account.bet_total>UINT64_MAX-total ||
       s->account.rounds==UINT64_MAX || s->account.jackpot_count==UINT64_MAX) return 0U;
    for(i=0;i<11U;i++) if(s->eleven.counts[i]==UINT32_MAX) return 0U;
    for(i=0;i<6U;i++) {
        uint64_t amount=(uint64_t)s->bets[i]*s->odds[i];
        if(s->statistics.bets[i]>UINT64_MAX-s->bets[i] || s->statistics.wins[i]==UINT32_MAX ||
           s->statistics.awards[i]>UINT64_MAX-amount) return 0U;
        if(i && amount>other) other=amount;
    }
    maximum=(uint64_t)s->bets[0]*(s->odds[0]+16U)+other;
    return maximum<=INT32_MAX && s->balance_points<=INT32_MAX-maximum &&
        s->account.commitment<=INT64_MAX-maximum && s->eleven.double_paid<=UINT64_MAX-maximum && s->statistics.jackpot_paid_points<=UINT64_MAX-(uint64_t)s->bets[0]*16U;
}
static uint8_t PrepareRaceWithBets(GameAuthorityState *s,uint32_t now)
{
    GameAuthority_AccountSync(s);
    if(!GameAuthority_CanPrepareRace(s)) return 0;
    GameAuthority_UpdateOdds(s);
    memcpy(s->locked_bets,s->bets,sizeof(s->bets)); memcpy(s->locked_odds,s->odds,sizeof(s->odds));
    s->bonus_display=0U;
    if(!WinnerControl_LockBonus(s,s->locked_bets[0])) return 0U;
    WinnerControl_Commit(s);
    if(!s->plan.valid) return 0U;
    { uint8_t i; for(i=0;i<6U;i++) s->repeat_bets[i]=(uint16_t)s->bets[i]; }
    s->winner_id=s->plan.winner; s->committed_award=s->plan.award;
    s->reward.partner_id=s->reward.planned_partner_id;
    if(++s->round_id==0) s->round_id=1;
    s->win_points=s->win_total_points=s->win_remaining_points=0;
    s->race_result_credited=0; s->state=GAME_STATE_WAIT_RACE_OVER;
    s->race_seq=GameAuthority_NextSequence(s);
    s->race_deadline_tick=now+s->settings.race_duration_ms+5000+(s->reward.partner_id?15024U:0U);
    return 1;
}
uint8_t GameAuthority_PrepareRace(GameAuthorityState *s,uint32_t now)
{
    GameAuthorityState next;
    uint64_t total=0U;
    uint8_t i;
    if(GameAuthority_TotalBet(s)) return PrepareRaceWithBets(s,now);
    if(s->state!=GAME_STATE_BETTING || s->fault_code) return 0U;
    /* Keep repeat stakes and the new draw in the same storage transaction. */
    next=*s;
    for(i=0U;i<6U;i++) {
        uint32_t limit=i==0U?s->settings.lion_max_bet:s->settings.other_max_bet;
        if(s->repeat_bets[i]>limit) return 0U;
        next.bets[i]=s->repeat_bets[i]; total+=next.bets[i];
    }
    if(!total || total>s->balance_points || total>s->settings.max_round_bet) return 0U;
    next.balance_points-=(uint32_t)total;
    if(!PrepareRaceWithBets(&next,now)) return 0U;
    *s=next;
    return 1U;
}
uint8_t GameAuthority_RepeatBet(GameAuthorityState *s)
{
    uint64_t total=0U; uint8_t i; GameAuthorityState next=*s;
    if(s->state!=GAME_STATE_BETTING || s->fault_code || GameAuthority_TotalBet(s)) return 0U;
    for(i=0;i<6U;i++) {
        if(s->repeat_bets[i]>(i?s->settings.other_max_bet:s->settings.lion_max_bet)) return 0U;
        next.bets[i]=s->repeat_bets[i]; total+=next.bets[i];
    }
    if(!total || total>s->balance_points || total>s->settings.max_round_bet) return 0U;
    next.balance_points-=(uint32_t)total;
    if(!GameAuthority_CanPrepareRace(&next)) return 0U;
    *s=next; return 1U;
}
uint8_t GameAuthority_PrepareLinked(GameAuthorityState *s,uint8_t outcome,uint32_t now)
{
    GameAuthority_AccountSync(s);
    if(outcome>=11U || (s->state!=GAME_STATE_BETTING && s->state!=GAME_STATE_IDLE) || s->fault_code) return 0U;
    if(GameAuthority_TotalBet(s) && !GameAuthority_CanPrepareRace(s)) return 0U;
    GameAuthority_UpdateOdds(s);
    memcpy(s->locked_bets,s->bets,sizeof(s->bets)); memcpy(s->locked_odds,s->odds,sizeof(s->odds));
    WinnerControl_CommitOutcome(s,outcome);
    if(!s->plan.valid) return 0U;
    if(GameAuthority_TotalBet(s)) { uint8_t i; for(i=0;i<6U;i++) s->repeat_bets[i]=(uint16_t)s->bets[i]; }
    s->winner_id=s->plan.winner; s->committed_award=s->plan.award;
    s->reward.partner_id=s->reward.planned_partner_id;
    if(++s->round_id==0U) s->round_id=1U;
    s->win_points=s->win_total_points=s->win_remaining_points=0U;
    s->race_result_credited=0U; s->state=GAME_STATE_RACE_PREPARE;
    s->collect_fast_done=0U;
    s->race_seq=GameAuthority_NextSequence(s); s->race_deadline_tick=now+s->settings.race_duration_ms+77000U;
    return 1U;
}
static uint8_t CreditResult(GameAuthorityState *s,uint32_t now)
{
    if(s->state!=GAME_STATE_WAIT_RACE_OVER || s->race_result_credited) return 0;
    s->win_points=s->win_total_points=s->win_remaining_points=s->committed_award;
    s->race_result_credited=1; s->state=GAME_STATE_WAIT_RESULT_OVER;
    s->result_seq=GameAuthority_NextSequence(s);
    s->result_deadline_tick=now+22000U+(s->bonus_active?12000U:0U); return 1;
}
uint8_t GameAuthority_HandleRaceOver(GameAuthorityState *s,uint32_t seq,uint32_t round,uint32_t now)
{ return seq==s->race_seq && round==s->round_id?CreditResult(s,now):0; }
uint8_t GameAuthority_HandleRaceTimeout(GameAuthorityState *s,uint32_t now)
{ return (int32_t)(now-s->race_deadline_tick)>=0?CreditResult(s,now):0; }
static uint8_t ResetRound(GameAuthorityState *s)
{
    if(!WinnerControl_NewRound(s)) return 0U;
    s->last_win_points=s->win_points;
    /* Locked stakes are also the last completed round's repeat-bet template. */
    memset(s->bets,0,sizeof(s->bets));
    s->selected_id=1; s->winner_id=0; s->reward.partner_id=0;
    s->eleven.outcome=255U; s->eleven.mask=0U; s->eleven.legacy_pending=0U;
    s->reward.planned_jackpot=0; s->bonus_active=0U;
    s->win_points=0; s->committed_award=0;
    s->race_seq=s->result_seq=s->race_deadline_tick=s->result_deadline_tick=0;
    s->race_result_credited=0;
    s->state=s->balance_points?GAME_STATE_BETTING:GAME_STATE_IDLE;
    GameAuthority_UpdateOdds(s); return 1;
}
uint8_t GameAuthority_PlaceAnimalBet(GameAuthorityState *s,uint8_t animal)
{
    uint8_t previous=s->selected_id;
    if(animal<1U || animal>6U) return 0U;
    s->selected_id=animal;
    if(GameAuthority_PlaceBet(s)) return 1U;
    s->selected_id=previous; return 0U;
}
static uint8_t ResultDone(GameAuthorityState *s)
{
    if(s->state!=GAME_STATE_WAIT_RESULT_OVER) return 0;
    if(!s->settings.machine_mode || s->win_remaining_points || s->bonus_active || s->link.phase>=4U) { s->state=GAME_STATE_WIN_WAIT_START; return 1; }
    return ResetRound(s);
}
uint8_t GameAuthority_HandleResultOver(GameAuthorityState *s,uint32_t seq,uint32_t round)
{ return seq==s->result_seq && round==s->round_id?ResultDone(s):0; }
uint8_t GameAuthority_HandleResultTimeout(GameAuthorityState *s,uint32_t now)
{
    if((int32_t)(now-s->result_deadline_tick)<0 || !ResultDone(s)) return 0;
    if(s->bonus_active || (!s->settings.machine_mode && !s->win_remaining_points)) s->result_deadline_tick=now+3000U;
    return 1;
}
uint8_t GameAuthority_StartWinCollect(GameAuthorityState *s,uint32_t now)
{
    if(s->state!=GAME_STATE_WIN_WAIT_START || !s->win_remaining_points) return 0;
    s->state=GAME_STATE_WIN_COLLECTING; s->collect_seq=GameAuthority_NextSequence(s);
    s->collect_next_tick=now+1000; s->collect_deadline_tick=now+(s->win_remaining_points/10+1)*1000;
    s->collect_last_delta=0; s->collect_fast_done=0; return 1;
}
uint8_t GameAuthority_PollWinCollect(GameAuthorityState *s,uint32_t now)
{
    uint32_t n,delta;
    if(!s->settings.machine_mode && (s->bonus_active || !s->win_total_points) && s->state==GAME_STATE_WIN_WAIT_START &&
       !s->win_remaining_points && (int32_t)(now-s->result_deadline_tick)>=0) return ResetRound(s);
    if(s->state!=GAME_STATE_WIN_COLLECTING || !s->win_remaining_points || (int32_t)(now-s->collect_next_tick)<0) return 0;
    n=(now-s->collect_next_tick)/1000+1; delta=n*10;
    if(delta>s->win_remaining_points) delta=s->win_remaining_points;
    s->win_remaining_points-=delta; s->balance_points+=delta; s->collect_last_delta=delta;
    s->collect_seq=GameAuthority_NextSequence(s); s->collect_next_tick+=n*1000;
    if(!s->win_remaining_points) {
        if(s->settings.machine_mode && s->link.phase>=4U) { s->state=GAME_STATE_WIN_WAIT_START; s->collect_fast_done=1U; }
        else if(s->bonus_active) { s->state=GAME_STATE_WIN_WAIT_START; s->collect_fast_done=1U; }
        else ResetRound(s);
    }
    return 1;
}
uint8_t GameAuthority_FastFinishWinCollect(GameAuthorityState *s)
{
    if(s->state!=GAME_STATE_WIN_COLLECTING || !s->win_remaining_points) return 0;
    if(s->settings.machine_mode && s->link.phase>=4U) return GameAuthority_SettleLinked(s);
    s->collect_last_delta=s->win_remaining_points; s->balance_points+=s->win_remaining_points;
    s->win_remaining_points=0; s->collect_fast_done=1; s->collect_seq=GameAuthority_NextSequence(s);
    if(s->bonus_active) { s->state=GAME_STATE_WIN_WAIT_START; return 1U; }
    return ResetRound(s);
}
uint8_t GameAuthority_SettleLinked(GameAuthorityState *s)
{
    if((s->state!=GAME_STATE_WIN_WAIT_START && s->state!=GAME_STATE_WIN_COLLECTING) || s->collect_fast_done) return 0U;
    s->collect_last_delta=s->win_remaining_points;
    s->balance_points+=s->win_remaining_points; s->win_remaining_points=0U;
    s->collect_fast_done=1U; s->collect_seq=GameAuthority_NextSequence(s);
    s->state=GAME_STATE_WIN_WAIT_START;
    return 1U; /* Hold at finish until the coordinator opens the next round. */
}
uint32_t GameAuthority_RepeatTotal(const GameAuthorityState *s)
{ uint8_t i; uint32_t total=0; for(i=0;i<6U;i++) total+=s->repeat_bets[i]; return total; }
uint8_t GameAuthority_CollectLinked(GameAuthorityState *s,uint32_t now)
{
    if(!s->settings.machine_mode || (s->link.phase!=4U && s->link.phase!=5U) || !s->win_remaining_points ||
       (s->state!=GAME_STATE_WIN_WAIT_START && s->state!=GAME_STATE_WIN_COLLECTING)) return 0U;
    if(s->state==GAME_STATE_WIN_WAIT_START) return GameAuthority_StartWinCollect(s,now);
    return GameAuthority_SettleLinked(s);
}
uint8_t GameAuthority_OpenLinked(GameAuthorityState *s)
{ return s->state==GAME_STATE_WIN_WAIT_START && s->collect_fast_done?ResetRound(s):0U; }
uint8_t GameAuthority_ReturnNoWin(GameAuthorityState *s)
{
    return !s->settings.machine_mode && s->state==GAME_STATE_WIN_WAIT_START &&
        !s->win_total_points && !s->win_remaining_points?ResetRound(s):0U;
}
uint8_t GameAuthority_ToggleSetting(GameAuthorityState *s)
{
    if(((s->state==GAME_STATE_IDLE || s->state==GAME_STATE_BETTING) && !GameAuthority_TotalBet(s)) ||
       s->state==GAME_STATE_WAIT_RESULT_OVER || s->state==GAME_STATE_WIN_WAIT_START || s->state==GAME_STATE_WIN_COLLECTING) {
        s->setting_resume_state=(uint8_t)s->state;
        s->setting_index=0; s->state=GAME_STATE_SETTING; return 1;
    }
    if(s->state==GAME_STATE_SETTING) {
        s->state=(GameState)s->setting_resume_state;
        if(s->state==GAME_STATE_IDLE && s->balance_points) s->state=GAME_STATE_BETTING;
        GameAuthority_UpdateOdds(s); return 1;
    }
    return 0;
}
uint8_t GameAuthority_SettingPrevious(GameAuthorityState *s)
{ if(s->state!=GAME_STATE_SETTING) return 0; s->setting_index=(s->setting_index+GAME_AUTHORITY_SETTINGS_COUNT-1)%GAME_AUTHORITY_SETTINGS_COUNT; return 1; }
uint8_t GameAuthority_SettingNext(GameAuthorityState *s)
{ if(s->state!=GAME_STATE_SETTING) return 0; s->setting_index=(s->setting_index+1)%GAME_AUTHORITY_SETTINGS_COUNT; return 1; }
uint8_t GameAuthority_StartPayout(GameAuthorityState *s)
{
    uint32_t unit=s->settings.coin_credit_points;
    if(s->fault_code==2U || s->fault_code==3U) return GameAuthority_RetryPayout(s);
    if((s->state!=GAME_STATE_IDLE && s->state!=GAME_STATE_BETTING) || GameAuthority_TotalBet(s) ||
        s->fault_code || !unit || s->balance_points<unit || s->settings.payout_input==255 || s->settings.payout_output==255) return 0;
    s->pending_payout_coins=s->balance_points/unit; s->balance_points%=unit;
    s->payout_target=s->pending_payout_coins; s->payout_done=0; s->payout_unit_locked=unit;
    s->state=GAME_STATE_PAYOUT; return 1;
}
uint32_t GameAuthority_DisplayCredit(const GameAuthorityState *s)
{
    uint64_t credit=s->balance_points+(uint64_t)s->pending_payout_coins*s->payout_unit_locked;
    return credit>INT32_MAX?INT32_MAX:(uint32_t)credit;
}
uint8_t GameAuthority_ConfirmPayout(GameAuthorityState *s,uint32_t n)
{
    if(s->state!=GAME_STATE_PAYOUT || !n || n>s->pending_payout_coins) return 0;
    if(s->account.payout_count>UINT64_MAX-n ||
       s->account.payout_value>UINT64_MAX-(uint64_t)n*s->payout_unit_locked) return 0;
    s->pending_payout_coins-=n; s->payout_done+=n;
    s->account.payout_count+=n; s->account.payout_value+=(uint64_t)n*s->payout_unit_locked;
    if(s->fault_code==2U || s->fault_code==3U) s->fault_code=0U;
    s->plan_dirty|=PLAN_DIRTY_PAYOUT;
    if(!s->pending_payout_coins) GameAuthority_FinishPayout(s);
    return 1;
}
uint8_t GameAuthority_PayoutTimeout(GameAuthorityState *s,uint32_t now,uint32_t last_pulse)
{
    if(s->state!=GAME_STATE_PAYOUT || !s->pending_payout_coins || s->fault_code || now-last_pulse<5000U) return 0U;
    s->fault_code=2U; return 1U;
}
uint8_t GameAuthority_FinishPayout(GameAuthorityState *s)
{
    if(s->state!=GAME_STATE_PAYOUT || s->pending_payout_coins) return 0;
    if(s->fault_code==2U || s->fault_code==3U) s->fault_code=0U;
    s->state=s->balance_points?GAME_STATE_BETTING:GAME_STATE_IDLE; return 1;
}
uint8_t GameAuthority_RetryPayout(GameAuthorityState *s)
{
    if((s->fault_code!=2U && s->fault_code!=3U) || GameAuthority_TotalBet(s) || s->win_remaining_points) return 0U;
    if(s->pending_payout_coins) {
        if(s->state!=GAME_STATE_PAYOUT || !s->payout_unit_locked || s->payout_done>s->payout_target ||
           s->pending_payout_coins!=s->payout_target-s->payout_done ||
           s->settings.payout_input>=20U || s->settings.payout_output>=16U) return 0U;
    } else {
        if(s->state!=GAME_STATE_PAYOUT && s->state!=GAME_STATE_IDLE && s->state!=GAME_STATE_BETTING) return 0U;
        if(s->state==GAME_STATE_PAYOUT) s->state=s->balance_points?GAME_STATE_BETTING:GAME_STATE_IDLE;
    }
    s->fault_code=0U; return 1U;
}
uint8_t GameAuthority_ClearPayoutFaultForUpgrade(GameAuthorityState *s)
{
    uint64_t restored;
    if(s->fault_code!=2U && s->fault_code!=3U) return 1U;
    if(s->pending_payout_coins && (!s->payout_unit_locked || s->payout_done>s->payout_target ||
       s->pending_payout_coins!=s->payout_target-s->payout_done)) return 0U;
    restored=(uint64_t)s->balance_points+(uint64_t)s->pending_payout_coins*s->payout_unit_locked;
    if(restored>INT32_MAX) return 0U;
    s->balance_points=(uint32_t)restored;
    s->pending_payout_coins=s->payout_target=s->payout_done=s->payout_unit_locked=0U;
    s->fault_code=0U;
    if(s->state==GAME_STATE_PAYOUT || s->state==GAME_STATE_FAULT)
        s->state=s->balance_points?GAME_STATE_BETTING:GAME_STATE_IDLE;
    if(s->state==GAME_STATE_SETTING && s->setting_resume_state==GAME_STATE_PAYOUT)
        s->setting_resume_state=s->balance_points?GAME_STATE_BETTING:GAME_STATE_IDLE;
    return 1U;
}
uint8_t GameAuthority_ServiceReset(GameAuthorityState *s)
{
    if(s->fault_code==2 || s->fault_code==3) { s->fault_code=0; return 1; }
    return 0;
}
uint32_t GameAuthority_NextSequence(GameAuthorityState *s) { if(++s->seq==0) s->seq=1; return s->seq; }
const char *GameAuthority_StateName(GameState s)
{
    static const char *names[]={"IDLE","BETTING","RACE_PREPARE","WAIT_RACE_OVER","RESULT","WAIT_RESULT_OVER","WIN_WAIT_START","WIN_COLLECTING","SETTING","PAYOUT","FAULT"};
    return s<=GAME_STATE_FAULT?names[s]:"FAULT";
}
void GameAuthority_RestoreTimers(GameAuthorityState *s,uint32_t now)
{
    /* Repair completed payouts saved by versions that left the timeout latched. */
    if((s->fault_code==2U || s->fault_code==3U) && !s->pending_payout_coins && s->payout_target && s->payout_done==s->payout_target)
        (void)GameAuthority_RetryPayout(s);
    if(s->state==GAME_STATE_SETTING) (void)GameAuthority_ToggleSetting(s);
    s->race_deadline_tick=now+s->settings.race_duration_ms+5000+(s->reward.partner_id?15024U:0U);
    if(s->state==GAME_STATE_RACE_PREPARE) s->race_deadline_tick+=60000U;
    s->result_deadline_tick=now+22000U+(s->bonus_active?12000U:0U);
    if((s->bonus_active || (!s->settings.machine_mode && !s->win_total_points)) &&
       (s->state==GAME_STATE_WIN_WAIT_START || s->state==GAME_STATE_WIN_COLLECTING))
        s->result_deadline_tick=now+3000U;
    s->collect_next_tick=now+1000;
    s->collect_deadline_tick=now+(s->win_remaining_points/10+1)*1000;
    s->plan_dirty=127;
}
