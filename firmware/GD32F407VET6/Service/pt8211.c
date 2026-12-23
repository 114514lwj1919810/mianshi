#include "pt8211.h"

#include "gd32f4xx.h"

#define PT8211_RING_FRAMES 1024U // 立体声发送环形缓冲帧数，无量纲
#define PT8211_PLLI2S_N 192U // PLLI2S倍频系数，无量纲
#define PT8211_PLLI2S_R 2U // PLLI2S输出分频系数，无量纲

typedef struct {
    int16_t left; // 左声道PCM采样，单位：PCM LSB
    int16_t right; // 右声道PCM采样，单位：PCM LSB
} PcmFrame;

static PcmFrame frameRing[PT8211_RING_FRAMES]; // PT8211发送环形缓冲，无量纲
static volatile uint16_t readIndex; // 发送读取下标，无量纲
static volatile uint16_t writeIndex; // 主循环写入下标，无量纲
static volatile uint16_t frameCount; // 缓冲中有效帧数，单位：采样帧
static volatile uint8_t channelPhase; // 0发送左声道，1发送右声道，无量纲
static volatile uint32_t underrunCount; // 软件发送缓冲欠载累计次数，单位：采样帧
static volatile PcmFrame currentFrame; // 当前正在发送的PCM帧，无量纲

/**
 * @brief  按PB12/PB13的AF5及PB14的AF6初始化I2S1_ADD发送
 * @param  无
 * @retval None
 */
void pt8211_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_SPI1);
    gpio_af_set(GPIOB, GPIO_AF_5, GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_15);
    gpio_af_set(GPIOB, GPIO_AF_6, GPIO_PIN_14); // PB14的I2S1_ADD_SD使用AF6
    gpio_mode_set(GPIOB, GPIO_MODE_AF, GPIO_PUPD_NONE,
                  GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15);
    gpio_output_options_set(GPIOB, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ,
                            GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14);
    spi_i2s_deinit(SPI1);
    rcu_osci_off(RCU_PLLI2S_CK);
    (void)rcu_plli2s_config(PT8211_PLLI2S_N, PT8211_PLLI2S_R);
    i2s_init(SPI1, I2S_MODE_MASTERRX, I2S_STD_LSB, I2S_CKPL_LOW);
    i2s_psc_config(SPI1, I2S_AUDIOSAMPLE_44K,
                   I2S_FRAMEFORMAT_DT16B_CH16B, I2S_MCKOUT_DISABLE);
    i2s_full_duplex_mode_config(I2S1_ADD, I2S_MODE_MASTERRX,
                                I2S_STD_LSB, I2S_CKPL_LOW,
                                I2S_FRAMEFORMAT_DT16B_CH16B);
    spi_i2s_interrupt_disable(I2S1_ADD, SPI_I2S_INT_TBE);
    readIndex = 0U;
    writeIndex = 0U;
    frameCount = 0U;
    channelPhase = 0U;
    underrunCount = 0U;
}

/**
 * @brief  启动PT8211的I2S时钟和发送中断
 * @param  无
 * @retval None
 */
void pt8211_start(void)
{
    nvic_irq_enable(SPI1_IRQn, 1U, 0U);
    spi_i2s_interrupt_enable(I2S1_ADD, SPI_I2S_INT_TBE);
    i2s_enable(I2S1_ADD);
    i2s_enable(SPI1);
}

/**
 * @brief  查询PT8211环形缓冲空闲帧数
 * @param  无
 * @retval 可继续写入的立体声采样帧数
 */
uint16_t pt8211_free_frames(void)
{
    uint16_t count; // 当前有效帧数，单位：采样帧
    uint32_t irqMask = __get_PRIMASK(); // 调用前中断屏蔽状态，寄存器位掩码

    __disable_irq();
    count = frameCount;
    __set_PRIMASK(irqMask);
    return (uint16_t)(PT8211_RING_FRAMES - count);
}

/**
 * @brief  向PT8211环形缓冲写入一帧左右声道PCM
 * @param  left 左声道PCM采样，单位：PCM LSB
 * @param  right 右声道PCM采样，单位：PCM LSB
 * @retval 1 写入成功；0 缓冲已满
 */
uint8_t pt8211_push_frame(int16_t left, int16_t right)
{
    uint32_t irqMask = __get_PRIMASK(); // 调用前中断屏蔽状态，寄存器位掩码

    __disable_irq();
    if (frameCount >= PT8211_RING_FRAMES) {
        __set_PRIMASK(irqMask);
        return 0U;
    }
    frameRing[writeIndex].left = left;
    frameRing[writeIndex].right = right;
    writeIndex = (uint16_t)((writeIndex + 1U) & (PT8211_RING_FRAMES - 1U));
    ++frameCount;
    __set_PRIMASK(irqMask);
    return 1U;
}

/**
 * @brief  查询PT8211软件发送缓冲欠载累计次数
 * @param  无
 * @retval 欠载累计次数，单位：采样帧
 */
uint32_t pt8211_underrun_count(void)
{
    return underrunCount;
}

/**
 * @brief  成对发送PCM，取出一帧时立即出队以避免欠载后丢帧
 * @param  无
 * @retval None
 */
static volatile uint8_t muted = 1U;

void pt8211_mute(uint8_t value) { muted = value; }

void SPI1_IRQHandler(void)
{
    if (spi_i2s_interrupt_flag_get(I2S1_ADD, SPI_I2S_INT_FLAG_TBE) != RESET) {
        if (channelPhase == 0U) {
            if (frameCount != 0U) {
                currentFrame = frameRing[readIndex];
                readIndex = (uint16_t)((readIndex + 1U) & (PT8211_RING_FRAMES - 1U));
                --frameCount;
            } else {
                currentFrame.left = 0;
                currentFrame.right = 0;
                ++underrunCount;
            }
            spi_i2s_data_transmit(I2S1_ADD, muted ? 0U : (uint16_t)currentFrame.left);
            channelPhase = 1U;
        } else {
            spi_i2s_data_transmit(I2S1_ADD, muted ? 0U : (uint16_t)currentFrame.right);
            channelPhase = 0U;
        }
    }
}
