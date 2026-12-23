#include "board_io.h"
#include "board_timer.h"
#include "cabinet_io.h"
#include "wash_key.h"
#include "cash_pulse.h"
#include "input.h"
#include "output.h"
#include "gd32f4xx.h"

#define BOARD_KEY_DEBOUNCE_MS 30U
#define BOARD_KEY_GUARD_MS    45U
#define PLAY_KEY_DEBOUNCE_MS  15U
#define PLAY_KEY_GUARD_MS     12U
static uint8_t last_play_key;
static BoardKey last_play_button;
#define BOARD_KEY_QUEUE_SIZE  32U
#define BOARD_HEARTBEAT_TOGGLE_MS 500U
#define BOARD_ACTIVITY_TOGGLE_MS   70U
#define BOARD_ACTIVITY_EDGE_COUNT   3U

static InputEdge s_keys[BOARD_KEY_COUNT];
static uint8_t s_operation_mode,s_menu;
static WashKeyGesture s_wash_gesture;
static uint32_t setting_down_tick;
static uint8_t setting_held,setting_long_sent;
static BoardKey s_key_queue[BOARD_KEY_QUEUE_SIZE];
static uint8_t s_key_head;
static uint8_t s_key_tail;
static uint8_t s_key_count;
static uint8_t s_has_key_press_tick;
static uint32_t s_last_key_press_tick;
static uint8_t s_status_led_on;
static uint8_t s_activity_edges_remaining;
static uint32_t s_status_led_next_tick;
static uint8_t s_coin_input=BOARD_INPUT_COIN_SENSOR, s_payout_input=BOARD_INPUT_UNUSED, s_counter_inverted;
static uint8_t s_diag_raw[BOARD_INPUT_COUNT],s_diag_stable[BOARD_INPUT_COUNT];
static uint32_t s_diag_changed_tick[BOARD_INPUT_COUNT],s_diag_press_mask;
static CashPulse s_coin_counter,s_payout_counter;

static void PollCounter(CashPulse *c,uint32_t bits,uint8_t input,uint32_t now,uint8_t coin)
{
    uint8_t raw;
    if(input>=BOARD_INPUT_COUNT) return;
    raw=(uint8_t)((((bits>>input)&1U)==0U)^s_counter_inverted);
    CashPulse_Poll(c,raw,now,coin?COIN_ACTIVE_MS:PAYOUT_ACTIVE_MS,
        coin?COIN_IDLE_MS:PAYOUT_IDLE_MS,coin);
}
void BoardIO_ConfigureCounters(uint8_t coin,uint8_t payout,uint8_t nc)
{
    uint32_t now=BoardTimer_Millis();
    if(coin==s_coin_input && payout==s_payout_input && nc==s_counter_inverted) return;
    s_coin_input=coin; s_payout_input=payout; s_counter_inverted=nc;
    CashPulse_Reset(&s_coin_counter,now);
    CashPulse_Reset(&s_payout_counter,now);
}
uint32_t BoardIO_TakeCoinCount(void) { uint32_t n=s_coin_counter.count; s_coin_counter.count=0; return n; }
uint32_t BoardIO_TakePayoutCount(void) { uint32_t n=s_payout_counter.count; s_payout_counter.count=0; return n; }

static const uint8_t s_key_input_map[BOARD_KEY_COUNT] =
{
    BOARD_INPUT_LEFT,
    BOARD_INPUT_RIGHT,
    BOARD_INPUT_UP,
    BOARD_INPUT_DOWN,
    BOARD_INPUT_SETTING,
    BOARD_INPUT_GAME,
    BOARD_INPUT_EXCHANGE,
    BOARD_INPUT_UNUSED,
    BOARD_INPUT_BET, BOARD_INPUT_CANCEL, BOARD_INPUT_OPEN, BOARD_INPUT_WASH, BOARD_INPUT_CONVERT,
    BOARD_INPUT_UP, BOARD_INPUT_DOWN, BOARD_INPUT_LEFT, BOARD_INPUT_RIGHT,
    BOARD_INPUT_STICK_UP, BOARD_INPUT_STICK_DOWN, BOARD_INPUT_UNUSED
};

static uint8_t BoardIO_InputPressed(uint32_t input_bits, uint8_t index)
{
    if(index >= BOARD_INPUT_COUNT)
    {
        return 0U;
    }

    /* Inputs have external pull-ups and are active low through the key diode. */
    return ((input_bits & BIT(index)) == 0U) ? 1U : 0U;
}

static uint8_t IsPlayKey(BoardKey key)
{
    return !s_menu && (key<=BOARD_KEY_DOWN || key==BOARD_KEY_BET ||
        (key>=BOARD_KEY_LION && key<=BOARD_KEY_CAMEL));
}

