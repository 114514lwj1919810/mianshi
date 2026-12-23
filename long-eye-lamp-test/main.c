/* Independent nine-eye + two-CD4094 long lamp board diagnostic. */
#include "gd32f4xx.h"
#include <stdio.h>
static volatile uint32_t ms;
static uint8_t bank=0,automatic=1,step;
static uint32_t clk=GPIO_PIN_7,latch=GPIO_PIN_8,data=GPIO_PIN_6, data_port=GPIOC;
/* U2 QP0..4 = L4,L3,L2,L1,L5; U3 QP4..7 = L6..L9. */
static const uint8_t cell_bit[9]={3,2,1,0,4,12,13,14,15};
static const uint32_t input_port[9]={GPIOE,GPIOG,GPIOG,GPIOF,GPIOF,GPIOF,GPIOF,GPIOF,GPIOB};
static const uint32_t input_pin[9]={GPIO_PIN_7,GPIO_PIN_1,GPIO_PIN_0,GPIO_PIN_15,GPIO_PIN_14,GPIO_PIN_13,GPIO_PIN_12,GPIO_PIN_11,GPIO_PIN_2};
static uint8_t candidate[9],stable[9],active_low=1,follow;
static uint32_t changed[9],count[9];
static uint16_t held;
#define ALL_LAMPS 0xF01FU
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
    /* Far chip U3 first, near chip U2 last. */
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
    Send("LONG EYE LAMP TEST | IN1..9 | UART0 115200 8N1\r\n"
         "Default H15=C H16=L H17=DI. Boot: walk1..9 then sensor latch.\r\n"
         "a=walk once then sensor; t=sensor latch; h=sensor follow; c=clear;\r\n"
         "0=off; 1..9=lamp; f=all; w=raw16 walk; e=lower(default); u=upper;\r\n"
         "i=invert sensor active level (default LOW); ?=help. Debounce 5ms.\r\n");
}
static void InputInit(void)
{
    uint8_t i;
    rcu_periph_clock_enable(RCU_GPIOF);
    for(i=0;i<9;++i){
        gpio_mode_set(input_port[i],GPIO_MODE_INPUT,GPIO_PUPD_PULLUP,input_pin[i]);
        candidate[i]=stable[i]=(uint8_t)(gpio_input_bit_get(input_port[i],input_pin[i])!=RESET);
        changed[i]=ms;
    }
}
static uint16_t ScanInputs(uint8_t sensor)
{
    uint8_t i,v;uint16_t current=0;char line[100];
    for(i=0;i<9;++i){
        v=(uint8_t)(gpio_input_bit_get(input_port[i],input_pin[i])!=RESET);
        if(v!=candidate[i]){candidate[i]=v;changed[i]=ms;}
        if(candidate[i]!=stable[i]&&(uint32_t)(ms-changed[i])>=5U){
            stable[i]=candidate[i];
            if(stable[i]!=(active_low?1U:0U)){
                ++count[i];if(sensor)held|=(uint16_t)(1U<<cell_bit[i]);
                sprintf(line,"TRIGGER IN%u -> L%u COUNT=%lu\r\n",i+1U,i+1U,(unsigned long)count[i]);
            }else sprintf(line,"RELEASE IN%u\r\n",i+1U);
            Send(line);
        }
        if(stable[i]!=(active_low?1U:0U))current|=(uint16_t)(1U<<cell_bit[i]);
    }
    return current;
}
int main(void)
{
    uint32_t last=0,last_state=0;uint16_t mask=0,newmask;char text[160];uint8_t c,raw=0,i;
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
    Help();SelectBank(1);InputInit();last=ms;
    for(;;){
        fwdgt_counter_reload();
        if(usart_flag_get(USART0,USART_FLAG_RBNE)){
            c=(uint8_t)usart_data_receive(USART0);
            if(c=='u'||c=='e'){SelectBank(c=='e');mask=held=0;step=0;last=ms;}
            else if(c=='a'||c=='w'){automatic=1;raw=c=='w';held=0;step=0;last=ms;}
            else if(c=='t'||c=='h'){automatic=2;follow=c=='h';mask=held=0;Frame(0);Send("SENSOR MODE\r\n");}
            else if(c=='c'){mask=held=0;Frame(0);Send("CLEARED\r\n");}
            else if(c=='i'){active_low^=1U;mask=held=0;Frame(0);Send(active_low?"ACTIVE=LOW\r\n":"ACTIVE=HIGH\r\n");}
            else if(c=='0'){automatic=0;mask=held=0;Frame(mask);Send("OFF\r\n");}
            else if(c>='1'&&c<='9'){
                automatic=0;mask=(uint16_t)(1U<<cell_bit[c-'1']);Frame(mask);
                sprintf(text,"CELL %u raw=0x%04X\r\n",(unsigned)(c-'0'),(unsigned)mask);Send(text);
            }else if(c=='f'){automatic=0;mask=ALL_LAMPS;Frame(mask);Send("ALL 9 ON\r\n");}
            else if(c=='?')Help();
        }
        newmask=ScanInputs(automatic==2);
        if(automatic==2){newmask=follow?newmask:held;if(newmask!=mask){mask=newmask;Frame(mask);}}
        if((uint32_t)(ms-last_state)>=1000U){
            last_state=ms;Send("STATE raw IN1..9=");
            for(i=0;i<9;++i){text[0]=stable[i]?'1':'0';text[1]=0;Send(text);}
            sprintf(text," mask=0x%04X active=%s mode=%s\r\n",(unsigned)mask,active_low?"LOW":"HIGH",automatic==2?(follow?"follow":"latch"):automatic?"walk":"manual");Send(text);
        }
        if(automatic==1 && (uint32_t)(ms-last)>=1000U){
            last=ms;
            if(raw){mask=(uint16_t)(1U<<step);sprintf(text,"RAW BIT %u mask=0x%04X\r\n",(unsigned)step,(unsigned)mask);step=(step+1U)%16U;}
            else{
                mask=step<9?(uint16_t)(1U<<cell_bit[step]):0;
                sprintf(text,"AUTO lamp=%u raw=0x%04X bank=%c\r\n",(unsigned)(step<9?step+1:0),(unsigned)mask,bank?'E':'U');
                ++step;if(step>=10){automatic=2;held=0;follow=0;Send("WALK DONE -> SENSOR LATCH\r\n");}
            }
            Frame(mask);Send(text);
        }
    }
}
