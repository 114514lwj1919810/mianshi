/**
 * @file LCD.c
 * @brief STM32F103 彩屏显示驱动和字符/中文绘制函数。
 *
 * 模块角色：封装 LCD 控制器命令、数据写入、地址窗口设置、清屏、画点、画线、矩形填充和文本显示。
 * 硬件资源：LCD 与 nRF24L01 共用 SPI1，使用独立 CS/DC/RST/BL 等 GPIO 区分命令和数据。
 * 数据格式：颜色采用 RGB565，写入 LCD 时高字节在前、低字节在后，符合常见 ST77xx/ILI 系列控制器时序。
 * 注意事项：显示刷新会占用较长 SPI 时间，主循环中应避免一次性大面积刷新影响无线协议轮询。
 */
#include "LCD.h"
#include "LCD_Font.h"
#include "Chinese_Font.h"
#include "Delay.h"

#define LCD_DMA_BLOCK_PIXELS 128U
#define LCD_DMA_BLOCK_BYTES  (LCD_DMA_BLOCK_PIXELS * 2U)

static uint8_t lcdDmaColorBuf[LCD_DMA_BLOCK_BYTES];
static uint8_t lcdDmaRxDummy;

LCD_DeviceTypeDef lcddev = {
    LCD_RAW_WIDTH,
    LCD_RAW_HEIGHT,
    LCD_DEFAULT_DIR,
    0x48,
    BLACK,
    WHITE
};


/*LCD底层SPI读写函数*/
/**
  * 函    数：LCD通过SPI1交换一个字节
  * 参    数：txData 要发送的字节
  * 返 回 值：SPI1同时接收到的字节
  */
static uint8_t LCD_SPI1_ReadWriteByte(uint8_t txData)
{
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_TXE) == RESET);
    SPI_I2S_SendData(SPI1, txData);
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) == RESET);
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_BSY) != RESET);
    return (uint8_t)SPI_I2S_ReceiveData(SPI1);
}

/**
  * 函    数：选中LCD
  * 参    数：无
  * 返 回 值：无
  */
static void LCD_Select(void)
{
LCD_CS_CLR;
}

/**
  * 函    数：取消选中LCD
  * 参    数：无
  * 返 回 值：无
  */
static void LCD_Unselect(void)
{
LCD_CS_SET;
}

/**
  * 函    数：LCD写命令
  * 参    数：cmd 要写入的命令
  * 返 回 值：无
  */
static void LCD_WriteCmd(uint8_t cmd)
{
LCD_RS_CLR;
    LCD_Select();
    LCD_SPI1_ReadWriteByte(cmd);
    LCD_Unselect();
}

/**
  * 函    数：LCD写8位数据
  * 参    数：data 要写入的8位数据
  * 返 回 值：无
  */
static void LCD_WriteData8(uint8_t data)
{
LCD_RS_SET;
    LCD_Select();
    LCD_SPI1_ReadWriteByte(data);
    LCD_Unselect();
}

/**
  * 函    数：LCD写16位数据
  * 参    数：data 要写入的16位数据
  * 返 回 值：无
  */
static void LCD_WriteData16(uint16_t data)
{
LCD_RS_SET;
    LCD_Select();
    LCD_SPI1_ReadWriteByte((uint8_t)(data >> 8));
    LCD_SPI1_ReadWriteByte((uint8_t)(data & 0xFF));
    LCD_Unselect();
}

/**
  * 函    数：LCD连续写16位数据
  * 参    数：data 要连续写入的16位数据
  * 返 回 值：无
  */
static void LCD_WriteData16_NoCS(uint16_t data)
{
    LCD_SPI1_ReadWriteByte((uint8_t)(data >> 8));
    LCD_SPI1_ReadWriteByte((uint8_t)(data & 0xFF));
}

static void LCD_SPI1_ClearRx(void)
{
    volatile uint16_t dummy;

    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) != RESET) {
        dummy = SPI_I2S_ReceiveData(SPI1);
    }
    dummy = SPI1->SR;
    (void)dummy;
}

static void LCD_SPI1_WriteBytes_DMA_Blocking(const uint8_t *buffer, uint16_t length)
{
    DMA_InitTypeDef dmaInit;

    if (length == 0U) {
        return;
    }

    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_BSY) != RESET);
    LCD_SPI1_ClearRx();

    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Tx | SPI_I2S_DMAReq_Rx, DISABLE);
    DMA_Cmd(DMA1_Channel2, DISABLE);
    DMA_Cmd(DMA1_Channel3, DISABLE);
    DMA_DeInit(DMA1_Channel2);
    DMA_DeInit(DMA1_Channel3);
    DMA_ClearFlag(DMA1_FLAG_GL2 | DMA1_FLAG_GL3);

    dmaInit.DMA_PeripheralBaseAddr = (uint32_t)&SPI1->DR;
    dmaInit.DMA_MemoryBaseAddr = (uint32_t)&lcdDmaRxDummy;
    dmaInit.DMA_DIR = DMA_DIR_PeripheralSRC;
    dmaInit.DMA_BufferSize = length;
    dmaInit.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    dmaInit.DMA_MemoryInc = DMA_MemoryInc_Disable;
    dmaInit.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    dmaInit.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;
    dmaInit.DMA_Mode = DMA_Mode_Normal;
    dmaInit.DMA_Priority = DMA_Priority_High;
    dmaInit.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(DMA1_Channel2, &dmaInit);

    dmaInit.DMA_MemoryBaseAddr = (uint32_t)buffer;
    dmaInit.DMA_DIR = DMA_DIR_PeripheralDST;
    dmaInit.DMA_MemoryInc = DMA_MemoryInc_Enable;
    DMA_Init(DMA1_Channel3, &dmaInit);

    DMA_Cmd(DMA1_Channel2, ENABLE);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Rx, ENABLE);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Tx, ENABLE);
    DMA_Cmd(DMA1_Channel3, ENABLE);

    while (DMA_GetFlagStatus(DMA1_FLAG_TC3) == RESET);
    while (DMA_GetFlagStatus(DMA1_FLAG_TC2) == RESET);
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_BSY) != RESET);

    DMA_Cmd(DMA1_Channel3, DISABLE);
    DMA_Cmd(DMA1_Channel2, DISABLE);
    SPI_I2S_DMACmd(SPI1, SPI_I2S_DMAReq_Tx | SPI_I2S_DMAReq_Rx, DISABLE);
    DMA_ClearFlag(DMA1_FLAG_GL2 | DMA1_FLAG_GL3);
    LCD_SPI1_ClearRx();
}

