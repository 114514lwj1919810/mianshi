#ifndef CASH_STEPS_H
#define CASH_STEPS_H
#include <stdint.h>

#define CASH_STEP_INTERVAL_MS 40U
#define CASH_STEP_QUEUE_SIZE 16U
typedef struct { uint32_t target,unit; } CashStep;
typedef struct {
    CashStep queue[CASH_STEP_QUEUE_SIZE];
    uint32_t shown,next_tick;
    uint8_t head,count,paced;
} CashSteps;

static inline void CashSteps_Reset(CashSteps *s)
{ s->head=s->count=s->paced=0U; }

/* Store runs, not every coin; accounting is never delayed by this display queue. */
static inline void CashSteps_Add(CashSteps *s,uint32_t from,uint32_t to,uint32_t unit,uint32_t now)
{
    CashStep *last;
    if(from==to || !unit) return;
    if(s->count) {
        unsigned end=(s->head+s->count-1U)%CASH_STEP_QUEUE_SIZE;
        uint32_t before=s->count>1U?s->queue[(end+CASH_STEP_QUEUE_SIZE-1U)%CASH_STEP_QUEUE_SIZE].target:s->shown;
        last=&s->queue[end];
        if(last->target!=from || s->count==CASH_STEP_QUEUE_SIZE) CashSteps_Reset(s);
        else if(last->unit==unit && ((to>from)==(from>before))) { last->target=to; return; }
    }
    if(!s->count) {
        s->shown=from;
        if(!s->paced || (int32_t)(now-s->next_tick)>=0) s->next_tick=now;
    }
    last=&s->queue[(s->head+s->count++)%CASH_STEP_QUEUE_SIZE];
    last->target=to; last->unit=unit;
}

static inline uint8_t CashSteps_Next(const CashSteps *s,uint32_t now,uint32_t *value)
{
    const CashStep *run=&s->queue[s->head];
    if(!s->count || (int32_t)(now-s->next_tick)<0) return 0U;
    if(run->target>s->shown)
        *value=s->shown+((run->target-s->shown<run->unit)?run->target-s->shown:run->unit);
    else
        *value=s->shown-((s->shown-run->target<run->unit)?s->shown-run->target:run->unit);
    return 1U;
}

static inline void CashSteps_Sent(CashSteps *s,uint32_t value,uint32_t now)
{
    s->shown=value;
    s->next_tick=now+CASH_STEP_INTERVAL_MS;
    s->paced=1U;
    if(value==s->queue[s->head].target) {
        s->head=(uint8_t)((s->head+1U)%CASH_STEP_QUEUE_SIZE);
        s->count--;
    }
}
#endif
