#ifndef MACHINE_PROTOCOL_H
#define MACHINE_PROTOCOL_H
#include "game_authority.h"
#include "report_code.h"
#include <stddef.h>
typedef enum { MC_NONE, MC_SETTINGS_GET, MC_SETTINGS_APPLY, MC_ACCOUNT_GET,
    MC_ENTER, MC_EXIT, MC_AUTH, MC_REPORT, MC_CLEAR, MC_ACCOUNT_RESET, MC_FACTORY_RESET,
    MC_LOCK_GET, MC_LOCK_CODE, MC_LOCK_CONFIG, MC_AUDIO_GET, MC_AUDIO_SET, MC_REPORT_GET, MC_REPORT_CODE } MachineCommand;
typedef struct { MachineCommand type; uint32_t req,base,password,code,mode,minutes,coins,values[GAME_AUTHORITY_SETTINGS_COUNT+7U]; } MachineRequest;
uint8_t MachineProtocol_Parse(const char *line,MachineRequest *request);
uint8_t MachineProtocol_Settings(char *out,size_t size,const GameAuthorityState *s,uint8_t storage);
uint8_t MachineProtocol_Account(char *out,size_t size,const GameAuthorityState *s);
uint8_t MachineProtocol_Profit(char *out,size_t size,const GameAuthorityState *s);
uint8_t MachineProtocol_IdentityNumber(char *out,size_t size,const uint8_t *prefix);
uint8_t MachineProtocol_Report(char *out,size_t size,const GameAuthorityState *s,
    const char *number,uint32_t minutes,uint32_t nonce,uint32_t request);
uint8_t MachineProtocol_ReportChallenge(MachineReportChallenge *p,const GameAuthorityState *s,
    const char *number,uint32_t minutes,uint32_t nonce);
#endif
