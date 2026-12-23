#ifndef REPORT_CODE_H
#define REPORT_CODE_H
#include <stdint.h>

typedef struct {
    uint32_t minutes,number,count,check;
    int64_t total_cents,current_cents;
} MachineReportChallenge;

static inline uint32_t MachineReport_Calculate(const MachineReportChallenge *p)
{
    int64_t total,current;
    uint64_t result;
    if(!p || !p->number || p->number>=100000000U || p->check>=100000000U) return UINT32_MAX;
    total=p->total_cents%100000000LL; if(total<0) total+=100000000LL;
    current=p->current_cents%100000000LL; if(current<0) current+=100000000LL;
    result=37ULL*p->minutes+17ULL*p->number+29ULL*(uint64_t)total+
        13ULL*(uint64_t)current+97ULL*p->count+7ULL*p->check+31415926ULL;
    return (uint32_t)(result%100000000ULL);
}
#endif
