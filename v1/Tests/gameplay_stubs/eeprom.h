#include <stdint.h>
uint8_t Eeprom_IsReady(void);
uint8_t Eeprom_Read(uint16_t a, uint8_t *p, uint16_t n);
uint8_t Eeprom_Write(uint16_t a, const uint8_t *p, uint16_t n);
