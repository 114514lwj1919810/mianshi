#include "race_link.h"
#include <string.h>
/* Only the main loop runs transactions; UART IRQs merely buffer bytes. */
static GameAuthorityState transaction;
static const uint32_t bet_steps[]={1U,10U,50U};
/* READY covers durable lock/decision and this common launch lead-in. */
static uint32_t get(const uint8_t *p) { return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static void put(uint8_t *p,uint32_t v) { unsigned i; for(i=0;i<4;i++) p[i]=(uint8_t)(v>>(i*8U)); }
uint16_t RaceLink_Crc(const uint8_t *p,unsigned n)
{ uint16_t c=65535U; unsigned b; while(n--) { c^=*p++; for(b=0;b<8;b++) c=(c>>1)^((c&1U)?0xa001U:0U); } return c; }
static uint32_t config(const GameAuthorityState *s)
{
    uint32_t volumes=(uint32_t)s->audio_levels[0]|(uint32_t)s->audio_levels[1]<<8|
        (uint32_t)s->audio_levels[2]<<16|(uint32_t)s->audio_levels[3]<<24;
    return WinnerControl_TableCrc(WinnerControl_ConfigId(&s->settings))^s->settings.race_duration_ms*0x9e3779b9U^
        s->settings.result_duration_ms*0x85ebca6bU^s->settings.bet_points*0xc2b2ae35U^volumes*0x27d4eb2fU^
        s->settings.multiplier_mode*0x165667b1U^s->settings.lion_max_bet*0x27d4eb2fU^s->settings.other_max_bet*0x85ebca6bU^s->settings.return_band_bp*0x9e3779b1U^0x4c4e0009U;
}
void RaceLink_Init(RaceLink *l,uint32_t uid) { memset(l,0,sizeof(*l)); l->uid=uid; l->target=2U; }
static uint8_t same(const GameAuthorityState *s,const uint8_t *f)
{ return s->link.epoch==get(f+10) && s->link.round==get(f+14); }
static uint8_t store(RaceLink *l,GameAuthorityState *s,LinkJournal j,uint32_t now,LinkSave save)
{
    GameAuthorityState *n=&transaction; *n=*s;
    uint8_t mine=(uint8_t)(1U<<(l->id-1U));
    if(j.phase==3U && n->link.phase==2U) {
        if(!l->locked_bonus) return 0U;
        n->bonus_display=l->locked_bonus;
    }
    if(j.phase==3U && n->link.phase==2U && (j.members&mine)) {
        n->retry_valid=l->multiplier_valid && l->pending_decision.epoch==j.epoch &&
            l->pending_decision.round==j.round && l->pending_decision.outcome==j.outcome;
        n->retry_multiplier=l->pending_multiplier;
        if(!GameAuthority_PrepareLinked(n,j.outcome,now)) return 0U;
        n->retry_valid=n->retry_multiplier=0U;
        l->pending_decision=j; l->pending_multiplier=n->bonus_multiplier; l->multiplier_valid=1U;
    } else if(j.phase==3U && n->link.phase==2U && n->eleven.scheme_version==7U) {
        /* A coordinator sitting out the round still owns the network draw. */
        WinnerControl_AdvanceCombo(n,j.outcome);
    }
    if(j.phase==4U && n->state==GAME_STATE_RACE_PREPARE && (j.members&mine)) {
        /* PREPARE snapshots may have consumed a newer sequence before ARM. */
        n->race_seq=GameAuthority_NextSequence(n);
        n->state=GAME_STATE_WAIT_RACE_OVER;
        n->race_deadline_tick=l->due+n->settings.race_duration_ms+5000U+(n->reward.partner_id?15024U:0U);
    }
    if(j.phase==1U && n->link.phase>=5U && n->state==GAME_STATE_WIN_WAIT_START) {
        if(!GameAuthority_OpenLinked(n)) return 0U;
    }
    n->link=j;
    if(!save(n)) return 0U;
    if(j.phase==1U || j.phase>=3U) {
        l->pending_decision.phase=0U; l->multiplier_valid=0U;
    }
    *s=*n; return 1U;
}
/* V14: only replies reuse the master's settings bytes. No extra bus slots. */
static const uint8_t payload[16]={30,31,33,38,39,40,41,50,51,52,53,54,55,58,59,60};
static void put64(uint8_t *p,uint64_t n) { put(p,(uint32_t)n); put(p+4,(uint32_t)(n>>32)); }
static uint64_t get64(const uint8_t *p) { return get(p)|((uint64_t)get(p+4)<<32); }
static void report(RaceLink *l,const GameAuthorityState *s,uint8_t *f)
{
    uint8_t data[16]={0},page=l->report_page,i;
    if(l->report_round!=s->link.round) { l->report_round=s->link.round; page=0; }
    if(s->link.phase==2U) {
        /* V15 lock replies use otherwise idle seed, clock and preview bytes. */
        page=10;
        put64(f+18,s->account.bet_total);
        put(f+46,(uint32_t)s->account.commitment);
        put(data+12,(uint32_t)(s->account.commitment>>32));
        for(i=0;i<6;i++) {
            data[i*2]=(uint8_t)s->bets[i]; data[i*2+1]=(uint8_t)(s->bets[i]>>8);
        }
    } else {
        if(s->link.phase==3U) page=0;
        if(!page) { put64(data,s->account.bet_total); put64(data+8,s->account.commitment); }
        else if(page==1) {
            put64(data,s->statistics.jackpot_paid_points);
            put(data+8,(uint32_t)s->account.jackpot_count); put(data+12,s->statistics.bonus_hits);
        } else if(page<8) {
            put64(data,s->statistics.bets[page-2]); put64(data+8,s->statistics.awards[page-2]);
        } else for(i=0;i<3;i++) put(data+4*i,s->statistics.wins[(page-8)*3+i]);
    }
    f[61]=page;
    for(i=0;i<16;i++) f[payload[i]]=data[i];
}
static uint8_t read_report(RaceLink *l,const GameAuthorityState *s,const uint8_t *f)
{
    LinkAccount *a=&l->reports[f[4]-1];
    uint8_t data[16],page=f[61],i,committed=f[6]>=3U;
    for(i=0;i<16;i++) data[i]=f[payload[i]];
    if(f[6]==2U) {
        uint32_t total=0;
        uint8_t k=f[4]-1U;
        if(page!=10 || f[8]!=s->link.members) return 0;
        if(f[32]&64U) return 1; /* Pause vote only, never a new stake snapshot. */
        for(i=0;i<6;i++) {
            uint32_t stake=data[i*2]|((uint32_t)data[i*2+1]<<8);
            if(stake>(i?s->settings.other_max_bet:s->settings.lion_max_bet) ||
               (!i && stake!=get(f+42))) return 0;
            total+=stake;
        }
        if(total>s->settings.max_round_bet || total!=(f[56]|((uint32_t)f[57]<<8))) return 0;
        l->history[k]=get64(f+18);
        l->paid[k]=get(f+46)|((uint64_t)get(data+12)<<32);
        for(i=0;i<6;i++) l->stakes[k][i]=data[2*i]|((uint32_t)data[2*i+1]<<8);
        l->snapshot_epoch[k]=s->link.epoch; l->snapshot_round[k]=s->link.round;
        l->snapshot_members[k]=f[8];
        return 1;
    }
    if(page>=10) return 0;
    if(a->clear!=s->clear_epoch || a->round!=s->link.round || a->committed!=committed) {
        memset(a,0,sizeof(*a)); a->round=s->link.round; a->clear=s->clear_epoch; a->committed=committed;
    }
    if(!page) { a->bets=get64(data); a->awards=get64(data+8); }
    else if(page==1) { a->bonus=get64(data); a->combos=get(data+8); a->hits=get(data+12); }
    else if(page<8) { a->animal_bets[page-2]=get64(data); a->animal_awards[page-2]=get64(data+8); }
    else for(i=0;i<3;i++) a->wins[(page-8)*3+i]=get(data+4*i);
    a->valid|=(uint16_t)(1U<<page);
    return 1;
}
static void make(RaceLink *l,const GameAuthorityState *s,uint8_t *f,uint8_t kind,uint8_t dest,uint32_t now)
{
    uint16_t c; int32_t left=(int32_t)(l->due-now);
    unsigned step;
    memset(f,0,LINK_FRAME_SIZE); f[0]=0xa5; f[1]=0x5a; f[2]=15; f[3]=kind; f[4]=l->id; f[5]=dest;
    for(step=0U;step<3U;step++) if(bet_steps[step]==s->settings.bet_points) break;
    f[41]=(uint8_t)step;
    f[6]=s->link.phase; f[7]=s->link.outcome; f[8]=s->link.members; f[9]=s->link.seconds;
    if(kind==1U && s->link.phase==1U) {
        unsigned i; f[8]=1U;
        for(i=1U;i<8U;i++) if(l->peer_seen[i] && now-l->peer_seen[i]<5000U && l->peer_phase[i]) f[8]|=(uint8_t)(1U<<i);
    }
    put(f+10,s->link.epoch); put(f+14,s->link.round); put(f+18,s->link.seed);
    put(f+22,(uint32_t)left); put(f+26,config(s));
    f[30]=(uint8_t)s->settings.race_duration_ms; f[31]=(uint8_t)(s->settings.race_duration_ms>>8);
    f[33]=(uint8_t)(s->settings.result_duration_ms/500U);
    f[32]=(l->eligible?1U:0U)|(l->declined?2U:0U)|(l->conflict?4U:0U)|
        ((s->state==GAME_STATE_WIN_WAIT_START || s->state==GAME_STATE_WIN_COLLECTING)?8U:0U)|
        ((l->has_award || (s->link.phase>=3U && s->committed_award))?16U:0U)|
        ((s->state==GAME_STATE_WIN_WAIT_START && s->collect_fast_done)?32U:0U)|
        (s->state==GAME_STATE_SETTING?64U:0U)|((l->id==1U && l->paused)?128U:0U);
    put(f+34,l->uid); f[38]=(uint8_t)s->settings.branch_volume;
    f[39]=(uint8_t)s->settings.branch_type; f[40]=(uint8_t)s->settings.branch_source;
    if(kind==2U && s->state==GAME_STATE_SETTING && l->request[0]==0xa5U) {
        /* Report menu pause against the query without replacing a saved local round. */
        memcpy(f+10,l->request+10,8U);
    }
    put(f+42,s->link.phase<=2U?s->bets[0]:s->locked_bets[0]);
    put(f+46,s->link.phase>=3U?s->bonus_display:0U);
    if(kind==1U && s->link.phase==1U) put(f+46,s->settings.return_band_bp);
    memcpy(f+50,s->audio_levels,4U);
    f[54]=(uint8_t)s->settings.multiplier_mode;
    f[55]=(uint8_t)WinnerControl_ConfigId(&s->settings);
    { uint32_t bet=GameAuthority_TotalBet(s); f[56]=(uint8_t)bet; f[57]=(uint8_t)(bet>>8); }
    f[58]=(uint8_t)s->settings.lion_max_bet; f[59]=(uint8_t)(s->settings.lion_max_bet>>8);
    f[60]=(uint8_t)s->settings.other_max_bet; f[61]=(uint8_t)(s->settings.other_max_bet>>8);
    put(f+62,s->clear_host); put(f+66,s->clear_epoch);
    if(l->id==1U && s->clear_host!=l->uid) { put(f+62,0U); put(f+66,0U); }
    if(kind==2U) report(l,s,f);
    c=RaceLink_Crc(f,70); f[70]=(uint8_t)c; f[71]=(uint8_t)(c>>8);
}
void RaceLink_Receive(RaceLink *l,GameAuthorityState *s,const uint8_t *f,uint32_t now,LinkSave save)
{
    LinkJournal j; uint32_t crc=get(f+26); uint8_t id=f[4],pause_changed=0U;
    if(!s->settings.machine_mode || l->id<1U || l->id>8U) return;
    if(f[0]!=0xa5 || f[1]!=0x5a || f[2]!=15 || RaceLink_Crc(f,70)!=(uint16_t)(f[70]|f[71]<<8)) { l->rx_crc++; return; }
    if(((uint32_t)f[56]|(uint32_t)f[57]<<8)>60000U) return;
    if(f[3]==1U && (f[54]>6U || f[55]<100U || f[55]>=130U || f[41]>=3U ||
       f[50]>100U || f[51]>100U || f[52]>100U || f[53]>100U)) return;
    if(get(f+42)>10000U || (f[6]>=3U && (!get(f+46) || get(f+46)%100U || get(f+46)>1280500U))) return;
    if(l->id==1U && f[3]==1U && f[4]==1U && get(f+34)!=l->uid) { l->conflict=1U; return; }
    if((f[5]!=l->id && !(f[5]==0U && f[3]==1U && id==1U && l->id!=1U)) || id<1U || id>8U || f[6]>6U || f[9]<5U || f[9]>120U) return;
    l->rx_ok++;
    if(l->id==1U) {
        if(f[3]!=2U || id<2U || id!=l->target || !same(s,f)) return;
        if(f[6]==2U && !(f[32]&64U) && crc!=config(s)) return;
        if(f[6]>s->link.phase || (l->peer_round[id-1U]==s->link.round && f[6]<l->peer_phase[id-1U] && !(f[32]&64U))) return;
        /* A deliberately renumbered idle node must not leave its old menu vote behind. */
        if(s->link.phase==1U && get(f+34)) {
            unsigned old;
            for(old=1U;old<8U;old++) if(old!=id-1U && l->peer_uid[old]==get(f+34)) {
                l->peer_uid[old]=l->peer_seen[old]=0U;
                l->peer_menu[old]=l->peer_ready[old]=l->peer_phase[old]=0U;
                l->reports[old].valid=0U; l->peer_round[old]=0U;
            }
        }
        if(l->peer_uid[id-1U] && l->peer_uid[id-1U]!=get(f+34)) l->conflict=1U;
        if(l->conflict) return;
        if(crc==config(s) && (!s->clear_epoch || s->clear_host!=l->uid ||
           (get(f+62)==s->clear_host && get(f+66)==s->clear_epoch)) && !read_report(l,s,f)) return;
        l->peer_round[id-1U]=s->link.round;
        l->peer_uid[id-1U]=get(f+34); l->peer_seen[id-1U]=now;
        l->peer_lion[id-1U]=get(f+42);
        l->peer_bet[id-1U]=(uint32_t)f[56]|(uint32_t)f[57]<<8;
        l->response_until=now;
        l->peer_phase[id-1U]=crc==config(s)?f[6]:0U;
        if(f[6]>=3U && (f[7]!=s->link.outcome || get(f+18)!=s->link.seed || f[8]!=s->link.members || get(f+46)!=s->bonus_display)) l->peer_phase[id-1U]=0U;
        l->peer_ready[id-1U]=(uint8_t)(crc==config(s) && (f[32]&1U));
        if(s->clear_host==l->uid && s->clear_epoch &&
           (get(f+62)!=s->clear_host || get(f+66)!=s->clear_epoch)) {
            l->peer_ready[id-1U]=l->peer_phase[id-1U]=0U;
        }
        l->peer_declined[id-1U]=(uint8_t)((f[32]&2U)!=0U);
        l->peer_menu[id-1U]=(uint8_t)(crc==config(s) && (f[32]&64U)!=0U);
        l->peer_result[id-1U]=(uint8_t)((f[32]&8U)!=0U);
        l->peer_settled[id-1U]=(uint8_t)((f[32]&32U)!=0U);
        if(f[32]&16U) l->has_award=1U;
        if(l->recovering && f[6]==s->link.phase && f[6]>=4U && crc==config(s)) {
            int32_t left=(int32_t)get(f+22)-(int32_t)LINK_FRAME_WIRE_MS;
            if(left>=-90000 && left<=120000) { l->due=now+(uint32_t)left; l->recovering=0U; }
        }
        if(f[32]&4U) l->conflict=1U;
        l->next_poll=now+35U; return;
    }
    if(f[3]!=1U || id!=1U) return;
    if(get(f+66)) {
        uint32_t host=get(f+62),epoch=get(f+66);
        if(host!=get(f+34) || !host) return;
        if(s->clear_host==host && s->clear_epoch>epoch) { l->connected=0U; return; }
        if(s->clear_host!=host || s->clear_epoch!=epoch) {
            GameAuthorityState *n=&transaction; *n=*s; GameAuthority_AccountSync(n);
            GameAuthority_ResetActiveAccount(n);
            n->clear_host=host; n->clear_epoch=epoch;
            if(!save(n)) { l->connected=0U; return; }
            *s=*n;
        }
    }
    /* A new step affects future presses, never the value of existing stakes. */
    if(f[6]==1U && !s->win_remaining_points && !s->pending_payout_coins &&
       (s->state==GAME_STATE_IDLE || s->state==GAME_STATE_BETTING ||
        (s->state==GAME_STATE_WIN_WAIT_START && s->collect_fast_done) ||
        (s->state==GAME_STATE_SETTING && s->setting_resume_state<=GAME_STATE_BETTING))) {
        GameAuthorityState *n=&transaction; *n=*s;
        if(n->state==GAME_STATE_WIN_WAIT_START && !GameAuthority_OpenLinked(n)) return;
        n->settings.race_duration_ms=(uint32_t)f[30]|(uint32_t)f[31]<<8;
        n->settings.result_duration_ms=(uint32_t)f[33]*500U;
        n->settings.branch_volume=f[38]; n->settings.branch_type=f[39]; n->settings.branch_source=f[40];
        n->settings.acceptor_type=f[39];
        n->settings.bet_points=bet_steps[f[41]];
        n->settings.return_band_bp=get(f+46);
        { static const uint32_t rates[]={9800U,9600U,9500U,9200U,9000U};
          if(!GameSettings_ApplyPreset(&n->settings,(uint8_t)((f[55]-100U)%6U+1U))) return;
          n->settings.multiplier_mode=f[54]; n->settings.target_rtp_bp=rates[(f[55]-100U)/6U];
          n->settings.lion_max_bet=(uint32_t)f[58]|(uint32_t)f[59]<<8;
          n->settings.other_max_bet=(uint32_t)f[60]|(uint32_t)f[61]<<8;
          if(GameAuthority_TotalBet(s) && WinnerControl_ConfigId(&n->settings)!=WinnerControl_ConfigId(&s->settings)) {
              l->mismatch=1U; l->connected=0U; return;
          }
          GameAuthority_UpdateOdds(n); }
        memcpy(n->audio_levels,f+50,4U);
        n->link.seconds=f[9];
        if(GameSettings_Validate(&n->settings) && config(n)==crc &&
           (memcmp(&n->settings,&s->settings,sizeof(n->settings)) || n->link.seconds!=s->link.seconds || memcmp(n->audio_levels,s->audio_levels,4U))) {
            if(++n->settings_revision==0U) n->settings_revision=1U;
            if(save(n)) *s=*n;
        }
    }
#ifdef LINK_SIMULATOR
    /* Bench fixture only: it has no real credits or persistent accounting. */
    s->settings.race_duration_ms=(uint32_t)f[30]|(uint32_t)f[31]<<8;
    s->settings.result_duration_ms=(uint32_t)f[33]*500U;
    s->settings.branch_volume=f[38]; s->settings.branch_type=f[39]; s->settings.branch_source=f[40];
    s->settings.bet_points=bet_steps[f[41]];
    memcpy(s->audio_levels,f+50,4U);
    { uint32_t plan; for(plan=90;plan<=98;plan++) {
        s->eleven.scheme_id=plan; s->settings.target_rtp_bp=plan*100U;
        if(config(s)==crc) break;
      }
      if(plan>98U) { s->eleven.scheme_id=95; s->settings.target_rtp_bp=9500; }
    }
#endif
    if(l->peer_uid[0] && l->peer_uid[0]!=get(f+34)) l->conflict=1U;
    l->peer_uid[0]=get(f+34);
    l->seen=now; l->mismatch=(uint8_t)(crc!=config(s)); l->connected=(uint8_t)(!l->mismatch && !l->conflict);
    if(f[5]!=0U) { l->reply=1U; l->reply_due=now+30U; }
    if(!l->connected) return;
    pause_changed=(uint8_t)(l->remote_paused!=((f[32]&128U)!=0U));
    l->remote_paused=(uint8_t)((f[32]&128U)!=0U);
    if(s->state==GAME_STATE_SETTING) { memcpy(l->request,f,LINK_FRAME_SIZE); return; }
    if(f[6]>=3U) l->locked_bonus=get(f+46);
    if(f[32]&16U) l->has_award=1U;
    if(f[6]==1U) l->joined=(uint8_t)((f[8]&(1U<<(l->id-1U)))!=0U);
    j.epoch=get(f+10); j.round=get(f+14); j.seed=get(f+18); j.phase=f[6]; j.outcome=f[7]; j.members=f[8]; j.seconds=f[9];
    if(j.phase==1U) { l->declined=0U; l->clock_synced=0U; l->has_award=0U; }
    if(!j.epoch || !j.round || !j.phase || (j.phase>=3U && j.outcome>=11U)) return;
    if(same(s,f) && j.phase<s->link.phase) return;
    if(j.epoch==s->link.epoch && j.round<s->link.round) return;
    if(!same(s,f)) {
#ifdef LINK_SIMULATOR
        if(s->link.phase==0U && j.phase>=2U && l->eligible) {
            LinkJournal part=j; part.phase=1U;
            if(!store(l,s,part,now,save)) return;
            for(part.phase=2U;part.phase<=j.phase;part.phase++) {
                l->due=now+(uint32_t)((int32_t)get(f+22)-(int32_t)LINK_FRAME_WIRE_MS);
                if(!store(l,s,part,now,save)) return;
            }
            return;
        }
#endif
        if(j.phase!=1U || s->state==GAME_STATE_RACE_PREPARE || s->state==GAME_STATE_WAIT_RACE_OVER) return;
        if(s->state==GAME_STATE_WAIT_RESULT_OVER ||
           (s->state==GAME_STATE_WIN_WAIT_START && !s->collect_fast_done)) return;
        if(store(l,s,j,now,save)) { l->due=now+((int32_t)get(f+22)>(int32_t)LINK_FRAME_WIRE_MS?(int32_t)get(f+22)-(int32_t)LINK_FRAME_WIRE_MS:0); }
        return;
    }
    if(j.phase==1U || j.phase>=4U) {
        int32_t left=(int32_t)get(f+22)-(int32_t)LINK_FRAME_WIRE_MS;
        /* Never restart a locally armed race on repeated status frames. */
        if(j.phase==1U || s->link.phase!=j.phase || !l->clock_synced ||
           (j.phase>=5U && (l->remote_paused || pause_changed))) l->due=now+(uint32_t)left;
        if(j.phase==4U && !l->clock_synced) {
            l->clock_synced=1U;
            if(s->link.phase==4U && s->state==GAME_STATE_WAIT_RACE_OVER && (j.members&(1U<<(l->id-1U)))) {
                transaction=*s; transaction.race_deadline_tick=l->due+transaction.settings.race_duration_ms+5000U+(transaction.reward.partner_id?15024U:0U);
                if(save(&transaction)) *s=transaction;
            }
        }
        if(j.phase>=5U) l->clock_synced=1U;
    }
    if(j.phase==s->link.phase) {
        if(j.phase==2U && j.members!=s->link.members && !(j.members & ~s->link.members))
            (void)store(l,s,j,now,save);
        return;
    }
    if(j.phase!=s->link.phase+1U) return;
    if(j.phase==2U && (j.members&(1U<<(l->id-1U))) && !l->eligible) { l->declined=1U; return; }
    l->declined=0U;
    (void)store(l,s,j,now,save);
}
uint8_t RaceLink_CanBet(const RaceLink *l,const GameAuthorityState *s)
{ return !s->settings.machine_mode || (l->connected && l->joined && !l->conflict && !l->paused && s->link.phase==1U && (int32_t)(l->due-l->now)>0); }
uint8_t RaceLink_Poll(RaceLink *l,GameAuthorityState *s,uint32_t now,uint8_t eligible,LinkSave save,LinkSend send)
{
    uint8_t frame[LINK_FRAME_SIZE],i,mask,all,event=0U; uint32_t random;
    LinkJournal j=s->link;
    l->eligible=eligible; l->seen=l->id==1U?now:l->seen;
    if(l->mode!=s->settings.machine_mode || l->id!=s->settings.branch_number) {
        uint32_t uid=l->uid; RaceLink_Init(l,uid); l->mode=(uint8_t)s->settings.machine_mode; l->id=(uint8_t)s->settings.branch_number;
        l->due=now+(s->link.phase==5U?(s->reward.partner_id?3000U:10000U):5000U);
        if(s->link.phase==1U) l->due=now+(s->link.seconds?s->link.seconds:20U)*1000U;
        l->recovering=(uint8_t)(l->id==1U && s->link.phase>=4U);
        l->locked_bonus=s->bonus_display;
    }
    if(!l->mode) return 0U;
    GameAuthority_AccountSync(s);
    {
        uint8_t pause=(uint8_t)(s->state==GAME_STATE_SETTING || (l->id!=1U && l->remote_paused));
        if(l->id==1U) for(i=1;i<8U;i++) if(l->peer_menu[i] && (j.phase==1U || (j.members&(1U<<i)))) pause=1U;
        if(l->pause_tick && (pause || l->paused)) l->due+=now-l->pause_tick;
        l->pause_tick=now; l->paused=pause;
        if(pause) l->eligible=0U;
    }
    l->now=now;
    if(s->link.phase>=3U && s->committed_award) l->has_award=1U;
    if(l->id!=1U && now-l->seen>6000U) l->connected=0U;
    if(l->conflict) l->connected=0U;
    if(l->id==1U && !l->conflict) {
        l->connected=1U;
        l->joined=1U;
        if(l->paused) goto send_status;
        if(!j.epoch || !j.round || !j.phase) {
            if(!j.epoch) {
                if(!WinnerControl_Draw(0xffffffffU,&random) || !random) return 0U;
                j.epoch=random; j.round=0U;
            }
            if(j.round==0xffffffffU) return 0U;
            j.round++; j.phase=1U; j.outcome=255U; j.seed=0; j.members=0U;
            if(j.seconds<5U || j.seconds>120U) j.seconds=20U;
            l->due=now+j.seconds*1000U; if(!store(l,s,j,now,save)) return 0U;
        }
        if(j.phase==1U && (int32_t)(now-l->due)>=0) {
            mask=eligible?1U:0U;
            for(i=1;i<8;i++) if(l->peer_round[i]==j.round && l->peer_phase[i]==1U && l->peer_seen[i] && now-l->peer_seen[i]<5000U && l->peer_ready[i]) mask|=(uint8_t)(1U<<i);
            if(mask) { j.members=mask; j.phase=2U; if(store(l,s,j,now,save)) event=1U; }
            else l->due=now+1000U;
        } else if(j.phase==2U || j.phase==3U) {
            if(j.phase==2U) {
                uint8_t old=j.members;
                for(i=1;i<8;i++) if(l->peer_declined[i]) j.members&=(uint8_t)~(1U<<i);
                if(j.members!=old) { if(!store(l,s,j,now,save)) return 0U; }
                if(!j.members) {
                    if(j.round==0xffffffffU) return 0U;
                    j.round++; j.phase=1U; j.outcome=255U; j.seed=0U;
                    l->due=now+j.seconds*1000U; (void)store(l,s,j,now,save); return 1U;
                }
            }
            all=1U;
            for(i=1;i<8;i++) if((j.members&(1U<<i)) && (!l->peer_seen[i] || now-l->peer_seen[i]>5000U || l->peer_round[i]!=j.round ||
                l->peer_phase[i]!=j.phase || (j.phase==2U && (l->snapshot_epoch[i]!=j.epoch ||
                l->snapshot_round[i]!=j.round || l->snapshot_members[i]!=j.members)))) all=0U;
            if(all) {
                if(j.phase==2U) {
                    uint32_t sums[6]={0}; uint8_t a;
                    uint64_t history=0,paid=0;
                    for(i=0U;i<8U;i++) if(j.members&(1U<<i)) {
                        uint64_t b=i?l->history[i]:s->account.bet_total;
                        uint64_t p=i?l->paid[i]:s->account.commitment;
                        if(UINT64_MAX-history<b || UINT64_MAX-paid<p) return 0U;
                        history+=b; paid+=p;
                        for(a=0U;a<6U;a++) sums[a]+=i?l->stakes[i][a]:s->bets[a];
                    }
                    if(l->pending_decision.phase==3U && l->pending_decision.epoch==j.epoch &&
                       l->pending_decision.round==j.round && l->pending_decision.members==j.members) {
                        j=l->pending_decision;
                        l->locked_bonus=l->pending_ceiling;
                    } else {
                        transaction=*s;
                        if(!WinnerControl_LockBonus(&transaction,sums[0])) return 0U;
                        l->locked_bonus=transaction.bonus_display;
                        if(!WinnerControl_PickSnapshot(s,sums,history,paid,&j.outcome) || !WinnerControl_Draw(0xffffffffU,&j.seed)) return 0U;
                        j.phase=3U;
                        l->pending_decision=j; l->pending_ceiling=l->locked_bonus;
                    }
                } else { j.phase=4U; l->due=now; }
                if(store(l,s,j,now,save)) event=1U;
            }
        } else if(j.phase==4U || j.phase==5U) {
            all=(uint8_t)(!(j.members&1U) || ((s->state==GAME_STATE_WIN_WAIT_START || s->state==GAME_STATE_WIN_COLLECTING) && (j.phase==4U || s->collect_fast_done)));
            for(i=1;i<8;i++) if((j.members&(1U<<i)) &&
                (!l->peer_seen[i] || now-l->peer_seen[i]>5000U || l->peer_phase[i]!=j.phase ||
                 (j.phase==4U?!l->peer_result[i]:!l->peer_settled[i]))) all=0U;
            if(all) {
                if(j.phase==4U) { j.phase=5U; l->due=now+(s->reward.partner_id?3000U:10000U); }
                else if((int32_t)(now-l->due)>=0) { j.phase=6U; l->due=now; }
                else goto send_status;
                if(store(l,s,j,now,save)) event=1U;
            }
        } else if(j.phase==6U && (int32_t)(now-l->due)>=0) {
            if(j.round==0xffffffffU) return 0U;
            j.round++; j.phase=1U; j.outcome=255U; j.seed=0U; j.members=0U;
            l->due=now+j.seconds*1000U; if(store(l,s,j,now,save)) event=1U;
            l->has_award=0U;
        }
send_status:
        /* A broadcast must not overlap the addressed slave's reply window. */
        if((int32_t)(now-l->response_until)>=0 &&
           (l->broadcast_phase!=s->link.phase || l->broadcast_pause!=l->paused ||
            l->open_broadcast_round!=s->link.round || now-l->broadcast_tick>=1000U)) {
            make(l,s,frame,1U,0U,now);
            if(send(frame)) {
                l->open_broadcast_round=s->link.round; l->broadcast_phase=s->link.phase;
                l->broadcast_pause=l->paused; l->broadcast_tick=now;
                if((int32_t)(l->next_poll-now)<80) l->next_poll=now+80U;
            }
            goto done_poll;
        }
        if((int32_t)(now-l->next_poll)>=0) {
            unsigned attempts; uint8_t probing=0U;
            l->target=l->poll_cursor>=8U?2U:l->poll_cursor+1U;
            if(l->target<2U) l->target=2U;
            /* Do not spend the READY window polling absent, non-participating IDs. */
            if(j.phase>=2U && (j.members&0xfeU)) {
                for(attempts=0U;attempts<7U && !(j.members&(1U<<(l->target-1U)));attempts++)
                    l->target=l->target>=8U?2U:l->target+1U;
            } else if(j.phase==1U) {
                uint8_t online=0U;
                for(i=1U;i<8U;i++) if(l->peer_seen[i] && now-l->peer_seen[i]<5000U) online|=(uint8_t)(1U<<i);
                if(online && (!l->discovery_done || now-l->probe_tick>=1500U)) {
                    l->probe=l->probe>=8U?2U:l->probe+1U;
                    if(l->probe<2U) l->probe=2U;
                    if(l->probe==8U) l->discovery_done=1U;
                    l->target=l->probe; l->probe_tick=now;
                    probing=1U;
                } else if(online) {
                    for(attempts=0U;attempts<7U && !(online&(1U<<(l->target-1U)));attempts++)
                        l->target=l->target>=8U?2U:l->target+1U;
                }
            }
            if(!probing) l->poll_cursor=l->target;
            make(l,s,frame,1U,l->target,now);
            if(send(frame)) { l->next_poll=now+350U; l->response_until=now+320U; }
        }
    } else if(l->id!=1U && l->reply && (int32_t)(now-l->reply_due)>=0) {
        /* Never start a stale response in another node's slot after a slow EEPROM write. */
        if(now-l->reply_due>110U) { l->reply=0U; goto done_poll; }
        make(l,s,frame,2U,1U,now);
        if(send(frame)) { l->reply=0U; l->report_page=frame[61]>=9U?0U:frame[61]+1U; }
    }
done_poll:
    l->phase=s->link.phase; l->epoch=s->link.epoch; l->round=s->link.round; l->seed=s->link.seed;
    l->members=s->link.members; l->outcome=s->link.outcome;
    if(!l->paused && s->link.phase==5U && (s->link.members&(1U<<(l->id-1U))) && (int32_t)(now-l->due)>=0) {
        transaction=*s;
        if(GameAuthority_SettleLinked(&transaction) && save(&transaction)) { *s=transaction; event=1U; }
    }
    /* Phase 3 remains durable until the coordinator confirms all members. */
    return event;
}