static void LCD_WriteColorRepeat_DMA(uint16_t color, uint32_t pixels)
{
    uint16_t i;
    uint8_t high;
    uint8_t low;

    if (pixels == 0U) {
        return;
    }

    high = (uint8_t)(color >> 8);
    low = (uint8_t)(color & 0xFF);

    for (i = 0U; i < LCD_DMA_BLOCK_PIXELS; i++) {
        lcdDmaColorBuf[i * 2U] = high;
        lcdDmaColorBuf[i * 2U + 1U] = low;
    }

    while (pixels > 0U) {
        uint16_t chunkPixels;

        if (pixels > LCD_DMA_BLOCK_PIXELS) {
            chunkPixels = LCD_DMA_BLOCK_PIXELS;
        } else {
            chunkPixels = (uint16_t)pixels;
        }

        LCD_SPI1_WriteBytes_DMA_Blocking(lcdDmaColorBuf, (uint16_t)(chunkPixels * 2U));
        pixels -= chunkPixels;
    }
}

/**
  * 函    数：LCD写8位寄存器
  * 参    数：reg 寄存器地址
  *           value 要写入的8位数据
  * 返 回 值：无
  */
static void LCD_WriteReg8(uint8_t reg, uint8_t value)
{
    LCD_WriteCmd(reg);
    LCD_WriteData8(value);
}

/*LCD硬件与控制器初始化*/
/**
  * 函    数：LCD GPIO及SPI初始化
  * 参    数：无
  * 返 回 值：无
  */
static void LCD_GPIO_SPI_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    SPI_InitTypeDef  SPI_InitStructure;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_SPI1, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

    
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_5 | GPIO_Pin_7;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    
    GPIO_InitStructure.GPIO_Pin = LCD_CS_PIN | LCD_RS_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    LCD_CS_SET;
    LCD_RS_SET;

    SPI_I2S_DeInit(SPI1);

    SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStructure.SPI_Mode = SPI_Mode_Master;
    SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStructure.SPI_CPOL = SPI_CPOL_Low;
    SPI_InitStructure.SPI_CPHA = SPI_CPHA_1Edge;
    SPI_InitStructure.SPI_NSS = SPI_NSS_Soft;
    SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_8; 
    SPI_InitStructure.SPI_FirstBit = SPI_FirstBit_MSB;
    SPI_InitStructure.SPI_CRCPolynomial = 7;
    SPI_Init(SPI1, &SPI_InitStructure);
    SPI_NSSInternalSoftwareConfig(SPI1, SPI_NSSInternalSoft_Set);
    SPI_Cmd(SPI1, ENABLE);
	
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_10;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStructure);
}

/**
  * 函    数：LCD初始化
  * 参    数：无
  * 返 回 值：无
  */
void LCD_Init(void)
{
    LCD_GPIO_SPI_Init();
	GPIO_ResetBits(GPIOB, GPIO_Pin_10);
	Delay_ms(50);
	GPIO_SetBits(GPIOB, GPIO_Pin_10);
	Delay_ms(50);

    


    Delay_ms(300);

    LCD_WriteCmd(0x01);     
    Delay_ms(150);
    LCD_WriteCmd(0x11);     
    Delay_ms(150);

    LCD_direction(LCD_DEFAULT_DIR);   
    LCD_WriteReg8(0x3A, 0x55);        

    LCD_WriteCmd(0xB1);
    LCD_WriteData8(0x00);
    LCD_WriteData8(0x1F);

    LCD_WriteCmd(0xB6);
    LCD_WriteData8(0x0A);
    LCD_WriteData8(0x82);

    LCD_WriteCmd(0xC0);
    LCD_WriteData8(0x23);
    LCD_WriteCmd(0xC1);
    LCD_WriteData8(0x10);
    LCD_WriteCmd(0xC5);
    LCD_WriteData8(0x3E);
    LCD_WriteData8(0x28);
    LCD_WriteCmd(0xC7);
    LCD_WriteData8(0x86);

    LCD_WriteCmd(0xB5);
    LCD_WriteData8(0x00);
    LCD_WriteData8(0x1B);

    LCD_WriteCmd(0xF2);
    LCD_WriteData8(0x00);

    LCD_WriteCmd(0xE0);
    LCD_WriteData8(0x0F);
    LCD_WriteData8(0x29);
    LCD_WriteData8(0x24);
    LCD_WriteData8(0x0C);
    LCD_WriteData8(0x0E);
    LCD_WriteData8(0x09);
    LCD_WriteData8(0x4E);
    LCD_WriteData8(0x78);
    LCD_WriteData8(0x3C);
    LCD_WriteData8(0x09);
    LCD_WriteData8(0x13);
    LCD_WriteData8(0x05);
    LCD_WriteData8(0x17);
    LCD_WriteData8(0x11);
    LCD_WriteData8(0x00);

    LCD_WriteCmd(0xE1);
    LCD_WriteData8(0x00);
    LCD_WriteData8(0x16);
    LCD_WriteData8(0x1C);
    LCD_WriteData8(0x05);
    LCD_WriteData8(0x11);
    LCD_WriteData8(0x07);
    LCD_WriteData8(0x31);
    LCD_WriteData8(0x33);
    LCD_WriteData8(0x42);
    LCD_WriteData8(0x05);
    LCD_WriteData8(0x0C);
    LCD_WriteData8(0x0A);
    LCD_WriteData8(0x28);
    LCD_WriteData8(0x2F);
    LCD_WriteData8(0x0F);

    LCD_WriteCmd(0x29);     
    Delay_ms(50);

    LCD_Clear(WHITE);
}


