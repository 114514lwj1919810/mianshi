#include "race_mixer.h"

#include <string.h>

#include "audio_store.h"
#include "pt8211.h"

#include "audio_catalog.h"
#include "audio_gain.h"
#define MIXER_VOICE_COUNT 8U // 固定混音播放池数量，无量纲
#define MIXER_CACHE_SAMPLES 512U // 单路PCM缓存采样数，单位：采样点
#define MIXER_OUTPUT_RATE 44100U // PT8211输出采样率，单位：Hz

typedef struct {
    AudioFile file; // Flash中的WAV文件及独立读取位置，无量纲
    uint32_t dataOffset; // PCM数据起始偏移，单位：字节
    uint32_t dataBytes; // PCM数据总长度，单位：字节
    uint16_t repeatTotal; // 一个源采样对应的输出重复次数，无量纲
    uint8_t loop; // 是否循环播放，无量纲
    uint8_t priority; // 抢占优先级，无量纲
    uint16_t gain; // Q8 gain, 0..256.
    uint8_t open; // 文件已打开标志，无量纲
} MixerSound;

typedef struct {
    uint32_t remaining; // 尚未读取的PCM字节数，单位：字节
    uint16_t cacheCount; // 当前缓存有效采样数，单位：采样点
    uint16_t cacheIndex; // 当前缓存读取下标，无量纲
    uint16_t repeatLeft; // 当前采样剩余重复次数，无量纲
    int16_t current; // 当前PCM采样，单位：PCM LSB
    int16_t cache[MIXER_CACHE_SAMPLES]; // PCM缓存，单位：PCM LSB
    uint32_t order; // 启动顺序号，无量纲
    uint8_t active; // 播放池活动标志，无量纲
    uint8_t soundIndex; // 当前音频索引，范围：0~1，无量纲
} MixerVoice;

static MixerSound sounds[MIXER_SOUND_COUNT];
static uint8_t track_errors[MIXER_SOUND_COUNT];
static MixerVoice voices[MIXER_VOICE_COUNT]; // 两个固定混音播放池，无量纲
static uint32_t startOrder; // 播放启动顺序计数器，无量纲
static uint8_t volume_levels[4]={100U,30U,70U,70U};
void mixer_set_volume(const uint8_t levels[4])
{
    unsigned i; for(i=0;i<4U;i++) if(levels[i]>100U) return;
    if(levels!=volume_levels) memcpy(volume_levels,levels,4U);
    for(i=0;i<MIXER_SOUND_COUNT;i++) sounds[i].gain=AudioGain_TrackQ8(levels[0],levels[AudioGain_Group(i)],i);
}

uint8_t mixer_track_ready(uint8_t index)
{
    return index < MIXER_SOUND_COUNT && sounds[index].open;
}

uint8_t mixer_track_error(uint8_t index)
{
    return index < MIXER_SOUND_COUNT ? track_errors[index] : 0U;
}

/**
 * @brief  从小端缓冲区读取16位数
 * @param  bytes 输入字节缓冲区，不能为空
 * @retval 16位无符号数
 */
