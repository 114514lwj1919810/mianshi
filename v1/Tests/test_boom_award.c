#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../Service/Src/boom_award.c"
static uint8_t memory[32768], fail_write;
static Account_Data data;
static uint16_t rate=92, drop=5, ratio=1;
uint8_t Eeprom_Read(uint16_t addr,uint8_t *buf,uint16_t len){memcpy(buf,memory+addr,len);return 1;}
uint8_t Eeprom_Write(uint16_t addr,const uint8_t *buf,uint16_t len){if(fail_write)return 0;memcpy(memory+addr,buf,len);return 1;}
void Account_GetData(Account_Data *a){*a=data;}
uint32_t Jackpot_GetLocalPayoutTotal(void){return 0;}
uint16_t Jackpot_GetCurrent(void){return 100;}
uint32_t Gtim_NowMs(void){return 1000;}
uint16_t Setting_GetValue(uint8_t index){return index==SETTING_PARAM_RECOVERY_DROP?drop:rate;}
uint16_t Setting_GetCoinToPoint(void){return ratio;}
uint16_t Setting_GetCoinsPerPoint(void){return 1;}
static void reset(void){memset(memory,255,sizeof(memory));memset(&data,0,sizeof(data));fail_write=0;ratio=1;BoomAward_Init();}
static void fund(unsigned n){data.game_use_total+=n;assert(BoomAward_OnStake());}
int main(void)
{
    unsigned mask,i; BoomAward_Result r,again; Journal before;
    reset();
    /* A fully unfunded failed ball can only return NONE, never a free coin. */
    assert(BoomAward_Begin(0));assert(BoomAward_Select(0,0,1));
    assert(BoomAward_GetPending(&r) && r.result==12 && !r.coins);
    assert(BoomAward_Complete());assert(!BoomAward_Complete());
    reset();fund(10000);
    for(mask=0;mask<512;mask++) {
        uint16_t score=mask==511?100:Score_CalcLineScore((uint16_t)mask);
        data.game_score=score;
        assert(BoomAward_Begin(0)); assert(!BoomAward_Begin(1));
        assert(BoomAward_Select((uint16_t)mask,score,0));
        assert(BoomAward_GetPending(&r));
        if(r.result<9) {
            assert(!(mask&(1U<<r.result)));
            assert(r.grid==(mask|(1U<<r.result)));
        } else assert(r.result<=12);
        assert(r.result<12 || r.coins==0);
        /* A cold restart preserves the exact approved award and counters. */
        BoomAward_Init();assert(BoomAward_GetPending(&again));assert(!memcmp(&r,&again,sizeof(r)));
        data.lottery_count_total=r.serial;data.lottery_payout_total+=r.coins;
        assert(BoomAward_Complete());
        assert(BoomAward_Begin(1));assert(BoomAward_Select((uint16_t)mask,score,1));
        assert(BoomAward_GetPending(&r));assert(r.result>=9);assert(r.grid==mask);
        data.lottery_count_total=r.serial;data.lottery_payout_total+=r.coins;
        assert(BoomAward_Complete());
    }
    reset();fund(1000);assert(BoomAward_Begin(0));before=s;fail_write=1;
    assert(!BoomAward_Select(1,0,0));assert(s.phase==1 && s.draws==before.draws && s.major==before.major);
    fail_write=0;BoomAward_Init();assert(s.phase==1);
    assert(BoomAward_Select(1,0,0));assert(BoomAward_Complete());
    /* Recovery only earns new stake, repeated queries add no money. */
    data.line_ticket_total=10000;fund(1);assert(s.recovery);before=s;
    assert(BoomAward_OnStake());assert(s.recovery_funded==before.recovery_funded);
    for(i=0;i<94;i++)(void)BoomAward_Account((uint8_t)i);
    assert(s.recovery_funded==before.recovery_funded);
    /* D pool can fill the ninth lamp and reserves ordinary increment + JP. */
    reset();fund(10000);s.major=300;s.config[7]=100;s.config[5]=100;
    data.game_score=Score_CalcLineScore(0x1FE);assert(BoomAward_Begin(0));
    assert(BoomAward_Select(0x1FE,data.game_score,0));assert(BoomAward_GetPending(&r));
    assert(r.result==0 && r.grid==511 && r.score==100 && r.source==2);
    puts("PASS: all 512 grids, failed-ball exclusion, budgets, replay, torn writes, recovery dedup, full-grid major");
    return 0;
}