/*LCD方向与颜色参数设置*/
/**
  * 函    数：设置LCD显示方向
  * 参    数：direction 显示方向，可选LCD_DIR_0、LCD_DIR_CW90、LCD_DIR_180或LCD_DIR_CCW90
  * 返 回 值：无
  */
void LCD_direction(uint8_t direction)
{
    lcddev.dir = direction & 0x03;

    switch (lcddev.dir) {
    case LCD_DIR_0:
        lcddev.width = LCD_RAW_WIDTH;
        lcddev.height = LCD_RAW_HEIGHT;
        lcddev.madctl = 0x48;      
        break;

    case LCD_DIR_CW90:
        lcddev.width = LCD_RAW_HEIGHT;
        lcddev.height = LCD_RAW_WIDTH;
        lcddev.madctl = 0x28;      
        break;

    case LCD_DIR_180:
        lcddev.width = LCD_RAW_WIDTH;
        lcddev.height = LCD_RAW_HEIGHT;
        lcddev.madctl = 0x88;      
        break;

    case LCD_DIR_CCW90:
    default:
        lcddev.width = LCD_RAW_HEIGHT;
        lcddev.height = LCD_RAW_WIDTH;
        lcddev.madctl = 0xE8;      
        break;
    }

    LCD_WriteReg8(0x36, lcddev.madctl);
}

/**
  * 函    数：设置LCD显示方向
  * 参    数：direction 显示方向
  * 返 回 值：无
  */
void LCD_SetDirection(uint8_t direction)
{
    LCD_direction(direction);
}

/**
  * 函    数：获取LCD当前宽度
  * 参    数：无
  * 返 回 值：LCD当前显示宽度，单位为像素
  */
uint16_t LCD_GetWidth(void)
{
    return lcddev.width;
}

/**
  * 函    数：获取LCD当前高度
  * 参    数：无
  * 返 回 值：LCD当前显示高度，单位为像素
  */
uint16_t LCD_GetHeight(void)
{
    return lcddev.height;
}

/**
  * 函    数：设置LCD文字颜色
  * 参    数：color 文字颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_SetTextColor(uint16_t color)
{
    lcddev.textColor = color;
}

/**
  * 函    数：设置LCD背景颜色
  * 参    数：color 背景颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_SetBackColor(uint16_t color)
{
    lcddev.backColor = color;
}

/**
  * 函    数：同时设置LCD文字和背景颜色
  * 参    数：textColor 文字颜色，RGB565格式
  *           backColor 背景颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_SetColors(uint16_t textColor, uint16_t backColor)
{
    lcddev.textColor = textColor;
    lcddev.backColor = backColor;
}

/*LCD基础绘图函数*/
/**
  * 函    数：设置LCD显示窗口
  * 参    数：x1 窗口左上角横坐标
  *           y1 窗口左上角纵坐标
  *           x2 窗口右下角横坐标
  *           y2 窗口右下角纵坐标
  * 返 回 值：无
  */
void LCD_SetWindow(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
LCD_WriteCmd(0x2A);
    LCD_WriteData16(x1);
    LCD_WriteData16(x2);

    LCD_WriteCmd(0x2B);
    LCD_WriteData16(y1);
    LCD_WriteData16(y2);

    LCD_WriteCmd(0x2C);
}

/**
  * 函    数：LCD清屏
  * 参    数：color 清屏颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_Clear(uint16_t color)
{
uint32_t total;

    total = (uint32_t)LCD_WIDTH * LCD_HEIGHT;
    LCD_SetWindow(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1);

    LCD_RS_SET;
    LCD_Select();
    LCD_WriteColorRepeat_DMA(color, total);
    LCD_Unselect();
}

/**
  * 函    数：LCD绘制一个像素点
  * 参    数：x 横坐标
  *           y 纵坐标
  *           color 像素颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color)
{
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }
    LCD_SetWindow(x, y, x, y);
    LCD_WriteData16(color);
}

/**
  * 函    数：LCD快速绘制一个像素点
  * 参    数：x 横坐标
  *           y 纵坐标
  *           color 像素颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_FastDrawPoint(uint16_t x, uint16_t y, uint16_t color)
{
    (void)x;
    (void)y;
    LCD_WriteData16_NoCS(color);
}

/**
  * 函    数：LCD绘制水平线
  * 参    数：x 起点横坐标
  *           y 起点纵坐标
  *           len 水平线长度
  *           color 线条颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_HLine(uint16_t x, uint16_t y, uint16_t len, uint16_t color)
{
    if (len == 0 || x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }
    if ((uint32_t)x + len - 1 >= LCD_WIDTH) {
        len = LCD_WIDTH - x;
    }

    LCD_SetWindow(x, y, x + len - 1, y);
    LCD_RS_SET;
    LCD_Select();
    LCD_WriteColorRepeat_DMA(color, len);
    LCD_Unselect();
}

/**
  * 函    数：LCD绘制垂直线
  * 参    数：x 起点横坐标
  *           y 起点纵坐标
  *           len 垂直线长度
  *           color 线条颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_VLine(uint16_t x, uint16_t y, uint16_t len, uint16_t color)
{
    if (len == 0 || x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }
    if ((uint32_t)y + len - 1 >= LCD_HEIGHT) {
        len = LCD_HEIGHT - y;
    }

    LCD_SetWindow(x, y, x, y + len - 1);
    LCD_RS_SET;
    LCD_Select();
    LCD_WriteColorRepeat_DMA(color, len);
    LCD_Unselect();
}

/**
  * 函    数：LCD绘制矩形边框
  * 参    数：x 矩形左上角横坐标
  *           y 矩形左上角纵坐标
  *           w 矩形宽度
  *           h 矩形高度
  *           color 边框颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    if (w == 0 || h == 0) {
        return;
    }
    LCD_HLine(x, y, w, color);
    LCD_HLine(x, y + h - 1, w, color);
    LCD_VLine(x, y, h, color);
    LCD_VLine(x + w - 1, y, h, color);
}

/**
  * 函    数：LCD填充矩形区域
  * 参    数：x 矩形左上角横坐标
  *           y 矩形左上角纵坐标
  *           w 矩形宽度
  *           h 矩形高度
  *           color 填充颜色，RGB565格式
  * 返 回 值：无
  */
