#ifndef _SETTINGS_FLASH_H
#define _SETTINGS_FLASH_H

#include "game_authority.h"
#include <stdint.h>

uint8_t SettingsFlash_Load(GameSettings *settings);
uint8_t SettingsFlash_Save(const GameSettings *settings);
uint8_t RuntimeStorage_Load(GameAuthorityState *state);
/* V15 pairs each 768-byte main record with an 88-byte V2 ledger at 1F20/1FA0.
 * Missing/corrupt latest committed pairs fail closed; old records migrate without clearing A. */
uint8_t RuntimeStorage_Save(const GameAuthorityState *state);
/* One I2C chunk per poll. 0=pending, 1=durably committed, 2=failed. */
uint8_t RuntimeStorage_Begin(const GameAuthorityState *state);
uint8_t RuntimeStorage_Poll(uint32_t now);
uint8_t RuntimeStorage_Busy(void);
uint8_t RuntimeStorage_DiscardHistory(void);

#endif
