#include "app_main.h"
#include "gd32f407.h"
#include "app_watchdog.h"
#include "board_pinout.h"
#include "scroll_motion.h"
#include "./SYSTEM/usart/usart.h"
#include <stdio.h>
#ifdef BOOM_SCREEN_GAME
#include "boom_screen.h"
static uint8_t gameStart, gameChoice, gameResult, gameDone;
static uint32_t gameAt, gameTimeouts;
#endif

#define FRAME_INTERVAL_MS 33U
#define RX_QUEUE_SIZE 128U
#define FRAME_ACK_RETRY_MS 100U
typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t sample, stable;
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
    {BOARD_IN26_PORT, BOARD_IN26_PIN, 0, 0, 0},
    {BOARD_IN2_PORT, BOARD_IN2_PIN, 0, 0, 0},
    {BOARD_IN4_PORT, BOARD_IN4_PIN, 0, 0, 0},
    {BOARD_IN5_PORT, BOARD_IN5_PIN, 0, 0, 0},
    {BOARD_IN6_PORT, BOARD_IN6_PIN, 0, 0, 0},
    {BOARD_IN7_PORT, BOARD_IN7_PIN, 0, 0, 0},
    {BOARD_IN8_PORT, BOARD_IN8_PIN, 0, 0, 0}
};
static ScrollMotion motion;
static uint8_t ready, running, initialized, awaitingAck, rxCount;
static uint8_t rx[8];
static uint8_t readingPictures, pictureIndex;
static uint32_t pictureIds[SCROLL_CARD_COUNT];
static uint32_t frameId, sentAt, bootAt;
#ifndef BOOM_SCREEN_GAME
static uint32_t lastFrameAt;
#endif
static uint32_t nextFrameAt;
static uint8_t lastCard0, lastCard1, hasRendered;
static int lastOffset;
static uint8_t rxQueue[RX_QUEUE_SIZE];
static volatile uint32_t rxHead, rxTail;
/* Observable in Keil Watch to distinguish UART loss from slow drawing. */
volatile uint32_t ScreenTest_RxErrors;
volatile uint32_t ScreenTest_AckRetries;
volatile uint32_t ScreenTest_MaxAckMs;
/* Whole-frame command processing time, measured before the first xpic to ACK.
 * This includes drawing command execution, unlike MaxAckMs above. */
volatile uint32_t ScreenTest_FrameMs;
volatile uint32_t ScreenTest_MaxFrameMs;
volatile uint32_t ScreenTest_LateFrames;
volatile uint32_t ScreenTest_FrameGapMs;
volatile uint32_t ScreenTest_FrameCount;
volatile uint32_t ScreenTest_SkippedRedraws;
static uint32_t frameStartedAt, previousFrameStartedAt;
static uint32_t seenRxErrors;

void USART0_IRQHandler(void)
{
    uint32_t status = USART_STAT0(TJC_UART);
    uint8_t byte;
    uint32_t next;
    if ((status & (USART_STAT0_RBNE | USART_STAT0_ORERR |
                   USART_STAT0_FERR | USART_STAT0_NERR | USART_STAT0_PERR)) == 0U) return;
    /* Reading status then data clears UART receive/error flags. */
    byte = (uint8_t)usart_data_receive(TJC_UART);
    if ((status & (USART_STAT0_ORERR | USART_STAT0_FERR |
                   USART_STAT0_NERR | USART_STAT0_PERR)) != 0U) {
        ++ScreenTest_RxErrors;
        return;
    }
    if ((status & USART_STAT0_RBNE) == 0U) return;
    next = (rxHead + 1U) & (RX_QUEUE_SIZE - 1U);
    if (next == rxTail) {
        ++ScreenTest_RxErrors;
        return;
    }
    rxQueue[rxHead] = byte;
    __DMB();
    rxHead = next;
}

static void Command(const char *text) { tjc_usart_send_command(text); }

static void SendAckRequest(void)
{
    char command[80];
    sprintf(command, "printh 71 %02X %02X %02X %02X FF FF FF",
            (unsigned int)(frameId & 255U), (unsigned int)((frameId >> 8) & 255U),
            (unsigned int)((frameId >> 16) & 255U), (unsigned int)((frameId >> 24) & 255U));
    Command(command);
    sentAt = HAL_GetTick();
}

static void RequestPicture(void)
{
    char command[32];
    sprintf(command, "get reel%u.pic", pictureIndex);
    Command(command);
    sentAt = HAL_GetTick();
}

static unsigned int AppendCommand(uint8_t *packet, unsigned int used, const char *text)
{
    while (*text != '\0') packet[used++] = (uint8_t)*text++;
    packet[used++] = 0xFFU;
    packet[used++] = 0xFFU;
    packet[used++] = 0xFFU;
    return used;
}

/* Paint only visible source strips into a fixed viewport. No control moves or
 * background erases occur during animation. xpic is immediate GUI drawing. */
