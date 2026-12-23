#ifndef BOOM_SCREEN_H
#define BOOM_SCREEN_H
#include <stdint.h>
void BoomScreen_Init(void);
void BoomScreen_Task(void);
void BoomScreen_Start(void);
void BoomScreen_Choose(uint8_t result);
uint8_t BoomScreen_Finished(void);
uint32_t BoomScreen_Status(uint8_t index);
#endif
