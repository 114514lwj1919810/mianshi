#define BOOM_SCREEN_GAME 1
#define main old_game_main
#include "test_game.c"
#undef main
int main(void)
{
    reset_game(); memset(&boom_result,0,sizeof(boom_result));boom_result.result=9;boom_result.coins=3;
    start_drop();fake_transit=1;Game_Task();assert(screen_started==1 && boom_phase==1);
    fake_transit=2;Game_Task();assert(screen_started==1);
    land(1);assert(boom_phase==2 && !select_failed);
    Game_Task();assert(screen_chosen==1 && boom_data.lottery_count_total==0);
    screen_finished=1;Game_Task();assert(boom_data.lottery_count_total==1 && boom_data.lottery_payout_total==3);
    Game_Task();assert(boom_data.lottery_payout_total==3); /* display replay */
    paid=3;payout_busy=0;Game_Task();assert(!boom_phase);
    /* Ordinary line remains collectable until the player presses redeem. */
    reset_game();s_coins_in_channel_mask=7;Game_SetScore(5);Game_Task();assert(!payout_busy && s_game_score==5);
    keys=1U<<KEY_TICKET;Game_Task();assert(line_account==5 && s_game_score==0);
    /* A full grid starts a 100 coin ordinary settlement plus JP. */
    reset_game();s_coins_in_channel_mask=511;Game_SetScore(100);s_line7_lock_active=1;
    s_game_mode=GAME_MODE_LINE7_HOLD;keys=1U<<KEY_TICKET;Game_Task();assert(line_account==100);
    Game_Task();assert(payout_busy && s_game_prize==100);
    paid=100;payout_busy=0;Game_Task();Game_Task();
    assert(jackpot_account==321 && s_game_prize==321);
    now_ms+=1500;Game_Task();assert(payout_busy);
    paid=321;payout_busy=0;Game_Task();Game_Task();assert(!s_game_prize);
    /* Repeated pocket still generates a wheel result, with failed=true. */
    reset_game();memset(&boom_result,0,sizeof(boom_result));boom_result.result=12;
    s_coins_in_channel_mask=1;start_drop();fake_transit=1;Game_Task();land(1);
    assert(boom_phase==2 && select_failed && s_coins_in_channel_mask==0);
    puts("PASS: integrated lucky start/stop, one draw, failed-ball flag, independent coin delivery, manual collection, full-grid base");
    return 0;
}
