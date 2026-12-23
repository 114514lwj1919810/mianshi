#include "game_authority.h"
#include "settings_flash.h"
#include "protocol_builder.h"
#include "machine_protocol.h"
#include "wash_key.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include <limits.h>
#define CHECK(x) do { if(!(x)) { printf("FAIL line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static uint8_t eeprom[8192],saved[8192];
static int cut=-1;
static uint8_t fail_main_readback;
static uint32_t sample,calls;
uint32_t BoardTimer_Millis(void) { return 1000U; }
int AT24CS64_ReadBuffer(uint16_t a,uint8_t *p,uint16_t n) {
    uint32_t commit;
    if(a+n>8192) return 1;
    if(fail_main_readback && a<7680 && n==768) {
        memcpy(&commit,eeprom+a+764,4);
        if(commit==0xc04d1732U) { fail_main_readback=0U; return 1; }
    }
    memcpy(p,eeprom+a,n); return 0;
}
int AT24CS64_WriteBuffer(uint16_t a,const uint8_t *p,uint16_t n)
{ while(n--) { if(cut==0) return 1; if(cut>0) cut--; eeprom[a++]=*p++; } return 0; }
static uint8_t Random(uint32_t *v) { calls++; *v=sample; return 1; }
static uint8_t NoRandom(uint32_t *v) { (void)v; return 0; }
static uint32_t script_values[4],script_pos,script_limit;
static uint8_t ScriptRandom(uint32_t *v)
{ if(script_pos>=script_limit) return 0; *v=script_values[script_pos++]; return 1; }
static void Setup(GameAuthorityState *s,uint32_t id)
{ GameAuthority_Init(s);
  if(id>=100U) { static const uint32_t rates[]={9800U,9600U,9500U,9200U,9000U};
      CHECK(id<130U); CHECK(GameSettings_ApplyPreset(&s->settings,(uint8_t)((id-100U)%6U+1U)));
      s->settings.target_rtp_bp=rates[(id-100U)/6U]; }
  CHECK(WinnerControl_ApplyScheme(s,id)); s->state=GAME_STATE_BETTING; s->balance_points=10000U; s->bets[0]=10U; }
