#include "input.h"
#include "output.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* CN2: IN1 through IN20, in connector-label order. */
static const output_pin_t inputs[] = {
    {GPIOA, GPIO_PIN_12, RCU_GPIOA},
    {GPIOA, GPIO_PIN_11, RCU_GPIOA},
    {GPIOA, GPIO_PIN_8, RCU_GPIOA},
    {GPIOC, GPIO_PIN_9, RCU_GPIOC},
    {GPIOC, GPIO_PIN_8, RCU_GPIOC},
    {GPIOD, GPIO_PIN_15, RCU_GPIOD},
    {GPIOD, GPIO_PIN_14, RCU_GPIOD},
    {GPIOD, GPIO_PIN_13, RCU_GPIOD},
    {GPIOD, GPIO_PIN_12, RCU_GPIOD},
    {GPIOD, GPIO_PIN_11, RCU_GPIOD},
    {GPIOD, GPIO_PIN_10, RCU_GPIOD},
    {GPIOD, GPIO_PIN_9, RCU_GPIOD},
    {GPIOD, GPIO_PIN_8, RCU_GPIOD},
    {GPIOE, GPIO_PIN_15, RCU_GPIOE},
    {GPIOE, GPIO_PIN_14, RCU_GPIOE},
    {GPIOE, GPIO_PIN_13, RCU_GPIOE},
    {GPIOE, GPIO_PIN_12, RCU_GPIOE},
    {GPIOE, GPIO_PIN_11, RCU_GPIOE},
    {GPIOE, GPIO_PIN_10, RCU_GPIOE},
    {GPIOE, GPIO_PIN_9, RCU_GPIOE}
};

void IN_init(void)
{
    unsigned i;
    for (i = 0; i < COUNT(inputs); ++i) {
        rcu_periph_clock_enable(inputs[i].periph);
        gpio_mode_set(inputs[i].gpio_periph, GPIO_MODE_INPUT, GPIO_PUPD_NONE, inputs[i].pin);
    }
}

uint32_t IN_bit_get(void)
{
    uint32_t bits = 0xffffffffU;
    unsigned i;
    for (i = 0; i < COUNT(inputs); ++i)
        if (gpio_input_bit_get(inputs[i].gpio_periph, inputs[i].pin) == RESET)
            bits &= ~(1UL << i);
    return bits;
}

void IN_test(void) { OUT_bit_write(IN_bit_get()); }

/* The new board has no S0/S1/S2 switch. */
void SW_init(void) {}
uint8_t SW_bit_get(void) { return 0U; }
void SW_test(void) {}