static void Render(void)
{
    char command[80];
    uint8_t packet[256];
    unsigned int used = 0U;
#ifdef BOOM_SCREEN_GAME
    if (motion.finished && gameChoice && gameResult == 12U) {
        Command("fill 160,0,480,480,0");
        Command("xstr 160,180,480,80,0,65535,0,1,1,1,\"NO WIN\"");
        running=0; gameDone=1; return;
    }
#endif
    int offset = (int)(motion.offset + 0.5f);
    if (offset > 479) offset = 479;
    if (hasRendered != 0U && lastCard0 == motion.cards[0] &&
        lastCard1 == motion.cards[1] && lastOffset == offset) {
        ++ScreenTest_SkippedRedraws;
        if (motion.finished != 0U) running = 0U;
        return;
    }
    frameStartedAt = HAL_GetTick();
    if (ScreenTest_FrameCount != 0U)
        ScreenTest_FrameGapMs = frameStartedAt - previousFrameStartedAt;
    previousFrameStartedAt = frameStartedAt;
    sprintf(command, "xpic 160,0,480,%d,0,%d,%lu", 480 - offset, offset,
            (unsigned long)pictureIds[motion.cards[0]]);
    used = AppendCommand(packet, used, command);
    if (offset > 0 && motion.count > 1U) {
        sprintf(command, "xpic 160,%d,480,%d,0,0,%lu", 480 - offset, offset,
                (unsigned long)pictureIds[motion.cards[1]]);
        used = AppendCommand(packet, used, command);
    }
    ++frameId;
    awaitingAck = 1U;
    sprintf(command, "printh 71 %02X %02X %02X %02X FF FF FF",
            (unsigned int)(frameId & 255U), (unsigned int)((frameId >> 8) & 255U),
            (unsigned int)((frameId >> 16) & 255U), (unsigned int)((frameId >> 24) & 255U));
    used = AppendCommand(packet, used, command);
    (void)HAL_UART_Transmit(&g_tjc_uart_handle, packet, (uint16_t)used, 100U);
    sentAt = HAL_GetTick();
    lastCard0 = motion.cards[0];
    lastCard1 = motion.cards[1];
    lastOffset = offset;
    hasRendered = 1U;
}

static void Receive(void)
{
    uint8_t byte;
    uint32_t reply;
    if (seenRxErrors != ScreenTest_RxErrors) {
        seenRxErrors = ScreenTest_RxErrors;
        rxTail = rxHead;
        rxCount = 0U;
    }
    while (rxTail != rxHead) {
        byte = rxQueue[rxTail];
        __DMB();
        rxTail = (rxTail + 1U) & (RX_QUEUE_SIZE - 1U);
        if (rxCount == 0U && byte != 0x71U) continue;
        rx[rxCount++] = byte;
        if (rxCount != 8U) continue;
        rxCount = 0U;
        if (rx[5] != 255U || rx[6] != 255U || rx[7] != 255U) continue;
        reply = (uint32_t)rx[1] | ((uint32_t)rx[2] << 8) |
                ((uint32_t)rx[3] << 16) | ((uint32_t)rx[4] << 24);
        if (readingPictures != 0U) {
            pictureIds[pictureIndex++] = reply;
            if (pictureIndex < 9U) {
                RequestPicture();
            } else {
                uint8_t i;
                /* Appended number resources 9..14 have no separate controls. */
                for (i = 9U; i < SCROLL_CARD_COUNT; i++) pictureIds[i] = i;
                readingPictures = 0U;
                Render();
            }
        } else if (awaitingAck != 0U && reply == frameId) {
            uint32_t ackMs = HAL_GetTick() - sentAt;
            ScreenTest_FrameMs = HAL_GetTick() - frameStartedAt;
            if (ScreenTest_FrameMs > ScreenTest_MaxFrameMs)
                ScreenTest_MaxFrameMs = ScreenTest_FrameMs;
            if (ScreenTest_FrameMs > FRAME_INTERVAL_MS) ++ScreenTest_LateFrames;
            ++ScreenTest_FrameCount;
            if (ackMs > ScreenTest_MaxAckMs) ScreenTest_MaxAckMs = ackMs;
            awaitingAck = 0U;
            ready = 1U;
            if (motion.finished != 0U) running = 0U;
        }
    }
}

static void InitializeScreen(void)
{
    uint8_t i;
    char command[48];
    Command("ref_star");
    Command("bkcmd=0");
    Command("ref_stop");
    for (i = 0U; i < 9U; i++) {
        sprintf(command, "vis reel%u,0", i);
        Command(command);
    }
    Command("ref_star");
    Scroll_Start(&motion, 0U, HAL_GetTick());
    readingPictures = 1U;
    pictureIndex = 0U;
    RequestPicture();
    initialized = 1U;
}

