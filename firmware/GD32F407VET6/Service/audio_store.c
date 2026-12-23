#include "audio_store.h"

#include <string.h>
#include "AudioImport/ff.h"
#include "gd32f4xx.h"
#include "w25q128.h"

#define STORE_MAGIC 0x31415657UL // WAV音频库有效标记，无量纲
#define STORE_VERSION 1U // 音频库布局版本，无量纲
#define STORE_INDEX_ADDRESS 256U // Flash目录起始地址，单位：字节
#define STORE_DATA_ADDRESS 16384U // Flash音频数据起始地址，单位：字节
#define STORE_COPY_BYTES 1024U // 单次TF读取及Flash写入长度，单位：字节

typedef struct {
    char name[AUDIO_NAME_BYTES]; // New imports use UTF-8; legacy GBK indexes remain readable.
    uint32_t address; // WAV原文件在Flash中的起始地址，单位：字节
    uint32_t size; // WAV原文件大小，单位：字节
    uint32_t crc; // 原文件CRC32校验值，无量纲
} StoreEntry;

typedef struct {
    uint32_t magic; // 音频库有效标记，无量纲
    uint32_t version; // 音频库布局版本，无量纲
    uint32_t count; // 文件数量，单位：个
    uint32_t total; // 音频区使用末地址加一，单位：字节
    uint32_t indexCrc; // 目录CRC32，无量纲
    uint32_t headerCrc; // 本字段之前20字节的CRC32，无量纲
} StoreHeader;

static StoreEntry entries[AUDIO_MAX_FILES]; // RAM中的Flash音频目录，无量纲
static StoreHeader header; // RAM中的音频库头，无量纲
static AudioStoreDiagnostic diagnostic; // 最近素材扫描的具体失败项，无量纲
static AudioStoreStatus storeStatus; // 实际Flash初始化和库检查结果，无量纲
static AudioStoreProgress progressCallback; // 播放前的导入进度回调，可为空
static AudioStoreService serviceCallback;
static uint8_t scanCard(void);
static uint8_t importCard(void);
void audioStoreSetService(AudioStoreService callback) { serviceCallback=callback; }
void audioStoreService(void) { if(serviceCallback) serviceCallback(); }
typedef char StoreLayoutCheck[(sizeof(StoreHeader) == 24U &&
    STORE_INDEX_ADDRESS + sizeof(entries) <= STORE_DATA_ADDRESS) ? 1 : -1]; // 编译期目录容量校验，无量纲

/**
 * @brief  设置播放前的串口进度接收函数
 * @param  callback 进度回调，空指针表示关闭通知；禁止在回调中重入音频库或访问SPI
 * @retval None
 */
void audioStoreSetProgress(AudioStoreProgress callback)
{
    progressCallback = callback;
}

/**
 * @brief  将真实操作进度交给可选回调
 * @param  stage 输入阶段名称，不能为空，调用期间有效
 * @param  done 已完成量；ERASE及COPY为字节，其余阶段为步骤或文件数量
 * @param  total 阶段总量，与done同单位；0表示总量未知
 * @param  name 输入当前文件名，非文件阶段允许为空，调用期间有效
 * @retval None
 */
static void reportProgress(const char *stage, uint32_t done, uint32_t total, const char *name)
{
    if (progressCallback != 0) { progressCallback(stage, done, total, name); }
}

/**
 * @brief  增量计算标准CRC32，初值和最终异或值均为0xFFFFFFFF
 * @param  crc 上一段内部CRC状态，无量纲
 * @param  buffer 输入数据，length非0时不能为空
 * @param  length 数据长度，单位：字节
 * @retval 未执行最终异或的CRC32状态
 */
static uint32_t updateCrc(uint32_t crc, const void *buffer, uint32_t length)
{
    const uint8_t *bytes = buffer; // 输入数据游标，单位：字节
    uint8_t bit; // 当前字节的位下标，范围：0~7

    while (length-- != 0U) {
        crc ^= *bytes++;
        for (bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) ? 0xEDB88320UL : 0U);
        }
    }
    return crc;
}

/**
 * @brief  只接受S001_至S073_编号素材，WAV扩展名不区分大小写
 * @param  name 输入以零结尾的文件名，不能为空
 * @retval 1 允许导入；0 跳过文件
 */
