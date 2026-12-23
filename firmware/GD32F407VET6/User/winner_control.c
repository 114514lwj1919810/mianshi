#include "game_authority.h"
#include <string.h>
#include <limits.h>
#ifndef ELEVEN_HOST_TEST
#include "gd32f4xx.h"
#include "gd32f4xx_rcu.h"
#include "gd32f4xx_trng.h"
#endif

/* Candidate tables: calibrated for equal stakes, not for arbitrary strategies. */
static const uint32_t legacy_weights[9][11]={
    {13057U,13057U,97868U,146316U,347447U,347447U,1653U,6195U,7410U,9775U,9775U},
    {13475U,13475U,98295U,146458U,346017U,346017U,1777U,6481U,7725U,10140U,10140U},
    {13890U,13890U,98703U,146581U,344606U,344606U,1905U,6769U,8042U,10504U,10504U},
    {14303U,14303U,99088U,146685U,343215U,343215U,2038U,7059U,8360U,10867U,10867U},
    {14713U,14713U,99452U,146773U,341841U,341841U,2175U,7351U,8679U,11231U,11231U},
    {15120U,15120U,99797U,146845U,340485U,340485U,2317U,7645U,9000U,11593U,11593U},
    {15525U,15525U,100124U,146903U,339144U,339144U,2463U,7941U,9321U,11955U,11955U},
    {15927U,15927U,100437U,146946U,337818U,337818U,2613U,8239U,9643U,12316U,12316U},
    {16326U,16326U,100730U,146976U,336508U,336508U,2768U,8538U,9966U,12677U,12677U}
};
static const uint32_t previous_weights[9][11]={
    {0U,13230U,99163U,148252U,352044U,352043U,1675U,6277U,7508U,9904U,9904U},
    {0U,13659U,99638U,148458U,350743U,350743U,1801U,6570U,7831U,10279U,10278U},
    {0U,14086U,100093U,148646U,349460U,349460U,1932U,6864U,8155U,10652U,10652U},
    {0U,14511U,100526U,148813U,348195U,348195U,2068U,7161U,8481U,11025U,11025U},
    {0U,14933U,100937U,148965U,346946U,346945U,2207U,7461U,8808U,11399U,11399U},
    {0U,15352U,101329U,149100U,345712U,345712U,2353U,7762U,9138U,11771U,11771U},
    {0U,15770U,101703U,149220U,344492U,344492U,2502U,8066U,9468U,12144U,12143U},
    {0U,16185U,102063U,149324U,343286U,343286U,2655U,8372U,9799U,12515U,12515U},
    {0U,16597U,102402U,149415U,342093U,342093U,2814U,8680U,10132U,12887U,12887U}
};
static const uint32_t odds[6]={24,24,8,6,3,3};
#include "odds_tables.inc"
#include "progressive.inc"
#include "progressive_v7.inc"
uint32_t WinnerControl_ConfigId(const GameSettings *s)
{
    uint8_t p,d,i;
    for(d=0U;d<5U;d++) if(s->target_rtp_bp==model_rates[d]) break;
    for(p=0U;p<6U;p++) {
        for(i=0U;i<6U;i++) if(s->base_odds[i]!=model_odds[p][i]) break;
        if(i==6U) break;
    }
    return d<5U && p<6U?100U+d*6U+p:0U;
}
uint32_t WinnerControl_TableOdds(uint32_t id,uint8_t animal)
{ return animal<6U?(id>=100U && id<130U?model_odds[(id-100U)%6U][animal]:odds[animal]):0U; }
/* V3: six first-stage entrances; lion then selects one of five equal partners. */
static const uint32_t first_weights[6]={10000U,30000U,100000U,150000U,350000U,360000U};
static const uint32_t result_weights[11]={0U,30000U,100000U,150000U,350000U,360000U,2000U,2000U,2000U,2000U,2000U};
static WinnerRandomSource random_source;
uint8_t WinnerControl_OutcomeMask(uint8_t outcome)
{ return outcome<6U?(uint8_t)(1U<<outcome):outcome<11U?(uint8_t)(1U|(1U<<(outcome-5U))):0U; }
uint32_t WinnerControl_Weight(uint32_t id,uint8_t outcome)
{ return outcome<11U?(id>=100U && id<130U?progressive_v7[id-100U][outcome]:id>=90U && id<=98U?result_weights[outcome]:0U):0U; }
static uint32_t CrcWord(uint32_t crc,uint32_t word)
{
    uint8_t i,b;
    for(i=0;i<4U;i++) { crc^=word&255U; word>>=8;
        for(b=0;b<8U;b++) crc=(crc>>1)^((crc&1U)?0xedb88320U:0U); }
    return crc;
}
static uint32_t TableCrc(uint32_t id,uint32_t version)
{
    uint32_t crc=0xffffffffU; uint8_t i;
    if(version>=4U && version<=7U) {
        if(id<100U || id>=130U) return 0U;
        crc=CrcWord(crc,id); crc=CrcWord(crc,version);
        for(i=0;i<6U;i++) crc=CrcWord(crc,WinnerControl_TableOdds(id,i));
        for(i=0;i<11U;i++) crc=CrcWord(crc,version==7U?progressive_v7[id-100U][i]:version>=5U?progressive[id-100U][i]:model_weights[id-100U][i]);
        return CrcWord(crc,1000000U)^0xffffffffU;
    }
    if(id<90U || id>98U || version<1U || version>3U) return 0U;
    crc=CrcWord(crc,id); crc=CrcWord(crc,version);
    for(i=0;i<6U;i++) crc=CrcWord(crc,odds[i]);
    for(i=0;i<11U;i++) crc=CrcWord(crc,version==1U?legacy_weights[id-90U][i]:version==2U?previous_weights[id-90U][i]:result_weights[i]);
    return CrcWord(crc,1000000U)^0xffffffffU;
}
uint32_t WinnerControl_TableCrc(uint32_t id) { return TableCrc(id,id>=100U?7U:3U); }
void WinnerControl_SetRandomSource(WinnerRandomSource source) { random_source=source; }
static uint8_t RandomWord(uint32_t *value)
{
    if(random_source) return random_source(value);
#ifndef ELEVEN_HOST_TEST
    { static uint8_t initialized; uint32_t timeout=200000U;
      if(!initialized) { rcu_periph_clock_enable(RCU_TRNG); TRNG_CTL=TRNG_CTL_TRNGEN; initialized=1U; }
      while(timeout--) {
          uint32_t status=TRNG_STAT;
          if(status&(TRNG_STAT_CECS|TRNG_STAT_SECS)) { TRNG_CTL=0U; initialized=0U; return 0U; }
          if(status&TRNG_STAT_DRDY) { *value=TRNG_DATA; return 1U; }
      }
    }
#endif
    return 0U; /* No fixed-seed fallback on hardware failure. */
}
uint8_t WinnerControl_Draw(uint32_t total,uint32_t *draw)
{
    uint32_t value,threshold,attempt;
    if(!total || !draw) return 0U;
    threshold=(uint32_t)(0U-total)%total;
    for(attempt=0;attempt<128U;attempt++) {
        if(!RandomWord(&value)) return 0U;
        if(value>=threshold) { *draw=value%total; return 1U; }
    }
    return 0U;
}
uint8_t WinnerControl_ApplyScheme(GameAuthorityState *s,uint32_t id)
{
    uint32_t config;
    (void)id;
    if(!s || GameAuthority_TotalBet(s) ||
        s->win_remaining_points || s->pending_payout_coins ||
        (s->state!=GAME_STATE_IDLE && s->state!=GAME_STATE_BETTING && s->state!=GAME_STATE_SETTING)) return 0U;
    if(s->settings.multiplier_mode && !GameSettings_ApplyPreset(&s->settings,(uint8_t)s->settings.multiplier_mode)) return 0U;
    config=WinnerControl_ConfigId(&s->settings); if(!config) return 0U;
    s->eleven.scheme_id=config; s->eleven.scheme_version=7U;
    memcpy(s->odds,s->settings.base_odds,sizeof(s->odds));
    return 1U;
}
uint8_t WinnerControl_NewRound(GameAuthorityState *s)
{
    uint32_t draw,mode=s->settings.multiplier_mode;
    /* A follower receives the host's persisted profile before opening bets. */
    if(!mode && (!s->settings.machine_mode || s->settings.branch_number==1U)) {
        if(!WinnerControl_Draw(6U,&draw)) return 0U;
        if(!GameSettings_ApplyPreset(&s->settings,(uint8_t)(draw+1U))) return 0U;
        s->settings.multiplier_mode=0U;
    }
    return WinnerControl_ConfigId(&s->settings)!=0U;
}
uint8_t WinnerControl_Migrate(GameAuthorityState *s)
{
    uint32_t limit,i; uint8_t active;
    if(!s || s->control.accounting_version==7U) return 0U;
    /* Preserve already committed legacy rounds with their original award/odds. */
    active=s->state>=GAME_STATE_WAIT_RACE_OVER && s->state<=GAME_STATE_WIN_COLLECTING;
    memset(&s->eleven,0,sizeof(s->eleven));
    s->eleven.scheme_id=95U; s->eleven.scheme_version=3U;
    s->eleven.outcome=255U;
    if(active && s->winner_id) {
        s->eleven.legacy_pending=1U;
        s->eleven.mask=(uint8_t)(1U<<(s->winner_id-1U));
        if(s->reward.partner_id) s->eleven.mask|=(uint8_t)(1U<<(s->reward.partner_id-1U));
    }
    s->settings.target_rtp_bp=9500U;
    memcpy(s->settings.base_odds,odds,sizeof(odds)); s->settings.multiplier_mode=4U;
    limit=1000U;
    for(i=0;i<6U;i++) if(s->bets[i]>limit) limit=s->bets[i];
    /* The door cap is in points, independent of the coin conversion. */
    s->settings.lion_max_bet=s->settings.other_max_bet=limit;
    if(s->settings.max_round_bet<limit*6U) s->settings.max_round_bet=limit*6U;
    s->control.accounting_version=7U;
    return 1U;
}
void WinnerControl_Begin(GameAuthorityState *s) { (void)WinnerControl_Migrate(s); }
void GameAuthority_UpdateOdds(GameAuthorityState *s)
{
    if(!s) return;
    WinnerControl_Begin(s);
    if(s->state==GAME_STATE_IDLE || s->state==GAME_STATE_BETTING || s->state==GAME_STATE_SETTING) {
        s->eleven.scheme_id=WinnerControl_ConfigId(&s->settings); s->eleven.scheme_version=7U;
        memcpy(s->odds,s->settings.base_odds,sizeof(s->odds));
    }
}
void WinnerControl_Evaluate(GameAuthorityState *s)
{
    /* Never draw while editing a stake or refreshing a screen. */
    if(s) { memset(&s->plan,0,sizeof(s->plan)); s->plan_dirty=0U; }
}
void WinnerControl_Commit(GameAuthorityState *s)
{
    uint8_t outcome;
    s->plan.valid=0U;
    if(WinnerControl_PickRound(s,&outcome)) WinnerControl_CommitOutcome(s,outcome);
}
uint8_t WinnerControl_LockBonus(GameAuthorityState *s,uint32_t total_lion)
{
    uint32_t draw;
    if(total_lion>80000U || !WinnerControl_Draw(5U,&draw)) return 0U;
    s->bonus_display=((total_lion*16U+(draw+1U)*100U+99U)/100U)*100U;
    return 1U;
}
/* TEMPORARY bench-test override; never persisted or applied to the tables. */
static uint8_t test_jackpot_once;
void WinnerControl_TestJackpot(uint8_t enabled) { test_jackpot_once=RACE_TEMP_JACKPOT_TEST && enabled; }
uint32_t WinnerControl_ComboPpm(uint8_t misses)
{ return misses>=64U?180000U:5000U+4000U*(misses>20U?misses-20U:0U); }
void WinnerControl_AdvanceCombo(GameAuthorityState *s,uint8_t outcome)
{
    uint8_t *wait=&s->combo_wait[!!s->settings.machine_mode];
    if(outcome>=6U) *wait=0U;
    else if(*wait<64U) ++*wait;
}

