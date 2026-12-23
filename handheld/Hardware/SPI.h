/** @file spi.h @brief SPI1 初始化和单字节全双工传输接口，供 LCD 与 nRF24L01 共用。 */

#ifndef _SPI_H_
#define _SPI_H_
#include "stm32f10x.h"

/*SPI1初始化及全双工字节交换接口*/
void SPI1_Init(void);
u8 SPI1_WriteByte(u8 Byte);
void SPI1_TransferDMA(uint8_t *txData, uint8_t *rxData, uint16_t length);

#endif
