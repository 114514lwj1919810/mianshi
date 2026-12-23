#include "app_main.h"
#include "game_authority.h"
#include "settings_flash.h"
#include "cash_batch.h"
#include "cash_steps.h"
#include "machine_lock.h"
#include "board_io.h"
#include "board_timer.h"
#include "input_service.h"
#include "protocol_parser.h"
#include "protocol_builder.h"
#include "machine_protocol.h"
#include "serial_port.h"
#include "race_audio.h"
#include "audio_store.h"
#include "race_link.h"
#include "usart.h"
#ifdef BOOT_APP_BASE
#include "boot_contract.h"
#include "gd32f4xx_fwdgt.h"
#endif
#include <stdio.h>
#include <string.h>
#include "audio_settings.inc"

#define STANDBY_RESULT_HOLD_MS 3000U
#define STANDBY_RACE_TIMEOUT_GRACE_MS 5000U
#define STANDBY_RESULT_TIMEOUT_GRACE_MS 4000U
#define STANDBY_RESTART_DELAY_MS 20000U
#define GAMEPLAY_SAVE_DELAY_MS 200U
#define GD_RELEASE "12140009"
#define CASH_BET_EDIT 32U
static uint8_t fast_bet_enabled, fast_bet_pending, bet_resync;
static uint32_t bet_resync_tick;
#define CRITICAL_RETRY_MS 1500U
#define CRITICAL_RETRY_LIMIT 2U
#define CRITICAL_RACE 1U
#define CRITICAL_RESULT 2U
#define CRITICAL_WIN_READY 3U

static GameAuthorityState game,candidate,pending;
static CashBatch cash;
static CashSteps cash_steps;
static GameAuthorityState cash_visual;
static uint8_t cash_payout_done_waiting;
static uint8_t key_waiting;
static uint8_t result_start_pending,result_start_guard,was_result_phase;
static uint32_t result_start_round,result_start_guard_until;
static uint8_t iap_reset_requested;
static uint32_t iap_reset_tick;
static BoardKey waiting_key;
static uint32_t cash_started,cash_last_ms,cash_max_ms,cash_batches,cash_errors;
static uint32_t cash_debug_tick;
static uint32_t cash_edge_tick,coin_edges,payout_edges;
static uint8_t cash_settings_waiting;
static uint8_t cash_preview_pending;
static uint8_t cash_link_waiting;
static char cash_serial_waiting[SERIAL_PORT_MAX_LINE_LENGTH+1];
static uint8_t CashPending(void) { return CashBatch_Pending(&cash); }
static const GameAuthorityState *CashDisplay(void) { return CashBatch_Display(&cash,&game); }
static uint8_t ready,storage_ok,loaded,pending_save,gameplay_save_pending,betting_state_pending,authenticated,payout_running;
static uint8_t lock_storage_ok;
static uint8_t recovered_win;
static uint32_t menu_clock_tick;
static uint32_t last_unlock_req;
static uint32_t hello_tick,snapshot_tick,retry_tick,runtime_tick,payout_tick;
static RaceLink race_link;
static char registered_number[9],report_snapshot[192];
static uint32_t registered_id,report_request,report_nonce;
static MachineReportChallenge report_challenge;
static AccountLedger report_ledger;
static uint32_t report_count;
static uint8_t report_mode;
static void ApplyRegisteredNumber(GameAuthorityState *s)
{ if(registered_number[0]) s->settings.device_id=registered_id; }
static void LoadRegisteredNumber(void)
{
    unsigned i;
    registered_id=0U; registered_number[0]=0;
    const uint8_t *prefix=(const uint8_t *)0x0800C000U;
    if(memcmp(prefix+12U,(const void *)0x1FFF7A10U,12U) ||
       !MachineProtocol_IdentityNumber(registered_number,sizeof(registered_number),prefix)) return;
    for(i=0;registered_number[i];i++) registered_id=registered_id*10U+(unsigned)(registered_number[i]-'0');
    if(!registered_id) registered_number[0]=0;
}
static void Account(void);
static uint32_t link_status_tick;
static void State(void);
static void LinkStatus(void);
static void Full(void);
static void Settings(void);
static uint32_t unbooked_coins;
static uint32_t unbooked_coin_sensors,unbooked_payout_sensors;
static uint32_t full_seq,checkpoint_tick,gameplay_save_tick;
static uint8_t full_wait;
static uint8_t critical_kind,critical_retries;
static uint32_t critical_seq,critical_retry_tick;
static StandbyAnimationState standby_state;
static uint32_t standby_seq,standby_round,standby_deadline,standby_rng,standby_restart_tick;
static uint8_t standby_was_eligible;
static uint8_t standby_winner;
static uint8_t standby_scene;
static uint32_t standby_animal_tick,standby_status_tick;
static char tx[SERIAL_PORT_MAX_LINE_LENGTH+1];
static char full_frame[SERIAL_PORT_MAX_LINE_LENGTH+1];
static char debug_tx[2048];
static uint16_t debug_read,debug_write;
static uint32_t debug_dropped,link_debug_tick,link_debug_signature=UINT32_MAX;
static void DebugSerialPoll(void)
{
    unsigned budget=16U;
    while(budget-- && debug_read!=debug_write && usart_flag_get(USART0,USART_FLAG_TBE)!=RESET) {
        usart_data_transmit(USART0,(uint8_t)debug_tx[debug_read]);
        debug_read=(uint16_t)((debug_read+1U)%sizeof(debug_tx));
    }
}
static void DebugLog(const char *line)
{
    size_t i,n=strlen(line);
    uint16_t free_bytes=(uint16_t)((debug_read+sizeof(debug_tx)-debug_write-1U)%sizeof(debug_tx));
    if(n>free_bytes) { debug_dropped++; return; }
    for(i=0;i<n;i++) { debug_tx[debug_write]=line[i]; debug_write=(uint16_t)((debug_write+1U)%sizeof(debug_tx)); }
}
static void CashEdgeLog(uint32_t now)
{
    char line[128];
    if((!coin_edges && !payout_edges) || now-cash_edge_tick<250U) return;
    cash_edge_tick=now;
    snprintf(line,sizeof(line),"CASH_EDGE:coin_in=%lu coin=%lu payout_in=%lu payout=%lu\r\n",
        (unsigned long)(game.settings.coin_input+1U),(unsigned long)coin_edges,
        (unsigned long)(game.settings.payout_input+1U),(unsigned long)payout_edges);
    DebugLog(line);
    coin_edges=payout_edges=0U;
}
static void LinkDebugStatus(uint32_t now)
{
    static const char *phases[]={"OFF","BETTING","LOCKING","COMMITTED","RACING","COLLECT","NEXT"};
    uint8_t online=0U,i,mode=(uint8_t)game.settings.machine_mode;
    uint8_t connected=(uint8_t)(mode && race_link.connected && (game.link.phase!=1U || race_link.joined));
    uint8_t paused=(uint8_t)(mode && (race_link.paused || game.state==GAME_STATE_SETTING));
    uint32_t signature; int32_t left=0; char line[320]; int n;
    if(mode && race_link.id>=1U && race_link.id<=8U) {
        online=(uint8_t)(1U<<(race_link.id-1U));
        if(race_link.id==1U) {
            for(i=1U;i<8U;i++) if(race_link.peer_seen[i] && now-race_link.peer_seen[i]<5000U) online|=(uint8_t)(1U<<i);
        } else if(connected) online|=1U;
        if(game.link.phase==1U || game.link.phase==5U) {
            left=(int32_t)(race_link.due-now); if(left<0) left=0;
        }
    }
    signature=(uint32_t)mode | (game.settings.branch_number<<1) | ((uint32_t)game.link.phase<<5) |
        ((uint32_t)paused<<8) | ((uint32_t)ready<<9) | ((uint32_t)connected<<10) |
        ((uint32_t)race_link.conflict<<11) | ((uint32_t)race_link.mismatch<<12) |
        ((uint32_t)online<<16) | ((uint32_t)game.link.members<<24);
    if(signature==link_debug_signature && now-link_debug_tick<2000U) return;
    if(link_debug_signature!=UINT32_MAX && now-link_debug_tick<250U) return;
    n=snprintf(line,sizeof(line),"LINK:role=%s id=%lu connected=%u android=%u online=0x%02X members=0x%02X phase=%s round=%lu left_ms=%ld paused=%u conflict=%u mismatch=%u rx=%lu crc=%lu store=%u dropped=%lu\r\n",
        mode?(game.settings.branch_number==1U?"MASTER":"SLAVE"):"SINGLE",(unsigned long)game.settings.branch_number,
        connected,ready,online,game.link.members,phases[mode && game.link.phase<=6U?game.link.phase:0U],
        (unsigned long)game.link.round,(long)left,paused,race_link.conflict,race_link.mismatch,
        (unsigned long)race_link.rx_ok,(unsigned long)race_link.rx_crc,storage_ok && !pending_save,
        (unsigned long)debug_dropped);
    if(n>0 && n<(int)sizeof(line)) DebugLog(line);
    link_debug_signature=signature; link_debug_tick=now;
}
#ifdef BOOT_APP_BASE
static uint8_t boot_trial_confirmed;
static uint8_t upgrade_state_preserved;
static uint32_t boot_trial_started;
#endif

static void AudioImportService(void)
{
    DebugSerialPoll();
#ifdef BOOT_APP_BASE
    fwdgt_counter_reload();
    if(!boot_trial_confirmed && BoardTimer_Millis()-boot_trial_started>=3000U) {
        BootApp_Confirm(); boot_trial_confirmed=1U;
    }
    BootApp_CheckDeadline(BoardTimer_Millis());
#endif
}
static void AudioImportProgress(const char *stage,uint32_t done,uint32_t total,const char *name)
{
    char line[200];
    snprintf(line,sizeof(line),"AUDIO_IMPORT:%s %lu/%lu%s%s\r\n",stage,
        (unsigned long)done,(unsigned long)total,name?" file=":"",name?name:"");
    DebugLog(line);
    if(!strcmp(stage,"ERASE") || !strcmp(stage,"COPY")) gpio_bit_toggle(GPIOC,GPIO_PIN_13);
    AudioImportService();
}

