#include "game_authority.h"
#include "app_main.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define T(x) do { if(!(x)) { printf("ATTRACT FAIL %d %s\n",__LINE__,#x); exit(1); } } while(0)
#define STANDBY_RESTART_DELAY_MS 20000U
#define STANDBY_RESULT_HOLD_MS 3000U
#define STANDBY_RACE_TIMEOUT_GRACE_MS 5000U
#define STANDBY_RESULT_TIMEOUT_GRACE_MS 4000U
typedef struct { unsigned locked; } MachineLockStatus;
static GameAuthorityState game;
static uint8_t ready,lock_storage_ok,storage_ok,pending_save,standby_was_eligible,standby_winner,standby_scene,fake_locked;
static StandbyAnimationState standby_state;
static uint32_t tick,standby_seq,standby_round,standby_deadline,standby_restart_tick,standby_rng,standby_animal_tick,standby_status_tick;
static char tx[1025],last[1025];
uint32_t BoardTimer_Millis(void) { return tick; }
uint32_t GameAuthority_NextSequence(GameAuthorityState *s) { return ++s->seq; }
uint32_t GameAuthority_TotalBet(const GameAuthorityState *s) { unsigned i; uint32_t n=0; for(i=0;i<6;i++) n+=s->bets[i]; return n; }
static void MachineLock_GetStatus(MachineLockStatus *s) { s->locked=fake_locked; }
static uint8_t Send(uint8_t ok) { if(ok) strcpy(last,tx); return ok; }
static uint8_t ProtocolBuilder_ShowDemoRace(char *b,size_t n,const GameAuthorityState *s,uint32_t seq,uint32_t round,uint8_t winner,uint32_t duration)
{ (void)s;(void)seq;(void)round;(void)winner;(void)duration; snprintf(b,n,"DEMO_RACE"); return 1; }
static uint8_t ProtocolBuilder_ShowDemoResult(char *b,size_t n,const GameAuthorityState *s,uint32_t seq,uint32_t round,uint8_t winner,uint32_t duration)
{ (void)s;(void)seq;(void)round;(void)winner;(void)duration; snprintf(b,n,"DEMO_RESULT"); return 1; }
#include "standby_under_test.inc"
static void reset(uint32_t now)
{
    memset(&game,0,sizeof(game)); game.settings.race_duration_ms=15000;
    ready=lock_storage_ok=storage_ok=1; pending_save=fake_locked=standby_was_eligible=0;
    standby_state=STANDBY_ANIMATION_OFF; standby_rng=12345; standby_seq=standby_round=0;
    tick=now; standby_restart_tick=now+20000U; last[0]=0;
}
int main(void)
{
    uint8_t animal,scene;
    reset(100); StandbyStartContinue(tick);
    T(standby_state==STANDBY_ANIMATION_CONTINUE && strstr(last,"p=1,left=10000"));
    tick=1100; StandbyPoll(tick); T(strstr(last,"p=1,left=9000"));
    tick=9100; StandbyPoll(tick); T(strstr(last,"p=1,left=1000"));
    tick=10100; StandbyPoll(tick); T(standby_state==STANDBY_ANIMATION_SHOWCASE);
    scene=standby_scene; animal=standby_winner; T(scene<3 && animal>=1 && animal<=6);
    tick=13099; StandbyPoll(tick); T(standby_winner==animal);
    tick=13100; StandbyPoll(tick); T(standby_winner!=animal && standby_scene==scene); animal=standby_winner;
    tick=16100; StandbyPoll(tick); T(standby_winner!=animal); animal=standby_winner;
    tick=19100; StandbyPoll(tick); T(standby_winner!=animal);
    tick=20099; StandbyPoll(tick); T(standby_state==STANDBY_ANIMATION_SHOWCASE);
    tick=20100; StandbyPoll(tick); T(standby_state==STANDBY_ANIMATION_RACE && !strcmp(last,"DEMO_RACE"));
    game.balance_points=10; game.state=GAME_STATE_BETTING; StandbyPoll(++tick);
    T(standby_state==STANDBY_ANIMATION_OFF && strstr(last,"p=0") && game.balance_points==10 && game.account.rounds==0);
    reset(0); StandbyPoll(0); tick=19999; StandbyPoll(tick); T(standby_state==STANDBY_ANIMATION_OFF);
    tick=20000; StandbyPoll(tick); T(standby_state==STANDBY_ANIMATION_SHOWCASE);
    reset(0); game.settings.machine_mode=1; StandbyStartContinue(0); T(standby_state==STANDBY_ANIMATION_OFF);
    reset(0); game.balance_points=5; game.state=GAME_STATE_BETTING; StandbyStartContinue(0); T(standby_state==STANDBY_ANIMATION_OFF && game.balance_points==5);
    reset(0); game.fault_code=2; StandbyStartContinue(0); T(standby_state==STANDBY_ANIMATION_OFF);
    reset(0); StandbyStartContinue(0); tick=2000; StandbySend(); T(strstr(last,"p=1,left=8000"));
    game.state=GAME_STATE_SETTING; StandbyPoll(++tick); T(standby_state==STANDBY_ANIMATION_OFF);
    reset(0xfffff000U); StandbyStartContinue(tick); tick+=10000U; StandbyPoll(tick); T(standby_state==STANDBY_ANIMATION_SHOWCASE);
    T(game.account.rounds==0 && game.account.coin_in_count==0);
    puts("PASS actual MCU attract functions: 10s continue, 3s animals/10s showcase, demo, coin exit, reconnect, fault, remainder, linked mode and timer wrap");
    return 0;
}
