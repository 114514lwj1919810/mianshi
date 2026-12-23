#include "game_authority.h"
#include "cabinet_io.h"
#include <stddef.h>
#include <string.h>

typedef struct { const char *name; size_t offset; uint32_t min, max, step, value; } SettingDef;
static const uint8_t preset_odds[6][6]={
    {24,15,10,6,3,3},{24,15,12,10,4,2},{24,24,12,8,4,2},
    {24,24,8,6,3,3},{24,12,12,6,3,3},{24,20,12,6,5,2}
};
#define S(field, low, high, step, value) {#field, offsetof(GameSettings, field), low, high, step, value}
static const SettingDef defs[GAME_AUTHORITY_SETTINGS_COUNT] = {
    S(race_duration_ms,5000,60000,500,15000), S(result_duration_ms,1000,10000,500,3000),
    S(coin_credit_points,10,100,10,10), S(bet_points,1,50,1,10),
    S(max_round_bet,100,60000,100,6000), S(payout_unit_points,1,1000,1,100),
    S(target_rtp_bp,9000,9800,100,9500),
    S(base_odds[0],1,99,1,24), S(base_odds[1],1,99,1,24), S(base_odds[2],1,99,1,8),
    S(base_odds[3],1,99,1,6), S(base_odds[4],1,99,1,3), S(base_odds[5],1,99,1,3),
    S(volume_percent,0,16,1,9), S(device_id,1,99999999,1,1), S(serial_debug_enabled,0,1,1,1),
    /* V9/schema5: retired small_pace_percent slot now stores linked collect seconds. */
    S(control_level,1500,10000,100,1500), S(small_pace_percent,1,30,1,5), S(multiplier_mode,0,6,1,4),
    S(lion_max_bet,1,10000,1,1000), S(other_max_bet,1,10000,1,1000),
    S(ticket_coins,1,100,1,30), S(machine_mode,0,1,1,0), S(branch_number,1,8,1,1),
    S(branch_volume,0,16,1,9), S(branch_type,0,1,1,0), S(branch_source,0,1,1,0),
    S(acceptor_type,0,1,1,0), S(acceptor_source,0,1,1,0),
    S(running_minutes,0,99900,100,0), S(system_formula,0,99999999,1,0),
    S(system_password,1,99999999,1,39425100), S(max_round_award,100,1000000,100,10000),
    /* Schema 8: maximum probability shift in basis points. */
    S(return_band_bp,0,1000,100,500),
    S(coin_input,0,19,1,BOARD_INPUT_COIN_SENSOR),
    S(payout_input,0,255,1,BOARD_INPUT_PAYOUT_SENSOR),
    S(payout_output,0,255,1,BOARD_OUTPUT_PAYOUT_MOTOR)
};
#undef S