static void AudioNotify(const char *line) { (void)SerialPort_SendLine(line); }
static uint8_t Send(uint8_t built) { return built && SerialPort_SendLine(tx); }
static void TrackCritical(uint8_t kind,uint32_t seq,uint8_t sent)
{
    if(!sent && kind!=CRITICAL_RACE) return;
    critical_kind=kind; critical_seq=seq; critical_retries=0U;
    critical_retry_tick=BoardTimer_Millis()+(sent?CRITICAL_RETRY_MS:0U);
}
static void Configure(void)
{
    BoardIO_ConfigureCounters((uint8_t)game.settings.coin_input,(uint8_t)game.settings.payout_input,(uint8_t)game.settings.acceptor_type);
    if(storage_ok && !payout_running && game.settings.payout_output<16U)
        BoardIO_WriteOutput((uint8_t)game.settings.payout_output,(uint8_t)!game.settings.acceptor_type);
}
static void SeedAtFirstCoin(GameAuthorityState *s,uint32_t now)
{
    if(s->state==GAME_STATE_IDLE && !GameAuthority_TotalBet(s)) {
        s->control.rng^=now^(uint32_t)s->account.coin_in_count^0x9e3779b9U;
        s->control.token_valid=0U;
        GameAuthority_UpdateOdds(s);
    }
}
static void StopPayout(void)
{
    if(game.settings.payout_output<16) BoardIO_WriteOutput((uint8_t)game.settings.payout_output,(uint8_t)!game.settings.acceptor_type);
    payout_running=0;
}
static uint8_t Commit(void)
{
    if(RuntimeStorage_Busy() || CashPending()) return 0U;
    if(payout_running && (candidate.state!=GAME_STATE_PAYOUT || candidate.fault_code ||
       !candidate.pending_payout_coins || candidate.settings.payout_output!=game.settings.payout_output ||
       candidate.settings.acceptor_type!=game.settings.acceptor_type)) StopPayout();
    ApplyRegisteredNumber(&candidate);
    GameAuthority_AccountSync(&candidate);
    if(candidate.account_mode!=game.account_mode && !MachineLock_Rebase(candidate.lock_base)) { lock_storage_ok=0U; return 0U; }
    if(RuntimeStorage_Save(&candidate)) {
        game=candidate; if(!game.win_remaining_points) recovered_win=0U;
        storage_ok=1; pending_save=0; gameplay_save_pending=0; Configure(); return 1;
    }
    pending=candidate; pending_save=1; gameplay_save_pending=0;
    storage_ok=0; StopPayout(); retry_tick=BoardTimer_Millis(); return 0;
}
static uint8_t CompletePendingReport(void)
{
    if(!(game.ledger.flags&ACCOUNT_REPORT_PENDING)) return 1U;
    if(pending_save || !storage_ok || !lock_storage_ok) return 0U;
    if(!MachineLock_CompleteReport(game.lock_base)) { lock_storage_ok=0U; return 0U; }
    candidate=game; candidate.ledger.flags&=~ACCOUNT_REPORT_PENDING;
    return Commit();
}
static uint8_t LinkPersist(const GameAuthorityState *state)
{
    uint8_t account_cleared=state->clear_host!=game.clear_host || state->clear_epoch!=game.clear_epoch;
    uint8_t armed=game.state==GAME_STATE_RACE_PREPARE && state->state==GAME_STATE_WAIT_RACE_OVER;
    uint8_t presentation_changed=game.state!=state->state || game.win_remaining_points!=state->win_remaining_points || game.balance_points!=state->balance_points || game.settings.bet_points!=state->settings.bet_points;
    uint8_t settings_changed=game.settings_revision!=state->settings_revision || memcmp(game.audio_levels,state->audio_levels,4U) || memcmp(game.settings.base_odds,state->settings.base_odds,sizeof(game.odds));
    if(CashPending()) { cash_link_waiting=1U; return 0U; }
    if(!loaded || !storage_ok || pending_save || !lock_storage_ok) return 0U;
    if(state->collect_fast_done && !state->win_remaining_points && state->win_remaining_points<game.win_remaining_points) RaceAudio_FastCollect();
    candidate=*state;
    if(account_cleared && !MachineLock_ResetAccounting()) { lock_storage_ok=0U; return 0U; }
    if(memcmp(state->audio_levels,game.audio_levels,4U) && !AudioConfigSave(state->audio_levels,0U)) return 0U;
    if(!Commit()) return 0U;
    if(account_cleared) {
        if(ready) Account();
    }
    if(!game.win_remaining_points) recovered_win=0U;
    if(ready && state->link.phase==2U) LinkStatus();
    if(armed && ready) State();
    else if(presentation_changed && ready) Full();
    if(settings_changed && ready) Settings();
    return 1U;
}
static void LinkStatus(void)
{
    int32_t left=game.settings.machine_mode?(int32_t)(race_link.due-BoardTimer_Millis()):0;
    if(game.link.phase==2U || game.link.phase==3U) left=0; /* READY, not a second countdown. */
    snprintf(tx,sizeof(tx),"N:v=1,mode=%lu,id=%lu,connected=%u,conflict=%u,phase=%u,round=%lu,left=%ld,seed=%lu,members=%u,duration=%lu,mismatch=%u,paused=%u,bd=%lu",
        (unsigned long)game.settings.machine_mode,(unsigned long)game.settings.branch_number,
        race_link.connected && (game.link.phase!=1U || race_link.joined),race_link.conflict,game.link.phase,(unsigned long)game.link.round,
        (long)left,(unsigned long)game.link.seed,game.link.members,(unsigned long)game.settings.race_duration_ms,race_link.mismatch,
        (unsigned)(race_link.paused || game.state==GAME_STATE_SETTING),(unsigned long)(game.link.phase>=3U?game.bonus_display:0U));
    SerialPort_SendLine(tx);
}
static uint8_t PreserveUpgradeState(uint32_t now)
{
    candidate=game;
    GameAuthority_ResetUpgradeAccounts(&candidate);
    candidate.account.runtime_seconds=game.account.runtime_seconds+(now-runtime_tick)/1000U;
    if(!RuntimeStorage_Save(&candidate)) return 0U;
    game=candidate;
    recovered_win=0U; pending_save=gameplay_save_pending=betting_state_pending=0U;
    report_request=0U;
    runtime_tick=now;
    if(!MachineLock_CompleteReport(0)) { lock_storage_ok=0U; return 0U; }
    if(!RuntimeStorage_DiscardHistory()) return 0U;
    candidate=game;
    StopPayout(); Configure();
    return 1U;
}
static uint8_t ResetMaintenance(uint8_t factory,uint32_t request,uint32_t now)
{
    GameAuthorityState fresh;
    uint32_t revision=game.settings_revision+1U;
    if(!revision) revision=1U;
    GameAuthority_Init(&fresh);
    fresh.account_mode=(uint8_t)(factory?0U:game.settings.machine_mode);
    fresh.other_account=game.other_account;
    fresh.clear_host=game.clear_host; fresh.clear_epoch=game.clear_epoch;
    if(factory) memset(&fresh.other_account,0,sizeof(fresh.other_account));
    if(!factory && game.settings.machine_mode) {
        if(game.settings.branch_number!=1U || (game.clear_host==race_link.uid && game.clear_epoch==UINT32_MAX)) return 0U;
        fresh.clear_host=race_link.uid;
        fresh.clear_epoch=game.clear_host==race_link.uid?game.clear_epoch+1U:1U;
    }
    memcpy(fresh.audio_levels,game.audio_levels,4U);
    if(factory) {
        if(!AudioConfigSave(audio_defaults,0U)) return 0U;
        memcpy(fresh.audio_levels,audio_defaults,4U);
    }
    fresh.link.epoch=game.link.epoch; fresh.link.round=game.link.round;
    if(!factory) {
        fresh.settings=game.settings;
        fresh.eleven.scheme_id=game.eleven.scheme_id;
        fresh.eleven.scheme_version=game.eleven.scheme_version;
        fresh.reward.reserve_every_coins=game.reward.reserve_every_coins;
        fresh.reward.pool_threshold_coins=game.reward.pool_threshold_coins;
        fresh.reward.small_loss_coins=game.reward.small_loss_coins;
        fresh.reward.target_profit_bp=game.reward.target_profit_bp;
        fresh.reward.jackpot_base_percent=game.reward.jackpot_base_percent;
        fresh.reward.jackpot_step_percent=game.reward.jackpot_step_percent;
        fresh.reward.jackpot_cap_percent=game.reward.jackpot_cap_percent;
        fresh.settings_revision=game.settings_revision;
    } else fresh.settings_revision=revision;
    fresh.state=GAME_STATE_SETTING;
    fresh.seq=game.seq;
    fresh.last_report_request=request;
    fresh.control.rng=game.control.rng^game.seq^now^0xA341316CU;
    fresh.control.token_valid=0U;
    GameAuthority_UpdateOdds(&fresh);
    ApplyRegisteredNumber(&fresh);
    if(!RuntimeStorage_Save(&fresh)) { storage_ok=0U; return 0U; }
    game=fresh; candidate=fresh; pending_save=0U; gameplay_save_pending=0U;
    runtime_tick=now; StopPayout(); Configure();
    if(factory && !MachineLock_SetConfig(0U,0U,0U,0)) { lock_storage_ok=0U; return 0U; }
    if(!MachineLock_ResetAccounting()) { lock_storage_ok=0U; return 0U; }
    if(!RuntimeStorage_DiscardHistory()) { storage_ok=0U; return 0U; }
    storage_ok=1U;
    return 1U;
}
static void ApplyGameplayChange(uint32_t now,uint8_t requires_save)
{
    game=candidate;
    if(requires_save) gameplay_save_pending=1;
    if(gameplay_save_pending) gameplay_save_tick=now+GAMEPLAY_SAVE_DELAY_MS;
}
static void AudioSettingsSnapshot(void)
{
    snprintf(tx,sizeof(tx),"V:v=1,rev=%lu,storage=%u,m=%u,b=%u,n=%u,e=%u",(unsigned long)audio_config.revision,
        audio_storage,audio_config.levels[0],audio_config.levels[1],audio_config.levels[2],audio_config.levels[3]); Send(1U);
}
static void Settings(void)
{
    uint32_t id=WinnerControl_ConfigId(&game.settings); uint8_t i; int n,k;
    SerialPort_SendLine("FW:v=1,gd=" GD_RELEASE);
#ifdef BOOT_APP_BASE
    if(storage_ok && !pending_save && !BootApp_UpgradeFinalizeRequired()) {
        BootRecord meta; uint32_t slot=(BOOT_APP_BASE==BOOT_APP_A)?0U:1U;
        if(Boot_Load(&meta) && meta.active==slot && meta.release[slot]) {
            char uid[25]; unsigned j;
            for(j=0U;j<12U;j++) snprintf(uid+j*2U,3,"%02X",*(const uint8_t *)(0x1FFF7A10U+j));
            snprintf(tx,sizeof(tx),"UC:v=1,uid=%s,e=%lu",uid,(unsigned long)meta.release[slot]); Send(1U);
        }
    }
#endif
    AudioSettingsSnapshot();
    Send(MachineProtocol_Settings(tx,sizeof(tx),&game,storage_ok));
    if(registered_number[0]) { snprintf(tx,sizeof(tx),"I:v=1,id=%s",registered_number); Send(1U); }
    {
        n=snprintf(tx,sizeof(tx),"Q:v=2,id=%lu,ver=7,crc=%lu,o=",(unsigned long)id,(unsigned long)WinnerControl_TableCrc(id));
        for(i=0U;i<6U;i++) {
            k=snprintf(tx+n,sizeof(tx)-(size_t)n,"%s%lu",i?"|":"",(unsigned long)WinnerControl_TableOdds(id,i));
            if(k<=0 || (size_t)k>=sizeof(tx)-(size_t)n) return;
            n+=k;
        }
        if((size_t)n+3U>=sizeof(tx)) return;
        memcpy(tx+n,",w=",4U); n+=3;
        for(i=0U;i<11U;i++) {
            k=snprintf(tx+n,sizeof(tx)-(size_t)n,"%s%lu",i?"|":"",(unsigned long)WinnerControl_Weight(id,i));
            if(k<=0 || (size_t)k>=sizeof(tx)-(size_t)n) return;
            n+=k;
        }
        if(n>0 && n<256) Send(1U);
    }
}
static void Statistics(void)
{
    uint8_t part,i;
    int n,k;
    for(part=0;part<2U;part++) {
        n=snprintf(tx,sizeof(tx),"D:v=1,p=%u,d=",(unsigned)part);
        for(i=part*3U;i<part*3U+3U;i++) {
            k=snprintf(tx+n,sizeof(tx)-(size_t)n,"%s%lu|%llu|%llu",i==part*3U?"":"|",
                (unsigned long)game.statistics.wins[i],
                (unsigned long long)game.statistics.bets[i],
                (unsigned long long)game.statistics.awards[i]);
            if(k<=0 || (size_t)k>=sizeof(tx)-(size_t)n) return;
            n+=k;
        }
        if(n>0 && n<256) SerialPort_SendLine(tx);
    }
    n=snprintf(tx,sizeof(tx),"D:v=1,p=2,d=%llu|%lu|%llu|%lu|%llu|%llu",
        (unsigned long long)game.reward.pool_points,
        (unsigned long)game.account.jackpot_count,
        (unsigned long long)game.statistics.jackpot_paid_points,
        (unsigned long)game.statistics.small_count,
        (unsigned long long)game.statistics.small_paid_points,
        (unsigned long long)game.reward.net_loss_points);
    if(n>0 && n<256) SerialPort_SendLine(tx);
    n=snprintf(tx,sizeof(tx),"E:v=1,r=%lu,d=",(unsigned long)game.round_id);
    for(i=0U;i<11U;i++) {
        k=snprintf(tx+n,sizeof(tx)-(size_t)n,"%s%lu",i?"|":"",(unsigned long)game.eleven.counts[i]);
        if(k<=0 || (size_t)k>=sizeof(tx)-(size_t)n) return;
        n+=k;
    }
    k=snprintf(tx+n,sizeof(tx)-(size_t)n,",paid=%llu",(unsigned long long)game.eleven.double_paid);
    if(k>0 && n+k<256) SerialPort_SendLine(tx);
}
static uint8_t account_view=2U;
/* Read-only snapshots go to the local screen only while the host menu is open.
 * One short line per idle slot keeps key replies ahead of account details. */
