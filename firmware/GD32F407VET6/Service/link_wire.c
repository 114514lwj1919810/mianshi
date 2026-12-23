#include "race_link.h"
#include "gd32f4xx.h"
#include "board_timer.h"
#include <string.h>
#ifdef LINK_JOKER
#define UART_LINK UART4
#define UART_LINK_IRQn UART4_IRQn
#define UART_LINK_HANDLER UART4_IRQHandler
#else
#define UART_LINK USART5
#define UART_LINK_IRQn USART5_IRQn
#define UART_LINK_HANDLER USART5_IRQHandler
#endif
static volatile uint8_t rx[256],tx[LINK_FRAME_SIZE];
static volatile uint32_t rx_time[256];
static volatile uint32_t head,tail;
static volatile uint8_t pos,busy;
void UART_LINK_HANDLER(void)
{
    uint32_t status=USART_STAT0(UART_LINK);
    if(status&(USART_STAT0_RBNE|USART_STAT0_ORERR|USART_STAT0_FERR|USART_STAT0_NERR|USART_STAT0_PERR)) {
        uint8_t b=(uint8_t)usart_data_receive(UART_LINK);
        if((status&USART_STAT0_RBNE) && head-tail<256U) {
            uint32_t index=head&255U; rx[index]=b; rx_time[index]=BoardTimer_Millis(); head++;
        }
    }
    if(usart_interrupt_flag_get(UART_LINK,USART_INT_FLAG_TBE)) {
        if(pos<LINK_FRAME_SIZE) usart_data_transmit(UART_LINK,tx[pos++]);
        else { usart_interrupt_disable(UART_LINK,USART_INT_TBE); busy=0U; }
    }
}
void LinkWire_Init(void)
{
    rcu_periph_clock_enable(RCU_GPIOC);
#ifdef LINK_JOKER
    rcu_periph_clock_enable(RCU_GPIOD); rcu_periph_clock_enable(RCU_UART4);
    gpio_af_set(GPIOC,GPIO_AF_8,GPIO_PIN_12); gpio_af_set(GPIOD,GPIO_AF_8,GPIO_PIN_2);
    gpio_mode_set(GPIOC,GPIO_MODE_AF,GPIO_PUPD_PULLUP,GPIO_PIN_12);
    gpio_output_options_set(GPIOC,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_12);
    gpio_mode_set(GPIOD,GPIO_MODE_AF,GPIO_PUPD_PULLUP,GPIO_PIN_2);
#else
    rcu_periph_clock_enable(RCU_USART5);
    gpio_af_set(GPIOC,GPIO_AF_8,GPIO_PIN_6|GPIO_PIN_7);
    gpio_mode_set(GPIOC,GPIO_MODE_AF,GPIO_PUPD_PULLUP,GPIO_PIN_6|GPIO_PIN_7);
    gpio_output_options_set(GPIOC,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_6);
#endif
    usart_deinit(UART_LINK); usart_baudrate_set(UART_LINK,9600U);
    usart_word_length_set(UART_LINK,USART_WL_8BIT); usart_stop_bit_set(UART_LINK,USART_STB_1BIT);
    usart_parity_config(UART_LINK,USART_PM_NONE);
    usart_receive_config(UART_LINK,USART_RECEIVE_ENABLE); usart_transmit_config(UART_LINK,USART_TRANSMIT_ENABLE);
    usart_enable(UART_LINK); usart_interrupt_enable(UART_LINK,USART_INT_RBNE);
    nvic_irq_enable(UART_LINK_IRQn,3U,0U);
}
uint8_t LinkWire_Send(const uint8_t *frame)
{
    if(busy || !usart_flag_get(UART_LINK,USART_FLAG_TC)) return 0U;
    memcpy((void *)tx,frame,LINK_FRAME_SIZE); pos=0U; busy=1U;
    usart_interrupt_enable(UART_LINK,USART_INT_TBE); return 1U;
}
void LinkWire_Poll(RaceLink *l,GameAuthorityState *s,uint32_t now,LinkSave save)
{
    static uint8_t buffer[LINK_FRAME_SIZE],used;
    static uint32_t last;
    if(used && now-last>100U) used=0U;
    while(tail!=head) {
        uint32_t index=tail&255U,received=rx_time[index]; uint8_t b=rx[index]; tail++;
        if(used && received-last>100U) used=0U;
        last=received;
        if(!used && b!=0xa5U) continue;
        if(used==1U && b!=0x5aU) { used=b==0xa5U?1U:0U; continue; }
        buffer[used++]=b;
        if(used==LINK_FRAME_SIZE) { used=0U; RaceLink_Receive(l,s,buffer,received,save); }
    }
}