void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint32_t count;

    if (w == 0 || h == 0 || x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }
    if ((uint32_t)x + w - 1 >= LCD_WIDTH) {
        w = LCD_WIDTH - x;
    }
    if ((uint32_t)y + h - 1 >= LCD_HEIGHT) {
        h = LCD_HEIGHT - y;
    }

    count = (uint32_t)w * h;
    LCD_SetWindow(x, y, x + w - 1, y + h - 1);

    LCD_RS_SET;
    LCD_Select();
    LCD_WriteColorRepeat_DMA(color, count);
    LCD_Unselect();
}










/*LCD英文字符显示函数*/
/**
  * 函    数：LCD显示一个32像素高字符
  * 参    数：x 字符左上角横坐标
  *           y 字符左上角纵坐标
  *           ch 要显示的ASCII字符
  *           color 文字颜色
  *           bg 背景颜色
  * 返 回 值：无
  */
void LCD_ShowValue32(uint16_t x, uint16_t y, const char *text, uint16_t cellWidth,
                     uint16_t fg, uint16_t bg)
{
    uint8_t col, row, mask[32];
    const uint8_t *glyph;
    if (!text || cellWidth < 8U || cellWidth > 32U || y + 32U > LCD_HEIGHT) return;
    /* Maintain 32-pixel height. Fit long ASCII values without wrapping. */
    for (col = 0; col < cellWidth; ++col)
        mask[col] = (uint8_t)(1U << ((col * 8U) / cellWidth));
    while (*text && x + cellWidth <= LCD_WIDTH) {
        unsigned char ch = (unsigned char)*text++;
        if (ch < ' ' || ch > '~') ch = ' ';
        glyph = asc2_1608[ch - ' '];
        LCD_SetWindow(x, y, x + cellWidth - 1U, y + 31U);
        LCD_RS_SET;
        LCD_Select();
        for (row = 0; row < 32U; ++row) {
            uint8_t bits = glyph[row / 2U];
            for (col = 0; col < cellWidth; ++col)
                LCD_WriteData16_NoCS((bits & mask[col]) ? fg : bg);
        }
        LCD_Unselect();
        x += cellWidth;
    }
}

void LCD_ShowChar32(uint16_t x, uint16_t y, char ch,
                    uint16_t color, uint16_t bg)
{
    uint8_t srcRow;
    uint8_t bit;
    uint8_t repeatX;
    uint8_t repeatY;
    uint8_t data;
    uint16_t pixelColor;
    uint16_t px;
    uint16_t py;
    const uint8_t *p;

    if (ch < ' ' || ch > '~') {
        ch = ' ';
    }
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }

    p = asc2_1608[ch - ' '];

    
    if (((uint32_t)x + LCD_FONT32_WIDTH) <= LCD_WIDTH &&
        ((uint32_t)y + LCD_FONT32_HEIGHT) <= LCD_HEIGHT) {
        LCD_SetWindow(x, y,
                      x + LCD_FONT32_WIDTH - 1,
                      y + LCD_FONT32_HEIGHT - 1);
        LCD_RS_SET;
        LCD_Select();

        for (srcRow = 0; srcRow < 16; srcRow++) {
            data = p[srcRow];
            for (repeatY = 0; repeatY < 2; repeatY++) {
                for (bit = 0; bit < 8; bit++) {
                    pixelColor = (data & (0x01U << bit)) ? color : bg;
                    for (repeatX = 0; repeatX < 4; repeatX++) {
                        LCD_WriteData16_NoCS(pixelColor);
                    }
                }
            }
        }

        LCD_Unselect();
        return;
    }

    
    for (srcRow = 0; srcRow < 16; srcRow++) {
        data = p[srcRow];
        for (repeatY = 0; repeatY < 2; repeatY++) {
            py = y + (uint16_t)srcRow * 2U + repeatY;
            if (py >= LCD_HEIGHT) {
                continue;
            }
            for (bit = 0; bit < 8; bit++) {
                pixelColor = (data & (0x01U << bit)) ? color : bg;
                for (repeatX = 0; repeatX < 4; repeatX++) {
                    px = x + (uint16_t)bit * 4U + repeatX;
                    if (px < LCD_WIDTH) {
                        LCD_DrawPoint(px, py, pixelColor);
                    }
                }
            }
        }
    }
}

