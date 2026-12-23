#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "score.h"
#include "../BSP/Src/eye.c"
#include "../BSP/Src/segment.c"

GPIO_TypeDef test_ports[9];
static uint16_t levels[9];
static unsigned now;
static unsigned wire_bits, wire_frames, wire_data;
static uint8_t wire_frame[SEGMENT_4094_COUNT];
void HAL_GPIO_Init(GPIO_TypeDef *p, const GPIO_InitTypeDef *g) { (void)p; (void)g; }
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *p, uint16_t bit) { return (levels[p-test_ports] & bit) ? GPIO_PIN_SET : GPIO_PIN_RESET; }
void HAL_GPIO_WritePin(GPIO_TypeDef *p, uint16_t bit, GPIO_PinState state)
{
    /* Board drivers invert the MCU level before the 4094 inputs. */
    if(p==SEGMENT_DATA_PORT && bit==SEGMENT_DATA_PIN) wire_data=state==GPIO_PIN_RESET;
    if(p==SEGMENT_CLK_PORT && bit==SEGMENT_CLK_PIN && state==GPIO_PIN_RESET) {
        unsigned index=SEGMENT_4094_COUNT-1U-wire_bits/8U;
        assert(wire_bits<SEGMENT_4094_COUNT*8U);
        wire_frame[index]=(uint8_t)((wire_frame[index]<<1U)|wire_data);
        ++wire_bits;
    }
    if(p==SEGMENT_LATCH_PORT && bit==SEGMENT_LATCH_PIN && state==GPIO_PIN_RESET) {
        assert(wire_bits==SEGMENT_4094_COUNT*8U);
        assert((wire_frame[12]&0x81U)==0U && (wire_frame[13]&0x1FU)==0U);
        wire_bits=0U; ++wire_frames;
    }
}
uint32_t Gtim_NowMs(void) { return now; }
uint8_t Gtim_Take20msFlag(void) { return 0U; }
void delay_us(uint32_t us) { (void)us; }
void delay_ms(uint16_t ms) { now += ms; }
static void scan(void) { unsigned n; for (n=0U;n<5U;++n) Eye_ScanChannels2ms(); }
static unsigned oracle_lines(unsigned mask)
{
    unsigned r,c,n=0U;
    for (r=0U;r<3U;++r) {
        unsigned all=1U;
        for(c=0U;c<3U;++c) all &= (mask>>(r*3U+c))&1U;
        n+=all;
    }
    for(c=0U;c<3U;++c) {
        unsigned all=1U;
        for(r=0U;r<3U;++r) all &= (mask>>(r*3U+c))&1U;
        n+=all;
    }
    n+=((mask&1U)!=0U)&&((mask&16U)!=0U)&&((mask&256U)!=0U);
    n+=((mask&4U)!=0U)&&((mask&16U)!=0U)&&((mask&64U)!=0U);
    return n;
}
int main(void)
{
    unsigned mask,i,n,seen=0U;
    const unsigned awards[]={0,5,10,15,35,70,100};
    /* Expected physical frame from the original board wiring. */
    const unsigned bytes[9]={12,12,13,12,12,13,12,12,13};
    const unsigned bits[9]={4,3,7,5,2,6,6,1,5};
    Segment_Init55AATest();
    assert(wire_frames==3U);
    for(mask=0U;mask<512U;++mask) {
        unsigned expected[2]={0U,0U};
        n=oracle_lines(mask); seen|=1U<<n;
        assert(Score_CountLines((uint16_t)mask)==n);
        assert(n!=7U);
        assert(Score_CalcLineScore((uint16_t)mask)==(n<=6U?awards[n]:0U));
        assert(Score_GetJackpotTier((uint16_t)mask)==(mask==511U?7U:0U));
        Segment_GridShowMask((uint16_t)mask);
        for(i=0U;i<9U;++i) if(mask&(1U<<i)) expected[bytes[i]-12U]|=1U<<bits[i];
        assert(s_frame[12]==expected[0] && s_frame[13]==expected[1]);
        assert((s_frame[12]&0x81U)==0U && (s_frame[13]&0x1FU)==0U);
    }
    assert(seen==0x17FU);
    for(i=0U;i<4U;++i) {
        Segment_LotteryLampShow((uint8_t)i,(uint8_t)i,(uint8_t)i,(uint8_t)i,1U);
        assert((s_frame[12]&0x81U)==0U && (s_frame[13]&0x1FU)==0U);
    }
    for(i=0U;i<9U;++i) levels[i]=0xFFFFU;
    Eye_Init();
    levels[5]&=~GPIO_PIN_7; scan();
    assert(Eye_TakeTransitTriggerMask()==1U && Eye_TakeChannelTriggerMask()==0U);
    scan(); assert(Eye_TakeTransitTriggerMask()==0U); /* held low is one event */
    levels[5]&=~GPIO_PIN_6; scan();
    assert(Eye_TakeTransitTriggerMask()==2U && Eye_TakeChannelTriggerMask()==0U);
    levels[5]&=~GPIO_PIN_4; scan();
    assert(Eye_TakeChannelTriggerMask()==1U && Eye_TakeTransitTriggerMask()==0U);
    levels[5]|=GPIO_PIN_7; scan(); levels[5]&=~GPIO_PIN_7; scan();
    assert(Eye_TakeTransitTriggerMask()==1U);
    levels[5]|=GPIO_PIN_7; scan();
    levels[5]&=~GPIO_PIN_7; Eye_ScanChannels2ms(); /* short pulse rejected */
    levels[5]|=GPIO_PIN_7; scan();
    assert(Eye_TakeTransitTriggerMask()==0U);
    Segment_LotteryLampShow(3U,3U,3U,0U,1U);
    assert(s_frame[12]==0U && s_frame[13]==0U);
    puts("PASS: all 512 line/reward/display states and real transit-input filtering");
    return 0;
}
