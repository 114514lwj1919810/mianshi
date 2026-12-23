#include "settings_flash.h"
#include "at24cs64.h"
#include "board_timer.h"
#include <stddef.h>
#include <string.h>
#include <limits.h>

/* V7 keeps the existing 768-byte ring: migrations never overwrite the newest slot.
 * Retired pool balances are archived, never reused as new-algorithm parameters. */
#define SLOT_SIZE 768U
#define SLOT_COUNT 8U
#define LEGACY_SLOT_COUNT 10U
#define MAGIC 0x33524147UL
#define COMMIT 0xC04D1732UL
#define PREFIX offsetof(GameAuthorityState,control)
typedef struct {
    uint32_t magic,version,length,sequence;
    uint8_t prefix[PREFIX];
    GameStatistics statistics;
    ElevenState eleven;
    uint64_t legacy_pool,legacy_loss;
    uint32_t legacy_reserve,legacy_padding;
    LinkJournal link;
    uint32_t crc,commit;
} LegacyRecord;
typedef struct {
    uint32_t scheme_id,locked_id,table_crc,counts[11];
    uint64_t double_paid;
    uint8_t outcome,mask,legacy_pending,scheme_version,locked_version,reserved[3];
} PackedEleven;
typedef struct {
    uint32_t magic,version,length,sequence;
    uint8_t prefix[PREFIX];
    GameStatistics statistics;
    PackedEleven eleven;
    uint64_t legacy_pool,legacy_loss;
    uint32_t legacy_reserve;
    uint16_t repeat_bets[6];
    LinkJournal link;
    uint32_t crc,commit;
} PackedRecordV11;
typedef struct {
    uint32_t magic,version,length,sequence;
    uint8_t prefix[PREFIX-18U];
    uint64_t service_in,service_out;
    GameStatistics statistics;
    PackedEleven eleven;
    uint64_t legacy_pool,legacy_loss;
    uint32_t legacy_reserve;
    uint16_t repeat_bets[6];
    LinkJournal link;
    uint32_t crc,commit;
} RecordV13;

