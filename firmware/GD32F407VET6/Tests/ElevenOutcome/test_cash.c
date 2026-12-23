#include "cash_batch.h"
#include "cash_pulse.h"
#include "cash_steps.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#define CHECK(x) do { if(!(x)) {printf("FAIL cash line %u: %s\n",__LINE__,#x);exit(1);} } while(0)
static uint8_t eeprom[8192],image[8192];
static int cut=-1,read_cut=-1;
static unsigned reads,writes,bytes_written,max_transfer;
static uint32_t clock_ms,write_ms;
uint32_t BoardTimer_Millis(void) { return clock_ms; }
int AT24CS64_ReadBuffer(uint16_t a,uint8_t *p,uint16_t n)
{
    reads++; if(n>max_transfer) max_transfer=n;
    if((uint32_t)a+n>sizeof(eeprom) || read_cut==0) return 1;
    if(read_cut>0) read_cut--;
    memcpy(p,eeprom+a,n); return 0;
}
int AT24CS64_WriteBuffer(uint16_t a,const uint8_t *p,uint16_t n)
{
    clock_ms+=write_ms;
    writes++; if(n>max_transfer) max_transfer=n;
    if((uint32_t)a+n>sizeof(eeprom)) return 1;
    while(n--) { if(cut==0) return 1; if(cut>0) cut--; eeprom[a++]=*p++; bytes_written++; }
    return 0;
}
static uint8_t Step(uint32_t now)
{
    unsigned before=reads+writes; uint8_t r;
    max_transfer=0U; clock_ms=now; r=RuntimeStorage_Poll(now);
    CHECK(reads+writes-before<=1U && max_transfer<=32U);
    return r;
}
static uint8_t Finish(void)
{
    uint8_t r=0; uint32_t now;
    for(now=0;now<10000U && !r;now++) r=Step(now);
    CHECK(r!=0U); return r;
}
static void Seed(GameAuthorityState *s)
{
    cut=read_cut=-1; memset(eeprom,255,sizeof(eeprom)); GameAuthority_Init(s);
    CHECK(RuntimeStorage_Load(s));
    CHECK(GameAuthority_ServiceCredit(s,1U)); CHECK(RuntimeStorage_Save(s));
}
static void TransactionCuts(void)
{
    GameAuthorityState base,next,loaded; unsigned mode,limit,i,read_limit;
    for(mode=0;mode<2;mode++) {
        Seed(&base); memcpy(image,eeprom,sizeof(image)); next=base;
        CHECK(GameAuthority_ServiceCredit(&next,1U));
        CHECK(AccountLedger_Sensors(&next.ledger,1U,0U)); CHECK(GameAuthority_AddCoin(&next));
        if(mode) next.other_account.account.runtime_seconds++;
        bytes_written=reads=0; CHECK(RuntimeStorage_Begin(&next)); CHECK(Finish()==1U);
        limit=bytes_written; read_limit=reads;
        for(i=0;i<=limit;i++) {
            memcpy(eeprom,image,sizeof(image)); cut=read_cut=-1; CHECK(RuntimeStorage_Load(&loaded));
            CHECK(RuntimeStorage_Begin(&next)); cut=(int)i;
            (void)Finish(); cut=-1; CHECK(!RuntimeStorage_Busy()); CHECK(RuntimeStorage_Load(&loaded));
            CHECK(loaded.balance_points==base.balance_points || loaded.balance_points==next.balance_points);
            if(loaded.balance_points==next.balance_points) {
                CHECK(loaded.service_credit_in==next.service_credit_in);
                CHECK(!memcmp(&loaded.ledger,&next.ledger,sizeof(next.ledger)));
                CHECK(loaded.other_account.account.runtime_seconds==next.other_account.account.runtime_seconds);
            } else {
                CHECK(loaded.service_credit_in==base.service_credit_in);
                CHECK(!memcmp(&loaded.ledger,&base.ledger,sizeof(base.ledger)));
            }
        }
        for(i=0;i<read_limit;i++) {
            memcpy(eeprom,image,sizeof(image)); cut=read_cut=-1; CHECK(RuntimeStorage_Load(&loaded));
            CHECK(RuntimeStorage_Begin(&next)); read_cut=(int)i; CHECK(Finish()==2U); read_cut=-1;
            CHECK(!RuntimeStorage_Begin(&next));
            CHECK(RuntimeStorage_Save(&next)); CHECK(RuntimeStorage_Load(&loaded));
            CHECK(loaded.balance_points==next.balance_points && loaded.service_credit_in==next.service_credit_in);
            CHECK(!memcmp(&loaded.ledger,&next.ledger,sizeof(next.ledger)));
        }
        printf("PASS cash async mode=%u: %u byte cuts, %u read failures, <=32 bytes/one I2C operation per poll\n",mode,limit+1U,read_limit);
    }
}
static void Burst(void)
{
    GameAuthorityState state,loaded; CashBatch b; uint32_t now; unsigned i,published=0,presses=0;
    Seed(&state); memset(&b,0,sizeof(b));
    for(i=0;i<50;i++) { CHECK(GameAuthority_ServiceCredit(CashBatch_Edit(&b,&state),1)); CashBatch_Accept(&b,CASH_SERVICE); }
    CHECK(CashBatch_Poll(&b,0)==0 && b.busy); CHECK(state.balance_points==100U);
    CHECK(CashBatch_Display(&b,&state)->balance_points==5100U);
    CHECK(!RuntimeStorage_Save(&state) && !RuntimeStorage_Load(&loaded) && !RuntimeStorage_DiscardHistory());
    for(i=0;i<50;i++) { CHECK(GameAuthority_ServiceCredit(CashBatch_Edit(&b,&state),1)); CashBatch_Accept(&b,CASH_SERVICE); }
    for(i=0;i<20;i++) { CHECK(GameAuthority_ServiceCredit(CashBatch_Edit(&b,&state),0)); CashBatch_Accept(&b,CASH_SERVICE); }
    for(i=0;i<10;i++) {
        CHECK(AccountLedger_Sensors(&b.draft.ledger,1,0) && GameAuthority_AddCoin(&b.draft));
        CashBatch_Accept(&b,CASH_COIN);
    }
    for(now=1;now<10000 && CashBatch_Pending(&b);now++) {
        unsigned before=reads+writes; uint8_t r;
        clock_ms=now; r=CashBatch_Poll(&b,now);
        CHECK(reads+writes-before<=1U); presses++;
        CHECK(r!=2U); if(r==1U) {state=b.flight;published++;if(published==1U) {
            CHECK(state.balance_points==5100U);
            CHECK(CashBatch_Display(&b,&state)->balance_points==8200U);
        }}
    }
    CHECK(!CashBatch_Pending(&b) && published==2U && presses>100U);
    CHECK(state.balance_points==8200U && state.account.coin_in_count==10U);
    CHECK(state.service_credit_in==10100U && state.service_credit_out==2000U);
    CHECK(RuntimeStorage_Load(&loaded) && loaded.balance_points==state.balance_points);
    CHECK(!memcmp(&loaded.ledger,&state.ledger,sizeof(state.ledger)));
    puts("PASS 120 service presses + 10 coin pulses: two verified batches, immutable flight, no lost input or stale balance rollback");
    CHECK(GameAuthority_StartPayout(CashBatch_Edit(&b,&state))); CashBatch_Accept(&b,CASH_START);
    CHECK(CashBatch_Display(&b,&state)==&state);
    CHECK(!CashBatch_MotorAllowed(&b,&state)); /* No motor before the payout request is durable. */
    for(now=0;CashBatch_Pending(&b) && now<10000;now++) {
        uint8_t r; clock_ms=now; r=CashBatch_Poll(&b,now); CHECK(r!=2); if(r==1)state=b.flight;
    }
    for(i=0;i<820;i++) {
        CHECK(CashBatch_MotorAllowed(&b,&state));
        GameAuthorityState *s=CashBatch_Edit(&b,&state);
        CHECK(AccountLedger_Sensors(&s->ledger,0,1)); CHECK(GameAuthority_ConfirmPayout(s,1));
        CashBatch_Accept(&b,CASH_PULSE);
        {uint8_t r;clock_ms=now;r=CashBatch_Poll(&b,now++);CHECK(r!=2);if(r==1)state=b.flight;}
    }
    CHECK(!CashBatch_MotorAllowed(&b,&state)); /* Last physical pulse stops output before storage finishes. */
    for(i=0;CashBatch_Pending(&b) && i<10000;i++) {
        uint8_t r;clock_ms=now;r=CashBatch_Poll(&b,now++);CHECK(r!=2);if(r==1)state=b.flight;
    }
    CHECK(!CashBatch_Pending(&b) && !state.pending_payout_coins && !state.balance_points);
    CHECK(state.account.payout_count==820U && state.payout_done==820U);
    CHECK(RuntimeStorage_Load(&loaded) && loaded.account.payout_count==820U && !loaded.pending_payout_coins);
    puts("PASS 820 payout pulses during writes: exact remaining credit, zero completion and durable recovery");
    {
        GameAuthorityState retry; memset(&b,0,sizeof(b));
        GameAuthority_Init(&state); state.balance_points=50U;
        CHECK(GameAuthority_StartPayout(&state)); CHECK(GameAuthority_PayoutTimeout(&state,5000U,0U));
        CHECK(!CashBatch_MotorAllowed(&b,&state));
        retry=state; CHECK(GameAuthority_ConfirmPayout(&retry,1U));
        b.draft=retry; CashBatch_Accept(&b,CASH_PULSE);
        CHECK(!CashBatch_MotorAllowed(&b,&state));
        state=retry; memset(&b,0,sizeof(b)); CHECK(CashBatch_MotorAllowed(&b,&state));
        CHECK(!GameAuthority_PayoutTimeout(&state,9999U,5000U));
        CHECK(GameAuthority_PayoutTimeout(&state,10000U,5000U));
        CHECK(!CashBatch_MotorAllowed(&b,&state));
    }
    puts("PASS motor: durable start, uninterrupted ordinary saves, immediate final-pulse stop, fault/pulse recovery and exact 5s timeout");
}
static void RetryAndWrap(void)
{
    GameAuthorityState state,loaded; CashBatch b; uint32_t tick; uint8_t r=0;
    Seed(&state); memset(&b,0,sizeof(b));
    CHECK(GameAuthority_ServiceCredit(CashBatch_Edit(&b,&state),1)); CashBatch_Accept(&b,CASH_SERVICE);
    CHECK(!CashBatch_Poll(&b,0));
    CHECK(GameAuthority_ServiceCredit(CashBatch_Edit(&b,&state),1)); CashBatch_Accept(&b,CASH_SERVICE);
    cut=0;
    for(tick=1;tick<1000 && !r;tick++) { clock_ms=tick; r=CashBatch_Poll(&b,tick); }
    CHECK(r==2 && b.dirty && !b.busy && state.balance_points==100U && b.draft.balance_points==300U);
    cut=-1; CHECK(RuntimeStorage_Save(&b.draft)); CHECK(RuntimeStorage_Load(&loaded));
    CHECK(loaded.balance_points==300U && loaded.service_credit_in==300U);
    state=loaded; CHECK(GameAuthority_ServiceCredit(&state,1)); CHECK(RuntimeStorage_Begin(&state));
    r=0;
    for(tick=0;tick<10000 && !r;tick++) r=Step(UINT32_MAX-30U+tick);
    CHECK(r==1U && RuntimeStorage_Load(&loaded) && loaded.balance_points==400U);
    puts("PASS failure retains newer queued money, synchronous retry is idempotent, async page waits survive timer wrap");
}
static void EdgeFilter(void)
{
    CashPulse coin={0},payout={0}; uint32_t t;
    CashPulse_Reset(&coin,0U);
    for(t=0;t<45U;t++) CashPulse_Poll(&coin,1U,t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    CHECK(!coin.count); /* A held input at startup isn't a coin. */
    for(;t<80U;t++) CashPulse_Poll(&coin,0U,t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    CashPulse_Poll(&coin,1U,t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    CHECK(COIN_ACTIVE_MS==8U && COIN_IDLE_MS==8U);
    CashPulse_Poll(&coin,1U,t+COIN_ACTIVE_MS-1U,COIN_ACTIVE_MS,COIN_IDLE_MS,1U); CHECK(!coin.count);
    CashPulse_Poll(&coin,1U,t+COIN_ACTIVE_MS,COIN_ACTIVE_MS,COIN_IDLE_MS,1U); CHECK(coin.count==1U);
    for(t=100U;t<340U;t++)
        CashPulse_Poll(&coin,(uint8_t)((t%8U)>=4U),t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    CHECK(coin.count==1U);
    for(t=340U;t<380U;t++) CashPulse_Poll(&coin,0U,t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    for(;t<400U;t++) CashPulse_Poll(&coin,1U,t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    CHECK(coin.count==2U);
    for(t=416U;t<576U;t++)
        CashPulse_Poll(&coin,(uint8_t)(t%16U>=8U),t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    CashPulse_Poll(&coin,0U,t,COIN_ACTIVE_MS,COIN_IDLE_MS,1U);
    CHECK(coin.count==12U); /* Ten short, separate pulses, with no hold repeat. */
    CHECK(PAYOUT_ACTIVE_MS==COIN_ACTIVE_MS && PAYOUT_IDLE_MS==COIN_IDLE_MS);
    CashPulse_Reset(&payout,UINT32_MAX-10U);
    for(t=0U;t<=PAYOUT_IDLE_MS;t++)
        CashPulse_Poll(&payout,0U,UINT32_MAX-10U+t,PAYOUT_ACTIVE_MS,PAYOUT_IDLE_MS,0U);
    for(t=12U;t<80U;t++) CashPulse_Poll(&payout,1U,t,PAYOUT_ACTIVE_MS,PAYOUT_IDLE_MS,0U);
    CHECK(!payout.count);
    for(t=80U;t<80U+PAYOUT_IDLE_MS;t++)
        CashPulse_Poll(&payout,0U,t,PAYOUT_ACTIVE_MS,PAYOUT_IDLE_MS,0U);
    CHECK(!payout.count);
    CashPulse_Poll(&payout,0U,t,PAYOUT_ACTIVE_MS,PAYOUT_IDLE_MS,0U);
    CHECK(payout.count==1U);
    for(t=128U;t<=296U;t++)
        CashPulse_Poll(&payout,(uint8_t)(t<288U && t%16U>=8U),t,PAYOUT_ACTIVE_MS,PAYOUT_IDLE_MS,0U);
    CHECK(payout.count==11U);
    puts("PASS coin leading edge, stable rearm, startup held input and bounce; payout trailing edge and timer wrap");
}
static void SharedCashKeyEdges(void)
{
    InputEdge key;
    CashPulse coin={0},payout={0};
    uint32_t press=0U,release=0U,t;
    InputEdge_Reset(&key,1U,0U);
    CashPulse_Reset(&coin,0U);
    CashPulse_Reset(&payout,0U);
    for(t=0U;t<750U;t++) {
        uint8_t raw=(uint8_t)(t<700U && t%70U>=35U);
        uint8_t event=InputEdge_Poll(&key,raw,t,30U,30U);
        if(event==INPUT_EDGE_PRESS) press++;
        if(event==INPUT_EDGE_RELEASE && t>=70U) release++;
        CashPulse_Poll(&coin,raw,t,30U,30U,1U);
        CashPulse_Poll(&payout,raw,t,30U,30U,0U);
        CHECK(coin.count==press && payout.count==release);
    }
    CHECK(press==10U && release==10U);
    puts("PASS shared key filter: identical press and release edges for keys and counters");
}
static void StopTiming(void)
{
    GameAuthorityState s;
    unsigned before,prior_writes; uint32_t t;
    Seed(&s); CHECK(GameAuthority_ServiceCredit(&s,1));
    CHECK(RuntimeStorage_Begin(&s)); write_ms=4U;
    prior_writes=writes;
    for(t=80U;t<100U && writes==prior_writes;t++) CHECK(!Step(t));
    CHECK(writes==prior_writes+1U);
    before=reads+writes; t=clock_ms;
    for(uint32_t i=0;i<6U;i++) { CHECK(!Step(t+i)); CHECK(reads+writes==before); }
    CHECK(!Step(t+6U) && reads+writes==before+1U);
    write_ms=0U;
    for(t=120U;RuntimeStorage_Busy() && t<3000U;t++) CHECK(Step(t)!=2U);
    CHECK(!RuntimeStorage_Busy());
    puts("PASS EEPROM waits six ticks after STOP, not after transaction start");
}
static void DisplaySteps(void)
{
    CashSteps q={0}; uint32_t value,i,now=UINT32_MAX-20U;
    const uint32_t expected[]={10U,20U,30U,130U,30U,20U,10U,0U};
    CashSteps_Add(&q,0U,20U,10U,now); CashSteps_Add(&q,20U,30U,10U,now);
    CashSteps_Add(&q,30U,130U,100U,now); CashSteps_Add(&q,130U,30U,100U,now);
    CashSteps_Add(&q,30U,0U,10U,now);
    for(i=0;i<sizeof(expected)/sizeof(expected[0]);i++) {
        CHECK(CashSteps_Next(&q,now,&value) && value==expected[i]);
        CHECK(CashSteps_Next(&q,now,&value) && value==expected[i]); /* UART backpressure. */
        CashSteps_Sent(&q,value,now);
        CHECK(!CashSteps_Next(&q,now+39U,&value)); now+=40U;
    }
    CHECK(!q.count);
    CashSteps_Add(&q,0U,30U,30U,now); CHECK(CashSteps_Next(&q,now,&value) && value==30U);
    CashSteps_Reset(&q); CHECK(!CashSteps_Next(&q,now,&value));
    puts("PASS display steps: 10 per coin, configured 30, service +/-100, ordered opposite inputs and UART backpressure");
}
int main(void) { EdgeFilter(); SharedCashKeyEdges(); StopTiming(); DisplaySteps(); TransactionCuts(); Burst(); RetryAndWrap(); return 0; }
