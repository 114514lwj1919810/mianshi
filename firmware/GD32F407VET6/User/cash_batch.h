#ifndef CASH_BATCH_H
#define CASH_BATCH_H
#include "settings_flash.h"
#include <string.h>

/* The flight snapshot is immutable. New input is folded into the next batch. */
typedef struct {
    GameAuthorityState draft,flight;
    uint8_t dirty,busy,flags,flight_flags;
} CashBatch;
enum { CASH_COIN=1U,CASH_SERVICE=2U,CASH_PULSE=4U,CASH_START=8U,CASH_FAULT=16U };
static uint8_t CashBatch_Pending(const CashBatch *b) { return b->busy || b->dirty; }
static inline uint8_t CashBatch_OpenPhase(GameState state)
{ return state==GAME_STATE_IDLE || state==GAME_STATE_BETTING; }
/* Only presentation uses this snapshot. Never preview a payout start or fault clear. */
static inline const GameAuthorityState *CashBatch_Display(const CashBatch *b,const GameAuthorityState *confirmed)
{
    const GameAuthorityState *live=&b->draft;
    if(CashBatch_Pending(b) && live->fault_code==confirmed->fault_code &&
       (live->state==confirmed->state ||
        (CashBatch_OpenPhase(live->state) && CashBatch_OpenPhase(confirmed->state)))) return live;
    return confirmed;
}
static GameAuthorityState *CashBatch_Edit(CashBatch *b,const GameAuthorityState *current)
{
    if(!CashBatch_Pending(b)) b->draft=*current;
    return &b->draft;
}
static void CashBatch_Accept(CashBatch *b,uint8_t flags)
{ b->dirty=1U; b->flags|=flags; }
static uint8_t CashBatch_MotorAllowed(const CashBatch *b,const GameAuthorityState *confirmed)
{
    const GameAuthorityState *live=CashBatch_Pending(b)?&b->draft:confirmed;
    return confirmed->state==GAME_STATE_PAYOUT && !confirmed->fault_code &&
        live->state==GAME_STATE_PAYOUT && live->pending_payout_coins && !live->fault_code &&
        live->payout_target==confirmed->payout_target && live->payout_unit_locked==confirmed->payout_unit_locked &&
        live->payout_done>=confirmed->payout_done;
}
/* Returns 1 only after read-back verified commit. Failed input stays available for retry. */
static uint8_t CashBatch_Poll(CashBatch *b,uint32_t now)
{
    uint8_t result;
    if(b->busy) {
        result=RuntimeStorage_Poll(now);
        if(!result) return 0U;
        b->busy=0U;
        if(result==2U) { b->dirty=1U; b->flags|=b->flight_flags; }
        return result;
    }
    if(!b->dirty) return 0U;
    GameAuthority_AccountSync(&b->draft);
    b->flight=b->draft;
    if(!RuntimeStorage_Begin(&b->flight)) return 2U;
    b->flight_flags=b->flags; b->flags=0U; b->dirty=0U; b->busy=1U;
    return 0U;
}
#endif
