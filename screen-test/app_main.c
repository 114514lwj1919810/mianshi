#include "app_main.h"
#include "gd32f407.h"
#include "app_watchdog.h"
#include "board_pinout.h"
#include "./SYSTEM/usart/usart.h"
#include <stdio.h>

/* IN3 starts. IN1 locks card 5. IN18..IN26 lock cards 1..9. */
#define SCREEN_BAUD 512000U
#define NO_TARGET 255U
#define STOP_BUDGET_MS 2000U
#define SEGMENT_OVERHEAD_MS 25U
typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t sample;
    uint8_t stable;
    uint32_t changed;
} TestButton;
static TestButton buttons[] = {
    {BOARD_IN3_PORT, BOARD_IN3_PIN, 0, 0, 0},
    {BOARD_IN1_PORT, BOARD_IN1_PIN, 0, 0, 0},
    {BOARD_IN18_PORT, BOARD_IN18_PIN, 0, 0, 0},
    {BOARD_IN19_PORT, BOARD_IN19_PIN, 0, 0, 0},
    {BOARD_IN20_PORT, BOARD_IN20_PIN, 0, 0, 0},
    {BOARD_IN21_PORT, BOARD_IN21_PIN, 0, 0, 0},
    {BOARD_IN22_PORT, BOARD_IN22_PIN, 0, 0, 0},
    {BOARD_IN23_PORT, BOARD_IN23_PIN, 0, 0, 0},
    {BOARD_IN24_PORT, BOARD_IN24_PIN, 0, 0, 0},
    {BOARD_IN25_PORT, BOARD_IN25_PIN, 0, 0, 0},
    {BOARD_IN26_PORT, BOARD_IN26_PIN, 0, 0, 0}
};
static uint8_t current, incoming, target = NO_TARGET;
static uint8_t ready, running, moving, querying, rxCount;
static uint8_t rx[8];
static uint32_t started, queryAt, duration = 700U, bootAt;
static uint32_t lockedAt, randomState = 1U;
static uint8_t brakeRoute[6], brakeCount, brakeIndex;

static uint32_t RandomNext(void)
{
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return randomState;
}

static uint8_t PickCard(uint16_t excluded)
{
    uint8_t pool[9], count = 0U, i;
    for (i = 0U; i < 9U; i++) {
        if ((excluded & (1U << i)) == 0U) pool[count++] = i;
    }
    return pool[RandomNext() % count];
}

static uint32_t BrakeWeight(uint8_t index, uint8_t count)
{
    uint32_t step = (uint32_t)index + 1U;
    return 1000U + 3000U * step * step * step /
           ((uint32_t)count * count * count);
}

/* Budget includes the remainder of the animation already visible when locked. */
static void PlanBrake(void)
{
    uint32_t elapsed = HAL_GetTick() - lockedAt;
    uint32_t budget = (elapsed < STOP_BUDGET_MS) ? STOP_BUDGET_MS - elapsed : 0U;
    uint32_t total, usable;
    uint16_t excluded = (uint16_t)((1U << current) | (1U << target));
    uint8_t count, i;
    brakeCount = 1U;
    for (count = 6U; count >= 2U; count--) {
        total = 0U;
        for (i = 0U; i < count; i++) total += BrakeWeight(i, count);
        usable = (budget > count * SEGMENT_OVERHEAD_MS) ?
                 budget - count * SEGMENT_OVERHEAD_MS : 0U;
        if (usable * BrakeWeight(0U, count) >= duration * total) {
            brakeCount = count;
            break;
        }
    }
    /* Returning to an already-visible result still needs an intermediate card. */
    if (current == target && brakeCount == 1U) brakeCount = 2U;
    for (i = 0U; i + 1U < brakeCount; i++) {
        brakeRoute[i] = PickCard(excluded);
        excluded |= (uint16_t)(1U << brakeRoute[i]);
    }
    brakeRoute[brakeCount - 1U] = target;
    brakeIndex = 0U;
}

static void Command(const char *text)
{
    tjc_usart_send_command(text);
}

static void MoveNext(void)
{
    char command[80];
    if (target != NO_TARGET) {
        uint32_t elapsed, budget, total = 0U, usable;
        uint8_t i;
        if (brakeCount == 0U) PlanBrake();
        elapsed = HAL_GetTick() - lockedAt;
        budget = (elapsed < STOP_BUDGET_MS) ? STOP_BUDGET_MS - elapsed : 0U;
        for (i = brakeIndex; i < brakeCount; i++) total += BrakeWeight(i, brakeCount);
        usable = (budget > (brakeCount - brakeIndex) * SEGMENT_OVERHEAD_MS) ?
                 budget - (brakeCount - brakeIndex) * SEGMENT_OVERHEAD_MS : 0U;
        duration = usable * BrakeWeight(brakeIndex, brakeCount) / total;
        if (duration < 100U) duration = 100U;
        incoming = brakeRoute[brakeIndex++];
    } else {
        incoming = PickCard((uint16_t)(1U << current));
        if (duration > 220U) duration -= 80U;
    }
    sprintf(command, "move reel%u,160,0,160,-480,0,%lu",
            current, (unsigned long)duration);
    Command(command);
    sprintf(command, "move reel%u,160,480,160,0,0,%lu",
            incoming, (unsigned long)duration);
    Command(command);
    started = HAL_GetTick();
    moving = 1U;
    querying = 0U;
}

