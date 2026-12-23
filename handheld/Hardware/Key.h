/** @file Key.h @brief 按键初始化和消抖事件读取接口，返回值 0 表示无新按键。 */

#ifndef __KEY_H
#define __KEY_H

/*按键初始化与消抖事件读取接口*/
void Key_Init(void);
uint8_t Key_GetNum(void);
uint8_t Key_GetRaw(void);

#endif
