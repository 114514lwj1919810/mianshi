#include "scroll_motion.h"
#include <string.h>

#define CARD_HEIGHT 480.0f
#define CRUISE_SPEED 2400.0f
#define STOP_SECONDS 2.0f

static uint8_t Pick(ScrollMotion *m, uint16_t excluded)
{
    uint8_t pool[SCROLL_CARD_COUNT], count = 0U, i;
    for (i = 0U; i < SCROLL_CARD_COUNT; i++) {
        if ((excluded & (1U << i)) == 0U) pool[count++] = i;
    }
    m->random ^= m->random << 13;
    m->random ^= m->random >> 17;
    m->random ^= m->random << 5;
    return pool[m->random % count];
}

void Scroll_Start(ScrollMotion *m, uint8_t current, uint32_t seed)
{
    memset(m, 0, sizeof(*m));
    m->random = seed | 1U;
    m->cards[0] = current;
    m->cards[1] = Pick(m, (uint16_t)(1U << current));
    m->count = 2U;
}

void Scroll_Choose(ScrollMotion *m, uint8_t target)
{
    uint8_t candidates[30], candidateCount = 0U, chosen = 0U, i;
    float remaining = CARD_HEIGHT - m->offset;
    float velocityTime = m->speed * STOP_SECONDS;
    float bestError = 1.0e9f, distance, error;
    if (m->stopping != 0U || target >= SCROLL_CARD_COUNT) return;
    /* Preserve both visible cards. Only the still-hidden route is replaced. */
    for (i = 1U; i <= 30U; i++) {
        if (i == 1U && target != m->cards[1]) continue;
        if (i > 1U && target == m->cards[1] && i == 2U) continue;
        distance = remaining + (i - 1U) * CARD_HEIGHT;
        if (distance < velocityTime / 3.0f) continue;
        error = distance - velocityTime / 2.0f;
        if (error < 0.0f) error = -error;
        if (error < bestError) { chosen = i; bestError = error; }
        if (distance <= velocityTime * 2.0f / 3.0f)
            candidates[candidateCount++] = i;
    }
    if (candidateCount != 0U) {
        m->random ^= m->random << 13;
        m->random ^= m->random >> 17;
        m->random ^= m->random << 5;
        chosen = candidates[m->random % candidateCount];
    }
    for (i = 2U; i < chosen; i++) {
        m->cards[i] = Pick(m, (uint16_t)((1U << target) |
                         (1U << m->cards[i - 1U]) | (1U << m->cards[i - 2U])));
    }
    m->cards[chosen] = target;
    m->count = chosen + 1U;
    m->stopDistance = remaining + (chosen - 1U) * CARD_HEIGHT;
    m->stopSpeed = m->speed;
    m->previousDistance = 0.0f;
    m->time = 0.0f;
    m->stopping = 1U;
}

void Scroll_Step(ScrollMotion *m, float seconds)
{
    float p, distance, c, b, a, delta;
    if (m->finished != 0U) return;
    m->time += seconds;
    if (m->stopping == 0U) {
        p = (m->time < 1.0f) ? m->time : 1.0f;
        m->speed = CRUISE_SPEED * (3.0f * p * p - 2.0f * p * p * p);
        distance = CRUISE_SPEED * (p * p * p - p * p * p * p / 2.0f + m->time - p);
    } else {
        p = m->time / STOP_SECONDS;
        if (p >= 1.0f) {
            m->cards[0] = m->cards[m->count - 1U];
            m->count = 1U;
            m->offset = m->speed = 0.0f;
            m->finished = 1U;
            return;
        }
        c = m->stopSpeed * STOP_SECONDS;
        b = 3.0f * m->stopDistance - 2.0f * c;
        a = c - 2.0f * m->stopDistance;
        distance = ((a * p + b) * p + c) * p;
        m->speed = ((3.0f * a * p + 2.0f * b) * p + c) / STOP_SECONDS;
    }
    delta = distance - m->previousDistance;
    m->previousDistance = distance;
    m->offset += delta;
    while (m->offset >= CARD_HEIGHT && m->count > 1U) {
        m->offset -= CARD_HEIGHT;
        memmove(m->cards, m->cards + 1, --m->count);
        if (m->stopping == 0U) {
            m->cards[m->count++] = Pick(m, (uint16_t)(1U << m->cards[0]));
        }
    }
}
