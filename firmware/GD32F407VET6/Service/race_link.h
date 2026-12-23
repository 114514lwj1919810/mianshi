#ifndef RACE_LINK_H
#define RACE_LINK_H
#include "game_authority.h"
#define LINK_FRAME_SIZE 72U
#define LINK_FRAME_WIRE_MS 75U
typedef uint8_t (*LinkSave)(const GameAuthorityState *state);
typedef uint8_t (*LinkSend)(const uint8_t *frame);
typedef struct {
    uint64_t bets,awards,bonus,animal_bets[6],animal_awards[6];
    uint32_t wins[6],combos,hits,round,clear;
    uint16_t valid;
    uint8_t committed;
} LinkAccount;
typedef struct {
    uint32_t uid,epoch,round,seed,crc,due,seen,now,peer_seen[8],peer_uid[8],next_poll,reply_due;
    uint8_t peer_phase[8],peer_ready[8],peer_declined[8],peer_result[8],peer_settled[8],phase,outcome,members,id,mode,target,connected,conflict,reply,eligible,recovering,declined,joined,clock_synced,mismatch,has_award;
    uint8_t request[LINK_FRAME_SIZE];
    uint32_t rx_ok,rx_crc;
    uint32_t open_broadcast_round;
    uint32_t pause_tick;
    uint8_t paused,remote_paused,peer_menu[8];
    uint32_t broadcast_tick,probe_tick,response_until;
    uint8_t broadcast_phase,broadcast_pause,probe,discovery_done;
    uint32_t peer_lion[8],locked_bonus,peer_bet[8];
    uint8_t poll_cursor;
    uint8_t report_page;
    uint32_t peer_round[8],report_round;
    LinkAccount reports[8];
    uint32_t stakes[8][6],snapshot_epoch[8],snapshot_round[8];
    uint64_t history[8],paid[8];
    uint8_t snapshot_members[8];
    LinkJournal pending_decision;
    uint32_t pending_ceiling;
    uint8_t pending_multiplier, multiplier_valid;
} RaceLink;
uint16_t RaceLink_Crc(const uint8_t *p,unsigned length);
void RaceLink_Init(RaceLink *link,uint32_t uid);
void RaceLink_Receive(RaceLink *link,GameAuthorityState *s,const uint8_t *frame,uint32_t now,LinkSave save);
uint8_t RaceLink_Poll(RaceLink *link,GameAuthorityState *s,uint32_t now,uint8_t eligible,LinkSave save,LinkSend send);
uint8_t RaceLink_CanBet(const RaceLink *link,const GameAuthorityState *s);
void LinkWire_Init(void);
uint8_t LinkWire_Send(const uint8_t *frame);
void LinkWire_Poll(RaceLink *link,GameAuthorityState *s,uint32_t now,LinkSave save);
#endif
