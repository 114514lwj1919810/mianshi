#ifndef ACCOUNT_LEDGER_H
#define ACCOUNT_LEDGER_H

#include <stdint.h>
#include <limits.h>

#define ACCOUNT_HISTORY_INCOMPLETE 1U
#define ACCOUNT_REPORT_PENDING 4U
#define ACCOUNT_UNITS_PER_COIN 25200LL
#define ACCOUNT_CENTS_SCALE 252LL

typedef struct {
    int64_t service_in,service_out;
    int64_t coin_in,coin_out;
    int64_t reported_profit;
    int64_t raw_coin_in,raw_coin_out;
    uint32_t flags;
    uint32_t reported_lock;
} AccountLedger;

/* The four flow amounts are this period; raw sensors and reported profit are cumulative.
 * All monetary values use 25200 units per physical coin. */
static inline uint8_t AccountLedger_Add(int64_t *value,int64_t amount)
{
    if(amount<0 || *value<0 || *value>INT64_MAX-amount) return 0U;
    *value+=amount; return 1U;
}

static inline uint8_t AccountLedger_Sum(int64_t a,int64_t b,int64_t *out)
{
    if((b>0 && a>INT64_MAX-b) || (b<0 && a<INT64_MIN-b)) return 0U;
    *out=a+b; return 1U;
}

static inline uint8_t AccountLedger_Profit(const AccountLedger *a,int64_t *total,int64_t *current)
{
    if(!AccountLedger_Sum(a->service_in-a->service_out,a->coin_in-a->coin_out,current)) return 0U;
    return AccountLedger_Sum(a->reported_profit,*current,total);
}

static inline uint8_t AccountLedger_Report(AccountLedger *a)
{
    int64_t total,current;
    if(!AccountLedger_Profit(a,&total,&current)) return 0U;
    a->reported_profit=total;
    a->service_in=0; a->service_out=0; a->coin_in=0; a->coin_out=0;
    return 1U;
}

static inline uint8_t AccountLedger_Sensors(AccountLedger *a,uint32_t in,uint32_t out)
{
    AccountLedger next=*a;
    if(!AccountLedger_Add(&next.coin_in,(int64_t)in*ACCOUNT_UNITS_PER_COIN) ||
       !AccountLedger_Add(&next.coin_out,(int64_t)out*ACCOUNT_UNITS_PER_COIN) ||
       !AccountLedger_Add(&next.raw_coin_in,(int64_t)in*ACCOUNT_UNITS_PER_COIN) ||
       !AccountLedger_Add(&next.raw_coin_out,(int64_t)out*ACCOUNT_UNITS_PER_COIN)) return 0U;
    *a=next; return 1U;
}

#endif
