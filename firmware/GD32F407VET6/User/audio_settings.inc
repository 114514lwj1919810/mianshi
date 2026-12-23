#include "at24cs64.h"
#include <stddef.h>

/* Separate from account slots 0000..1DFF and lock slots 1E00..1EFF. */
typedef struct {
    uint32_t magic,version,revision,request;
    uint8_t levels[4];
    uint32_t crc,commit;
} AudioSettingsRecord;
static AudioSettingsRecord audio_config;
static uint16_t audio_slot=0x1F80U;
static uint8_t audio_storage;
static uint8_t audio_slots_read;
static const uint8_t audio_defaults[4]={100U,30U,70U,70U};
static uint32_t AudioCrc(const AudioSettingsRecord *r)
{
    const uint8_t *p=(const uint8_t *)r; size_t n=offsetof(AudioSettingsRecord,crc);
    uint32_t c=0xffffffffU; unsigned b;
    while(n--) { c^=*p++; for(b=0;b<8U;b++) c=(c>>1)^((c&1U)?0xedb88320U:0U); }
    return c^0xffffffffU;
}
static uint8_t AudioValid(const AudioSettingsRecord *r)
{
    unsigned i;
    if(r->magic!=0x31445541U || r->version!=1U || !r->revision ||
       r->commit!=0xA0D10C04U || r->crc!=AudioCrc(r)) return 0U;
    for(i=0;i<4U;i++) if(r->levels[i]>100U) return 0U;
    return 1U;
}
static uint8_t AudioConfigSave(const uint8_t levels[4],uint32_t request);
static uint8_t AudioSettings_Init(void)
{
    AudioSettingsRecord r[2]; uint8_t valid[2]; unsigned i,attempt;
    if(audio_storage) return 1U;
    audio_slots_read=0U;
    for(attempt=0U;attempt<2U;attempt++) {
        for(i=0U;i<2U;i++) {
            if(AT24CS64_ReadBuffer((uint16_t)(0x1F00U+i*128U),(uint8_t *)&r[i],sizeof(r[i]))) break;
            valid[i]=AudioValid(&r[i]);
        }
        if(i==2U) { audio_slots_read=1U; break; }
    }
    /* Never overwrite an unread slot, even if the other slot is invalid. */
    if(!audio_slots_read) return 0U;
    if(valid[0] || valid[1]) {
        i=valid[1] && (!valid[0] || (int32_t)(r[1].revision-r[0].revision)>0)?1U:0U;
        audio_config=r[i]; audio_slot=(uint16_t)(0x1F00U+i*128U); audio_storage=1U;
        return 1U;
    }
    memset(&audio_config,0,sizeof(audio_config)); audio_config.revision=1U;
    memcpy(audio_config.levels,audio_defaults,4U); audio_slot=0x1F80U;
    return AudioConfigSave(audio_defaults,0U);
}
static void AudioConfigInit(void)
{
    memset(&audio_config,0,sizeof(audio_config)); audio_config.revision=1U;
    memcpy(audio_config.levels,audio_defaults,4U);
    audio_storage=audio_slots_read=0U; audio_slot=0x1F80U;
    (void)AudioSettings_Init();
}
static uint8_t AudioConfigSave(const uint8_t levels[4],uint32_t request)
{
    AudioSettingsRecord next=audio_config,check; uint32_t invalid=0U; unsigned i;
    uint16_t address=audio_slot==0x1F00U?0x1F80U:0x1F00U;
    if(!audio_slots_read) return 0U;
    for(i=0;i<4U;i++) if(levels[i]>100U) return 0U;
    if(audio_storage && !memcmp(levels,audio_config.levels,4U) && !request) return 1U;
    next.magic=0x31445541U; next.version=1U; if(++next.revision==0U) next.revision=1U;
    next.request=request; memcpy(next.levels,levels,4U); next.crc=AudioCrc(&next); next.commit=0xA0D10C04U;
    /* Retry can adopt a completed write whose final read-back failed. */
    if(AT24CS64_ReadBuffer(address,(uint8_t *)&check,sizeof(check))) return 0U;
    if(!AudioValid(&check) || memcmp(&check,&next,sizeof(next))) {
        if(AT24CS64_WriteBuffer(address+offsetof(AudioSettingsRecord,commit),(const uint8_t *)&invalid,4U) ||
           AT24CS64_WriteBuffer(address,(const uint8_t *)&next,offsetof(AudioSettingsRecord,commit)) ||
           AT24CS64_ReadBuffer(address,(uint8_t *)&check,offsetof(AudioSettingsRecord,commit)) ||
           memcmp(&check,&next,offsetof(AudioSettingsRecord,commit)) ||
           AT24CS64_WriteBuffer(address+offsetof(AudioSettingsRecord,commit),(const uint8_t *)&next.commit,4U)) return 0U;
    }
    if(AT24CS64_ReadBuffer(address,(uint8_t *)&check,sizeof(check)) || !AudioValid(&check) || memcmp(&next,&check,sizeof(next))) return 0U;
    audio_config=next; audio_slot=address; audio_storage=1U; return 1U;
}
