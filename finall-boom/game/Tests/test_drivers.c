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
        assert((wire_frame[10]&0xFEU)==0U);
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
    /* Independent hardware oracle: upper L order is column-major. */
    const unsigned bytes[9]={12,12,12,12,12,12,12,12,13};
    const unsigned bits[9]={0,3,6,1,4,7,2,5,0};
    const unsigned lower_bits[9]={3,2,1,0,4,12,13,14,15};
    uint8_t wire[SEGMENT_4094_COUNT];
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
        Segment_SendFrame(s_frame);
        assert(wire_frame[9]==expected[0] && wire_frame[10]==expected[1]);
    }
    assert(seen==0x17FU);
    for(i=0U;i<4U;++i) {
        Segment_LotteryLampShow((uint8_t)i,(uint8_t)i,(uint8_t)i,(uint8_t)i,1U);
        assert((s_frame[13]&0xFEU)==0U);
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
    /* All nine original final-pocket pins must produce the same grid number. */
    for(i=0;i<9;++i)levels[i]=0xFFFFU;
    scan();(void)Eye_TakeChannelTriggerMask();(void)Eye_TakeTransitTriggerMask();
    for(i=0;i<9;++i){
        unsigned p=(unsigned)(s_channel_pin[i].port-test_ports);
        levels[p]&=~s_channel_pin[i].pin;scan();
        assert(Eye_TakeChannelTriggerMask()==(1U<<i));
        levels[p]|=s_channel_pin[i].pin;scan();
        Segment_EyeLedClearAll();Segment_EyeLedSetChannelMask((uint16_t)(1U<<i));
        assert(((unsigned)s_eye_led_frame[0]|((unsigned)s_eye_led_frame[1]<<8))==(1U<<lower_bits[i]));
    }
    Segment_ClearAll();Segment_SetLeftNumber(123);Segment_SetMiddleNumber(456);Segment_SetRightNumber(789);
    Segment_BuildWireFrame(s_frame,wire);
    /* QP0..6=D,E,F,G,C,A,B, not the conventional A..G order. */
    assert(wire[0]==0x50 && wire[1]==0x6B && wire[2]==0x79);
    assert(wire[3]==0x5C && wire[4]==0x3D && wire[5]==0x3F);
    assert(wire[6]==0x70 && wire[7]==0x7F && wire[8]==0x7D);
    Segment_GridShowMask(511);Segment_BuildWireFrame(s_frame,wire);
    assert(wire[9]==255 && wire[10]==1);
    Segment_SetLeftNumber(1234);now=0;Segment_BuildWireFrame(s_frame,wire);
    assert(wire[0]==0x50 && wire[1]==0x6B && wire[2]==0x79);
    now=SEGMENT_OVERFLOW_WINDOW_MS;Segment_BuildWireFrame(s_frame,wire);
    assert(wire[0]==0x6B && wire[1]==0x79 && wire[2]==0x5C);
    Segment_SetLeftPNumber(23);Segment_BuildWireFrame(s_frame,wire);
    assert(wire[0]==Segment_EncodeNumeric(SEGMENT_CODE_P) && wire[1]==0x6B && wire[2]==0x79);
    {
        const uint8_t digits[8]={1,2,3,4,5,6,7,8};
        Segment_SetMiddleRightDigits(digits,-1);now=0;Segment_BuildWireFrame(s_frame,wire);
        assert(wire[3]==0x50 && wire[5]==0x79 && wire[6]==0x3D && wire[8]==0x70);
        now=SEGMENT_OVERFLOW_WINDOW_MS;Segment_BuildWireFrame(s_frame,wire);
        assert(wire[3]==0x6B && wire[5]==0x5C && wire[6]==0x3F && wire[8]==0x7F);
    }
    Segment_ClearAll();Segment_BuildWireFrame(s_frame,wire);
    for(i=0;i<SEGMENT_4094_COUNT;++i)assert(wire[i]==0);
    puts("PASS: 512 grid/reward/wire states, IN18..26 order, lower lamps, 9-digit segment mapping, overflow/auth windows");
    return 0;
}
