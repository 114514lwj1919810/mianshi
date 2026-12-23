#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>

/**
 * @brief  准备Flash音频库并启动S001和S002两路混音
 * @param  无
 * @retval 0 成功；1~5 音频库准备失败；6 编号文件缺失或WAV格式错误
 */
uint8_t mixer_init(void);

/**
 * @brief  触发一个编号音频并选择播放池
 * @param  soundIndex 音频索引，范围：0~1，无量纲
 * @retval 0 启动成功；1 无可用播放池；2 文件或参数错误
 */
uint8_t mixer_trigger(uint8_t soundIndex);

/**
 * @brief  从播放池生成混音帧并填入PT8211发送环形缓冲
 * @param  无
 * @retval 0 成功；1 Flash音频读取失败
 */
uint8_t mixer_service(void);

/**
 * @brief  查询当前活动播放池数量
 * @param  无
 * @retval 活动播放池数量，范围：0~2，无量纲
 */
uint8_t mixer_active_count(void);
uint8_t mixer_track_busy(uint8_t track);
uint32_t mixer_track_duration_ms(uint8_t track);
void mixer_stop(uint8_t track);
void mixer_stop_all(void);
void mixer_set_volume(const uint8_t levels[4]);

#endif
