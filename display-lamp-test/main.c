/* GD32F407: upper H18/H19/H20 -> nine-digit board -> two-chip lamp board. */
#include "gd32f4xx.h"
#include <stdio.h>
#include <string.h>
#define DIGITS 9
#define CHIPS (DIGITS+2)
static volatile uint32_t ms;
static uint8_t frame[CHIPS],mode,step,reverse_chain,standard_segments;
static const uint8_t cell_bit[9]={0,3,6,1,4,7,2,5,8};
static const uint8_t codes[10]={0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
/* Nine-digit schematic QP0..QP6 = D,E,F,G,C,A,B. */
static const uint8_t segment_bit[7]={5,6,4,0,1,2,3};
void SysTick_Handler(void){++ms;}
static void SafePort(uint32_t port,uint32_t pins)
{
    gpio_bit_reset(port,pins);gpio_mode_set(port,GPIO_MODE_OUTPUT,GPIO_PUPD_NONE,pins);
    gpio_output_options_set(port,GPIO_OTYPE_PP,GPIO_OSPEED_2MHZ,pins);
}
static void SafeOutputs(void)
{
    rcu_periph_clock_enable(RCU_GPIOB);rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOD);rcu_periph_clock_enable(RCU_GPIOE);rcu_periph_clock_enable(RCU_GPIOG);
    SafePort(GPIOB,0xF000U);SafePort(GPIOC,GPIO_PIN_6);SafePort(GPIOD,0xFF00U);
    SafePort(GPIOE,0xFC00U);SafePort(GPIOG,0x3DFCU);
}
static void Delay(void)
{
    uint32_t start=DWT->CYCCNT;
    while((uint32_t)(DWT->CYCCNT-start)<SystemCoreClock/100000U){}
}
/* H ports invert the MCU logic. Use actual H outputs, not bare MCU pins. */
static void Line(uint32_t port,uint32_t pin,uint8_t high)
{
    if(high)gpio_bit_reset(port,pin);else gpio_bit_set(port,pin);
}
static void Flush(void)
{
    int i,b;uint8_t value;
    Line(GPIOG,GPIO_PIN_7,0);Line(GPIOG,GPIO_PIN_8,0);Delay();
    for(i=CHIPS-1;i>=0;--i){
        value=frame[i];
        for(b=7;b>=0;--b){
            Line(GPIOC,GPIO_PIN_6,(uint8_t)((value>>b)&1U));Delay();
            Line(GPIOG,GPIO_PIN_7,1);Delay();Line(GPIOG,GPIO_PIN_7,0);Delay();
        }
    }
    Line(GPIOG,GPIO_PIN_8,1);Delay();Line(GPIOG,GPIO_PIN_8,0);
}
static void Clear(void){memset(frame,0,sizeof(frame));}
static void Digit(uint8_t n,uint8_t segments)
{
    uint8_t i,value=0;
    if(standard_segments)value=segments;
    else for(i=0;i<7;++i)if(segments&(1U<<i))value|=(uint8_t)(1U<<segment_bit[i]);
    frame[(reverse_chain?2:0)+n]=value;
}
static void Lamps(uint16_t mask)
{
    uint8_t base=reverse_chain?0:DIGITS;
    frame[base]=(uint8_t)mask;frame[base+1]=(uint8_t)(mask>>8);
}
static void Send(const char *s)
{
    while(*s){while(!usart_flag_get(USART0,USART_FLAG_TBE))fwdgt_counter_reload();
        usart_data_transmit(USART0,(uint8_t)*s++);}
}
static void Help(void)
{
    Send("DISPLAY+LAMP TEST: 9+2=11 CD4094 | H18=C H19=L H20=DI\r\n"
         "UART0 115200 8N1. Single lowercase character, no Enter needed.\r\n"
         "a=auto d=digits 0..9 p=digit position s=segment walk l=lamp walk\r\n"
         "1..9=one lamp+digit index f=all 8+lamps 0=off w=raw88 bit walk\r\n"
         "r=toggle chain order m=toggle segment mapping ?=help\r\n"
         "Default: MCU -> numeric9 -> lamp2; segments D E F G C A B.\r\n");
}
static void Tick(void)
{
    uint8_t i,k;char text[100];uint16_t mask=0;
    Clear();
    if(mode==1){
        k=step%30U;
        if(k<10){for(i=0;i<DIGITS;++i)Digit(i,codes[k]);}
        else if(k<19){Digit(k-10,codes[(k-10)%9+1]);}
        else if(k<28){mask=(uint16_t)(1U<<cell_bit[k-19]);Digit(k-19,codes[k-18]);}
        else if(k==28){mask=0x1FF;for(i=0;i<DIGITS;++i)Digit(i,codes[8]);}
        step=(step+1U)%30U;
    }else if(mode==2){for(i=0;i<DIGITS;++i)Digit(i,codes[step%10]);step=(step+1U)%10U;}
    else if(mode==3){Digit(step,codes[step%9+1]);step=(step+1U)%DIGITS;}
    else if(mode==4){for(i=0;i<DIGITS;++i)Digit(i,(uint8_t)(1U<<step));step=(step+1U)%7U;}
    else if(mode==5){mask=(uint16_t)(1U<<cell_bit[step]);Digit(step,codes[step+1]);step=(step+1U)%9U;}
    else if(mode==6){frame[step/8]=(uint8_t)(1U<<(step%8));step=(step+1U)%(CHIPS*8);}
    if(mode!=6)Lamps(mask);
    Flush();sprintf(text,"TEST mode=%u next=%u chain=%s map=%s\r\n",(unsigned)mode,(unsigned)step,
        reverse_chain?"lamp->numeric":"numeric->lamp",standard_segments?"ABCDEF G":"DEFGCAB");Send(text);
}
int main(void)
{
    uint32_t last;uint8_t c,i;
    SafeOutputs();SystemCoreClockUpdate();SysTick_Config(SystemCoreClock/1000U);
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;DWT->CYCCNT=0;DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    rcu_periph_clock_enable(RCU_GPIOA);rcu_periph_clock_enable(RCU_USART0);
    gpio_af_set(GPIOA,GPIO_AF_7,GPIO_PIN_9|GPIO_PIN_10);
    gpio_mode_set(GPIOA,GPIO_MODE_AF,GPIO_PUPD_PULLUP,GPIO_PIN_9|GPIO_PIN_10);
    gpio_output_options_set(GPIOA,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_9|GPIO_PIN_10);
    usart_deinit(USART0);usart_baudrate_set(USART0,115200);
    usart_word_length_set(USART0,USART_WL_8BIT);usart_stop_bit_set(USART0,USART_STB_1BIT);
    usart_parity_config(USART0,USART_PM_NONE);usart_receive_config(USART0,USART_RECEIVE_ENABLE);
    usart_transmit_config(USART0,USART_TRANSMIT_ENABLE);usart_enable(USART0);
    Clear();Flush();Help();mode=1;last=ms;
    for(;;){
        fwdgt_counter_reload();
        if(usart_flag_get(USART0,USART_FLAG_RBNE)){
            c=(uint8_t)usart_data_receive(USART0);
            if(c=='?')Help();
            else if(c=='r'||c=='m'){
                Clear();Flush();if(c=='r')reverse_chain^=1U;else standard_segments^=1U;
                step=0;mode=1;Tick();last=ms;
            }else if(c=='0'||c=='f'||(c>='1'&&c<='9')){
                mode=0;Clear();
                if(c=='f'){Lamps(0x1FF);for(i=0;i<DIGITS;++i)Digit(i,codes[8]);}
                else if(c!='0'){Lamps((uint16_t)(1U<<cell_bit[c-'1']));Digit(c-'1',codes[c-'0']);}
                Flush();Send("MANUAL\r\n");
            }else{
                i=c=='a'?1:c=='d'?2:c=='p'?3:c=='s'?4:c=='l'?5:c=='w'?6:0;
                if(i){mode=i;step=0;Tick();last=ms;}
            }
        }
        if(mode&&(uint32_t)(ms-last)>=1000U){last=ms;Tick();}
    }
}