#ifdef BOOM_SCREEN_GAME
void BoomScreen_Init(void)
#else
void App_Init(void)
#endif
{
    unsigned int i;
    GPIO_InitTypeDef gpio = {0};
#ifndef BOOM_SCREEN_GAME
    GD32F407_Init();
    AppWatchdog_Init();
#endif
    tjc_usart_init(512000U);
    /* At 512000 baud, bytes arrive about 19.5us apart, including during TX. */
    HAL_NVIC_SetPriority(USART0_IRQn, 1U, 0U);
    HAL_NVIC_ClearPendingIRQ(USART0_IRQn);
    HAL_NVIC_EnableIRQ(USART0_IRQn);
    usart_interrupt_enable(TJC_UART, USART_INT_RBNE);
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

#ifdef BOOM_SCREEN_GAME
void BoomScreen_Task(void)
#else
void App_Loop(void)
#endif
{
    unsigned int i;
    uint32_t now;
    uint8_t pressed, target;
    AppWatchdog_Feed();
    Receive();
    now = HAL_GetTick();
    if (initialized == 0U && now - bootAt >= 1500U) InitializeScreen();
#ifdef BOOM_SCREEN_GAME
    if(gameStart && !running && ready && !awaitingAck && !readingPictures) {
        Scroll_Start(&motion,motion.cards[0],now); running=1;
        nextFrameAt=now+FRAME_INTERVAL_MS; gameStart=0;
    }
    if(gameChoice && running && !motion.stopping) {
        /* Result 12 is text; use a final transition then replace the viewport. */
        Scroll_Choose(&motion,gameResult==12U?9U:gameResult);
    }
    if(gameChoice && !running && !gameStart) gameDone=1;
    if(gameChoice && now-gameAt>=15000U && !gameDone) {
        gameDone=1; running=0; gameStart=0; gameTimeouts++;
    }
#else
    for (i = 0U; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
        pressed = (HAL_GPIO_ReadPin(buttons[i].port, buttons[i].pin) == GPIO_PIN_RESET);
        if (pressed != buttons[i].sample) {
            buttons[i].sample = pressed;
            buttons[i].changed = now;
        }
        if (pressed == buttons[i].stable || now - buttons[i].changed < 30U) continue;
        buttons[i].stable = pressed;
        if (pressed == 0U || ready == 0U) continue;
        if (i == 0U && running == 0U && awaitingAck == 0U) {
            ScreenTest_FrameMs = ScreenTest_MaxFrameMs = 0U;
            ScreenTest_LateFrames = ScreenTest_FrameCount = 0U;
            ScreenTest_FrameGapMs = 0U;
            ScreenTest_AckRetries = ScreenTest_RxErrors = 0U;
            seenRxErrors = 0U;
            Scroll_Start(&motion, motion.cards[0], now);
            running = 1U;
            lastFrameAt = HAL_GetTick();
            nextFrameAt = lastFrameAt + FRAME_INTERVAL_MS;
        } else if (i > 0U && running != 0U && motion.stopping == 0U) {
            target = (i == 1U) ? 4U : (uint8_t)(i - 2U);
            Scroll_Choose(&motion, target);
        }
    }
#endif
    now = HAL_GetTick();
    if (readingPictures != 0U) {
        if (now - sentAt >= 500U) RequestPicture();
    } else if (awaitingAck != 0U) {
        /* Retry only the acknowledgement, never queue another motion frame. */
        if (now - sentAt >= FRAME_ACK_RETRY_MS) {
            ++ScreenTest_AckRetries;
            rxCount = 0U;
            SendAckRequest();
        }
    } else if (running != 0U && (int32_t)(now - nextFrameAt) >= 0) {
        /* Fixed simulation steps prevent variable frame costs from changing
         * the per-frame distance. Never issue a burst of catch-up frames. */
        nextFrameAt += FRAME_INTERVAL_MS;
        if ((int32_t)(now - nextFrameAt) >= 0) nextFrameAt = now + FRAME_INTERVAL_MS;
        Scroll_Step(&motion, FRAME_INTERVAL_MS / 1000.0f);
        Render();
    }
#ifndef BOOM_SCREEN_GAME
    GD32F407_HeartbeatSet((now / 250U) & 1U);
#else
    (void)i; (void)pressed; (void)target;
#endif
}
#ifdef BOOM_SCREEN_GAME
void BoomScreen_Start(void) { gameStart=1;gameChoice=gameDone=0;gameAt=HAL_GetTick(); }
void BoomScreen_Choose(uint8_t result) { if(!gameChoice){gameResult=result;gameChoice=1;gameAt=HAL_GetTick();} }
uint8_t BoomScreen_Finished(void) { return gameDone; }
uint32_t BoomScreen_Status(uint8_t index) {
    if(index==0)return ready;
    if(index==1)return ScreenTest_RxErrors;
    if(index==2)return ScreenTest_AckRetries;
    if(index==3)return gameTimeouts;
    return ScreenTest_MaxFrameMs;
}
#endif
