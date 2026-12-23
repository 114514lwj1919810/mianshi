/** @file LCD.h @brief LCD 绘图和文本显示接口，坐标单位为像素，颜色为 RGB565。 */

#ifndef __LCD_H
#define __LCD_H

#include "stm32f10x.h"


/*LCD物理分辨率*/
#define LCD_RAW_WIDTH   240
#define LCD_RAW_HEIGHT  320







/*LCD显示方向*/
#define LCD_DIR_0       0
#define LCD_DIR_CW90    1
#define LCD_DIR_180     2
#define LCD_DIR_CCW90   3


#define LCD_DEFAULT_DIR LCD_DIR_CCW90
#define USE_HORIZONTAL  LCD_DEFAULT_DIR

/*LCD运行参数*/
typedef struct
{
    uint16_t width;       
    uint16_t height;      
    uint8_t  dir;         
    uint8_t  madctl;      
    uint16_t textColor;   
    uint16_t backColor;   
} LCD_DeviceTypeDef;

extern LCD_DeviceTypeDef lcddev;


#define LCD_WIDTH   (lcddev.width)
#define LCD_HEIGHT  (lcddev.height)







/*LCD控制引脚*/
#define LCD_CS_PIN      GPIO_Pin_1
#define LCD_RS_PIN      GPIO_Pin_2
#define LCD_RST_PIN     GPIO_Pin_10

#define LCD_CS_GPIO     GPIOA
#define LCD_RS_GPIO     GPIOA
#define LCD_RST_GPIO    GPIOB

#define LCD_CS_SET      GPIOA->BSRR = LCD_CS_PIN
#define LCD_CS_CLR      GPIOA->BRR  = LCD_CS_PIN
#define LCD_RS_SET      GPIOA->BSRR = LCD_RS_PIN
#define LCD_RS_CLR      GPIOA->BRR  = LCD_RS_PIN

#define LCD_RST_SET     GPIOB->BSRR = LCD_RST_PIN
#define LCD_RST_CLR     GPIOB->BRR  = LCD_RST_PIN
#define LCD_LED_ON      do{}while(0)
#define LCD_LED_OFF     do{}while(0)

/*常用RGB565颜色*/
#define WHITE       0xFFFF
#define BLACK       0x0000
#define BLUE        0x001F
#define RED         0xF800
#define GREEN       0x07E0
#define CYAN        0x07FF
#define MAGENTA     0xF81F
#define YELLOW      0xFFE0
#define GRAY        0x8430
#define BROWN       0xBC40
#define BRRED       0xFC07
#define DARKBLUE    0x01CF
#define LIGHTBLUE   0x7D7C
#define GRAYBLUE    0x5458
#define LIGHTGREEN  0x841F
#define LGRAY       0xC618
#define LGRAYBLUE   0xA651
#define LBBLUE      0x2B12


#define LCD_FONT32_WIDTH   32U
#define LCD_FONT32_HEIGHT  32U

/*LCD初始化及基础绘图接口*/
void LCD_Init(void);
void LCD_Clear(uint16_t color);
void LCD_SetWindow(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color);
void LCD_FastDrawPoint(uint16_t x, uint16_t y, uint16_t color);
void LCD_HLine(uint16_t x, uint16_t y, uint16_t len, uint16_t color);
void LCD_VLine(uint16_t x, uint16_t y, uint16_t len, uint16_t color);
void LCD_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
/*LCD字符、字符串及中文显示接口*/
void LCD_ShowChar(uint16_t x, uint16_t y, char ch, uint16_t color, uint16_t bg);
void LCD_ShowValue32(uint16_t x, uint16_t y, const char *text, uint16_t cellWidth,
                     uint16_t fg, uint16_t bg);
void LCD_ShowString(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg);
void LCD_ShowChinese(uint16_t x, uint16_t y, const uint8_t *chinese, uint16_t color, uint16_t bg);



void LCD_ShowChar32(uint16_t x, uint16_t y, char ch,
                    uint16_t color, uint16_t bg);
void LCD_ShowString32(uint16_t x, uint16_t y, const char *str,
                      uint16_t color, uint16_t bg);
uint16_t LCD_GetStringPixelWidth32(const char *str);
void LCD_ShowString32Easy(uint16_t x, uint16_t y, const char *str);
void LCD_ShowChinese32(uint16_t x, uint16_t y, const uint8_t *chinese,
                       uint16_t color, uint16_t bg);






uint16_t LCD_GetTextPixelWidth32(const char *text);
void LCD_ShowText32(uint16_t x, uint16_t y, const char *text,
                    uint16_t color, uint16_t bg);
void LCD_Show(uint16_t x, uint16_t y, const char *text);


void LCD_direction(uint8_t direction);
void LCD_SetDirection(uint8_t direction);
uint16_t LCD_GetWidth(void);
uint16_t LCD_GetHeight(void);
void LCD_SetTextColor(uint16_t color);
void LCD_SetBackColor(uint16_t color);
void LCD_SetColors(uint16_t textColor, uint16_t backColor);


void LCD_ShowStringEasy(uint16_t x, uint16_t y, const char *str);
void LCD_ShowStringAuto(uint16_t x, uint16_t y, uint16_t w,
                        const char *str, uint16_t *offset);





uint16_t LCD_GetStringPixelWidth(const char *str);
void LCD_ShowStringScrollStep(uint16_t x, uint16_t y, uint16_t w,
                              const char *str, uint16_t color, uint16_t bg,
                              uint16_t *offset);
void LCD_ShowStringScrollEasy(uint16_t x, uint16_t y, uint16_t w,
                              const char *str, uint16_t *offset);

#endif