/* One outstanding get at a time. 0x71 replies contain four LE value bytes. */
static void Receive(void)
{
    uint8_t byte;
    char command[40];
    while (usart_flag_get(TJC_UART, USART_FLAG_RBNE) != RESET) {
        byte = (uint8_t)usart_data_receive(TJC_UART);
        if (rxCount == 0U && byte != 0x71U) continue;
        rx[rxCount++] = byte;
        if (rxCount != 8U) continue;
        rxCount = 0U;
        if (rx[5] != 255U || rx[6] != 255U || rx[7] != 255U) continue;
        if (querying != 0U && rx[1] == 0U && rx[2] == 0U &&
            rx[3] == 0U && rx[4] == 0U) {
            if (querying == 1U) {
                ready = 1U;
                querying = 0U;
            } else {
                sprintf(command, "reel%u.x=%u", current, 1000U + current * 500U);
                Command(command);
                current = incoming;
                moving = 0U;
                querying = 0U;
                if (target != NO_TARGET && brakeCount != 0U &&
                    brakeIndex == brakeCount) running = 0U;
                if (running != 0U) MoveNext();
            }
        } else {
            querying = 0U;
        }
    }
}

static void InitializeScreen(void)
{
    uint8_t i;
    char command[48];
    Command("ref_star");
    Command("bkcmd=0");
    for (i = 0U; i < 9U; i++) {
        sprintf(command, "reel%u.x=%u", i, 1000U + i * 500U);
        Command(command);
        sprintf(command, "reel%u.y=0", i);
        Command(command);
        sprintf(command, "vis reel%u,1", i);
        Command(command);
    }
    Command("reel0.x=160");
    Command("get reel0.y");
    querying = 1U;
    queryAt = HAL_GetTick();
}

void App_Init(void)
{
    unsigned int i;
    GPIO_InitTypeDef gpio = {0};
    GD32F407_Init();
    AppWatchdog_Init();
    tjc_usart_init(SCREEN_BAUD);
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    for (i = 0U; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
        gpio.Pin = buttons[i].pin;
        HAL_GPIO_Init(buttons[i].port, &gpio);
        buttons[i].stable = buttons[i].sample =
            (HAL_GPIO_ReadPin(buttons[i].port, buttons[i].pin) == GPIO_PIN_RESET);
    }
    bootAt = HAL_GetTick();
}

void App_Loop(void)
{
    unsigned int i;
    uint32_t now = HAL_GetTick();
    uint8_t pressed;
    char command[40];
    AppWatchdog_Feed();
    Receive();
    /* Receive may start the next move and advance started. */
    now = HAL_GetTick();
    if (ready == 0U && now - bootAt >= 1500U &&
        (querying == 0U || now - queryAt >= 1000U)) {
        rxCount = 0U;
        InitializeScreen();
    }
    for (i = 0U; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
        pressed = (HAL_GPIO_ReadPin(buttons[i].port, buttons[i].pin) == GPIO_PIN_RESET);
        if (pressed != buttons[i].sample) {
            buttons[i].sample = pressed;
            buttons[i].changed = now;
        }
        if (pressed == buttons[i].stable || now - buttons[i].changed < 30U) continue;
        buttons[i].stable = pressed;
        if (pressed == 0U || ready == 0U) continue;
        if (i == 0U && running == 0U) {
            target = NO_TARGET;
            brakeCount = brakeIndex = 0U;
            randomState = now | 1U;
            duration = 780U;
            running = 1U;
            MoveNext();
        } else if (i > 0U && running != 0U && target == NO_TARGET) {
            target = (i == 1U) ? 4U : (uint8_t)(i - 2U);
            lockedAt = HAL_GetTick();
            randomState ^= lockedAt | 1U;
            if (randomState == 0U) randomState = 1U;
        }
    }
    /* A button can also start a move after the loop's original time sample. */
    now = HAL_GetTick();
    if (moving != 0U && now - started >= duration + 20U &&
        (querying == 0U || now - queryAt >= 100U)) {
        rxCount = 0U;
        querying = 2U;
        queryAt = now;
        sprintf(command, "get reel%u.y", incoming);
        Command(command);
    }
    /* Lost completion replies freeze the round until reset, rather than overlap moves. */
    if (moving != 0U && now - started >= duration + 5000U) {
        running = moving = querying = 0U;
        ready = 0U;
        current = 0U;
    }
    GD32F407_HeartbeatSet((now / 250U) & 1U);
}
