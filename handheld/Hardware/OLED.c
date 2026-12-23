/**
 * @file OLED.c
 * @brief OLED 显示驱动和基础字符绘制函数。
 *
 * 模块角色：提供 OLED 初始化、清屏、坐标设置和字符串/数字显示接口，供调试页面或小屏状态显示使用。
 * 硬件资源：具体连接由 OLED.h 和底层 GPIO/SPI/I2C 实现决定；本文件关注命令序列和显存页地址组织。
 * 注意事项：OLED 常按页(page)组织显存，纵向 8 像素为一页，写字模时需要注意页和列地址对应关系。
 */
#include "stm32f10x.h"
#include "OLED_Font.h"


/*OLED软件I2C引脚控制*/
#define OLED_W_SCL(x)		GPIO_WriteBit(GPIOB, GPIO_Pin_8, (BitAction)(x))
#define OLED_W_SDA(x)		GPIO_WriteBit(GPIOB, GPIO_Pin_9, (BitAction)(x))


/*软件I2C底层函数*/
/**
  * 函    数：OLED软件I2C初始化
  * 参    数：无
  * 返 回 值：无
  */
void OLED_I2C_Init(void)
{
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
	
	GPIO_InitTypeDef GPIO_InitStructure;
 	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_OD;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8;
 	GPIO_Init(GPIOB, &GPIO_InitStructure);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_9;
 	GPIO_Init(GPIOB, &GPIO_InitStructure);
	
	OLED_W_SCL(1);
	OLED_W_SDA(1);
}


/**
  * 函    数：OLED软件I2C起始条件
  * 参    数：无
  * 返 回 值：无
  */
void OLED_I2C_Start(void)
{
	OLED_W_SDA(1);
	OLED_W_SCL(1);
	OLED_W_SDA(0);
	OLED_W_SCL(0);
}


/**
  * 函    数：OLED软件I2C停止条件
  * 参    数：无
  * 返 回 值：无
  */
void OLED_I2C_Stop(void)
{
	OLED_W_SDA(0);
	OLED_W_SCL(1);
	OLED_W_SDA(1);
}


/**
  * 函    数：OLED软件I2C发送一个字节
  * 参    数：Byte 要发送的字节
  * 返 回 值：无
  */
void OLED_I2C_SendByte(uint8_t Byte)
{
	uint8_t i;
	for (i = 0; i < 8; i++)
	{
		OLED_W_SDA(!!(Byte & (0x80 >> i)));
		OLED_W_SCL(1);
		OLED_W_SCL(0);
	}
	OLED_W_SCL(1);	
	OLED_W_SCL(0);
}


/*OLED命令与数据写入函数*/
/**
  * 函    数：OLED写命令
  * 参    数：Command 要写入OLED的命令
  * 返 回 值：无
  */
void OLED_WriteCommand(uint8_t Command)
{
	OLED_I2C_Start();
	OLED_I2C_SendByte(0x78);		//发送OLED从机地址，写操作
	OLED_I2C_SendByte(0x00);		//发送控制字，表示后续写入命令
	OLED_I2C_SendByte(Command); 
	OLED_I2C_Stop();
}


/**
  * 函    数：OLED写数据
  * 参    数：Data 要写入OLED显存的数据
  * 返 回 值：无
  */
void OLED_WriteData(uint8_t Data)
{
	OLED_I2C_Start();
	OLED_I2C_SendByte(0x78);		
	OLED_I2C_SendByte(0x40);		//发送控制字，表示后续写入显示数据
	OLED_I2C_SendByte(Data);
	OLED_I2C_Stop();
}


/**
  * 函    数：OLED设置光标位置
  * 参    数：Y 页地址，范围0～7
  *           X 列地址，范围0～127
  * 返 回 值：无
  */
void OLED_SetCursor(uint8_t Y, uint8_t X)
{
	OLED_WriteCommand(0xB0 | Y);					
	OLED_WriteCommand(0x10 | ((X & 0xF0) >> 4));	
	OLED_WriteCommand(0x00 | (X & 0x0F));			
}


/**
  * 函    数：OLED清屏
  * 参    数：无
  * 返 回 值：无
  */
void OLED_Clear(void)
{
 
	uint8_t i, j;
	for (j = 0; j < 8; j++)
	{
		OLED_SetCursor(j, 0);
		for(i = 0; i < 128; i++)
		{
			OLED_WriteData(0x00);
		}
	}
}


/*OLED字符与数字显示函数*/
/**
  * 函    数：OLED显示一个字符
  * 参    数：Line 显示行，范围1～4
  *           Column 显示列，范围1～16
  *           Char 要显示的字符
  * 返 回 值：无
  */