static uint8_t BoardIO_KeyPressed(uint32_t bits, BoardKey key)
{
    uint8_t input = s_key_input_map[key];
    if(key==BOARD_KEY_REPORT) return 0U;
    if(key>=BOARD_KEY_LION && (!s_operation_mode || s_menu)) return 0U;
    if(s_operation_mode && !s_menu && (key<=BOARD_KEY_DOWN || key==BOARD_KEY_BET)) return 0U;
    if (input != s_coin_input && input != s_payout_input && BoardIO_InputPressed(bits, input))
        return 1U;
    return 0U;
}
void BoardIO_SetOperationMode(uint8_t mode,uint8_t menu)
{
    BoardKey key; uint32_t bits,now;
    mode=mode?1U:0U; menu=menu?1U:0U;
    if(mode==s_operation_mode && menu==s_menu) return;
    s_operation_mode=mode; s_menu=menu; bits=IN_bit_get(); now=BoardTimer_Millis();
    s_key_head=s_key_tail=s_key_count=s_has_key_press_tick=0U;
    for(key=BOARD_KEY_LEFT;key<BOARD_KEY_COUNT;key=(BoardKey)(key+1U)) {
        InputEdge_Reset(&s_keys[key],BoardIO_KeyPressed(bits,key),now);
    }
}

static void BoardIO_PushKey(BoardKey key)
{
    if(s_key_count >= BOARD_KEY_QUEUE_SIZE)
    {
        return;
    }

    s_key_queue[s_key_tail] = key;
    s_key_tail = (uint8_t)((s_key_tail + 1U) % BOARD_KEY_QUEUE_SIZE);
    s_key_count++;
}

void BoardIO_Init(void)
{
    uint32_t input_bits;
    uint32_t now;
    BoardKey key;
    uint8_t input;

    input_bits = IN_bit_get();
    now = BoardTimer_Millis();
    s_coin_counter.count=s_payout_counter.count=0U;
    CashPulse_Reset(&s_coin_counter,now);
    CashPulse_Reset(&s_payout_counter,now);
    s_diag_press_mask=0U;
    for(input=0U;input<BOARD_INPUT_COUNT;input++)
    {
        s_diag_raw[input]=s_diag_stable[input]=BoardIO_InputPressed(input_bits,input);
        s_diag_changed_tick[input]=now;
    }
    for(key = BOARD_KEY_LEFT; key < BOARD_KEY_REPORT; key = (BoardKey)(key + 1U))
    {
        InputEdge_Reset(&s_keys[key],BoardIO_KeyPressed(input_bits,key),now);
    }

    s_key_head = 0U;
    s_wash_gesture.held=s_wash_gesture.used_for_test=s_keys[BOARD_KEY_WASH].stable_pressed;
    s_wash_gesture.down_tick=now;
    s_key_tail = 0U;
    s_key_count = 0U;
    s_has_key_press_tick = 0U;
    s_last_key_press_tick = now;
    s_status_led_on = 0U;
    s_activity_edges_remaining = 0U;
    s_status_led_next_tick = now + BOARD_HEARTBEAT_TOGGLE_MS;
    LED1_off();
}