static uint16_t readLe16(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

/**
 * @brief  从小端缓冲区读取32位数
 * @param  bytes 输入字节缓冲区，不能为空
 * @retval 32位无符号数
 */
static uint32_t readLe32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

/**
 * @brief  从Flash中的WAV完整读取一段数据
 * @param  file 输入输出文件对象，不能为空且须已打开
 * @param  buffer 输出缓冲区，length非0时不能为空
 * @param  length 读取长度，不能超过文件剩余长度，单位：字节
 * @retval 1 读取成功；0 读取失败
 */
static uint8_t readExact(AudioFile *file, void *buffer, uint32_t length)
{
    return (audioFileRead(file, buffer, length) == 0U) ? 1U : 0U;
}

/**
 * @brief  解析单声道16位PCM WAV头并定位data块
 * @param  sound 输入输出音频对象，文件必须已打开
 * @retval 0 成功；非0表示格式或读取错误
 */
static uint8_t parseWav(MixerSound *sound)
{
    uint8_t riff[12]; // RIFF头，单位：字节
    uint8_t chunk[8]; // WAV块头，单位：字节
    uint8_t format[16]; // fmt块字段，单位：字节
    uint32_t chunkSize; // 当前块长度，单位：字节
    uint32_t nextOffset; // 下一个块偏移，单位：字节
    uint32_t sampleRate; // 源采样率，单位：Hz
    uint8_t formatFound; // fmt块存在标志，无量纲
    uint8_t chunkIndex; // 块扫描次数，无量纲

    if (readExact(&sound->file, riff, sizeof(riff)) == 0U) {
        return 1U;
    }
    if ((memcmp(riff, "RIFF", 4U) != 0) || (memcmp(riff + 8U, "WAVE", 4U) != 0)) {
        return 2U;
    }
    sampleRate = 0U;
    formatFound = 0U;
    for (chunkIndex = 0U; chunkIndex < 32U; ++chunkIndex) {
        if (readExact(&sound->file, chunk, sizeof(chunk)) == 0U) {
            return 1U;
        }
        chunkSize = readLe32(chunk + 4U);
        if (chunkSize > sound->file.size - sound->file.position) { return 2U; }
        nextOffset = sound->file.position + chunkSize + (chunkSize & 1U);
        if (memcmp(chunk, "fmt ", 4U) == 0) {
            if ((chunkSize < sizeof(format)) ||
                (readExact(&sound->file, format, sizeof(format)) == 0U)) {
                return 2U;
            }
            sampleRate = readLe32(format + 4U);
            if ((readLe16(format) != 1U) || (readLe16(format + 2U) != 1U) ||
                (readLe16(format + 14U) != 16U) ||
                ((sampleRate != 11025U) && (sampleRate != 22050U) &&
                 (sampleRate != MIXER_OUTPUT_RATE))) {
                return 2U;
            }
            formatFound = 1U;
            if (audioFileSeek(&sound->file, nextOffset) != 0U) {
                return 1U;
            }
        } else if (memcmp(chunk, "data", 4U) == 0) {
            if ((formatFound == 0U) || (chunkSize < 2U) || ((chunkSize & 1U) != 0U)) {
                return 2U;
            }
            sound->dataOffset = sound->file.position;
            sound->dataBytes = chunkSize;
            sound->repeatTotal = (uint16_t)(MIXER_OUTPUT_RATE / sampleRate);
            return 0U;
        } else if (audioFileSeek(&sound->file, nextOffset) != 0U) {
            return 1U;
        }
    }
    return 2U;
}

/**
 * @brief  为播放池读取下一段PCM缓存
 * @param  voice 输入输出播放池，不能为空
 * @retval 0 成功或正常结束；1 Flash读取错误
 */
static uint8_t refillVoice(MixerVoice *voice)
{
    MixerSound *sound; // 当前音频对象，无量纲
    uint32_t bytes; // 本次读取字节数，单位：字节

    sound = &sounds[voice->soundIndex];
    if (voice->remaining < 2U) {
        if (sound->loop == 0U) {
            voice->active = 0U;
            return 0U;
        }
        if (audioFileSeek(&sound->file, sound->dataOffset) != 0U) {
            return 1U;
        }
        voice->remaining = sound->dataBytes;
    }
    bytes = voice->remaining;
    if (bytes > (MIXER_CACHE_SAMPLES * 2U)) {
        bytes = MIXER_CACHE_SAMPLES * 2U;
    }
    if (audioFileRead(&sound->file, voice->cache, bytes) != 0U) {
        return 1U;
    }
    voice->remaining -= bytes;
    voice->cacheCount = (uint16_t)(bytes / 2U);
    voice->cacheIndex = 0U;
    return 0U;
}

/**
 * @brief  读取一个输出采样时刻的单路PCM
 * @param  voice 输入输出播放池，不能为空
 * @param  sample 输出采样，不能为空，单位：PCM LSB
 * @retval 0 成功；1 Flash读取错误
 */
static uint8_t readVoice(MixerVoice *voice, int16_t *sample)
{
    if (voice->active == 0U) {
        *sample = 0;
        return 0U;
    }
    if (voice->repeatLeft == 0U) {
        if (voice->cacheIndex >= voice->cacheCount) {
            if (refillVoice(voice) != 0U) {
                return 1U;
            }
            if (voice->active == 0U) {
                *sample = 0;
                return 0U;
            }
        }
        voice->current = voice->cache[voice->cacheIndex++];
        voice->repeatLeft = sounds[voice->soundIndex].repeatTotal;
    }
    *sample = voice->current;
    --voice->repeatLeft;
    return 0U;
}

/**
 * @brief  将32位混音累加值限制到16位PCM范围
 * @param  value 输入累加值，单位：PCM LSB
 * @retval 限幅后的PCM采样，单位：PCM LSB
 */
static int16_t clampPcm(int32_t value)
{
    if (value > 32767) {
        return 32767;
    }
    if (value < -32768) {
        return -32768;
    }
    return (int16_t)value;
}

/**
 * @brief  选择空闲或可抢占的播放池
 * @param  soundIndex 新音频索引，范围：0~1，无量纲
 * @retval 播放池指针；无可用池时返回0
 */
static MixerVoice *chooseVoice(uint8_t soundIndex)
{
    MixerVoice *candidate; // 抢占候选播放池，无量纲
    uint8_t index; // 播放池索引，无量纲

    for (index = 0U; index < MIXER_VOICE_COUNT; ++index) {
        if (voices[index].active == 0U) {
            return &voices[index];
        }
    }
    candidate = 0;
    for (index = 0U; index < MIXER_VOICE_COUNT; ++index) {
        if ((sounds[voices[index].soundIndex].loop == 0U) &&
            (sounds[voices[index].soundIndex].priority < sounds[soundIndex].priority) &&
            ((candidate == 0) || (voices[index].order < candidate->order))) {
            candidate = &voices[index];
        }
    }
    return candidate;
}

uint8_t mixer_announcement_busy(void)
{
    unsigned i;
    for (i=0; i<MIXER_VOICE_COUNT; ++i)
        if (voices[i].active && voices[i].soundIndex >= 7U &&
            voices[i].soundIndex < 13U) return 1U;
    return 0U;
}

/**
 * @brief  准备Flash音频库并启动S001和S002两路混音
 * @param  无
 * @retval 0 成功；1~5 音频库准备失败；6 编号文件缺失或WAV格式错误
 */
static void trimWinnerTail(MixerSound *sound)
{
    int16_t samples[128];
    uint32_t end=sound->dataBytes,rate=MIXER_OUTPUT_RATE/sound->repeatTotal;
    uint32_t minimum=end>rate*4U?end-rate*4U:0U;
    while(end>minimum) {
        uint32_t bytes=end-minimum>sizeof(samples)?sizeof(samples):end-minimum;
        int i;
        if(audioFileSeek(&sound->file,sound->dataOffset+end-bytes) || audioFileRead(&sound->file,samples,bytes)) return;
        for(i=(int)(bytes/2U)-1;i>=0;i--) if(samples[i]>128 || samples[i]<-128) {
            uint32_t trimmed=end-bytes+(uint32_t)(i+1)*2U+(rate*32U/1000U)*2U;
            if(trimmed<sound->dataBytes) sound->dataBytes=trimmed;
            return;
        }
        end-=bytes;
    }
}
uint8_t mixer_init(void)
{
    uint8_t index; // 音频索引，无量纲
    uint8_t status; // WAV解析状态，无量纲
    status = audioStoreInit();
    if (status != 0U) { return status; }
    memset(sounds, 0, sizeof(sounds));
    memset(voices, 0, sizeof(voices));
    startOrder = 0U;
    for (index = 0U; index < MIXER_SOUND_COUNT; ++index) {
        if(!soundPrefixes[index]) continue;
        sounds[index].loop = (index==1U || index==2U || index==3U || index==5U || index==6U || index==7U || index==9U);
        sounds[index].priority = sounds[index].loop?0U:(index==23U || index==27U || index==28U || index==43U || index==45U || index==46U?1U:3U);
        track_errors[index] = audioFileOpenTrack(index,soundPrefixes[index], &sounds[index].file) ? 1U :
                              (parseWav(&sounds[index]) ? 2U : 0U);
        sounds[index].open = !track_errors[index];
        if(index==13U && sounds[index].open) trimWinnerTail(&sounds[index]);
    }
    mixer_set_volume(volume_levels);
    return 0U;
}

/**
 * @brief  触发一个编号音频并绑定播放池
 * @param  soundIndex 音频索引，范围：0~1，无量纲
 * @retval 0 启动成功；1 无可用池；2 参数或文件错误
 */
uint8_t mixer_trigger(uint8_t soundIndex)
{
    MixerVoice *voice; // 目标播放池，无量纲
    MixerSound *sound; // 目标音频对象，无量纲

    if ((soundIndex >= MIXER_SOUND_COUNT) || (sounds[soundIndex].open == 0U)) {
        return 2U;
    }
    sound = &sounds[soundIndex];
    for (voice = voices; voice < (voices + MIXER_VOICE_COUNT); ++voice) {
        if ((voice->active != 0U) && (voice->soundIndex == soundIndex)) {
            if (sound->loop != 0U) {
                return 0U;
            }
            if (audioFileSeek(&sound->file, sound->dataOffset) != 0U) { return 2U; }
            voice->remaining = sound->dataBytes;
            voice->cacheCount = 0U;
            voice->cacheIndex = 0U;
            voice->repeatLeft = 0U;
            return 0U;
        }
    }
    voice = chooseVoice(soundIndex);
    if (voice == 0) {
        return 1U;
    }
    memset(voice, 0, sizeof(*voice));
    if (audioFileSeek(&sound->file, sound->dataOffset) != 0U) {
        return 2U;
    }
    voice->remaining = sound->dataBytes;
    voice->soundIndex = soundIndex;
    voice->order = ++startOrder;
    voice->active = 1U;
    return 0U;
}

/**
 * @brief  生成混音帧并写入PT8211环形缓冲
 * @param  无
 * @retval 0 成功；1 Flash音频读取失败
 */
uint8_t mixer_service(void)
{
    int16_t sample; // 单路PCM采样，单位：PCM LSB
    int16_t leftSample; // PT8211左声道PCM采样，单位：PCM LSB
    int16_t rightSample; // PT8211右声道PCM采样，单位：PCM LSB
    int32_t mixed; // 混音累加值，单位：PCM LSB乘Q8增益
    uint8_t voiceIndex; // 播放池索引，无量纲
    uint16_t freeFrames; // PT8211空闲帧数，单位：采样帧

    freeFrames = pt8211_free_frames();
    while (freeFrames > 8U) {
        mixed = 0;
        for (voiceIndex = 0U; voiceIndex < MIXER_VOICE_COUNT; ++voiceIndex) {
            if (readVoice(&voices[voiceIndex], &sample) != 0U) {
                voices[voiceIndex].active = 0U;
                return 1U;
            }
            mixed += ((int32_t)sample * sounds[voices[voiceIndex].soundIndex].gain) / 256;
        }
        leftSample = clampPcm(mixed);
        rightSample = clampPcm(-(int32_t)leftSample);
        if (pt8211_push_frame(leftSample, rightSample) == 0U) {
            break;
        }
        --freeFrames;
    }
    return 0U;
}

/**
 * @brief  查询活动播放池数量
 * @param  无
 * @retval 活动播放池数量，范围：0~2，无量纲
 */
uint8_t mixer_active_count(void)
{
    uint8_t index; // 播放池索引，无量纲
    uint8_t count; // 活动播放池数量，无量纲

    count = 0U;
    for (index = 0U; index < MIXER_VOICE_COUNT; ++index) {
        count += voices[index].active;
    }
    return count;
}

uint8_t mixer_track_busy(uint8_t track) { unsigned i; for(i=0;i<MIXER_VOICE_COUNT;i++) if(voices[i].active && voices[i].soundIndex==track) return 1U; return 0U; }
void mixer_stop(uint8_t track) { unsigned i; for(i=0;i<MIXER_VOICE_COUNT;i++) if(voices[i].soundIndex==track) voices[i].active=0U; }
uint32_t mixer_track_duration_ms(uint8_t track) {
    if(track>=MIXER_SOUND_COUNT || !sounds[track].open || !sounds[track].repeatTotal) return 0U;
    return (uint32_t)((uint64_t)sounds[track].dataBytes*1000U/(2U*(MIXER_OUTPUT_RATE/sounds[track].repeatTotal)));
}
void mixer_stop_all(void) { memset(voices,0,sizeof(voices)); }
