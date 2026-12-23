#ifndef RACE_AUDIO_H
#define RACE_AUDIO_H
#include <stdint.h>
#include "game_authority.h"
typedef void (*RaceAudioNotify)(const char *line);
void RaceAudio_SetNotify(RaceAudioNotify callback);
void RaceAudio_SetDebugNotify(RaceAudioNotify callback);
void RaceAudio_PrepareLibrary(void);
void RaceAudio_Poll(void);
void RaceAudio_Refill(void);
void RaceAudio_SetLinked(uint8_t linked);
void RaceAudio_SetPaused(uint8_t paused);
void RaceAudio_Sync(const GameAuthorityState *s,uint32_t now,int32_t countdown_left);
void RaceAudio_Resume(const GameAuthorityState *s);
void RaceAudio_Key(uint8_t sound);
void RaceAudio_FastCollect(void);
void RaceAudio_SetCollectPaused(uint8_t paused);
void RaceAudio_Bet(void);
void RaceAudio_Coin(void);
void RaceAudio_Start(uint32_t round,uint32_t seq);
void RaceAudio_Result(uint32_t round,uint32_t seq,uint8_t winner,uint8_t partner);
int RaceAudio_Command(const char *line,uint32_t seq,uint32_t round);
#endif
