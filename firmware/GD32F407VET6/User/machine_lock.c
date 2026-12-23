#include "machine_lock.h"
#include "at24cs64.h"
#include <stddef.h>
#include <string.h>

#define LOCK_SLOT0 0x1E00U
#define LOCK_SLOT1 0x1E80U
#define LEGACY_SLOT1 0x1E40U
#define LOCK_MAGIC 0x314B4C41UL
#define LOCK_VERSION 2U
#define LOCK_COMMIT 0x5A3CC3A5UL
#define LOCK_CHECKPOINT_MINUTES 5U

typedef struct {
    uint32_t magic, version, sequence;
    uint32_t interval_minutes, total_minutes, cycle_minutes;
    uint32_t locked_at_minutes, lock_count;
    uint32_t coin_in, coin_out, check, locked;
    int64_t profit;
    uint32_t mode, profit_coins;
    int64_t baseline_coins;
    uint32_t crc, commit;
} LockRecord;
typedef char LockRecordMustBe80Bytes[(sizeof(LockRecord)==80U)?1:-1];
typedef struct {
    uint32_t magic, version, sequence;
    uint32_t interval_minutes, total_minutes, cycle_minutes;
    uint32_t locked_at_minutes, lock_count;
    uint32_t coin_in, coin_out, check, locked;
    int64_t profit;
    uint32_t crc, commit;
} LegacyRecord;
typedef char LegacyRecordMustBe64Bytes[(sizeof(LegacyRecord)==64U)?1:-1];

static LockRecord current;
static uint16_t active_slot;
static uint32_t last_tick, remainder_ms, unsaved_minutes;
static uint8_t initialized;

static uint32_t Crc32(const void *data, size_t length)
{
    const uint8_t *p=(const uint8_t *)data;
    uint32_t crc=0xFFFFFFFFUL;
    uint8_t bit;
    while(length--) {
        crc^=*p++;
        for(bit=0;bit<8U;bit++) crc=(crc&1U)?(crc>>1)^0xEDB88320UL:crc>>1;
    }
    return crc^0xFFFFFFFFUL;
}

static uint8_t IsBlank(const void *record,size_t length)
{
    const uint8_t *p=(const uint8_t *)record;
    size_t i;
    for(i=0;i<length;i++) if(p[i]!=0xFFU) return 0U;
    return 1U;
}

static uint8_t Valid(const LockRecord *record)
{
    return record->magic==LOCK_MAGIC && record->version==LOCK_VERSION &&
        record->commit==LOCK_COMMIT && record->locked<=1U &&
        record->mode<=2U && record->interval_minutes<=1000000U &&
        record->profit_coins<=1000000U &&
        record->check<40000000UL &&
        (!record->locked || (record->check>=10000000UL &&
          record->lock_count>0U && record->locked_at_minutes<=record->total_minutes)) &&
        record->crc==Crc32(record,offsetof(LockRecord,crc));
}
static uint8_t ValidLegacy(const LegacyRecord *record)
{
    return record->magic==LOCK_MAGIC && record->version==1U &&
        record->commit==LOCK_COMMIT && record->locked<=1U &&
        record->check<40000000UL &&
        (!record->locked || (record->check>=10000000UL &&
          record->lock_count>0U && record->locked_at_minutes<=record->total_minutes)) &&
        record->crc==Crc32(record,offsetof(LegacyRecord,crc));
}

static uint8_t ReadSlot(uint16_t address,LockRecord *record)
{
    return AT24CS64_ReadBuffer(address,(uint8_t *)record,sizeof(*record))==0;
}

static uint8_t Save(void)
{
    LockRecord verify;
    uint16_t address=active_slot==LOCK_SLOT0?LOCK_SLOT1:LOCK_SLOT0;
    uint32_t invalid=0U;
    current.magic=LOCK_MAGIC;
    current.version=LOCK_VERSION;
    current.sequence++;
    current.crc=Crc32(&current,offsetof(LockRecord,crc));
    current.commit=LOCK_COMMIT;
    if(AT24CS64_WriteBuffer(address+offsetof(LockRecord,commit),(const uint8_t *)&invalid,4U)!=0 ||
       AT24CS64_WriteBuffer(address,(const uint8_t *)&current,offsetof(LockRecord,commit))!=0 ||
       AT24CS64_WriteBuffer(address+offsetof(LockRecord,commit),(const uint8_t *)&current.commit,4U)!=0 ||
       !ReadSlot(address,&verify) || !Valid(&verify) ||
       memcmp(&current,&verify,sizeof(current))!=0) {
        current.sequence--;
        return 0U;
    }
    active_slot=address;
    unsaved_minutes=0U;
    return 1U;
}

