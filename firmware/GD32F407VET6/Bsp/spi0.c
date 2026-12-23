/*!
    \file    spi0.c
    \brief   SPI0 controller driver

    \version 2026-02-12, V3.3.3, demo for GD32F4xx
*/


#include "spi0.h"

/**
 * @brief  初始化TF卡使用的SPI0并保持低速时钟
 * @param  无
 * @retval None
 */
void SPI0_Init(void)
{
    spi_parameter_struct spi_init_struct; // SPI0初始化参数，无量纲

    /* 使能时钟 */
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_SPI0);
    spi_disable(SPI0); // TF与Flash先后初始化时，禁止在SPI使能状态修改参数

    /* 配置 SPI0 复用引脚 PA5/PA6/PA7 -> AF5 */
    gpio_af_set(GPIOA, GPIO_AF_5, GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7);
    gpio_mode_set(GPIOA, GPIO_MODE_AF, GPIO_PUPD_NONE, GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7);
    gpio_output_options_set(GPIOA, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ,
                            GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7);

    /* 配置SPI0参数，初始化阶段保持在400 kHz以下 */
    spi_struct_para_init(&spi_init_struct);
    spi_init_struct.trans_mode           = SPI_TRANSMODE_FULLDUPLEX;    // 全双工
    spi_init_struct.device_mode          = SPI_MASTER;                  // 主模式
    spi_init_struct.frame_size           = SPI_FRAMESIZE_8BIT;          // 8位数据帧
    spi_init_struct.clock_polarity_phase = SPI_CK_PL_LOW_PH_1EDGE;     // 模式0：空闲低电平，第1个边沿采样
    spi_init_struct.nss                  = SPI_NSS_SOFT;                // 软件控制片选
    spi_init_struct.prescale             = SPI_PSC_256;                  // 84 MHz/256，约328 kHz
    spi_init_struct.endian               = SPI_ENDIAN_MSB;              // MSB先发
    spi_init(SPI0, &spi_init_struct);
    spi_nss_internal_high(SPI0);

    /* 使能 SPI0 */
    spi_enable(SPI0);
}

/**
 * @brief  在所有设备片选释放且总线空闲时配置SPI0模式0和软件NSS
 * @param  prescale SPI_PSC_2、SPI_PSC_4、SPI_PSC_8、SPI_PSC_16、SPI_PSC_32、SPI_PSC_64、SPI_PSC_128或SPI_PSC_256，无量纲
 * @retval None
 */
void SPI0_SetClock(uint32_t prescale)
{
    spi_parameter_struct spi_init_struct; // 模式0和分频配置参数，无量纲

    /* 切换 SPI0 分频系数，切换前必须先禁用 SPI0 */
    spi_disable(SPI0);

    /* 重新配置参数（仅修改分频，其余保持不变） */
    spi_struct_para_init(&spi_init_struct);
    spi_init_struct.trans_mode           = SPI_TRANSMODE_FULLDUPLEX;
    spi_init_struct.device_mode          = SPI_MASTER;
    spi_init_struct.frame_size           = SPI_FRAMESIZE_8BIT;
    spi_init_struct.clock_polarity_phase = SPI_CK_PL_LOW_PH_1EDGE;
    spi_init_struct.nss                  = SPI_NSS_SOFT;
    spi_init_struct.prescale             = prescale;
    spi_init_struct.endian               = SPI_ENDIAN_MSB;
    spi_init(SPI0, &spi_init_struct);
    spi_nss_internal_high(SPI0);

    /* 重新使能 SPI0 */
    spi_enable(SPI0);
}

/*
 * SPI0发送并接收一个字节（全双工）
 * 发送 tx_data 的同时，返回从 MISO 接收到的数据
 */
uint8_t SPI0_TransmitReceive(uint8_t tx_data)
{
    uint8_t rx_data;

    /* 等待发送缓冲区为空 */
    while (RESET == spi_i2s_flag_get(SPI0, SPI_FLAG_TBE));

    spi_i2s_data_transmit(SPI0, tx_data);

    /* 等待接收缓冲区非空 */
    while (RESET == spi_i2s_flag_get(SPI0, SPI_FLAG_RBNE));

    rx_data = spi_i2s_data_receive(SPI0);

    return rx_data;
}

/*
 * SPI0 批量收发数据（同时发送和接收）
 */
void SPI0_TransmitReceiveBuffer(uint8_t *tx_buf, uint8_t *rx_buf, uint16_t len)
{
    while (len--)
    {
        *rx_buf++ = SPI0_TransmitReceive(*tx_buf++);
    }
}