static void TestDraws(void)
{
    GameAuthorityState s; uint32_t id,lo,hi,draw; uint8_t outcome,i;
    WinnerControl_SetRandomSource(Random);
    sample=1010000U;
    WinnerControl_TestJackpot(1U);
    CHECK(WinnerControl_Pick(95U,&outcome) && outcome==6U);
    CHECK(WinnerControl_Pick(95U,&outcome) && outcome==1U);
    WinnerControl_TestJackpot(1U); WinnerControl_TestJackpot(0U);
    CHECK(WinnerControl_Pick(95U,&outcome) && outcome==1U);
    for(id=100;id<130;id++) { lo=0U;
        CHECK(WinnerControl_TableCrc(id)!=0U);
        for(outcome=0;outcome<11;outcome++) {
            hi=lo+WinnerControl_Weight(id,outcome); CHECK(hi>lo);
            for(i=0;i<2;i++) {
                Setup(&s,id);
                script_limit=3; script_pos=0; script_values[0]=1000000U;
                script_values[1]=1000000U+(outcome<6U?5000U:4999U);
                script_values[2]=outcome<6U?972595U+(i?hi-1U:lo):1000000U+outcome-6U;
                WinnerControl_SetRandomSource(ScriptRandom);
                memset(s.bets,0,sizeof(s.bets)); s.bets[5]=10U;
                s.account.commitment=7000000U; s.reward.pool_points=0U;
                if(!GameAuthority_PrepareRace(&s,100U)) { printf("draw failure id=%u outcome=%u sample=%u\n",id,outcome,sample); CHECK(0); }
                CHECK(s.eleven.outcome==outcome);
                CHECK(s.combo_wait[0]==(outcome<6U) && !s.combo_wait[1]);
                CHECK(s.eleven.mask==WinnerControl_OutcomeMask(outcome));
                CHECK(s.committed_award==((s.eleven.mask&32U)?10U*s.odds[5]:0U)+(s.bonus_active?s.bonus_points:0U));
                CHECK(s.eleven.counts[outcome]==1U && s.account.bet_total==10U);
                CHECK(WinnerControl_ValidateJournal(&s));
                CHECK(!GameAuthority_PrepareRace(&s,200U));
            }
            if(outcome<6U) lo=hi;
        }
        CHECK(lo==972595U);
    }
    WinnerControl_SetRandomSource(Random);
    sample=UINT32_MAX; CHECK(WinnerControl_Draw(1000000U,&draw)); CHECK(draw==967295U);
    sample=0U; CHECK(!WinnerControl_Draw(1000000U,&draw));
    WinnerControl_SetRandomSource(NoRandom); Setup(&s,95); CHECK(!GameAuthority_PrepareRace(&s,1U)); CHECK(s.account.rounds==0U);
    WinnerControl_SetRandomSource(Random);
}
static void TestDoubleHits(void)
{
    GameAuthorityState s; uint8_t partner,hit; uint32_t lo=0,i,expected;
    for(i=0;i<6;i++) lo+=WinnerControl_Weight(95,i);
    for(partner=1;partner<6;partner++) {
        for(hit=0;hit<4;hit++) {
            Setup(&s,95); memset(s.bets,0,sizeof(s.bets));
            s.bets[partner==5?4:5]=10;
            if(hit&1) s.bets[0]=20;
            if(hit&2) s.bets[partner]=30;
            expected=((hit&1)?480:0)+((hit&2)?30*s.odds[partner]:0);
            sample=1000000U+partner-1U; CHECK(GameAuthority_PrepareRace(&s,10));
            CHECK(s.committed_award==expected+s.bonus_points && s.reward.partner_id==partner+1);
            CHECK(s.eleven.double_paid==expected+s.bonus_points && s.account.commitment==expected+s.bonus_points);
            CHECK(s.reward.pool_points==0);
        }
        lo+=WinnerControl_Weight(95,5+partner);
    }
    Setup(&s,95); s.settings.coin_credit_points=100; s.settings.lion_max_bet=s.settings.other_max_bet=1000;
    for(i=0;i<6;i++) s.bets[i]=1000;
    s.settings.max_round_bet=6000; s.settings.max_round_award=100;
    sample=1000000;
    CHECK(GameAuthority_PrepareRace(&s,0)); CHECK(s.committed_award==48000+s.bonus_points);
    Setup(&s,95); s.balance_points=INT32_MAX; CHECK(!GameAuthority_PrepareRace(&s,0));
    Setup(&s,95); s.account.rounds=UINT64_MAX; CHECK(!GameAuthority_PrepareRace(&s,0));
}
static void TestTwoStage(void)
{
    uint32_t count[11]={0},expected[11]={0,15,50,75,175,180,1,1,1,1,1};
    unsigned first,partner,i; uint8_t outcome;
    WinnerControl_SetRandomSource(ScriptRandom);
    for(first=0;first<100;first++) for(partner=0;partner<5;partner++) {
        script_values[0]=1000000U+first*10000U+5000U;
        script_values[1]=5U+partner; script_pos=0; script_limit=2;
        CHECK(WinnerControl_Pick(95,&outcome)); CHECK(outcome!=0);
        CHECK(script_pos==(first==0?2U:1U)); count[outcome]++;
    }
    for(i=0;i<11;i++) CHECK(count[i]==expected[i]);
    script_values[0]=1009999U; script_values[1]=9U; script_pos=0; script_limit=2;
    CHECK(WinnerControl_Pick(95,&outcome) && outcome==10);
    script_values[0]=1010000U; script_pos=0; script_limit=1;
    CHECK(WinnerControl_Pick(95,&outcome) && outcome==1 && script_pos==1);
    script_values[0]=1005000U; script_pos=0; script_limit=1; outcome=255;
    CHECK(!WinnerControl_Pick(95,&outcome) && outcome==255);
    WinnerControl_SetRandomSource(Random);
    puts("PASS V3 two-stage: 500 independent strata match every theoretical probability; second draw only for lion; RNG failure cannot select a result");
}
static uint32_t Crc(const uint8_t *p,size_t n)
{ uint32_t c=0xffffffff; int i; while(n--) { c^=*p++; for(i=0;i<8;i++) c=(c>>1)^((c&1)?0xedb88320U:0); } return c^0xffffffff; }
static void LegacyRecord(const GameAuthorityState *s)
{
    uint32_t header[]={0x33524147U,6U,0U,17U},crc,commit=0xC04D1732U;
    size_t n=offsetof(GameAuthorityState,eleven); header[2]=(uint32_t)n;
    memset(eeprom,255,sizeof(eeprom)); memcpy(eeprom,header,16); memcpy(eeprom+16,s,n);
    crc=Crc(eeprom,16+n); memcpy(eeprom+16+n,&crc,4); memcpy(eeprom+20+n,&commit,4);
}
static void TestStorage(void)
{
    GameAuthorityState base,round,loaded,next; int failure; uint32_t original_calls;
    memset(eeprom,255,sizeof(eeprom)); GameAuthority_Init(&base); CHECK(RuntimeStorage_Load(&base));
    Setup(&base,95); CHECK(RuntimeStorage_Save(&base)); memcpy(saved,eeprom,sizeof(saved));
    round=base; sample=1000000; { unsigned k; for(k=0;k<6;k++) sample+=WinnerControl_Weight(95,k); } CHECK(GameAuthority_PrepareRace(&round,10));
    original_calls=calls;
    for(failure=0;failure<800;failure++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        cut=failure; (void)RuntimeStorage_Save(&round); cut=-1;
        CHECK(RuntimeStorage_Load(&loaded));
        CHECK(loaded.state==GAME_STATE_BETTING || loaded.state==GAME_STATE_WAIT_RACE_OVER);
        if(loaded.state==GAME_STATE_BETTING) CHECK(loaded.account.rounds==0);
        else CHECK(loaded.account.rounds==1 && loaded.committed_award==round.committed_award);
    }
    CHECK(calls==original_calls);
    memcpy(eeprom,saved,sizeof(saved)); CHECK(RuntimeStorage_Load(&loaded)); CHECK(RuntimeStorage_Save(&round));
    CHECK(RuntimeStorage_Load(&loaded)); CHECK(loaded.eleven.outcome==round.eleven.outcome);
    CHECK(GameAuthority_HandleRaceOver(&loaded,loaded.race_seq,loaded.round_id,10));
    CHECK(!GameAuthority_HandleRaceOver(&loaded,loaded.race_seq,loaded.round_id,10));
    CHECK(RuntimeStorage_Save(&loaded)); CHECK(RuntimeStorage_Load(&next));
    CHECK(next.account.rounds==1 && next.account.bet_total==10);
    CHECK(GameAuthority_HandleResultOver(&next,next.result_seq,next.round_id));
    /* Legacy in-flight awards must survive even when their old odds differ. */
    Setup(&base,95); base.control.accounting_version=6; base.settings.target_rtp_bp=9150;
    base.balance_points=1234; base.account.coin_in_count=88; base.reward.pool_points=6543;
    base.state=GAME_STATE_WAIT_RACE_OVER; base.winner_id=1; base.reward.partner_id=2;
    base.locked_bets[0]=3; base.locked_bets[1]=4; base.locked_odds[0]=7; base.locked_odds[1]=9;
    base.committed_award=57; base.account.commitment=57;
    LegacyRecord(&base); CHECK(RuntimeStorage_Load(&loaded)); CHECK(loaded.balance_points==1234 && !loaded.account.coin_in_count);
    CHECK(loaded.eleven.legacy_pending && loaded.committed_award==57 && loaded.reward.pool_points==6543);
    CHECK(RuntimeStorage_Load(&next)); CHECK(next.reward.partner_id==2 && next.committed_award==57);
    memset(eeprom,255,sizeof(eeprom)); Setup(&base,95); base.bets[0]=0; base.bets[1]=10; sample=1000000;
    CHECK(GameAuthority_PrepareRace(&base,0)); CHECK(base.committed_award==240);
    CHECK(GameAuthority_HandleRaceOver(&base,base.race_seq,base.round_id,0)); CHECK(RuntimeStorage_Save(&base));
    CHECK(RuntimeStorage_Load(&loaded)); CHECK(loaded.win_remaining_points==240);
    CHECK(GameAuthority_HandleResultOver(&loaded,loaded.result_seq,loaded.round_id));
    CHECK(GameAuthority_StartWinCollect(&loaded,0)); CHECK(GameAuthority_PollWinCollect(&loaded,1000));
    CHECK(loaded.win_remaining_points==230 && loaded.balance_points==10010);
    CHECK(RuntimeStorage_Save(&loaded)); CHECK(RuntimeStorage_Load(&next));
    CHECK(GameAuthority_FastFinishWinCollect(&next)); CHECK(next.balance_points==10240);
    CHECK(!GameAuthority_FastFinishWinCollect(&next)); CHECK(RuntimeStorage_Save(&next));
    CHECK(RuntimeStorage_Load(&loaded)); CHECK(loaded.balance_points==10240 && loaded.account.commitment==240);
    memset(eeprom,0x5a,sizeof(eeprom)); CHECK(!RuntimeStorage_Load(&next));
}
static void TestProtocol(void)
{
    GameAuthorityState s; char buffer[1025]; MachineRequest r;
    Setup(&s,95); CHECK(MachineProtocol_Settings(buffer,sizeof(buffer),&s,1)); CHECK(strstr(buffer,"schema=8"));
    CHECK(!MachineProtocol_Parse("SETTINGS_APPLY:req=1,base_rev=1,values=1",&r));
    sample=1000000; CHECK(GameAuthority_PrepareRace(&s,0));
    CHECK(ProtocolBuilder_ShowRace(buffer,sizeof(buffer),&s)); CHECK(strstr(buffer,",ov=1,oi=6,wm=3,pi=115,pv=7"));
    CHECK(!ProtocolBuilder_ShowRace(buffer,64,&s));
    CHECK(ProtocolBuilder_FullState(buffer,sizeof(buffer),&s,UINT32_MAX));
    printf("Frame length full=%zu, record RAM state=%zu\n",strlen(buffer),sizeof(s));
}
static void TestRepeatBet(void)
{
    GameAuthorityState s,before,loaded;
    Setup(&s,95); s.bets[1]=20U; s.balance_points=100U;
    WinnerControl_SetRandomSource(Random); sample=1200000U;
    CHECK(GameAuthority_PrepareRace(&s,0));
    CHECK(GameAuthority_HandleRaceOver(&s,s.race_seq,s.round_id,0));
    CHECK(GameAuthority_HandleResultOver(&s,s.result_seq,s.round_id));
    CHECK(GameAuthority_ReturnNoWin(&s));
    CHECK(s.state==GAME_STATE_BETTING && !GameAuthority_TotalBet(&s));
    CHECK(s.locked_bets[0]==10U && s.locked_bets[1]==20U);
    memset(eeprom,255,sizeof(eeprom)); cut=-1;
    CHECK(RuntimeStorage_Load(&s)); CHECK(RuntimeStorage_Load(&loaded)); s=loaded;
    before=s; s.balance_points=29U; loaded=s;
    CHECK(!GameAuthority_PrepareRace(&s,0)); CHECK(!memcmp(&s,&loaded,sizeof(s)));
    s=before; s.settings.other_max_bet=10U; loaded=s;
    CHECK(!GameAuthority_PrepareRace(&s,0)); CHECK(!memcmp(&s,&loaded,sizeof(s)));
    s=before; WinnerControl_SetRandomSource(NoRandom); loaded=s;
    CHECK(!GameAuthority_PrepareRace(&s,0)); CHECK(!memcmp(&s,&loaded,sizeof(s)));
    WinnerControl_SetRandomSource(Random); s=before;
    CHECK(GameAuthority_PrepareRace(&s,0)); CHECK(s.balance_points==70U);
    CHECK(s.locked_bets[0]==10U && s.locked_bets[1]==20U && s.account.bet_total==60U);
    CHECK(!GameAuthority_PrepareRace(&s,0)); CHECK(s.balance_points==70U);
    s=before; s.bets[0]=0U; s.bets[1]=10U;
    CHECK(GameAuthority_PrepareRace(&s,0)); CHECK(s.balance_points==100U && s.locked_bets[0]==0U && s.locked_bets[1]==10U);
    GameAuthority_Init(&s); s.state=GAME_STATE_BETTING; s.balance_points=100U;
    CHECK(!GameAuthority_PrepareRace(&s,0));
    puts("PASS repeat bet: persisted template, exact stakes, insufficient balance, limits, RNG rollback, manual bets, duplicate start");
}
void TestRaceLink(void);
static void TestLinkStorage(void)
{
    typedef struct {
        uint32_t magic,version,length,sequence;
        uint8_t prefix[offsetof(GameAuthorityState,control)];
        GameStatistics statistics; ElevenState eleven;
        uint64_t pool,loss; uint32_t remainder,padding,crc,commit;
    } V7;
    GameAuthorityState base,next,loaded;
    V7 old; int failure;
    Setup(&base,95); base.account.coin_in_count=123; base.reward.pool_points=6543;
    memset(&old,0,sizeof(old)); old.magic=0x33524147U; old.version=7; old.length=sizeof(old); old.sequence=9;
    memcpy(old.prefix,&base,sizeof(old.prefix)); old.statistics=base.statistics; old.eleven=base.eleven;
    old.pool=base.reward.pool_points; old.crc=Crc((const uint8_t *)&old,offsetof(V7,crc)); old.commit=0xc04d1732U;
    CHECK(sizeof(old)==752); memset(eeprom,255,sizeof(eeprom)); memcpy(eeprom,&old,sizeof(old)); cut=-1;
    CHECK(RuntimeStorage_Load(&loaded)); CHECK(!loaded.account.coin_in_count && loaded.reward.pool_points==6543 && loaded.link.seconds==20);
    loaded.settings.machine_mode=1; loaded.link.epoch=111; loaded.link.round=22; loaded.link.phase=2; loaded.link.members=1;
    CHECK(RuntimeStorage_Save(&loaded)); memcpy(saved,eeprom,sizeof(saved)); base=loaded; next=base;
    next.bonus_display=200U;
    CHECK(GameAuthority_PrepareLinked(&next,0,0)); next.link.phase=3; next.link.outcome=0; next.link.seed=1234;
    for(failure=0;failure<800;failure++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        cut=failure; (void)RuntimeStorage_Save(&next); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        CHECK(loaded.link.phase==2 || loaded.link.phase==3);
        if(loaded.link.phase==2) CHECK(loaded.account.rounds==0 && loaded.state==GAME_STATE_BETTING && loaded.repeat_bets[0]==base.repeat_bets[0]);
        else CHECK(loaded.account.rounds==1 && loaded.state==GAME_STATE_RACE_PREPARE && loaded.committed_award==240 && loaded.link.seed==1234 && loaded.repeat_bets[0]==10);
    }
    puts("PASS V7->V8 migration and 800 linked-result torn writes");
}
static void TestLinkedSettlementStorage(void)
{
    GameAuthorityState base,next,loaded; int failure;
    memset(eeprom,255,sizeof(eeprom)); cut=-1;
    Setup(&base,95); base.settings.machine_mode=1;
    base.link.epoch=42; base.link.round=1; base.link.phase=2; base.bonus_display=200U;
    CHECK(GameAuthority_PrepareLinked(&base,0,0));
    base.link.phase=5; base.state=GAME_STATE_WAIT_RACE_OVER;
    CHECK(GameAuthority_HandleRaceOver(&base,base.race_seq,base.round_id,0));
    CHECK(GameAuthority_HandleResultOver(&base,base.result_seq,base.round_id));
    CHECK(RuntimeStorage_Save(&base)); memcpy(saved,eeprom,sizeof(saved));
    next=base; CHECK(GameAuthority_SettleLinked(&next));
    for(failure=0;failure<800;failure++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        cut=failure; (void)RuntimeStorage_Save(&next); cut=-1;
        CHECK(RuntimeStorage_Load(&loaded));
        if(loaded.collect_fast_done) CHECK(loaded.balance_points==10240 && loaded.win_remaining_points==0);
        else { CHECK(loaded.balance_points==10000 && loaded.win_remaining_points==240); CHECK(GameAuthority_SettleLinked(&loaded)); }
        CHECK(!GameAuthority_SettleLinked(&loaded));
        CHECK(loaded.balance_points==10240 && loaded.account.rounds==1);
    }
    puts("PASS V9 collect-phase 800 torn writes: award credited once, no mixed balance/pending state");
    /* Existing V8 linked awards and global round survive schema migration. */
    {
        typedef struct {
            uint32_t magic,version,length,sequence; uint8_t prefix[offsetof(GameAuthorityState,control)];
            GameStatistics statistics; ElevenState eleven; uint64_t pool,loss;
            uint32_t remainder,padding; LinkJournal link; uint32_t crc,commit;
        } OldRecord;
        OldRecord old; unsigned version;
        for(version=8;version<=9;version++) {
            memset(&old,0,sizeof(old)); old.magic=0x33524147U; old.version=version; old.length=sizeof(old); old.sequence=17;
            base.link.phase=4; memcpy(old.prefix,&base,sizeof(old.prefix));
            old.statistics=base.statistics; old.eleven=base.eleven; old.link=base.link;
            old.crc=Crc((const uint8_t *)&old,offsetof(OldRecord,crc)); old.commit=0xc04d1732U;
            CHECK(sizeof(old)==768); memset(eeprom,255,sizeof(eeprom)); memcpy(eeprom,&old,sizeof(old)); cut=-1;
            CHECK(RuntimeStorage_Load(&loaded));
            CHECK(loaded.link.phase==4 && loaded.link.epoch==42 && loaded.link.round==1);
            CHECK(loaded.balance_points==10000 && loaded.win_remaining_points==240 && loaded.settings.small_pace_percent==5);
            CHECK(loaded.repeat_bets[0]==10);
        }
    }
    puts("PASS V8/V9->V10 pending award, journal and repeat template migration");
}
static void TestNonzeroRepeatAndManualCollect(void)
{
    GameAuthorityState s,loaded; unsigned round;
    GameAuthority_Init(&s); s.settings.machine_mode=1; s.state=GAME_STATE_BETTING; s.balance_points=1000;
    s.bets[1]=20; s.link.epoch=42; s.link.seconds=20;
    for(round=0;round<4;round++) {
        s.link.phase=2; s.link.round=round+1; s.bonus_display=100U;
        CHECK(GameAuthority_PrepareLinked(&s,1,0));
        CHECK(s.repeat_bets[1]==20);
        s.link.phase=4; s.state=GAME_STATE_WAIT_RACE_OVER;
        CHECK(GameAuthority_HandleRaceOver(&s,s.race_seq,s.round_id,0));
        CHECK(GameAuthority_HandleResultOver(&s,s.result_seq,s.round_id));
        if(round==0) {
            CHECK(GameAuthority_CollectLinked(&s,0)); CHECK(s.state==GAME_STATE_WIN_COLLECTING);
            CHECK(GameAuthority_PollWinCollect(&s,1000)); CHECK(s.win_remaining_points==470 && s.balance_points==1010);
        } else CHECK(s.committed_award==0);
        s.link.phase=5; CHECK(GameAuthority_SettleLinked(&s));
        s.link.phase=6; CHECK(GameAuthority_OpenLinked(&s));
    }
    memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Save(&s));
    CHECK(RuntimeStorage_Load(&loaded)); CHECK(loaded.locked_bets[1]==0 && loaded.repeat_bets[1]==20);
    CHECK(GameAuthority_RepeatBet(&loaded)); CHECK(loaded.bets[1]==20 && loaded.balance_points==1460);
    puts("PASS three empty rounds + reboot preserve last nonzero repeat; manual collect + deadline settle pay exactly once");
}
static void TestJackpotBonus(void)
{
    GameAuthorityState s,loaded; unsigned i;
    WinnerControl_SetRandomSource(Random);
    for(i=0;i<17;i++) {
        Setup(&s,95); memcpy(s.locked_bets,s.bets,sizeof(s.bets)); memcpy(s.locked_odds,s.odds,sizeof(s.odds));
        sample=1700U+i; WinnerControl_CommitOutcome(&s,6);
        CHECK(s.plan.valid && s.bonus_active && s.bonus_points==i*10U);
        CHECK(s.bonus_display%100U==0 && s.bonus_display>100U);
        s.committed_award=s.plan.award; s.winner_id=s.plan.winner; s.state=GAME_STATE_WAIT_RACE_OVER;
        s.reward.partner_id=s.reward.planned_partner_id;
        CHECK(s.committed_award==240U+s.bonus_points && s.account.commitment==s.committed_award);
        CHECK(s.statistics.jackpot_paid_points==s.bonus_points && WinnerControl_ValidateJournal(&s));
        memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Load(&s)); CHECK(RuntimeStorage_Load(&loaded));
        CHECK(loaded.bonus_active && loaded.bonus_points==s.bonus_points && loaded.committed_award==s.committed_award);
        CHECK(loaded.bonus_display==s.bonus_display && loaded.bonus_multiplier==i);
        CHECK(GameAuthority_HandleRaceOver(&loaded,loaded.race_seq,loaded.round_id,0));
        CHECK(!GameAuthority_HandleRaceOver(&loaded,loaded.race_seq,loaded.round_id,0));
        CHECK(GameAuthority_HandleResultOver(&loaded,loaded.result_seq,loaded.round_id));
        CHECK(GameAuthority_StartWinCollect(&loaded,0)); CHECK(GameAuthority_FastFinishWinCollect(&loaded));
        CHECK(loaded.balance_points==10000U+s.committed_award && loaded.bonus_points==s.bonus_points);
    }
    puts("PASS 10 lion multipliers: normal+extra paid once, V14 ceiling/multiplier reboot recovery");
    Setup(&s,95); s.bets[0]=10000U;
    memcpy(s.locked_bets,s.bets,sizeof(s.bets)); memcpy(s.locked_odds,s.odds,sizeof(s.odds));
    sample=84U; WinnerControl_CommitOutcome(&s,6);
    CHECK(s.plan.valid && s.bonus_points==160000U && s.bonus_display==160500U);
    CHECK(WinnerControl_LockBonus(&s,80000U) && s.bonus_display==1280500U);
    CHECK(!WinnerControl_LockBonus(&s,80001U));
}
static void TestV13BonusMigration(void)
{
    typedef struct {
        uint32_t scheme_id,locked_id,table_crc,counts[11]; uint64_t double_paid;
        uint8_t outcome,mask,legacy_pending,scheme_version,locked_version,reserved[3];
    } Packed;
    typedef struct {
        uint32_t magic,version,length,sequence; uint8_t prefix[offsetof(GameAuthorityState,control)-18U];
        uint64_t service_in,service_out; GameStatistics statistics; Packed eleven;
        uint64_t pool,loss; uint32_t remainder; uint16_t repeat_bets[6];
        LinkJournal link; uint32_t crc,commit;
    } V13;
    GameAuthorityState s,loaded; V13 old; size_t before=offsetof(GameAuthorityState,locked_odds); unsigned i; uint32_t prior;
    Setup(&s,95); memcpy(s.locked_bets,s.bets,sizeof(s.bets)); memcpy(s.locked_odds,s.odds,sizeof(s.odds));
    sample=100U; WinnerControl_CommitOutcome(&s,6);
    s.state=GAME_STATE_WAIT_RACE_OVER; s.winner_id=1; s.reward.partner_id=2;
    s.committed_award=850; s.account.commitment=850; s.eleven.double_paid=850;
    s.statistics.jackpot_paid_points=610;
    memset(&old,0,sizeof(old)); old.magic=0x33524147U; old.version=13; old.length=sizeof(old); old.sequence=11;
    memcpy(old.prefix,&s,before);
    for(i=0;i<6;i++) old.prefix[before+i]=(uint8_t)s.locked_odds[i];
    memcpy(old.prefix+before+6U,(const uint8_t *)&s+before+24U,offsetof(GameAuthorityState,control)-before-24U);
    old.statistics=s.statistics; old.link=s.link; old.link.seconds=20;
    old.eleven.scheme_id=95U; old.eleven.locked_id=95U;
    old.eleven.scheme_version=2U; old.eleven.locked_version=2U;
    old.eleven.table_crc=0x031a9781U; old.eleven.double_paid=s.eleven.double_paid;
    memcpy(old.eleven.counts,s.eleven.counts,sizeof(old.eleven.counts)); old.eleven.outcome=6; old.eleven.mask=3;
    old.eleven.reserved[0]=610U&255U; old.eleven.reserved[1]=610U>>8; old.eleven.reserved[2]=1;
    old.crc=Crc((const uint8_t *)&old,offsetof(V13,crc)); old.commit=0xc04d1732U;
    CHECK(sizeof(old)==768); memset(eeprom,255,sizeof(eeprom)); memcpy(eeprom,&old,sizeof(old)); cut=-1;
    prior=calls; CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.bonus_points==610 && loaded.bonus_formula_version==0 && loaded.committed_award==850);
    CHECK(RuntimeStorage_Save(&loaded)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.bonus_points==610 && loaded.committed_award==850 && calls==prior);
    puts("PASS raw V13 legacy 610 bonus -> V14: original award preserved without reroll");
}
static void TestRaceServiceCredit(void)
{
    GameAuthorityState s,locked,loaded;
    uint32_t seq,round;
    Setup(&s,115U); sample=1000000U; WinnerControl_SetRandomSource(Random);
    s.balance_points=0U;
    CHECK(GameAuthority_PrepareRace(&s,100U));
    locked=s; seq=s.race_seq; round=s.round_id;
    CHECK(locked.committed_award>0U);
    CHECK(!GameAuthority_ServiceCredit(&s,0));
    CHECK(GameAuthority_ServiceCredit(&s,1) && s.balance_points==100U);
    CHECK(GameAuthority_ServiceCredit(&s,0) && !s.balance_points);
    CHECK(s.service_credit_in==100U && s.service_credit_out==100U);
    CHECK(s.state==GAME_STATE_WAIT_RACE_OVER && s.race_seq==seq && s.round_id==round);
    CHECK(s.race_deadline_tick==locked.race_deadline_tick && s.committed_award==locked.committed_award);
    CHECK(!memcmp(s.locked_bets,locked.locked_bets,sizeof(s.locked_bets)));
    CHECK(!memcmp(&s.eleven,&locked.eleven,sizeof(s.eleven)));
    CHECK(s.account.coin_in_count==0 && s.account.payout_count==0);
    memset(eeprom,255,sizeof(eeprom)); cut=-1;
    CHECK(RuntimeStorage_Save(&s) && RuntimeStorage_Load(&loaded));
    CHECK(loaded.service_credit_in==100U && loaded.service_credit_out==100U);
    CHECK(loaded.committed_award==locked.committed_award && WinnerControl_ValidateJournal(&loaded));
    s.balance_points=INT32_MAX-s.committed_award-99U;
    CHECK(!GameAuthority_ServiceCredit(&s,1));
    s.fault_code=1U;
    CHECK(!GameAuthority_ServiceCredit(&s,0));
    puts("PASS race service credit: zero balance, retained bet/award, persistent ledger, overflow and fault guards");
}
static void TestTwelveKeys(void) {
    GameAuthorityState s,loaded;
    TestRaceServiceCredit();
    GameAuthority_Init(&s); CHECK(s.settings.lion_max_bet==1000 && s.settings.other_max_bet==1000);
    CHECK(GameAuthority_ServiceCredit(&s,1)); CHECK(s.balance_points==100 && s.service_credit_in==100 && s.account.coin_in_count==0);
    CHECK(GameAuthority_PlaceBet(&s)); CHECK(s.bets[0]==10 && s.balance_points==90);
    CHECK(!GameAuthority_ServiceCredit(&s,0)); CHECK(s.balance_points==90 && s.service_credit_out==0);
    CHECK(GameAuthority_CancelBets(&s)); CHECK(s.balance_points==100 && !GameAuthority_TotalBet(&s));
    CHECK(!GameAuthority_CancelBets(&s));
    CHECK(GameAuthority_CycleBet(&s) && s.settings.bet_points==50);
    CHECK(GameAuthority_CycleBet(&s) && s.settings.bet_points==1);
    CHECK(GameAuthority_CycleBet(&s) && s.settings.bet_points==10);
    CHECK(GameAuthority_ServiceCredit(&s,0)); CHECK(s.balance_points==0 && s.service_credit_out==100 && !s.account.payout_count);
    CHECK(!GameAuthority_ServiceCredit(&s,0));
    s.service_credit_in=123456789012ULL; s.service_credit_out=123456789011ULL;
    memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.service_credit_in==s.service_credit_in && loaded.service_credit_out==s.service_credit_out);
    s=loaded; s.state=GAME_STATE_BETTING; s.balance_points=2000; s.settings.bet_points=50;
    for(int press=0;press<20;press++) CHECK(GameAuthority_PlaceBet(&s));
    CHECK(!GameAuthority_PlaceBet(&s));
    CHECK(s.bets[0]==1000 && s.balance_points==1000);
    memcpy(saved,eeprom,sizeof(saved));
    for(int i=0;i<800;i++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        s=loaded; s.service_credit_in+=100; s.balance_points+=100; cut=i; (void)RuntimeStorage_Save(&s); cut=-1;
        CHECK(RuntimeStorage_Load(&s));
        CHECK(s.service_credit_in==loaded.service_credit_in || s.service_credit_in==loaded.service_credit_in+100);
        CHECK(s.balance_points-loaded.balance_points==s.service_credit_in-loaded.service_credit_in);
    }
    puts("PASS 12-key actions: cancel all, four steps, 100-point open/wash, 1000-point cap, service totals and 800 atomic-write cuts");
}
static void TestLionOnlyBonus(void)
{
    GameAuthorityState s,loaded; unsigned partner,hit; uint32_t normal;
    WinnerControl_SetRandomSource(Random); sample=1000000U;
    for(partner=1;partner<6;partner++) for(hit=0;hit<4;hit++) {
        Setup(&s,95); memset(s.bets,0,sizeof(s.bets));
        if(hit&1U) s.bets[0]=10;
        if(hit&2U) s.bets[partner]=20;
        s.bonus_points=610; /* A missed combination must replace the prior display with zero. */
        memcpy(s.locked_bets,s.bets,sizeof(s.bets)); memcpy(s.locked_odds,s.odds,sizeof(s.odds));
        WinnerControl_CommitOutcome(&s,(uint8_t)(5U+partner));
        CHECK(s.plan.valid && s.bonus_active);
        CHECK(s.statistics.wins[0]==1 && s.statistics.wins[partner]==1);
        CHECK(s.eleven.counts[5U+partner]==1 && s.account.rounds==1);
        CHECK((hit&1U)?(s.bonus_points>=10 && s.bonus_points<=100):(s.bonus_points==0));
        normal=s.bets[0]*s.odds[0]+s.bets[partner]*s.odds[partner];
        CHECK(s.plan.award==normal+s.bonus_points && s.statistics.jackpot_paid_points==s.bonus_points);
        s.committed_award=s.plan.award; s.winner_id=s.plan.winner; s.reward.partner_id=s.reward.planned_partner_id;
        s.state=GAME_STATE_WAIT_RACE_OVER; CHECK(WinnerControl_ValidateJournal(&s));
        memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
        CHECK(loaded.bonus_active && loaded.bonus_points==s.bonus_points && loaded.committed_award==normal+s.bonus_points);
        CHECK(!memcmp(loaded.statistics.wins,s.statistics.wins,sizeof(s.statistics.wins)));
        CHECK(!memcmp(loaded.eleven.counts,s.eleven.counts,sizeof(s.eleven.counts)));
    }
    puts("PASS 5 lion pairs x no/lion/partner/both bets: only lion earns bonus; zero show and reboot preserved");
}
static void TestFinishSettingsRecovery(void)
{
    GameAuthorityState s,loaded;
    Setup(&s,95); s.bets[0]=0; s.bets[1]=10; sample=1000000U;
    CHECK(GameAuthority_PrepareRace(&s,0));
    CHECK(!GameAuthority_ToggleSetting(&s)); /* Still running, not at finish. */
    CHECK(GameAuthority_HandleRaceOver(&s,s.race_seq,s.round_id,0));
    CHECK(GameAuthority_ToggleSetting(&s));
    CHECK(s.setting_resume_state==GAME_STATE_WAIT_RESULT_OVER && s.win_remaining_points==240);
    memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.state==GAME_STATE_SETTING && loaded.setting_resume_state==GAME_STATE_WAIT_RESULT_OVER);
    GameAuthority_RestoreTimers(&loaded,10000);
    CHECK(loaded.state==GAME_STATE_WAIT_RESULT_OVER && loaded.win_remaining_points==240);
    CHECK(GameAuthority_HandleResultOver(&loaded,loaded.result_seq,loaded.round_id));
    CHECK(GameAuthority_ToggleSetting(&loaded)); CHECK(GameAuthority_ToggleSetting(&loaded));
    CHECK(loaded.state==GAME_STATE_WIN_WAIT_START && loaded.balance_points==10000 && loaded.win_remaining_points==240);
    Setup(&s,95); s.bets[0]=0; s.bets[1]=10; sample=1000000U; WinnerControl_TestJackpot(1U);
    CHECK(GameAuthority_PrepareRace(&s,0)); CHECK(s.bonus_active);
    CHECK(GameAuthority_HandleRaceOver(&s,s.race_seq,s.round_id,0));
    CHECK(GameAuthority_ToggleSetting(&s)); CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.bonus_active==1 && loaded.bonus_points==s.bonus_points && loaded.win_remaining_points==s.win_remaining_points);
    CHECK(loaded.setting_resume_state==GAME_STATE_WAIT_RESULT_OVER);
    WinnerControl_TestJackpot(0U);
    puts("PASS finish/result menu entry and V13 power recovery preserve pending award and original phase");
}
static void TestPayout(void) {
    {
        GameAuthorityState s,loaded; uint32_t ratios[]={10,20,30,40,50,60,70,80,90,100}; unsigned i;
        for(i=0;i<10;i++) {
            GameAuthority_Init(&s); s.state=GAME_STATE_BETTING;
            s.settings.coin_credit_points=ratios[i]; s.settings.payout_unit_points=1000;
            s.balance_points=ratios[i]*3U+(ratios[i]>1U?1U:0U);
            CHECK(GameAuthority_StartPayout(&s));
            CHECK(GameAuthority_DisplayCredit(&s)==ratios[i]*3U+(ratios[i]>1U?1U:0U));
            CHECK(s.payout_target==3 && s.payout_unit_locked==ratios[i] && s.balance_points==(ratios[i]>1U?1U:0U));
            CHECK(!GameAuthority_PayoutTimeout(&s,5099,100));
            CHECK(GameAuthority_PayoutTimeout(&s,5100,100) && s.fault_code==2);
            CHECK(s.pending_payout_coins==3 && s.account.payout_count==0);
            memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
            CHECK(loaded.fault_code==2 && loaded.pending_payout_coins==3 && loaded.payout_unit_locked==ratios[i]);
            CHECK(GameAuthority_ServiceReset(&loaded));
            CHECK(GameAuthority_ConfirmPayout(&loaded,1));
            CHECK(!loaded.fault_code && GameAuthority_DisplayCredit(&loaded)==ratios[i]*2U+(ratios[i]>1U?1U:0U));
            CHECK(!GameAuthority_PayoutTimeout(&loaded,9999,5000));
            CHECK(GameAuthority_ConfirmPayout(&loaded,2));
            CHECK(loaded.account.payout_count==3 && loaded.account.payout_value==ratios[i]*3U);
            CHECK(!GameAuthority_PayoutTimeout(&loaded,20000,5000));
        }
        GameAuthority_Init(&s); s.state=GAME_STATE_PAYOUT; s.pending_payout_coins=1;
        CHECK(!GameAuthority_PayoutTimeout(&s,3998U,UINT32_MAX-1000U));
        CHECK(GameAuthority_PayoutTimeout(&s,3999U,UINT32_MAX-1000U));
        puts("PASS payout: shared coin ratio, locked unit, retained remainder, 5s timeout, wraparound, recovery and physical count only");
        GameAuthority_Init(&s); s.state=GAME_STATE_BETTING; s.balance_points=35;
        CHECK(GameAuthority_StartPayout(&s) && s.pending_payout_coins==3 && s.balance_points==5);
        CHECK(GameAuthority_PayoutTimeout(&s,5000,0));
        memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
        GameAuthority_RestoreTimers(&loaded,10000);
        CHECK(loaded.fault_code==2 && loaded.pending_payout_coins==3); /* Never auto-restart an unfinished motor. */
        CHECK(GameAuthority_ConfirmPayout(&loaded,1) && !loaded.fault_code && loaded.pending_payout_coins==2);
        CHECK(GameAuthority_DisplayCredit(&loaded)==25U);
        CHECK(GameAuthority_PayoutTimeout(&loaded,15000,10000));
        CHECK(GameAuthority_StartPayout(&loaded)); /* IN1 acknowledges repair, not a new reservation. */
        CHECK(!loaded.fault_code && loaded.pending_payout_coins==2 && loaded.payout_done==1 && loaded.balance_points==5);
        CHECK(GameAuthority_PayoutTimeout(&loaded,20000,15000));
        CHECK(GameAuthority_ConfirmPayout(&loaded,2));
        CHECK(!loaded.fault_code && loaded.state==GAME_STATE_BETTING && loaded.balance_points==5);
        CHECK(loaded.account.payout_count==3 && loaded.account.payout_value==30 && !loaded.pending_payout_coins);
        CHECK(!GameAuthority_ConfirmPayout(&loaded,1));
        loaded.fault_code=2; /* A completed but latched record from the previous firmware. */
        CHECK(RuntimeStorage_Save(&loaded)); CHECK(RuntimeStorage_Load(&s));
        GameAuthority_RestoreTimers(&s,20000);
        CHECK(!s.fault_code && s.balance_points==5 && s.account.payout_count==3 && !s.pending_payout_coins);
        CHECK(!GameAuthority_StartPayout(&s)); /* No retry may create money or another completed task. */
        s.fault_code=3; GameAuthority_RestoreTimers(&s,25000);
        CHECK(!s.fault_code && GameAuthority_DisplayCredit(&s)==5);
        GameAuthority_Init(&s); s.state=GAME_STATE_BETTING; s.balance_points=70;
        CHECK(GameAuthority_StartPayout(&s) && GameAuthority_DisplayCredit(&s)==70 && !s.account.payout_count);
        { char frame[512];
          CHECK(ProtocolBuilder_FullState(frame,sizeof(frame),&s,100) && strstr(frame,",c=70,"));
          CHECK(MachineProtocol_Account(frame,sizeof(frame),&s) && strstr(frame,"|70|0|7,"));
        }
        CHECK(GameAuthority_ConfirmPayout(&s,1) && GameAuthority_DisplayCredit(&s)==60);
        s.settings.coin_credit_points=100; /* Existing task keeps its locked 10-point unit. */
        CHECK(GameAuthority_ConfirmPayout(&s,1) && GameAuthority_DisplayCredit(&s)==50 && s.account.payout_value==20);
        CHECK(GameAuthority_ConfirmPayout(&s,5) && GameAuthority_DisplayCredit(&s)==0 && s.state==GAME_STATE_IDLE);
        GameAuthority_Init(&s); s.state=GAME_STATE_BETTING; s.balance_points=INT32_MAX-1;
        CHECK(GameAuthority_StartPayout(&s) && !GameAuthority_AddCoin(&s));
        puts("PASS payout exit: first pulse clears fault, 5s re-timeout, IN1 resumes same debt, final pulse exits, legacy debt unchanged");
    }
}
static uint32_t LedgerWord(unsigned offset)
{ uint32_t value; memcpy(&value,eeprom+offset,4); return value; }
static void LedgerPut(unsigned offset,uint32_t value)
{ memcpy(eeprom+offset,&value,4); }
static unsigned NewestMain(void)
{
    unsigned i,best=0; uint32_t seq=0;
    for(i=0;i<10;i++) if(LedgerWord(i*768)==0x33524147U &&
        LedgerWord(i*768+764)==0xc04d1732U && LedgerWord(i*768+12)>seq) {
        best=i*768; seq=LedgerWord(best+12);
    }
    return best;
}
static unsigned MatchingLedger(unsigned main)
{
    return LedgerWord(0x1f20+8)==LedgerWord(main+12)?0x1f20:0x1fa0;
}
static void MakeV14(GameAuthorityState *s)
{
    unsigned main,i;
    memset(eeprom,255,sizeof(eeprom)); cut=-1;
    CHECK(RuntimeStorage_Load(s)); CHECK(RuntimeStorage_Save(s)); main=NewestMain();
    for(i=0;i<10;i++) if(i*768!=main) memset(eeprom+i*768,255,768);
    CHECK(LedgerWord(main+8)==768);
    LedgerPut(main+4,14); LedgerPut(main+760,Crc(eeprom+main,760));
    memset(eeprom+0x1f20,255,96); memset(eeprom+0x1fa0,255,96);
}
static void TestAccountLedger(void)
{
    GameAuthorityState s,next,loaded; AccountData legacy; char frame[180];
    int64_t total,current,expected=0; unsigned i,main,side; int budget;
    const uint32_t rates[]={10,20,30,40,50,60,70,80,90,100};
    CHECK(sizeof(AccountLedger)==64);
    GameAuthority_Init(&s); CHECK(!s.ledger.flags);
    for(i=0;i<10;i++) {
        s.settings.coin_credit_points=rates[i];
        CHECK(GameAuthority_ServiceCredit(&s,1));
        CHECK(GameAuthority_ServiceCredit(&s,0));
        expected+=2520000/rates[i];
    }
    CHECK(s.service_credit_in==1000 && s.service_credit_out==1000);
    CHECK(s.ledger.service_in==expected && s.ledger.service_out==expected);
    CHECK(AccountLedger_Sensors(&s.ledger,3,5));
    CHECK(AccountLedger_Profit(&s.ledger,&total,&current) && total==-50400 && current==-50400);
    CHECK(MachineProtocol_Profit(frame,sizeof(frame),&s) && strstr(frame,"G:v=2,m=0,r=0,u=25200,d=0|-50400|-50400|") && strstr(frame,",k=0,c=3|5,p=3|5"));
    CHECK(!MachineProtocol_Profit(frame,20,&s));
    CHECK(AccountLedger_Report(&s.ledger)); s.account.report_count++;
    CHECK(AccountLedger_Profit(&s.ledger,&total,&current) && total==-50400 && current==0 && s.ledger.reported_profit==-50400);
    CHECK(!s.ledger.service_in && !s.ledger.service_out && !s.ledger.coin_in && !s.ledger.coin_out);
    CHECK(s.ledger.raw_coin_in==75600 && s.ledger.raw_coin_out==126000);
    CHECK(AccountLedger_Report(&s.ledger) && s.ledger.reported_profit==-50400);
    memset(eeprom,255,sizeof(eeprom)); CHECK(RuntimeStorage_Load(&s));
    memset(eeprom+0x1e00,0xa5,256); memset(eeprom+0x1f00,0x3c,28); memset(eeprom+0x1f80,0xc3,28);
    CHECK(RuntimeStorage_Save(&s)); memcpy(saved,eeprom,sizeof(saved));
    next=s; CHECK(GameAuthority_ServiceCredit(&next,1)); CHECK(AccountLedger_Sensors(&next.ledger,2,1));
    CHECK(AccountLedger_Report(&next.ledger)); next.account.report_count++;
    for(budget=0;budget<=900;budget++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        cut=budget; (void)RuntimeStorage_Save(&next); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        CHECK((loaded.balance_points==s.balance_points && !memcmp(&loaded.ledger,&s.ledger,sizeof(s.ledger)) && loaded.account.report_count==s.account.report_count) ||
              (loaded.balance_points==next.balance_points && !memcmp(&loaded.ledger,&next.ledger,sizeof(next.ledger)) && loaded.account.report_count==next.account.report_count));
        CHECK(!memcmp(eeprom+0x1e00,saved+0x1e00,256));
        CHECK(!memcmp(eeprom+0x1f00,saved+0x1f00,28) && !memcmp(eeprom+0x1f80,saved+0x1f80,28));
    }
    memcpy(eeprom,saved,sizeof(saved)); CHECK(RuntimeStorage_Load(&loaded)); CHECK(RuntimeStorage_Save(&next));
    main=NewestMain(); side=MatchingLedger(main); eeprom[side+20]^=1;
    CHECK(!RuntimeStorage_Load(&loaded));
    memcpy(eeprom,saved,sizeof(saved)); CHECK(RuntimeStorage_Load(&loaded)); CHECK(RuntimeStorage_Save(&next));
    main=NewestMain(); eeprom[main+100]^=1; CHECK(!RuntimeStorage_Load(&loaded));
    memcpy(eeprom,saved,sizeof(saved)); CHECK(RuntimeStorage_Load(&loaded)); CHECK(RuntimeStorage_Save(&next));
    main=NewestMain(); side=MatchingLedger(main); memset(eeprom+side,255,88); CHECK(!RuntimeStorage_Load(&loaded));
    memcpy(eeprom,saved,sizeof(saved)); CHECK(RuntimeStorage_Load(&loaded));
    fail_main_readback=1U; CHECK(!RuntimeStorage_Save(&next) && !fail_main_readback);
    loaded=next; CHECK(GameAuthority_ServiceCredit(&next,1));
    cut=1; CHECK(!RuntimeStorage_Save(&next)); cut=-1;
    CHECK(RuntimeStorage_Load(&s)); CHECK(s.balance_points==loaded.balance_points && s.ledger.service_in==loaded.ledger.service_in);
    CHECK(RuntimeStorage_Save(&next)); CHECK(RuntimeStorage_Load(&s)); CHECK(s.balance_points==next.balance_points && s.ledger.service_in==next.ledger.service_in);
    GameAuthority_Init(&s); s.balance_points=321; s.account.coin_in_count=500; s.account.payout_count=123;
    s.account.coin_in_value=7890; s.account.payout_value=2345; s.account.report_coin_in=400; s.account.report_coin_out=100;
    s.account.report_count=7; s.service_credit_in=123456; s.service_credit_out=23456;
    MakeV14(&s); legacy=s.account;
    CHECK(RuntimeStorage_Load(&loaded)); CHECK(loaded.balance_points==321 && !loaded.account.coin_in_count && !loaded.account.report_count);
    CHECK(!loaded.service_credit_in && !loaded.service_credit_out);
    CHECK(!loaded.ledger.flags && !loaded.ledger.service_in && !loaded.ledger.coin_in && !loaded.ledger.coin_out && !loaded.ledger.reported_profit);
    CHECK(!loaded.ledger.raw_coin_in && !loaded.ledger.raw_coin_out);
    CHECK(AccountLedger_Sensors(&loaded.ledger,3,1)); CHECK(GameAuthority_ServiceCredit(&loaded,1));
    CHECK(AccountLedger_Profit(&loaded.ledger,&total,&current) && current==302400);
    CHECK(AccountLedger_Report(&loaded.ledger) && !loaded.ledger.flags);
    CHECK(RuntimeStorage_Save(&loaded)); CHECK(RuntimeStorage_Load(&s));
    CHECK(AccountLedger_Profit(&s.ledger,&total,&current) && total==302400 && !current && !s.ledger.flags);
    CHECK(MachineProtocol_Profit(frame,sizeof(frame),&s) && strstr(frame,",k=0,c=3|1,p=0|0"));
    CHECK(!s.ledger.service_in && !s.ledger.service_out && !s.ledger.coin_in && !s.ledger.coin_out);
    GameAuthority_Init(&s); s.account.coin_in_count=500; s.account.payout_count=123;
    s.account.report_coin_in=400; s.account.report_coin_out=100;
    MakeV14(&s); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(!loaded.ledger.flags && AccountLedger_Profit(&loaded.ledger,&total,&current) && !total && !current && !loaded.ledger.reported_profit);
    CHECK(!loaded.ledger.coin_in && !loaded.ledger.coin_out && !loaded.ledger.raw_coin_in && !loaded.ledger.raw_coin_out);
    GameAuthority_Init(&s); s.ledger.reported_profit=-3553200;
    s.ledger.service_in=69804000; s.ledger.service_out=2822400;
    CHECK(AccountLedger_Sensors(&s.ledger,139,80));
    CHECK(AccountLedger_Profit(&s.ledger,&total,&current) && current==68468400 && total==64915200);
    CHECK(MachineProtocol_Profit(frame,sizeof(frame),&s) && strstr(frame,"d=-3553200|68468400|64915200|69804000|2822400,k=0,c=139|80,p=139|80"));
    CHECK(AccountLedger_Report(&s.ledger) && s.ledger.reported_profit==64915200);
    CHECK(!s.ledger.service_in && !s.ledger.service_out && !s.ledger.coin_in && !s.ledger.coin_out);
    CHECK(s.ledger.raw_coin_in==3502800 && s.ledger.raw_coin_out==2016000);
    CHECK(AccountLedger_Report(&s.ledger) && s.ledger.reported_profit==64915200);
    s.ledger.reported_profit=INT64_MIN;
    CHECK(AccountLedger_Profit(&s.ledger,&total,&current) && total==INT64_MIN && current==0);
    s.ledger.service_out=1; CHECK(!AccountLedger_Report(&s.ledger));
    CHECK(s.ledger.service_out==1 && s.ledger.reported_profit==INT64_MIN);
    GameAuthority_Init(&s); s.account.report_count=UINT32_MAX; s.ledger.reported_profit=INT64_MIN;
    s.ledger.service_in=INT64_MAX; s.ledger.service_out=INT64_MAX;
    s.ledger.coin_in=INT64_MAX/ACCOUNT_UNITS_PER_COIN*ACCOUNT_UNITS_PER_COIN; s.ledger.coin_out=s.ledger.coin_in;
    s.ledger.raw_coin_in=s.ledger.coin_in; s.ledger.raw_coin_out=s.ledger.coin_out;
    { char maximum[256]; CHECK(MachineProtocol_Profit(maximum,sizeof(maximum),&s)); CHECK(strlen(maximum)<256); }
    GameAuthority_Init(&s); CHECK(!s.ledger.flags && !s.ledger.reported_profit);
    s.ledger.coin_in=INT64_MAX; CHECK(!AccountLedger_Sensors(&s.ledger,1,0)); CHECK(s.ledger.coin_in==INT64_MAX);
    s.ledger.service_in=INT64_MAX; CHECK(!AccountLedger_Report(&s.ledger));
    puts("PASS account V16: 901 paired torn writes, unchanged 768 ring/A/audio/lock, V14 unknown-rate migration, exact 25200-unit coins, G flags, report, CRC fail-closed");
}
static void TestUnlockReport(void)
{
    GameAuthorityState base,next,loaded,unchanged; int budget;
    CHECK(sizeof(AccountLedger)==64 && offsetof(AccountLedger,reported_lock)==60);
    GameAuthority_Init(&base); base.ledger.flags=1; base.ledger.reported_profit=-3553200;
    CHECK(GameAuthority_ServiceCredit(&base,1)); CHECK(AccountLedger_Sensors(&base.ledger,3,1));
    base.account.coin_in_count=20; base.account.payout_count=4;
    base.account.coin_in_value=200; base.account.payout_value=40;
    memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Load(&base));
    memcpy(saved,eeprom,sizeof(saved)); next=base;
    CHECK(GameAuthority_ReportUnlock(&next,7,99));
    CHECK(next.ledger.reported_lock==7 && next.account.report_count==1 && next.last_report_request==99);
    CHECK(next.ledger.reported_profit==-3250800 && next.ledger.flags==1);
    CHECK(!next.ledger.service_in && !next.ledger.service_out && !next.ledger.coin_in && !next.ledger.coin_out);
    CHECK(next.account.report_coin_in==20 && next.account.report_coin_out==4 && next.account.report_in_value==200 && next.account.report_out_value==40);
    unchanged=next; CHECK(GameAuthority_ReportUnlock(&next,7,100)); CHECK(!memcmp(&next,&unchanged,sizeof(next)));
    for(budget=0;budget<=900;budget++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        cut=budget; (void)RuntimeStorage_Save(&next); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        CHECK((loaded.ledger.reported_lock==0 && loaded.account.report_count==0 && loaded.ledger.service_in==252000 && loaded.last_report_request==base.last_report_request) ||
              (loaded.ledger.reported_lock==7 && loaded.account.report_count==1 && !loaded.ledger.service_in && loaded.last_report_request==99));
        CHECK(!loaded.ledger.reported_lock || (loaded.account.report_coin_in==20 && loaded.ledger.reported_profit==-3250800));
    }
    CHECK(RuntimeStorage_Save(&next)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(AccountLedger_Sensors(&loaded.ledger,1,0)); unchanged=loaded;
    /* A failed lock write/reboot must not report new flow twice for the same challenge. */
    CHECK(GameAuthority_ReportUnlock(&loaded,7,101)); CHECK(!memcmp(&loaded,&unchanged,sizeof(loaded)));
    CHECK(GameAuthority_ReportUnlock(&loaded,8,102));
    CHECK(loaded.ledger.reported_lock==8 && loaded.account.report_count==2 && loaded.ledger.reported_profit==-3225600 && !loaded.ledger.coin_in);
    loaded.account.report_count=UINT32_MAX; unchanged=loaded;
    CHECK(!GameAuthority_ReportUnlock(&loaded,9,103)); CHECK(!memcmp(&loaded,&unchanged,sizeof(loaded)));
    loaded.account.report_count=2; loaded.ledger.reported_profit=INT64_MAX; loaded.ledger.service_in=1; unchanged=loaded;
    CHECK(!GameAuthority_ReportUnlock(&loaded,9,104)); CHECK(!memcmp(&loaded,&unchanged,sizeof(loaded)));
    puts("PASS unlock reporting: 901 atomic cuts, h6 persisted once, retry/reboot/new flow, old baselines, flags, overflow unchanged");
}
static void TestParameterRevision(void)
{
    GameAuthorityState s,loaded; AccountLedger expected; int64_t money; unsigned main,side,i;
    GameAuthority_Init(&s);
    CHECK(s.settings.coin_credit_points==10 && s.settings.ticket_coins==30 && s.settings.bet_points==10);
    CHECK(GameSettings_Set(&s.settings,21,100) && GameSettings_Validate(&s.settings));
    CHECK(!GameSettings_Set(&s.settings,2,25) && !GameSettings_Set(&s.settings,3,5));
    s.settings.coin_credit_points=30;
    for(i=0;i<3;i++) CHECK(GameAuthority_ServiceCredit(&s,1));
    CHECK(s.ledger.service_in==10*ACCOUNT_UNITS_PER_COIN);
    s.state=GAME_STATE_SETTING;s.setting_index=22;
    CHECK(GameAuthority_SettingAdjustDown(&s) && s.settings.machine_mode==1);
    CHECK(GameAuthority_SettingAdjustDown(&s) && s.settings.machine_mode==0);
    s.state=GAME_STATE_BETTING;
    CHECK(AccountLedger_Sensors(&s.ledger,3,1)); expected=s.ledger;
    memset(eeprom,255,sizeof(eeprom));cut=-1;CHECK(RuntimeStorage_Load(&s));
    main=NewestMain();side=MatchingLedger(main);
    /* Emulate a published V15/cents record without revaluing any historical coins. */
    for(i=0;i<7;i++){memcpy(&money,eeprom+side+16+i*8,8);money/=ACCOUNT_CENTS_SCALE;memcpy(eeprom+side+16+i*8,&money,8);}
    LedgerPut(side+4,2);LedgerPut(side+80,Crc(eeprom+side,80));
    LedgerPut(main+4,15);LedgerPut(main+760,Crc(eeprom+main,760));
    CHECK(RuntimeStorage_Load(&loaded));
    memset(&expected,0,sizeof(expected));
    CHECK(loaded.balance_points==s.balance_points && !memcmp(&loaded.ledger,&expected,sizeof(expected)));
    CHECK(LedgerWord(NewestMain()+4)==19);
    puts("PASS parameter revision: 10..100 coin ratio, 1/10/50 steps, ticket 100/default30, mode wrap, exact thirds, V15 cents migration");
}
static void TestProgressive(void)
{
    GameAuthorityState s,loaded; uint8_t outcome; unsigned i;
    double mean=0.0, survival=1.0;
    for(i=0;i<64;i++) {
        mean+=survival;
        survival*=1.0-WinnerControl_ComboPpm((uint8_t)i)/1000000.0;
        if(i==59) CHECK(survival>0.02686 && survival<0.02687);
    }
    CHECK(WinnerControl_ComboPpm(20)==5000U && WinnerControl_ComboPpm(21)==9000U);
    CHECK(WinnerControl_ComboPpm(63)==177000U && WinnerControl_ComboPpm(64)==180000U && WinnerControl_ComboPpm(255)==180000U);
    mean+=survival/0.18; CHECK(mean>36.4989 && mean<36.4991);
    Setup(&s,115U); WinnerControl_SetRandomSource(Random); sample=1008000U;
    CHECK(WinnerControl_PickRound(&s,&outcome) && outcome<6U);
    s.combo_wait[0]=21;
    CHECK(WinnerControl_PickRound(&s,&outcome) && outcome>=6U);
    s.combo_wait[0]=47; s.combo_wait[1]=91;
    memset(eeprom,255,sizeof(eeprom)); cut=-1;
    CHECK(RuntimeStorage_Save(&s) && RuntimeStorage_Load(&loaded));
    CHECK(loaded.combo_wait[0]==47 && loaded.combo_wait[1]==91);
    CHECK(GameAuthority_PrepareRace(&loaded,1) && loaded.eleven.outcome>=6U);
    CHECK(!loaded.combo_wait[0] && loaded.combo_wait[1]==91);
    printf("PASS progressive mean %.6f, crossover, persistence and reset\n",mean);
}
static void TestNewModels(void)
{
    uint32_t id,i,total,prior; uint64_t award; GameAuthorityState s,loaded;
    static const uint32_t rates[]={9800U,9600U,9500U,9200U,9000U};
    for(id=100U;id<130U;id++) {
        total=0U; award=0U;
        for(i=0U;i<11U;i++) {
            uint8_t a,mask=WinnerControl_OutcomeMask((uint8_t)i); uint32_t w=WinnerControl_Weight(id,(uint8_t)i);
            total+=w;
            for(a=0U;a<6U;a++) if(mask&(1U<<a)) award+=(uint64_t)w*(WinnerControl_TableOdds(id,a)+(a==0U && i>=6U?8U:0U));
        }
        CHECK(total==1000000U && award==(uint64_t)rates[(id-100U)/6U]*600U);
    }
    Setup(&s,115U); memset(s.bets,0,sizeof(s.bets)); s.settings.lion_max_bet=5U; s.settings.other_max_bet=20U;
    CHECK(GameSettings_Validate(&s.settings)); CHECK(!GameAuthority_PlaceAnimalBet(&s,1U));
    CHECK(GameAuthority_PlaceAnimalBet(&s,2U) && s.bets[1]==10U && s.selected_id==2U);
    CHECK(GameAuthority_PlaceAnimalBet(&s,6U) && s.bets[5]==10U && s.selected_id==6U);
    memset(s.bets,0,sizeof(s.bets)); s.settings.multiplier_mode=0U;
    WinnerControl_SetRandomSource(Random); sample=1000000U; CHECK(WinnerControl_NewRound(&s));
    GameAuthority_UpdateOdds(&s); s.settings.acceptor_source=1U;
    prior=calls; CHECK(GameAuthority_PlaceAnimalBet(&s,2U)); CHECK(calls==prior);
    memset(eeprom,255,sizeof(eeprom)); cut=-1; CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.settings.acceptor_source==1U && !memcmp(s.odds,loaded.odds,sizeof(s.odds)) && calls==prior);
    CHECK(loaded.settings.lion_max_bet==5U && loaded.settings.other_max_bet==20U);
    puts("PASS V7: 30 nominal equal-stake RTP tables including bonus, independent caps, six-button bet, random profile persisted without reroll");
    TestProgressive();
}
static void TestModeAccounts(void)
{
    GameAuthorityState s,next,loaded; unsigned main; int budget;
    GameAuthority_Init(&s); s.balance_points=700; s.account.coin_in_count=17;
    s.account.bet_total=123; s.service_credit_in=100;
    s.ledger.service_in=252000; s.statistics.wins[2]=8; s.eleven.counts[2]=8; s.lock_base=11;
    memset(eeprom,255,sizeof(eeprom)); cut=-1;
    CHECK(RuntimeStorage_Load(&s)); CHECK(RuntimeStorage_Save(&s)); memcpy(saved,eeprom,sizeof(saved));
    next=s; next.settings.machine_mode=1; GameAuthority_AccountSync(&next);
    CHECK(!next.account.coin_in_count && !next.ledger.service_in && next.balance_points==700);
    next.account.coin_in_count=29; next.account.bet_total=456; next.ledger.coin_in=next.ledger.raw_coin_in=29*25200;
    next.statistics.wins[0]=9; next.eleven.counts[6]=9; next.clear_host=99; next.clear_epoch=3; next.lock_base=23;
    for(budget=0;budget<=1500;budget++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        cut=budget; (void)RuntimeStorage_Save(&next); cut=-1; CHECK(RuntimeStorage_Load(&loaded));
        if(loaded.settings.machine_mode) {
            CHECK(loaded.account_mode==1 && loaded.account.coin_in_count==29 && loaded.clear_epoch==3 && loaded.lock_base==23);
            GameAuthority_AccountView(&loaded,0); CHECK(loaded.account.coin_in_count==17 && loaded.statistics.wins[2]==8 && loaded.lock_base==11);
        } else CHECK(loaded.account_mode==0 && loaded.account.coin_in_count==17 && !loaded.clear_epoch);
    }
    memcpy(eeprom,saved,sizeof(saved)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(RuntimeStorage_Save(&next)); CHECK(RuntimeStorage_Load(&s));
    GameAuthority_ClearAccount(&s,1); CHECK(!s.account.coin_in_count && s.balance_points==700);
    GameAuthority_AccountView(&s,0); CHECK(s.account.coin_in_count==17 && s.service_credit_in==100 && s.statistics.wins[2]==8);
    GameAuthority_AccountView(&s,1); CHECK(!s.account.coin_in_count && !s.eleven.counts[6]);
    CHECK(RuntimeStorage_Save(&s)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.account_mode==1 && !loaded.account.coin_in_count && loaded.other_account.account.coin_in_count==17);
    /* Newest legacy slot 9 overlaps the future sidecar: migration must bridge first. */
    GameAuthority_Init(&s); s.balance_points=321; s.account.coin_in_count=55;
    memset(eeprom,255,sizeof(eeprom)); CHECK(RuntimeStorage_Load(&s)); main=NewestMain();
    { uint8_t old[768]; memcpy(old,eeprom+main,768);
      memset(eeprom,255,7680); memcpy(eeprom+9*768,old,768);
      LedgerPut(9*768+4,17); LedgerPut(9*768+760,Crc(eeprom+9*768,760)); }
    memcpy(saved,eeprom,sizeof(saved));
    for(budget=0;budget<=2400;budget++) {
        memcpy(eeprom,saved,sizeof(saved)); cut=budget; (void)RuntimeStorage_Load(&loaded); cut=-1;
        CHECK(RuntimeStorage_Load(&loaded)); CHECK(loaded.balance_points==321 && !loaded.account.coin_in_count);
        GameAuthority_AccountView(&loaded,1); CHECK(!loaded.account.coin_in_count);
    }
    puts("PASS V18 mode accounts: 1501 atomic paired writes, 2401 legacy-slot9 migration cuts, independent totals/stats, linked-only clear and restart");
}
static void TestReportSnapshot(void)
{
    uint8_t prefix[32]={0}; char number[9],frame[192]; GameAuthorityState s,before; MachineRequest r;
    { uint32_t magic=0x3144494aU,version=1,model=0x31305241U;
      memcpy(prefix,&magic,4);memcpy(prefix+4,&version,4);memcpy(prefix+8,&model,4); }
    memcpy(prefix+24,"143-003",8);
    CHECK(MachineProtocol_IdentityNumber(number,sizeof(number),prefix) && !strcmp(number,"143003"));
    memcpy(prefix+24,"000-021",8);
    CHECK(MachineProtocol_IdentityNumber(number,sizeof(number),prefix) && !strcmp(number,"000021"));
    memcpy(prefix+24,"143-XYZ",8); CHECK(!MachineProtocol_IdentityNumber(number,sizeof(number),prefix));
    memcpy(prefix+24,"143-003",8); CHECK(MachineProtocol_IdentityNumber(number,sizeof(number),prefix));
    CHECK(MachineProtocol_Parse("REPORT_GET:req=77",&r) && r.type==MC_REPORT_GET && r.req==77);
    CHECK(!MachineProtocol_Parse("REPORT_GET:req=0",&r) && !MachineProtocol_Parse("REPORT_GET:req=77,x=1",&r));
    CHECK(MachineProtocol_Parse("REPORT_CODE:req=78,q=77,value=00000000",&r) && r.type==MC_REPORT_CODE && r.base==77 && r.code==0);
    CHECK(!MachineProtocol_Parse("REPORT_CODE:req=78,q=0,value=1",&r));
    CHECK(!MachineProtocol_Parse("REPORT_CODE:req=78,q=77,value=100000000",&r));
    CHECK(!MachineProtocol_Parse("REPORT_CODE:req=78,q=77,value=1,x=2",&r));
    GameAuthority_Init(&s); s.balance_points=700; s.account.report_count=5;
    s.ledger.reported_profit=100*25200; s.ledger.service_in=3*25200+126; s.ledger.service_out=25200;
    before=s;
    CHECK(MachineProtocol_Report(frame,sizeof(frame),&s,number,1234,1234,77));
    CHECK(strstr(frame,"t=1234,id=143003,a=10201,c=201,n=5,k=00001234") && strlen(frame)<192);
    CHECK(!memcmp(&s,&before,sizeof(s)));
    CHECK(strstr(frame,"P:v=2,alg=2,"));
    s.ledger.service_in=0; s.ledger.service_out=2*25200+126;
    CHECK(MachineProtocol_Report(frame,sizeof(frame),&s,number,1,99999999,78) && strstr(frame,",c=-201,"));
    s.ledger.flags=1; CHECK(!MachineProtocol_Report(frame,sizeof(frame),&s,number,1,1,78));
    puts("PASS report: registered number normalization, leading zeros, strict request, signed cents, rounding, <192-byte read-only snapshot");
}
static void TestReportV2(void)
{
    GameAuthorityState s,copy,recovered; MachineReportChallenge p={100000,143003,7,1234,123456,-1050};
    int64_t all,period; int i;
    CHECK(MachineReport_Calculate(&p)==41122868U);
    p.total_cents=INT64_MIN; p.current_cents=INT64_MAX; CHECK(MachineReport_Calculate(&p)<100000000U);
    GameAuthority_Init(&s); s.balance_points=900;s.bets[1]=10;s.win_remaining_points=200;
    s.ledger.reported_profit=100*25200;s.ledger.service_in=20*25200;s.ledger.service_out=2*25200;
    CHECK(GameAuthority_ReportBegin(&s,3,99));
    CHECK(s.account.report_count==1 && s.ledger.reported_lock==3 && s.ledger.flags==ACCOUNT_REPORT_PENDING && s.last_report_request==99);
    CHECK(s.balance_points==900 && s.bets[1]==10 && s.win_remaining_points==200);
    CHECK(AccountLedger_Profit(&s.ledger,&all,&period) && all==118*25200 && period==0);
    copy=s; CHECK(!GameAuthority_ReportBegin(&s,3,100) && !memcmp(&s,&copy,sizeof(s)));
    memset(eeprom,255,sizeof(eeprom));cut=-1; CHECK(RuntimeStorage_Save(&s));
    CHECK(RuntimeStorage_Load(&recovered) && recovered.ledger.flags==ACCOUNT_REPORT_PENDING && recovered.account.report_count==1);
    memcpy(saved,eeprom,sizeof(saved));
    for(i=0;i<1500;i++) {
        memcpy(eeprom,saved,sizeof(saved));recovered=s;recovered.ledger.flags&=~ACCOUNT_REPORT_PENDING;cut=i;
        (void)RuntimeStorage_Save(&recovered);cut=-1;CHECK(RuntimeStorage_Load(&recovered));
        CHECK(recovered.account.report_count==1 && recovered.ledger.reported_profit==118*25200 &&
            (recovered.ledger.flags==0 || recovered.ledger.flags==ACCOUNT_REPORT_PENDING));
    }
    cut=-1;
    puts("PASS report V2: Java/C vector 41122868, signed extremes, strict code frames, no balance loss, pending recovery and 1500 finalize cuts without duplicate report");
}
static void TestUpgradePayoutFault(void)
{
    GameAuthorityState s,again; AccountLedger ledger; uint64_t count,value;
    GameAuthority_Init(&s);s.balance_points=107;
    CHECK(GameAuthority_StartPayout(&s));CHECK(GameAuthority_ConfirmPayout(&s,3));
    CHECK(GameAuthority_PayoutTimeout(&s,5000,0));
    CHECK(GameAuthority_DisplayCredit(&s)==77);
    ledger=s.ledger;count=s.account.payout_count;value=s.account.payout_value;
    CHECK(GameAuthority_ClearPayoutFaultForUpgrade(&s));
    CHECK(s.balance_points==77 && !s.pending_payout_coins && !s.fault_code && s.state==GAME_STATE_BETTING);
    CHECK(s.account.payout_count==count && s.account.payout_value==value && !memcmp(&s.ledger,&ledger,sizeof(ledger)));
    again=s;CHECK(GameAuthority_ClearPayoutFaultForUpgrade(&s) && !memcmp(&s,&again,sizeof(s)));
    CHECK(GameAuthority_StartPayout(&s) && s.pending_payout_coins==7);
    CHECK(GameAuthority_PayoutTimeout(&s,5000,0) && s.fault_code==2U);
    s.payout_target=0;again=s;CHECK(!GameAuthority_ClearPayoutFaultForUpgrade(&s) && !memcmp(&s,&again,sizeof(s)));
    GameAuthority_Init(&s);s.fault_code=8;again=s;CHECK(GameAuthority_ClearPayoutFaultForUpgrade(&s) && !memcmp(&s,&again,sizeof(s)));
    puts("PASS upgrade payout reset: unpaid escrow refunded once, physical counts/ledger unchanged, motor state idle, fresh timeout retained, corrupt escrow rejected");
}
static void CheckUpgradeAccountsZero(const GameAuthorityState *s)
{
    AccountData account=s->account;ModeAccount other=s->other_account;
    AccountLedger ledger={0};GameStatistics statistics={0};
    account.runtime_seconds=0;other.account.runtime_seconds=0;
    {AccountData zero={0};ModeAccount empty={0};CHECK(!memcmp(&account,&zero,sizeof(zero)) && !memcmp(&other,&empty,sizeof(empty)));}
    CHECK(!memcmp(&s->ledger,&ledger,sizeof(ledger)) && !memcmp(&s->statistics,&statistics,sizeof(statistics)));
    CHECK(!s->balance_points && !GameAuthority_TotalBet(s) && !s->win_remaining_points && !s->committed_award &&
        !s->pending_payout_coins && !s->bonus_points && !s->bonus_display && !s->fault_code && !s->service_credit_in && !s->service_credit_out && !s->lock_base);
    CHECK(!s->reward.pool_points && !s->reward.net_loss_points && !s->eleven.double_paid);
    {unsigned i;for(i=0;i<11;i++)CHECK(!s->eleven.counts[i]);for(i=0;i<6;i++)CHECK(!s->repeat_bets[i] && !s->locked_bets[i]);}
}
static void TestUpgradeAllAccounts(void)
{
    GameAuthorityState s,old,target,r;GameSettings settings;unsigned mode;int i;
    for(mode=0;mode<2;mode++) {
        GameAuthority_Init(&s);s.settings.machine_mode=mode;GameAuthority_AccountSync(&s);settings=s.settings;
        s.balance_points=777;s.bets[0]=10;s.win_remaining_points=50;s.pending_payout_coins=3;s.fault_code=2;
        s.account.coin_in_count=55;s.account.report_count=8;s.account.runtime_seconds=12345;
        s.ledger.service_in=25200;s.ledger.flags=ACCOUNT_REPORT_PENDING;s.statistics.wins[0]=9;s.eleven.counts[6]=3;
        s.service_credit_in=100;s.other_account.account.coin_in_count=60;s.other_account.account.runtime_seconds=6789;
        s.other_account.ledger.service_in=50400;s.other_account.statistics.wins[5]=11;s.other_account.outcomes[2]=4;
        s.reward.pool_points=1000;s.reward.reserve_every_coins=17;s.round_id=99;s.seq=200;s.audio_levels[0]=47;
        GameAuthority_ResetUpgradeAccounts(&s);CheckUpgradeAccountsZero(&s);
        CHECK(!memcmp(&s.settings,&settings,sizeof(settings)) && s.account.runtime_seconds==12345 && s.other_account.account.runtime_seconds==6789);
        CHECK(s.round_id==99 && s.seq==200 && s.audio_levels[0]==47 && s.reward.reserve_every_coins==17 && s.state==GAME_STATE_IDLE);
        old=s;GameAuthority_ResetUpgradeAccounts(&s);CHECK(!memcmp(&s,&old,sizeof(s)));
    }
    GameAuthority_Init(&old);CHECK(GameAuthority_AddCoin(&old));old.other_account.ledger.service_in=25200;
    target=old;GameAuthority_ResetUpgradeAccounts(&target);
    memset(eeprom,255,sizeof(eeprom));cut=-1;CHECK(RuntimeStorage_Save(&old));memcpy(saved,eeprom,sizeof(saved));
    for(i=0;i<1800;i++) {
        memcpy(eeprom,saved,sizeof(saved));cut=-1;CHECK(RuntimeStorage_Load(&r));cut=i;(void)RuntimeStorage_Save(&target);cut=-1;
        CHECK(RuntimeStorage_Load(&r));
        if(r.account.coin_in_count)CHECK(r.account.coin_in_count==1 && r.other_account.ledger.service_in==25200);
        else CheckUpgradeAccountsZero(&r);
    }
    cut=-1;CHECK(RuntimeStorage_Save(&target) && RuntimeStorage_DiscardHistory());
    CHECK(RuntimeStorage_Load(&r));CheckUpgradeAccountsZero(&r);
    CHECK(GameAuthority_AddCoin(&r) && RuntimeStorage_Save(&r) && RuntimeStorage_Load(&s) && s.account.coin_in_count==1);
    puts("PASS upgrade full clear: both account banks, balances/awards/payout/statistics/pools reset; settings/audio/runtime preserved; 1800 atomic cuts; normal reboot retains new money");
}
static void TestAdjustment(void) {
    GameAuthorityState s; uint32_t w[6],base[6],bets[6]={10,10,10,10,10,10};
    unsigned id,i,j,combo; int64_t sum;
    for(id=100;id<130;id++) {
        Setup(&s,id);
        for(i=0;i<6;i++) base[i]=WinnerControl_Weight(id,i);
        for(j=0;j<4;j++) {
            combo=j%2?180000U:5000U;
            memcpy(w,base,sizeof(w)); sum=0;
            WinnerControl_Adjust(&s.settings,bets,10000,j<2?12000:6000,combo,w);
            CHECK(w[0]==base[0]);
            for(i=0;i<6;i++) {
                int64_t diff=(int64_t)w[i]-base[i];
                CHECK(diff>=0 || -diff*10<=3LL*base[i]);
                CHECK(w[i]>0 && llabs(diff)*(1000000-combo)<=50000LL*(1000000-5*WinnerControl_Weight(id,6)));
                sum+=diff;
            }
            CHECK(sum==0);
            CHECK(j<2?w[1]<base[1] && w[5]>base[5]:w[1]>base[1] && w[5]<base[5]);
        }
        memcpy(w,base,sizeof(w));
        WinnerControl_Adjust(&s.settings,bets,10000,s.settings.target_rtp_bp,5000,w);
        CHECK(!memcmp(w,base,sizeof(w)));
        s.settings.return_band_bp=0;
        WinnerControl_Adjust(&s.settings,bets,10000,12000,5000,w);
        CHECK(!memcmp(w,base,sizeof(w)));
    }
    Setup(&s,115U);
    for(i=0;i<6;i++) base[i]=WinnerControl_Weight(115U,i);
    { const uint32_t mixed_bets[6]={0,20,0,0,10,10};
      memcpy(w,base,sizeof(w));
      WinnerControl_Adjust(&s.settings,mixed_bets,10000,9000,5000,w);
      CHECK(w[1]>base[1] && w[2]<base[2] && w[3]<base[3] && w[4]<base[4] && w[5]<base[5]);
      CHECK(base[2]-w[2]>base[4]-w[4]);
    }
    puts("PASS dynamic weights, proportional changes, 30 tables, floor, point cap and budget");
}
int main(int argc,char **argv) {
    TestAdjustment();
    TestUpgradeAllAccounts();
    TestUpgradePayoutFault();
    TestReportV2();
    TestReportSnapshot();
    TestModeAccounts();
    TestNewModels();
    TestAccountLedger();
    TestUnlockReport();
    TestParameterRevision();
    if(argc>1 && !strcmp(argv[1],"--fixtures")) {
        GameAuthorityState s; char b[1025];
        GameAuthority_Init(&s); s.settings.payout_input=s.settings.payout_output=255;
        MachineProtocol_Settings(b,sizeof(b),&s,1); puts(b);
        MachineProtocol_Account(b,sizeof(b),&s); puts(b);
        ProtocolBuilder_FullState(b,sizeof(b),&s,1); puts(b);
        s.balance_points=100; s.state=GAME_STATE_BETTING; s.bets[0]=10; s.balance_points-=10;
        ProtocolBuilder_ShowBetting(b,sizeof(b),&s,2); puts(b);
        s.seq=2; WinnerControl_SetRandomSource(Random); sample=1000000; GameAuthority_PrepareRace(&s,0);
        ProtocolBuilder_ShowRace(b,sizeof(b),&s); puts(b);
        GameAuthority_HandleRaceOver(&s,s.race_seq,s.round_id,0);
        ProtocolBuilder_ShowResult(b,sizeof(b),&s); puts(b);
        return 0;
    }
    {
        GameAuthorityState s; GameSettings next;
        GameAuthority_Init(&s); s.balance_points=1000;
        s.settings.payout_input=s.settings.payout_output=255;
        next=s.settings; next.payout_input=13; next.payout_output=0;
        CHECK(GameSettings_Validate(&next));
        CHECK(!GameSettings_RequiresEmptyBalance(&s.settings,&next));
        next.coin_input=4; next.acceptor_type=1;
        CHECK(GameSettings_Validate(&next) && !GameSettings_RequiresEmptyBalance(&s.settings,&next));
        next.machine_mode=1; next.branch_number=2;
        CHECK(!GameSettings_RequiresEmptyBalance(&s.settings,&next));
        next.payout_unit_points=500; /* Retired setting, not used for new payouts. */
        CHECK(!GameSettings_RequiresEmptyBalance(&s.settings,&next));
        next.coin_credit_points=20;
        CHECK(GameSettings_RequiresEmptyBalance(&s.settings,&next));
        CHECK(s.balance_points==1000 && !s.account.payout_count);
        CHECK(!GameAuthority_StartPayout(&s) && s.balance_points==1000);
        s.settings.payout_input=13; s.settings.payout_output=0;
        CHECK(GameAuthority_StartPayout(&s));
        CHECK(s.pending_payout_coins==100 && s.payout_unit_locked==10 && !s.account.payout_count);
        puts("PASS settings policy: ports/polarity/mode retain funded balance; actual coin-value change still protected");
    }
    {
        WashKeyGesture g={0};
        CHECK(!WashKey_Poll(&g,1,0,100)); CHECK(WashKey_Poll(&g,0,0,200));
        CHECK(!WashKey_Poll(&g,0,0,201));
        CHECK(!WashKey_Poll(&g,1,0,1000)); CHECK(!WashKey_Poll(&g,1,0,1800)); CHECK(!WashKey_Poll(&g,0,0,1900));
        CHECK(!WashKey_Poll(&g,1,0,2000)); CHECK(!WashKey_Poll(&g,1,1,2050)); CHECK(!WashKey_Poll(&g,0,0,2100));
        CHECK(!WashKey_Poll(&g,1,0,3000)); CHECK(!WashKey_Poll(&g,0,1,3100));
        CHECK(!WashKey_Poll(&g,1,0,UINT32_MAX-50U)); CHECK(WashKey_Poll(&g,0,0,49));
        CHECK(!WashKey_Poll(&g,1,0,4000)); CHECK(WashKey_Poll(&g,0,0,4799));
        CHECK(!WashKey_Poll(&g,1,0,5000)); CHECK(!WashKey_Poll(&g,0,0,5800));
        puts("PASS wash gesture: short-release once, long hold/START chord never wash, 800ms boundary and clock wrap");
    }
    {
        GameAuthorityState hold;
        GameAuthority_Init(&hold); hold.state=GAME_STATE_WAIT_RESULT_OVER;
        hold.bonus_active=1U;hold.result_seq=7U;hold.round_id=3U;
        hold.win_remaining_points=100U;hold.balance_points=20U;
        CHECK(GameAuthority_HandleResultOver(&hold,7U,3U));
        hold.result_deadline_tick=4000U;
        CHECK(GameAuthority_StartWinCollect(&hold,1500U));
        CHECK(GameAuthority_FastFinishWinCollect(&hold));
        CHECK(hold.balance_points==120U && !hold.win_remaining_points);
        CHECK(hold.state==GAME_STATE_WIN_WAIT_START);
        CHECK(!GameAuthority_PollWinCollect(&hold,3999U));
        CHECK(GameAuthority_PollWinCollect(&hold,4000U));
        CHECK(hold.state==GAME_STATE_BETTING && hold.balance_points==120U);
        CHECK(!GameAuthority_PollWinCollect(&hold,4001U));
        puts("PASS bonus 3s interactive gate: early collect credits once, next round waits, no frozen input");
    }
    {
        GameAuthorityState noWin,manual,blocked;
        GameAuthority_Init(&noWin);noWin.state=GAME_STATE_WAIT_RESULT_OVER;
        noWin.balance_points=100U;noWin.result_seq=12U;noWin.round_id=9U;
        noWin.repeat_bets[2]=10U;
        CHECK(GameAuthority_HandleResultOver(&noWin,12U,9U));
        CHECK(noWin.state==GAME_STATE_WIN_WAIT_START);
        noWin.result_deadline_tick=4000U;manual=noWin;
        CHECK(!GameAuthority_PollWinCollect(&noWin,3999U));
        CHECK(GameAuthority_PollWinCollect(&noWin,4000U));
        CHECK(noWin.state==GAME_STATE_BETTING && noWin.balance_points==100U && !GameAuthority_TotalBet(&noWin));
        CHECK(GameAuthority_ReturnNoWin(&manual));
        CHECK(manual.state==GAME_STATE_BETTING && manual.balance_points==100U && !GameAuthority_TotalBet(&manual));
        CHECK(manual.repeat_bets[2]==10U && !manual.race_seq);
        CHECK(!GameAuthority_ReturnNoWin(&manual));
        blocked=manual;blocked.state=GAME_STATE_WIN_WAIT_START;blocked.win_total_points=blocked.win_remaining_points=20U;
        CHECK(!GameAuthority_ReturnNoWin(&blocked));
        blocked.win_total_points=blocked.win_remaining_points=0U;blocked.settings.machine_mode=1U;
        CHECK(!GameAuthority_ReturnNoWin(&blocked));
        blocked.settings.machine_mode=0U;blocked.state=GAME_STATE_WAIT_RESULT_OVER;
        CHECK(!GameAuthority_ReturnNoWin(&blocked));
        blocked.state=GAME_STATE_WIN_WAIT_START;blocked.balance_points=0U;
        CHECK(GameAuthority_ReturnNoWin(&blocked) && blocked.state==GAME_STATE_IDLE);
        puts("PASS single no-win: 3s return, START skips once without repeat bet/race, zero-credit idle, winner and linked isolation");
    }
    TestTwoStage(); TestPayout(); TestTwelveKeys(); TestJackpotBonus(); TestV13BonusMigration(); TestLionOnlyBonus(); TestDraws(); TestDoubleHits(); TestStorage(); TestProtocol(); TestRepeatBet(); TestLinkStorage(); TestLinkedSettlementStorage(); TestNonzeroRepeatAndManualCollect(); TestFinishSettingsRecovery(); TestRaceLink(); puts("PASS eleven-outcome and linked tests"); return 0; }
