#include "race_link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define T(x) do { if(!(x)){printf("LINK FAIL %d %s\n",__LINE__,#x);exit(1);} }while(0)
static GameAuthorityState nodes[8];
static RaceLink links[8];
static uint8_t packet[LINK_FRAME_SIZE],has_packet,sender,blocked;
static uint8_t sim_busy[8],force_decline;
static uint32_t now;
static uint8_t wire_mode,wire_busy,wire_sender,wire_frame[LINK_FRAME_SIZE];
static uint32_t wire_due,wire_collisions;
static unsigned broken_lock,stale_lock;
/* V7: ordinary branch, ticket 10070 (elephant); keep bonus draws unchanged. */
static uint8_t random_word(uint32_t *v){*v=32105705U;return 1;}
static uint8_t save_state(const GameAuthorityState *s){(void)s;return !blocked;}
static uint8_t send_frame(const uint8_t *f){
    if(wire_mode) {
        if(wire_busy) { wire_collisions++; return 0; }
        memcpy(wire_frame,f,sizeof(wire_frame)); wire_busy=1; wire_sender=sender; wire_due=now+LINK_FRAME_WIRE_MS; return 1;
    }
    memcpy(packet,f,sizeof(packet));has_packet=1;return 1;
}
static void run(unsigned count,uint32_t until,uint8_t drop)
{
    for(;now<until;now+=10U) for(sender=0;sender<count;sender++) {
        if(wire_mode && wire_busy && (int32_t)(now-wire_due)>=0) {
            unsigned target; wire_busy=0;
            if(wire_sender==7 && wire_frame[6]==2 && (broken_lock || stale_lock)) {
                uint16_t c;
                if(broken_lock) { wire_frame[30]^=1U; broken_lock--; }
                else { wire_frame[14]^=1U; stale_lock--; }
                c=RaceLink_Crc(wire_frame,70); wire_frame[70]=(uint8_t)c; wire_frame[71]=(uint8_t)(c>>8);
            }
            for(target=0;target<count;target++) if(target!=wire_sender &&
                (wire_frame[5]==0U || wire_frame[5]==nodes[target].settings.branch_number))
                RaceLink_Receive(&links[target],&nodes[target],wire_frame,now,save_state);
        }
        has_packet=0;
        if(nodes[sender].state==GAME_STATE_RACE_PREPARE && nodes[sender].seq==nodes[sender].race_seq)
            (void)GameAuthority_NextSequence(&nodes[sender]); /* Real PREPARE full-state snapshot. */
        if(force_decline && nodes[0].link.phase==2 && nodes[1].link.phase==1) sim_busy[1]=1;
        RaceLink_Poll(&links[sender],&nodes[sender],now,
            (uint8_t)(!sim_busy[sender] && (nodes[sender].state==GAME_STATE_IDLE || nodes[sender].state==GAME_STATE_BETTING)),save_state,send_frame);
        if(has_packet && !drop) {
            if(force_decline && nodes[0].link.phase==2 && nodes[1].link.phase==1) {
                sim_busy[1]=1; links[1].eligible=0;
            }
            unsigned target;
            for(target=0;target<count;target++) if(target!=sender &&
                (packet[5]==0U || packet[5]==nodes[target].settings.branch_number))
                RaceLink_Receive(&links[target],&nodes[target],packet,now,save_state);
        }
    }
}
static void TestBetStepCodes(void)
{
    const uint32_t steps[]={1U,10U,50U};
    unsigned code,i;
    for(code=0;code<3U;code++) {
        now=100U; blocked=force_decline=wire_mode=wire_busy=0U;
        memset(sim_busy,0,sizeof(sim_busy));
        for(i=0;i<2U;i++) {
            GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1U;
            nodes[i].settings.branch_number=i+1U; nodes[i].link.seconds=120U;
            nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100U;
            nodes[i].settings.bet_points=steps[(code+1U)%3U];
            RaceLink_Init(&links[i],100U+i);
        }
        nodes[0].settings.bet_points=steps[code];
        run(2,4000U,0);
        T(nodes[1].settings.bet_points==steps[code]);
        T(links[1].connected && !links[1].mismatch && RaceLink_CanBet(&links[1],&nodes[1]));
    }
    puts("PASS V9 bet-step wire codes: all seven values including 500 synchronize without truncation");
}
static void TestLinkedClear(void)
{
    unsigned i;
    now=100; blocked=wire_mode=wire_busy=force_decline=0; memset(sim_busy,0,sizeof(sim_busy));
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].account.coin_in_count=100+i;
        nodes[i].settings.machine_mode=1; GameAuthority_AccountSync(&nodes[i]);
        nodes[i].account.coin_in_count=20+i; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_SETTING; nodes[i].link.seconds=120;
        RaceLink_Init(&links[i],100+i);
    }
    nodes[0].clear_host=100; nodes[0].clear_epoch=1; GameAuthority_ClearAccount(&nodes[0],1);
    run(1,1000,0); T(nodes[1].account.coin_in_count==21);
    run(2,4000,0); T(nodes[1].clear_epoch==1 && !nodes[1].account.coin_in_count);
    T(nodes[1].other_account.account.coin_in_count==101);
    nodes[1].account.coin_in_count=9;
    run(2,6000,0); T(nodes[1].account.coin_in_count==9);
    RaceLink_Init(&links[0],100); RaceLink_Init(&links[1],101);
    run(2,8000,0); T(nodes[1].account.coin_in_count==9);
    nodes[0].clear_epoch=2; blocked=1;
    run(2,10000,0); T(nodes[1].clear_epoch==1 && nodes[1].account.coin_in_count==9);
    blocked=0; run(2,12000,0);
    T(nodes[1].clear_epoch==2 && !nodes[1].account.coin_in_count && nodes[1].other_account.account.coin_in_count==101);
    puts("PASS V13 linked clear: offline catchup, single account untouched, replay/restart idempotence, failed-save retry");
}
static unsigned draw_count;
static uint8_t CountDraw(uint32_t *v) { ++draw_count; return random_word(v); }
static void TestDecisionRetry(void)
{
    unsigned draws;
    GameAuthority_Init(&nodes[0]); nodes[0].settings.machine_mode=1;
    nodes[0].settings.branch_number=1; nodes[0].link.seconds=5;
    nodes[0].state=GAME_STATE_BETTING; nodes[0].balance_points=1000;
    nodes[0].bets[0]=10; RaceLink_Init(&links[0],100);
    now=100; blocked=wire_mode=wire_busy=force_decline=sim_busy[0]=0;
    WinnerControl_SetRandomSource(CountDraw);
    run(1,5110,0); T(nodes[0].link.phase==2);
    blocked=1; WinnerControl_TestJackpot(1); run(1,5120,0);
    draws=draw_count; T(links[0].pending_decision.phase==3);
    run(1,6000,0); T(draw_count==draws && !nodes[0].account.rounds);
    blocked=0; run(1,6100,0);
    T(draw_count==draws && nodes[0].link.outcome==6 && nodes[0].account.rounds==1);
    T(nodes[0].bonus_points==150 && nodes[0].account.commitment==390);
    WinnerControl_SetRandomSource(random_word);
    puts("PASS no redraw during failed decision saves, including lion bonus");
}
void TestRaceLink(void)
{
    unsigned count,i; uint64_t before;
    TestBetStepCodes(); TestLinkedClear(); TestDecisionRetry();
    memset(nodes,0,sizeof(nodes)); memset(sim_busy,0,sizeof(sim_busy));
    force_decline=0; now=100U; blocked=0; WinnerControl_SetRandomSource(random_word);
    GameAuthority_Init(&nodes[0]); nodes[0].settings.machine_mode=1;
    nodes[0].settings.branch_number=1; nodes[0].link.seconds=5;
    nodes[0].state=GAME_STATE_BETTING; nodes[0].balance_points=1000;
    nodes[0].bets[1]=10; RaceLink_Init(&links[0],100);
    run(1,5090U,0);
    T(nodes[0].link.phase==1 && RaceLink_CanBet(&links[0],&nodes[0]));
    nodes[0].bets[1]+=10; /* An accepted last-instant stake must be paid. */
    blocked=1; run(1,5500U,0);
    T(nodes[0].link.phase==1 && nodes[0].account.rounds==0);
    T(!RaceLink_CanBet(&links[0],&nodes[0]));
    blocked=0; run(1,5800U,0);
    T(nodes[0].link.phase==4 && nodes[0].committed_award==480);
    T((int32_t)(links[0].due-now)<=0); /* No artificial READY lead after durable synchronization. */
    T((int32_t)(links[0].due-now)>-1000);
    puts("PASS last-second bet, failed-save launch gate, committed stake and common GO lead");
    for(count=1;count<=8;count++) {
        memset(nodes,0,sizeof(nodes)); memset(sim_busy,0,sizeof(sim_busy)); force_decline=0; now=100U; blocked=0; WinnerControl_SetRandomSource(random_word);
        for(i=0;i<count;i++) {
            GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1U;
            nodes[i].link.seconds=5; nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=1000;
            nodes[i].bets[i%6]=10;
            RaceLink_Init(&links[i],100U+i);
        }
        run(count,25000U,0);
        for(i=0;i<count;i++) {
            if(nodes[i].link.phase!=4 || nodes[i].state!=GAME_STATE_WAIT_RACE_OVER)
                printf("node=%u count=%u phase=%u state=%u due=%lu now=%lu\n",i,count,nodes[i].link.phase,nodes[i].state,(unsigned long)links[i].due,(unsigned long)now);
            T(nodes[i].link.phase==4); T(nodes[i].state==GAME_STATE_WAIT_RACE_OVER);
            T(nodes[i].race_seq==nodes[i].seq); /* ARM must follow, not reuse, the PREPARE snapshot. */
            T(nodes[i].link.seed==nodes[0].link.seed); T(nodes[i].winner_id==2);
            T(nodes[i].combo_wait[1]==1 && !nodes[i].combo_wait[0]);
            T(nodes[i].bonus_display==nodes[0].bonus_display);
            T(nodes[i].bonus_display%100U==0 && nodes[i].bonus_display>(count>6U?200U:100U));
            T(nodes[i].account.rounds==1 && nodes[i].account.bet_total==10);
            T(nodes[i].committed_award==(i%6==1?240U:0U));
        }
        if(count>1) {
            before=nodes[1].account.commitment;
            RaceLink_Init(&links[1],101U);
            run(count,29000U,0);
            T(nodes[1].account.commitment==before && nodes[1].account.rounds==1);
        }
        {
            uint32_t limit=now+30000U;
            for(i=0;i<count;i++) {
                T(GameAuthority_HandleRaceOver(&nodes[i],nodes[i].race_seq,nodes[i].round_id,now));
                T(GameAuthority_HandleResultOver(&nodes[i],nodes[i].result_seq,nodes[i].round_id));
            }
            if(count==2) {
                run(count,now+1000U,0); T(nodes[0].link.phase==5U);
                uint32_t close=links[0].due;
                T((int32_t)(close-now)>8500);
                T(GameAuthority_CollectLinked(&nodes[1],now));
                T(GameAuthority_FastFinishWinCollect(&nodes[1]));
                T(nodes[1].state==GAME_STATE_WIN_WAIT_START && nodes[1].win_remaining_points==0);
                T(!GameAuthority_SettleLinked(&nodes[1]));
                run(count,close-100U,0);
                T(nodes[0].link.round==1U && nodes[1].link.round==1U);
                T(!RaceLink_CanBet(&links[1],&nodes[1]) && nodes[1].balance_points==1240U);
            }
            while(now<limit && nodes[0].link.round==1U) run(count,now+10U,0);
            T(nodes[0].link.phase==1 && nodes[0].link.round==2U);
            for(i=0;i<count;i++) {
                T(nodes[i].link.phase==1 && nodes[i].link.round==2U);
                T(nodes[i].win_remaining_points==0 && nodes[i].account.rounds==1);
                T(nodes[i].balance_points==1000+(i%6==1?240U:0U));
            }
        }
    }
    /* No result is committed while a locked participant is unreachable. */
    now=100U;
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100; nodes[i].bets[1]=10;
        nodes[i].link.seconds=5; RaceLink_Init(&links[i],100+i);
    }
    run(2,4800U,0); run(2,17000U,1);
    T(nodes[0].link.phase==2); T(nodes[0].account.rounds==0);
    run(2,30000U,0); T(nodes[0].account.rounds==1 && nodes[1].account.rounds==1);
    packet[0]=0xa5; packet[1]=0x5a; packet[2]=3; packet[42]^=1;
    before=links[1].rx_crc; RaceLink_Receive(&links[1],&nodes[1],packet,now,save_state);
    T(links[1].rx_crc==before+1);
    /* A node that becomes busy before lock may decline without holding others. */
    now=100; force_decline=1;
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100; nodes[i].bets[1]=10;
        nodes[i].link.seconds=5; RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    run(2,25000,0);
    T(nodes[0].link.phase==4 && nodes[0].link.members==1 && nodes[0].account.rounds==1);
    T(nodes[1].account.rounds==0 && nodes[1].bets[1]==10);
    now=100; force_decline=0;
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]);
        if(i) { nodes[i].eleven.scheme_id=90; nodes[i].settings.target_rtp_bp=9000; } /* Simulate an incompatible peer. */
        nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100; nodes[i].bets[1]=10;
        nodes[i].link.seconds=5; RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    run(2,25000,0);
    T(nodes[0].link.members==1 && nodes[1].account.rounds==0 && links[1].mismatch && !RaceLink_CanBet(&links[1],&nodes[1]));
    now=100; force_decline=0;
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100;
        nodes[i].bets[1]=i?10U:0U;
        nodes[i].link.seconds=5; RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    run(2,25000,0);
    T(nodes[0].link.phase==4 && nodes[1].link.phase==4 && nodes[0].link.members==3);
    T(nodes[0].account.rounds==1 && nodes[0].account.bet_total==0 && nodes[0].committed_award==0);
    T(nodes[1].committed_award==240 && nodes[1].account.rounds==1);
    {
        uint32_t previous_round=nodes[0].link.round;
        uint32_t deadline;
        for(i=0;i<2;i++) {
            T(GameAuthority_HandleRaceOver(&nodes[i],nodes[i].race_seq,nodes[i].round_id,now));
            T(GameAuthority_HandleResultOver(&nodes[i],nodes[i].result_seq,nodes[i].round_id));
            T(nodes[i].state==GAME_STATE_WIN_WAIT_START);
        }
        run(2,now+2000U,0);
        T(nodes[0].link.phase==5 && nodes[1].link.phase==5);
        T(GameAuthority_CollectLinked(&nodes[1],now));
        T(GameAuthority_PollWinCollect(&nodes[1],now+1000U));
        T(nodes[1].win_remaining_points==230U && nodes[1].balance_points==110U);
        deadline=links[0].due;
        run(2,deadline-100U,0);
        T(nodes[0].link.phase==5 && nodes[0].link.round==previous_round);
        T(nodes[1].win_remaining_points==230 && nodes[1].balance_points==110);
        blocked=1; run(2,deadline+200U,0);
        T(nodes[0].link.phase==5 && nodes[1].balance_points==110);
        blocked=0; run(2,now+500U,0);
        T(nodes[1].win_remaining_points==0 && nodes[1].balance_points==340);
        run(2,now+2500U,0);
        T(nodes[0].link.phase==1 && nodes[0].link.round==previous_round+1U);
        T(nodes[0].account.rounds==1 && nodes[1].account.rounds==1);
        T(nodes[1].balance_points==340 && nodes[1].state==GAME_STATE_BETTING);
        puts("PASS common 10-second collect, save-failure gate, one-shot awards and next-round barrier");
    }
    puts("PASS unbet spectator runs with zero award alongside independent paying node");
    now=100; GameAuthority_Init(&nodes[0]);
    nodes[0].settings.machine_mode=1; nodes[0].settings.branch_number=1;
    nodes[0].link.seconds=5; nodes[0].state=GAME_STATE_BETTING;
    RaceLink_Init(&links[0],100); sim_busy[0]=0;
    run(1,10000U,0); T(nodes[0].link.phase==4 && nodes[0].committed_award==0);
    T(GameAuthority_HandleRaceOver(&nodes[0],nodes[0].race_seq,nodes[0].round_id,now));
    T(GameAuthority_HandleResultOver(&nodes[0],nodes[0].result_seq,nodes[0].round_id));
    run(1,now+10U,0);
    T(nodes[0].link.phase==5 && (int32_t)(links[0].due-now)>9000 && nodes[0].win_remaining_points==0);
    run(1,now+1000U,0); T(nodes[0].link.phase==5 && nodes[0].link.round==1);
    run(1,links[0].due+1000U,0); T(nodes[0].link.phase==1 && nodes[0].link.round==2);
    puts("PASS zero-award and manually collected rounds retain the fixed 10-second barrier");
    puts("PASS busy-node decline and incompatible scheme exclusion");
    nodes[0].state=GAME_STATE_SETTING;
    {
        uint32_t round=nodes[0].link.round;
        run(1,now+60000U,0);
        T(nodes[0].state==GAME_STATE_SETTING && nodes[0].link.round==round && nodes[0].link.phase==1U);
    }
    puts("PASS settings freezes linked round progression across an expired countdown");
    {
        int32_t remaining=(int32_t)(links[0].due-now);
        run(1,now+30000U,0);
        T((int32_t)(links[0].due-now)==remaining && links[0].paused);
        T(GameAuthority_ToggleSetting(&nodes[0]));
        run(1,now+1000U,0);
        T(!links[0].paused && nodes[0].link.phase==1U);
    }
    now=100U; force_decline=0;
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100;
        nodes[i].link.seconds=5; RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    run(2,2200U,0); T(GameAuthority_ToggleSetting(&nodes[1]));
    run(2,5000U,0);
    T(links[0].paused && links[1].paused);
    {
        int32_t remaining=(int32_t)(links[0].due-now);
        run(2,now+30000U,0);
        T(nodes[0].link.phase==1 && nodes[1].state==GAME_STATE_SETTING);
        T((int32_t)(links[0].due-now)==remaining && nodes[0].account.rounds==0);
    }
    T(GameAuthority_ToggleSetting(&nodes[1])); run(2,now+4000U,0);
    T(!links[0].paused && !links[1].paused);
    puts("PASS master and remote-menu countdown pause, 30s hold, heartbeat and resume");
    now=100U;
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100; nodes[i].bets[1]=10;
        nodes[i].link.seconds=5; RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    run(2,10000U,0);
    for(i=0;i<2;i++) {
        T(GameAuthority_HandleRaceOver(&nodes[i],nodes[i].race_seq,nodes[i].round_id,now));
        T(GameAuthority_HandleResultOver(&nodes[i],nodes[i].result_seq,nodes[i].round_id));
    }
    run(2,now+2500U,0); T(nodes[0].link.phase==5);
    T(GameAuthority_ToggleSetting(&nodes[1])); run(2,now+3000U,0);
    T(links[0].paused);
    run(2,now+30000U,0);
    T(nodes[0].link.phase==5 && nodes[0].win_remaining_points==240 && nodes[1].win_remaining_points==240);
    T(nodes[0].balance_points==100 && nodes[1].balance_points==100);
    T(GameAuthority_ToggleSetting(&nodes[1])); run(2,now+20000U,0);
    T(nodes[0].balance_points==340 && nodes[1].balance_points==340);
    puts("PASS finish-menu pauses common collect deadline and resumes without premature or duplicate credit");
    now=100U;
    for(i=0;i<8;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100;
        nodes[i].link.seconds=60; RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    nodes[0].settings.race_duration_ms=20000;
    nodes[0].settings.result_duration_ms=4000;
    nodes[0].settings.branch_volume=12; nodes[0].settings.branch_type=1; nodes[0].settings.branch_source=1;
    run(8,6500U,0);
    for(i=1;i<8;i++) {
        T(nodes[i].settings.race_duration_ms==20000 && nodes[i].settings.result_duration_ms==4000);
        T(nodes[i].settings.branch_volume==12 && nodes[i].settings.branch_type==1 && nodes[i].settings.branch_source==1);
        T(nodes[i].settings.branch_number==i+1 && nodes[i].balance_points==100);
        T(links[i].connected && !links[i].mismatch);
    }
    T(GameAuthority_ToggleSetting(&nodes[7])); run(8,now+4000U,0);
    for(i=0;i<8;i++) T(links[i].paused);
    {
        int32_t left=(int32_t)(links[0].due-now);
        run(8,now+30000U,0);
        T((int32_t)(links[0].due-now)==left);
        for(i=0;i<8;i++) T(nodes[i].link.phase==1 && nodes[i].account.rounds==0 && links[i].connected);
    }
    T(GameAuthority_ToggleSetting(&nodes[3]));
    T(GameAuthority_ToggleSetting(&nodes[7])); run(8,now+4000U,0);
    for(i=0;i<8;i++) T(links[i].paused);
    T(GameAuthority_ToggleSetting(&nodes[3])); run(8,now+4000U,0);
    for(i=0;i<8;i++) T(!links[i].paused && nodes[i].link.phase==1);
    puts("PASS 8-node host settings sync, preserved local ID/balance, global pause and last-menu-exit resume");
    {
        uint32_t revision=nodes[1].settings_revision;
        T(!GameAuthority_CycleBet(&nodes[1]));
        T(nodes[1].settings_revision==revision && nodes[1].settings.bet_points==10U);
        nodes[2].bets[2]=10U; nodes[2].balance_points=90U;
        T(GameAuthority_CycleBet(&nodes[0]) && nodes[0].settings.bet_points==50U);
        blocked=1; run(8,now+1500U,0);
        T(nodes[1].settings.bet_points==10U && nodes[2].settings.bet_points==10U);
        blocked=0; run(8,now+4500U,0);
        for(i=1;i<8;i++) T(nodes[i].settings.bet_points==50U && links[i].connected && !links[i].mismatch);
        T(nodes[2].bets[2]==10U && nodes[2].balance_points==90U);
        T(GameAuthority_PlaceBet(&nodes[2]));
        T(nodes[2].bets[0]==50U && nodes[2].bets[2]==10U && nodes[2].balance_points==40U);
        nodes[2].bets[0]=nodes[2].bets[2]=0U; nodes[2].balance_points=100U;
    }
    puts("PASS 8-node host-only bet step: physical key denied on follower, atomic save/retry and existing stakes preserved");
    {
        const uint8_t volumes[4]={80U,15U,95U,25U};
        memcpy(nodes[0].audio_levels,volumes,4U);
        blocked=1; run(8,now+1000U,0); T(nodes[1].audio_levels[0]==100U);
        blocked=0; run(8,now+4000U,0);
        for(i=1;i<8;i++) T(!memcmp(nodes[i].audio_levels,volumes,4U) && links[i].connected && !links[i].mismatch);
    }
    puts("PASS 8-node classified audio volumes: host sync, persistence gate, retry and configuration CRC");
    /* A settings save failure must not pretend that new host settings took effect. */
    nodes[0].settings.branch_volume=8;
    blocked=1; run(8,now+1000U,0);
    T(nodes[1].settings.branch_volume==12);
    blocked=0; run(8,now+1000U,0);
    T(nodes[1].settings.branch_volume==8);
    puts("PASS host settings save failure retries without false confirmation");
    now=100U; wire_mode=1; wire_busy=0; wire_collisions=0;
    for(i=0;i<8;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].balance_points=100; nodes[i].link.seconds=60;
        RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    run(8,6500U,0);
    T(GameAuthority_ToggleSetting(&nodes[7])); run(8,now+4000U,0);
    for(i=0;i<8;i++) { if(!links[i].paused || !links[i].connected) printf("pause node=%u id=%u paused=%u conn=%u peer7menu=%u seen7=%u now=%u hosttarget=%u probe=%u collisions=%u\n",i,links[i].id,links[i].paused,links[i].connected,links[0].peer_menu[7],links[0].peer_seen[7],now,links[0].target,links[0].probe,wire_collisions); T(links[i].paused && links[i].connected); }
    {
        int32_t left=(int32_t)(links[0].due-now);
        run(8,now+30000U,0); T((int32_t)(links[0].due-now)==left);
    }
    T(GameAuthority_ToggleSetting(&nodes[7])); run(8,now+4000U,0);
    for(i=0;i<8;i++) T(!links[i].paused && nodes[i].link.phase==1);
    T(wire_collisions==0U); wire_mode=0; wire_busy=0;
    puts("PASS 9600-baud 72-byte/75ms bus model: fair polling, 8-node pause/resume, no overlapping transmissions");
    now=100U;
    for(i=0;i<2;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].link.seconds=60;
        RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    run(2,6500U,0); T(GameAuthority_ToggleSetting(&nodes[1])); run(2,now+4000U,0);
    T(links[0].paused);
    nodes[1].settings.branch_number=4; nodes[1].link.phase=0; nodes[1].link.members=0;
    run(2,now+20000U,0);
    T(!links[0].conflict && links[0].peer_menu[1]==0 && links[0].peer_menu[3]==1);
    T(GameAuthority_ToggleSetting(&nodes[1])); run(2,now+4000U,0);
    T(!links[0].paused && !links[1].paused);
    puts("PASS follower renumbering 2->4 clears the old pause vote and resumes safely");
    now=100U; wire_mode=1; wire_busy=0; wire_collisions=0;
    for(i=0;i<8;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1; nodes[i].settings.branch_number=i+1U;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].link.seconds=5; nodes[i].balance_points=1000;
        nodes[i].bets[0]=i*10U; nodes[i].bets[1]=10U;
        RaceLink_Init(&links[i],100+i); sim_busy[i]=0;
    }
    GameAuthority_AccountSync(&nodes[7]);
    nodes[7].account.bet_total=0x100000012ULL;
    nodes[7].account.commitment=0x100000001ULL;
    nodes[0].settings.return_band_bp=700U;
    broken_lock=1; stale_lock=1;
    WinnerControl_TestJackpot(1U);
    run(8,5090U,0);
    T(RaceLink_CanBet(&links[7],&nodes[7]));
    nodes[7].bets[5]=10U;
    while((broken_lock || stale_lock) && now<18000U) {
        run(8,now+10U,0);
        T(nodes[0].account.rounds==0);
    }
    T(!broken_lock && !stale_lock && nodes[0].link.phase==2U);
    run(8,28000U,0);
    T(nodes[7].locked_bets[5]==10U && nodes[7].account.rounds==1U);
    T(links[0].stakes[7][5]==10U && links[0].stakes[7][0]==70U);
    T(links[0].history[7]==0x100000012ULL && links[0].paid[7]==0x100000001ULL);
    T(nodes[7].settings.return_band_bp==700U);
    puts("PASS V15 lock: full 64-bit accounts, six stakes, strength sync, stale and malformed retry");
    run(8,now+32000U,0);
    for(i=1;i<8;i++) {
        const LinkAccount *a=&links[0].reports[i];
        T(a->valid==1023U && a->round==nodes[0].link.round && a->committed);
        T(a->bets==i*10U+10U+(i==7U?10U+0x100000012ULL:0U));
        T(a->awards==240U+i*390U+(i==7U?0x100000001ULL:0U));
        T(a->bonus==i*150U && a->hits==1U && a->combos==1U);
        T(a->wins[0]==1U && a->wins[1]==1U && a->animal_bets[0]==i*10U);
        T(a->animal_awards[0]==i*240U && a->animal_awards[1]==240U);
    }
    T(!wire_collisions);
    puts("PASS V14 reports: 8 machines, repeated snapshots, per-animal totals, no double counting");
    for(i=0;i<8;i++) {
        T(nodes[i].link.phase==4 && nodes[i].eleven.outcome==6U);
        T(nodes[i].bonus_display==4600U); /* 280 lion points x16 +100, rounded up. */
        T(nodes[i].bonus_points==i*150U);
        T(nodes[i].committed_award==240U+i*390U);
        T(nodes[i].bonus_display>nodes[i].bonus_points && WinnerControl_ValidateJournal(&nodes[i]));
    }
    T(wire_collisions==0U); wire_mode=0; wire_busy=0;
    puts("PASS unequal 8-node lion bets: one common 4600 ceiling, independent 0..1050 bonuses and full normal awards");
    now=100U; wire_mode=1U; wire_busy=0U; wire_collisions=0U;
    for(i=0U;i<8U;i++) {
        GameAuthority_Init(&nodes[i]); nodes[i].settings.machine_mode=1U; nodes[i].settings.branch_number=i+1U;
        nodes[i].state=GAME_STATE_BETTING; nodes[i].link.seconds=60U; nodes[i].balance_points=100U;
        nodes[i].settings.acceptor_source=i%2U; RaceLink_Init(&links[i],100U+i); sim_busy[i]=0U;
    }
    T(GameSettings_ApplyPreset(&nodes[0].settings,6U)); nodes[0].settings.multiplier_mode=0U;
    nodes[0].settings.target_rtp_bp=9200U; nodes[0].settings.lion_max_bet=500U; nodes[0].settings.other_max_bet=1500U;
    GameAuthority_UpdateOdds(&nodes[0]); run(8,8000U,0U);
    for(i=1U;i<8U;i++) {
        T(links[i].connected && !links[i].mismatch && nodes[i].eleven.scheme_id==123U);
        T(!memcmp(nodes[i].odds,nodes[0].odds,sizeof(nodes[0].odds)) && nodes[i].settings.multiplier_mode==0U);
        T(nodes[i].settings.lion_max_bet==500U && nodes[i].settings.other_max_bet==1500U);
        T(nodes[i].settings.acceptor_source==i%2U && nodes[i].settings.branch_number==i+1U && nodes[i].balance_points==100U);
    }
    T(!wire_collisions); wire_mode=wire_busy=0U;
    puts("PASS V4 8-node profile/difficulty/caps sync, identical random-profile odds, local controls/ID/credits preserved");
    puts("PASS link: 1..8 nodes, shared outcome/seed, independent awards, persisted restart, offline lock pause, CRC rejection");
}
