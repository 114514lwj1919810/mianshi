#ifndef INPUT_EDGE_H
#define INPUT_EDGE_H
#include <stdint.h>

typedef struct {
    uint8_t stable_pressed,last_raw_pressed;
    uint32_t changed_tick;
} InputEdge;

enum { INPUT_EDGE_NONE, INPUT_EDGE_PRESS, INPUT_EDGE_RELEASE };

static inline void InputEdge_Reset(InputEdge *input,uint8_t pressed,uint32_t now)
{
    input->stable_pressed=input->last_raw_pressed=pressed;
    input->changed_tick=now;
}

static inline uint8_t InputEdge_Poll(InputEdge *input,uint8_t raw,uint32_t now,
                                     uint32_t active_ms,uint32_t idle_ms)
{
    uint8_t previous=input->last_raw_pressed, event=INPUT_EDGE_NONE;
    if(previous!=input->stable_pressed && now-input->changed_tick>=(previous?active_ms:idle_ms)) {
        input->stable_pressed=previous;
        event=previous?INPUT_EDGE_PRESS:INPUT_EDGE_RELEASE;
    }
    if(raw!=previous) {
        input->last_raw_pressed=raw;
        input->changed_tick=now;
    }
    return event;
}
#endif
