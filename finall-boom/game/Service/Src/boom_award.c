/* Independent nine-grid award journal. Never changes Joker's EEPROM regions.
 * The selected result is saved before the display or game can consume it.
 * Main-account lottery_count_total is the delivery marker (one per result).
 * Units of all pool arithmetic: 1/10000 nominal reward coin. */
#include "boom_award.h"
#include "account.h"
#include "setting.h"
#include "score.h"
#include "jackpot.h"
#include "eeprom.h"
#include "gtim.h"
#include <string.h>
#include <stddef.h>
#define SCALE 10000ULL
#define MAGIC 0x314D4F42UL
#define BASE 0x4000U
#define SLOT_SIZE 512U
#define SLOTS 16U
typedef struct {
    uint32_t magic, sequence, random, last_use, base_line, base_lottery, base_jp;
    uint64_t stakes, recovery_funded, recovery_paid;
    uint32_t major, major_progress, major_in, major_out;
    uint32_t counts[13], values[13], completed[13];
    uint32_t triggers[2], failures, limited, draws, gifts, coin_value;
    uint16_t config[8];
    BoomAward_Result pending;
    uint8_t phase, recovery, last_source, last_result;
    uint32_t crc;
} Journal;
typedef char JournalFits[(sizeof(Journal) <= SLOT_SIZE) ? 1 : -1];
static Journal s;
static uint8_t next_slot, error;
static const uint16_t defaults[8] = {10,10,6,2,4,140,10,20};
static uint32_t Crc(const Journal *j)
{
    const uint8_t *p=(const uint8_t *)j;
    uint32_t h=2166136261UL; unsigned int i;
    for(i=0;i<offsetof(Journal,crc);i++) h=(h^p[i])*16777619UL;
    return h;
}
static uint8_t Save(void)
{
    Journal verify;
    uint32_t old=s.sequence;
    s.magic=MAGIC; s.sequence++; s.crc=Crc(&s);
    if (!Eeprom_Write((uint16_t)(BASE+next_slot*SLOT_SIZE),(uint8_t *)&s,sizeof(s)) ||
        !Eeprom_Read((uint16_t)(BASE+next_slot*SLOT_SIZE),(uint8_t *)&verify,sizeof(verify)) ||
        memcmp(&verify,&s,sizeof(s))!=0) {
        s.sequence=old; error=1; return 0;
    }
    next_slot=(uint8_t)((next_slot+1U)%SLOTS); error=0; return 1;
}
static uint32_t Random(uint32_t bound)
{
    s.random^=s.random<<13; s.random^=s.random>>17; s.random^=s.random<<5;
    return bound ? s.random%bound : 0;
}
static uint64_t Awards(const Account_Data *a)
{
    return (uint64_t)(a->line_ticket_total-s.base_line)+
        (uint64_t)(a->lottery_payout_total-s.base_lottery)+
        (uint64_t)(Jackpot_GetLocalPayoutTotal()-s.base_jp);
}
static int64_t Gap(const Account_Data *a)
{
    return (int64_t)(s.stakes*Setting_GetValue(SETTING_PARAM_LOTTERY_PAYOUT_PERCENT)/100U)-
        (int64_t)((Awards(a)+s.major+a->game_score)*SCALE);
}
static uint64_t Available(const Account_Data *a)
{
    int64_t gap=Gap(a);
    if(gap>=0) return (uint64_t)gap;
    return s.recovery_funded>s.recovery_paid ? s.recovery_funded-s.recovery_paid : 0;
}
static void Update(const Account_Data *a)
{
    uint32_t delta; uint64_t added,transfer;
    int64_t gap;
    if(a->game_use_total<s.last_use) { error=1; return; }
    delta=a->game_use_total-s.last_use;
    added=(uint64_t)delta*SCALE;
    if(Setting_GetCoinToPoint()>1) added/=Setting_GetCoinToPoint();
    else added*=Setting_GetCoinsPerPoint();
    s.stakes+=added; s.last_use=a->game_use_total;
    gap=Gap(a);
    if(gap<0) {
        uint16_t percent=Setting_GetValue(SETTING_PARAM_LOTTERY_PAYOUT_PERCENT);
        uint16_t drop=Setting_GetValue(SETTING_PARAM_RECOVERY_DROP);
        if(!s.recovery) s.recovery_funded=s.recovery_paid=0;
        s.recovery=1; s.major_progress=0;
        s.recovery_funded+=added*(percent>drop?percent-drop:0)/100U;
    } else {
        s.recovery=0; s.recovery_funded=s.recovery_paid=0;
        /* Only wholly positive-budget stakes earn major-pool contributions. */
        if(added && (uint64_t)gap>=added*Setting_GetValue(SETTING_PARAM_LOTTERY_PAYOUT_PERCENT)/100U) {
            uint64_t progress=(uint64_t)s.major_progress+added;
            transfer=progress/((uint64_t)s.config[6]*SCALE);
            if(transfer>(uint64_t)gap/SCALE) transfer=(uint64_t)gap/SCALE;
            s.major+=(uint32_t)transfer; s.major_in+=(uint32_t)transfer;
            progress-=transfer*s.config[6]*SCALE;
            s.major_progress=(progress>0xFFFFFFFFULL)?0xFFFFFFFFUL:(uint32_t)progress;
        }
    }
}
void BoomAward_Init(void)
{
    Journal j; Account_Data a; uint8_t i,found=0;
    memset(&s,0,sizeof(s)); next_slot=0; error=0;
    for(i=0;i<SLOTS;i++) {
        if(!Eeprom_Read((uint16_t)(BASE+i*SLOT_SIZE),(uint8_t *)&j,sizeof(j))) {error=1;continue;}
        if(j.magic!=MAGIC || j.crc!=Crc(&j) || j.phase>2 || j.pending.result>12) continue;
        if(!found || (int32_t)(j.sequence-s.sequence)>0) {s=j;next_slot=(i+1U)%SLOTS;found=1;}
    }
    if(!found) {
        Account_GetData(&a); s.last_use=a.game_use_total;
        s.base_line=a.line_ticket_total; s.base_lottery=a.lottery_payout_total;
        s.base_jp=Jackpot_GetLocalPayoutTotal(); s.random=Gtim_NowMs()|0x918BA123UL;
        memcpy(s.config,defaults,sizeof(defaults)); Save();
    }
}
uint8_t BoomAward_OnStake(void)
{
    Account_Data a; Journal old=s; Account_GetData(&a); Update(&a);
    if(error || !Save()) {s=old;return 0;} return 1;
}
uint8_t BoomAward_Begin(uint8_t input)
{
    Journal old=s;
    if(s.phase || input>1 || error) return 0;
    s.phase=1; s.triggers[input]++;
    if(!Save()){s=old;return 0;} return 1;
}
uint8_t BoomAward_Select(uint16_t grid,uint16_t score,uint8_t failed)
{
    Account_Data a; Journal old=s;
    uint16_t cost[13],weight[13],total=0,pick,new_score,jp=Jackpot_GetCurrent();
    uint8_t i,result=12,source=0; uint64_t avail;
    if(s.phase!=1 || error) return 0;
    Account_GetData(&a); Update(&a); avail=Available(&a);
    memset(cost,0,sizeof(cost)); memset(weight,0,sizeof(weight));
    /* Major candidates first. Only one unlit character may be awarded. */
    if(!failed && !s.recovery && s.major>=s.config[5] && Random(100)<s.config[7]) {
        for(i=0;i<9;i++) if(!(grid&(1U<<i))) {
            uint16_t mask=(uint16_t)(grid|(1U<<i));
            new_score=(mask==0x1FFU)?100:Score_CalcLineScore(mask);
            cost[i]=(uint16_t)((new_score>score?new_score-score:0)+(mask==0x1FFU?jp:0));
            if(Score_CountLines(mask)>=4 && cost[i] && cost[i]<=s.major) weight[i]=1,total++;
        }
        if(total){pick=(uint16_t)Random(total);for(i=0;i<9;i++)if(weight[i] && pick--==0){result=i;source=2;break;}}
    }
    if(source==0) {
        memset(weight,0,sizeof(weight)); total=0;
        if(!failed) for(i=0;i<9;i++) if(!(grid&(1U<<i))) {
            uint16_t mask=(uint16_t)(grid|(1U<<i));
            new_score=Score_CalcLineScore(mask);
            /* Preparation lamps are allowed. High tiers belong to D pool. */
            if(Score_CountLines(mask)<4) {
                cost[i]=new_score>score?new_score-score:0;
                if((uint64_t)cost[i]*SCALE<=avail) weight[i]=s.config[0];
            }
        }
        /* Distribute gift category weight across available lamps, rather than
         * multiplying its chance by the number of empty grid positions. */
        {uint16_t n=0;for(i=0;i<9;i++)if(weight[i])n++;
         for(i=0;i<9;i++)if(weight[i])weight[i]=(uint16_t)(s.config[0]*252U/n);}
        for(i=9;i<12;i++) {
            cost[i]=(i==9)?3:(i==10)?5:10;
            if((uint64_t)cost[i]*SCALE<=avail) weight[i]=s.config[i-8]*252U;
        }
        weight[12]=s.config[4]*252U;
        for(i=0;i<13;i++)total+=weight[i];
        if(total){pick=(uint16_t)Random(total);for(i=0;i<13;i++){if(pick<weight[i]){result=i;break;}pick-=weight[i];}}
        if(result!=12)source=s.recovery?3:1;
    }
    if(source==2) {s.major-=cost[result];s.major_out+=cost[result];}
    else if(source==3)s.recovery_paid+=(uint64_t)cost[result]*SCALE;
    s.pending.serial=a.lottery_count_total+1U;
    s.pending.result=result; s.pending.source=source;
    s.pending.grid=grid; s.pending.score=score; s.pending.coins=0;
    s.pending.prize_before=a.game_prize;
    if(result<9) {
        s.pending.grid|=(uint16_t)(1U<<result);
        s.pending.score=(s.pending.grid==0x1FFU)?100:Score_CalcLineScore(s.pending.grid);
        s.gifts++;
    } else if(result<12){s.pending.coins=cost[result];s.coin_value+=cost[result];}
    s.counts[result]++;s.values[result]+=cost[result];s.draws++;
    if(failed)s.failures++;
    if(result==12)s.limited++;
    s.last_result=result;s.last_source=source;s.phase=2;
    if(!Save()){s=old;return 0;} return 1;
}
uint8_t BoomAward_GetPending(BoomAward_Result *r){if(s.phase!=2)return 0;*r=s.pending;return 1;}
uint8_t BoomAward_Complete(void){Journal old=s;if(s.phase!=2)return 0;s.completed[s.pending.result]++;s.phase=0;if(!Save()){s=old;return 0;}return 1;}
uint8_t BoomAward_Busy(void){return s.phase!=0;}
uint8_t BoomAward_Error(void){return error;}
uint8_t BoomAward_Reset(void)
{
    Journal old=s; Account_Data a;
    if(s.phase)return 0;
    Account_GetData(&a); memset(&s,0,sizeof(s));s.sequence=old.sequence;s.random=old.random;
    memcpy(s.config,old.config,sizeof(s.config));s.last_use=a.game_use_total;
    s.base_line=a.line_ticket_total;s.base_lottery=a.lottery_payout_total;s.base_jp=Jackpot_GetLocalPayoutTotal();
    if(!Save()){s=old;return 0;}return 1;
}
uint16_t BoomAward_Config(uint8_t i){return i<8?s.config[i]:0;}
uint8_t BoomAward_Defaults(void){Journal old=s;memcpy(s.config,defaults,sizeof(defaults));if(!Save()){s=old;return 0;}return 1;}
void BoomAward_Adjust(uint8_t i,uint8_t increase)
{
    Journal old=s; uint16_t step=1,min=0,max=10;
    if(i>=8 || s.phase)return;
    if(i==5){step=10;min=100;max=500;}
    if(i==6){min=1;max=100;}
    if(i==7){max=100;}
    if(increase){if(s.config[i]+step<=max)s.config[i]+=step;}
    else if(s.config[i]>=min+step)s.config[i]-=step;
    if(!Save())s=old;
}
/* Account C16 onwards. Currency pools are displayed in 1/100 coin. */
uint32_t BoomAward_Account(uint8_t i)
{
    Account_Data a; int64_t gap; uint64_t v=0;Account_GetData(&a);gap=Gap(&a);
    if(i==0)v=s.stakes/100;
    else if(i==1)v=Awards(&a);
    else if(i==2)v=gap>0?(uint64_t)gap/100:0;
    else if(i==3)v=gap<0?(uint64_t)(-gap)/100:0;
    else if(i==4)v=s.major;
    else if(i==5)v=s.recovery_funded>s.recovery_paid?(s.recovery_funded-s.recovery_paid)/100:0;
    else if(i==6)v=s.recovery;
    else if(i==7)v=s.major_in;
    else if(i==8)v=s.major_out;
    else if(i==9)v=s.major_progress/100;
    else if(i==10)v=s.triggers[0];
    else if(i==11)v=s.triggers[1];
    else if(i==12)v=s.draws;
    else if(i==13)v=s.failures;
    else if(i==14)v=s.gifts;
    else if(i==15)v=s.coin_value;
    else if(i>=16 && i<29)v=s.counts[i-16];
    else if(i>=29 && i<42)v=s.values[i-29];
    else if(i==42)v=s.last_result+1U;
    else if(i==43)v=s.last_source;
    else if(i==44)v=s.phase;
    else if(i==45)v=error;
    else if(i==46)v=s.recovery_funded/100;
    else if(i==47)v=s.recovery_paid/100;
    else if(i==48)v=a.game_score;
    else if(i==49)v=a.game_prize;
    else if(i>=50 && i<63)v=s.completed[i-50];
    else if(i==63)v=s.last_use;
    else if(i==64)v=Setting_GetValue(SETTING_PARAM_LOTTERY_PAYOUT_PERCENT)-(s.recovery?Setting_GetValue(SETTING_PARAM_RECOVERY_DROP):0);
    return v>99999999ULL?99999999UL:(uint32_t)v;
}