uint8_t MachineLock_Init(uint32_t now_ms)
{
    LockRecord first,second;
    LegacyRecord old_first,old_second;
    uint8_t first_ok,second_ok;
    initialized=0U;
    if(!ReadSlot(LOCK_SLOT0,&first) || !ReadSlot(LOCK_SLOT1,&second)) return 0U;
    first_ok=Valid(&first); second_ok=Valid(&second);
    if(first_ok || second_ok) {
        if(first_ok && (!second_ok || (int32_t)(first.sequence-second.sequence)>0)) {
            current=first; active_slot=LOCK_SLOT0;
        } else { current=second; active_slot=LOCK_SLOT1; }
    } else {
        if(AT24CS64_ReadBuffer(LOCK_SLOT0,(uint8_t *)&old_first,sizeof(old_first))!=0 ||
           AT24CS64_ReadBuffer(LEGACY_SLOT1,(uint8_t *)&old_second,sizeof(old_second))!=0) return 0U;
        first_ok=ValidLegacy(&old_first); second_ok=ValidLegacy(&old_second);
        if(first_ok || second_ok) {
            const LegacyRecord *old=first_ok && (!second_ok ||
                (int32_t)(old_first.sequence-old_second.sequence)>0) ? &old_first : &old_second;
            memset(&current,0,sizeof(current));
            memcpy(&current,old,offsetof(LegacyRecord,crc));
        } else {
            if(!IsBlank(&old_first,sizeof(old_first)) || !IsBlank(&old_second,sizeof(old_second)) ||
               !IsBlank(&second,sizeof(second))) return 0U;
            memset(&current,0,sizeof(current));
        }
        /* First v2 commit does not touch either legacy slot. */
        active_slot=LOCK_SLOT0;
        if(!Save()) return 0U;
    }
    last_tick=now_ms; remainder_ms=0U; unsaved_minutes=0U;
    initialized=1U;
    return 1U;
}

uint8_t MachineLock_Tick(uint32_t now_ms,uint8_t safe_to_save)
{
    uint32_t elapsed,whole;
    uint64_t accumulated;
    if(!initialized) return 0U;
    elapsed=now_ms-last_tick; last_tick=now_ms;
    accumulated=(uint64_t)remainder_ms+elapsed;
    whole=(uint32_t)(accumulated/60000U);
    remainder_ms=(uint32_t)(accumulated%60000U);
    if(whole) {
        if(current.total_minutes<=UINT32_MAX-whole) current.total_minutes+=whole;
        if(!current.locked && current.mode==1U && current.cycle_minutes<=UINT32_MAX-whole)
            current.cycle_minutes+=whole;
        unsaved_minutes+=whole;
    }
    return unsaved_minutes>=LOCK_CHECKPOINT_MINUTES && safe_to_save ? Save() : 1U;
}

uint8_t MachineLock_SetConfig(uint32_t mode,uint32_t minutes,uint32_t coins,int64_t net_coins)
{
    LockRecord prior;
    if(!initialized || mode>2U || minutes>1000000U || coins>1000000U ||
       (mode==1U && !minutes) || (mode==2U && !coins)) return 0U;
    if(current.mode==mode && current.interval_minutes==minutes && current.profit_coins==coins) return 1U;
    prior=current;
    current.mode=mode;
    current.interval_minutes=minutes;
    current.profit_coins=coins;
    current.baseline_coins=net_coins;
    current.cycle_minutes=0U;
    if(Save()) return 1U;
    current=prior; return 0U;
}

uint8_t MachineLock_ResetAccounting(void)
{ return MachineLock_Rebase(0); }

uint8_t MachineLock_Rebase(int64_t baseline)
{
    LockRecord prior;
    if(!initialized) return 0U;
    if(current.baseline_coins==baseline) return 1U;
    prior=current;
    current.baseline_coins=baseline;
    if(Save()) return 1U;
    current=prior; return 0U;
}

