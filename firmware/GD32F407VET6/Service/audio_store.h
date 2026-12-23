#ifndef AUDIO_STORE_H
#define AUDIO_STORE_H

#include <stdint.h>

#define AUDIO_FORCE_IMPORT 0U // 0复用有效音频库；1每次上电从TF重新导入，无量纲
#define AUDIO_MAX_FILES 128U // 音频库文件数量上限，单位：个
#define AUDIO_NAME_BYTES 96U // 文件名含终止符的最大长度，单位：字节

/**
 * @brief  接收导入阶段的实际完成进度，仅在播放前调用
 * @param  stage 输入阶段名称，始终非空，调用期间有效
 * @param  done 已完成量；ERASE及COPY为字节，其余阶段为步骤或文件数量
 * @param  total 该阶段总量，与done同单位；0表示扫描中总量未知
 * @param  name 当前文件名，非文件阶段为空指针，调用期间有效
 * @retval None
 */
typedef void (*AudioStoreProgress)(const char *stage, uint32_t done, uint32_t total, const char *name);

/**
 * @brief  设置播放前的串口进度接收函数
 * @param  callback 进度回调，空指针表示关闭通知；禁止在回调中重入音频库或访问SPI
 * @retval None
 */
void audioStoreSetProgress(AudioStoreProgress callback);
typedef void (*AudioStoreService)(void);
void audioStoreSetService(AudioStoreService callback);
void audioStoreService(void);

typedef struct {
    uint32_t address; // WAV在Flash中的起始地址，单位：字节
    uint32_t size; // WAV完整文件长度，单位：字节
    uint32_t position; // 当前文件读取位置，单位：字节
} AudioFile;

typedef enum {
    AUDIO_SCAN_OK = 0, // 扫描通过，无量纲
    AUDIO_SCAN_ROOT = 1, // 根目录打开失败，无量纲
    AUDIO_SCAN_DIRECTORY = 2, // 目录枚举失败，无量纲
    AUDIO_SCAN_EMPTY = 3, // 根目录没有WAV，无量纲
    AUDIO_SCAN_COUNT = 4, // 文件数超过上限，无量纲
    AUDIO_SCAN_NAME = 5, // 文件名过长，无量纲
    AUDIO_SCAN_CAPACITY = 6, // Flash容量不足，无量纲
    AUDIO_SCAN_DUPLICATE = 7, // 编号重复，无量纲
    AUDIO_SCAN_OPEN = 8, // 文件打开失败，无量纲
    AUDIO_SCAN_READ = 9, // 文件头读取失败或不足12字节，无量纲
    AUDIO_SCAN_FORMAT = 10, // Unsupported or invalid PCM WAV
    AUDIO_SCAN_INCOMPLETE = 11 // Expected all S001_..S073_ before erasing
} AudioScanReason;

typedef struct {
    AudioScanReason reason; // 具体扫描错误类型，无量纲
    uint32_t fatResult; // 最近失败操作的FatFs结果码，无量纲
    uint32_t count; // 已通过预检的WAV数量，单位：个
    uint32_t total; // 目录预留加已通过文件的总长度，单位：字节
    uint32_t fileSize; // 当前文件目录记录长度，单位：字节
    uint32_t nameBytes; // 当前完整文件名长度，单位：字节
    uint32_t bytesRead; // 当前文件头实际读取长度，单位：字节
    uint32_t rootEntries; // 根目录枚举到的全部目录项数量，单位：个
    uint32_t rootFiles; // 根目录枚举到的普通文件数量，单位：个
    uint32_t lastEntrySize; // 最后枚举目录项记录的大小，单位：字节
    uint8_t lastEntryAttributes; // 最后枚举目录项的FatFs属性，位掩码
    char lastEntryName[AUDIO_NAME_BYTES]; // 最后枚举的真实名称，代码页936字节
    uint8_t wavHead[12]; // 当前文件最前12字节，无量纲
    char fileName[AUDIO_NAME_BYTES]; // 当前或最后扫描文件名，代码页936字节
} AudioStoreDiagnostic;

typedef struct {
    uint8_t flashReady; // 芯片ID及SPI初始化通过标志，无量纲
    uint8_t headerRead; // Flash音频库头读取成功标志，无量纲
    uint8_t libraryValid; // 音频库头、索引CRC及地址布局有效标志，无量纲
    uint32_t fileCount; // 有效库中的WAV数量，单位：个
    uint32_t usedBytes; // 有效库占用末地址加一，单位：字节
    uint8_t rawHeader[24]; // 最近一次读到的原始库头，单位：字节
} AudioStoreStatus;

/**
 * @brief  获取实际Flash探测和音频库检查结果，不执行写入
 * @param  无
 * @retval 只读状态指针，始终非空；须先调用audioStoreInit
 */
const AudioStoreStatus *audioStoreStatus(void);
/**
 * @brief  获取有效Flash库中一个原始WAV文件名
 * @param  index 文件下标，范围：0~fileCount减1，无量纲
 * @retval 只读文件名；库无效或下标越界时返回空指针
 */
const char *audioStoreFileName(uint32_t index);
uint8_t audioFileOpenTrack(uint8_t number,const char *fallback,AudioFile *file);

/**
 * @brief  获取最近一次素材预检的详细结果
 * @param  无
 * @retval 只读诊断对象指针，始终非空；内容在下次扫描时更新
 */
const AudioStoreDiagnostic *audioStoreDiagnostic(void);

/**
 * @brief  复用有效Flash音频库，首次使用只导入TF根目录S001_至S073_编号WAV
 * @param  无
 * @retval 0 就绪；1 Flash初始化失败；2 TF挂载失败；3 素材清单错误；4 擦写或校验失败；5 导入期间TF读取失败
 * @note  仅在音频输出启动前调用；有效库存在且未强制导入时不访问TF。
 */
uint8_t audioStoreInit(void);
/**
 * @brief  按唯一文件名前缀打开Flash内的WAV
 * @param  prefix 输入以零结尾的文件名前缀，不能为空，如S001_
 * @param  file 输出文件对象，不能为空
 * @retval 0 成功；1 未找到、存在歧义或参数无效
 */
uint8_t audioFileOpen(const char *prefix, AudioFile *file);
/**
 * @brief  完整读取Flash音频文件并前移位置
 * @param  file 输入输出文件对象，不能为空且须已打开
 * @param  buffer 输出缓冲区，length非0时不能为空
 * @param  length 读取长度，不能超过剩余文件长度，单位：字节
 * @retval 0 成功；1 参数、文件范围或SPI读取错误
 */
uint8_t audioFileRead(AudioFile *file, void *buffer, uint32_t length);
/**
 * @brief  设置Flash音频文件读取位置
 * @param  file 输入输出文件对象，不能为空且须已打开
 * @param  position 新位置，范围：0~file.size，单位：字节
 * @retval 0 成功；1 参数或位置越界
 */
uint8_t audioFileSeek(AudioFile *file, uint32_t position);

#endif
