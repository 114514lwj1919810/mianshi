/* Boom 3x3 rules: bit0..bit8 are eyes 1..9 in row-major order. */
#include "score.h"

static const uint16_t s_lines[8] = {
    0x007U, 0x038U, 0x1C0U, /* 123, 456, 789 */
    0x049U, 0x092U, 0x124U, /* 147, 258, 369 */
    0x111U, 0x054U           /* 159, 357 */
};

void Score_Init(void) {}

uint8_t Score_HasMiddleChannel(uint16_t mask)
{
    return (mask & SCORE_GRID_MASK) != 0U;
}

uint8_t Score_CountLines(uint16_t mask)
{
    uint8_t i, count = 0U;
    mask &= SCORE_GRID_MASK;
    for (i = 0U; i < 8U; ++i)
        if ((mask & s_lines[i]) == s_lines[i]) ++count;
    return count;
}

uint16_t Score_CalcLineScore(uint16_t mask)
{
    static const uint16_t awards[7] = {0U, 5U, 10U, 15U, 35U, 70U, 100U};
    uint8_t count = Score_CountLines(mask);
    /* Full grid pays only the jackpot, resolved by the shared-pool service. */
    return (count <= 6U) ? awards[count] : 0U;
}

uint8_t Score_GetJackpotTier(uint16_t mask)
{
    /* Protocol tier 7 means 100% pool. It is NOT the grid's line count. */
    return ((mask & SCORE_GRID_MASK) == SCORE_GRID_MASK) ? 7U : 0U;
}