/**
  * 函    数：LCD显示32像素高字符串
  * 参    数：x 字符串左上角横坐标
  *           y 字符串左上角纵坐标
  *           str 要显示的字符串
  *           color 文字颜色
  *           bg 背景颜色
  * 返 回 值：无
  */
void LCD_ShowString32(uint16_t x, uint16_t y, const char *str,
                      uint16_t color, uint16_t bg)
{
    if (str == 0) {
        return;
    }

    while (*str) {
        if ((uint32_t)x + LCD_FONT32_WIDTH > LCD_WIDTH) {
            x = 0;
            y += LCD_FONT32_HEIGHT;
        }
        if ((uint32_t)y + LCD_FONT32_HEIGHT > LCD_HEIGHT) {
            break;
        }

        LCD_ShowChar32(x, y, *str, color, bg);
        x += LCD_FONT32_WIDTH;
        str++;
    }
}

/**
  * 函    数：获取32像素高字符串宽度
  * 参    数：str 要计算宽度的字符串
  * 返 回 值：字符串显示宽度，单位为像素
  */
uint16_t LCD_GetStringPixelWidth32(const char *str)
{
    uint16_t width;

    width = 0;
    if (str == 0) {
        return 0;
    }

    while (*str) {
        width += LCD_FONT32_WIDTH;
        str++;
    }
    return width;
}

/**
  * 函    数：使用当前颜色显示32像素高字符串
  * 参    数：x 字符串左上角横坐标
  *           y 字符串左上角纵坐标
  *           str 要显示的字符串
  * 返 回 值：无
  */
void LCD_ShowString32Easy(uint16_t x, uint16_t y, const char *str)
{
    LCD_ShowString32(x, y, str, lcddev.textColor, lcddev.backColor);
}

/**
  * 函    数：LCD显示一个字符
  * 参    数：x 字符左上角横坐标
  *           y 字符左上角纵坐标
  *           ch 要显示的ASCII字符
  *           color 文字颜色
  *           bg 背景颜色
  * 返 回 值：无
  */
void LCD_ShowChar(uint16_t x, uint16_t y, char ch, uint16_t color, uint16_t bg)
{
    uint8_t row;
    uint8_t bit;
    uint8_t data;
    const uint8_t *p;

    if (ch < ' ' || ch > '~') {
        ch = ' ';
    }
    p = asc2_1608[ch - ' '];

    for (row = 0; row < 16; row++) {
        data = p[row];
        for (bit = 0; bit < 8; bit++) {
            if (data & (0x01 << bit)) {
                LCD_DrawPoint(x + bit, y + row, color);
            } else {
                LCD_DrawPoint(x + bit, y + row, bg);
            }
        }
    }
}

/**
  * 函    数：LCD显示字符串
  * 参    数：x 字符串左上角横坐标
  *           y 字符串左上角纵坐标
  *           str 要显示的字符串
  *           color 文字颜色
  *           bg 背景颜色
  * 返 回 值：无
  */
void LCD_ShowString(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg)
{
    while (*str) {
        LCD_ShowChar(x, y, *str, color, bg);
        x += 8;
        str++;
        if (x + 8 > LCD_WIDTH) {
            x = 0;
            y += 16;
        }
        if (y + 16 > LCD_HEIGHT) {
            break;
        }
    }
}


/**
  * 函    数：获取字符串像素宽度
  * 参    数：str 要计算宽度的字符串
  * 返 回 值：字符串显示宽度，单位为像素
  */
uint16_t LCD_GetStringPixelWidth(const char *str)
{
    uint16_t w;

    w = 0;
    if (str == 0) {
        return 0;
    }

    while (*str) {
        w += 8;
        str++;
    }
    return w;
}


/**
  * 函    数：使用当前颜色显示字符串
  * 参    数：x 字符串左上角横坐标
  *           y 字符串左上角纵坐标
  *           str 要显示的字符串
  * 返 回 值：无
  */
void LCD_ShowStringEasy(uint16_t x, uint16_t y, const char *str)
{
    LCD_ShowString(x, y, str, lcddev.textColor, lcddev.backColor);
}

/**
  * 函    数：使用当前颜色滚动显示字符串
  * 参    数：x 显示区域横坐标
  *           y 显示区域纵坐标
  *           w 显示区域宽度
  *           str 要滚动显示的字符串
  *           offset 滚动偏移量指针
  * 返 回 值：无
  */
void LCD_ShowStringScrollEasy(uint16_t x, uint16_t y, uint16_t w,
                              const char *str, uint16_t *offset)
{
    LCD_ShowStringScrollStep(x, y, w, str,
                             lcddev.textColor, lcddev.backColor,
                             offset);
}

/**
  * 函    数：自动选择静态或滚动方式显示字符串
  * 参    数：x 显示区域横坐标
  *           y 显示区域纵坐标
  *           w 显示区域宽度
  *           str 要显示的字符串
  *           offset 滚动偏移量指针
  * 返 回 值：无
  */
void LCD_ShowStringAuto(uint16_t x, uint16_t y, uint16_t w,
                        const char *str, uint16_t *offset)
{
    uint16_t textW;

    if (str == 0) {
        return;
    }
    if (w == 0 || x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }
    if ((uint32_t)x + w > LCD_WIDTH) {
        w = LCD_WIDTH - x;
    }

    textW = LCD_GetStringPixelWidth(str);
    if (textW <= w || offset == 0) {
        LCD_FillRect(x, y, w, 16, lcddev.backColor);
        LCD_ShowString(x, y, str, lcddev.textColor, lcddev.backColor);
        if (offset != 0) {
            *offset = 0;
        }
        return;
    }

    LCD_ShowStringScrollStep(x, y, w, str,
                             lcddev.textColor, lcddev.backColor,
                             offset);
}