static uint8_t isSoundFile(const char *name)
{
    size_t length = strlen(name); // 文件名长度，单位：字节
    const char *extension; // 文件扩展名起始指针，无量纲
    if (length <= 4U) return 0U;
    extension = name + length - 4U;
    return ((extension[0] == '.') && ((extension[1] | 32) == 'w') &&
            ((extension[2] | 32) == 'a') && ((extension[3] | 32) == 'v')) ? 1U : 0U;
}

/**
 * @brief  校验已提交的Flash目录，尚未提交或损坏的库不能用于播放
 * @param  无
 * @retval 0 有效；1 读取、校验或布局错误
 */
static uint8_t loadStore(void)
{
    uint32_t i; // 音频目录下标，数组下标
    uint32_t next = STORE_DATA_ADDRESS; // 下一个文件预期地址，单位：字节

    storeStatus.libraryValid = 0U;
    storeStatus.fileCount = 0U;
    storeStatus.usedBytes = 0U;
    storeStatus.headerRead = 0U;
    if (w25Read(0U, &header, sizeof(header)) != 0U) { return 1U; }
    storeStatus.headerRead = 1U;
    memcpy(storeStatus.rawHeader, &header, sizeof(header));
    if ((header.magic != STORE_MAGIC) || (header.version != STORE_VERSION) ||
        (header.count == 0U) || (header.count > AUDIO_MAX_FILES) ||
        (header.total <= STORE_DATA_ADDRESS) || (header.total > W25_CAPACITY) ||
        ((updateCrc(0xFFFFFFFFUL, &header, 20U) ^ 0xFFFFFFFFUL) != header.headerCrc)) {
        return 1U;
    }
    if ((w25Read(STORE_INDEX_ADDRESS, entries, header.count * sizeof(entries[0])) != 0U) ||
        ((updateCrc(0xFFFFFFFFUL, entries, header.count * sizeof(entries[0])) ^
          0xFFFFFFFFUL) != header.indexCrc)) { return 1U; }
    for (i = 0U; i < header.count; ++i) {
        if ((memchr(entries[i].name, '\0', AUDIO_NAME_BYTES) == 0) ||
            (isSoundFile(entries[i].name) == 0U) ||
            (entries[i].address != next) || (entries[i].size < 12U) ||
            (entries[i].size > header.total - next)) { return 1U; }
        next += entries[i].size;
    }
    if (next != header.total) { return 1U; }
    storeStatus.libraryValid = 1U;
    storeStatus.fileCount = header.count;
    storeStatus.usedBytes = header.total;
    return 0U;
}

/**
 * @brief  只扫描TF根目录S001_至S073_编号WAV并预检，不擦除Flash
 * @param  无
 * @retval 0 清单就绪；1 失败，具体原因由audioStoreDiagnostic返回
 */
uint8_t audioStoreInit(void)
{
    static FATFS fileSystem;
    uint8_t result;
    memset(&storeStatus, 0, sizeof(storeStatus));
    memset(&diagnostic, 0, sizeof(diagnostic));
    reportProgress("FLASH_INIT",0U,1U,0);
    if (w25Init() != 0U) return 1U;
    storeStatus.flashReady = 1U;
    reportProgress("FLASH_CHECK",0U,1U,0);
    if(AUDIO_FORCE_IMPORT==0U && loadStore()==0U) {
        reportProgress("REUSE_LIBRARY",header.count,header.count,0); return 0U;
    }
    reportProgress("TF_MOUNT",0U,1U,0);
    if(f_mount(&fileSystem,"0:",1U)!=FR_OK) { (void)f_mount(0,"0:",0U); return 2U; }
    reportProgress("TF_SCAN",0U,0U,0);
    result=scanCard()==0U?importCard():3U;
    (void)f_mount(0,"0:",0U);
    return result;
}
static unsigned nextNameByte(const unsigned char **cursor)
{
    const unsigned char *p = *cursor;
    while (*p == ' ' || *p == '(' || *p == ')' ||
           (*p == 0xA3U && (p[1] == 0xA8U || p[1] == 0xA9U)) ||
           (*p == 0xA1U && p[1] == 0xA1U)) p += *p >= 0x80U ? 2 : 1;
    *cursor = p + (*p != 0U);
    return (*p >= 'A' && *p <= 'Z') ? *p + ('a' - 'A') : *p;
}

