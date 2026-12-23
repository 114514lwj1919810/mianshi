/* Host-only hardware stubs. No MCU address is accessed by these tests. */
#ifndef TEST_GD32F4XX_H
#define TEST_GD32F4XX_H
#include <stdint.h>
typedef int fmc_state_enum;
#define FMC_READY 0
#define FMC_FLAG_END 1
#define FMC_FLAG_OPERR 2
#define FMC_FLAG_WPERR 4
#define FMC_FLAG_PGMERR 8
#define FMC_FLAG_PGSERR 16
#define CTL_SN(n) (n)
static uint32_t __get_PRIMASK(void) { return 0; }
static void __disable_irq(void) {}
static void __set_PRIMASK(uint32_t n) { (void)n; }
static void __DSB(void) {}
static void __ISB(void) {}
static void fwdgt_counter_reload(void) {}
static void fmc_unlock(void) {}
static void fmc_lock(void) {}
static void fmc_flag_clear(uint32_t n) { (void)n; }
static int fmc_sector_erase(uint32_t n) { (void)n; return -1; }
static int fmc_word_program(uint32_t a,uint32_t n) { (void)a; (void)n; return -1; }
#endif