/**
  * 函    数：在裁剪区域内显示一个字符
  * 参    数：x 字符横坐标，可为负值
  *           y 字符纵坐标
  *           ch 要显示的字符
  *           color 文字颜色
  *           bg 背景颜色
  *           clipX 裁剪区域起始横坐标
  *           clipW 裁剪区域宽度
  * 返 回 值：无
  */
static void LCD_ShowCharClip(int16_t x, uint16_t y, char ch,
                             uint16_t color, uint16_t bg,
                             uint16_t clipX, uint16_t clipW)
{
    uint8_t row;
    uint8_t bit;
    uint8_t data;
    uint16_t px;
    uint16_t py;
    const uint8_t *p;
    uint16_t clipRight;

    if (clipW == 0) {
        return;
    }
    if (ch < ' ' || ch > '~') {
        ch = ' ';
    }

    p = asc2_1608[ch - ' '];
    clipRight = clipX + clipW;
    if (clipRight > LCD_WIDTH) {
        clipRight = LCD_WIDTH;
    }

    for (row = 0; row < 16; row++) {
        py = y + row;
        if (py >= LCD_HEIGHT) {
            return;
        }

        data = p[row];
        for (bit = 0; bit < 8; bit++) {
            if ((x + bit) < 0) {
                continue;
            }

            px = (uint16_t)(x + bit);
            if (px < clipX || px >= clipRight || px >= LCD_WIDTH) {
                continue;
            }

            if (data & (0x01 << bit)) {
                LCD_DrawPoint(px, py, color);
            } else {
                LCD_DrawPoint(px, py, bg);
            }
        }
    }
}

/**
  * 函    数：执行一次字符串滚动显示
  * 参    数：x 显示区域横坐标
  *           y 显示区域纵坐标
  *           w 显示区域宽度
  *           str 要滚动显示的字符串
  *           color 文字颜色
  *           bg 背景颜色
  *           offset 滚动偏移量指针
  * 返 回 值：无
  */
void LCD_ShowStringScrollStep(uint16_t x, uint16_t y, uint16_t w,
                              const char *str, uint16_t color, uint16_t bg,
                              uint16_t *offset)
{
uint16_t textW;
    uint16_t total;
    uint16_t i;
    int16_t drawX;

    if (str == 0 || offset == 0 || w == 0) {
        return;
    }
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }
    if ((uint32_t)x + w > LCD_WIDTH) {
        w = LCD_WIDTH - x;
    }

    textW = LCD_GetStringPixelWidth(str);

    
    LCD_FillRect(x, y, w, 16, bg);

    if (textW <= w) {
        LCD_ShowString(x, y, str, color, bg);
        *offset = 0;
        return;
    }

    
    drawX = (int16_t)x + (int16_t)w - (int16_t)(*offset);

    i = 0;
    while (str[i]) {
        int16_t cx;

        cx = drawX + (int16_t)(i * 8);
        if (cx >= (int16_t)(x + w)) {
            break;
        }
        if ((cx + 8) > (int16_t)x) {
            LCD_ShowCharClip(cx, y, str[i], color, bg, x, w);
        }
        i++;
    }

    total = textW + w + 16;
    (*offset)++;
    if (*offset >= total) {
        *offset = 0;
    }
}

/*LCD中文字符显示函数*/
/**
  * 函    数：LCD显示16×16中文字符
  * 参    数：x 中文字模左上角横坐标
  *           y 中文字模左上角纵坐标
  *           chinese 16×16中文字模地址
  *           color 文字颜色
  *           bg 背景颜色
  * 返 回 值：无
  */
void LCD_ShowChinese(uint16_t x, uint16_t y, const uint8_t *chinese, uint16_t color, uint16_t bg)
{
    uint8_t row;
    uint8_t col;
    uint8_t data1;
    uint8_t data2;

    for (row = 0; row < 16; row++) {
        data1 = chinese[row * 2];
        data2 = chinese[row * 2 + 1];
        for (col = 0; col < 8; col++) {
            if (data1 & (0x80 >> col)) {
                LCD_DrawPoint(x + col, y + row, color);
            } else {
                LCD_DrawPoint(x + col, y + row, bg);
            }
            if (data2 & (0x80 >> col)) {
                LCD_DrawPoint(x + 8 + col, y + row, color);
            } else {
                LCD_DrawPoint(x + 8 + col, y + row, bg);
            }
        }
    }
}

/**
  * 函    数：LCD放大显示32×32中文字符
  * 参    数：x 中文字模左上角横坐标
  *           y 中文字模左上角纵坐标
  *           chinese 16×16源字模地址
  *           color 文字颜色
  *           bg 背景颜色
  * 返 回 值：无
  */
