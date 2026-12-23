#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../Service/Src/account.c"

static uint8_t eeprom[32768];
static uint8_t fail_write;
GPIO_TypeDef test_ports[9];
uint32_t Gtim_NowMs(void) { return 0U; }
uint8_t Gtim_IsElapsed(uint32_t start_ms,uint32_t period_ms) { return (uint32_t)(0U-start_ms)>=period_ms; }
uint8_t Eeprom_IsReady(void) { return 1U; }
uint8_t Eeprom_Check(void) { return 1U; }
uint8_t Eeprom_Read(uint16_t addr,uint8_t *out,uint16_t len) { memcpy(out,eeprom+addr,len);return 1U; }
uint8_t Eeprom_Write(uint16_t addr,const uint8_t *in,uint16_t len) { if(fail_write)return 0U; memcpy(eeprom+addr,in,len);return 1U; }
uint32_t Jackpot_GetLocalPayoutTotal(void) { return 0U; }
void Jackpot_ClearLocalPayoutTotal(void) {}
int main(void)
{
    Account_EepromRecord legacy;
    uint16_t score,prize,coin;
    uint8_t tier,gift;
    unsigned mask,phase;
    memset(eeprom,0xFF,sizeof(eeprom));
    memset(&legacy,0,sizeof(legacy));
    legacy.magic=ACCOUNT_MAGIC;legacy.version=1U;legacy.length=64U;
    legacy.sequence=100U;legacy.game_score=60U;legacy.game_prize=9U;
    legacy.game_coin=23U;legacy.coin_in_total=12345U;
    legacy.reserved0=0xC109U;legacy.crc32=Account_RecordCrc(&legacy);
    memcpy(eeprom,&legacy,sizeof(legacy));
    Account_Init();
    Account_GetGameState(&score,&prize,&coin);
    assert(score==60U && prize==9U && coin==23U);
    assert(s_data.coin_in_total==12345U && Account_GetGridMask()==0U);
    /* Every mask plus each durable jackpot phase survives a real save/load. */
    for(mask=0U;mask<512U;++mask) {
        for(phase=0U;phase<=3U;++phase) {
            Account_SetGridMask((uint16_t)mask);
            Account_SetGameState(35U,17U,29U);
            Account_SetJackpotSettlement((uint8_t)phase,7U,0U);
            assert(Account_SaveNow()!=0U);
            Account_Init();
            assert(Account_GetGridMask()==mask);
            assert(Account_GetJackpotSettlement(&tier,&gift)==phase);
            Account_GetGameState(&score,&prize,&coin);
            assert(score==35U && prize==17U && coin==29U);
            assert(s_data.coin_in_total==12345U);
        }
    }
    Account_SetJackpotSettlement(2U,5U,0U);
    assert(Account_SaveNow());Account_Init();
    assert(Account_GetJackpotSettlement(&tier,&gift)==2U && tier==5U);
    Account_SetJackpotSettlement(0U,0U,0U);
    Account_SetGridMask(7U);assert(Account_SaveNow());
    Account_SetGridMask(63U);fail_write=1U;assert(!Account_SaveNow());
    fail_write=0U;Account_Init();assert(Account_GetGridMask()==7U);
    puts("PASS: account compatibility, 2048 grid/journal roundtrips, failed-save recovery");
    return 0;
}