void BoardIO_Poll(void)
{
    uint32_t input_bits;
    uint32_t now;
    uint8_t raw_pressed;
    uint8_t has_new_press;
    BoardKey key;
    BoardKey new_press=BOARD_KEY_COUNT;
    uint8_t paired_bet=0U;
    uint8_t input;

    input_bits = IN_bit_get();
    now = BoardTimer_Millis();
    has_new_press = 0U;
    new_press = BOARD_KEY_COUNT;
    PollCounter(&s_coin_counter,input_bits,s_coin_input,now,1U);
    PollCounter(&s_payout_counter,input_bits,s_payout_input,now,0U);

    for(input=0U;input<BOARD_INPUT_COUNT;input++)
    {
        raw_pressed=BoardIO_InputPressed(input_bits,input);
        if(raw_pressed!=s_diag_raw[input])
        {
            s_diag_raw[input]=raw_pressed;
            s_diag_changed_tick[input]=now;
        }
        else if((now-s_diag_changed_tick[input]>=BOARD_KEY_DEBOUNCE_MS) &&
                (raw_pressed!=s_diag_stable[input]))
        {
            s_diag_stable[input]=raw_pressed;
            if(raw_pressed) s_diag_press_mask|=BIT(input);
        }
    }

    for(key = BOARD_KEY_LEFT; key < BOARD_KEY_REPORT; key = (BoardKey)(key + 1U))
    {
        uint32_t debounce=IsPlayKey(key)?PLAY_KEY_DEBOUNCE_MS:BOARD_KEY_DEBOUNCE_MS;
        raw_pressed = BoardIO_KeyPressed(input_bits, key);
        if(InputEdge_Poll(&s_keys[key],raw_pressed,now,debounce,debounce)==INPUT_EDGE_PRESS &&
           key!=BOARD_KEY_WASH)
        {
            if(!has_new_press) {
                new_press = key;
                has_new_press = 1U;
            } else if(!s_menu && key==BOARD_KEY_BET && new_press<=BOARD_KEY_DOWN) {
                paired_bet=1U;
            }
        }

    }

    if(s_keys[BOARD_KEY_SETTING].stable_pressed) {
        if(!setting_held) {setting_held=1U;setting_long_sent=0U;setting_down_tick=now;}
        if(!setting_long_sent && now-setting_down_tick>=2000U) {
            setting_long_sent=1U; BoardIO_PushKey(BOARD_KEY_REPORT);
        }
    } else setting_held=setting_long_sent=0U;
    if(WashKey_Poll(&s_wash_gesture,s_keys[BOARD_KEY_WASH].stable_pressed,
        BoardIO_KeyPressed(input_bits,BOARD_KEY_GAME),now)) BoardIO_PushKey(BOARD_KEY_WASH);

    /* Independently debounced stick and bet may overlap. Preserve edge order;
       for a true tie select first. Never drop the guard for service inputs. */
    if((has_new_press != 0U) &&
       ((s_has_key_press_tick == 0U) ||
        (last_play_key && IsPlayKey(new_press) &&
         ((last_play_button<=BOARD_KEY_DOWN && new_press==BOARD_KEY_BET) ||
          (last_play_button==BOARD_KEY_BET && new_press<=BOARD_KEY_DOWN))) ||
        ((now - s_last_key_press_tick) >=
            ((last_play_key && IsPlayKey(new_press))?PLAY_KEY_GUARD_MS:BOARD_KEY_GUARD_MS))))
    {
        if(paired_bet && (int32_t)(s_keys[BOARD_KEY_BET].changed_tick-s_keys[new_press].changed_tick)<0) {
            BoardIO_PushKey(BOARD_KEY_BET);
            paired_bet=0U;
        }
        BoardIO_PushKey(new_press);
        if(paired_bet) BoardIO_PushKey(BOARD_KEY_BET);
        last_play_button=paired_bet?BOARD_KEY_BET:new_press;
        last_play_key=IsPlayKey(new_press);
        s_last_key_press_tick = now;
        s_has_key_press_tick = 1U;
    }

    if((int32_t)(now - s_status_led_next_tick) < 0)
    {
        return;
    }

    if(s_activity_edges_remaining != 0U)
    {
        s_status_led_on ^= 1U;
        if(s_status_led_on != 0U)
        {
            LED1_on();
        }
        else
        {
            LED1_off();
        }

        s_activity_edges_remaining--;
        s_status_led_next_tick += BOARD_ACTIVITY_TOGGLE_MS;
        if(s_activity_edges_remaining == 0U)
        {
            s_status_led_on = 0U;
            LED1_off();
            s_status_led_next_tick = now + BOARD_HEARTBEAT_TOGGLE_MS;
        }
        return;
    }

    s_status_led_on ^= 1U;
    if(s_status_led_on != 0U)
    {
        LED1_on();
    }
    else
    {
        LED1_off();
    }
    s_status_led_next_tick += BOARD_HEARTBEAT_TOGGLE_MS;
}

uint8_t BoardIO_ReadInput(uint8_t index)
{
    return BoardIO_InputPressed(IN_bit_get(), index);
}

uint32_t BoardIO_TakeInputPressMask(void)
{
    uint32_t mask=s_diag_press_mask;
    s_diag_press_mask=0U;
    return mask;
}

void BoardIO_WriteOutput(uint8_t index, uint8_t active)
{
    uint32_t mask;

    if(index >= 16U)
    {
        return;
    }

    mask = BIT(index);
    if(active != 0U)
    {
        OUT_bit_set(mask);
    }
    else
    {
        OUT_bit_reset(mask);
    }
}

uint8_t BoardIO_GetKeyPress(BoardKey *key)
{
    if((key == 0) || (s_key_count == 0U))
    {
        return 0U;
    }

    *key = s_key_queue[s_key_head];
    s_key_head = (uint8_t)((s_key_head + 1U) % BOARD_KEY_QUEUE_SIZE);
    s_key_count--;
    return 1U;
}

void BoardIO_DiscardKey(BoardKey unwanted)
{
    uint8_t n=s_key_count;
    BoardKey key;
    while(n-- && BoardIO_GetKeyPress(&key))
        if(key!=unwanted) BoardIO_PushKey(key);
}

void BoardIO_StartAndroidLedBlink(void)
{
    BoardIO_NotifyCommunicationActivity();
}

void BoardIO_NotifyCommunicationActivity(void)
{
    s_status_led_on = 1U;
    LED1_on();
    s_activity_edges_remaining = BOARD_ACTIVITY_EDGE_COUNT;
    s_status_led_next_tick = BoardTimer_Millis() + BOARD_ACTIVITY_TOGGLE_MS;
}