void LCD_ShowChinese32(uint16_t x, uint16_t y, const uint8_t *chinese,
                       uint16_t color, uint16_t bg)
{
    uint8_t srcRow;
    uint8_t srcCol;
    uint8_t repeatX;
    uint8_t repeatY;
    uint8_t data;
    uint16_t pixelColor;
    uint16_t px;
    uint16_t py;

    if (chinese == 0 || x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }

    
    if (((uint32_t)x + LCD_FONT32_WIDTH) <= LCD_WIDTH &&
        ((uint32_t)y + LCD_FONT32_HEIGHT) <= LCD_HEIGHT) {
        LCD_SetWindow(x, y,
                      x + LCD_FONT32_WIDTH - 1,
                      y + LCD_FONT32_HEIGHT - 1);
        LCD_RS_SET;
        LCD_Select();

        for (srcRow = 0; srcRow < 16; srcRow++) {
            for (repeatY = 0; repeatY < 2; repeatY++) {
                for (srcCol = 0; srcCol < 16; srcCol++) {
                    data = chinese[(uint16_t)srcRow * 2U + (srcCol >> 3)];
                    pixelColor = (data & (0x80U >> (srcCol & 0x07U))) ? color : bg;
                    for (repeatX = 0; repeatX < 2; repeatX++) {
                        LCD_WriteData16_NoCS(pixelColor);
                    }
                }
            }
        }

        LCD_Unselect();
        return;
    }

    
    for (srcRow = 0; srcRow < 16; srcRow++) {
        for (repeatY = 0; repeatY < 2; repeatY++) {
            py = y + (uint16_t)srcRow * 2U + repeatY;
            if (py >= LCD_HEIGHT) {
                continue;
            }
            for (srcCol = 0; srcCol < 16; srcCol++) {
                data = chinese[(uint16_t)srcRow * 2U + (srcCol >> 3)];
                pixelColor = (data & (0x80U >> (srcCol & 0x07U))) ? color : bg;
                for (repeatX = 0; repeatX < 2; repeatX++) {
                    px = x + (uint16_t)srcCol * 2U + repeatX;
                    if (px < LCD_WIDTH) {
                        LCD_DrawPoint(px, py, pixelColor);
                    }
                }
            }
        }
    }
}








/*中英文编码识别与字模查找*/
/**
  * 函    数：按Unicode查找中文字模
  * 参    数：unicode 要查找的Unicode编码
  * 返 回 值：匹配字模的地址，未找到时返回0
  */
static const uint8_t *LCD_FindChineseByUnicode(uint16_t unicode)
{
    uint16_t i;

    for (i = 0U; i < CHINESE_FONT16_COUNT; i++) {
        if (g_ChineseFont16[i].unicode == unicode) {
            return g_ChineseFont16[i].bitmap;
        }
    }

    return 0;
}

/**
  * 函    数：按GBK编码查找中文字模
  * 参    数：gbkCode 要查找的GBK编码
  * 返 回 值：匹配字模的地址，未找到时返回0
  */
static const uint8_t *LCD_FindChineseByGBK(uint16_t gbkCode)
{
    uint16_t i;

    for (i = 0U; i < CHINESE_FONT16_COUNT; i++) {
        if (g_ChineseFont16[i].gbk == gbkCode) {
            return g_ChineseFont16[i].bitmap;
        }
    }

    return 0;
}


/**
  * 函    数：判断是否为UTF-8续字节
  * 参    数：value 待判断的字节
  * 返 回 值：1表示是续字节，0表示不是
  */
static uint8_t LCD_IsUtf8Continuation(uint8_t value)
{
    return ((value & 0xC0U) == 0x80U) ? 1U : 0U;
}

/**
  * 函    数：判断文本是否为UTF-8编码
  * 参    数：text 待判断的文本地址
  * 返 回 值：1表示包含合法UTF-8多字节字符，0表示不是
  */
static uint8_t LCD_TextIsUtf8(const uint8_t *text)
{
    uint8_t b0;
    uint8_t b1;
    uint8_t b2;
    uint8_t b3;
    uint8_t hasMultibyte;

    if (text == 0) {
        return 0U;
    }

    hasMultibyte = 0U;

    while (*text != 0U) {
        b0 = text[0];

        if (b0 < 0x80U) {
            text++;
            continue;
        }

        hasMultibyte = 1U;

        if (b0 >= 0xC2U && b0 <= 0xDFU) {
            b1 = text[1];
            if (b1 == 0U || LCD_IsUtf8Continuation(b1) == 0U) {
                return 0U;
            }
            text += 2;
            continue;
        }

        if (b0 >= 0xE0U && b0 <= 0xEFU) {
            b1 = text[1];
            b2 = (b1 != 0U) ? text[2] : 0U;

            if (b1 == 0U || b2 == 0U ||
                LCD_IsUtf8Continuation(b1) == 0U ||
                LCD_IsUtf8Continuation(b2) == 0U) {
                return 0U;
            }

            
            if ((b0 == 0xE0U && b1 < 0xA0U) ||
                (b0 == 0xEDU && b1 >= 0xA0U)) {
                return 0U;
            }

            text += 3;
            continue;
        }

        if (b0 >= 0xF0U && b0 <= 0xF4U) {
            b1 = text[1];
            b2 = (b1 != 0U) ? text[2] : 0U;
            b3 = (b2 != 0U) ? text[3] : 0U;

            if (b1 == 0U || b2 == 0U || b3 == 0U ||
                LCD_IsUtf8Continuation(b1) == 0U ||
                LCD_IsUtf8Continuation(b2) == 0U ||
                LCD_IsUtf8Continuation(b3) == 0U) {
                return 0U;
            }

            if ((b0 == 0xF0U && b1 < 0x90U) ||
                (b0 == 0xF4U && b1 > 0x8FU)) {
                return 0U;
            }

            text += 4;
            continue;
        }

        return 0U;
    }

    return hasMultibyte;
}

/**
  * 函    数：解析一个UTF-8字符
  * 参    数：text UTF-8字符起始地址
  *           unicode 用于接收Unicode编码的指针
  * 返 回 值：当前字符占用的字节数
  */
