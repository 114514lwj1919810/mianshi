/* Independent two-CD4094 lamp test, GD32F407ZG. No game or EEPROM. */
#include "gd32f4xx.h"
#include <stdio.h>
static volatile uint32_t ms;
static uint8_t bank=0,automatic=1,step;
static uint32_t clk=GPIO_PIN_7,latch=GPIO_PIN_8,data=GPIO_PIN_6, data_port=GPIOC;
static const uint8_t cell_bit[9]={0,3,6,1,4,7,2,5,8};
void SysTick_Handler(void){++ms;}
static void SafePort(uint32_t port,uint32_t pins)
{
    gpio_bit_reset(port,pins);gpio_mode_set(port,GPIO_MODE_OUTPUT,GPIO_PUPD_NONE,pins);
    gpio_output_options_set(port,GPIO_OTYPE_PP,GPIO_OSPEED_2MHZ,pins);
}
static void SafeOutputs(void)
{
    rcu_periph_clock_enable(RCU_GPIOB);rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOD);rcu_periph_clock_enable(RCU_GPIOE);
    rcu_periph_clock_enable(RCU_GPIOG);
    SafePort(GPIOB,0xF000U);SafePort(GPIOC,GPIO_PIN_6);SafePort(GPIOD,0xFF00U);
    SafePort(GPIOE,0xFC00U);SafePort(GPIOG,0x3DFCU);
}
static void BitDelay(void)
{
    uint32_t start=DWT->CYCCNT;
    while((uint32_t)(DWT->CYCCNT-start)<SystemCoreClock/100000U){}
}
/* H outputs invert the MCU signal. Never wire these pins straight to a
 * 12V pulled-up lamp connector; use the board's H open-collector outputs. */
static void Line(uint32_t port,uint32_t pin,uint8_t high)
{
    if(high)gpio_bit_reset(port,pin);else gpio_bit_set(port,pin);
}
static void Frame(uint16_t bits)
{
    int i;
    Line(GPIOG,clk,0);Line(GPIOG,latch,0);BitDelay();
    /* Far chip U3 first, near chip U2 last. U2 QP0=L1. */
    for(i=15;i>=0;--i){
        Line(data_port,data,(uint8_t)((bits>>i)&1U));BitDelay();
        Line(GPIOG,clk,1);BitDelay();Line(GPIOG,clk,0);BitDelay();
    }
    Line(GPIOG,latch,1);BitDelay();Line(GPIOG,latch,0);
}
static void Send(const char *s)
{
    while(*s){while(!usart_flag_get(USART0,USART_FLAG_TBE))fwdgt_counter_reload();
        usart_data_transmit(USART0,(uint8_t)*s++);}
}
static void SelectBank(uint8_t eye)
{
    Frame(0);bank=eye;
    if(eye){clk=GPIO_PIN_4;latch=GPIO_PIN_5;data=GPIO_PIN_6;data_port=GPIOG;}
    else{clk=GPIO_PIN_7;latch=GPIO_PIN_8;data=GPIO_PIN_6;data_port=GPIOC;}
    Line(GPIOG,clk,0);Line(GPIOG,latch,0);Line(data_port,data,0);Frame(0);
    Send(eye?"BANK E: C=H15 L=H16 DI=H17\r\n":"BANK U: C=H18 L=H19 DI=H20 (default)\r\n");
}
static void Help(void)
{
    Send("3x3 LAMP TEST | UART0 PA9/PA10 115200 8N1\r\n"
         "u=old upper port, e=old eye-lamp port; a=auto; 0=off; 1..9=cell; f=all; w=raw16 walk; ?=help\r\n"
         "Cell order: 123/456/789. Schematic L order: 147/258/369.\r\n");
}
int main(void)
{
    uint32_t last=0;uint16_t mask=0;char text[96];uint8_t c,raw=0;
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
    Help();SelectBank(0);last=ms;
    for(;;){
        fwdgt_counter_reload();
        if(usart_flag_get(USART0,USART_FLAG_RBNE)){
            c=(uint8_t)usart_data_receive(USART0);
            if(c=='u'||c=='e'){SelectBank(c=='e');mask=0;step=0;last=ms;}
            else if(c=='a'||c=='w'){automatic=1;raw=c=='w';step=0;last=ms;}
            else if(c=='0'){automatic=0;mask=0;Frame(mask);Send("OFF\r\n");}
            else if(c>='1'&&c<='9'){
                automatic=0;mask=(uint16_t)(1U<<cell_bit[c-'1']);Frame(mask);
                sprintf(text,"CELL %u raw=0x%04X\r\n",(unsigned)(c-'0'),(unsigned)mask);Send(text);
            }else if(c=='f'){automatic=0;mask=0x1FF;Frame(mask);Send("ALL 9 ON\r\n");}
            else if(c=='?')Help();
        }
        if(automatic && (uint32_t)(ms-last)>=1000U){
            last=ms;
            if(raw){mask=(uint16_t)(1U<<step);sprintf(text,"RAW BIT %u mask=0x%04X\r\n",(unsigned)step,(unsigned)mask);step=(step+1U)%16U;}
            else{
                mask=step<9?(uint16_t)(1U<<cell_bit[step]):step==9?0x1FFU:0;
                sprintf(text,"AUTO cell=%u raw=0x%04X bank=%c\r\n",(unsigned)(step<9?step+1:step==9?99:0),(unsigned)mask,bank?'E':'U');
                step=(step+1U)%11U;
            }
            Frame(mask);Send(text);
        }
    }
}
