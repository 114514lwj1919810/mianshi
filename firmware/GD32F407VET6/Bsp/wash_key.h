#ifndef WASH_KEY_H
#define WASH_KEY_H
#include <stdint.h>

typedef struct {
    uint32_t down_tick;
    uint8_t held,used_for_test;
} WashKeyGesture;

/* A START chord or long hold must never become a wash on release. */
static inline uint8_t WashKey_Poll(WashKeyGesture *g,uint8_t pressed,uint8_t start,uint32_t now)
{
    if(pressed) {
        if(!g->held) { g->held=1U; g->down_tick=now; g->used_for_test=0U; }
        if(start || now-g->down_tick>=800U) g->used_for_test=1U;
    } else if(g->held) {
        uint8_t tap=(uint8_t)(!g->used_for_test && !start && now-g->down_tick<800U);
        g->held=0U; g->used_for_test=0U;
        return tap;
    }
    return 0U;
}
#endif