static uint8_t LCD_DecodeUtf8(const uint8_t *text, uint16_t *unicode)
{
    uint8_t b0;
    uint8_t b1;
    uint8_t b2;

    if (text == 0 || unicode == 0) {
        return 0U;
    }

    b0 = text[0];

    if (b0 < 0x80U) {
        *unicode = b0;
        return 1U;
    }

    if (b0 >= 0xC2U && b0 <= 0xDFU) {
        b1 = text[1];
        *unicode = (uint16_t)(((uint16_t)(b0 & 0x1FU) << 6U) |
                              (uint16_t)(b1 & 0x3FU));
        return 2U;
    }

    if (b0 >= 0xE0U && b0 <= 0xEFU) {
        b1 = text[1];
        b2 = text[2];
        *unicode = (uint16_t)(((uint16_t)(b0 & 0x0FU) << 12U) |
                              ((uint16_t)(b1 & 0x3FU) << 6U) |
                              (uint16_t)(b2 & 0x3FU));
        return 3U;
    }

    *unicode = 0xFFFFU;
    return 4U;
}

/**
  * 函    数：统计32像素字体文本的最大字符数
  * 参    数：text 要统计的文本
  * 返 回 值：文本中最长一行的字符单元数
  */
static uint16_t LCD_TextCellCount32(const char *text)
{
    const uint8_t *p;
    uint8_t utf8;
    uint8_t consumed;
    uint16_t unicode;
    uint16_t current;
    uint16_t maximum;

    if (text == 0) {
        return 0U;
    }

    p = (const uint8_t *)text;
    utf8 = LCD_TextIsUtf8(p);
    current = 0U;
    maximum = 0U;

    while (*p != 0U) {
        if (*p == '\r') {
            p++;
            continue;
        }

        if (*p == '\n') {
            if (current > maximum) {
                maximum = current;
            }
            current = 0U;
            p++;
            continue;
        }

        if (*p < 0x80U) {
            p++;
        } else if (utf8 != 0U) {
            consumed = LCD_DecodeUtf8(p, &unicode);
            if (consumed == 0U) {
                consumed = 1U;
            }
            p += consumed;
        } else {
            if (p[1] == 0U) {
                p++;
            } else {
                p += 2;
            }
        }

        current++;
    }

    if (current > maximum) {
        maximum = current;
    }

    return maximum;
}

/**
  * 函    数：获取32像素字体文本宽度
  * 参    数：text 要计算宽度的文本
  * 返 回 值：文本显示宽度，单位为像素
  */
uint16_t LCD_GetTextPixelWidth32(const char *text)
{
    uint32_t width;

    width = (uint32_t)LCD_TextCellCount32(text) * LCD_FONT32_WIDTH;
    if (width > 0xFFFFU) {
        return 0xFFFFU;
    }

    return (uint16_t)width;
}

/**
  * 函    数：显示支持中英文的32像素文本
  * 参    数：x 文本左上角横坐标
  *           y 文本左上角纵坐标
  *           text 要显示的中英文文本
  *           color 文字颜色
  *           bg 背景颜色
  * 返 回 值：无
  */
void LCD_ShowText32(uint16_t x, uint16_t y, const char *text,
                    uint16_t color, uint16_t bg)
{
    const uint8_t *p;
    const uint8_t *bitmap;
    uint8_t utf8;
    uint8_t consumed;
    uint16_t startX;
    uint16_t unicode;
    uint16_t gbkCode;

    if (text == 0 || x >= LCD_WIDTH || y >= LCD_HEIGHT) {
        return;
    }

    p = (const uint8_t *)text;
    utf8 = LCD_TextIsUtf8(p);
    startX = x;

    while (*p != 0U) {
        if (*p == '\r') {
            p++;
            continue;
        }

        if (*p == '\n') {
            x = startX;
            y = (uint16_t)(y + LCD_FONT32_HEIGHT);
            p++;
            if ((uint32_t)y + LCD_FONT32_HEIGHT > LCD_HEIGHT) {
                break;
            }
            continue;
        }

        if ((uint32_t)x + LCD_FONT32_WIDTH > LCD_WIDTH) {
            x = startX;
            y = (uint16_t)(y + LCD_FONT32_HEIGHT);
        }

        if ((uint32_t)y + LCD_FONT32_HEIGHT > LCD_HEIGHT) {
            break;
        }

        bitmap = 0;

        if (*p < 0x80U) {
            LCD_ShowChar32(x, y, (char)*p, color, bg);
            p++;
        } else if (utf8 != 0U) {
            consumed = LCD_DecodeUtf8(p, &unicode);
            if (consumed == 0U) {
                consumed = 1U;
            }

            bitmap = LCD_FindChineseByUnicode(unicode);
            if (bitmap != 0) {
                LCD_ShowChinese32(x, y, bitmap, color, bg);
            } else {
                LCD_ShowChar32(x, y, '?', color, bg);
            }

            p += consumed;
        } else {
            if (p[1] == 0U) {
                LCD_ShowChar32(x, y, '?', color, bg);
                p++;
            } else {
                gbkCode = (uint16_t)(((uint16_t)p[0] << 8U) |
                                     (uint16_t)p[1]);
                bitmap = LCD_FindChineseByGBK(gbkCode);

                if (bitmap != 0) {
                    LCD_ShowChinese32(x, y, bitmap, color, bg);
                } else {
                    LCD_ShowChar32(x, y, '?', color, bg);
                }

                p += 2;
            }
        }

        x = (uint16_t)(x + LCD_FONT32_WIDTH);
    }
}

/**
  * 函    数：使用当前颜色显示中英文文本
  * 参    数：x 文本左上角横坐标
  *           y 文本左上角纵坐标
  *           text 要显示的中英文文本
  * 返 回 值：无
  */
void LCD_Show(uint16_t x, uint16_t y, const char *text)
{
    LCD_ShowText32(x, y, text, lcddev.textColor, lcddev.backColor);
}

