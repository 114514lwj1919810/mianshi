/* Standalone GD32F407ZG IN15/PF7 + IN16/PF6 diagnostic.
 * UART0 PA9(TX)/PA10(RX), 115200 8N1. No gameplay or EEPROM writes.
 * Raw both-edge capture: LOW is the board's assumed active level.
 * Counts are electrical edges, NOT debounced ball counts. */
#include "gd32f4xx.h"
#include <stdio.h>

typedef struct { uint32_t ms; uint8_t channel, high; } Event;
static volatile uint32_t ticks, falling[2], rising[2], overflow;
static volatile Event queue[64];
static volatile uint8_t head, tail;

void SysTick_Handler(void) { ++ticks; }

static void SafePort(uint32_t port, uint32_t pins)
{
    gpio_bit_reset(port,pins);
    gpio_mode_set(port,GPIO_MODE_OUTPUT,GPIO_PUPD_NONE,pins);
    gpio_output_options_set(port,GPIO_OTYPE_PP,GPIO_OSPEED_2MHZ,pins);
}
static void SafeOutputs(void)
{
    rcu_periph_clock_enable(RCU_GPIOB); rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_GPIOD); rcu_periph_clock_enable(RCU_GPIOE);
    rcu_periph_clock_enable(RCU_GPIOG);
    /* Board H1..H20/A1..A6, plus bridge pins: inactive LOW. */
    SafePort(GPIOB,GPIO_PIN_12|GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15);
    SafePort(GPIOC,GPIO_PIN_6);
    SafePort(GPIOD,0xFF00U);
    SafePort(GPIOE,0xFC00U);
    SafePort(GPIOG,0x3DFCU);
}
static void Send(const char *s)
{
    while(*s) {
        while(RESET==usart_flag_get(USART0,USART_FLAG_TBE)) fwdgt_counter_reload();
        usart_data_transmit(USART0,(uint8_t)*s++);
    }
}
static void Capture(uint8_t channel, uint32_t pin)
{
    uint8_t next=(uint8_t)((head+1U)&63U);
    uint8_t high=(gpio_input_bit_get(GPIOF,pin)!=RESET);
    if(high) ++rising[channel]; else ++falling[channel];
    if(next==tail) {++overflow;return;}
    queue[head].ms=ticks;queue[head].channel=channel;queue[head].high=high;
    __DMB();head=next;
}
void EXTI5_9_IRQHandler(void)
{
    if(exti_interrupt_flag_get(EXTI_7)!=RESET) {
        exti_interrupt_flag_clear(EXTI_7);Capture(0,GPIO_PIN_7);
    }
    if(exti_interrupt_flag_get(EXTI_6)!=RESET) {
        exti_interrupt_flag_clear(EXTI_6);Capture(1,GPIO_PIN_6);
    }
}
int main(void)
{
    char line[180]; uint32_t last=0; Event e;
    uint32_t low0,low1,high0,high1,lost,now;
    SafeOutputs();
    SystemCoreClockUpdate();
    SysTick_Config(SystemCoreClock/1000U);
    rcu_periph_clock_enable(RCU_GPIOA);rcu_periph_clock_enable(RCU_GPIOF);
    rcu_periph_clock_enable(RCU_USART0);rcu_periph_clock_enable(RCU_SYSCFG);
    gpio_af_set(GPIOA,GPIO_AF_7,GPIO_PIN_9|GPIO_PIN_10);
    gpio_mode_set(GPIOA,GPIO_MODE_AF,GPIO_PUPD_PULLUP,GPIO_PIN_9|GPIO_PIN_10);
    gpio_output_options_set(GPIOA,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_9|GPIO_PIN_10);
    usart_deinit(USART0);usart_baudrate_set(USART0,115200U);
    usart_word_length_set(USART0,USART_WL_8BIT);usart_stop_bit_set(USART0,USART_STB_1BIT);
    usart_parity_config(USART0,USART_PM_NONE);
    usart_receive_config(USART0,USART_RECEIVE_ENABLE);
    usart_transmit_config(USART0,USART_TRANSMIT_ENABLE);usart_enable(USART0);
    gpio_mode_set(GPIOF,GPIO_MODE_INPUT,GPIO_PUPD_PULLUP,GPIO_PIN_6|GPIO_PIN_7);
    syscfg_exti_line_config(EXTI_SOURCE_GPIOF,EXTI_SOURCE_PIN7);
    syscfg_exti_line_config(EXTI_SOURCE_GPIOF,EXTI_SOURCE_PIN6);
    exti_init(EXTI_7,EXTI_INTERRUPT,EXTI_TRIG_BOTH);
    exti_init(EXTI_6,EXTI_INTERRUPT,EXTI_TRIG_BOTH);
    exti_interrupt_flag_clear(EXTI_7);exti_interrupt_flag_clear(EXTI_6);
    nvic_irq_enable(EXTI5_9_IRQn,1U,0U);
    __enable_irq();
    Send("\r\nEYE INPUT TEST | IN15=PF7 IN16=PF6 | USART0 PA9/PA10 115200 8N1\r\n");
    Send("RAW edges, no debounce. LOW=active assumption. Counters reset on reboot.\r\n");
    for(;;) {
        fwdgt_counter_reload();
        if(tail!=head) {
            e=queue[tail];__DMB();tail=(uint8_t)((tail+1U)&63U);
            sprintf(line,"EDGE t=%lu ms IN%u=%u %s\r\n",(unsigned long)e.ms,
                    (unsigned int)(15U+e.channel),(unsigned int)e.high,
                    e.high?"HIGH/released":"LOW/active");
            Send(line);
        }
        now=ticks;
        if((uint32_t)(now-last)>=1000U || last==0U) {
            last=now?now:1U;
            __disable_irq();low0=falling[0];low1=falling[1];
            high0=rising[0];high1=rising[1];lost=overflow;__enable_irq();
            sprintf(line,"STATE t=%lu IN15=%u IN16=%u FALL15=%lu FALL16=%lu RISE15=%lu RISE16=%lu LOST=%lu\r\n",
                (unsigned long)now,(unsigned int)(gpio_input_bit_get(GPIOF,GPIO_PIN_7)!=RESET),
                (unsigned int)(gpio_input_bit_get(GPIOF,GPIO_PIN_6)!=RESET),
                (unsigned long)low0,(unsigned long)low1,(unsigned long)high0,(unsigned long)high1,(unsigned long)lost);
            Send(line);
        }
    }
}
