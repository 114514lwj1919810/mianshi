#include "race_audio.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t tick,until[74],stopped[74];
static unsigned played[1024],n,stages[32],reports;
static uint32_t played_at[1024];
uint32_t AudioTest_Now(void) { return tick; }
uint8_t WinnerControl_Draw(uint32_t total,uint32_t *draw) { *draw=0; return total!=0; }
uint8_t mixer_init(void) { return 0; }
void mixer_set_volume(const uint8_t levels[4]) { for(unsigned i=0;i<4;i++) assert(levels[i]<=100); }
uint8_t mixer_trigger(uint8_t id) { assert(n<1024); played_at[n]=tick; played[n++]=id; until[id]=id==1U?UINT32_MAX:tick+(id==13?4000:100); return 0; }
uint8_t mixer_track_busy(uint8_t id) { return tick<until[id]; }
uint32_t mixer_track_duration_ms(uint8_t id) { return id==13U?4000U:100U; }
void mixer_stop(uint8_t id) { until[id]=0; stopped[id]++; }
void mixer_stop_all(void) { memset(until,0,sizeof(until)); }
static void Notify(const char *line) {
    unsigned long seq,round,normal; unsigned stage;
    assert(sscanf(line,"AUDIO_STATE:seq=%lu,round=%lu,normal=%lu,stage=%u",&seq,&round,&normal,&stage)==4);
    assert(reports<32); stages[reports++]=stage;
}
static void Poll(unsigned ms) { for(unsigned i=0;i<ms;i+=10) { tick+=10; RaceAudio_Poll(); } }
int main(void) {
    GameAuthorityState s; memset(&s,0,sizeof(s));
    RaceAudio_SetNotify(Notify); RaceAudio_Key(43); assert(n==0);
    RaceAudio_SetLinked(1); RaceAudio_Poll();
    s.state=GAME_STATE_WAIT_RACE_OVER; s.race_seq=17; s.round_id=1; s.winner_id=1;
    s.reward.partner_id=2; s.bonus_active=1; s.bonus_points=100; s.committed_award=580;
    s.locked_bets[0]=s.locked_bets[1]=10U;
    s.race_deadline_tick=30000; s.settings.race_duration_ms=15000;
    RaceAudio_Sync(&s,0,0); RaceAudio_Result(1,17,1,2); RaceAudio_Result(1,17,1,2); Poll(950);
    assert(n==2 && played[0]==29 && played[1]==13); /* Never skip the audible start. */
    Poll(4500);
    const unsigned expected[]={29,13,67,32,21,64,32,54,61,12};
    assert(n==10); for(unsigned i=0;i<10;i++) assert(played[i]==expected[i]);
    assert(played_at[2]==played_at[1]+3000U); /* Name and following sounds advance by exactly 1s. */
    assert(played_at[3]==played_at[2]+100U && played_at[4]==played_at[3]+100U);
    assert(stages[0]==0 && stages[1]==1 && stages[2]==2);
    assert(RaceAudio_Command("AUDIO_EVENT:seq=17,round=1,id=4,v=0",17,1));
    assert(played[10]==32); assert(stages[reports-1]==3);
    RaceAudio_Command("AUDIO_EVENT:seq=17,round=1,id=4,v=0",17,1); assert(n==11);
    s.state=GAME_STATE_WAIT_RESULT_OVER; RaceAudio_Sync(&s,tick,0);
    assert(played[n-1]==5);
    s.state=GAME_STATE_BETTING; RaceAudio_Sync(&s,tick,0);
    assert(played[n-1]==6); /* Starting-line music differs from the finish. */
    Poll(10); assert(played[n-1]==51); /* Whistle belongs to return-to-line, not START. */
    { unsigned same=n; RaceAudio_Sync(&s,tick,0); RaceAudio_Sync(&s,tick,0); assert(n==same); }
    s.settings.machine_mode=1; s.link.phase=1; s.link.round=9;
    unsigned start=n;
    for(int second=6;second>=0;second--) for(unsigned i=0;i<8;i++) RaceAudio_Sync(&s,tick,second*1000);
    assert(n-start==4); for(unsigned i=start;i<n;i++) assert(played[i]==27);
    s.state=GAME_STATE_WIN_COLLECTING; s.win_remaining_points=100; s.collect_seq=1;
    RaceAudio_Sync(&s,tick,0); RaceAudio_FastCollect();
    s.win_remaining_points=0; s.collect_seq=2; start=n; RaceAudio_Sync(&s,tick,0); Poll(200);
    unsigned beeps=0; for(unsigned i=start;i<n;i++) if(played[i]==32) beeps++; assert(beeps==1);
    s.settings.coin_credit_points=10; s.settings.machine_mode=0;
    s.state=GAME_STATE_WIN_COLLECTING; s.win_remaining_points=100; s.collect_seq=10;
    RaceAudio_Sync(&s,tick,0); start=n;
    s.win_remaining_points=95; s.collect_seq++; RaceAudio_Sync(&s,tick,0); Poll(100);
    beeps=0; for(unsigned i=start;i<n;i++) if(played[i]==32) beeps++; assert(beeps==1);
    s.win_remaining_points=90; s.collect_seq++; RaceAudio_Sync(&s,tick,0); Poll(100);
    beeps=0; for(unsigned i=start;i<n;i++) if(played[i]==32) beeps++; assert(beeps==2);
    Poll(800); beeps=0; for(unsigned i=start;i<n;i++) if(played[i]==32) beeps++; assert(beeps==10);
    /* Simulate an EEPROM save: no main Poll, only its audio-service callback. */
    for(unsigned i=0;i<100;i++) { tick+=10; RaceAudio_Refill(); }
    beeps=0; for(unsigned i=start;i<n;i++) if(played[i]==32) beeps++; assert(beeps==20);
    { uint32_t previous=0; for(unsigned i=start;i<n;i++) if(played[i]==32) {
        if(previous) assert(played_at[i]-previous==100U);
        previous=played_at[i];
    } }
    s.state=GAME_STATE_BETTING; RaceAudio_Sync(&s,tick,0);
    s.round_id=2; s.race_seq=18; s.state=GAME_STATE_WAIT_RACE_OVER;
    s.bonus_active=0; s.committed_award=0; RaceAudio_Sync(&s,tick,0);
    start=n; RaceAudio_Result(2,18,2,0); Poll(5200);
    assert(n-start==5 && played[start]==29 && played[start+1]==13 && played[start+2]==64 && played[start+3]==32 && played[start+4]==54);
    s.state=GAME_STATE_WAIT_RESULT_OVER; s.win_total_points=s.win_remaining_points=0;
    RaceAudio_Sync(&s,tick,0); assert(played[n-1]==5);
    s.state=GAME_STATE_BETTING; RaceAudio_Sync(&s,tick,0); assert(played[n-1]==6);
    for(unsigned missed=0;missed<2;missed++) {
        s.state=GAME_STATE_BETTING; RaceAudio_Sync(&s,tick,0);
        s.round_id=3+missed; s.race_seq=19+missed; s.state=GAME_STATE_WAIT_RACE_OVER;
        s.bonus_active=1; s.bonus_points=0; s.committed_award=missed?240:0; s.reward.partner_id=2;
        RaceAudio_Sync(&s,tick,0); start=n; RaceAudio_Result(s.round_id,s.race_seq,1,2); Poll(5500);
        unsigned congratulations=1024,rain=1024;
        for(unsigned i=start;i<n;i++) { if(played[i]==61) congratulations=i; if(played[i]==12) rain=i; }
        assert(congratulations<rain && rain<1024 && stages[reports-1]==2);
        char command[100]; snprintf(command,sizeof(command),"AUDIO_EVENT:seq=%u,round=%u,id=4,v=0",s.race_seq,s.round_id);
        RaceAudio_Command(command,s.race_seq,s.round_id); assert(stages[reports-1]==3);
    }
    puts("PASS zero-bonus/no-hit and partner-only rounds still play congratulations, rain and completion");
    s.state=GAME_STATE_WIN_COLLECTING; s.win_remaining_points=100; s.round_id=7;
    RaceAudio_Sync(&s,tick,0); start=n;
    RaceAudio_SetPaused(1); Poll(30000); RaceAudio_Refill(); assert(n==start);
    RaceAudio_SetPaused(0); Poll(100); assert(n>start);
    puts("PASS global audio pause preserves collection playback across 30 seconds");
    for(unsigned mask=0;mask<4;mask++) {
        reports=0;s.state=GAME_STATE_BETTING;RaceAudio_Sync(&s,tick,0);
        s.round_id=20U+mask;s.race_seq=40U+mask;s.state=GAME_STATE_WAIT_RACE_OVER;
        s.bonus_active=1;s.bonus_points=0;s.committed_award=0;
        memset(s.locked_bets,0,sizeof(s.locked_bets));
        s.locked_bets[0]=(mask&1U)?10U:0U;s.locked_bets[1]=(mask&2U)?10U:0U;
        s.race_deadline_tick=tick+s.settings.race_duration_ms+5000U+13296U;
        RaceAudio_Sync(&s,tick,0);start=n;RaceAudio_Result(s.round_id,s.race_seq,1,2);Poll(5500);
        unsigned dings=0,namesSeen=0,callsSeen=0;
        for(unsigned i=start;i<n;i++) { if(played[i]==32) dings++;if(played[i]==67 || played[i]==64) namesSeen++;if(played[i]==21 || played[i]==54) callsSeen++; }
        assert(dings==((mask&1U)!=0)+((mask&2U)!=0));assert(namesSeen==2 && callsSeen==2);
        char command[100];snprintf(command,sizeof(command),"AUDIO_EVENT:seq=%u,round=%u,id=4,v=0",s.race_seq,s.round_id);
        RaceAudio_Command(command,s.race_seq,s.round_id);
    }
    puts("PASS winner dings: none/lion-only/partner-only/both; each name and animal call preserved");
    reports=0;s.state=GAME_STATE_BETTING;RaceAudio_Sync(&s,tick,0);
    s.round_id=30;s.race_seq=50;s.state=GAME_STATE_WAIT_RACE_OVER;s.bonus_active=1;
    s.race_deadline_tick=tick+s.settings.race_duration_ms+5000U+13296U;
    RaceAudio_Sync(&s,tick,0);
    RaceAudio_Command("AUDIO_EVENT:seq=50,round=30,id=1,v=0",50,30);
    assert(mixer_track_busy(1));Poll(7000);
    RaceAudio_Command("AUDIO_EVENT:seq=50,round=30,id=2,v=0",50,30);
    assert(mixer_track_busy(1));
    tick=s.race_deadline_tick-s.settings.race_duration_ms-5000U;
    RaceAudio_Sync(&s,tick,0);assert(!mixer_track_busy(1) && !mixer_track_busy(11));
    puts("PASS fireworks remain through return, reject early stop, stop at exact race start");
    {
        unsigned before=n,stops=stopped[21];
        assert(RaceAudio_Command("PROP_AUDIO:50,30,1,1,1000",50,30));
        assert(n==before+1 && played[n-1]==21 && stopped[21]==stops);
        assert(RaceAudio_Command("PROP_AUDIO:50,30,1,2,1000",50,30));
        assert(RaceAudio_Command("PROP_AUDIO:50,30,1,3,1000",50,30));
        assert(n==before+1 && stopped[21]==stops);
        RaceAudio_Command("PROP_AUDIO:50,30,1,3,1000",50,30);
        RaceAudio_Command("PROP_AUDIO:50,30,1,2,1000",50,30);
        RaceAudio_Command("PROP_AUDIO:49,30,1,3,1000",50,30);
        RaceAudio_Command("PROP_AUDIO:50,30,1,4,1000",50,30);
        RaceAudio_Command("PROP_AUDIO:50,30,1,1,1000x",50,30);
        assert(n==before+1);
        RaceAudio_Command("PROP_AUDIO:50,30,2,1,1000",50,30);
        assert(n==before+2 && played[n-1]==54 && mixer_track_busy(21));
        RaceAudio_SetPaused(1);
        RaceAudio_Command("PROP_AUDIO:50,30,2,2,1000",50,30); assert(n==before+2);
        RaceAudio_SetPaused(0);
        Poll(100); assert(n==before+3 && played[n-1]==21);
        Poll(100); assert(n==before+4 && played[n-1]==21);
        assert(stopped[21]==stops);
        /* Ending the interaction drops waiting calls, not the audible call. */
        RaceAudio_Command("PROP_AUDIO:50,30,3,1,1000",50,30);
        RaceAudio_Command("PROP_AUDIO:50,30,3,2,1000",50,30);
        unsigned tail=n; RaceAudio_Command("PROP_AUDIO:50,30,3,2,0",50,30);
        assert(mixer_track_busy(53)); Poll(150); assert(n==tail);
        RaceAudio_Command("PROP_AUDIO:50,30,3,3,1000",50,30); assert(n==tail);
        /* Missing end frame is bounded by expiry; no later running-phase call. */
        RaceAudio_Command("PROP_AUDIO:50,30,4,1,50",50,30);
        RaceAudio_Command("PROP_AUDIO:50,30,4,2,50",50,30);
        tail=n; Poll(150); assert(n==tail);
        RaceAudio_Command("PROP_AUDIO:50,30,5,1,1000",50,30);
        RaceAudio_Command("PROP_AUDIO:50,30,5,2,1000",50,30);
        RaceAudio_SetPaused(1); Poll(2000); tail=n; RaceAudio_SetPaused(0);
        Poll(10); assert(n==tail+1 && played[n-1]==47);
        RaceAudio_Command("PROP_AUDIO:50,30,6,1,1000",50,30);
        RaceAudio_Command("PROP_AUDIO:50,30,6,2,1000",50,30);
        RaceAudio_SetLinked(0); tail=n; Poll(150); RaceAudio_SetLinked(1); Poll(10); assert(n==tail);
        puts("PASS queued per-animal calls, natural completion, action-end discard, expiry, pause, disconnect and packet guards");
    }
    start=n; RaceAudio_Coin(); assert(n==start+1 && played[n-1]==43);
    RaceAudio_Coin(); RaceAudio_Coin(); assert(n==start+1);
    tick+=100; RaceAudio_Coin(); assert(n==start+2 && played[n-1]==43);
    RaceAudio_SetLinked(0); start=n; RaceAudio_Coin(); RaceAudio_Bet(); RaceAudio_Key(23); assert(n==start);
    puts("PASS audio: ordered dual announcement, WIN once, congratulations before rain, bonus once, countdown 04..01, fast collect once, unlinked silent");
    return 0;
}

