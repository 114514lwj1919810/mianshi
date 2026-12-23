#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "machine_protocol.h"
#include "audio_gain.h"
static uint8_t memory[8192],baseline[8192];
static int budget=-1,reads,fail_read,writes;
static uint64_t fail_read_mask;
/* Account serialization is not exercised by this isolated audio-config test. */
uint32_t GameAuthority_DisplayCredit(const GameAuthorityState *s) { return s->balance_points; }
int AT24CS64_ReadBuffer(uint16_t address,uint8_t *out,uint16_t length)
{
    assert((unsigned)address+length<=sizeof(memory));
    ++reads;
    if(fail_read<0 || reads==fail_read ||
       (reads<=64 && (fail_read_mask & ((uint64_t)1U<<(reads-1))))) return 1;
    memcpy(out,memory+address,length); return 0;
}
int AT24CS64_WriteBuffer(uint16_t address,const uint8_t *data,uint16_t length)
{
    assert(address>=0x1F00U && (unsigned)address+length<=sizeof(memory));
    assert((address<0x1F1CU && (unsigned)address+length<=0x1F1CU) ||
           (address>=0x1F80U && (unsigned)address+length<=0x1F9CU));
    ++writes;
    while(length--) { if(budget==0) return 1; memory[address++]=*data++; if(budget>0) budget--; }
    return 0;
}
#include "audio_settings.inc"
static void ResetIo(void)
{
    budget=-1; reads=fail_read=writes=0; fail_read_mask=0;
}
static void TestFirstSave(void)
{
    /* No committed record exists: interrupt the very first default commit. */
    for(int cut=0;cut<40;cut++) {
        ResetIo(); memset(memory,0xA5,sizeof(memory)); memset(memory+0x1F00,255,256);
        budget=cut; AudioConfigInit();
        if(audio_storage) assert(AudioValid(&audio_config));
        ResetIo(); AudioConfigInit();
        assert(audio_storage && AudioValid(&audio_config));
        assert(!memcmp(audio_config.levels,audio_defaults,4));
        for(unsigned i=0;i<0x1F00U;i++) assert(memory[i]==0xA5U);
        ResetIo(); AudioConfigInit(); assert(audio_storage && writes==0);
    }
    /* Dirty records are recoverable only after both reads succeed. */
    ResetIo(); memset(memory,0xA5,sizeof(memory));
    AudioConfigInit(); assert(audio_storage && AudioValid(&audio_config) && writes>0);
    for(unsigned i=0;i<0x1F00U;i++) assert(memory[i]==0xA5U);
    ResetIo(); memset(memory+0x1F00,0,256);
    AudioConfigInit(); assert(audio_storage && AudioValid(&audio_config) && writes>0);
}
static void TestReadRecovery(void)
{
    uint8_t before[8192];
    /* Transient failures in either slot are retried without default writes. */
    for(int slot=1;slot<=2;slot++) {
        memcpy(memory,baseline,sizeof(memory)); ResetIo(); fail_read=slot;
        AudioConfigInit();
        assert(audio_storage && audio_config.request==10 && writes==0 && reads<=4);
        assert(!memcmp(memory,baseline,sizeof(memory)));
    }
    /* Failure of the second slot on both attempts must not adopt/reset slot 0. */
    memcpy(memory,baseline,sizeof(memory)); ResetIo();
    fail_read_mask=((uint64_t)1U<<1)|((uint64_t)1U<<3);
    AudioConfigInit(); assert(!audio_storage && !audio_slots_read && reads==4 && writes==0);
    assert(!AudioConfigSave(audio_defaults,0U) && writes==0);
    ResetIo(); assert(AudioSettings_Init());
    assert(audio_config.request==10 && writes==0 && !memcmp(memory,baseline,sizeof(memory)));
    /* A later VGET-style retry recovers persistent boot I/O errors, in place. */
    memcpy(memory,baseline,sizeof(memory)); ResetIo(); fail_read=-1;
    AudioConfigInit(); assert(!audio_storage && reads==2 && writes==0);
    reads=0; assert(!AudioSettings_Init() && reads==2 && writes==0);
    assert(!AudioConfigSave(audio_defaults,0U) && writes==0);
    assert(!memcmp(memory,baseline,sizeof(memory)));
    ResetIo(); assert(AudioSettings_Init() && audio_config.request==10 && writes==0);
    /* Unreadable dirty/blank regions are not evidence that defaults are safe. */
    for(int blank=0;blank<2;blank++) {
        ResetIo(); memset(memory,0xA5,sizeof(memory));
        if(blank) memset(memory+0x1F00,255,256);
        memcpy(before,memory,sizeof(memory)); fail_read=-1;
        AudioConfigInit(); assert(!audio_storage && writes==0);
        assert(!AudioConfigSave(audio_defaults,0U) && writes==0);
        assert(!memcmp(memory,before,sizeof(memory)));
        ResetIo(); assert(AudioSettings_Init() && AudioValid(&audio_config) && writes>0);
        assert(!memcmp(memory,before,0x1F00));
    }
    /* An init commit whose final read failed is adopted on the next query. */
    ResetIo(); memset(memory+0x1F00,255,256); memcpy(before,memory,sizeof(memory)); fail_read=3;
    AudioConfigInit(); assert(!audio_storage && writes==0 && !memcmp(memory,before,sizeof(memory)));
    ResetIo(); assert(AudioSettings_Init() && writes>0);
    ResetIo(); memset(memory+0x1F00,255,256); fail_read=5;
    AudioConfigInit(); assert(!audio_storage && AudioValid((const AudioSettingsRecord *)(memory+0x1F00)));
    ResetIo(); assert(AudioSettings_Init() && writes==0);
}
int main(void)
{
    const uint8_t first[4]={100,40,80,60},second[4]={90,20,50,75};
    MachineRequest request;
    TestFirstSave(); ResetIo();
    memset(memory,0xA5,sizeof(memory)); memset(memory+0x1F00,255,256);
    AudioConfigInit(); assert(audio_storage && AudioValid(&audio_config) && !memcmp(audio_config.levels,audio_defaults,4));
    assert(AudioConfigSave(first,10)); AudioConfigInit(); assert(audio_config.request==10 && !memcmp(audio_config.levels,first,4));
    memcpy(baseline,memory,sizeof(memory));
    TestReadRecovery();
    for(int cut=0;cut<40;cut++) {
        memcpy(memory,baseline,sizeof(memory)); ResetIo(); AudioConfigInit(); budget=cut;
        (void)AudioConfigSave(second,11); budget=-1; AudioConfigInit();
        assert(audio_storage && (!memcmp(audio_config.levels,first,4) || !memcmp(audio_config.levels,second,4)));
        assert(!memcmp(memory,baseline,0x1F00));
    }
    memcpy(memory,baseline,sizeof(memory)); AudioConfigInit(); reads=0; fail_read=3;
    assert(!AudioConfigSave(second,11)); fail_read=0;
    assert(AudioConfigSave(second,11) && !memcmp(audio_config.levels,second,4));
    AudioConfigInit(); assert(audio_config.request==11);
    memset(memory+0x1F00,0xA5,256); AudioConfigInit();
    assert(audio_storage && AudioValid(&audio_config) && !memcmp(audio_config.levels,audio_defaults,4));
    assert(AudioGain_Q8(0,100)==0 && AudioGain_Q8(100,0)==0 && AudioGain_Q8(100,100)==256 && AudioGain_Q8(50,50)==64);
    assert(AudioGain_TrackQ8(100,70,21)>AudioGain_Q8(100,70));
    assert(AudioGain_TrackQ8(0,100,47)==0 && AudioGain_TrackQ8(50,100,54)<=128);
    assert(AudioGain_TrackQ8(100,70,67)==AudioGain_Q8(100,70));
    assert(AudioGain_Group(13)==1 && AudioGain_Group(67)==2 && AudioGain_Group(29)==3 && AudioGain_Group(51)==3);
    assert(MachineProtocol_Parse("VGET",&request) && request.type==MC_AUDIO_GET);
    assert(MachineProtocol_Parse("VSET:req=1,v=1,base=2,m=100,b=30,n=70,e=70",&request) && request.type==MC_AUDIO_SET && request.values[3]==70);
    assert(!MachineProtocol_Parse("VSET:req=1,v=1,base=2,m=101,b=30,n=70,e=70",&request));
    assert(!MachineProtocol_Parse("VSET:req=1,v=2,base=2,m=100,b=30,n=70,e=70",&request));
    assert(!MachineProtocol_Parse("VSET:req=1,v=1,base=2,m=100,b=30,n=70,e=70,extra=1",&request));
    puts("PASS audio: 40 first-commit cuts, 40 update cuts, dirty/blank recovery, bounded read retries, I/O no-write guards, commit adoption, EEPROM isolation and V1 protocol");
    return 0;
}
