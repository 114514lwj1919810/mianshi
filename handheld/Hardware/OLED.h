/** @file OLED.h @brief OLED 初始化、清屏和文本显示接口。 */

#ifndef __OLED_H
#define __OLED_H

/*OLED基础控制接口*/
void OLED_Init(void);
void OLED_Clear(void);
/*OLED字符与数字显示接口*/
void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char);
void OLED_ShowString(uint8_t Line, uint8_t Column, char *String);
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length);
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);

#endif
