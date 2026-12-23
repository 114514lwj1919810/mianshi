#include "boot_spi1.h"
#include "boot_watchdog.h"
#include "boot_config.h"
#include "audio_store.h"
#include "spi0.h"
#include "board_timer.h"
#include "systick.h"
static uint8_t slow_bus;
void boot_watchdog_refresh(void) { audioStoreService(); }
uint32_t boot_now(void) { return BoardTimer_Millis(); }
void HAL_Delay(uint32_t ms) { while(ms--) { audioStoreService(); delay_1ms(1U); } }
void boot_spi1_shared_bus_idle(void)
{
    gpio_bit_set(GPIOE,GPIO_PIN_8); gpio_bit_set(GPIOB,GPIO_PIN_0);
    gpio_bit_set(GPIOC,GPIO_PIN_3); gpio_bit_reset(GPIOC,GPIO_PIN_4);
}
void boot_spi1_gpio_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOB); rcu_periph_clock_enable(RCU_GPIOC); rcu_periph_clock_enable(RCU_GPIOE);
    boot_spi1_shared_bus_idle();
    gpio_mode_set(GPIOB,GPIO_MODE_OUTPUT,GPIO_PUPD_PULLUP,GPIO_PIN_0);
    gpio_mode_set(GPIOC,GPIO_MODE_OUTPUT,GPIO_PUPD_NONE,GPIO_PIN_3|GPIO_PIN_4);
    gpio_mode_set(GPIOE,GPIO_MODE_OUTPUT,GPIO_PUPD_PULLUP,GPIO_PIN_8);
    gpio_output_options_set(GPIOB,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_0);
    gpio_output_options_set(GPIOC,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_3|GPIO_PIN_4);
    gpio_output_options_set(GPIOE,GPIO_OTYPE_PP,GPIO_OSPEED_50MHZ,GPIO_PIN_8);
    SPI0_Init();
}
void boot_spi1_init_slow(void) { slow_bus=1U; SPI0_SetClock(SPI_PSC_256); }
void boot_spi1_init_fast(void) { slow_bus=0U; SPI0_SetClock(SPI_PSC_16); }
uint8_t boot_spi1_transfer(uint8_t value)
{
    uint32_t limit=100000U; uint8_t result;
    while(spi_i2s_flag_get(SPI0,SPI_FLAG_TBE)==RESET) if(!--limit) return 0xFFU;
    spi_i2s_data_transmit(SPI0,value); limit=100000U;
    while(spi_i2s_flag_get(SPI0,SPI_FLAG_RBNE)==RESET) if(!--limit) return 0xFFU;
    result=(uint8_t)spi_i2s_data_receive(SPI0); limit=100000U;
    while(spi_i2s_flag_get(SPI0,SPI_FLAG_TRANS)!=RESET) if(!--limit) return 0xFFU;
    return result;
}
void boot_spi1_transfer_buffer(const uint8_t *tx,uint8_t *rx,uint32_t length)
{
    uint32_t i;
    for(i=0U;i<length;i++) {
        uint8_t value=boot_spi1_transfer(tx?tx[i]:0xFFU);
        if(rx) rx[i]=value;
        if((i&63U)==0U) audioStoreService();
    }
}
void boot_tf_select(void)
{
    boot_spi1_shared_bus_idle();
    /* NOR reads restore SPI settings, so restore TF settings at every command. */
    SPI0_SetClock(slow_bus?SPI_PSC_256:SPI_PSC_16);
    (void)boot_spi1_transfer(0xFFU); gpio_bit_reset(GPIOE,GPIO_PIN_8);
}
void boot_tf_unselect(void) { gpio_bit_set(GPIOE,GPIO_PIN_8); (void)boot_spi1_transfer(0xFFU); }