static void LinkAccountPoll(uint32_t now)
{
    static uint32_t sent,generation,round,clear;
    static uint8_t cursor;
    const LinkAccount *a;
    uint8_t id,page,status;
    int n,k;
    if(!ready || !game.settings.machine_mode || game.settings.branch_number!=1U ||
       game.state!=GAME_STATE_SETTING || !storage_ok || !game.account_mode) { cursor=0; return; }
    if(now-sent<40U || !SerialPort_TxIdle()) return;
    if(game.link.round!=round || clear!=game.clear_epoch) cursor=0;
    if(!cursor) { generation++; round=game.link.round; clear=game.clear_epoch; }
    id=cursor%8U; page=cursor/8U;
    a=&race_link.reports[id];
    status=3U;
    if(id) {
        if(!race_link.peer_seen[id]) status=0U;
        else if(now-race_link.peer_seen[id]>5000U) status=4U;
        else if(race_link.conflict || !race_link.peer_phase[id] || a->round!=round ||
                a->clear!=clear || a->committed!=(game.link.phase>=3U) || !(a->valid&1U)) status=1U;
        else if(a->valid!=1023U) status=2U;
    }
    n=snprintf(tx,sizeof(tx),"Z:v=1,g=%lu,r=%lu,i=%u,s=%u,d=",
        (unsigned long)generation,(unsigned long)round,(unsigned)cursor,(unsigned)status);
    if(n<=0 || (size_t)n>=sizeof(tx)) return;
    if(!page) {
        k=snprintf(tx+n,sizeof(tx)-n,"%llu|%llu|%llu|%llu|%lu",
            (unsigned long long)(id?a->bets:game.account.bet_total),
            (unsigned long long)(id?a->awards:game.account.commitment),
            (unsigned long long)(id?a->bonus:game.statistics.jackpot_paid_points),
            (unsigned long long)(id?a->combos:game.account.jackpot_count),
            (unsigned long)(id?a->hits:game.statistics.bonus_hits));
        if(k<=0 || (size_t)k>=sizeof(tx)-n) return;
    } else {
        unsigned i;
        for(i=(page-1U)*3U;i<page*3U;i++) {
            k=snprintf(tx+n,sizeof(tx)-n,"%s%lu|%llu|%llu",i%3U?"|":"",
                (unsigned long)(id?a->wins[i]:game.statistics.wins[i]),
                (unsigned long long)(id?a->animal_bets[i]:game.statistics.bets[i]),
                (unsigned long long)(id?a->animal_awards[i]:game.statistics.awards[i]));
            if(k<=0 || (size_t)k>=sizeof(tx)-n) return;
            n+=k;
        }
    }
    if(Send(1U)) { cursor=(uint8_t)((cursor+1U)%24U); sent=now; }
}
static void Account(void) {
    static GameAuthorityState view;
    view=game; GameAuthority_AccountView(&view,account_view<=1U?account_view:(uint8_t)game.settings.machine_mode);
    Send(MachineProtocol_Account(tx,sizeof(tx),&view)); Send(MachineProtocol_Profit(tx,sizeof(tx),&view)); Statistics();
}
static int64_t NetCoins(void)
{
    uint64_t in=game.account.coin_in_count,out=game.account.payout_count;
    if(in>=out) return in-out>INT64_MAX?INT64_MAX:(int64_t)(in-out);
    return out-in>INT64_MAX?INT64_MIN:-(int64_t)(out-in);
}
static void LockState(void)
{
    MachineLockStatus lock;
    MachineLock_GetStatus(&lock);
    snprintf(tx,sizeof(tx),"L:v=1,storage=%u,locked=%u,interval=%lu,cycle=%lu,total=%lu,mode=%lu,coins=%lu,gain=%lu,rev=%lu,h=%lu|%lu|%lu|%08lu|%lld|%lu",
        (unsigned)lock_storage_ok,(unsigned)lock.locked,
        (unsigned long)lock.interval_minutes,(unsigned long)lock.cycle_minutes,
        (unsigned long)lock.total_minutes,(unsigned long)lock.mode,
        (unsigned long)lock.profit_coins,(unsigned long)MachineLock_CycleProfitCoins(NetCoins()),
        (unsigned long)lock.revision,(unsigned long)lock.challenge.h1_minutes,
        (unsigned long)lock.challenge.h2_coin_in,(unsigned long)lock.challenge.h3_coin_out,
        (unsigned long)lock.challenge.h4_check,(long long)lock.challenge.h5_profit,
        (unsigned long)lock.challenge.h6_count);
    Send(1);
}
static uint8_t AccountingIdle(void)
{
    return !pending_save && !gameplay_save_pending && !CashPending() &&
        (game.state==GAME_STATE_IDLE || game.state==GAME_STATE_BETTING) &&
        !GameAuthority_TotalBet(&game) && !game.win_remaining_points &&
        !game.pending_payout_coins && !payout_running && !game.fault_code;
}
static uint8_t LockSafe(void)
{
    return !game.balance_points && AccountingIdle();
}
static int64_t LockProfit(void)
{
    uint64_t bets=game.account.bet_total,awards=game.account.commitment;
    if(bets>=awards) return bets-awards>INT64_MAX?INT64_MAX:(int64_t)(bets-awards);
    return awards-bets>INT64_MAX?INT64_MIN:-(int64_t)(awards-bets);
}
static uint8_t Balance(const GameAuthorityState *display,uint32_t credit)
{
    snprintf(tx,sizeof(tx),"BALANCE_UPDATE:seq=%lu,round=%lu,credit=%lu,win=%lu,delta=0,source=COIN",
        (unsigned long)GameAuthority_NextSequence(&game),(unsigned long)game.round_id,
        (unsigned long)credit,(unsigned long)display->win_remaining_points);
    return Send(1);
}
static uint8_t PayoutProgress(const GameAuthorityState *display)
{
    snprintf(tx,sizeof(tx),"SHOW_PAYOUT_PROGRESS:seq=%lu,target=%lu,done=%lu,remainder=%lu,credit=%lu",
        (unsigned long)GameAuthority_NextSequence(&game),(unsigned long)display->payout_target,
        (unsigned long)display->payout_done,(unsigned long)display->balance_points,
        (unsigned long)GameAuthority_DisplayCredit(display));
    return Send(1);
}
static uint8_t IsEmpty(void)
{ return !game.balance_points && !game.win_remaining_points && !game.pending_payout_coins && !GameAuthority_TotalBet(&game); }
static uint8_t StandbyEligible(void)
{
    MachineLockStatus lock;
    MachineLock_GetStatus(&lock);
    return ready && lock_storage_ok && !lock.locked && storage_ok && !pending_save && !game.fault_code &&
        game.state==GAME_STATE_IDLE && IsEmpty();
}
static uint8_t StandbyRandomWinner(uint32_t now)
{
    uint32_t value=standby_rng^now^game.seq^(standby_round*0x9E3779B9UL)^game.settings.device_id;
    if(!value) value=0x6D2B79F5UL;
    value^=value<<13; value^=value>>17; value^=value<<5;
    standby_rng=value;
    return (uint8_t)(value%6U+1U);
}
static void StandbyAttractSend(uint8_t phase)
{
    int32_t left=(int32_t)(standby_deadline-BoardTimer_Millis());
    if(!ready) return;
    snprintf(tx,sizeof(tx),"ATTRACT:v=1,s=%lu,p=%u,left=%lu,scene=%u,animal=%u",
        (unsigned long)standby_seq,(unsigned)phase,(unsigned long)(phase && left>0?left:0),
        phase==2U?(unsigned)standby_scene:0U,phase==2U?(unsigned)standby_winner:0U);
    Send(1); standby_status_tick=BoardTimer_Millis();
}
static void StandbySend(void)
{
    if(!ready || standby_state==STANDBY_ANIMATION_OFF) return;
    if(standby_state==STANDBY_ANIMATION_CONTINUE || standby_state==STANDBY_ANIMATION_SHOWCASE) {
        StandbyAttractSend(standby_state==STANDBY_ANIMATION_CONTINUE?1U:2U); return;
    }
    StandbyAttractSend(0U);
    if(standby_state==STANDBY_ANIMATION_RACE)
        Send(ProtocolBuilder_ShowDemoRace(tx,sizeof(tx),&game,standby_seq,standby_round,
            standby_winner,game.settings.race_duration_ms));
    else
        Send(ProtocolBuilder_ShowDemoResult(tx,sizeof(tx),&game,standby_seq,standby_round,
            standby_winner,STANDBY_RESULT_HOLD_MS));
}
static void StandbyStartRace(uint32_t now)
{
    if(++standby_round==0U) standby_round=1U;
    standby_winner=StandbyRandomWinner(now);
    standby_seq=GameAuthority_NextSequence(&game);
    standby_deadline=now+game.settings.race_duration_ms+STANDBY_RACE_TIMEOUT_GRACE_MS;
    standby_state=STANDBY_ANIMATION_RACE;
    StandbySend();
}
static void StandbyShowResult(uint32_t now)
{
    standby_seq=GameAuthority_NextSequence(&game);
    /* Includes the Unity finish-line freeze before its three-second result hold. */
    standby_deadline=now+STANDBY_RESULT_HOLD_MS+STANDBY_RESULT_TIMEOUT_GRACE_MS;
    standby_state=STANDBY_ANIMATION_RESULT;
    StandbySend();
}
static void StandbyStop(uint32_t now)
{
    if(standby_state!=STANDBY_ANIMATION_OFF) {
        standby_seq=GameAuthority_NextSequence(&game); StandbyAttractSend(0U);
    }
    standby_state=STANDBY_ANIMATION_OFF;
    standby_seq=0U; standby_deadline=0U; standby_winner=0U;
    standby_restart_tick=now+STANDBY_RESTART_DELAY_MS;
}
static void StandbyStartShowcase(uint32_t now)
{
    standby_scene=(uint8_t)((StandbyRandomWinner(now)-1U)%3U);
    standby_winner=StandbyRandomWinner(now+1U);
    standby_seq=GameAuthority_NextSequence(&game);
    standby_state=STANDBY_ANIMATION_SHOWCASE; standby_deadline=now+10000U;
    standby_animal_tick=now+3000U; standby_was_eligible=1U; StandbySend();
}
static void StandbyStartContinue(uint32_t now)
{
    if(game.settings.machine_mode || !StandbyEligible()) return;
    standby_seq=GameAuthority_NextSequence(&game);
    standby_state=STANDBY_ANIMATION_CONTINUE; standby_deadline=now+10000U;
    standby_was_eligible=1U; StandbySend();
}
static void StandbyPoll(uint32_t now)
{
    if(!StandbyEligible()) {
        standby_was_eligible=0U;
        if(standby_state!=STANDBY_ANIMATION_OFF) StandbyStop(now);
        return;
    }
    if(!standby_was_eligible) {
        standby_was_eligible=1U;
        standby_restart_tick=now+STANDBY_RESTART_DELAY_MS;
    }
    if(standby_state==STANDBY_ANIMATION_OFF) {
        if((int32_t)(now-standby_restart_tick)>=0) StandbyStartShowcase(now);
        return;
    }
    if(standby_state==STANDBY_ANIMATION_CONTINUE || standby_state==STANDBY_ANIMATION_SHOWCASE) {
        if((int32_t)(now-standby_deadline)>=0) {
            if(standby_state==STANDBY_ANIMATION_CONTINUE) StandbyStartShowcase(now);
            else StandbyStartRace(now);
        } else {
            if(standby_state==STANDBY_ANIMATION_SHOWCASE && (int32_t)(now-standby_animal_tick)>=0) {
                uint8_t step=(uint8_t)((StandbyRandomWinner(now)-1U)%5U+1U);
                standby_winner=(uint8_t)((standby_winner-1U+step)%6U+1U);
                standby_animal_tick=now+3000U; standby_seq=GameAuthority_NextSequence(&game); StandbySend();
            }
            if(now-standby_status_tick>=1000U) StandbySend();
        }
        return;
    }
    if((int32_t)(now-standby_deadline)<0) return;
    if(standby_state==STANDBY_ANIMATION_RACE) StandbyShowResult(now);
    else StandbyStartRace(now);
}
static void Full(void)
{
    CashSteps_Reset(&cash_steps);
    cash_preview_pending=betting_state_pending=0U;
    fast_bet_pending=bet_resync=0U;
    SerialPort_SendLine(recovered_win?"UI:RECOVERY=1":"UI:RECOVERY=0");
    LinkStatus();
    full_seq=GameAuthority_NextSequence(&game); full_wait=1;
    if(ProtocolBuilder_FullState(full_frame,sizeof(full_frame),CashDisplay(),full_seq))
        SerialPort_SendLine(full_frame);
    else full_wait=0U;
    /* Reconnect must restore an in-progress attract presentation immediately. */
    StandbySend();
    snapshot_tick=BoardTimer_Millis();
}
static uint8_t SendFastBet(const GameAuthorityState *s,uint32_t seq)
{
    uint16_t crc=0xFFFFU;
    int i,bit,k,n=snprintf(tx,sizeof(tx),"Q1:%lu,%lu,%lu,%u,%lu",
        (unsigned long)seq,(unsigned long)s->round_id,(unsigned long)s->balance_points,
        (unsigned)s->selected_id,(unsigned long)s->settings.bet_points);
    if(n<=0 || (size_t)n>=sizeof(tx)) return 0U;
    for(i=0;i<12;i++) {
        k=snprintf(tx+n,sizeof(tx)-(size_t)n,",%lu",
            (unsigned long)(i<6?s->bets[i]:s->odds[i-6]));
        if(k<=0 || (size_t)(n+k)>=sizeof(tx)) return 0U;
        n+=k;
    }
    for(i=0;i<n;i++) {
        crc^=(uint8_t)tx[i];
        for(bit=0;bit<8;bit++) crc=(uint16_t)((crc>>1)^((crc&1U)?0xA001U:0U));
    }
    k=snprintf(tx+n,sizeof(tx)-(size_t)n,",%u",(unsigned)crc);
    return k>0 && (size_t)(n+k)<sizeof(tx) && Send(1U);
}

