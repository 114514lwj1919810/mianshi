#include "output.h"

/* CN1: OUT-H1 through OUT-H16 in connector-label order. */
static const output_pin_t outputs[] = {
    {GPIOE, GPIO_PIN_1, RCU_GPIOE},
    {GPIOE, GPIO_PIN_0, RCU_GPIOE},
    {GPIOB, GPIO_PIN_9, RCU_GPIOB},
    {GPIOB, GPIO_PIN_8, RCU_GPIOB},
    {GPIOD, GPIO_PIN_7, RCU_GPIOD},
    {GPIOD, GPIO_PIN_6, RCU_GPIOD},
    {GPIOD, GPIO_PIN_5, RCU_GPIOD},
    {GPIOD, GPIO_PIN_4, RCU_GPIOD},
    {GPIOD, GPIO_PIN_3, RCU_GPIOD},
    {GPIOD, GPIO_PIN_2, RCU_GPIOD},
    {GPIOD, GPIO_PIN_1, RCU_GPIOD},
    {GPIOD, GPIO_PIN_0, RCU_GPIOD},
    {GPIOC, GPIO_PIN_12, RCU_GPIOC},
    {GPIOC, GPIO_PIN_11, RCU_GPIOC},
    {GPIOC, GPIO_PIN_10, RCU_GPIOC},
    {GPIOA, GPIO_PIN_15, RCU_GPIOA}
};

void OUT_init(void)
{
    unsigned i;
    for (i = 0; i < 16U; ++i) {
        const output_pin_t *p = &outputs[i];
        rcu_periph_clock_enable(p->periph);
        /* Polarity is unknown until EEPROM is validated. Do not drive a motor. */
        gpio_mode_set(p->gpio_periph, GPIO_MODE_INPUT, GPIO_PUPD_NONE, p->pin);
    }
}

static void write_mask(uint32_t mask, uint32_t value)
{
    unsigned i;
    for (i = 0; i < 16U; ++i) {
        const output_pin_t *p = &outputs[i];
        if (mask & (1UL << i)) {
            if (value & (1UL << i)) gpio_bit_set(p->gpio_periph, p->pin);
            else gpio_bit_reset(p->gpio_periph, p->pin);
            gpio_output_options_set(p->gpio_periph, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, p->pin);
            gpio_mode_set(p->gpio_periph, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, p->pin);
        }
    }
}

void OUT_bit_write(uint32_t bits) { write_mask(0xffffU, bits); }
void OUT_bit_set(uint32_t bits) { write_mask(bits, bits); }
void OUT_bit_reset(uint32_t bits) { write_mask(bits, 0U); }

void OUT_chaser_lights(uint32_t ms)
{
    unsigned i;
    for (i = 0; i < 16U; ++i) {
        OUT_bit_write(1UL << i);
        delay_1ms(ms);
    }
    OUT_bit_write(0U);
}

void LED1_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOC);
    LED1_off();
    gpio_output_options_set(GPIOC, GPIO_OTYPE_PP, GPIO_OSPEED_2MHZ, GPIO_PIN_13);
    gpio_mode_set(GPIOC, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, GPIO_PIN_13);
}

void LED1_on(void) { gpio_bit_reset(GPIOC, GPIO_PIN_13); }
void LED1_off(void) { gpio_bit_set(GPIOC, GPIO_PIN_13); }
void LED1_flash(uint32_t ms) { LED1_on(); delay_1ms(ms); LED1_off(); }