static uint8_t sameTrack(const char *a, const char *b)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;
    unsigned x, y;
    do {
        x = nextNameByte(&p);
        y = nextNameByte(&q);
        if (x != y) return 0U;
    } while (x);
    return 1U;
}

uint8_t audioFileOpenTrack(uint8_t number,const char *fallback,AudioFile *file)
{
    uint32_t i,found=AUDIO_MAX_FILES;
    if(!file || !number || number>73U) return 1U;
    for(i=0;i<header.count;i++) {
        const char *n=entries[i].name;
        if(strlen(n)>5U && n[0]=='S' && n[4]=='_' && n[1]=='0'+number/100U &&
           n[2]=='0'+(number/10U)%10U && n[3]=='0'+number%10U) {
            if(found!=AUDIO_MAX_FILES) return 1U;
            found=i;
        }
    }
    if(found==AUDIO_MAX_FILES) return audioFileOpen(fallback,file);
    memset(file,0,sizeof(*file)); file->address=entries[found].address; file->size=entries[found].size;
    return 0U;
}
uint8_t audioFileOpen(const char *prefix, AudioFile *file)
{
    uint32_t i; // 音频目录下标，数组下标
    uint32_t found = AUDIO_MAX_FILES; // 匹配文件下标，无匹配时为上限值
    size_t length; // 前缀长度，单位：字节

    if ((prefix == 0) || (file == 0) || (prefix[0] == '\0')) { return 1U; }
    memset(file, 0, sizeof(*file));
    length = strlen(prefix);
    if (length <= 4U) return 1U;
    for (i = 0U; i < header.count; ++i) {
        const char *name = entries[i].name;
        size_t n = strlen(name);
        if (n > 5U && name[0] == 'S' && name[4] == '_' &&
            name[1] >= '0' && name[1] <= '9' &&
            name[2] >= '0' && name[2] <= '9' &&
            name[3] >= '0' && name[3] <= '9') { name += 5; n -= 5U; }
        if (sameTrack(name, prefix)) {
            if (found != AUDIO_MAX_FILES) { return 1U; }
            found = i;
        }
    }
    if (found == AUDIO_MAX_FILES) { return 1U; }
    file->address = entries[found].address;
    file->size = entries[found].size;
    return 0U;
}

/**
 * @brief  完整读取Flash音频文件并前移位置
 * @param  file 输入输出文件对象，不能为空且须已打开
 * @param  buffer 输出缓冲区，length非0时不能为空
 * @param  length 读取长度，不能超过剩余文件长度，单位：字节
 * @retval 0 成功；1 参数、文件范围或SPI读取错误
 */
uint8_t audioFileRead(AudioFile *file, void *buffer, uint32_t length)
{
    if ((file == 0) || (file->position > file->size) ||
        (length > file->size - file->position) ||
        (w25Read(file->address + file->position, buffer, length) != 0U)) { return 1U; }
    file->position += length;
    return 0U;
}

/**
 * @brief  设置Flash音频文件读取位置
 * @param  file 输入输出文件对象，不能为空且须已打开
 * @param  position 新位置，范围：0~file.size，单位：字节
 * @retval 0 成功；1 参数或位置越界
 */
uint8_t audioFileSeek(AudioFile *file, uint32_t position)
{
    if ((file == 0) || (position > file->size)) { return 1U; }
    file->position = position;
    return 0U;
}

/**
 * @brief  获取实际Flash探测和音频库检查结果，不执行写入
 * @param  无
 * @retval 只读状态指针，始终非空；须先调用audioStoreInit
 */
const AudioStoreStatus *audioStoreStatus(void)
{
    return &storeStatus;
}

/**
 * @brief  获取有效Flash库中一个原始WAV文件名
 * @param  index 文件下标，范围：0~fileCount减1，无量纲
 * @retval 只读文件名；库无效或下标越界时返回空指针
 */
const char *audioStoreFileName(uint32_t index)
{
    if ((storeStatus.libraryValid == 0U) || (index >= storeStatus.fileCount)) { return 0; }
    return entries[index].name;
}

#include "audio_import.inc"
