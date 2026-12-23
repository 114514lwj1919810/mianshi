#ifndef CASH_PULSE_H
#define CASH_PULSE_H
#include "input_edge.h"

#define COIN_ACTIVE_MS 8U
#define COIN_IDLE_MS 8U
#define PAYOUT_ACTIVE_MS COIN_ACTIVE_MS
#define PAYOUT_IDLE_MS COIN_IDLE_MS

typedef struct {
    InputEdge input;
    uint32_t count;
    uint8_t armed;
} CashPulse;

static inline void CashPulse_Reset(CashPulse *p,uint32_t now)
{
    InputEdge_Reset(&p->input,1U,now);
    p->armed=0U;
}

static inline void CashPulse_Poll(CashPulse *p,uint8_t active,uint32_t now,
                                 uint32_t active_ms,uint32_t idle_ms,uint8_t on_press)
{
    uint8_t event=InputEdge_Poll(&p->input,active,now,active_ms,idle_ms);
    if(!p->armed) {
        if(event==INPUT_EDGE_RELEASE) p->armed=1U;
        return;
    }
    if(event==(on_press?INPUT_EDGE_PRESS:INPUT_EDGE_RELEASE) && p->count<UINT32_MAX)
        p->count++;
}
#endif
