#ifndef AUDIO_GAIN_H
#define AUDIO_GAIN_H
#include <stdint.h>
static inline unsigned AudioGain_Group(unsigned id)
{
    if(id==2U || id==3U || id==5U || id==6U || id==7U || id==9U || id==11U || id==13U) return 1U;
    if(id==61U || (id>=64U && id<=73U)) return 2U;
    return 3U;
}
static inline uint16_t AudioGain_Q8(unsigned master,unsigned category)
{ return (uint16_t)((master*category*256U+5000U)/10000U); }
static inline uint16_t AudioGain_TrackQ8(unsigned master,unsigned category,unsigned track)
{
    if(track==21U || track==47U || track==52U || track==53U || track==54U || track==56U) {
        category=(category*125U+50U)/100U;
        if(category>100U) category=100U;
    }
    return AudioGain_Q8(master,category);
}
#endif
