/* Boom idle mode keeps the real jackpot/credits/reward visible.
 * No simulated wins or random slot lamps overwrite the nine real pockets. */
#include "standby.h"
#include "gtim.h"
#include "payout.h"
#include "ticket.h"
#include "key.h"
#include "solenoid.h"

void Standby_Init(void) {}
uint8_t Standby_CanStart(uint32_t since, uint16_t credits, uint16_t grid)
{
    return (credits == 0U) && (grid == 0U) &&
           (Payout_IsBusy() == 0U) && (Ticket_IsBusy() == 0U) &&
           (Solenoid_IsBusy() == 0U) && Gtim_IsElapsed(since, 5000U);
}
void Standby_Start(void) {}
void Standby_Stop(void) {}
void Standby_Task(void) {}
void Standby_UpdateKeyLamps(void) { Key_UpdateLampBlink(0U, 0U, 0U); }
