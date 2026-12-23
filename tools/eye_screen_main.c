/* Independent IN15/PF7 + IN16/PF6 -> TJC 15-picture random animation test.
 * No game, rewards, motors, EEPROM or text debug on the screen UART. */
#include "gd32f4xx.h"
#include "scroll_motion.h"
#include <stdio.h>
#define TJC_UART USART0
static volatile uint32_t ticks;
static volatile uint8_t triggerBits;
static uint8_t candidate[2],stable[2],age[2];
volatile uint32_t EyeScreen_Triggers[2],EyeScreen_BusyIgnored,EyeScreen_NotReadyIgnored;
volatile uint32_t EyeScreen_Result,EyeScreen_Completed,EyeScreen_LinkTimeouts;
static uint32_t randomState=0x379A12B7U;
static int g_tjc_uart_handle;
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
void SysTick_Handler(void)
{
    uint8_t i,v;
    ++ticks;
    for(i=0;i<2;++i){
        v=(uint8_t)(gpio_input_bit_get(GPIOF,i?GPIO_PIN_6:GPIO_PIN_7)==RESET);
        if(v!=candidate[i]){candidate[i]=v;age[i]=0;}
        else if(age[i]<5)++age[i];
        if(age[i]>=5&&stable[i]!=candidate[i]){
            stable[i]=candidate[i];
            if(stable[i]){triggerBits|=(uint8_t)(1U<<i);++EyeScreen_Triggers[i];}
        }
    }
}
static uint32_t HAL_GetTick(void){return ticks;}
static void AppWatchdog_Feed(void){fwdgt_counter_reload();}
static int HAL_UART_Transmit(int *handle,uint8_t *bytes,uint16_t length,uint32_t timeout)
{
    uint32_t start=ticks;uint16_t i;(void)handle;
    for(i=0;i<length;++i){
        while(!usart_flag_get(USART0,USART_FLAG_TBE)){
            fwdgt_counter_reload();if((uint32_t)(ticks-start)>timeout)return 1;
        }
        usart_data_transmit(USART0,bytes[i]);
    }
    return 0;
}
static void tjc_usart_send_command(const char *text)
{
    uint8_t end[3]={255,255,255};uint16_t length=0;
    while(text[length])++length;
    (void)HAL_UART_Transmit(&g_tjc_uart_handle,(uint8_t *)text,length,100);
    (void)HAL_UART_Transmit(&g_tjc_uart_handle,end,3,100);
}
#include "screen_renderer.inc"
static void HardwareInit(void)
{
    uint8_t i;
    SafeOutputs();SystemCoreClockUpdate();
    rcu_periph_clock_enable(RCU_GPIOA);rcu_periph_clock_enable(RCU_GPIOF);rcu_periph_clock_enable(RCU_USART0);
    gpio_mode_set(GPIOF,GPIO_MODE_INPUT,GPIO_PUPD_PULLUP,GPIO_PIN_6|GPIO_PIN_7);
    for(i=0;i<2;++i)candidate[i]=stable[i]=(uint8_t)(gpio_input_bit_get(GPIOF,i?GPIO_PIN_6:GPIO_PIN_7)==RESET);
    gpio_af_set(GPIOA,GPIO_AF_7,GPIO_PIN_9|GPIO_PIN_10);
    gpio_mode_set(GPIOA,GPIO_MODE_AF,GPIO_PUPD_PULLUP,GPIO_PIN_9|GPIO_PIN_10);
    gpio_output_options_set(GPIOA,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_9|GPIO_PIN_10);
    usart_deinit(USART0);usart_baudrate_set(USART0,512000);
    usart_word_length_set(USART0,USART_WL_8BIT);usart_stop_bit_set(USART0,USART_STB_1BIT);
    usart_parity_config(USART0,USART_PM_NONE);usart_receive_config(USART0,USART_RECEIVE_ENABLE);
    usart_transmit_config(USART0,USART_TRANSMIT_ENABLE);usart_enable(USART0);
    nvic_irq_enable(USART0_IRQn,1,0);usart_interrupt_enable(USART0,USART_INT_RBNE);
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;DWT->CYCCNT=0;DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    SysTick_Config(SystemCoreClock/1000U);
}
static uint8_t RandomCard(void)
{
    randomState^=DWT->CYCCNT^(ticks*0x9E3779B9U);
    if(!randomState)randomState=1;
    randomState^=randomState<<13;randomState^=randomState>>17;randomState^=randomState<<5;
    return (uint8_t)(randomState%SCROLL_CARD_COUNT);
}
int main(void)
{
    uint32_t now;uint8_t events,target;uint8_t waitingResult=0,wasRunning=0;
    HardwareInit();bootAt=ticks;
    for(;;){
        AppWatchdog_Feed();Receive();now=ticks;
        if(!initialized&&(uint32_t)(now-bootAt)>=1500U)InitializeScreen();
        __disable_irq();events=triggerBits;triggerBits=0;__enable_irq();
        if(events){
            if(running||waitingResult){++EyeScreen_BusyIgnored;}
            else if(!ready||awaitingAck||readingPictures){++EyeScreen_NotReadyIgnored;}
            else{
                target=RandomCard();EyeScreen_Result=target+1U;
                Scroll_Start(&motion,motion.cards[0],randomState);running=1;waitingResult=1;
                nextFrameAt=now+FRAME_INTERVAL_MS;
            }
        }
        /* Start decelerating after two seconds of animation simulation.
         * It then takes about two more seconds to stop on the chosen card. */
        if(running&&waitingResult&&!motion.stopping&&motion.time>=2.0f){
            Scroll_Choose(&motion,(uint8_t)(EyeScreen_Result-1U));waitingResult=0;
        }
        if(readingPictures){
            if((uint32_t)(now-sentAt)>=500U)RequestPicture();
        }else if(awaitingAck){
            if((uint32_t)(now-frameStartedAt)>=5000U){
                ++EyeScreen_LinkTimeouts;running=waitingResult=ready=awaitingAck=initialized=0;
                hasRendered=0;rxCount=0;rxTail=rxHead;bootAt=now;
            }else if((uint32_t)(now-sentAt)>=FRAME_ACK_RETRY_MS){
                ++ScreenTest_AckRetries;rxCount=0;SendAckRequest();
            }
        }else if(running&&(int32_t)(now-nextFrameAt)>=0){
            nextFrameAt+=FRAME_INTERVAL_MS;
            if((int32_t)(now-nextFrameAt)>=0)nextFrameAt=now+FRAME_INTERVAL_MS;
            Scroll_Step(&motion,FRAME_INTERVAL_MS/1000.0f);Render();
        }
        if(wasRunning&&!running&&motion.finished)++EyeScreen_Completed;
        wasRunning=running;
    }
}
