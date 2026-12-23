#include "game_authority.h"
#include "race_link.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define USART0 0U
#define USART_FLAG_TBE 1U
#define RESET 0U
static GameAuthorityState game;
static RaceLink race_link;
static uint8_t ready,storage_ok,pending_save,tx_ready=1U;
static char wire[4096];
static unsigned wire_size;
static unsigned usart_flag_get(unsigned uart,unsigned flag) { (void)uart; (void)flag; return tx_ready; }
static void usart_data_transmit(unsigned uart,uint8_t byte) { (void)uart; assert(wire_size+1U<sizeof(wire)); wire[wire_size++]=(char)byte; wire[wire_size]=0; }
/* Generated verbatim from the production logger block by the test command. */
#include "pa9_debug_under_test.inc"
static void Drain(void) { while(debug_read!=debug_write) DebugSerialPoll(); }
static void ClearWire(void) { wire_size=0U; wire[0]=0; }
int main(void)
{
    char full[2048];
    game.settings.branch_number=1; storage_ok=1;
    LinkDebugStatus(0); Drain();
    assert(strstr(wire,"role=SINGLE") && strstr(wire,"android=0") && strstr(wire,"phase=OFF"));
    assert(!strstr(wire,"KEY:"));
    ClearWire(); LinkDebugStatus(100); assert(debug_read==debug_write);
    game.settings.machine_mode=1; game.link.phase=1; game.link.round=7; game.link.members=3;
    race_link.id=1; race_link.connected=1; race_link.joined=1; race_link.peer_seen[1]=1900;
    race_link.due=5000; race_link.rx_ok=12;
    DebugLog("AUDIO:TEST\r\n"); LinkDebugStatus(2000);
    tx_ready=0; DebugSerialPoll(); assert(wire_size==0 && debug_read!=debug_write);
    tx_ready=1; Drain();
    assert(!strncmp(wire,"AUDIO:TEST\r\nLINK:role=MASTER",28));
    assert(strstr(wire,"online=0x03") && strstr(wire,"members=0x03") && strstr(wire,"left_ms=3000") && strstr(wire,"rx=12"));
    ClearWire(); memset(full,'X',sizeof(full)-1U); full[sizeof(full)-1U]=0;
    DebugLog(full); DebugLog("DROP\r\n"); assert(debug_dropped==1U); Drain();
    assert(wire_size==2047U && !strstr(wire,"DROP"));
    ClearWire(); game.settings.branch_number=2; game.link.phase=5; race_link.id=2;
    race_link.paused=1; race_link.due=9000; LinkDebugStatus(4000); Drain();
    assert(strstr(wire,"role=SLAVE") && strstr(wire,"phase=COLLECT") && strstr(wire,"paused=1") && strstr(wire,"dropped=1"));
    ClearWire(); LinkDebugStatus(4100); assert(debug_read==debug_write);
    LinkDebugStatus(6000); Drain(); assert(strstr(wire,"LINK:role=SLAVE"));
    puts("PASS PA9 single/master/slave logs without Android, status rate limit, nonblocking UART, atomic line overflow and audio ordering");
    return 0;
}
