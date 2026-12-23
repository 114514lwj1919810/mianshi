/*!
    \file    spi0.h
    \brief   the header file of SPI0  driver
*/

#ifndef SPI0_H
#define SPI0_H

#include <stdint.h>
#include "gd32f4xx.h"

/*
 * NRF24L01和SD卡都支持SPI Mode0（CPOL=0, CPHA=0），两者共用同一套 SPI控制器。
 * NRF24L01最高支持10MHz，但超过8MHz误码率明显上升，建议2~4MHz。
 * SD卡识别阶段需要低速（≤400kHz），初始化完成后再切到高速。
 * |--------|-----------------|-------------|--------|
 * | 信号    | GD32F407引脚 | NRF24L01  | SD卡  |
 * |--------|-----------------|-------------|--------|
 * | SCK    | PA5 (AF5)        | SCK           | CLK     |
 * | MISO | PA6 (AF5)        | MISO         | MISO  |
 * | MOSI | PA7 (AF5)        | MOSI         | MOSI  |
 * | CS     | PE8 (GPIO)       | ——            | CSN    |
 * | CS     | PC4 (GPIO)       | CSN           | ——     |
 * | CE     | PC5 (GPIO)       | CEN           | ——     |
 * |-------|------------------|-------------|--------|
 * W25Q128与上述设备共用PA5/PA6/PA7，独立片选为PB0；一次只允许选中一个设备。
 */

/**
 * @brief  初始化TF卡使用的SPI0并保持低速时钟
 * @param  无
 * @retval None
 */
void SPI0_Init(void);
void SPI0_SetClock(uint32_t prescale);
uint8_t SPI0_TransmitReceive(uint8_t tx_data);
void SPI0_TransmitReceiveBuffer(uint8_t *tx_buf, uint8_t *rx_buf, uint16_t len);

#endif /* SPI0_H */
