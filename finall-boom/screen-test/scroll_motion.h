#ifndef SCROLL_MOTION_H
#define SCROLL_MOTION_H
#include <stdint.h>
#define SCROLL_CARD_COUNT 15U
typedef struct {
    uint8_t cards[32], count, stopping, finished;
    uint32_t random;
    float offset, speed, time, previousDistance, stopDistance, stopSpeed;
} ScrollMotion;
void Scroll_Start(ScrollMotion *motion, uint8_t current, uint32_t seed);
void Scroll_Choose(ScrollMotion *motion, uint8_t target);
void Scroll_Step(ScrollMotion *motion, float seconds);
#endif