void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char)
{      	
	uint8_t i;
	OLED_SetCursor((Line - 1) * 2, (Column - 1) * 8);		
	for (i = 0; i < 8; i++)
	{
		OLED_WriteData(OLED_F8x16[Char - ' '][i]);			
	}
	OLED_SetCursor((Line - 1) * 2 + 1, (Column - 1) * 8);	
	for (i = 0; i < 8; i++)
	{
		OLED_WriteData(OLED_F8x16[Char - ' '][i + 8]);		
	}
}


/**
  * 函    数：OLED显示字符串
  * 参    数：Line 显示行，范围1～4
  *           Column 字符串起始列
  *           String 要显示的字符串
  * 返 回 值：无
  */
void OLED_ShowString(uint8_t Line, uint8_t Column, char *String)
{
	uint8_t i;
	for (i = 0; String[i] != '\0'; i++)
	{
		OLED_ShowChar(Line, Column + i, String[i]);
	}
}


/**
  * 函    数：OLED数字显示用次方函数
  * 参    数：X 底数
  *           Y 指数
  * 返 回 值：X的Y次方
  */
uint32_t OLED_Pow(uint32_t X, uint32_t Y)
{
	uint32_t Result = 1;
	while (Y--)
	{
		Result *= X;
	}
	return Result;
}


/**
  * 函    数：OLED显示无符号十进制数字
  * 参    数：Line 显示行
  *           Column 显示起始列
  *           Number 要显示的无符号数字
  *           Length 显示位数
  * 返 回 值：无
  */
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i, Number / OLED_Pow(10, Length - i - 1) % 10 + '0');
	}
}


/**
  * 函    数：OLED显示有符号十进制数字
  * 参    数：Line 显示行
  *           Column 显示起始列
  *           Number 要显示的有符号数字
  *           Length 数字部分显示位数
  * 返 回 值：无
  */
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length)
{
	uint8_t i;
	uint32_t Number1;
	if (Number >= 0)
	{
		OLED_ShowChar(Line, Column, '+');
		Number1 = Number;
	}
	else
	{
		OLED_ShowChar(Line, Column, '-');
		Number1 = -Number;
	}
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i + 1, Number1 / OLED_Pow(10, Length - i - 1) % 10 + '0');
	}
}


/**
  * 函    数：OLED显示十六进制数字
  * 参    数：Line 显示行
  *           Column 显示起始列
  *           Number 要显示的十六进制数字
  *           Length 显示位数
  * 返 回 值：无
  */
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i, SingleNumber;
	for (i = 0; i < Length; i++)							
	{
		SingleNumber = Number / OLED_Pow(16, Length - i - 1) % 16;
		if (SingleNumber < 10)
		{
			OLED_ShowChar(Line, Column + i, SingleNumber + '0');
		}
		else
		{
			OLED_ShowChar(Line, Column + i, SingleNumber - 10 + 'A');
		}
	}
}


/**
  * 函    数：OLED显示二进制数字
  * 参    数：Line 显示行
  *           Column 显示起始列
  *           Number 要显示的二进制数字
  *           Length 显示位数
  * 返 回 值：无
  */
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i, Number / OLED_Pow(2, Length - i - 1) % 2 + '0');
	}
}


/*OLED模块初始化*/
/**
  * 函    数：OLED初始化
  * 参    数：无
  * 返 回 值：无
  */
void OLED_Init(void)
{
uint32_t i, j;
	
	for (i = 0; i < 1000; i++)			
	{
		for (j = 0; j < 1000; j++);
	}
	
	OLED_I2C_Init();			
	
	OLED_WriteCommand(0xAE);	//关闭显示，避免初始化过程中出现异常画面
	
	OLED_WriteCommand(0xD5);	
	OLED_WriteCommand(0x80);
	
	OLED_WriteCommand(0xA8);	
	OLED_WriteCommand(0x3F);
	
	OLED_WriteCommand(0xD3);	
	OLED_WriteCommand(0x00);
	
	OLED_WriteCommand(0x40);	
	
	OLED_WriteCommand(0xA1);	
	
	OLED_WriteCommand(0xC8);	

	OLED_WriteCommand(0xDA);	
	OLED_WriteCommand(0x12);
	
	OLED_WriteCommand(0x81);	
	OLED_WriteCommand(0xCF);

	OLED_WriteCommand(0xD9);	
	OLED_WriteCommand(0xF1);

	OLED_WriteCommand(0xDB);	
	OLED_WriteCommand(0x30);

	OLED_WriteCommand(0xA4);	

	OLED_WriteCommand(0xA6);	

	OLED_WriteCommand(0x8D);	
	OLED_WriteCommand(0x14);

	OLED_WriteCommand(0xAF);	//开启OLED显示
		
	OLED_Clear();				//清空显存，设置初始画面为空白
}
