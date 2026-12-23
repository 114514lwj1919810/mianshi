/* Derived from screen-test/frame_app.c; do not compile separately. */

#define FRAME_INTERVAL_MS 33U
#define RX_QUEUE_SIZE 128U
#define FRAME_ACK_RETRY_MS 100U
static ScrollMotion motion;
static uint8_t ready, running, initialized, awaitingAck, rxCount;
static uint8_t rx[8];
static uint8_t readingPictures, pictureIndex;
static uint32_t pictureIds[SCROLL_CARD_COUNT];
static uint32_t frameId, sentAt, bootAt;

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