uint32_t GameSettings_Get(const GameSettings *s, uint8_t i)
{
    uint32_t value=0;
    if (s && i<GAME_AUTHORITY_SETTINGS_COUNT) memcpy(&value,(const char*)s+defs[i].offset,4);
    return value;
}
uint8_t GameSettings_Set(GameSettings *s,uint8_t i,uint32_t v)
{
    if (!s || i>=GAME_AUTHORITY_SETTINGS_COUNT || v<defs[i].min || v>defs[i].max) return 0;
    if((i==2U && v%10U) || (i==3U && v!=1U && v!=10U && v!=50U)) return 0;
    memcpy((char*)s+defs[i].offset,&v,4);
    return 1;
}
void GameSettings_Default(GameSettings *s)
{
    uint8_t i;
    memset(s,0,sizeof(*s));
    for(i=0;i<GAME_AUTHORITY_SETTINGS_COUNT;i++) GameSettings_Set(s,i,defs[i].value);
}
uint8_t GameSettings_ApplyPreset(GameSettings *s,uint8_t mode)
{
    uint8_t i;
    if(!s || mode<1U || mode>6U) return 0U;
    for(i=0;i<6U;i++) s->base_odds[i]=preset_odds[mode-1U][i];
    s->multiplier_mode=mode;
    return 1U;
}
static uint8_t InSet(uint32_t v,const uint8_t *set,uint8_t n)
{
    uint8_t i; for(i=0;i<n;i++) if(v==set[i]) return 1;
    return 0;
}
uint8_t GameSettings_Validate(const GameSettings *s)
{
    uint8_t i;
    if(!s) return 0;
    for(i=0;i<GAME_AUTHORITY_SETTINGS_COUNT;i++) {
        uint32_t v=GameSettings_Get(s,i);
        if(v<defs[i].min || v>defs[i].max) return 0;
    }
    {
        uint8_t preset,match=0U;
        for(preset=0U;preset<6U;preset++) {
            for(i=0U;i<6U;i++) if(s->base_odds[i]!=preset_odds[preset][i]) break;
            if(i==6U && (!s->multiplier_mode || s->multiplier_mode==preset+1U)) match=1U;
        }
        if(!match) return 0U;
    }
    return s->control_level%100U==0U && s->return_band_bp%100U==0U &&
        (s->target_rtp_bp==9800U || s->target_rtp_bp==9600U || s->target_rtp_bp==9500U || s->target_rtp_bp==9200U || s->target_rtp_bp==9000U) &&
        s->coin_credit_points%10U==0U && (s->bet_points==1U || s->bet_points==10U || s->bet_points==50U) &&
        (s->payout_input<20 || s->payout_input==255) &&
        (s->payout_output<16 || s->payout_output==255) &&
        ((s->payout_input==255)==(s->payout_output==255)) &&
        s->payout_input!=s->coin_input;
}
uint8_t GameSettings_RequiresEmptyBalance(const GameSettings *current,const GameSettings *next)
{
    /* Port assignments do not change the value of existing credits. */
    return current->coin_credit_points!=next->coin_credit_points;
}
uint32_t GameAuthority_SettingValue(const GameAuthorityState *s,uint8_t i) { return s?GameSettings_Get(&s->settings,i):0; }
const char *GameAuthority_SettingItemName(uint8_t i) { return i<GAME_AUTHORITY_SETTINGS_COUNT?defs[i].name:"unknown"; }
uint32_t GameAuthority_SettingMinimum(uint8_t i) { return i<GAME_AUTHORITY_SETTINGS_COUNT?defs[i].min:0; }
uint32_t GameAuthority_SettingMaximum(uint8_t i) { return i<GAME_AUTHORITY_SETTINGS_COUNT?defs[i].max:0; }
uint8_t GameAuthority_SettingAdjustUp(GameAuthorityState *s)
{
    uint8_t i=s->setting_index; uint32_t v=GameSettings_Get(&s->settings,i);
    if(s->state!=GAME_STATE_SETTING || i>=GAME_AUTHORITY_SETTINGS_COUNT) return 0;
    if(i==3U) return GameSettings_Set(&s->settings,i,v==1U?10U:v==10U?50U:1U);
    if(i==22U) return GameSettings_Set(&s->settings,i,v?0U:1U);
    return GameSettings_Set(&s->settings,i,v>defs[i].max-defs[i].step?defs[i].max:v+defs[i].step);
}
uint8_t GameAuthority_SettingAdjustDown(GameAuthorityState *s)
{
    uint8_t i=s->setting_index; uint32_t v=GameSettings_Get(&s->settings,i);
    if(s->state!=GAME_STATE_SETTING || i>=GAME_AUTHORITY_SETTINGS_COUNT) return 0;
    if(i==3U) return GameSettings_Set(&s->settings,i,v==50U?10U:v==10U?1U:50U);
    if(i==22U) return GameSettings_Set(&s->settings,i,v?0U:1U);
    return GameSettings_Set(&s->settings,i,v<defs[i].min+defs[i].step?defs[i].min:v-defs[i].step);
}
