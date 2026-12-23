/**
 * @file spi.c
 * @brief STM32F103 SPI1 阻塞式单字节收发驱动。
 *
 * 硬件资源：SPI1，PA5=SCK、PA6=MISO、PA7=MOSI；NSS 由各外设自己的 CS/CSN GPIO 软件控制。
 * 配置意图：主机模式、8 位数据、MSB first、CPOL=0/CPHA=1，满足 nRF24L01 的 SPI 模式 0。
 * 波特率：APB2 上的 SPI1 使用 16 分频，兼顾 LCD 和 nRF24L01 的可靠性；若主频变化需重新核算。
 * 调用上下文：只在主循环或外设驱动中调用，不应在高优先级中断中长时间等待 TXE/RXNE/BSY。
 */
#include "SPI.h"
#define SPI1_DMA_RX_CHANNEL      DMA1_Channel2
#define SPI1_DMA_TX_CHANNEL      DMA1_Channel3
#define SPI1_DMA_RX_TC_FLAG      DMA1_FLAG_TC2
#define SPI1_DMA_TX_TC_FLAG      DMA1_FLAG_TC3
#define SPI1_DMA_RX_ALL_FLAGS    (DMA1_FLAG_GL2 | DMA1_FLAG_TC2 | DMA1_FLAG_HT2 | DMA1_FLAG_TE2)
#define SPI1_DMA_TX_ALL_FLAGS    (DMA1_FLAG_GL3 | DMA1_FLAG_TC3 | DMA1_FLAG_HT3 | DMA1_FLAG_TE3)

static uint8_t s_SPI1_DmaDummyTx = 0xFF;
static uint8_t s_SPI1_DmaDummyRx = 0x00;






/*SPI1初始化函数*/
/**
  * 函    数：SPI1初始化
  * 参    数：无
  * 返 回 值：无
  */
void SPI1_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    SPI_InitTypeDef  SPI_InitStructure;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_SPI1, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
    /* 打开 GPIOA 和 SPI1 时钟后才能写 GPIO_CRL/CRH 和 SPI1 寄存器，否则配置不会生效。 */

    
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_5 | GPIO_Pin_7;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;    /* SCK/MOSI 由 SPI 外设驱动，必须配置为复用推挽；50MHz 只是 GPIO 翻转能力，不等于 SPI 时钟。 */
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;    /* MISO 是从设备驱动的输入脚，上拉可避免总线空闲或从设备未选中时读到悬空电平。 */
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    SPI_I2S_DeInit(SPI1);

    SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStructure.SPI_Mode = SPI_Mode_Master;
    SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStructure.SPI_CPOL = SPI_CPOL_Low;    /* nRF24L01 使用 SPI 模式0：空闲时 SCK 为低电平，在第一个边沿采样数据。 */
    SPI_InitStructure.SPI_CPHA = SPI_CPHA_1Edge;
    SPI_InitStructure.SPI_NSS = SPI_NSS_Soft;

    
    SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_16;    /* 分频值决定 SCK 频率；这里牺牲一点速度换取飞线和共总线情况下更稳的时序余量。 */

    SPI_InitStructure.SPI_FirstBit = SPI_FirstBit_MSB;
    SPI_InitStructure.SPI_CRCPolynomial = 7;

    SPI_Init(SPI1, &SPI_InitStructure);
    SPI_NSSInternalSoftwareConfig(SPI1, SPI_NSSInternalSoft_Set);
    SPI_Cmd(SPI1, ENABLE);
}