#include "profit_adjust.inc"
static uint8_t Pick(uint32_t scheme,uint8_t misses,uint8_t *result,const GameSettings *settings,
                    const uint32_t bets[6],uint64_t history,uint64_t paid)
{
    uint32_t draw,cumulative=0U; uint8_t outcome;
    if(!result || !((scheme>=90U && scheme<=98U) || (scheme>=100U && scheme<130U))) return 0U;
    if(test_jackpot_once) { test_jackpot_once=0U; *result=6U; return 1U; }
    if(!WinnerControl_Draw(1000000U,&draw)) return 0U;
    if(scheme>=100U) {
        const uint32_t *w=progressive_v7[scheme-100U];
        if(draw<WinnerControl_ComboPpm(misses)) {
            if(!WinnerControl_Draw(5U,&draw)) return 0U;
            *result=(uint8_t)(6U+draw);
            return 1U;
        }
        uint32_t adjusted[6];
        memcpy(adjusted,w,sizeof(adjusted));
        WinnerControl_Adjust(settings,bets,history,paid,WinnerControl_ComboPpm(misses),adjusted);
        if(!WinnerControl_Draw(1000000U-5U*w[6],&draw)) return 0U;
        for(outcome=0U;outcome<6U;outcome++) {
            cumulative+=adjusted[outcome];
            if(draw<cumulative) { *result=outcome; return 1U; }
        }
        return 0U;
    }
    for(outcome=0U;outcome<6U;outcome++) {
        cumulative+=first_weights[outcome];
        if(draw<cumulative) break;
    }
    if(outcome>=6U) return 0U;
    if(outcome==0U) {
        if(!WinnerControl_Draw(5U,&draw)) return 0U;
        outcome=(uint8_t)(6U+draw);
    }
    *result=outcome; return 1U;
}
uint8_t WinnerControl_Pick(uint32_t scheme,uint8_t *result)
{ return Pick(scheme,0U,result,NULL,NULL,0,0); }
uint8_t WinnerControl_PickRound(const GameAuthorityState *s,uint8_t *result)
{ return WinnerControl_PickSnapshot(s,s->bets,s->account.bet_total,s->account.commitment,result); }
uint8_t WinnerControl_PickSnapshot(const GameAuthorityState *s,const uint32_t bets[6],uint64_t history,uint64_t paid,uint8_t *result)
{ return Pick(s->eleven.scheme_id,s->combo_wait[!!s->settings.machine_mode],result,&s->settings,bets,history,paid); }
void WinnerControl_CommitOutcome(GameAuthorityState *s,uint8_t outcome)
{
    uint32_t total,bonus=0U,draw; uint64_t award=0U; uint8_t i,mask;
    s->plan.valid=0U;
    if(outcome>=11U) return;
    mask=WinnerControl_OutcomeMask(outcome);
    for(i=0;i<6U;i++) if(mask&(1U<<i)) award+=(uint64_t)s->locked_bets[i]*s->locked_odds[i];
    total=GameAuthority_TotalBet(s);
    if(!s->bonus_display) {
        if(s->settings.machine_mode || !WinnerControl_LockBonus(s,s->locked_bets[0])) return;
    }
    if(s->bonus_display%100U || s->bonus_display>1280500U || s->bonus_display<=s->locked_bets[0]*16U) return;
    s->bonus_formula_version=3U; s->bonus_multiplier=0U;
    if(outcome>=6U && s->locked_bets[0]) {
        if(s->settings.machine_mode && s->retry_valid && s->retry_multiplier<=16U) draw=s->retry_multiplier;
        else if(!WinnerControl_Draw(17U,&draw)) return;
        s->bonus_multiplier=(uint8_t)draw; bonus=s->locked_bets[0]*draw; award+=bonus;
    }
    if(s->statistics.jackpot_paid_points>UINT64_MAX-bonus || (bonus && s->statistics.bonus_hits==UINT32_MAX)) return;
    if(award>INT32_MAX || s->balance_points>INT32_MAX-award ||
       s->account.commitment>INT64_MAX-award || s->account.bet_total>UINT64_MAX-total ||
       s->account.rounds==UINT64_MAX || s->eleven.counts[outcome]==UINT32_MAX ||
       (outcome>=6U && (s->account.jackpot_count==UINT64_MAX || s->eleven.double_paid>UINT64_MAX-award))) return;
    for(i=0;i<6U;i++) if(s->statistics.bets[i]>UINT64_MAX-s->locked_bets[i] ||
        ((mask&(1U<<i)) && (s->statistics.wins[i]==UINT32_MAX ||
         s->statistics.awards[i]>UINT64_MAX-(uint64_t)s->locked_bets[i]*s->locked_odds[i]))) return;
    s->eleven.outcome=outcome; s->eleven.mask=mask; s->eleven.legacy_pending=0U;
    s->eleven.locked_id=s->eleven.scheme_id; s->eleven.locked_version=s->eleven.scheme_version;
    /* Combination presentation is independent of whether this player bet on lion. */
    s->bonus_active=(uint8_t)(outcome>=6U);
    if(s->bonus_active) s->bonus_points=bonus;
    s->statistics.jackpot_paid_points+=bonus;
    if(bonus) s->statistics.bonus_hits++;
    s->eleven.table_crc=TableCrc(s->eleven.locked_id,s->eleven.locked_version);
    if(s->eleven.locked_version==7U) WinnerControl_AdvanceCombo(s,outcome);
    s->eleven.counts[outcome]++;
    s->plan.award=(uint32_t)award; s->plan.winner=outcome<6U?outcome+1U:1U; s->plan.valid=1U;
    s->reward.planned_partner_id=outcome>=6U?outcome-4U:0U;
    s->reward.planned_jackpot=outcome>=6U; s->reward.planned_small=0U;
    s->account.bet_total+=total; s->account.commitment+=award; s->account.rounds++;
    if(outcome>=6U) { s->account.jackpot_count++; s->eleven.double_paid+=award; }
    for(i=0;i<6U;i++) { s->statistics.bets[i]+=s->locked_bets[i];
        if(mask&(1U<<i)) { s->statistics.wins[i]++; s->statistics.awards[i]+=(uint64_t)s->locked_bets[i]*s->locked_odds[i]; } }
}
uint8_t WinnerControl_ValidateJournal(const GameAuthorityState *s)
{
    uint64_t award=0; uint8_t i;
    if(!TableCrc(s->eleven.scheme_id,s->eleven.scheme_version)) return 0U;
    if(s->state<GAME_STATE_RACE_PREPARE || s->state>GAME_STATE_WIN_COLLECTING) return 1U;
    if(s->eleven.legacy_pending) return s->winner_id>=1U && s->winner_id<=6U;
    if(s->eleven.outcome>=11U || s->eleven.mask!=WinnerControl_OutcomeMask(s->eleven.outcome) ||
       s->eleven.table_crc!=TableCrc(s->eleven.locked_id,s->eleven.locked_version)) return 0U;
    for(i=0;i<6U;i++) if(s->eleven.mask&(1U<<i)) award+=(uint64_t)s->locked_bets[i]*s->locked_odds[i];
    if(s->bonus_active) {
        if(s->eleven.outcome<6U) return 0U;
        if(s->bonus_formula_version==3U) {
            if(!s->bonus_display || s->bonus_display%100U || s->bonus_display>1280500U ||
               s->bonus_display<=s->bonus_points || s->bonus_multiplier>16U ||
               (!s->locked_bets[0] && s->bonus_multiplier) ||
               s->bonus_points!=s->locked_bets[0]*s->bonus_multiplier) return 0U;
        } else if(s->bonus_formula_version==2U) {
            if(!s->bonus_display || s->bonus_display%100U || s->bonus_display>800500U ||
               s->bonus_display<=s->bonus_points || s->bonus_multiplier>10U ||
               (s->locked_bets[0] && !s->bonus_multiplier) ||
               (!s->locked_bets[0] && s->bonus_multiplier) ||
               s->bonus_points!=s->locked_bets[0]*s->bonus_multiplier) return 0U;
        } else if(s->bonus_formula_version || (s->bonus_points &&
            (s->bonus_points<50U || s->bonus_points>1000U || s->bonus_points%10U))) return 0U;
        award+=s->bonus_points;
    }
    return award==s->committed_award && s->win_remaining_points<=s->committed_award;
}

