#ifndef PT8211_H
#define PT8211_H

#include <stdint.h>
void pt8211_mute(uint8_t muted);

/**
 * @brief  初始化PB12/PB13/PB14上的I2S1_ADD与PT8211环形缓冲
 * @param  无
 * @retval None
 */
void pt8211_init(void);

/**
 * @brief  启动PT8211的I2S时钟和发送中断
 * @param  无
 * @retval None
 */
void pt8211_start(void);

/**
 * @brief  查询PT8211环形缓冲空闲帧数
 * @param  无
 * @retval 可继续写入的立体声采样帧数
 */
uint16_t pt8211_free_frames(void);

/**
 * @brief  向PT8211环形缓冲写入一帧左右声道PCM
 * @param  left 左声道PCM采样，单位：PCM LSB
 * @param  right 右声道PCM采样，单位：PCM LSB
 * @retval 1 写入成功；0 缓冲已满
 */
uint8_t pt8211_push_frame(int16_t left, int16_t right);

/**
 * @brief  查询PT8211软件发送缓冲欠载累计次数
 * @param  无
 * @retval 欠载累计次数，单位：采样帧
 */
uint32_t pt8211_underrun_count(void);

#endif
