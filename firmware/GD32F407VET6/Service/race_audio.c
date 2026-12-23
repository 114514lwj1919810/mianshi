#include "race_audio.h"
#include "race_mixer.h"
#include <stdio.h>
#include <string.h>
#ifndef AUDIO_HOST_TEST
#include "pt8211.h"
#include "gd32f4xx.h"
#include "usart.h"
#include "board_timer.h"
#include "audio_store.h"
#include "w25q128.h"
#endif
static uint8_t initialized,available,linked,music,win_music;
static uint8_t library_prepared,library_status;
static uint8_t queue[12],events[12],length,index,current,stage,ending,waiting_bonus,acked;
static uint8_t prop_mask,count_mask,fast_hint,observed,reports_sent;
static uint8_t prop_cues[6];
static uint8_t prop_pending[6],prop_closed[6];
static uint32_t prop_until[6];
static uint32_t round_id,race_seq,seen_round,seen_seq,last_report,start_round,start_seq;
static uint32_t bonus,normal,awarded,prior_win,prior_collect,prior_round,beeps,beep_at,count_round,prop_seq;
static uint8_t bonus_show;
static uint8_t winner_bet_mask;
static uint32_t winner_bet_round,winner_bet_seq;
static void CaptureWinnerBets(const GameAuthorityState *s) {
    unsigned i;winner_bet_mask=0U;winner_bet_round=s->round_id;winner_bet_seq=s->race_seq;
    for(i=0;i<6U;i++) if(s->locked_bets[i]) winner_bet_mask|=(uint8_t)(1U<<i);
}
static uint8_t collect_paused;
static uint8_t playback_paused;
static uint8_t volume_seen,applied_volume[4],line_pending;
static uint32_t paused_at;
static uint32_t current_started;
static uint32_t intro_run_at;
static GameState prior_state,active_state;
static RaceAudioNotify notify;
static RaceAudioNotify debug_notify;
static const uint8_t names[]={67,64,69,65,71,73},calls[]={21,54,53,52,47,56},win_tracks[]={5,6,7,9};
static uint32_t Now(void) {
#ifndef AUDIO_HOST_TEST
    return BoardTimer_Millis();
#else
    extern uint32_t AudioTest_Now(void); return AudioTest_Now();
#endif
}
static void Log(const char *line) {
    if(debug_notify) { debug_notify(line); return; }
#ifndef AUDIO_HOST_TEST
    while(*line) { unsigned limit=20000U; while(usart_flag_get(USART0,USART_FLAG_TBE)==RESET) if(!--limit) return; usart_data_transmit(USART0,(uint8_t)*line++); }
#else
    (void)line;
#endif
}
static void Play(uint8_t id) {
    char line[64]; uint8_t result;
    if(!linked || !available || !id) return;
    result=mixer_trigger(id);
    if(result) { snprintf(line,sizeof(line),"AUDIO:REJECT S%03u\r\n",id); Log(line); }
}
static void PropPoll(void) {
    unsigned i;
    uint32_t now=Now();
    if(!linked || !available || ending || active_state!=GAME_STATE_WAIT_RACE_OVER) {
        memset(prop_pending,0,sizeof(prop_pending)); return;
    }
    for(i=0;i<6U;i++) {
        if(prop_closed[i] || (int32_t)(now-prop_until[i])>=0) prop_pending[i]=0U;
        if(prop_pending[i] && !mixer_track_busy(calls[i])) {
            if(!mixer_trigger(calls[i])) prop_pending[i]--;
        }
    }
}
static void Music(uint8_t id) { if(id==music) return; if(music) mixer_stop(music); music=id; if(id) Play(id); }
static void Report(void) {
    char line[112];
    if(!linked || !notify || !ending) return;
    snprintf(line,sizeof(line),"AUDIO_STATE:seq=%lu,round=%lu,normal=%lu,stage=%u",(unsigned long)seen_seq,(unsigned long)seen_round,(unsigned long)normal,stage);
    notify(line); last_report=Now(); reports_sent++;
}
static void Stage(uint8_t value) { stage=value; acked=0U; reports_sent=0U; Report(); }
void RaceAudio_SetNotify(RaceAudioNotify callback) { notify=callback; }
void RaceAudio_SetDebugNotify(RaceAudioNotify callback) { debug_notify=callback; }
void RaceAudio_PrepareLibrary(void)
{
    if(library_prepared) return;
    library_prepared=1U;
    library_status=mixer_init();
    if(library_status) {
#ifndef AUDIO_HOST_TEST
        char line[180];
        const AudioStoreDiagnostic *d=audioStoreDiagnostic();
        const W25Diagnostic *w=w25Diagnostic();
        snprintf(line,sizeof(line),"AUDIO_IMPORT:FAILED code=%u reason=%u files=%lu fat=%lu flash=%u addr=0x%08lX\r\n",
            library_status,(unsigned)d->reason,(unsigned long)d->count,(unsigned long)d->fatResult,
            w->error,(unsigned long)w->address);
        Log(line);
#endif
        Log("AUDIO:LIBRARY_INVALID_REBOOT_WITH_COMPLETE_CARD\r\n");
    }
}
static void Init(void) {
    initialized=1U;
    RaceAudio_PrepareLibrary();
    if(library_status) return;
#ifndef AUDIO_HOST_TEST
    Log("AUDIO:INIT S001-S073 PA9 115200\r\n");
    rcu_periph_clock_enable(RCU_GPIOE); rcu_periph_clock_enable(RCU_GPIOC);
    gpio_bit_set(GPIOE,GPIO_PIN_8); gpio_bit_set(GPIOC,GPIO_PIN_3); gpio_bit_reset(GPIOC,GPIO_PIN_4);
    gpio_mode_set(GPIOE,GPIO_MODE_OUTPUT,GPIO_PUPD_PULLUP,GPIO_PIN_8);
    gpio_mode_set(GPIOC,GPIO_MODE_OUTPUT,GPIO_PUPD_NONE,GPIO_PIN_3|GPIO_PIN_4);
    pt8211_init(); (void)mixer_service(); pt8211_start();
#endif
    available=1U; if(music) Play(music);
}
static void CollectClock(void) {
    uint32_t now=Now();
    if(beeps && !collect_paused && active_state==GAME_STATE_WIN_COLLECTING && (int32_t)(now-beep_at)>=0) {
        Play(32U); beeps--; beep_at+=100U;
        if((int32_t)(now-beep_at)>=0) beep_at=now+100U;
    }
}
void RaceAudio_Refill(void) {
    if(playback_paused) return;
    /* EEPROM page waits call this too, so collection never pauses at save boundaries. */
    CollectClock();
#ifndef AUDIO_HOST_TEST
    if(available && pt8211_free_frames()>=128U) (void)mixer_service();
#endif
}
void RaceAudio_SetLinked(uint8_t value) {
    if(value && !linked) { acked=0U; last_report=0U; }
    linked=value;
#ifndef AUDIO_HOST_TEST
    pt8211_mute(!linked);
#endif
    if(!linked) { beeps=0; memset(prop_pending,0,sizeof(prop_pending)); }
}
void RaceAudio_Key(uint8_t sound) { Play(sound); }
void RaceAudio_Bet(void) { Play(27U); }
void RaceAudio_Coin(void) {
    if(linked && available && !mixer_track_busy(43U)) Play(43U);
}
void RaceAudio_FastCollect(void) { fast_hint=1U; }
void RaceAudio_SetCollectPaused(uint8_t paused) { collect_paused=paused; if(paused) beep_at=Now()+100U; }
void RaceAudio_SetPaused(uint8_t paused) {
    uint32_t now=Now();
    if(paused && !playback_paused) paused_at=now;
    if(!paused && playback_paused) {
        current_started+=now-paused_at; beep_at+=now-paused_at;
        unsigned i; for(i=0;i<6U;i++) prop_until[i]+=now-paused_at;
    }
    playback_paused=paused;
}
void RaceAudio_Start(uint32_t round,uint32_t seq) {
    if(!round || (start_round==round && start_seq==seq)) return;
    start_round=round; start_seq=seq; line_pending=1U;
}
static void Add(uint8_t sound,uint8_t event) { if(length<sizeof(queue)) { queue[length]=sound; events[length++]=event; } }
void RaceAudio_Result(uint32_t round,uint32_t seq,uint8_t winner,uint8_t partner) {
    if(!seq || winner<1U || winner>6U || (ending && seen_round==round && seen_seq==seq)) return;
    seen_round=round; seen_seq=seq; ending=1U; waiting_bonus=0U; length=index=current=0U;
    Music(0U); mixer_stop_all(); beeps=0U;
    { uint32_t draw=0; (void)WinnerControl_Draw(4U,&draw); win_music=win_tracks[draw%4U]; }
    uint8_t hits=winner_bet_round==round && winner_bet_seq==seq?winner_bet_mask:0U;
    uint8_t hit=(uint8_t)(hits&(1U<<(winner-1U)));
    Add(29U,0); Add(13U,0); Add(names[winner-1U],0);
    if(hit) Add(32U,1U);
    Add(calls[winner-1U],hit?0U:1U);
    if(partner>=1U && partner<=6U && partner!=winner) {
        Add(names[partner-1U],0);
        if(hits&(1U<<(partner-1U))) Add(32U,0);
        Add(calls[partner-1U],0);
    }
    if(partner>=1U && partner<=6U && partner!=winner) Add(61U,0);
    Stage(0U);
}
void RaceAudio_Resume(const GameAuthorityState *s) {
    CaptureWinnerBets(s);
    if(s->state>=GAME_STATE_WAIT_RESULT_OVER && s->state<=GAME_STATE_WIN_COLLECTING) {
        seen_round=s->round_id; seen_seq=s->race_seq; ending=1U; stage=3U;
        normal=s->committed_award-(s->bonus_active?s->bonus_points:0U); bonus=s->bonus_active?s->bonus_points:0U; bonus_show=s->bonus_active;
    }
}
void RaceAudio_Sync(const GameAuthorityState *s,uint32_t now,int32_t countdown_left) {
    CaptureWinnerBets(s);
    if(!volume_seen || memcmp(applied_volume,s->audio_levels,4U)) {
        mixer_set_volume(s->audio_levels); memcpy(applied_volume,s->audio_levels,4U); volume_seen=1U;
    }
    if(playback_paused) return;
    uint32_t run_at=s->race_deadline_tick-s->settings.race_duration_ms-5000U;
    intro_run_at=run_at;
    uint8_t returned_to_line=(s->state==GAME_STATE_IDLE || s->state==GAME_STATE_BETTING) &&
        (prior_state==GAME_STATE_WIN_COLLECTING || prior_state==GAME_STATE_WIN_WAIT_START || prior_state==GAME_STATE_WAIT_RESULT_OVER);
    if(returned_to_line || (!observed && (s->state==GAME_STATE_IDLE || s->state==GAME_STATE_BETTING)))
        RaceAudio_Start(s->round_id+1U,s->round_id+1U);
    if(returned_to_line && win_music) {
        uint32_t pick=0; unsigned i,choice=0;
        (void)WinnerControl_Draw(3U,&pick);
        for(i=0;i<4U;i++) if(win_tracks[i]!=win_music && choice++==pick) { win_music=win_tracks[i]; break; }
    }
    round_id=s->round_id; race_seq=s->race_seq; awarded=s->committed_award; active_state=s->state;
    if(prop_seq!=race_seq) { prop_seq=race_seq; prop_mask=0U; memset(prop_cues,0,sizeof(prop_cues));
        memset(prop_pending,0,sizeof(prop_pending)); memset(prop_closed,0,sizeof(prop_closed)); }
    normal=awarded-(s->bonus_active?s->bonus_points:0U); bonus=s->bonus_active?s->bonus_points:0U; bonus_show=s->bonus_active;
    if(s->state==GAME_STATE_WIN_COLLECTING &&
       (prior_state!=GAME_STATE_WIN_COLLECTING || prior_round!=s->round_id || !prior_win)) {
        beeps=s->win_remaining_points; beep_at=now+100U;
    }
    if(observed && prior_round==s->round_id && prior_collect!=s->collect_seq && s->win_remaining_points<prior_win &&
       (prior_state==GAME_STATE_WIN_COLLECTING || prior_state==GAME_STATE_WIN_WAIT_START)) {
        if(fast_hint) { beeps=0U; Play(32U); }
        fast_hint=0U;
    }
    prior_round=s->round_id; prior_win=s->win_remaining_points; prior_collect=s->collect_seq; prior_state=s->state; observed=1U;
    if(count_round!=s->link.round) { count_round=s->link.round; count_mask=0U; }
    if(s->settings.machine_mode && s->link.phase==1U && countdown_left>0) {
        uint32_t number=((uint32_t)countdown_left+999U)/1000U;
        if(number>=1U && number<=4U && !(count_mask&(1U<<number))) { count_mask|=(uint8_t)(1U<<number); Play(27U); }
    }
    if(s->state==GAME_STATE_SETTING) Music(2U);
    else if(s->state==GAME_STATE_WAIT_RACE_OVER && !(ending && seen_round==round_id && seen_seq==race_seq)) {
        if((int32_t)(now-run_at)>=0) { mixer_stop(1U); mixer_stop(11U); Music(3U); }
        else Music(0U);
    } else if(s->state==GAME_STATE_WAIT_RESULT_OVER || s->state==GAME_STATE_WIN_WAIT_START || s->state==GAME_STATE_WIN_COLLECTING) {
        if(s->state==GAME_STATE_WAIT_RESULT_OVER && !(ending && seen_round==round_id && seen_seq==race_seq))
            RaceAudio_Result(round_id,race_seq,s->winner_id,s->reward.partner_id);
        if(stage>=2U) Music(win_music);
        else Music(0U);
        if(s->state!=GAME_STATE_WAIT_RESULT_OVER) mixer_stop(12U);
    } else {
        Music((s->state==GAME_STATE_IDLE || s->state==GAME_STATE_BETTING)?win_music:0U); mixer_stop(12U);
        if(s->state==GAME_STATE_IDLE || s->state==GAME_STATE_BETTING) { ending=0U; length=index=current=0U; waiting_bonus=0U; beeps=0U; }
    }
}
void RaceAudio_Poll(void) {
    uint32_t now=Now();
    if(playback_paused) return;
    if(!initialized && linked) Init();
    if(line_pending && available && linked && (active_state==GAME_STATE_IDLE || active_state==GAME_STATE_BETTING)) { line_pending=0U; Play(51U); }
    if(active_state==GAME_STATE_WAIT_RACE_OVER || active_state==GAME_STATE_RACE_PREPARE) line_pending=0U;
    if(available) RaceAudio_Refill();
    PropPoll();
    if(ending && !waiting_bonus && stage<3U) {
        if(current && available && mixer_track_busy(current)) {
            uint32_t duration=current==13U?mixer_track_duration_ms(current):0U;
            /* Keep S013's tail mixing while advancing the ordered announcement by 1s. */
            if(current!=13U || duration<=1000U || now-current_started<duration-1000U) return;
        }
        current=0U;
        if(index<length) {
            current=queue[index]; current_started=now;
            if(events[index]) Stage(events[index]);
            index++;
            if(current) Play(current);
        } else {
            if(bonus_show) { waiting_bonus=1U; Stage(2U); Play(12U); }
            else Stage(3U);
        }
    }
    /* Audio presentation is edge-triggered, never a periodic serial stream. */
}
int RaceAudio_Command(const char *line,uint32_t seq,uint32_t round) {
    unsigned long s,r; unsigned id,value=0,window=0; char extra;
    if(!strncmp(line,"AUDIO_EVENT:",12U)) {
        int fields=sscanf(line,"AUDIO_EVENT:seq=%lu,round=%lu,id=%u,v=%u%c",&s,&r,&id,&value,&extra);
        if(fields!=4 || s!=seq || r!=round || !seq) return 1;
        if(id==5U) { if(ending && s==seen_seq && r==seen_round && value==stage) acked=1U; return 1; }
        if(id==4U) { if(waiting_bonus && stage==2U) { Play(32U); waiting_bonus=0U; Stage(3U); } return 1; }
        if(ending || active_state!=GAME_STATE_WAIT_RACE_OVER) return 1;
        if(id==1U && !(prop_mask&64U)) { prop_mask|=64U; Play(11U); Play(1U); }
        if(id==2U && !(bonus_show && (int32_t)(Now()-intro_run_at)<0)) mixer_stop(1U);
        if(id==3U) { mixer_stop(1U); mixer_stop(11U); Music(3U); }
        return 1;
    }
    if(strncmp(line,"PROP_AUDIO:",11U)) return 0;
    /* New frames bound queued calls to the remaining obstacle interaction. */
    int fields=sscanf(line,"PROP_AUDIO:%lu,%lu,%u,%u,%u%c",&s,&r,&id,&value,&window,&extra);
    if(fields!=5) return 1;
    if(s!=seq || r!=round || !seq || id<1U || id>6U || value<1U || value>3U || ending ||
       active_state!=GAME_STATE_WAIT_RACE_OVER || !linked || !available || playback_paused) return 1;
    unsigned animal=id-1U;
    if(window>60000U || prop_closed[animal] || value<prop_cues[animal]) return 1;
    if(!window) {
        prop_closed[animal]=1U; prop_pending[animal]=0U; return 1;
    }
    if(value>prop_cues[animal]) {
        prop_pending[animal]+=(uint8_t)(value-prop_cues[animal]);
        prop_cues[animal]=(uint8_t)value;
        prop_until[animal]=Now()+window;
        PropPoll();
    }
    return 1;
}
