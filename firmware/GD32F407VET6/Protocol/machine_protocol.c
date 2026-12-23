#include "machine_protocol.h"
#include <string.h>
#include <stdio.h>
#include <stdint.h>

static uint8_t Number(const char **p,uint32_t *v)
{
    uint32_t n=0; const char *a=*p;
    if(*a<'0'||*a>'9') return 0;
    while(*a>='0'&&*a<='9') { uint32_t d=(uint32_t)(*a++-'0'); if(n>(UINT32_MAX-d)/10) return 0; n=n*10+d; }
    *p=a; *v=n; return 1;
}
static uint8_t Literal(const char **p,const char *text)
{ size_t n=strlen(text); if(strncmp(*p,text,n)) return 0; *p+=n; return 1; }
static uint32_t IdentityWord(const uint8_t *p)
{ return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
uint8_t MachineProtocol_IdentityNumber(char *out,size_t size,const uint8_t *prefix)
{
    unsigned i,n=0U;
    if(!out || size<9U || !prefix) return 0U;
    out[0]=0;
    if(IdentityWord(prefix)!=0x3144494aU || IdentityWord(prefix+4)!=1U || IdentityWord(prefix+8)!=0x31305241U) return 0U;
    for(i=0;i<8U && prefix[24U+i];i++) {
        uint8_t c=prefix[24U+i];
        if(c=='-') continue;
        if(c<'0' || c>'9') { out[0]=0; return 0U; }
        out[n++]=(char)c;
    }
    out[n]=0; return n!=0U;
}
static int64_t ReportCents(int64_t value)
{
    int64_t q=value/ACCOUNT_CENTS_SCALE,r=value%ACCOUNT_CENTS_SCALE;
    if(r>=ACCOUNT_CENTS_SCALE/2) q++;
    else if(r<=-ACCOUNT_CENTS_SCALE/2) q--;
    return q;
}
uint8_t MachineProtocol_ReportChallenge(MachineReportChallenge *p,const GameAuthorityState *s,
    const char *number,uint32_t minutes,uint32_t nonce)
{
    int64_t all,period; unsigned i; uint32_t id=0U;
    if(!p || !number || !*number || nonce>=100000000U || s->ledger.flags ||
       !AccountLedger_Profit(&s->ledger,&all,&period)) return 0U;
    for(i=0;number[i];i++) {
        if(i>=8U || number[i]<'0' || number[i]>'9') return 0U;
        id=id*10U+(uint32_t)(number[i]-'0');
    }
    if(!id) return 0U;
    p->minutes=minutes; p->number=id; p->count=s->account.report_count; p->check=nonce;
    p->total_cents=ReportCents(all); p->current_cents=ReportCents(period); return 1U;
}
uint8_t MachineProtocol_Report(char *out,size_t size,const GameAuthorityState *s,
    const char *number,uint32_t minutes,uint32_t nonce,uint32_t request)
{
    MachineReportChallenge p; int n;
    if(!request || !MachineProtocol_ReportChallenge(&p,s,number,minutes,nonce)) return 0U;
    n=snprintf(out,size,"P:v=2,alg=2,q=%lu,m=%u,t=%lu,id=%s,a=%lld,c=%lld,n=%lu,k=%08lu",
        (unsigned long)request,(unsigned)s->account_mode,(unsigned long)minutes,number,
        (long long)p.total_cents,(long long)p.current_cents,
        (unsigned long)s->account.report_count,(unsigned long)nonce);
    return n>0 && (size_t)n<size;
}
uint8_t MachineProtocol_Parse(const char *line,MachineRequest *r)
{
    const char *p=line; uint8_t i;
    memset(r,0,sizeof(*r));
    if(!strcmp(line,"SETTINGS_GET")) { r->type=MC_SETTINGS_GET; return 1; }
    if(!strcmp(line,"ACCOUNT_GET")) { r->type=MC_ACCOUNT_GET; r->mode=2U; return 1; }
    if(Literal(&p,"ACCOUNT_GET:mode=")) {
        r->type=MC_ACCOUNT_GET;
        return Number(&p,&r->mode) && r->mode<=1U && !*p;
    }
    p=line;
    if(!strcmp(line,"LOCK_GET")) { r->type=MC_LOCK_GET; return 1; }
    if(!strcmp(line,"VGET")) { r->type=MC_AUDIO_GET; return 1; }
    if(Literal(&p,"SETTINGS_APPLY:req=")) r->type=MC_SETTINGS_APPLY;
    else if(Literal(&p,"SERVICE_ENTER:req=")) r->type=MC_ENTER;
    else if(Literal(&p,"SERVICE_EXIT:req=")) r->type=MC_EXIT;
    else if(Literal(&p,"SERVICE_AUTH:req=")) r->type=MC_AUTH;
    else if(Literal(&p,"ACCOUNT_REPORT:req=")) r->type=MC_REPORT;
    else if(Literal(&p,"ACCOUNT_CLEAR:req=")) r->type=MC_CLEAR;
    else if(Literal(&p,"ACCOUNT_RESET:req=")) r->type=MC_ACCOUNT_RESET;
    else if(Literal(&p,"FACTORY_RESET:req=")) r->type=MC_FACTORY_RESET;
    else if(Literal(&p,"LOCK_CODE:req=")) r->type=MC_LOCK_CODE;
    else if(Literal(&p,"LOCK_CONFIG:req=")) r->type=MC_LOCK_CONFIG;
    else if(Literal(&p,"VSET:req=")) r->type=MC_AUDIO_SET;
    else if(Literal(&p,"REPORT_GET:req=")) r->type=MC_REPORT_GET;
    else if(Literal(&p,"REPORT_CODE:req=")) r->type=MC_REPORT_CODE;
    else return 0;
    if(!Number(&p,&r->req) || !r->req) return 0;
    if(r->type==MC_AUDIO_SET) {
        static const char *const names[]={",m=",",b=",",n=",",e="};
        if(!Literal(&p,",v=1,base=") || !Number(&p,&r->base)) return 0;
        for(i=0;i<4U;i++) if(!Literal(&p,names[i]) || !Number(&p,&r->values[i]) || r->values[i]>100U) return 0;
        return !*p;
    }
    if(r->type==MC_AUTH) return Literal(&p,",password=") && Number(&p,&r->password) && !*p;
    if(r->type==MC_LOCK_CODE)
        return Literal(&p,",value=") && Number(&p,&r->code) && r->code<100000000U && !*p;
    if(r->type==MC_REPORT_CODE)
        return Literal(&p,",q=") && Number(&p,&r->base) && r->base &&
            Literal(&p,",value=") && Number(&p,&r->code) && r->code<100000000U && !*p;
    if(r->type==MC_LOCK_CONFIG)
        return Literal(&p,",base_rev=") && Number(&p,&r->base) &&
            Literal(&p,",mode=") && Number(&p,&r->mode) &&
            Literal(&p,",minutes=") && Number(&p,&r->minutes) &&
            Literal(&p,",coins=") && Number(&p,&r->coins) && !*p;
    if(r->type==MC_SETTINGS_APPLY || r->type==MC_REPORT || r->type==MC_CLEAR ||
       r->type==MC_ACCOUNT_RESET || r->type==MC_FACTORY_RESET) {
        if(r->type==MC_SETTINGS_APPLY && !Literal(&p,",schema=8")) return 0;
        if(!Literal(&p,",base_rev=") || !Number(&p,&r->base)) return 0;
    }
    if(r->type==MC_SETTINGS_APPLY) {
        if(!Literal(&p,",values=")) return 0;
        for(i=0;i<GAME_AUTHORITY_SETTINGS_COUNT+7U;i++) {
            if(i && !Literal(&p,"|")) return 0;
            if(!Number(&p,&r->values[i])) return 0;
        }
    }
    return !*p;
}
uint8_t MachineProtocol_Settings(char *out,size_t size,const GameAuthorityState *s,uint8_t storage)
{
    uint8_t i; int n=snprintf(out,size,"SETTINGS_SNAPSHOT:schema=8,rev=%lu,storage=%u,values=",(unsigned long)s->settings_revision,storage);
    if(n<=0 || (size_t)n>=size) return 0;
    for(i=0;i<GAME_AUTHORITY_SETTINGS_COUNT;i++) {
        int k=snprintf(out+n,size-(size_t)n,"%s%lu",i?"|":"",(unsigned long)(i==31?0:GameSettings_Get(&s->settings,i)));
        if(k<=0 || (size_t)k>=size-(size_t)n) return 0; n+=k;
    }
    { const uint32_t reward[]={s->link.seconds?s->link.seconds:20U,0U,0U,0U,0U,0U,0U};
      for(i=0;i<7U;i++) {
          int k=snprintf(out+n,size-(size_t)n,"|%lu",(unsigned long)reward[i]);
          if(k<=0 || (size_t)k>=size-(size_t)n) return 0; n+=k;
      }
    }
    return 1;
}
uint8_t MachineProtocol_Account(char *out,size_t size,const GameAuthorityState *s)
{
    const AccountData *a=&s->account;
    int n=snprintf(out,size,"A:v=1,d=%llu|%llu|%llu|%llu|%llu|%llu|%llu|%llu|%llu|%llu|%lu|%llu|%llu|%llu|%llu|%llu|%lu|%lu|%lu|%lu",
        (unsigned long long)a->coin_in_count,(unsigned long long)a->payout_count,
        (unsigned long long)a->coin_in_value,(unsigned long long)a->payout_value,(unsigned long long)a->commitment,
        (unsigned long long)a->bet_total,(unsigned long long)a->rounds,(unsigned long long)a->jackpot_count,
        (unsigned long long)a->ticket_count,(unsigned long long)a->runtime_seconds,(unsigned long)a->report_count,
        (unsigned long long)a->report_coin_in,(unsigned long long)a->report_coin_out,
        (unsigned long long)a->report_in_value,(unsigned long long)a->report_out_value,
        (unsigned long long)s->control.pace_scaled,(unsigned long)s->control.jackpot_debt,
        (unsigned long)GameAuthority_DisplayCredit(s),(unsigned long)s->win_remaining_points,(unsigned long)s->pending_payout_coins);
    if(n<=0 || (size_t)n>=size) return 0U;
    {
        size_t used=(size_t)n;
        n=snprintf(out+used,size-used,",service_in=%llu,service_out=%llu,m=%u",
            (unsigned long long)s->service_credit_in,(unsigned long long)s->service_credit_out,(unsigned)s->account_mode);
        return n>0 && (size_t)n<size-used;
    }
}
uint8_t MachineProtocol_Profit(char *out,size_t size,const GameAuthorityState *s)
{
    int64_t total,current; int n;
    if(!AccountLedger_Profit(&s->ledger,&total,&current)) return 0U;
    n=snprintf(out,size,"G:v=2,m=%u,r=%lu,u=25200,d=%lld|%lld|%lld|%lld|%lld,k=%lu,c=%lld|%lld,p=%lld|%lld",
        (unsigned)s->account_mode,
        (unsigned long)s->account.report_count,(long long)s->ledger.reported_profit,
        (long long)current,(long long)total,(long long)s->ledger.service_in,
        (long long)s->ledger.service_out,(unsigned long)s->ledger.flags,
        (long long)(s->ledger.raw_coin_in/ACCOUNT_UNITS_PER_COIN),(long long)(s->ledger.raw_coin_out/ACCOUNT_UNITS_PER_COIN),
        (long long)(s->ledger.coin_in/ACCOUNT_UNITS_PER_COIN),(long long)(s->ledger.coin_out/ACCOUNT_UNITS_PER_COIN));
    return n>0 && (size_t)n<size;
}