static void FlushBettingState(void)
{
    const GameAuthorityState *display;
    uint32_t credit,now;
    uint8_t step;
    uint8_t sent=0U;
    if(!ready || game.state!=GAME_STATE_BETTING || game.fault_code ||
       standby_state!=STANDBY_ANIMATION_OFF) fast_bet_pending=bet_resync=0U;
    if(bet_resync && !fast_bet_pending && (int32_t)(BoardTimer_Millis()-bet_resync_tick)>=0) {
        bet_resync=0U;
        betting_state_pending=1U;
    }
    if(!ready || (!cash_preview_pending && !betting_state_pending && !cash_steps.count)) return;
    if(!SerialPort_TxIdle() && !(fast_bet_pending && !cash_preview_pending && !cash_steps.count)) return;
    display=CashDisplay();
    now=BoardTimer_Millis();
    step=CashSteps_Next(&cash_steps,now,&credit);
    if(cash_steps.count && !step && !betting_state_pending) return;
    if(cash_steps.count && !step) credit=cash_steps.shown;
    if(cash_steps.count && CashBatch_OpenPhase(display->state) && !cash_payout_done_waiting) {
        cash_visual=*display;
        cash_visual.balance_points=credit;
        if(credit && cash_visual.state==GAME_STATE_IDLE) cash_visual.state=GAME_STATE_BETTING;
        display=&cash_visual;
    }
    if(cash_steps.count && (!CashBatch_OpenPhase(display->state) || cash_payout_done_waiting)) {
        sent=Balance(display,credit);
    } else
    if(!display->fault_code && standby_state==STANDBY_ANIMATION_OFF &&
       CashBatch_OpenPhase(display->state)) {
        uint32_t seq=GameAuthority_NextSequence(&game);
        if(display->state==GAME_STATE_BETTING && fast_bet_pending && !cash_steps.count &&
           !cash_preview_pending && !display->pending_payout_coins) {
            sent=SendFastBet(display,seq);
            if(sent) { bet_resync=1U; bet_resync_tick=now+150U; }
        } else if(display->state==GAME_STATE_BETTING) {
            sent=Send(ProtocolBuilder_ShowBetting(tx,sizeof(tx),display,seq));
            if(sent) bet_resync=0U;
        }
        else sent=Send(ProtocolBuilder_ShowIdle(tx,sizeof(tx),display,seq));
    } else if(cash_preview_pending) {
        if(!display->fault_code && display->state==GAME_STATE_PAYOUT &&
           (!CashPending() || cash.draft.state==GAME_STATE_PAYOUT)) sent=PayoutProgress(display);
        else if(game.state==GAME_STATE_PAYOUT && CashPending() && !cash.draft.pending_payout_coins)
            sent=Balance(&cash.draft,GameAuthority_DisplayCredit(&cash.draft));
        else sent=Balance(display,GameAuthority_DisplayCredit(display));
    } else betting_state_pending=0U;
    if(sent) {
        fast_bet_pending=0U;
        if(step) CashSteps_Sent(&cash_steps,credit,now);
        betting_state_pending=0U;
        if(!cash_steps.count) cash_preview_pending=0U;
    }
}
static void State(void)
{
    uint32_t seq;
    if(!ready) return;
    LinkStatus();
    critical_kind=0U;
    if(game.state!=GAME_STATE_BETTING) betting_state_pending=0;
    if(game.fault_code) {
        betting_state_pending=0;
        snprintf(tx,sizeof(tx),"SHOW_FAULT:seq=%lu,code=%lu,detail=PAYOUT_CHECK,recoverable=1",
            (unsigned long)GameAuthority_NextSequence(&game),(unsigned long)game.fault_code);
        Send(1); return;
    }
    if(standby_state!=STANDBY_ANIMATION_OFF) { StandbySend(); return; }
    switch(game.state) {
    case GAME_STATE_WAIT_RACE_OVER:
        TrackCritical(CRITICAL_RACE,game.race_seq,Send(ProtocolBuilder_ShowRace(tx,sizeof(tx),&game))); break;
    case GAME_STATE_WAIT_RESULT_OVER:
        TrackCritical(CRITICAL_RESULT,game.result_seq,Send(ProtocolBuilder_ShowResult(tx,sizeof(tx),&game))); break;
    case GAME_STATE_WIN_COLLECTING: Send(ProtocolBuilder_WinTransferUpdate(tx,sizeof(tx),&game)); break;
    case GAME_STATE_WIN_WAIT_START:
        seq=GameAuthority_NextSequence(&game);
        TrackCritical(CRITICAL_WIN_READY,seq,Send(ProtocolBuilder_ShowWinReady(tx,sizeof(tx),&game,seq))); break;
    case GAME_STATE_PAYOUT: PayoutProgress(CashDisplay()); break;
    case GAME_STATE_SETTING: SerialPort_SendLine("SERVICE_STATE:open=1"); break;
    case GAME_STATE_IDLE:
        if(CashPending() || cash_steps.count) cash_preview_pending=1U;
        else Send(ProtocolBuilder_ShowIdle(tx,sizeof(tx),&game,GameAuthority_NextSequence(&game)));
        break;
    case GAME_STATE_BETTING: betting_state_pending=1; break;
    default: Send(ProtocolBuilder_ShowBetting(tx,sizeof(tx),&game,GameAuthority_NextSequence(&game))); break;
    }
}
static void RetryCritical(uint32_t now)
{
    uint8_t built=0U;
    if(!ready || !critical_kind || critical_retries>=CRITICAL_RETRY_LIMIT ||
       (int32_t)(now-critical_retry_tick)<0 || !SerialPort_TxIdle()) return;
    if(critical_kind==CRITICAL_RACE && game.state==GAME_STATE_WAIT_RACE_OVER && game.race_seq==critical_seq)
        built=ProtocolBuilder_ShowRace(tx,sizeof(tx),&game);
    else if(critical_kind==CRITICAL_RESULT && game.state==GAME_STATE_WAIT_RESULT_OVER && game.result_seq==critical_seq)
        built=ProtocolBuilder_ShowResult(tx,sizeof(tx),&game);
    else if(critical_kind==CRITICAL_WIN_READY && game.state==GAME_STATE_WIN_WAIT_START)
        built=ProtocolBuilder_ShowWinReady(tx,sizeof(tx),&game,critical_seq);
    else { critical_kind=0U; return; }
    if(Send(built)) { critical_retries++; critical_retry_tick=now+CRITICAL_RETRY_MS; }
}
static void Reply(uint32_t req,const char *status)
{
    snprintf(tx,sizeof(tx),"CONTROL_RESULT:req=%lu,status=%s,rev=%lu",(unsigned long)req,status,(unsigned long)game.settings_revision);
    Send(1);
}
/* Do not charge every ordinary UART frame for management-only temporaries. */
static __attribute__((noinline)) void Control(const MachineRequest *r)
{
    uint8_t i; GameSettings settings;
    MachineLockStatus lock;
    if(r->type==MC_REPORT_CODE) {
        if(!loaded || !storage_ok || !lock_storage_ok || pending_save) { Reply(r->req,"STORAGE_ERROR"); return; }
        if(!report_request || r->base!=report_request) { Reply(r->req,"REPORT_EXPIRED"); return; }
        if(MachineReport_Calculate(&report_challenge)!=r->code) { Reply(r->req,"INVALID_CODE"); return; }
        if(game.last_report_request==r->req) {
            Reply(r->req,CompletePendingReport()?"OK":"STORAGE_ERROR"); Account(); LockState(); return;
        }
        if(game.ledger.flags || game.account_mode!=report_mode || game.account.report_count!=report_count ||
           memcmp(&report_ledger,&game.ledger,sizeof(report_ledger))) { Reply(r->req,"REPORT_EXPIRED"); return; }
        MachineLock_GetStatus(&lock);
        if(game.state!=GAME_STATE_SETTING && !lock.locked) { Reply(r->req,"BUSY"); return; }
        candidate=game;
        if(!GameAuthority_ReportBegin(&candidate,lock.locked?lock.challenge.h6_count:0U,r->req)) {
            Reply(r->req,"ACCOUNT_OVERFLOW"); return;
        }
        candidate.lock_base=NetCoins();
        if(!Commit() || !CompletePendingReport()) { Reply(r->req,"STORAGE_ERROR"); return; }
        Reply(r->req,"OK"); Account(); LockState(); State(); return;
    }
    if(game.ledger.flags&ACCOUNT_REPORT_PENDING) { Reply(r->req,"STORAGE_ERROR"); return; }
    if(r->type==MC_REPORT_GET) {
        unsigned attempt; uint32_t nonce=report_nonce;
        if(!loaded || !storage_ok || pending_save || !lock_storage_ok) { Reply(r->req,"STORAGE_ERROR"); return; }
        if(!registered_number[0]) { Reply(r->req,"IDENTITY_ERROR"); return; }
        if(report_request!=r->req) {
            for(attempt=0;attempt<8U;attempt++) {
                if(!WinnerControl_Draw(100000000U,&nonce)) { Reply(r->req,"RNG_ERROR"); return; }
                if(!report_request || nonce!=report_nonce) break;
            }
            if(attempt==8U) { Reply(r->req,"RNG_ERROR"); return; }
            MachineLock_GetStatus(&lock);
            if(!MachineProtocol_Report(report_snapshot,sizeof(report_snapshot),&game,registered_number,lock.total_minutes,nonce,r->req)) {
                Reply(r->req,"ACCOUNT_ERROR"); return;
            }
            report_nonce=nonce; report_request=r->req;
            (void)MachineProtocol_ReportChallenge(&report_challenge,&game,registered_number,lock.total_minutes,nonce);
            report_ledger=game.ledger; report_count=game.account.report_count; report_mode=game.account_mode;
        }
        SerialPort_SendLine(report_snapshot); return;
    }
    if(r->type==MC_SETTINGS_GET) { Settings(); return; }
    if(r->type==MC_ACCOUNT_GET) { account_view=(uint8_t)r->mode; Account(); return; }
    if(r->type==MC_LOCK_GET) { LockState(); return; }
    if(r->type==MC_AUDIO_GET) {
        if(!audio_storage && AudioSettings_Init()) memcpy(game.audio_levels,audio_config.levels,4U);
        AudioSettingsSnapshot(); return;
    }
    if(r->type==MC_AUDIO_SET) {
        uint8_t levels[4];
        if(game.state!=GAME_STATE_SETTING) { Reply(r->req,"BUSY"); return; }
        if(game.settings.machine_mode && game.settings.branch_number!=1U) { Reply(r->req,"HOST_ONLY"); AudioSettingsSnapshot(); return; }
        for(i=0;i<4U;i++) { if(r->values[i]>100U) { Reply(r->req,"INVALID_VALUE"); return; } levels[i]=(uint8_t)r->values[i]; }
        if(r->req==audio_config.request && !memcmp(levels,audio_config.levels,4U)) Reply(r->req,"OK");
        else if(r->base!=audio_config.revision) Reply(r->req,"CONFLICT");
        else if(!audio_storage || !AudioConfigSave(levels,r->req)) Reply(r->req,"STORAGE_ERROR");
        else { memcpy(game.audio_levels,levels,4U); Reply(r->req,"OK"); }
        AudioSettingsSnapshot(); return;
    }
    if(r->type==MC_LOCK_CODE) {
        MachineLock_GetStatus(&lock);
        if(!lock_storage_ok || !storage_ok || pending_save) Reply(r->req,"STORAGE_ERROR");
        else if(!lock.locked && r->req==last_unlock_req) Reply(r->req,"OK");
        else if(!lock.locked) Reply(r->req,"NOT_LOCKED");
        else if(MachineLock_Calculate(&lock.challenge)!=r->code) Reply(r->req,"INVALID_CODE");
        else {
            candidate=game;
            if(candidate.ledger.reported_lock!=lock.challenge.h6_count) {
                if(!GameAuthority_ReportUnlock(&candidate,lock.challenge.h6_count,r->req)) {
                    Reply(r->req,"ACCOUNT_OVERFLOW"); LockState(); return;
                }
                candidate.lock_base=NetCoins();
                if(!Commit()) { Reply(r->req,"STORAGE_ERROR"); LockState(); return; }
            }
            if(!MachineLock_Unlock(r->code,NetCoins())) { lock_storage_ok=0U; Reply(r->req,"STORAGE_ERROR"); }
            else { last_unlock_req=r->req; Reply(r->req,"OK"); State(); }
            Account();
        }
        LockState(); return;
    }
    if(standby_state!=STANDBY_ANIMATION_OFF) StandbyStop(BoardTimer_Millis());
    if(!lock_storage_ok || !storage_ok || pending_save) { Reply(r->req,"STORAGE_ERROR"); Settings(); return; }
    if(r->type==MC_LOCK_CONFIG) {
        MachineLock_GetStatus(&lock);
        if(game.state!=GAME_STATE_SETTING) Reply(r->req,"BUSY");
        else if(!authenticated) Reply(r->req,"AUTH_REQUIRED");
        else if(r->mode>2U || r->minutes>1000000U || r->coins>1000000U ||
                (r->mode==1U && !r->minutes) || (r->mode==2U && !r->coins)) Reply(r->req,"INVALID_VALUE");
        else if(lock.mode==r->mode && lock.interval_minutes==r->minutes && lock.profit_coins==r->coins) Reply(r->req,"OK");
        else if(r->base!=lock.revision) Reply(r->req,"CONFLICT");
        else if(!MachineLock_SetConfig(r->mode,r->minutes,r->coins,NetCoins())) { lock_storage_ok=0U; Reply(r->req,"STORAGE_ERROR"); }
        else { candidate=game; candidate.lock_base=NetCoins(); Reply(r->req,Commit()?"OK":"STORAGE_ERROR"); }
        LockState(); return;
    }
    if(r->type==MC_ACCOUNT_RESET || r->type==MC_FACTORY_RESET) {
        if(game.settings.machine_mode && game.settings.branch_number!=1U) { Reply(r->req,"HOST_ONLY"); return; }
        if(game.settings.machine_mode && game.link.phase>=2U) { Reply(r->req,"BUSY"); return; }
        if(r->req==game.last_report_request) { Reply(r->req,"OK"); Settings(); Account(); LockState(); return; }
        if(game.state!=GAME_STATE_SETTING) Reply(r->req,"BUSY");
        else if(r->base!=game.settings_revision) Reply(r->req,"CONFLICT");
        else if(!ResetMaintenance(r->type==MC_FACTORY_RESET,r->req,BoardTimer_Millis())) Reply(r->req,"STORAGE_ERROR");
        else { authenticated=0U; Reply(r->req,"OK"); }
        Settings(); Account(); LockState(); State(); return;
    }
    candidate=game;
    if(r->type==MC_ENTER) {
        WinnerControl_TestJackpot(0U);
        if(game.state!=GAME_STATE_SETTING && !GameAuthority_ToggleSetting(&candidate)) { Reply(r->req,"BUSY"); return; }
    } else if(r->type==MC_EXIT) {
        if(game.state==GAME_STATE_SETTING) GameAuthority_ToggleSetting(&candidate);
        authenticated=0;
    } else {
        if(game.state!=GAME_STATE_SETTING) { Reply(r->req,"BUSY"); return; }
        if(r->type==MC_AUTH) { authenticated=r->password==game.settings.system_password; Reply(r->req,authenticated?"OK":"AUTH_REQUIRED"); return; }
        if(r->type==MC_SETTINGS_APPLY) {
            if(registered_number[0] && r->values[14]!=registered_id) { Reply(r->req,"READ_ONLY"); return; }
            if(r->req==game.last_settings_request && r->base==game.last_settings_base) { Reply(r->req,"OK"); Settings(); return; }
            if(r->base!=game.settings_revision) { Reply(r->req,"CONFLICT"); Settings(); return; }
            if(r->values[29]!=game.settings.running_minutes) { Reply(r->req,"INVALID_VALUE"); return; }
            /* Local panel selection does not alter an accepted financial round. */
            if(r->values[28]!=game.settings.acceptor_source && r->values[28]<=1U) {
                uint8_t local_only=1U;
                for(i=0U;i<37U;i++) if(i!=28U && i!=31U && r->values[i]!=GameSettings_Get(&game.settings,i)) local_only=0U;
                if(r->values[31] || r->values[37]!=game.link.seconds) local_only=0U;
                for(i=38U;i<44U;i++) if(r->values[i]) local_only=0U;
                if(local_only) {
                    candidate.settings.acceptor_source=r->values[28];
                    if(++candidate.settings_revision==0U) candidate.settings_revision=1U;
                    candidate.last_settings_request=r->req; candidate.last_settings_base=r->base;
                    Reply(r->req,Commit()?"OK":"STORAGE_ERROR"); Settings(); return;
                }
            }
            if(game.settings.machine_mode && game.settings.branch_number>1U && r->values[22]) {
                static const uint8_t shared[]={0,1,3,6,7,8,9,10,11,12,18,19,20,24,25,26,33};
                for(i=0U;i<sizeof(shared);i++) if(r->values[shared[i]]!=GameSettings_Get(&game.settings,shared[i])) {
                    Reply(r->req,"HOST_ONLY"); Settings(); return;
                }
                if(r->values[37]!=game.link.seconds) { Reply(r->req,"HOST_ONLY"); Settings(); return; }
            }
            settings=game.settings;
            for(i=0;i<GAME_AUTHORITY_SETTINGS_COUNT;i++) {
                if(i==31 && r->values[i]==0) continue;
                if(!GameSettings_Set(&settings,i,r->values[i])) { Reply(r->req,"INVALID_VALUE"); return; }
            }
            if(GameAuthority_TotalBet(&candidate) || candidate.win_remaining_points || candidate.pending_payout_coins) {
                Reply(r->req,"BUSY"); return;
            }
            if(settings.multiplier_mode && !GameSettings_ApplyPreset(&settings,(uint8_t)settings.multiplier_mode)) { Reply(r->req,"INVALID_VALUE"); return; }
            if(game.settings.machine_mode && game.settings.branch_number==1U &&
               (settings.target_rtp_bp!=game.settings.target_rtp_bp || settings.return_band_bp!=game.settings.return_band_bp || settings.multiplier_mode!=game.settings.multiplier_mode)) {
                for(i=1U;i<8U;i++) if(race_link.peer_seen[i] &&
                    BoardTimer_Millis()-race_link.peer_seen[i]<6000U && (race_link.peer_bet[i] || race_link.peer_ready[i])) {
                    Reply(r->req,"BUSY"); return;
                }
            }
            if(!GameSettings_Validate(&settings)) { Reply(r->req,"INVALID_VALUE"); return; }
            if(r->values[37]<5U || r->values[37]>120U) { Reply(r->req,"INVALID_VALUE"); return; }
            if(settings.machine_mode && settings.branch_number!=1U && r->values[37]!=game.link.seconds) { Reply(r->req,"INVALID_VALUE"); return; }
            for(i=38U;i<44U;i++) if(r->values[i]!=0U) { Reply(r->req,"INVALID_VALUE"); return; }
            if(game.settings.machine_mode && game.link.phase>=2U) { Reply(r->req,"BUSY"); return; }
            candidate.link.seconds=(uint8_t)r->values[37];
            if(settings.machine_mode!=game.settings.machine_mode || settings.branch_number!=game.settings.branch_number) {
                uint32_t epoch=candidate.link.epoch,round=candidate.link.round;
                memset(&candidate.link,0,sizeof(candidate.link)); candidate.link.seconds=(uint8_t)r->values[37];
                candidate.link.epoch=epoch; candidate.link.round=round;
            }
            if(!authenticated && (settings.device_id!=game.settings.device_id || settings.system_formula!=game.settings.system_formula ||
                settings.system_password!=game.settings.system_password || settings.running_minutes!=game.settings.running_minutes)) {
                Reply(r->req,"AUTH_REQUIRED"); return;
            }
            if(!IsEmpty() && GameSettings_RequiresEmptyBalance(&game.settings,&settings)) {
                Reply(r->req,"BALANCE_NOT_EMPTY"); return;
            }
            candidate.settings=settings; if(++candidate.settings_revision==0) candidate.settings_revision=1;
            if(!settings.multiplier_mode && game.settings.multiplier_mode && !WinnerControl_NewRound(&candidate)) { Reply(r->req,"RNG_ERROR"); return; }
            if(!WinnerControl_ApplyScheme(&candidate,settings.target_rtp_bp/100U)) { Reply(r->req,"INVALID_VALUE"); return; }
            candidate.last_settings_request=r->req; candidate.last_settings_base=r->base;
            /* A new setting takes effect before the next stake, never during a race. */
            candidate.control.token_valid=0U;
            candidate.plan_dirty|=PLAN_DIRTY_SETTINGS; GameAuthority_UpdateOdds(&candidate);
        } else if(r->type==MC_REPORT || r->type==MC_CLEAR) {
            if(r->req==game.last_report_request) { Reply(r->req,"OK"); Account(); return; }
            if(r->base!=game.account.report_count || !authenticated) { Reply(r->req,authenticated?"CONFLICT":"AUTH_REQUIRED"); return; }
            if(candidate.account.report_count==UINT32_MAX || !AccountLedger_Report(&candidate.ledger)) { Reply(r->req,"ACCOUNT_OVERFLOW"); return; }
            candidate.account.report_coin_in=game.account.coin_in_count;
            candidate.account.report_coin_out=game.account.payout_count;
            candidate.account.report_in_value=game.account.coin_in_value;
            candidate.account.report_out_value=game.account.payout_value;
            candidate.account.report_count++; candidate.last_report_request=r->req;
        }
    }
    if(!Commit()) { Reply(r->req,"STORAGE_ERROR"); Settings(); return; }
    Reply(r->req,"OK"); Settings(); Account();
    if(r->type==MC_SETTINGS_APPLY) LockState();
    if(r->type==MC_EXIT) { SerialPort_SendLine("SERVICE_STATE:open=0"); State(); }
    else if(r->type==MC_ENTER) State();
}
static void SerialLine(const char *line)
{
    MachineRequest control; ProtocolRxMessage m;
    if(!strcmp(line,"FAST_BET:1")) { fast_bet_enabled=ready; return; }
#ifdef BOOT_APP_BASE
    if(!strcmp(line,"IAP_STATUS") || !strncmp(line,"IAP_ENTER:",10U)) {
        BootRecord r; uint32_t slot=(BOOT_APP_BASE==BOOT_APP_A)?0U:1U;
        unsigned long release=0;
        uint32_t active=Boot_Load(&r) && r.active==slot?r.release[slot]:0U;
        if(!strcmp(line,"IAP_STATUS")) {
            snprintf(tx,sizeof(tx),"IAP_APP:%lu:%u\r", (unsigned long)active,
                (unsigned)(storage_ok && !pending_save && !BootApp_UpgradeFinalizeRequired()));
            tx[strlen(tx)-1U]=0; Send(1U); return;
        }
        if(sscanf(line+10,"%lu",&release)!=1 || !release || release>UINT32_MAX) return;
        if(release<=active) {SerialPort_SendLine(release==active?"IAP_SAME":"IAP_OLDER"); return;}
        if(!loaded || !storage_ok || !lock_storage_ok || !AccountingIdle() || key_waiting ||
           unbooked_coin_sensors || unbooked_payout_sensors || unbooked_coins ||
           (game.settings.machine_mode && game.link.phase>1U) ||
           BootApp_UpgradeFinalizeRequired()) {SerialPort_SendLine("IAP_BUSY"); return;}
        if(SerialPort_SendLine("IAP_RESET")) {iap_reset_requested=1U;iap_reset_tick=BoardTimer_Millis();}
        return;
    }
#endif
    if (!strncmp(line,"AUDIO_RACE_OVER:",16U)) {
        if (ready && game.state==GAME_STATE_WAIT_RACE_OVER && !game.fault_code &&
            ProtocolParser_ParseLine(line+6,&m) && m.type==PROTOCOL_RX_RACE_OVER &&
            m.seq==game.race_seq && m.round==game.round_id)
            RaceAudio_Result(game.round_id,game.race_seq,game.winner_id,game.reward.partner_id);
        return;
    }
    if (RaceAudio_Command(line, game.race_seq, game.round_id)) return;
    if(MachineProtocol_Parse(line,&control)) {
        BoardIO_NotifyCommunicationActivity();
        if(CashPending()) {
            if(control.type==MC_SETTINGS_GET || control.type==MC_AUDIO_GET) cash_settings_waiting=1U;
            else if(control.type==MC_ACCOUNT_GET || control.type==MC_LOCK_GET) Control(&control);
            else Reply(control.req,"BUSY");
        } else Control(&control);
        return;
    }
    if(!ProtocolParser_ParseLine(line,&m)) return;
    BoardIO_NotifyCommunicationActivity();
    if(m.type==PROTOCOL_RX_UNITY_READY) {
        fast_bet_enabled=0U;
        RaceAudio_SetLinked(1U);
        ready=1; authenticated=0; Full();
        if(CashPending()) cash_settings_waiting=1U; else Settings();
        Account(); LockState();
        if(game.state==GAME_STATE_SETTING) State(); else if(!CashPending()) StandbyPoll(BoardTimer_Millis());
        return;
    }
    if(m.type==PROTOCOL_RX_ACK) {
        if(m.seq==full_seq) full_wait=0;
        if(m.seq==critical_seq) {
            /* Send credit after SHOW_RACE so its sequence cannot overtake the launch. */
            if(critical_kind==CRITICAL_RACE && game.state==GAME_STATE_WAIT_RACE_OVER && m.seq==game.race_seq)
                cash_preview_pending=1U;
            critical_kind=0U;
        }
        return;
    }
    if(m.type==PROTOCOL_RX_TEST_A || m.type==PROTOCOL_RX_PING_TEST) { SerialPort_SendLine(line); return; }
    if(CashPending() && (m.type==PROTOCOL_RX_RACE_OVER || m.type==PROTOCOL_RX_RESULT_OVER)) {
        if(strlen(line)<sizeof(cash_serial_waiting)) strcpy(cash_serial_waiting,line);
        return;
    }
    if(m.type==PROTOCOL_RX_DEMO_RACE_OVER) {
        if(standby_state==STANDBY_ANIMATION_RACE && m.seq==standby_seq && m.round==standby_round)
            StandbyShowResult(BoardTimer_Millis());
        return;
    }
    if(m.type==PROTOCOL_RX_DEMO_RESULT_OVER) {
        if(standby_state==STANDBY_ANIMATION_RESULT && m.seq==standby_seq && m.round==standby_round)
            StandbyStartRace(BoardTimer_Millis());
        return;
    }
    if (m.type == PROTOCOL_RX_RACE_OVER && game.state == GAME_STATE_WAIT_RACE_OVER &&
        m.seq == game.race_seq && m.round == game.round_id && !game.fault_code)
        RaceAudio_Result(game.round_id, game.race_seq, game.winner_id, game.reward.partner_id);
    if(!storage_ok || pending_save || (game.settings.machine_mode && race_link.paused)) return;
    candidate=game;
    if((m.type==PROTOCOL_RX_RACE_OVER && GameAuthority_HandleRaceOver(&candidate,m.seq,m.round,BoardTimer_Millis())) ||
       (m.type==PROTOCOL_RX_RESULT_OVER && GameAuthority_HandleResultOver(&candidate,m.seq,m.round))) {
        if(m.type==PROTOCOL_RX_RESULT_OVER && (candidate.bonus_active ||
           (!candidate.settings.machine_mode && !candidate.win_remaining_points)))
            candidate.result_deadline_tick=BoardTimer_Millis()+3000U;
        if(Commit()) State();
    }
}
static void Key(BoardKey key)
{
    uint8_t changed=0,fast=0,was_standby,deferred=0;
    uint32_t now=BoardTimer_Millis();
    MachineLockStatus lock;
    race_link.now=now;
    standby_restart_tick=now+STANDBY_RESTART_DELAY_MS;
    if(!lock_storage_ok || !storage_ok || pending_save) return;
    MachineLock_GetStatus(&lock);
    if(key==BOARD_KEY_REPORT) {
        if(lock.locked || game.state==GAME_STATE_SETTING) SerialPort_SendLine("MENU_KEY:key=REPORT");
        return;
    }
    if(lock.locked) {
        static const char *keys[]={"LEFT","RIGHT","UP","DOWN","BACK","CONFIRM","BACK","BACK","CONFIRM","BACK","NONE","NONE","NONE"};
        if((unsigned)key<sizeof(keys)/sizeof(keys[0])) { RaceAudio_Key(23U); if(!strcmp(keys[key],"NONE")) return; snprintf(tx,sizeof(tx),"MENU_KEY:key=%s",keys[key]); Send(1); } return;
    }
    if(key==BOARD_KEY_GAME) {
        if(game.state==GAME_STATE_WAIT_RESULT_OVER) {
            result_start_pending=1U;
            result_start_round=game.round_id;
            return;
        }
        if(result_start_guard && (game.state==GAME_STATE_IDLE || game.state==GAME_STATE_BETTING)) return;
    }
    /* While an earlier bet is being verified, edit the next snapshot only.
       Cash changes, link barriers and START still use the normal interlock. */
    if(CashPending() && (!cash.busy || cash.flight_flags==CASH_BET_EDIT) &&
       (!cash.dirty || cash.flags==CASH_BET_EDIT) && !cash_link_waiting &&
       game.state==GAME_STATE_BETTING && cash.draft.state==GAME_STATE_BETTING &&
       (key==BOARD_KEY_BET || (key>=BOARD_KEY_LION && key<=BOARD_KEY_CAMEL))) {
        if(RaceLink_CanBet(&race_link,&game)) {
            candidate=cash.draft;
            changed=key==BOARD_KEY_BET?GameAuthority_PlaceBet(&candidate):
                GameAuthority_PlaceAnimalBet(&candidate,(uint8_t)(key-BOARD_KEY_LION+1U));
            if(changed) {
                cash.draft=candidate;
                game.selected_id=candidate.selected_id;
                CashBatch_Accept(&cash,CASH_BET_EDIT);
                CashSteps_Reset(&cash_steps);
                if(ready) { betting_state_pending=1U; fast_bet_pending=fast_bet_enabled; }
                RaceAudio_Bet();
            }
        }
        return;
    }
    if(CashPending() && ((cash_link_waiting && (key==BOARD_KEY_OPEN || key==BOARD_KEY_WASH)) ||
       (key!=BOARD_KEY_OPEN && key!=BOARD_KEY_WASH &&
       key!=BOARD_KEY_UP && key!=BOARD_KEY_DOWN && key!=BOARD_KEY_LEFT && key!=BOARD_KEY_RIGHT))) {
        waiting_key=key; key_waiting=1U; return;
    }
    if((standby_state==STANDBY_ANIMATION_CONTINUE || standby_state==STANDBY_ANIMATION_SHOWCASE) &&
       key!=BOARD_KEY_SETTING && key!=BOARD_KEY_OPEN) {
        if(key==BOARD_KEY_GAME && ready) SerialPort_SendLine("UI:BET_REQUIRED");
        return;
    }
    was_standby=standby_state!=STANDBY_ANIMATION_OFF;
    if(was_standby) StandbyStop(now);
    if(game.state==GAME_STATE_SETTING) {
        static const char *keys[]={"LEFT","RIGHT","UP","DOWN","BACK","CONFIRM","BACK","BACK","CONFIRM","BACK","NONE","NONE","NONE"};
        if((unsigned)key<sizeof(keys)/sizeof(keys[0])) { RaceAudio_Key(23U); if(!strcmp(keys[key],"NONE")) return; snprintf(tx,sizeof(tx),"MENU_KEY:key=%s",keys[key]); Send(1); } return;
    }
    if(game.settings.machine_mode && race_link.paused && key!=BOARD_KEY_SETTING) {
        return;
    }
    if(CashPending() && game.state==GAME_STATE_IDLE && cash.draft.state==GAME_STATE_BETTING &&
       key<=BOARD_KEY_DOWN) {
        if(key==BOARD_KEY_LEFT || key==BOARD_KEY_UP) GameAuthority_SelectPrevious(&cash.draft);
        else GameAuthority_SelectNext(&cash.draft);
        game.selected_id=cash.draft.selected_id;
        if(ready) betting_state_pending=1U;
        RaceAudio_Key(28U);
        return;
    }
    if(key==BOARD_KEY_OPEN || key==BOARD_KEY_WASH || key==BOARD_KEY_EXCHANGE) {
        GameAuthorityState *draft=CashBatch_Edit(&cash,&game);
        uint32_t old_credit=GameAuthority_DisplayCredit(draft);
        if(key==BOARD_KEY_EXCHANGE) changed=GameAuthority_StartPayout(draft);
        else if(draft->state==GAME_STATE_WAIT_RACE_OVER || RaceLink_CanBet(&race_link,draft))
            changed=GameAuthority_ServiceCredit(draft,key==BOARD_KEY_OPEN);
        if(changed) {
            ApplyRegisteredNumber(draft);
            CashBatch_Accept(&cash,key==BOARD_KEY_EXCHANGE?CASH_START:CASH_SERVICE);
            if(key!=BOARD_KEY_EXCHANGE) {
                if(ready) CashSteps_Add(&cash_steps,old_credit,GameAuthority_DisplayCredit(draft),100U,now);
                cash_preview_pending=1U; RaceAudio_Key(43U);
            }
        }
        return;
    }
    candidate=game;
    switch(key) {
    case BOARD_KEY_UP:
    case BOARD_KEY_LEFT: changed=GameAuthority_SelectPrevious(&candidate); deferred=1; break;
    case BOARD_KEY_DOWN:
    case BOARD_KEY_RIGHT: changed=GameAuthority_SelectNext(&candidate); deferred=1; break;
    case BOARD_KEY_BET: if(RaceLink_CanBet(&race_link,&game)) changed=GameAuthority_PlaceBet(&candidate); deferred=2; break;
    case BOARD_KEY_LION: case BOARD_KEY_ELEPHANT: case BOARD_KEY_GORILLA:
    case BOARD_KEY_ZEBRA: case BOARD_KEY_GIRAFFE: case BOARD_KEY_CAMEL:
        if(RaceLink_CanBet(&race_link,&game)) changed=GameAuthority_PlaceAnimalBet(&candidate,(uint8_t)(key-BOARD_KEY_LION+1U));
        deferred=2; break;
    case BOARD_KEY_CANCEL:
        WinnerControl_TestJackpot(0U);
        if(RaceLink_CanBet(&race_link,&game)) changed=GameAuthority_CancelBets(&candidate);
        break;
    case BOARD_KEY_CONVERT:
        if(RaceLink_CanBet(&race_link,&game)) changed=GameAuthority_CycleBet(&candidate);
        break;
    case BOARD_KEY_SETTING:
        WinnerControl_TestJackpot(0U);
        changed=GameAuthority_ToggleSetting(&candidate);
        authenticated=0; break;
    case BOARD_KEY_GAME:
        if(GameAuthority_ReturnNoWin(&candidate)) { changed=1U; break; }
        if(game.settings.machine_mode && game.link.phase>=2U) {
            if(game.state==GAME_STATE_WIN_COLLECTING) RaceAudio_FastCollect();
            changed=GameAuthority_CollectLinked(&candidate,now); break;
        }
        if(ready && (game.state==GAME_STATE_BETTING || game.state==GAME_STATE_IDLE) &&
           !GameAuthority_TotalBet(&game) &&
           (!game.settings.machine_mode || RaceLink_CanBet(&race_link,&game))) {
            uint32_t repeat_total=GameAuthority_RepeatTotal(&game);
            if(!repeat_total || repeat_total>game.balance_points) {
                SerialPort_SendLine("UI:BET_REQUIRED");
                break;
            }
        }
        if(game.state==GAME_STATE_WIN_WAIT_START) changed=GameAuthority_StartWinCollect(&candidate,now);
        else if(game.state==GAME_STATE_WIN_COLLECTING) { RaceAudio_FastCollect(); changed=GameAuthority_FastFinishWinCollect(&candidate); fast=1; }
        else if(ready && game.settings.machine_mode) {
            if(RaceLink_CanBet(&race_link,&game)) {
                changed=GameAuthority_RepeatBet(&candidate); deferred=2;
                if(RACE_TEMP_JACKPOT_TEST && BoardIO_ReadInput(11U) && game.settings.branch_number==1U && GameAuthority_TotalBet(&candidate)) {
                    WinnerControl_TestJackpot(1U);
                }
            }
        }
        else if(ready) {
            if(RACE_TEMP_JACKPOT_TEST && BoardIO_ReadInput(11U)) WinnerControl_TestJackpot(1U);
            changed=GameAuthority_PrepareRace(&candidate,now);
            if(!changed) WinnerControl_TestJackpot(0U);
        }
        break;
    case BOARD_KEY_SERVICE_RESET: changed=GameAuthority_ServiceReset(&candidate); break;
    default: break;
    }
    if(changed && deferred) {
        /* Selection is display-only.  Bets are persisted once the player pauses,
         * while START still commits the complete round before SHOW_RACE. */
        if(deferred==2U) CashSteps_Reset(&cash_steps);
        ApplyGameplayChange(now,(uint8_t)(deferred==2U));
        if(CashPending()) cash.draft.selected_id=game.selected_id;
        if (deferred==2U) RaceAudio_Bet(); else RaceAudio_Key(28U);
        if(ready && !was_standby && game.state==GAME_STATE_BETTING && !game.fault_code) {
            betting_state_pending=1U;
            fast_bet_pending=fast_bet_enabled;
        } else State();
    }
    else if(changed && Commit()) {
        CashSteps_Reset(&cash_steps);
        if(key==BOARD_KEY_CANCEL) RaceAudio_Key(45U);
        if(key==BOARD_KEY_CONVERT) RaceAudio_Key(46U);
        if(key==BOARD_KEY_SETTING) RaceAudio_Key(23U);
        if(game.state==GAME_STATE_PAYOUT) payout_tick=BoardTimer_Millis();
        if(key==BOARD_KEY_SERVICE_RESET) Full();
        if(fast) Send(ProtocolBuilder_WinTransferDone(tx,sizeof(tx),&game,1));
        else State();
        if(key==BOARD_KEY_GAME && game.state==GAME_STATE_WAIT_RACE_OVER) Statistics();
        if(game.state==GAME_STATE_SETTING) { Settings(); Account(); }
    }
    else if(was_standby && ready) State();
}
static void CashNotify(uint8_t flags,GameState previous,uint32_t previous_fault)
{
    if(!ready) return;
    if((flags&CASH_PULSE) && previous==GAME_STATE_PAYOUT && game.state!=GAME_STATE_PAYOUT && !game.pending_payout_coins) {
        cash_payout_done_waiting=1U;
    } else if((flags&(CASH_START|CASH_FAULT)) || previous_fault!=game.fault_code) Full();
    /* Ordinary credit was already presented; don't replay a previous batch. */
    if((flags&CASH_PULSE) || game.state==GAME_STATE_SETTING) Account();
}
static void CashPoll(uint32_t now)
{
    uint8_t was_busy=cash.busy,result; GameState previous=game.state; uint32_t previous_fault=game.fault_code;
    if(!CashPending() || pending_save || !storage_ok || !lock_storage_ok) return;
    result=CashBatch_Poll(&cash,now);
    if(!was_busy && cash.busy) cash_started=now;
    if(result==1U) {
        uint32_t seq=game.seq; uint8_t selected=game.selected_id;
        uint32_t race_deadline=game.race_deadline_tick,result_deadline=game.result_deadline_tick;
        uint32_t collect_next=game.collect_next_tick,collect_deadline=game.collect_deadline_tick;
        game=cash.flight; game.seq=seq; game.selected_id=selected;
        game.race_deadline_tick=race_deadline; game.result_deadline_tick=result_deadline;
        game.collect_next_tick=collect_next; game.collect_deadline_tick=collect_deadline;
        if(cash.dirty) cash.draft.selected_id=selected;
        gameplay_save_pending=0U;
        cash_last_ms=now-cash_started; if(cash_last_ms>cash_max_ms) cash_max_ms=cash_last_ms;
        cash_batches++;
        CashNotify(cash.flight_flags,previous,previous_fault);
        if(now-cash_debug_tick>=2000U) {
            char line[144]; cash_debug_tick=now;
            snprintf(line,sizeof(line),"CASH:batches=%lu last_ms=%lu max_ms=%lu errors=%lu\r\n",
                (unsigned long)cash_batches,(unsigned long)cash_last_ms,(unsigned long)cash_max_ms,(unsigned long)cash_errors);
            DebugLog(line);
        }
    } else if(result==2U) {
        pending=cash.draft; memset(&cash,0,sizeof(cash));
        pending_save=1U; gameplay_save_pending=0U; storage_ok=0U;
        cash_errors++; retry_tick=now; StopPayout();
        cash_preview_pending=betting_state_pending=cash_payout_done_waiting=0U;
        CashSteps_Reset(&cash_steps);
        if(ready) Full();
        DebugLog("CASH:SAVE_FAILED inputs retained, payout stopped\r\n");
    }
}
static void PayoutOutput(uint32_t now)
{
    if(!storage_ok || pending_save || !lock_storage_ok || !CashBatch_MotorAllowed(&cash,&game)) {
        StopPayout(); return;
    }
    if(!payout_running) {
        BoardIO_WriteOutput((uint8_t)game.settings.payout_output,(uint8_t)game.settings.acceptor_type);
        payout_running=1U; payout_tick=now;
    }
    if(payout_running && now-payout_tick>=5000U) {
        GameAuthorityState *draft=CashBatch_Edit(&cash,&game);
        if(GameAuthority_PayoutTimeout(draft,now,payout_tick)) {
            StopPayout(); CashBatch_Accept(&cash,CASH_FAULT);
        }
    }
}
static void PollResultStart(uint32_t now)
{
    uint8_t betting=(uint8_t)(game.state==GAME_STATE_IDLE || game.state==GAME_STATE_BETTING);
    if(game.state==GAME_STATE_WAIT_RESULT_OVER || game.state==GAME_STATE_WIN_WAIT_START ||
       game.state==GAME_STATE_WIN_COLLECTING) was_result_phase=1U;
    if(betting && was_result_phase) {
        was_result_phase=0U;
        result_start_pending=0U;
        result_start_guard=1U;
        result_start_guard_until=now+500U;
        BoardIO_DiscardKey(BOARD_KEY_GAME);
        if(key_waiting && waiting_key==BOARD_KEY_GAME) key_waiting=0U;
    }
    if(result_start_guard && (int32_t)(now-result_start_guard_until)>=0) {
        BoardIO_DiscardKey(BOARD_KEY_GAME);
        if(key_waiting && waiting_key==BOARD_KEY_GAME) key_waiting=0U;
        result_start_guard=0U;
    }
    if(result_start_pending && result_start_round!=game.round_id) result_start_pending=0U;
    if(result_start_pending && !CashPending() && storage_ok && lock_storage_ok && !pending_save &&
       !(game.settings.machine_mode && race_link.paused) && game.state==GAME_STATE_WIN_WAIT_START) {
        result_start_pending=0U;
        BoardIO_DiscardKey(BOARD_KEY_GAME);
        Key(BOARD_KEY_GAME);
    }
}
void AppMain_Init(void)
{
    uint32_t reset_flags=RCU_RSTSCK;
    USART0_init();
    snprintf(tx,sizeof(tx),"BOOTDIAG:gd=" GD_RELEASE " reset=%08lX watchdog=%u software=%u power=%u brownout=%u\r\n",
        (unsigned long)reset_flags,(unsigned)!!(reset_flags&RCU_RSTSCK_FWDGTRSTF),
        (unsigned)!!(reset_flags&RCU_RSTSCK_SWRSTF),(unsigned)!!(reset_flags&RCU_RSTSCK_PORRSTF),
        (unsigned)!!(reset_flags&RCU_RSTSCK_BORRSTF));
    DebugLog(tx); DebugSerialPoll();
    rcu_all_reset_flag_clear();
    RaceAudio_SetDebugNotify(DebugLog);
#ifdef BOOT_APP_BASE
    /* The independent watchdog remains enabled after the bootloader jump. */
    fwdgt_counter_reload();
#endif
    BoardTimer_Init(); InputService_Init(); SerialPort_Init(USART2);
    RaceLink_Init(&race_link,(*(const uint32_t *)0x1fff7a10U)^(*(const uint32_t *)0x1fff7a14U)^(*(const uint32_t *)0x1fff7a18U));
    LinkWire_Init();
    LoadRegisteredNumber();
    GameAuthority_Init(&game); loaded=RuntimeStorage_Load(&game); ApplyRegisteredNumber(&game);
    AudioConfigInit(); memcpy(game.audio_levels,audio_config.levels,4U);
    if(loaded && game.state==GAME_STATE_SETTING) (void)GameAuthority_ToggleSetting(&game);
    recovered_win=loaded && game.win_remaining_points &&
        (game.state==GAME_STATE_WAIT_RESULT_OVER || game.state==GAME_STATE_WIN_WAIT_START || game.state==GAME_STATE_WIN_COLLECTING);
    if(recovered_win && game.state==GAME_STATE_WAIT_RESULT_OVER) game.state=GAME_STATE_WIN_WAIT_START;
    if(recovered_win && game.settings.machine_mode && game.state==GAME_STATE_WIN_COLLECTING) game.state=GAME_STATE_WIN_WAIT_START;
    lock_storage_ok=loaded && MachineLock_Init(BoardTimer_Millis());
    if(lock_storage_ok) lock_storage_ok=MachineLock_Rebase(game.lock_base);
    storage_ok=loaded && lock_storage_ok;
#ifdef BOOT_APP_BASE
    fwdgt_counter_reload();
#endif
    GameAuthority_RestoreTimers(&game,BoardTimer_Millis()); Configure(); StopPayout();
    RaceAudio_SetNotify(AudioNotify); RaceAudio_Resume(&game);
    runtime_tick=hello_tick=retry_tick=checkpoint_tick=payout_tick=BoardTimer_Millis();
    menu_clock_tick=BoardTimer_Millis();
    gameplay_save_pending=betting_state_pending=critical_kind=critical_retries=0U;
    last_unlock_req=0U;
    gameplay_save_tick=BoardTimer_Millis();
    standby_state=STANDBY_ANIMATION_OFF; standby_seq=standby_round=standby_deadline=0U;
    standby_rng=BoardTimer_Millis()^0xA341316CUL;
    standby_restart_tick=BoardTimer_Millis()+STANDBY_RESTART_DELAY_MS; standby_winner=0U;
#ifdef BOOT_APP_BASE
    boot_trial_confirmed=upgrade_state_preserved=0U; boot_trial_started=BoardTimer_Millis();
    if(BootApp_UpgradeFinalizeRequired()) storage_ok=0U;
#endif
    audioStoreSetService(AudioImportService);
    audioStoreSetProgress(AudioImportProgress);
    RaceAudio_PrepareLibrary();
    /* Import time is startup work, not elapsed race/collection/idle time. */
    GameAuthority_RestoreTimers(&game,BoardTimer_Millis());
    runtime_tick=hello_tick=retry_tick=checkpoint_tick=payout_tick=menu_clock_tick=BoardTimer_Millis();
    gameplay_save_tick=BoardTimer_Millis();
    standby_restart_tick=BoardTimer_Millis()+STANDBY_RESTART_DELAY_MS;
    SerialPort_SendLine("hello");
}
void AppMain_Poll(void)
{
#ifdef BOOT_APP_BASE
    if(iap_reset_requested) {
        fwdgt_counter_reload();
        SerialPort_Poll();
        if((SerialPort_TxIdle() && usart_flag_get(USART2,USART_FLAG_TC)) ||
           BoardTimer_Millis()-iap_reset_tick>=250U) NVIC_SystemReset();
        return;
    }
#endif
    DebugSerialPoll();
    char line[SERIAL_PORT_MAX_LINE_LENGTH+1]; BoardKey key; uint32_t now,n,raw_mask,bet_before; uint8_t changed,was_collecting,state_before,selected_before;
#ifdef BOOT_APP_BASE
    fwdgt_counter_reload();
#endif
    RaceAudio_SetLinked(ready);
    RaceAudio_SetPaused(game.settings.machine_mode && (race_link.paused || game.state==GAME_STATE_SETTING));
    RaceAudio_SetCollectPaused(!storage_ok || pending_save || race_link.paused);
    RaceAudio_Sync(&game,BoardTimer_Millis(),(int32_t)(race_link.due-BoardTimer_Millis()));
    RaceAudio_Poll();
    if (game.state == GAME_STATE_WAIT_RESULT_OVER && !game.fault_code)
        RaceAudio_Result(game.round_id, game.race_seq, game.winner_id, game.reward.partner_id);
    { MachineLockStatus status; MachineLock_GetStatus(&status);
      BoardIO_SetOperationMode((uint8_t)game.settings.acceptor_source,(uint8_t)(game.state==GAME_STATE_SETTING || status.locked)); }
    InputService_Poll(); SerialPort_Poll(); now=BoardTimer_Millis();
    PollResultStart(now);
    if(game.state==GAME_STATE_SETTING || (game.settings.machine_mode && race_link.paused)) {
        uint32_t elapsed=now-menu_clock_tick;
        game.race_deadline_tick+=elapsed; game.result_deadline_tick+=elapsed;
        game.collect_next_tick+=elapsed; game.collect_deadline_tick+=elapsed;
    }
    menu_clock_tick=now;
    raw_mask=BoardIO_TakeInputPressMask();
    if(!ready && raw_mask) {
        snprintf(tx,sizeof(tx),"IN_DIAG:mask=%07lX",(unsigned long)raw_mask);
        Send(1);
    }
#ifdef BOOT_APP_BASE
    BootApp_CheckDeadline(now);
    if(!boot_trial_confirmed && (uint32_t)(now-boot_trial_started)>=3000U) {
        BootApp_Confirm(); boot_trial_confirmed=1U;
    }
#endif
    n=BoardIO_TakeCoinCount();
    if(n) {
        coin_edges+=n;
        RaceAudio_Coin();
        standby_restart_tick=now+STANDBY_RESTART_DELAY_MS;
        if(standby_state!=STANDBY_ANIMATION_OFF) StandbyStop(now);
        if(UINT32_MAX-unbooked_coins>=n) unbooked_coins+=n;
        if(UINT32_MAX-unbooked_coin_sensors<n) { storage_ok=0U; StopPayout(); return; }
        unbooked_coin_sensors+=n;
    }
    if(!CashPending()) {
        if(cash_serial_waiting[0]) { strcpy(line,cash_serial_waiting); cash_serial_waiting[0]=0; SerialLine(line); }
        if(cash_settings_waiting) { cash_settings_waiting=0U; Settings(); }
    }
    while(!iap_reset_requested && SerialPort_GetLine(line,sizeof(line))) SerialLine(line);
    if(iap_reset_requested) return;
    now=BoardTimer_Millis();
    if(loaded && storage_ok && lock_storage_ok && !pending_save && !(game.ledger.flags&ACCOUNT_REPORT_PENDING)) {
        MachineLockStatus lock; uint8_t eligible;
        MachineLock_GetStatus(&lock);
        eligible=ready && !lock.locked && !game.fault_code &&
            (game.state==GAME_STATE_IDLE || game.state==GAME_STATE_BETTING);
        race_link.eligible=eligible;
        LinkWire_Poll(&race_link,&game,now,LinkPersist);
        {
            uint8_t paused=race_link.paused;
            (void)RaceLink_Poll(&race_link,&game,BoardTimer_Millis(),eligible,LinkPersist,LinkWire_Send);
            if(paused!=race_link.paused && ready) { LinkStatus(); link_status_tick=BoardTimer_Millis(); }
        }
        if(game.settings.machine_mode && standby_state!=STANDBY_ANIMATION_OFF) StandbyStop(now);
    }
    if(!CashPending()) cash_link_waiting=0U;
    if(ready && now-link_status_tick>=1000U) { LinkStatus(); link_status_tick=now; }
    LinkDebugStatus(BoardTimer_Millis());
    if((!loaded || !lock_storage_ok) && now-retry_tick>=1000) {
        retry_tick=now;
        if(!loaded) {
            loaded=RuntimeStorage_Load(&game);
            ApplyRegisteredNumber(&game);
            memcpy(game.audio_levels,audio_config.levels,4U);
            recovered_win=loaded && game.win_remaining_points &&
                (game.state==GAME_STATE_WAIT_RESULT_OVER || game.state==GAME_STATE_WIN_WAIT_START || game.state==GAME_STATE_WIN_COLLECTING);
            if(recovered_win && (game.state==GAME_STATE_WAIT_RESULT_OVER || game.settings.machine_mode)) game.state=GAME_STATE_WIN_WAIT_START;
        }
        lock_storage_ok=loaded && MachineLock_Init(now);
        if(lock_storage_ok) lock_storage_ok=MachineLock_Rebase(game.lock_base);
        storage_ok=loaded && lock_storage_ok;
        if(storage_ok) { GameAuthority_RestoreTimers(&game,now); RaceAudio_Resume(&game); Configure(); if(ready) { Full(); Settings(); LockState(); } }
    }
#ifdef BOOT_APP_BASE
    if(BootApp_UpgradeFinalizeRequired()) {
        storage_ok=0U;
        if(boot_trial_confirmed && loaded && lock_storage_ok) {
            if(!upgrade_state_preserved && PreserveUpgradeState(now)) upgrade_state_preserved=1U;
            if(upgrade_state_preserved && BootApp_UpgradeFinalizeComplete()) {
                storage_ok=1U;
                checkpoint_tick=now;
                if(ready) { Full(); Settings(); Account(); LockState(); }
            }
        }
        return;
    }
#endif
    if(loaded && storage_ok && !pending_save && lock_storage_ok && !key_waiting && !cash_serial_waiting[0] &&
       !cash_settings_waiting && !cash_link_waiting && !(game.ledger.flags&ACCOUNT_REPORT_PENDING) &&
       (unbooked_coins || unbooked_coin_sensors)) {
        GameAuthorityState *draft=CashBatch_Edit(&cash,&game);
        uint32_t old_credit=GameAuthority_DisplayCredit(draft);
        if(!AccountLedger_Sensors(&draft->ledger,unbooked_coin_sensors,0U)) { storage_ok=0U; StopPayout(); return; }
        unbooked_coin_sensors=0U;
        SeedAtFirstCoin(draft,now);
        while(unbooked_coins && GameAuthority_AddCoin(draft)) unbooked_coins--;
        if(ready) CashSteps_Add(&cash_steps,old_credit,GameAuthority_DisplayCredit(draft),draft->settings.coin_credit_points,now);
        CashBatch_Accept(&cash,CASH_COIN);
        cash_preview_pending=1U;
    }
    if(pending_save && lock_storage_ok && now-retry_tick>=1000) {
        candidate=pending;
        if(Commit()) {
            if(game.state==GAME_STATE_PAYOUT) payout_tick=now;
            if(ready) { Full(); Settings(); Account(); State(); }
        }
    }
    if(game.ledger.flags&ACCOUNT_REPORT_PENDING) {
        if(CompletePendingReport() && ready) { Reply(game.last_report_request,"OK"); Account(); LockState(); State(); }
        return;
    }
    n=BoardIO_TakePayoutCount();
    payout_edges+=n;
    if(UINT32_MAX-unbooked_payout_sensors<n) { storage_ok=0U; StopPayout(); return; }
    unbooked_payout_sensors+=n;
    if(unbooked_payout_sensors && loaded && storage_ok && !pending_save && lock_storage_ok) {
        GameAuthorityState *draft=CashBatch_Edit(&cash,&game);
        n=unbooked_payout_sensors;
        if(!AccountLedger_Sensors(&draft->ledger,0U,n)) { storage_ok=0U; StopPayout(); return; }
        unbooked_payout_sensors=0U;
        /* All sensor pulses count in G, even outside a commanded payout. A keeps its old meaning. */
        if(draft->state==GAME_STATE_PAYOUT && draft->pending_payout_coins) {
            uint32_t old_credit=GameAuthority_DisplayCredit(draft),unit=draft->payout_unit_locked;
            uint8_t excess=(uint8_t)(n>draft->pending_payout_coins);
            if(GameAuthority_ConfirmPayout(draft,excess?draft->pending_payout_coins:n)) {
                if(ready) CashSteps_Add(&cash_steps,old_credit,GameAuthority_DisplayCredit(draft),unit,now);
                payout_tick=now;
                if(excess) draft->fault_code=3U;
                if(!draft->pending_payout_coins || excess) StopPayout();
            } else { draft->fault_code=3U; StopPayout(); }
        }
        CashBatch_Accept(&cash,CASH_PULSE);
        cash_preview_pending=1U;
    }
    PollResultStart(BoardTimer_Millis());
    /* A queued START is a barrier: later coins remain counted, but cannot postpone it forever. */
    while(!cash_payout_done_waiting && (key_waiting || InputService_GetKeyPress(&key))) {
        uint8_t replayed=key_waiting;
        if(key_waiting) {
            if(CashPending()) break;
            key=waiting_key; key_waiting=0U;
        }
        state_before=(uint8_t)game.state; selected_before=game.selected_id;
        bet_before=GameAuthority_TotalBet(&game);
        n=replayed?0U:BoardIO_TakeCoinCount();
        if(n) {
            coin_edges+=n;
            RaceAudio_Coin();
            if(standby_state!=STANDBY_ANIMATION_OFF) StandbyStop(now);
            if(UINT32_MAX-unbooked_coin_sensors<n) { storage_ok=0U; StopPayout(); return; }
            unbooked_coin_sensors+=n;
            if(loaded && storage_ok && !pending_save && lock_storage_ok) {
                GameAuthorityState *draft=CashBatch_Edit(&cash,&game);
                uint32_t old_credit=GameAuthority_DisplayCredit(draft);
                SeedAtFirstCoin(draft,now);
                if(!AccountLedger_Sensors(&draft->ledger,unbooked_coin_sensors,0U)) { storage_ok=0U; StopPayout(); return; }
                unbooked_coin_sensors=0U;
                while(n && GameAuthority_AddCoin(draft)) n--;
                if(ready) CashSteps_Add(&cash_steps,old_credit,GameAuthority_DisplayCredit(draft),draft->settings.coin_credit_points,now);
                CashBatch_Accept(&cash,CASH_COIN);
                cash_preview_pending=1U;
            }
            unbooked_coins+=n;
        }
        Key(key);
        if(key_waiting) break;
        if(!ready) {
            snprintf(tx,sizeof(tx),"KEY_DIAG:key=%u,state=%u>%u,selected=%u>%u,bet=%lu>%lu,storage=%u,pending=%u",
                (unsigned)key,(unsigned)state_before,(unsigned)game.state,
                (unsigned)selected_before,(unsigned)game.selected_id,
                (unsigned long)bet_before,(unsigned long)GameAuthority_TotalBet(&game),
                (unsigned)storage_ok,(unsigned)pending_save);
            Send(1);
        }
        break;
    }
    now=BoardTimer_Millis();
    FlushBettingState();
    CashPoll(now);
    if(cash_payout_done_waiting && !cash_steps.count) {
        cash_payout_done_waiting=0U;
        Send(ProtocolBuilder_ShowPayoutDone(tx,sizeof(tx),&game,GameAuthority_NextSequence(&game),game.payout_done));
        Full(); StandbyStartContinue(now);
    }
    if(storage_ok && !pending_save && !CashPending()) {
        if(game.plan_dirty) WinnerControl_Evaluate(&game);
        if(gameplay_save_pending && (int32_t)(now-gameplay_save_tick)>=0) {
            if(game.state==GAME_STATE_BETTING && !game.fault_code && lock_storage_ok) {
                ApplyRegisteredNumber(&game);
                (void)CashBatch_Edit(&cash,&game);
                CashBatch_Accept(&cash,CASH_BET_EDIT);
                CashPoll(now);
            } else { candidate=game; (void)Commit(); }
        }
    }
    if(storage_ok && !pending_save && !CashPending()) {
        candidate=game; was_collecting=game.state==GAME_STATE_WIN_COLLECTING;
        changed=0U;
        if(!(game.settings.machine_mode && race_link.paused)) {
            changed=GameAuthority_HandleRaceTimeout(&candidate,now);
            if(!changed) changed=GameAuthority_HandleResultTimeout(&candidate,now);
            if(!changed) changed=GameAuthority_PollWinCollect(&candidate,now);
        }
        if(changed && Commit()) {
            if(was_collecting && !game.win_remaining_points && game.settings.machine_mode) Full();
            else if(was_collecting && !game.win_remaining_points) Send(ProtocolBuilder_WinTransferDone(tx,sizeof(tx),&game,0));
            else State();
        }
        if(now-runtime_tick>=1000) { game.account.runtime_seconds+=(now-runtime_tick)/1000; runtime_tick+=((now-runtime_tick)/1000)*1000; }
        if(now-checkpoint_tick>=60000) { checkpoint_tick=now; candidate=game; (void)Commit(); }
    }
    PayoutOutput(BoardTimer_Millis());
    CashEdgeLog(now);
    if(loaded) {
        MachineLockStatus lock;
        if(!MachineLock_Tick(now,LockSafe())) lock_storage_ok=0U;
        MachineLock_GetStatus(&lock);
        if(lock_storage_ok && !lock.locked && LockSafe() &&
           ((lock.mode==1U && lock.interval_minutes && lock.cycle_minutes>=lock.interval_minutes) ||
            (lock.mode==2U && lock.profit_coins && MachineLock_CycleProfitCoins(NetCoins())>=lock.profit_coins))) {
            if(MachineLock_TryLock(1U,LockProfit(),NetCoins(),game.account.coin_in_count,
                                   game.account.payout_count,now^game.seq^game.settings.device_id)) {
                StandbyStop(now); LockState();
            } else lock_storage_ok=0U;
        }
    }
    if(!game.settings.machine_mode && !CashPending() && !cash_payout_done_waiting) StandbyPoll(now);
    if(!ready && now-hello_tick>=1000) { SerialPort_SendLine("hello"); hello_tick=now; }
    if(full_wait && game.seq!=full_seq) full_wait=0U;
    if(ready && full_wait && now-snapshot_tick>=2000 && SerialPort_TxIdle()) {
        snapshot_tick=now;
        SerialPort_SendLine(full_frame);
    }
    RetryCritical(now);
    FlushBettingState();
    LinkAccountPoll(now);
}

StandbyAnimationState AppMain_GetStandbyAnimationState(void)
{ return standby_state; }

uint8_t AppMain_GetStandbyWinner(void)
{ return standby_winner; }