typedef struct {
    uint32_t table_crc,counts[11];
    uint64_t double_paid;
    uint32_t bonus_points,bonus_display;
    uint8_t scheme_id,locked_id,scheme_version,locked_version;
    uint8_t outcome,mask,flags,multiplier;
} PackedElevenV14;
typedef struct {
    uint32_t magic,version,length,sequence;
    uint8_t prefix[PREFIX-18U];
    uint64_t service_in,service_out;
    GameStatistics statistics;
    PackedElevenV14 eleven;
    uint64_t legacy_pool,legacy_loss;
    uint32_t legacy_reserve;
    uint16_t repeat_bets[6];
    LinkJournal link;
    uint32_t crc,commit;
} Record;
typedef char SamePackedSize[(sizeof(PackedElevenV14)==sizeof(PackedEleven))?1:-1];
typedef char SameRecordSize[(sizeof(Record)==sizeof(RecordV13))?1:-1];
typedef char FitsSlot[(sizeof(Record)<=SLOT_SIZE)?1:-1];
static uint32_t sequence;
static uint8_t next_slot;
static Record record,verify;
static GameAuthorityState decoded;
static GameAuthorityState normalized;
typedef struct {
    uint32_t magic,version,sequence,reserved;
    AccountLedger ledger;
    uint32_t crc,commit;
} LedgerRecord;
typedef char LedgerSize[(sizeof(AccountLedger)==64U && sizeof(LedgerRecord)==88U)?1:-1];
static uint8_t ledger_slot=2U;
typedef struct {
    uint32_t magic,version,sequence,mode;
    ModeAccount other;
    uint32_t clear_host,clear_epoch,crc,commit;
} ModeRecord;
typedef char ModeRecordFits[(sizeof(ModeRecord)<=512U)?1:-1];
static uint8_t mode_slot=2U,mode_enabled=1U;
static ModeRecord mode_record,mode_verify,mode_current;
static union { uint64_t align; uint8_t bytes[SLOT_SIZE]; } raw_slot;
typedef struct {
    uint16_t address,length;
    uint8_t kind;
    const uint8_t *data;
} StorageJob;
static StorageJob async_jobs[17];
static uint8_t async_busy,async_count,async_job,async_wait,async_mode_slot,async_ledger_slot,async_recovery_required;
static uint16_t async_offset,async_chunk;
static uint32_t async_tick,async_invalid;
static LedgerRecord async_ledger;
uint8_t RuntimeStorage_Busy(void) { return async_busy; }
static uint32_t Crc(const void *p,uint32_t n)
{
    const uint8_t *b=p; uint32_t crc=0xffffffffU; uint8_t bit;
    while(n--) { crc^=*b++; for(bit=0;bit<8;bit++) crc=(crc>>1)^((crc&1U)?0xedb88320U:0U); }
    return crc^0xffffffffU;
}
static uint32_t Word(const uint8_t *p) { uint32_t v; memcpy(&v,p,4); return v; }
static uint8_t ModeValid(const ModeRecord *r)
{
    int64_t total,current;
    return r->magic==0x3241434dU && r->version==1U && r->mode<=1U &&
        r->commit==COMMIT && r->crc==Crc(r,offsetof(ModeRecord,crc)) &&
        AccountLedger_Profit(&r->other.ledger,&total,&current);
}
static uint8_t ModeLoad(GameAuthorityState *s,uint32_t seq)
{
    unsigned i; uint8_t found=0U;
    for(i=0;i<2U;i++) {
        if(AT24CS64_ReadBuffer((uint16_t)(0x1800U+i*512U),(uint8_t *)&mode_verify,sizeof(mode_verify))) return 0U;
        if(mode_verify.sequence==seq && ModeValid(&mode_verify)) {
            if(found || mode_verify.mode!=s->settings.machine_mode) return 0U;
            s->other_account=mode_verify.other; s->account_mode=(uint8_t)mode_verify.mode;
            s->clear_host=mode_verify.clear_host; s->clear_epoch=mode_verify.clear_epoch;
            mode_current=mode_verify;
            mode_slot=(uint8_t)i; found=1U;
        }
    }
    return found;
}
static uint8_t ModePrepare(const GameAuthorityState *s,uint32_t seq,uint8_t *slot)
{
    uint32_t invalid=0U; uint16_t address;
    if(mode_slot<2U && mode_current.mode==s->account_mode &&
       mode_current.clear_host==s->clear_host && mode_current.clear_epoch==s->clear_epoch &&
       !memcmp(&mode_current.other,&s->other_account,sizeof(s->other_account))) {
        if(AT24CS64_ReadBuffer((uint16_t)(0x1800U+mode_slot*512U),(uint8_t *)&mode_verify,sizeof(mode_verify))) return 0U;
        if(!memcmp(&mode_verify,&mode_current,sizeof(mode_current))) {
            *slot=mode_slot; mode_record=mode_current; return 1U;
        }
    }
    *slot=mode_slot<2U?(uint8_t)(mode_slot^1U):0U;
    address=(uint16_t)(0x1800U+*slot*512U);
    memset(&mode_record,0,sizeof(mode_record));
    mode_record.magic=0x3241434dU; mode_record.version=1U; mode_record.sequence=seq;
    mode_record.mode=s->account_mode; mode_record.other=s->other_account;
    mode_record.clear_host=s->clear_host; mode_record.clear_epoch=s->clear_epoch;
    mode_record.crc=Crc(&mode_record,offsetof(ModeRecord,crc)); mode_record.commit=COMMIT;
    if(!ModeValid(&mode_record)) return 0U;
    if(AT24CS64_WriteBuffer(address+offsetof(ModeRecord,commit),(const uint8_t *)&invalid,4U) ||
       AT24CS64_WriteBuffer(address,(const uint8_t *)&mode_record,offsetof(ModeRecord,commit)) ||
       AT24CS64_ReadBuffer(address,(uint8_t *)&mode_verify,offsetof(ModeRecord,commit)) ||
       memcmp(&mode_record,&mode_verify,offsetof(ModeRecord,commit)) ||
       AT24CS64_WriteBuffer(address+offsetof(ModeRecord,commit),(const uint8_t *)&mode_record.commit,4U) ||
       AT24CS64_ReadBuffer(address,(uint8_t *)&mode_verify,sizeof(mode_verify)) ||
       memcmp(&mode_record,&mode_verify,sizeof(mode_record))) return 0U;
    return 1U;
}
static uint8_t LedgerValid(const LedgerRecord *r)
{
    int64_t total,current;
    int64_t unit=r->version==3U?ACCOUNT_UNITS_PER_COIN:100;
    return r->magic==0x3147444CUL && r->version>=1U && r->version<=3U && !r->reserved &&
        !(r->ledger.flags&~(ACCOUNT_HISTORY_INCOMPLETE|ACCOUNT_REPORT_PENDING)) &&
        r->ledger.service_in>=0 && r->ledger.service_out>=0 &&
        r->ledger.coin_in>=0 && r->ledger.coin_out>=0 &&
        r->ledger.raw_coin_in>=r->ledger.coin_in && r->ledger.raw_coin_out>=r->ledger.coin_out &&
        !(r->ledger.coin_in%unit) && !(r->ledger.coin_out%unit) &&
        !(r->ledger.raw_coin_in%unit) && !(r->ledger.raw_coin_out%unit) &&
        r->commit==COMMIT && r->crc==Crc(r,offsetof(LedgerRecord,crc)) &&
        AccountLedger_Profit(&r->ledger,&total,&current);
}
static uint8_t LedgerLoad(GameAuthorityState *s,uint32_t paired_sequence,uint32_t main_version)
{
    LedgerRecord r; uint8_t i,found=0U;
    for(i=0U;i<2U;i++) {
        if(AT24CS64_ReadBuffer((uint16_t)(0x1F20U+i*128U),(uint8_t *)&r,sizeof(r))) return 0U;
        if(r.sequence==paired_sequence && LedgerValid(&r)) {
            if(found) return 0U;
            if((main_version>=16U)!=(r.version==3U)) return 0U;
            s->ledger=r.ledger;
            if(r.version<3U) {
                int64_t *values[]={&s->ledger.service_in,&s->ledger.service_out,&s->ledger.coin_in,
                    &s->ledger.coin_out,&s->ledger.reported_profit,&s->ledger.raw_coin_in,&s->ledger.raw_coin_out};
                unsigned j;
                for(j=0;j<7U;j++) {
                    if(*values[j]>INT64_MAX/ACCOUNT_CENTS_SCALE || *values[j]<INT64_MIN/ACCOUNT_CENTS_SCALE) return 0U;
                    *values[j]*=ACCOUNT_CENTS_SCALE;
                }
                if(r.version==1U) s->ledger.reported_lock=0U;
            }
            ledger_slot=i; found=1U;
        }
    }
    return found;
}
static uint8_t LedgerPrepare(const AccountLedger *a,uint32_t seq,uint8_t *slot)
{
    LedgerRecord r,v; uint32_t invalid=0U; uint16_t address;
    *slot=ledger_slot<2U?(uint8_t)(ledger_slot^1U):0U;
    address=(uint16_t)(0x1F20U+*slot*128U);
    memset(&r,0,sizeof(r)); r.magic=0x3147444CUL; r.version=3U; r.sequence=seq;
    /* Assign fields to keep padding deterministic across compilers. */
    r.ledger.service_in=a->service_in; r.ledger.service_out=a->service_out;
    r.ledger.coin_in=a->coin_in; r.ledger.coin_out=a->coin_out;
    r.ledger.reported_profit=a->reported_profit; r.ledger.flags=a->flags;
    r.ledger.raw_coin_in=a->raw_coin_in; r.ledger.raw_coin_out=a->raw_coin_out;
    r.ledger.reported_lock=a->reported_lock;
    r.crc=Crc(&r,offsetof(LedgerRecord,crc)); r.commit=COMMIT;
    if(!LedgerValid(&r)) return 0U;
    if(AT24CS64_ReadBuffer(address,(uint8_t *)&v,sizeof(v))) return 0U;
    if(LedgerValid(&v) && !memcmp(&r,&v,sizeof(r))) return 1U;
    if(AT24CS64_WriteBuffer(address+offsetof(LedgerRecord,commit),(const uint8_t *)&invalid,4U) ||
       AT24CS64_WriteBuffer(address,(const uint8_t *)&r,offsetof(LedgerRecord,commit)) ||
       AT24CS64_ReadBuffer(address,(uint8_t *)&v,offsetof(LedgerRecord,commit)) ||
       memcmp(&r,&v,offsetof(LedgerRecord,commit)) ||
       AT24CS64_WriteBuffer(address+offsetof(LedgerRecord,commit),(const uint8_t *)&r.commit,4U) ||
       AT24CS64_ReadBuffer(address,(uint8_t *)&v,sizeof(v)) || memcmp(&r,&v,sizeof(r))) return 0U;
    return 1U;
}
static uint8_t LedgerMigrate(GameAuthorityState *s,uint32_t version)
{
    /* Start a new measurement epoch. Never revalue legacy points using today's rate. */
    memset(&s->ledger,0,sizeof(s->ledger));
    s->ledger.flags=ACCOUNT_HISTORY_INCOMPLETE;
    if(s->account.coin_in_count>INT64_MAX/ACCOUNT_UNITS_PER_COIN || s->account.payout_count>INT64_MAX/ACCOUNT_UNITS_PER_COIN) return 0U;
    s->ledger.raw_coin_in=(int64_t)s->account.coin_in_count*ACCOUNT_UNITS_PER_COIN;
    s->ledger.raw_coin_out=(int64_t)s->account.payout_count*ACCOUNT_UNITS_PER_COIN;
    if(version>=12U && !s->service_credit_in && !s->service_credit_out) {
        if(s->account.report_coin_in>s->account.coin_in_count || s->account.report_coin_out>s->account.payout_count) return 0U;
        s->ledger.reported_profit=(int64_t)s->account.report_coin_in*ACCOUNT_UNITS_PER_COIN-(int64_t)s->account.report_coin_out*ACCOUNT_UNITS_PER_COIN;
        s->ledger.coin_in=(int64_t)(s->account.coin_in_count-s->account.report_coin_in)*ACCOUNT_UNITS_PER_COIN;
        s->ledger.coin_out=(int64_t)(s->account.payout_count-s->account.report_coin_out)*ACCOUNT_UNITS_PER_COIN;
        s->ledger.flags=0U;
    }
    return 1U;
}
static uint8_t Basic(const GameAuthorityState *s)
{
    if(s->setting_resume_state>GAME_STATE_FAULT || s->setting_resume_state==GAME_STATE_SETTING) return 0U;
    uint8_t i; for(i=0;i<6U;i++) if(s->repeat_bets[i]>10000U) return 0U;
    if(s->bonus_formula_version!=0U && s->bonus_formula_version!=2U && s->bonus_formula_version!=3U) return 0U;
    if(s->bonus_formula_version==3U) {
        if(s->bonus_points>160000U || s->bonus_multiplier>16U ||
           (s->bonus_display && (s->bonus_display%100U || s->bonus_display>1280500U))) return 0U;
    } else if(s->bonus_formula_version==2U) {
        if(s->bonus_points>100000U || s->bonus_multiplier>10U ||
           (s->bonus_display && (s->bonus_display%100U || s->bonus_display>800500U))) return 0U;
    } else if(s->bonus_points && (s->bonus_points<50U || s->bonus_points>1000U || s->bonus_points%10U)) return 0U;
    return s->bonus_active<=1U && s->state<=GAME_STATE_FAULT && s->selected_id>=1U && s->selected_id<=6U &&
        s->winner_id<=6U && s->settings_revision &&
        (uint64_t)s->balance_points+s->win_remaining_points<=INT32_MAX &&
        s->payout_done<=s->payout_target && s->pending_payout_coins==s->payout_target-s->payout_done &&
        s->account.coin_in_value<=INT64_MAX && s->account.commitment<=INT64_MAX;
}
static void DecodeLegacy(const LegacyRecord *r,GameAuthorityState *s)
{
    memset(s,0,sizeof(*s)); memcpy(s,r->prefix,PREFIX);
    s->statistics=r->statistics; s->eleven=r->eleven;
    s->link=r->link;
    s->reward.pool_points=r->legacy_pool; s->reward.net_loss_points=r->legacy_loss;
    s->reward.reserve_remainder=r->legacy_reserve;
    s->control.accounting_version=7U; s->control.odds_mode=1U;
    { uint8_t i; for(i=0;i<6U;i++) s->repeat_bets[i]=(uint16_t)s->locked_bets[i]; }
    if(s->eleven.mask) {
        uint8_t i;
        for(i=0;i<6U;i++) if(s->eleven.mask&(1U<<i)) { s->winner_id=i+1U; break; }
        for(i++;i<6U;i++) if(s->eleven.mask&(1U<<i)) { s->reward.partner_id=i+1U; break; }
        s->reward.planned_jackpot=s->reward.partner_id!=0U;
    }
}
static void DecodeV11(const PackedRecordV11 *r,GameAuthorityState *s)
{
    LegacyRecord old;
    memset(&old,0,sizeof(old)); memcpy(old.prefix,r->prefix,PREFIX);
    old.statistics=r->statistics; old.link=r->link;
    old.legacy_pool=r->legacy_pool; old.legacy_loss=r->legacy_loss; old.legacy_reserve=r->legacy_reserve;
    old.eleven.scheme_id=r->eleven.scheme_id; old.eleven.scheme_version=r->eleven.scheme_version;
    old.eleven.locked_id=r->eleven.locked_id; old.eleven.locked_version=r->eleven.locked_version;
    old.eleven.table_crc=r->eleven.table_crc; memcpy(old.eleven.counts,r->eleven.counts,sizeof(old.eleven.counts));
    old.eleven.double_paid=r->eleven.double_paid; old.eleven.outcome=r->eleven.outcome;
    old.eleven.mask=r->eleven.mask; old.eleven.legacy_pending=r->eleven.legacy_pending;
    DecodeLegacy(&old,s); memcpy(s->repeat_bets,r->repeat_bets,sizeof(s->repeat_bets));
    if(r->version>=11U) {
        s->bonus_points=(uint32_t)r->eleven.reserved[0]|(uint32_t)r->eleven.reserved[1]<<8;
        s->bonus_active=r->version>=13U?(r->eleven.reserved[2]&1U):r->eleven.reserved[2];
        if(r->version>=13U) s->setting_resume_state=r->eleven.reserved[2]>>1;
        else if(s->state==GAME_STATE_SETTING) s->setting_resume_state=s->win_remaining_points?GAME_STATE_WIN_WAIT_START:s->balance_points?GAME_STATE_BETTING:GAME_STATE_IDLE;
    }
}
static void Decode(const RecordV13 *r,GameAuthorityState *s)
{
    PackedRecordV11 old; uint8_t i; uint32_t odd; size_t before=offsetof(GameAuthorityState,locked_odds);
    memset(&old,0,sizeof(old)); old.version=r->version;
    memcpy(old.prefix,r->prefix,before);
    for(i=0;i<6U;i++) { odd=r->prefix[before+i]; memcpy(old.prefix+before+i*4U,&odd,4U); }
    memcpy(old.prefix+before+24U,r->prefix+before+6U,PREFIX-before-24U);
    old.statistics=r->statistics; old.eleven=r->eleven; old.legacy_pool=r->legacy_pool;
    old.legacy_loss=r->legacy_loss; old.legacy_reserve=r->legacy_reserve;
    memcpy(old.repeat_bets,r->repeat_bets,sizeof(old.repeat_bets)); old.link=r->link;
    DecodeV11(&old,s); s->service_credit_in=r->service_in; s->service_credit_out=r->service_out;
}
static void Decode14(const Record *r,GameAuthorityState *s)
{
    RecordV13 old;
    memcpy(&old,r,sizeof(old)); old.version=13U;
    memset(&old.eleven,0,sizeof(old.eleven));
    old.eleven.scheme_id=r->eleven.scheme_id; old.eleven.locked_id=r->eleven.locked_id;
    old.eleven.scheme_version=r->eleven.scheme_version; old.eleven.locked_version=r->eleven.locked_version;
    old.eleven.table_crc=r->eleven.table_crc; memcpy(old.eleven.counts,r->eleven.counts,sizeof(old.eleven.counts));
    old.eleven.double_paid=r->eleven.double_paid; old.eleven.outcome=r->eleven.outcome; old.eleven.mask=r->eleven.mask;
    old.eleven.legacy_pending=(r->eleven.flags>>6)&1U;
    old.eleven.reserved[2]=r->eleven.flags&31U;
    Decode(&old,s);
    s->bonus_points=r->eleven.bonus_points; s->bonus_display=r->eleven.bonus_display;
    if(s->eleven.scheme_version>=5U) {
        s->combo_wait[0]=(uint8_t)(s->bonus_points>>24);
        s->combo_wait[1]=(uint8_t)(s->bonus_display>>24);
        s->bonus_points&=0xffffffU; s->bonus_display&=0xffffffU;
    }
    s->bonus_formula_version=(r->eleven.flags&128U)?3U:(r->eleven.flags&32U)?2U:0U; s->bonus_multiplier=r->eleven.multiplier;
    if(r->version>=18U) { s->reward.reserve_remainder=0U; memcpy(&s->lock_base,&r->legacy_loss,8U); s->reward.net_loss_points=0U; }
}
static uint8_t ValidNew(const Record *r)
{
    if(r->magic!=MAGIC || (r->version<8U || r->version>19U) || r->length!=sizeof(*r) ||
       r->commit!=COMMIT || r->crc!=Crc(r,offsetof(Record,crc))) return 0U;
    if(r->version>=14U) Decode14(r,&decoded); else if(r->version>=12U) Decode((const RecordV13 *)r,&decoded); else if(r->version>=10U) DecodeV11((const PackedRecordV11 *)r,&decoded); else DecodeLegacy((const LegacyRecord *)r,&decoded);
    if(r->version==8U) decoded.settings.small_pace_percent=5U;
    if(r->version<19U) decoded.settings.return_band_bp=500U;
    if(r->version<10U) { decoded.settings.control_level=1500U; decoded.settings.return_band_bp=800U; }
    if(r->version<16U) {
        if(decoded.settings.coin_credit_points<10U) decoded.settings.coin_credit_points=10U;
        if(decoded.settings.bet_points!=1U && decoded.settings.bet_points!=10U && decoded.settings.bet_points!=50U) decoded.settings.bet_points=10U;
    }
    return decoded.link.phase<=(r->version==8U?4U:6U) && decoded.link.seconds>=5U && decoded.link.seconds<=120U &&
        decoded.combo_wait[0]<=103U && decoded.combo_wait[1]<=103U &&
        Basic(&decoded) && GameSettings_Validate(&decoded.settings) &&
        (decoded.eleven.scheme_version<4U?decoded.settings.target_rtp_bp==decoded.eleven.scheme_id*100U:
         WinnerControl_ConfigId(&decoded.settings)==decoded.eleven.scheme_id) && WinnerControl_ValidateJournal(&decoded);
}
static uint32_t OldLength(uint32_t version)
{
    if(version==3U || version==4U) return offsetof(GameAuthorityState,reward);
    if(version==5U) return offsetof(GameAuthorityState,statistics);
    return version==6U?offsetof(GameAuthorityState,eleven):0U;
}
static uint8_t ValidOld(const uint8_t *raw)
{
    uint32_t version=Word(raw+4U),length=OldLength(version),i;
    GameSettings *s;
    if(version==7U) {
        uint32_t offset=offsetof(LegacyRecord,link);
        if(Word(raw)!=MAGIC || Word(raw+8U)!=offset+8U || Word(raw+offset+4U)!=COMMIT || Word(raw+offset)!=Crc(raw,offset)) return 0U;
        DecodeLegacy((const LegacyRecord *)raw,&decoded); memset(&decoded.link,0,sizeof(decoded.link)); decoded.link.seconds=20U;
        decoded.settings.small_pace_percent=5U;
        decoded.settings.control_level=1500U; decoded.settings.return_band_bp=800U;
        return Basic(&decoded) && GameSettings_Validate(&decoded.settings) && WinnerControl_ValidateJournal(&decoded);
    }
    if(!length || Word(raw)!=MAGIC || Word(raw+8U)!=length ||
       Word(raw+16U+length+4U)!=COMMIT || Word(raw+16U+length)!=Crc(raw,16U+length)) return 0U;
    GameAuthority_Init(&decoded); memcpy(&decoded,raw+16U,length);
    s=&decoded.settings;
    if(!Basic(&decoded) || !s->coin_credit_points || s->coin_credit_points>100U ||
       !s->bet_points || s->bet_points>100U || !s->payout_unit_points || s->payout_unit_points>1000U ||
       s->coin_input>=20U || (s->payout_input>=20U && s->payout_input!=255U) ||
       (s->payout_output>=16U && s->payout_output!=255U) ||
       ((s->payout_input==255U)!=(s->payout_output==255U))) return 0U;
    for(i=0;i<6U;i++) if(!s->base_odds[i] || s->base_odds[i]>99U) return 0U;
    return 1U;
}
uint8_t RuntimeStorage_Load(GameAuthorityState *s)
{
    uint8_t i,found=0U,dirty=0U,migrated=0U; uint32_t j,loaded_version=0U,mode_ref=0U;
    uint16_t historical_repeat[6]={0}; uint32_t repeat_sequence=0U; uint8_t repeat_found=0U;
    uint32_t bad_sequence=0U; uint8_t bad_committed=0U;
    if(async_busy) return 0U;
    async_recovery_required=0U;
    sequence=0U; next_slot=0U; ledger_slot=2U; mode_slot=2U; mode_enabled=1U;
    for(i=0;i<LEGACY_SLOT_COUNT;i++) {
        if(i>=SLOT_COUNT && found && loaded_version>=18U) break;
        if(AT24CS64_ReadBuffer(i*SLOT_SIZE,raw_slot.bytes,SLOT_SIZE)!=0) return 0U;
        if(ValidNew((const Record *)raw_slot.bytes) || ValidOld(raw_slot.bytes)) {
            uint32_t seq=Word(raw_slot.bytes+12U);
            if(Word(raw_slot.bytes+4U)<10U && !GameAuthority_RepeatTotal(&decoded)) {
                for(j=0;j<6U;j++) if(decoded.locked_bets[j]<=10000U) decoded.repeat_bets[j]=(uint16_t)decoded.locked_bets[j];
            }
            if(GameAuthority_RepeatTotal(&decoded) && (!repeat_found || (int32_t)(seq-repeat_sequence)>0)) {
                memcpy(historical_repeat,decoded.repeat_bets,sizeof(historical_repeat)); repeat_sequence=seq; repeat_found=1U;
            }
            if(!found || (int32_t)(seq-sequence)>0) {
                *s=decoded; loaded_version=Word(raw_slot.bytes+4U);
                if(loaded_version>=18U) mode_ref=((const Record *)raw_slot.bytes)->legacy_reserve;
                sequence=seq; next_slot=(i+1U)%SLOT_COUNT; found=1U;
            }
        } else {
            /* A committed newer V15 with bad CRC is not a license to roll money back. */
            if((i<SLOT_COUNT || Word(raw_slot.bytes)==MAGIC) &&
               (Word(raw_slot.bytes+4U)>=15U && Word(raw_slot.bytes+4U)<=19U) && Word(raw_slot.bytes+offsetof(Record,commit))==COMMIT) {
                uint32_t seq=Word(raw_slot.bytes+12U);
                if(!bad_committed || (int32_t)(seq-bad_sequence)>0) bad_sequence=seq;
                bad_committed=1U;
            }
            for(j=0;j<SLOT_SIZE;j++) if(raw_slot.bytes[j]!=0U && raw_slot.bytes[j]!=255U) dirty=1U;
        }
    }
    if(bad_committed && (!found || (int32_t)(bad_sequence-sequence)>=0)) return 0U;
    if(found) {
        if(loaded_version>=15U) { if(!LedgerLoad(s,sequence,loaded_version)) return 0U; if(loaded_version<16U) migrated=1U; }
        else { if(!LedgerMigrate(s,loaded_version)) return 0U; migrated=1U; }
        /* Old committed rounds keep their money; use a common cosmetic ceiling. */
        if(loaded_version<14U && s->link.phase>=3U) s->bonus_display=800500U;
        if(loaded_version<10U) {
            for(j=0;j<6U;j++) if(s->locked_bets[j]>10000U) return 0U;
            if(!GameAuthority_RepeatTotal(s) && repeat_found) memcpy(s->repeat_bets,historical_repeat,sizeof(s->repeat_bets));
            if(loaded_version<9U) s->settings.small_pace_percent=5U;
            s->settings.control_level=1500U; s->settings.return_band_bp=800U;
            if(loaded_version==3U && s->settings.coin_input==2U) s->settings.coin_input=3U;
            (void)WinnerControl_Migrate(s); migrated=1U;
            if(loaded_version<8U) { memset(&s->link,0,sizeof(s->link)); s->link.seconds=20U; }
        }
        if(loaded_version<12U) {
            s->settings.lion_max_bet=s->settings.other_max_bet=1000U;
            if(s->settings.max_round_bet<6000U) s->settings.max_round_bet=6000U;
            for(j=0;j<6U;j++) if(s->bets[j]>s->settings.lion_max_bet) s->settings.lion_max_bet=s->settings.other_max_bet=s->bets[j];
            s->settings.coin_input=12U; if(s->settings.payout_output!=255U) s->settings.payout_input=13U;
            if(s->settings_revision<UINT32_MAX) s->settings_revision++;
            migrated=1U;
        }
        if(loaded_version<19U) s->settings.return_band_bp=500U;
        if(loaded_version<17U) { s->settings.acceptor_source=0U; migrated=1U; }
        if(loaded_version>=18U) { if(!ModeLoad(s,mode_ref)) return 0U; }
        else {
            /* Approved one-time reset of mixed historical accounts only.
             * Commit a bridge below 0x1800 before reusing old slots 8/9. */
            s->account_mode=(uint8_t)s->settings.machine_mode;
            memset(&s->other_account,0,sizeof(s->other_account));
            GameAuthority_ClearAccount(s,s->account_mode);
            mode_enabled=0U;
            if(!RuntimeStorage_Save(s)) { mode_enabled=1U; return 0U; }
            mode_enabled=1U; migrated=1U;
        }
        if(s->eleven.scheme_version<6U) {
            s->statistics.bonus_hits=s->other_account.statistics.bonus_hits=0U;
        }
        GameAuthority_UpdateOdds(s);
        if(!GameSettings_Validate(&s->settings) || !WinnerControl_ValidateJournal(s)) return 0U;
        return migrated?RuntimeStorage_Save(s):1U;
    }
    if(dirty) return 0U; /* Never silently clear an unreadable account. */
    return RuntimeStorage_Save(s);
}
static void BuildRecord(const GameAuthorityState *s)
{
    size_t before=offsetof(GameAuthorityState,locked_odds); uint8_t i;
    memset(&record,0,sizeof(record)); record.magic=MAGIC; record.version=mode_enabled?19U:17U;
    record.length=sizeof(record); record.sequence=sequence+1U;
    memcpy(record.prefix,s,before);
    for(i=0;i<6U;i++) record.prefix[before+i]=(uint8_t)s->locked_odds[i];
    memcpy(record.prefix+before+6U,(const uint8_t *)s+before+24U,PREFIX-before-24U);
    record.service_in=s->service_credit_in; record.service_out=s->service_credit_out;
    record.statistics=s->statistics;
    record.eleven.scheme_id=s->eleven.scheme_id; record.eleven.scheme_version=(uint8_t)s->eleven.scheme_version;
    record.eleven.locked_id=s->eleven.locked_id; record.eleven.locked_version=(uint8_t)s->eleven.locked_version;
    record.eleven.table_crc=s->eleven.table_crc; memcpy(record.eleven.counts,s->eleven.counts,sizeof(record.eleven.counts));
    record.eleven.double_paid=s->eleven.double_paid; record.eleven.outcome=s->eleven.outcome;
    record.eleven.mask=s->eleven.mask;
    record.eleven.bonus_points=s->bonus_points; record.eleven.bonus_display=s->bonus_display;
    /* V5: both amounts fit in 21 bits; store waits in the same CRC-protected record. */
    if(s->eleven.scheme_version>=5U) {
        record.eleven.bonus_points|=(uint32_t)s->combo_wait[0]<<24;
        record.eleven.bonus_display|=(uint32_t)s->combo_wait[1]<<24;
    }
    record.eleven.flags=(uint8_t)(s->bonus_active|(s->setting_resume_state<<1)|
        (s->bonus_formula_version==2U?32U:0U)|(s->bonus_formula_version==3U?128U:0U)|(s->eleven.legacy_pending?64U:0U));
    record.eleven.multiplier=s->bonus_multiplier;
    memcpy(record.repeat_bets,s->repeat_bets,sizeof(record.repeat_bets));
    record.legacy_pool=s->reward.pool_points; record.legacy_loss=s->reward.net_loss_points;
    record.legacy_reserve=s->reward.reserve_remainder;
    if(mode_enabled) memcpy(&record.legacy_loss,&s->lock_base,8U);
    record.link=s->link; if(!record.link.seconds) record.link.seconds=20U;
    record.commit=COMMIT;
}
static void AsyncJob(uint8_t kind,uint16_t address,const void *data,uint16_t length)
{
    StorageJob *j=&async_jobs[async_count++];
    j->kind=kind; j->address=address; j->data=(const uint8_t *)data; j->length=length;
}
static void AsyncRecord(uint16_t address,const void *data,uint16_t length)
{
    AsyncJob(2U,address+length-4U,&async_invalid,4U);
    AsyncJob(2U,address,data,length-4U);
    AsyncJob(1U,address,data,length-4U);
    AsyncJob(2U,address+length-4U,(const uint8_t *)data+length-4U,4U);
    AsyncJob(1U,address,data,length);
}
uint8_t RuntimeStorage_Begin(const GameAuthorityState *s)
{
    unsigned i; uint8_t reuse;
    if(async_busy || async_recovery_required || !s) return 0U;
    if(s->account_mode!=!!s->settings.machine_mode) { normalized=*s; GameAuthority_AccountSync(&normalized); s=&normalized; }
    if(!Basic(s) || !GameSettings_Validate(&s->settings) || !WinnerControl_ValidateJournal(s) || s->link.phase>6U) return 0U;
    for(i=0;i<6U;i++) if(s->locked_odds[i]>255U) return 0U;
    BuildRecord(s);
    async_count=async_job=async_wait=0U; async_offset=0U; async_invalid=0U;
    async_mode_slot=mode_slot;
    if(mode_enabled) {
        reuse=mode_slot<2U && mode_current.mode==s->account_mode &&
            mode_current.clear_host==s->clear_host && mode_current.clear_epoch==s->clear_epoch &&
            !memcmp(&mode_current.other,&s->other_account,sizeof(s->other_account));
        if(reuse) {
            mode_record=mode_current;
            AsyncJob(1U,(uint16_t)(0x1800U+mode_slot*512U),&mode_record,sizeof(mode_record));
        } else {
            async_mode_slot=mode_slot<2U?(uint8_t)(mode_slot^1U):0U;
            memset(&mode_record,0,sizeof(mode_record));
            mode_record.magic=0x3241434dU; mode_record.version=1U; mode_record.sequence=record.sequence;
            mode_record.mode=s->account_mode; mode_record.other=s->other_account;
            mode_record.clear_host=s->clear_host; mode_record.clear_epoch=s->clear_epoch;
            mode_record.crc=Crc(&mode_record,offsetof(ModeRecord,crc)); mode_record.commit=COMMIT;
            if(!ModeValid(&mode_record)) return 0U;
            AsyncRecord((uint16_t)(0x1800U+async_mode_slot*512U),&mode_record,sizeof(mode_record));
        }
        record.legacy_reserve=mode_record.sequence;
    }
    memset(&async_ledger,0,sizeof(async_ledger));
    async_ledger.magic=0x3147444CUL; async_ledger.version=3U; async_ledger.sequence=record.sequence;
    async_ledger.ledger=s->ledger;
    async_ledger.crc=Crc(&async_ledger,offsetof(LedgerRecord,crc)); async_ledger.commit=COMMIT;
    if(!LedgerValid(&async_ledger)) return 0U;
    async_ledger_slot=ledger_slot<2U?(uint8_t)(ledger_slot^1U):0U;
    AsyncRecord((uint16_t)(0x1F20U+async_ledger_slot*128U),&async_ledger,sizeof(async_ledger));
    record.crc=Crc(&record,offsetof(Record,crc));
    AsyncRecord((uint16_t)(next_slot*SLOT_SIZE),&record,sizeof(record));
    async_recovery_required=1U; async_busy=1U; return 1U;
}
uint8_t RuntimeStorage_Poll(uint32_t now)
{
    uint8_t bytes[32]; StorageJob *j; uint16_t n; int result;
    if(!async_busy) return 2U;
    if(async_wait) {
        if((uint32_t)(now-async_tick)<6U) return 0U; /* Allow for tick quantization. */
        async_wait=0U; async_offset+=async_chunk;
    }
    j=&async_jobs[async_job];
    if(async_offset==j->length) {
        async_offset=0U;
        if(++async_job==async_count) {
            mode_slot=async_mode_slot; if(mode_enabled) mode_current=mode_record;
            ledger_slot=async_ledger_slot; sequence=record.sequence; next_slot=(next_slot+1U)%SLOT_COUNT;
            async_busy=0U; async_recovery_required=0U; return 1U;
        }
        j=&async_jobs[async_job];
    }
    n=(uint16_t)(j->length-async_offset);
    if(n>32U) n=32U;
    if(j->kind==2U) {
        uint16_t boundary=(uint16_t)(32U-((j->address+async_offset)%32U));
        if(n>boundary) n=boundary;
#ifdef ELEVEN_HOST_TEST
        result=AT24CS64_WriteBuffer(j->address+async_offset,j->data+async_offset,n);
#else
        result=AT24CS64_WritePageStart(j->address+async_offset,j->data+async_offset,n);
#endif
        if(!result) {
            /* The EEPROM starts its write cycle at STOP, after the bytes went out. */
            async_tick=BoardTimer_Millis(); async_wait=1U; async_chunk=n; return 0U;
        }
    } else {
        result=AT24CS64_ReadBuffer(j->address+async_offset,bytes,n);
        if(!result) {
            if(memcmp(j->data+async_offset,bytes,n)) result=1;
            if(!result) { async_offset+=n; return 0U; }
        }
    }
    async_busy=0U; return 2U;
}
uint8_t RuntimeStorage_Save(const GameAuthorityState *s)
{
    uint16_t address; uint32_t invalid=0U; uint8_t adopted=0U,prepared_slot,prepared_mode;
    if(async_busy) return 0U;
    async_recovery_required=1U;
    if(s->account_mode!=!!s->settings.machine_mode) { normalized=*s; GameAuthority_AccountSync(&normalized); s=&normalized; }
    if(!Basic(s) || !GameSettings_Validate(&s->settings) || !WinnerControl_ValidateJournal(s) || s->link.phase>6U) return 0U;
    /* A failed final read may have committed. Adopt it before changing that sidecar. */
    for(;;) {
        address=(uint16_t)(next_slot*SLOT_SIZE);
        if(AT24CS64_ReadBuffer(address,(uint8_t *)&verify,sizeof(verify))!=0) return 0U;
        if(!ValidNew(&verify) || verify.version<15U || verify.sequence!=sequence+1U) break;
        if(adopted++>=SLOT_COUNT) return 0U;
        if(!LedgerLoad(&decoded,verify.sequence,verify.version)) return 0U;
        if(verify.version>=18U && !ModeLoad(&decoded,verify.legacy_reserve)) return 0U;
        sequence=verify.sequence; next_slot=(next_slot+1U)%SLOT_COUNT;
    }
    prepared_mode=mode_slot;
    {
        uint8_t i;
        for(i=0;i<6U;i++) if(s->locked_odds[i]>255U) return 0U;
    }
    BuildRecord(s);
    /* Preserve the active sidecar until the matching main record is committed. */
    if(!LedgerPrepare(&s->ledger,record.sequence,&prepared_slot)) return 0U;
    if(mode_enabled && !ModePrepare(s,record.sequence,&prepared_mode)) return 0U;
    if(mode_enabled) record.legacy_reserve=mode_record.sequence;
    record.crc=Crc(&record,offsetof(Record,crc));
    /* A previous commit may have succeeded while its final read-back failed. */
    if(AT24CS64_ReadBuffer(address,(uint8_t *)&verify,sizeof(verify))!=0) return 0U;
    if(ValidNew(&verify) && !memcmp(&record,&verify,sizeof(record))) {
        mode_slot=prepared_mode; if(mode_enabled) mode_current=mode_record;
        ledger_slot=prepared_slot; sequence=record.sequence; next_slot=(next_slot+1U)%SLOT_COUNT; async_recovery_required=0U; return 1U;
    }
    if(AT24CS64_WriteBuffer(address+offsetof(Record,commit),(const uint8_t *)&invalid,4U)!=0 ||
       AT24CS64_WriteBuffer(address,(const uint8_t *)&record,offsetof(Record,commit))!=0 ||
       AT24CS64_ReadBuffer(address,(uint8_t *)&verify,offsetof(Record,commit))!=0 ||
       memcmp(&record,&verify,offsetof(Record,commit))) return 0U;
    if(AT24CS64_WriteBuffer(address+offsetof(Record,commit),(const uint8_t *)&record.commit,4U)!=0 ||
       AT24CS64_ReadBuffer(address,(uint8_t *)&verify,sizeof(verify))!=0 || !ValidNew(&verify)) return 0U;
    mode_slot=prepared_mode; if(mode_enabled) mode_current=mode_record;
    ledger_slot=prepared_slot; sequence=record.sequence; next_slot=(next_slot+1U)%SLOT_COUNT; async_recovery_required=0U; return 1U;
}
uint8_t RuntimeStorage_DiscardHistory(void)
{
    if(async_busy) return 0U;
    uint8_t i,keep=(next_slot+SLOT_COUNT-1U)%SLOT_COUNT; uint16_t address;
    uint32_t invalid=0U,readback,length;
    if(AT24CS64_ReadBuffer(keep*SLOT_SIZE,(uint8_t *)&verify,sizeof(verify))!=0 ||
       !ValidNew(&verify) || verify.sequence!=sequence) return 0U;
    for(i=0;i<SLOT_COUNT;i++) {
        if(i==keep) continue;
        if(AT24CS64_ReadBuffer(i*SLOT_SIZE,raw_slot.bytes,SLOT_SIZE)!=0) return 0U;
        if(ValidNew((const Record *)raw_slot.bytes)) length=offsetof(Record,commit);
        else if(ValidOld(raw_slot.bytes)) length=Word(raw_slot.bytes+4U)==7U?offsetof(LegacyRecord,link)+4U:16U+OldLength(Word(raw_slot.bytes+4U))+4U;
        else continue;
        address=(uint16_t)(i*SLOT_SIZE+length);
        if(AT24CS64_WriteBuffer(address,(const uint8_t *)&invalid,4U)!=0 ||
           AT24CS64_ReadBuffer(address,(uint8_t *)&readback,4U)!=0 || readback) return 0U;
    }
    return 1U;
}
uint8_t SettingsFlash_Load(GameSettings *s) { (void)s; return 0U; }
uint8_t SettingsFlash_Save(const GameSettings *s) { (void)s; return 0U; }