void SPI1_TransferDMA(uint8_t *txData, uint8_t *rxData, uint16_t length)
{
    DMA_InitTypeDef DMA_InitStructure;
    uint32_t txMemoryAddr;
    uint32_t rxMemoryAddr;

    if (length == 0U) {
        return;
    }

    while ((SPI1->SR & SPI_I2S_FLAG_BSY) != RESET);
    if ((SPI1->SR & SPI_I2S_FLAG_RXNE) != RESET) {
        (void)SPI1->DR;
    }

    s_SPI1_DmaDummyTx = 0xFF;
    s_SPI1_DmaDummyRx = 0x00;
    txMemoryAddr = (txData != 0) ? (uint32_t)txData : (uint32_t)&s_SPI1_DmaDummyTx;
    rxMemoryAddr = (rxData != 0) ? (uint32_t)rxData : (uint32_t)&s_SPI1_DmaDummyRx;

    DMA_Cmd(SPI1_DMA_RX_CHANNEL, DISABLE);
    DMA_Cmd(SPI1_DMA_TX_CHANNEL, DISABLE);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Rx | SPI_I2S_DMAReq_Tx, DISABLE);
    DMA_ClearFlag(SPI1_DMA_RX_ALL_FLAGS | SPI1_DMA_TX_ALL_FLAGS);

    DMA_InitStructure.DMA_PeripheralBaseAddr = (uint32_t)&SPI1->DR;
    DMA_InitStructure.DMA_MemoryBaseAddr = rxMemoryAddr;
    DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralSRC;
    DMA_InitStructure.DMA_BufferSize = length;
    DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    DMA_InitStructure.DMA_MemoryInc = (rxData != 0) ? DMA_MemoryInc_Enable : DMA_MemoryInc_Disable;
    DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;
    DMA_InitStructure.DMA_Mode = DMA_Mode_Normal;
    DMA_InitStructure.DMA_Priority = DMA_Priority_High;
    DMA_InitStructure.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(SPI1_DMA_RX_CHANNEL, &DMA_InitStructure);

    DMA_InitStructure.DMA_MemoryBaseAddr = txMemoryAddr;
    DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralDST;
    DMA_InitStructure.DMA_MemoryInc = (txData != 0) ? DMA_MemoryInc_Enable : DMA_MemoryInc_Disable;
    DMA_InitStructure.DMA_Priority = DMA_Priority_Medium;
    DMA_Init(SPI1_DMA_TX_CHANNEL, &DMA_InitStructure);

    DMA_Cmd(SPI1_DMA_RX_CHANNEL, ENABLE);
    DMA_Cmd(SPI1_DMA_TX_CHANNEL, ENABLE);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Rx | SPI_I2S_DMAReq_Tx, ENABLE);

    while (DMA_GetFlagStatus(SPI1_DMA_RX_TC_FLAG) == RESET);
    while (DMA_GetFlagStatus(SPI1_DMA_TX_TC_FLAG) == RESET);
    while ((SPI1->SR & SPI_I2S_FLAG_BSY) != RESET);

    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Rx | SPI_I2S_DMAReq_Tx, DISABLE);
    DMA_Cmd(SPI1_DMA_RX_CHANNEL, DISABLE);
    DMA_Cmd(SPI1_DMA_TX_CHANNEL, DISABLE);
    DMA_ClearFlag(SPI1_DMA_RX_ALL_FLAGS | SPI1_DMA_TX_ALL_FLAGS);
}

/*SPI1数据收发函数*/
/**
  * 函    数：SPI1交换一个字节
  * 参    数：Byte 要发送的字节
  * 返 回 值：SPI1同时接收到的字节
  */
u8 SPI1_WriteByte(u8 Byte)
{
/* TXE=1 表示发送缓冲区空，可以写 DR；直接读 SR 是 volatile 外设访问，结果会随硬件变化。 */
    while ((SPI1->SR & SPI_I2S_FLAG_TXE) == RESET);
    SPI1->DR = Byte;

    /* SPI 全双工发送时会同时移入 1 字节，必须等 RXNE=1 后读 DR，否则会丢失本次返回值。 */
    while ((SPI1->SR & SPI_I2S_FLAG_RXNE) == RESET);

    /* BSY=0 说明移位寄存器也空了，此时再释放 CS/CSN，不会截断最后一个时钟。 */
    while ((SPI1->SR & SPI_I2S_FLAG_BSY) != RESET);

    return (u8)SPI1->DR;
}
