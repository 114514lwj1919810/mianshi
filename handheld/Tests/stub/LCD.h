#ifndef __LCD_STUB_H
#define __LCD_STUB_H
#include <stdint.h>
#define LCD_WIDTH 320
#define LCD_HEIGHT 240
#define LCD_FONT32_HEIGHT 32
#define WHITE 0xFFFF
#define BLACK 0x0000
#define BLUE 0x001F
#define RED 0xF800
#define GREEN 0x07E0
#define YELLOW 0xFFE0
#define GRAY 0x8430
#define LGRAY 0xC618
void LCD_Clear(uint16_t color);
void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void LCD_ShowText32(uint16_t x, uint16_t y, const char *text,
                    uint16_t foreground, uint16_t background);
void LCD_ShowValue32(uint16_t x, uint16_t y, const char *text, uint16_t cellWidth,
                     uint16_t fg, uint16_t bg);
void LCD_ShowString(uint16_t x, uint16_t y, const char *text,
                    uint16_t foreground, uint16_t background);
uint16_t LCD_GetTextPixelWidth32(const char *text);
#endif