uint32_t MachineLock_CycleProfitCoins(int64_t net_coins)
{
    uint64_t difference;
    if(!initialized || net_coins<=current.baseline_coins) return 0U;
    difference=(uint64_t)net_coins-(uint64_t)current.baseline_coins;
    return difference>UINT32_MAX?UINT32_MAX:(uint32_t)difference;
}

uint8_t MachineLock_TryLock(uint8_t safe_to_stop,int64_t profit,int64_t net_coins,
                            uint64_t coin_in,uint64_t coin_out,uint32_t entropy)
{
    LockRecord prior;
    uint32_t selector;
    if(!initialized || current.locked || !safe_to_stop || current.mode==0U ||
       (current.mode==1U && current.cycle_minutes<current.interval_minutes) ||
       (current.mode==2U && MachineLock_CycleProfitCoins(net_coins)<current.profit_coins) ||
       current.lock_count==UINT32_MAX) return 0U;
    prior=current;
    selector=(entropy^current.sequence^current.total_minutes^current.lock_count)%3U+1U;
    current.locked_at_minutes=current.total_minutes;
    current.lock_count++;
    current.coin_in=coin_in>99999999ULL?99999999UL:(uint32_t)coin_in;
    current.coin_out=coin_out>99999999ULL?99999999UL:(uint32_t)coin_out;
    current.check=selector*10000000UL+(entropy%10000000UL);
    current.profit=profit;
    current.locked=1U;
    if(Save()) return 1U;
    current=prior; return 0U;
}

uint32_t MachineLock_Calculate(const MachineLockChallenge *h)
{
    uint64_t q,v;
    int64_t p;
    if(!h || h->h4_check<10000000UL || h->h4_check>=40000000UL) return UINT32_MAX;
    p=h->h5_profit%100000000LL;
    q=(uint64_t)(p<0?p+100000000LL:p);
    if(h->h4_check/10000000UL==1U)
        v=37ULL*h->h1_minutes+17ULL*h->h2_coin_in+29ULL*h->h3_coin_out+
          13ULL*q+97ULL*h->h6_count+7ULL*h->h4_check+31415926ULL;
    else if(h->h4_check/10000000UL==2U)
        v=61ULL*h->h1_minutes+43ULL*h->h2_coin_in+11ULL*h->h3_coin_out+
          19ULL*q+131ULL*h->h6_count+3ULL*h->h4_check+27182818ULL;
    else
        v=23ULL*h->h1_minutes+71ULL*h->h2_coin_in+53ULL*h->h3_coin_out+
          31ULL*q+173ULL*h->h6_count+9ULL*h->h4_check+16180339ULL;
    while(v>=100000000ULL) v/=10ULL;
    return (uint32_t)v;
}

void MachineLock_GetStatus(MachineLockStatus *status)
{
    if(!status) return;
    memset(status,0,sizeof(*status));
    if(!initialized) return;
    status->interval_minutes=current.interval_minutes;
    status->profit_coins=current.profit_coins;
    status->mode=current.mode;
    status->revision=current.sequence;
    status->total_minutes=current.total_minutes;
    status->cycle_minutes=current.cycle_minutes;
    status->locked=(uint8_t)current.locked;
    if(current.locked) {
        status->challenge.h1_minutes=current.locked_at_minutes;
        status->challenge.h2_coin_in=current.coin_in;
        status->challenge.h3_coin_out=current.coin_out;
        status->challenge.h4_check=current.check;
        status->challenge.h5_profit=current.profit;
        status->challenge.h6_count=current.lock_count;
    }
}

uint8_t MachineLock_Unlock(uint32_t code,int64_t net_coins)
{
    MachineLockStatus status;
    LockRecord prior;
    if(!initialized || !current.locked || code>=100000000UL) return 0U;
    MachineLock_GetStatus(&status);
    if(MachineLock_Calculate(&status.challenge)!=code) return 0U;
    prior=current;
    current.locked=0U;
    current.cycle_minutes=0U;
    current.baseline_coins=net_coins;
    if(Save()) return 1U;
    current=prior; return 0U;
}

uint8_t MachineLock_CompleteReport(int64_t net_coins)
{
    LockRecord prior;
    if(!initialized) return 0U;
    if(!current.locked && !current.cycle_minutes && current.baseline_coins==net_coins) return 1U;
    prior=current;
    current.locked=0U; current.cycle_minutes=0U; current.baseline_coins=net_coins;
    if(Save()) return 1U;
    current=prior; return 0U;
}
