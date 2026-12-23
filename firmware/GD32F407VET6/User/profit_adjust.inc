/* Only ordinary non-lion weights move. The transfer preserves their mass,
 * the lion weight, combination probability, and a per-result point bound. */
void WinnerControl_Adjust(const GameSettings *settings,const uint32_t bets[6],
    uint64_t historical_bets,uint64_t historical_awards,uint32_t combo_ppm,uint32_t w[6])
{
    uint64_t total=0U; int64_t net[6]={0},largest=0,cap,desired[6]={0};
    int64_t mass=0,delta,group_total[2]={0},cumulative[2]={0},assigned[2]={0},transfer;
    double error,intensity;
    uint8_t i;
    if(!settings || !settings->return_band_bp || !historical_bets || combo_ppm>=1000000U) return;
    for(i=0;i<6;i++) total+=bets[i];
    if(!total) return;
    error=(double)historical_awards/(double)historical_bets-(double)settings->target_rtp_bp/10000.0;
    if(error<0.0) intensity=-error; else intensity=error;
    if(intensity<=0.0025) return; /* Quarter-point dead band; full force at 1.25 points. */
    intensity=(intensity-0.0025)/0.01; if(intensity>1.0) intensity=1.0;
    for(i=0;i<6;i++) mass+=w[i];
    cap=(int64_t)((double)settings->return_band_bp*100.0*intensity*(double)mass/(1000000U-combo_ppm));
    if(cap<=0) return;
    for(i=1;i<6;i++) {
        net[i]=(int64_t)((uint64_t)bets[i]*settings->base_odds[i])-(int64_t)total;
        delta=net[i]<0?-net[i]:net[i]; if(delta>largest) largest=delta;
    }
    if(!largest) return;
    for(i=1;i<6;i++) {
        delta=(error>0.0?-net[i]:net[i])*cap*12/(largest*5);
        /* Retain at least 70% of the base probability when lowering a weight. */
        int64_t max_decrease=w[i]*3U/10U;
        if(max_decrease>cap) max_decrease=cap;
        if(delta<-max_decrease) delta=-max_decrease;
        if(delta>cap) delta=cap;
        desired[i]=delta;
        group_total[delta<0]+=delta<0?-delta:delta;
    }
    transfer=group_total[0]<group_total[1]?group_total[0]:group_total[1];
    if(!transfer) return;
    /* Scale each side proportionally. Cumulative rounding conserves every ticket. */
    for(i=1;i<6;i++) {
        int64_t next;
        uint8_t lowering=desired[i]<0;
        if(!desired[i]) continue;
        cumulative[lowering]+=lowering?-desired[i]:desired[i];
        next=cumulative[lowering]*transfer/group_total[lowering];
        delta=next-assigned[lowering];
        assigned[lowering]=next;
        w[i]=(uint32_t)((int64_t)w[i]+(lowering?-delta:delta));
    }
}

