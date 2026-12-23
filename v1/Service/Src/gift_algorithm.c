/* AUTO-FILE-DOC
 * 文件职责：gift_algorithm 模块。
 * 阅读方法：函数注释列出直接调用者、参数/指针方向和关键位运算；文件级变量的完整引用位置见工程根目录《代码阅读说明.md》。
 * 范围声明：本注释描述当前源码，不替代原理图、电气极性和硬件实测。
 */
#include "gift_algorithm.h"

#include "account.h"
#include "eeprom.h"
#include "gtim.h"
#include "score.h"
#include "setting.h"

#include <stddef.h>
#include <string.h>

#define GIFT_ALGORITHM_MIDDLE_MASK             ((uint16_t)0x00FEU)
#define GIFT_ALGORITHM_PRESET_COUNT            5U
#define GIFT_ALGORITHM_POOL_KIND_COUNT         5U
#define GIFT_ALGORITHM_MANUAL_POOL_TOTAL       100U
#define GIFT_ALGORITHM_MANUAL_KIND_COUNT       8U
#define GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT 6U
#define GIFT_ALGORITHM_MANUAL_DEBT_LIMIT       100
#define GIFT_ALGORITHM_MINI_POOL_MIN           1U
#define GIFT_ALGORITHM_MINI_POOL_MAX           5U
#define GIFT_ALGORITHM_CANDIDATE_MAX           35U

#define GIFT_ALGORITHM_POOL_GIFT_1             0U
#define GIFT_ALGORITHM_POOL_GIFT_2             1U
#define GIFT_ALGORITHM_POOL_COIN_5             2U
#define GIFT_ALGORITHM_POOL_COIN_3             3U
#define GIFT_ALGORITHM_POOL_COIN_10            4U

#define GIFT_ALGORITHM_CATEGORY_DIRECT         0U
#define GIFT_ALGORITHM_CATEGORY_PREP           1U
#define GIFT_ALGORITHM_CATEGORY_SCATTER        2U
#define GIFT_ALGORITHM_CATEGORY_COUNT          3U

/* 预算以百分之一币累计，避免90%等比例每次取整损失。
 * 保底按真实老虎机开奖次数，不再按外部投币每10币送一次3币。 */
#define GIFT_ALGORITHM_BUDGET_SCALE           100ULL
#define GIFT_ALGORITHM_GUARANTEE_MIN          3U
#define GIFT_ALGORITHM_GUARANTEE_MAX          5U
#define GIFT_ALGORITHM_COIN3_STREAK_MAX       3U
#define GIFT_ALGORITHM_HIGH_COIN_STREAK_MAX   2U

#define GIFT_ALGORITHM_STATE_BASE_ADDR         0x0400U
#define GIFT_ALGORITHM_STATE_SLOT_SIZE         128U
#define GIFT_ALGORITHM_STATE_SLOT_COUNT        32U
#define GIFT_ALGORITHM_STATE_MAGIC             0x31414647UL
/* V8按游戏实际消耗建立预算，不再混用现金投币/实物兑出；地址及128字节长度不变。
 * V7及更早记录不沿用：第一次升级以现有账目建立新起点，不能带入循环假亏空。 */
#define GIFT_ALGORITHM_STATE_VERSION           8U

enum
{
    GIFT_ALGORITHM_MANUAL_KIND_GIFT_1 = 0U,
    GIFT_ALGORITHM_MANUAL_KIND_GIFT_2,
    GIFT_ALGORITHM_MANUAL_KIND_GIFT_3,
    GIFT_ALGORITHM_MANUAL_KIND_COIN_10,
    GIFT_ALGORITHM_MANUAL_KIND_COIN_5,
    GIFT_ALGORITHM_MANUAL_KIND_COIN_3,
    GIFT_ALGORITHM_MANUAL_KIND_MISS_TEASE,
    GIFT_ALGORITHM_MANUAL_KIND_MISS_EARLY
};

static const uint8_t s_manual_hit_count[10] =
    {20U, 25U, 30U, 35U, 40U, 50U, 60U, 70U, 80U, 90U};

typedef struct
{
    uint8_t pool_weight[5];
    uint8_t base_pool_count[GIFT_ALGORITHM_POOL_KIND_COUNT];
    uint8_t category_weight[GIFT_ALGORITHM_CATEGORY_COUNT];
    uint8_t future_risk_percent;
} GiftAlgorithm_Preset;

/*
 * 每池40球：送1灯、送2灯、5币、3币、10币。球池只选奖型，不再另掷一次命中率。
 * 难度1→5逐步减少送灯、提高送灯风险预留；P3仍是统一的目标返奖百分比。
 * 5/10币改为少量球，3币承担主要小奖；预算不足时5/10币降档。
 */
static const GiftAlgorithm_Preset s_preset[GIFT_ALGORITHM_PRESET_COUNT] =
{
    { { 5U,10U,15U,30U,40U}, {11U,5U, 8U,14U,2U}, {70U,20U,10U}, 40U },
    { {10U,15U,25U,30U,20U}, {10U,4U, 8U,16U,2U}, {60U,25U,15U}, 55U },
    { {20U,25U,25U,20U,10U}, { 9U,3U, 9U,16U,3U}, {45U,30U,25U}, 70U },
    { {30U,28U,22U,14U, 6U}, { 7U,3U, 9U,18U,3U}, {30U,35U,35U}, 85U },
    { {42U,28U,17U, 9U, 4U}, { 6U,2U,10U,20U,2U}, {20U,35U,45U},100U }
};

/* 策略升级只重建算法基准，不清查账、玩家余额、待发奖励或彩金结算。 */
#pragma pack(push, 1)
typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t length;
    uint32_t sequence;
    uint32_t control_random_state;
    uint32_t pool_random_state;
    uint8_t pool_count[GIFT_ALGORITHM_POOL_KIND_COUNT];
    uint8_t manual_pool_count[GIFT_ALGORITHM_MANUAL_KIND_COUNT];
    int16_t manual_debt[GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT];
    uint16_t gift_one_cost_ema;
    uint16_t gift_two_cost_ema;
    uint16_t manual_settings_signature;
    uint8_t miss_streak;
    uint8_t guarantee_threshold;
    uint8_t consecutive_wins;
    uint8_t active_mini_pool_count;
    uint8_t active_difficulty;
    uint8_t manual_eligibility;
    uint8_t manual_recent_kind;
    uint16_t manual_recent_target_mask;
    uint32_t budget_last_game_use;
    uint64_t normal_target_scaled;
    uint64_t recovery_target_scaled;
    uint8_t recovery_active;
    uint8_t budget_percent;
    uint8_t budget_drop;
    uint8_t budget_initialized;
    /* 由原V8保留字节启用；旧V8记录这里全0，可直接兼容而不重建预算。 */
    uint8_t last_coin_award;
    uint8_t same_coin_streak;
    uint8_t reserved[38];
    uint32_t crc32;
} GiftAlgorithm_StateRecord;
#pragma pack(pop)

typedef char GiftAlgorithm_StateRecordSizeCheck[
    (sizeof(GiftAlgorithm_StateRecord) == GIFT_ALGORITHM_STATE_SLOT_SIZE) ? 1 : -1];

typedef struct
{
    uint16_t mask;
    uint16_t first_mask;
    uint16_t second_mask;
    uint16_t cost;
    uint16_t final_score;
    uint8_t category;
} GiftAlgorithm_Candidate;

static uint8_t s_pool_count[GIFT_ALGORITHM_POOL_KIND_COUNT];
static uint8_t s_manual_pool_count[GIFT_ALGORITHM_MANUAL_KIND_COUNT];
static int16_t s_manual_debt[GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT];
static uint16_t s_manual_settings_signature;
static uint8_t s_manual_eligibility = 0xFFU;
static uint8_t s_manual_recent_kind = 0xFFU;
static uint16_t s_manual_recent_target_mask;
static uint8_t s_miss_streak;
static uint8_t s_guarantee_threshold = GIFT_ALGORITHM_GUARANTEE_MIN;
static uint8_t s_consecutive_wins;
static uint8_t s_last_coin_award;
static uint8_t s_same_coin_streak;
static uint8_t s_active_mini_pool_count = 1U;
static uint8_t s_active_difficulty = 3U;
static uint16_t s_gift_one_cost_ema = 4U;
static uint16_t s_gift_two_cost_ema = 9U;
static uint32_t s_control_random_state = 0x6D2B79F5UL;
static uint32_t s_pool_random_state = 0xA341316CUL;
static uint32_t s_state_sequence;
static uint8_t s_state_next_slot;
static uint32_t s_budget_last_game_use;
/* normal是原目标累计预算；recovery隔离进入回收之前的历史超发，独立按低目标累加。 */
static uint64_t s_normal_target_scaled;
static uint64_t s_recovery_target_scaled;
static uint8_t s_recovery_active;
static uint8_t s_budget_percent;
static uint8_t s_budget_drop;
static uint8_t s_budget_initialized;
/* 首次迁移必须先保存主账再保存算法起点；失败时不允许开奖越过检查点。 */
static uint8_t s_budget_checkpoint_pending;

/**
 * @brief gift_algorithm 模块：计算 CRC（对应符号 GiftAlgorithm_Crc32）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_StateValid、gift_algorithm.c:GiftAlgorithm_SaveState。
 * @局部状态 主要临时变量：bytes、crc、index、bit；均只在本次调用中有效。
 * @param data 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @param length 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint32_t GiftAlgorithm_Crc32(const void *data, uint16_t length)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFUL;
    uint16_t index;
    uint8_t bit;

    for (index = 0U; index < length; index++)
    {
        crc ^= bytes[index];
        for (bit = 0U; bit < 8U; bit++)
        {
            crc = ((crc & 1U) != 0U) ?
                  ((crc >> 1U) ^ 0xEDB88320UL) : (crc >> 1U);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_NextRandom）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_RandomBelow。
 * @局部状态 主要临时变量：value；均只在本次调用中有效。
 * @param state 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint32_t GiftAlgorithm_NextRandom(uint32_t *state)
{
    uint32_t value = *state;

    value ^= value << 13U;
    value ^= value >> 17U;
    value ^= value << 5U;
    if (value == 0U)
    {
        value = 0x9E3779B9UL ^ Gtim_NowMs();
        if (value == 0U)
        {
            value = 1U;
        }
    }
    *state = value;
    return value;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_RandomBelow）。
 * @调用关系 奖型抽球、候选灯选择、手动配球和未中奖动画风格共用随机数生成器。
 * @param state 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @param limit 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint32_t GiftAlgorithm_RandomBelow(uint32_t *state, uint32_t limit)
{
    if (limit == 0U)
    {
        return 0U;
    }
    return GiftAlgorithm_NextRandom(state) % limit;
}

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetDifficulty）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_GetPreset、gift_algorithm.c:GiftAlgorithm_RefillPool、gift_algorithm.c:GiftAlgorithm_DrawPool、gift_algorithm.c:GiftAlgorithm_BuildCandidates、gift_algorithm.c:GiftAlgorithm_Init。
 * @局部状态 主要临时变量：difficulty；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_GetDifficulty(void)
{
    uint8_t difficulty = Setting_GetLotteryDifficulty();

    if ((difficulty < 1U) || (difficulty > GIFT_ALGORITHM_PRESET_COUNT))
    {
        difficulty = 3U;
    }
    return difficulty;
}

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetPreset）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_RefillPool、gift_algorithm.c:GiftAlgorithm_Init、gift_algorithm.c:GiftAlgorithm_Select、gift_algorithm.c:GiftAlgorithm_ResetForAccountClear。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static const GiftAlgorithm_Preset *GiftAlgorithm_GetPreset(void)
{
    return &s_preset[GiftAlgorithm_GetDifficulty() - 1U];
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_CountBits）。
 * @调用关系 送灯候选及手动球池通过本函数统计已亮灯数。
 * @局部状态 主要临时变量：count；均只在本次调用中有效。
 * @param mask 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_CountBits(uint16_t mask)
{
    uint8_t count = 0U;

    while (mask != 0U)
    {
        count = (uint8_t)(count + (uint8_t)(mask & 1U));
        mask >>= 1U;
    }
    return count;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_MaxRun）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_Classify。
 * @局部状态 主要临时变量：channel、current、best；均只在本次调用中有效。
 * @param mask 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_MaxRun(uint16_t mask)
{
    uint8_t channel;
    uint8_t current = 0U;
    uint8_t best = 0U;

    for (channel = 1U; channel <= 7U; channel++)
    {
        if ((mask & (uint16_t)(1U << channel)) != 0U)
        {
            current++;
            if (current > best)
            {
                best = current;
            }
        }
        else
        {
            current = 0U;
        }
    }
    return best;
}

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetOutputMultiplier）。
 * @调用关系 GiftAlgorithm_BuildCandidates、GiftAlgorithm_SelectFunded、GiftAlgorithm_Select。
 * @局部状态 主要临时变量：multiplier；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_GetOutputMultiplier(void)
{
    uint8_t multiplier = 0U;

    if (Setting_IsCoinPayoutEnabled() != 0U)
    {
        multiplier++;
    }
    if (Setting_IsTicketPayoutEnabled() != 0U)
    {
        multiplier++;
    }
    if (Setting_IsCardPayoutEnabled() != 0U)
    {
        multiplier++;
    }
    return (multiplier == 0U) ? 1U : multiplier;
}

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetCommitted）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_Select。
 * @局部状态 主要临时变量：committed、actual；均只在本次调用中有效。
 * @param account 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint64_t GiftAlgorithm_GetCommitted(const Account_Data *account)
{
    /* 新奖励由Game_RecordReturnCommitment记一次；兑现已有游戏币不是新中奖。
     * C2/票/卡实物账仅用于查账，绝不能再取max来改变本算法预算。 */
    return account->return_commitment_total;
}

/* 读取P3/P26并限定合法范围。仅在开奖边界采样，不修改用户保存的P3。 */
static uint8_t GiftAlgorithm_NormalPercent(void)
{
    uint16_t value = Setting_GetValue(SETTING_PARAM_LOTTERY_PAYOUT_PERCENT);
    return (value > 100U) ? 100U : (uint8_t)value;
}
static uint8_t GiftAlgorithm_RecoveryDrop(void)
{
    uint16_t value = Setting_GetValue(SETTING_PARAM_RECOVERY_DROP);
    return (value > SETTING_RECOVERY_DROP_MAX) ? SETTING_RECOVERY_DROP_MAX : (uint8_t)value;
}
static uint8_t GiftAlgorithm_EffectivePercent(void)
{
    if ((s_recovery_active != 0U) && (s_budget_drop < s_budget_percent))
        return (uint8_t)(s_budget_percent - s_budget_drop);
    return (s_recovery_active != 0U) ? 0U : s_budget_percent;
}

/* 每轮重新选择第3/4/5次保底，均等概率；不按难度增加连续空奖上限。 */
static uint8_t GiftAlgorithm_ChooseGuaranteeThreshold(void)
{
    return (uint8_t)(GIFT_ALGORITHM_GUARANTEE_MIN +
        GiftAlgorithm_RandomBelow(&s_control_random_state, 3U));
}

/*
 * 在每次开奖前同步游戏流水（不是C1/C2现金流水）：
 * 1. 成功扣币启动时Account_AddGameUse加1，包含循环币；转屏/投币/兑出不增加预算。
 *    新消耗按上一个开奖边界确定的百分比累计，不回算已有历史预算。
 * 2. 超过正常目标时建立回收预算起点=当前已承诺额，历史超发不再锁死新奖。
 * 3. 回收期间仅后续游戏消耗按P3-P26累计；新奖励仍从回收预算扣除。
 * 4. 总奖励回到正常目标内才退出回收。P26=0仍保底/开奖，但不主动加速回收。
 * 额度计算包含未结算左屏奖，不把它们当作可再次发放的钱。
 */
static int64_t GiftAlgorithm_UpdateBudget(const Account_Data *account,
                                          uint64_t committed)
{
    uint32_t added;
    uint32_t removed;
    uint64_t reduction;
    uint64_t target;
    uint64_t committed_scaled = committed * GIFT_ALGORITHM_BUDGET_SCALE;
    if (s_budget_initialized == 0U)
    {
        /* 显式清账后的新账期从0开始，保留清账后到首次抽奖间已发生的游戏消耗。
         * 版本迁移在Init单独建立起点，不走这里，避免把旧游戏消耗再发一遍预算。 */
        s_budget_percent = GiftAlgorithm_NormalPercent();
        s_budget_drop = GiftAlgorithm_RecoveryDrop();
        s_normal_target_scaled = 0U;
        s_recovery_target_scaled = s_normal_target_scaled;
        s_budget_last_game_use = 0U;
        s_recovery_active = 0U;
        s_budget_initialized = 1U;
    }
    if (account->game_use_total >= s_budget_last_game_use)
    {
        added = account->game_use_total - s_budget_last_game_use;
        s_normal_target_scaled += (uint64_t)added * s_budget_percent;
        if (s_recovery_active != 0U)
            s_recovery_target_scaled += (uint64_t)added * GiftAlgorithm_EffectivePercent();
    }
    else
    {
        /* 退回未完成游戏消耗时撤回相应预算，不能无符号下溢成巨额新增投入。
         * 当前生产流程没有调用RemoveGameUse，此分支保护该接口及账目回退。 */
        removed = s_budget_last_game_use - account->game_use_total;
        reduction = (uint64_t)removed * s_budget_percent;
        s_normal_target_scaled = (s_normal_target_scaled > reduction) ?
                                 s_normal_target_scaled - reduction : 0U;
        reduction = (uint64_t)removed * GiftAlgorithm_EffectivePercent();
        s_recovery_target_scaled = (s_recovery_target_scaled > reduction) ?
                                   s_recovery_target_scaled - reduction : 0U;
    }
    s_budget_last_game_use = account->game_use_total;
    /* 设置在此边界生效：新值只用于之后的游戏消耗，不重算历史流水。 */
    s_budget_percent = GiftAlgorithm_NormalPercent();
    s_budget_drop = GiftAlgorithm_RecoveryDrop();
    if (committed_scaled > s_normal_target_scaled)
    {
        if (s_recovery_active == 0U)
            s_recovery_target_scaled = committed_scaled;
        s_recovery_active = 1U;
    }
    else
    {
        s_recovery_active = 0U;
        s_recovery_target_scaled = s_normal_target_scaled;
    }
    target = (s_recovery_active != 0U) ?
             s_recovery_target_scaled : s_normal_target_scaled;
    if (target >= committed_scaled)
        return (int64_t)((target - committed_scaled) / GIFT_ALGORITHM_BUDGET_SCALE);
    return -(int64_t)((committed_scaled - target + 99U) / GIFT_ALGORITHM_BUDGET_SCALE);
}





/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ChooseWeighted）。
 * @调用关系 GiftAlgorithm_ChooseMiniPoolCount按当前难度选择组合球池数量。
 * @局部状态 主要临时变量：total、pick、index；均只在本次调用中有效。
 * @param weight 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @param count 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_ChooseWeighted(const uint8_t *weight,
                                            uint8_t count)
{
    uint16_t total = 0U;
    uint16_t pick;
    uint8_t index;

    for (index = 0U; index < count; index++)
    {
        total = (uint16_t)(total + weight[index]);
    }
    if (total == 0U)
    {
        return 0U;
    }
    pick = (uint16_t)GiftAlgorithm_RandomBelow(&s_pool_random_state, total);
    for (index = 0U; index < count; index++)
    {
        if (pick < weight[index])
        {
            return index;
        }
        pick = (uint16_t)(pick - weight[index]);
    }
    return (uint8_t)(count - 1U);
}


/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ChooseMiniPoolCount）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_RefillPool。
 * @param preset 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_ChooseMiniPoolCount(
    const GiftAlgorithm_Preset *preset)
{
    return (uint8_t)(1U + GiftAlgorithm_ChooseWeighted(preset->pool_weight, 5U));
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_RefillPool）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_DrawPool、gift_algorithm.c:GiftAlgorithm_Init、gift_algorithm.c:GiftAlgorithm_ResetForAccountClear。
 * @局部状态 主要临时变量：preset、index；均只在本次调用中有效。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static void GiftAlgorithm_RefillPool(void)
{
    const GiftAlgorithm_Preset *preset = GiftAlgorithm_GetPreset();
    uint8_t index;

    s_active_difficulty = GiftAlgorithm_GetDifficulty();
    s_active_mini_pool_count = GiftAlgorithm_ChooseMiniPoolCount(preset);
    if (s_active_mini_pool_count < GIFT_ALGORITHM_MINI_POOL_MIN)
    {
        s_active_mini_pool_count = GIFT_ALGORITHM_MINI_POOL_MIN;
    }
    else if (s_active_mini_pool_count > GIFT_ALGORITHM_MINI_POOL_MAX)
    {
        s_active_mini_pool_count = GIFT_ALGORITHM_MINI_POOL_MAX;
    }

    for (index = 0U; index < GIFT_ALGORITHM_POOL_KIND_COUNT; index++)
    {
        s_pool_count[index] = (uint8_t)
            (preset->base_pool_count[index] * s_active_mini_pool_count);
    }
}

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetPoolTotal）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_DrawPool。
 * @局部状态 主要临时变量：total、index；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint16_t GiftAlgorithm_GetPoolTotal(void)
{
    uint16_t total = 0U;
    uint8_t index;

    for (index = 0U; index < GIFT_ALGORITHM_POOL_KIND_COUNT; index++)
    {
        total = (uint16_t)(total + s_pool_count[index]);
    }
    return total;
}

/**
 * @brief 从当前难度的非放回球池抽取一种奖型；本函数不绘制界面。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_Select。
 * @局部状态 主要临时变量：total、pick、index；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static GiftAlgorithm_AwardType GiftAlgorithm_DrawPool(void)
{
    uint16_t total;
    uint16_t pick;
    uint8_t index;

    if ((GiftAlgorithm_GetPoolTotal() == 0U) ||
        (s_active_difficulty != GiftAlgorithm_GetDifficulty()))
    {
        GiftAlgorithm_RefillPool();
    }
    total = GiftAlgorithm_GetPoolTotal();
    pick = (uint16_t)GiftAlgorithm_RandomBelow(&s_pool_random_state, total);
    for (index = 0U; index < GIFT_ALGORITHM_POOL_KIND_COUNT; index++)
    {
        if (pick < s_pool_count[index])
        {
            s_pool_count[index]--;
            return (index == GIFT_ALGORITHM_POOL_COIN_10) ?
                   GIFT_ALGORITHM_AWARD_COIN_10 :
                   (GiftAlgorithm_AwardType)(index + 1U);
        }
        pick = (uint16_t)(pick - s_pool_count[index]);
    }
    return GIFT_ALGORITHM_AWARD_NONE;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_CalcFutureRisk）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_CalcCandidateCost。
 * @局部状态 主要临时变量：total、count、channel、bit、next_score；均只在本次调用中有效。
 * @param mask 按值传入；函数内部修改不会回写调用方变量。
 * @param current_score 按值传入；函数内部修改不会回写调用方变量。
 * @param multiplier 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint16_t GiftAlgorithm_CalcFutureRisk(uint16_t mask,
                                             uint16_t current_score,
                                             uint8_t multiplier)
{
    uint32_t total = 0U;
    uint8_t count = 0U;
    uint8_t channel;

    for (channel = 1U; channel <= 7U; channel++)
    {
        uint16_t bit = (uint16_t)(1U << channel);
        uint16_t next_score;

        if ((mask & bit) != 0U)
        {
            continue;
        }
        next_score = Score_CalcLineScore((uint16_t)(mask | bit));
        if (next_score > current_score)
        {
            total += (uint32_t)(next_score - current_score) * multiplier;
        }
        count++;
    }
    return (count == 0U) ? 0U : (uint16_t)(total / count);
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_CandidateAllowed）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_BuildCandidates。
 * @param final_score 按值传入；函数内部修改不会回写调用方变量。
 * @param cost 按值传入；函数内部修改不会回写调用方变量。
 * @param headroom 按值传入；函数内部修改不会回写调用方变量。
 * @param difficulty 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_CandidateAllowed(uint16_t final_score,
                                              uint16_t cost,
                                              int64_t headroom,
                                              uint8_t difficulty)
{
    if (final_score < 60U)
    {
        return (headroom >= cost) ? 1U : 0U;
    }
    if (final_score == 60U)
    {
        return (headroom >= cost) ? 1U : 0U;
    }
    if (final_score == 120U)
    {
        /* 难度只抬高大奖所需储备，不再把高难度机器的6连奖彻底关闭。 */
        return (headroom >= (int64_t)cost + 30L +
                (int64_t)(difficulty - 1U) * 15L) ? 1U : 0U;
    }
    if (final_score >= 240U)
    {
        /* 7连240是稀有大奖：所有难度都保留，但必须先积累更厚的返奖预算。 */
        return (headroom >= (int64_t)cost + 120L +
                (int64_t)(difficulty - 1U) * 30L) ? 1U : 0U;
    }
    return 0U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_Classify）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_BuildCandidates。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param candidate_mask 按值传入；函数内部修改不会回写调用方变量。
 * @param base_score 按值传入；函数内部修改不会回写调用方变量。
 * @param final_score 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_Classify(uint16_t occupied,
                                      uint16_t candidate_mask,
                                      uint16_t base_score,
                                      uint16_t final_score)
{
    if (final_score > base_score)
    {
        return GIFT_ALGORITHM_CATEGORY_DIRECT;
    }
    if (GiftAlgorithm_MaxRun((uint16_t)(occupied | candidate_mask)) >
        GiftAlgorithm_MaxRun(occupied))
    {
        return GIFT_ALGORITHM_CATEGORY_PREP;
    }
    return GIFT_ALGORITHM_CATEGORY_SCATTER;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_CalcCandidateCost）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_BuildCandidates。
 * @局部状态 主要临时变量：base_score、final_mask、final_score、direct、future、cost、minimum、ema；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param candidate_mask 按值传入；函数内部修改不会回写调用方变量。
 * @param gift_count 按值传入；函数内部修改不会回写调用方变量。
 * @param preset 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @param multiplier 按值传入；函数内部修改不会回写调用方变量。
 * @param final_score_out 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint16_t GiftAlgorithm_CalcCandidateCost(uint16_t occupied,
                                                uint16_t candidate_mask,
                                                uint8_t gift_count,
                                                const GiftAlgorithm_Preset *preset,
                                                uint8_t multiplier,
                                                uint16_t *final_score_out)
{
    uint16_t base_score = Score_CalcLineScore(occupied);
    uint16_t final_mask = (uint16_t)(occupied | candidate_mask);
    uint16_t final_score = Score_CalcLineScore(final_mask);
    uint16_t direct = (final_score > base_score) ?
                      (uint16_t)((final_score - base_score) * multiplier) : 0U;
    uint16_t future = GiftAlgorithm_CalcFutureRisk(final_mask,
                                                   final_score,
                                                   multiplier);
    uint32_t cost = direct +
                    ((uint32_t)future * preset->future_risk_percent) / 100U;
    uint16_t minimum = (gift_count == 2U) ? 9U : 4U;
    uint16_t ema = (gift_count == 2U) ?
                   s_gift_two_cost_ema : s_gift_one_cost_ema;

    if (cost < minimum)
    {
        cost = minimum;
    }
    if (cost < ema)
    {
        cost = ema;
    }
    if (cost > 65535U)
    {
        cost = 65535U;
    }
    *final_score_out = final_score;
    return (uint16_t)cost;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ChoosePairFirst）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_BuildCandidates。
 * @局部状态 主要临时变量：first、second、bit、score_first、score_second、channel；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param pair_mask 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint16_t GiftAlgorithm_ChoosePairFirst(uint16_t occupied,
                                              uint16_t pair_mask)
{
    uint16_t first = 0U;
    uint16_t second = 0U;
    uint16_t bit;
    uint16_t score_first;
    uint16_t score_second;
    uint8_t channel;

    for (channel = 1U; channel <= 7U; channel++)
    {
        bit = (uint16_t)(1U << channel);
        if ((pair_mask & bit) == 0U)
        {
            continue;
        }
        if (first == 0U)
        {
            first = bit;
        }
        else
        {
            second = bit;
            break;
        }
    }
    if (second == 0U)
    {
        return first;
    }

    /* 70%先揭晓铺垫灯，把直接改善连线的灯留到第二次。 */
    if ((GiftAlgorithm_RandomBelow(&s_control_random_state, 100U) < 70U))
    {
        score_first = Score_CalcLineScore((uint16_t)(occupied | first));
        score_second = Score_CalcLineScore((uint16_t)(occupied | second));
        if (score_first < score_second)
        {
            return first;
        }
        if (score_second < score_first)
        {
            return second;
        }
    }
    return (GiftAlgorithm_RandomBelow(&s_control_random_state, 2U) == 0U) ?
           first : second;
}

/**
 * @brief gift_algorithm 模块：构造（对应符号 GiftAlgorithm_BuildCandidates）。
 * @调用关系 GiftAlgorithm_SelectGift生成能立即增加连线奖励的合法候选。
 * @局部状态 主要临时变量：available、bit1、bit2、bit3、mask、final_score、cost、base_score、count、channel1、channel2、channel3、multiplier、difficulty；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param gift_count 按值传入；函数内部修改不会回写调用方变量。
 * @param headroom 按值传入；函数内部修改不会回写调用方变量。
 * @param preset 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @param candidate 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_BuildCandidates(
    uint16_t occupied,
    uint8_t gift_count,
    int64_t headroom,
    const GiftAlgorithm_Preset *preset,
    GiftAlgorithm_Candidate *candidate)
{
    uint16_t available = (uint16_t)(GIFT_ALGORITHM_MIDDLE_MASK & ~occupied);
    uint16_t bit1;
    uint16_t bit2;
    uint16_t bit3;
    uint16_t mask;
    uint16_t final_score;
    uint16_t cost;
    uint16_t base_score = Score_CalcLineScore(occupied);
    uint8_t count = 0U;
    uint8_t channel1;
    uint8_t channel2;
    uint8_t channel3;
    uint8_t multiplier = GiftAlgorithm_GetOutputMultiplier();
    uint8_t difficulty = GiftAlgorithm_GetDifficulty();

    /* 自动模式：没有底灯不送；每种候选都必须确实增加连线得分。 */
    if ((occupied & GIFT_ALGORITHM_MIDDLE_MASK) == 0U) return 0U;
    for (channel1 = 1U; channel1 <= 7U; channel1++)
    {
        bit1 = (uint16_t)(1U << channel1);
        if ((available & bit1) == 0U)
        {
            continue;
        }

        if (gift_count == 1U)
        {
            mask = bit1;
            cost = GiftAlgorithm_CalcCandidateCost(occupied, mask, 1U,
                                                   preset, multiplier,
                                                   &final_score);
            if ((final_score > base_score) &&
                (GiftAlgorithm_CandidateAllowed(final_score, cost,
                                               headroom, difficulty) != 0U))
            {
                candidate[count].mask = mask;
                candidate[count].first_mask = mask;
                candidate[count].second_mask = 0U;
                candidate[count].cost = cost;
                candidate[count].final_score = final_score;
                candidate[count].category =
                    GiftAlgorithm_Classify(occupied, mask,
                                           base_score, final_score);
                count++;
            }
            continue;
        }

        for (channel2 = (uint8_t)(channel1 + 1U);
             channel2 <= 7U;
             channel2++)
        {
            bit2 = (uint16_t)(1U << channel2);
            if ((available & bit2) == 0U)
            {
                continue;
            }
            if (gift_count == 2U)
            {
                mask = (uint16_t)(bit1 | bit2);
                cost = GiftAlgorithm_CalcCandidateCost(occupied, mask, 2U,
                                                       preset, multiplier,
                                                       &final_score);
                if ((final_score <= base_score) ||
                    (GiftAlgorithm_CandidateAllowed(final_score, cost,
                                                   headroom, difficulty) == 0U))
                {
                    continue;
                }
                candidate[count].mask = mask;
                candidate[count].first_mask =
                    GiftAlgorithm_ChoosePairFirst(occupied, mask);
                candidate[count].second_mask =
                    (uint16_t)(mask & ~candidate[count].first_mask);
                candidate[count].cost = cost;
                candidate[count].final_score = final_score;
                candidate[count].category =
                    GiftAlgorithm_Classify(occupied, mask,
                                           base_score, final_score);
                count++;
                if (count >= GIFT_ALGORITHM_CANDIDATE_MAX)
                {
                    return count;
                }
                continue;
            }

            for (channel3 = (uint8_t)(channel2 + 1U);
                 channel3 <= 7U;
                 channel3++)
            {
                bit3 = (uint16_t)(1U << channel3);
                if ((available & bit3) == 0U)
                {
                    continue;
                }
                mask = (uint16_t)(bit1 | bit2 | bit3);
                cost = GiftAlgorithm_CalcCandidateCost(occupied, mask, 3U,
                                                       preset, multiplier,
                                                       &final_score);
                if ((final_score <= base_score) ||
                    (GiftAlgorithm_CandidateAllowed(final_score, cost,
                                                   headroom, difficulty) == 0U))
                {
                    continue;
                }
                candidate[count].mask = mask;
                candidate[count].first_mask = bit1;
                candidate[count].second_mask = bit2;
                candidate[count].cost = cost;
                candidate[count].final_score = final_score;
                candidate[count].category =
                    GiftAlgorithm_Classify(occupied, mask,
                                           base_score, final_score);
                count++;
                if (count >= GIFT_ALGORITHM_CANDIDATE_MAX)
                {
                    return count;
                }
            }
        }
    }
    return count;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_SelectCandidate）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_SelectGift。
 * @局部状态 主要临时变量：weight、total、pick、best_cost、category_count、category_weight、best_index、index、category、category_share；均只在本次调用中有效。
 * @param candidate 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @param count 按值传入；函数内部修改不会回写调用方变量。
 * @param preset 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @param lit_count 按值传入；函数内部修改不会回写调用方变量。
 * @param headroom 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_SelectCandidate(
    const GiftAlgorithm_Candidate *candidate,
    uint8_t count,
    const GiftAlgorithm_Preset *preset,
    uint8_t lit_count,
    int64_t headroom)
{
    uint32_t weight[GIFT_ALGORITHM_CANDIDATE_MAX];
    uint32_t total = 0U;
    uint32_t pick;
    uint16_t best_cost = 0xFFFFU;
    uint8_t category_count[GIFT_ALGORITHM_CATEGORY_COUNT] = {0U,0U,0U};
    uint8_t category_weight[GIFT_ALGORITHM_CATEGORY_COUNT];
    uint8_t best_index = 0U;
    uint8_t index;

    if (count == 0U)
    {
        return 0U;
    }
    for (index = 0U; index < GIFT_ALGORITHM_CATEGORY_COUNT; index++)
    {
        category_weight[index] = preset->category_weight[index];
    }
    if ((lit_count >= 1U) && (lit_count <= 2U))
    {
        category_weight[GIFT_ALGORITHM_CATEGORY_DIRECT] =
            (uint8_t)(category_weight[GIFT_ALGORITHM_CATEGORY_DIRECT] + 15U);
    }
    else if ((lit_count >= 4U) &&
             (category_weight[GIFT_ALGORITHM_CATEGORY_DIRECT] >= 10U))
    {
        category_weight[GIFT_ALGORITHM_CATEGORY_DIRECT] =
            (uint8_t)(category_weight[GIFT_ALGORITHM_CATEGORY_DIRECT] - 10U);
    }

    for (index = 0U; index < count; index++)
    {
        category_count[candidate[index].category]++;
        if (candidate[index].cost < best_cost)
        {
            best_cost = candidate[index].cost;
            best_index = index;
        }
    }

    /* 已高于目标很多时仍可送灯，但只挑风险最低的合法位置。 */
    if (headroom < -60L)
    {
        return best_index;
    }

    for (index = 0U; index < count; index++)
    {
        uint8_t category = candidate[index].category;
        uint16_t category_share = (uint16_t)
            ((uint16_t)category_weight[category] * 100U /
             category_count[category]);

        weight[index] =
            (category_share * 16U / (uint16_t)(candidate[index].cost + 4U));
        if (weight[index] == 0U)
        {
            weight[index] = 1U;
        }
        /* 大奖候选原本会被cost分母压得几乎抽不到；预算足够时给它们明确但稀有的席位。 */
        if (candidate[index].final_score >= 240U)
        {
            weight[index] *= 8U;
        }
        else if (candidate[index].final_score >= 120U)
        {
            weight[index] *= 5U;
        }
        else if (candidate[index].final_score >= 60U)
        {
            weight[index] *= 3U;
        }
        total += weight[index];
    }
    pick = GiftAlgorithm_RandomBelow(&s_control_random_state, total);
    for (index = 0U; index < count; index++)
    {
        if (pick < weight[index])
        {
            return index;
        }
        pick -= weight[index];
    }
    return best_index;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_SelectGift）。
 * @调用关系 GiftAlgorithm_SelectFunded优先尝试抽中的送灯奖型。
 * @局部状态 主要临时变量：candidate、count、selected、lit_count；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param gift_count 按值传入；函数内部修改不会回写调用方变量。
 * @param headroom 按值传入；函数内部修改不会回写调用方变量。
 * @param preset 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @param result 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_SelectGift(uint16_t occupied,
                                        uint8_t gift_count,
                                        int64_t headroom,
                                        const GiftAlgorithm_Preset *preset,
                                        GiftAlgorithm_Result *result)
{
    GiftAlgorithm_Candidate candidate[GIFT_ALGORITHM_CANDIDATE_MAX];
    uint8_t count;
    uint8_t selected;
    uint8_t lit_count = GiftAlgorithm_CountBits(occupied);

    count = GiftAlgorithm_BuildCandidates(occupied, gift_count, headroom,
                                          preset, candidate);
    if (count == 0U)
    {
        return 0U;
    }
    selected = GiftAlgorithm_SelectCandidate(candidate, count, preset,
                                             lit_count, headroom);
    result->type = (gift_count == 3U) ?
                   GIFT_ALGORITHM_AWARD_GIFT_3 :
                   ((gift_count == 2U) ?
                    GIFT_ALGORITHM_AWARD_GIFT_2 :
                    GIFT_ALGORITHM_AWARD_GIFT_1);
    result->target_mask = candidate[selected].mask;
    result->first_target_mask = candidate[selected].first_mask;
    result->second_target_mask = candidate[selected].second_mask;
    result->reserved_cost = candidate[selected].cost;

    if (gift_count >= 2U)
    {
        s_gift_two_cost_ema = (uint16_t)
            (((uint32_t)s_gift_two_cost_ema * 7U + result->reserved_cost) / 8U);
    }
    else
    {
        s_gift_one_cost_ema = (uint16_t)
            (((uint32_t)s_gift_one_cost_ema * 7U + result->reserved_cost) / 8U);
    }
    return 1U;
}

/**
 * 只预估当前灯型下能够送出的最低结构成本，不产生结果、不更新均值。
 * 返回0xFFFF表示该灯数没有任何通过硬门槛的合法位置。
 */

/**
 * 把球池抽出的基础奖种，按当前亮灯数、返奖率和送灯结构价值做二次定价。
 * 球池继续负责长期不放回波动；本层负责让低灯数时以送灯为主，高价值连线时
 * 再根据返奖余量收紧，而不是先抽到送灯后简单降级成币奖。
 */



static const uint8_t s_manual_setting_index[
    GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT] =
{
    SETTING_PARAM_GIFT_1_TENDENCY,
    SETTING_PARAM_GIFT_2_TENDENCY,
    SETTING_PARAM_GIFT_3_TENDENCY,
    SETTING_PARAM_COIN_10_TENDENCY,
    SETTING_PARAM_COIN_5_TENDENCY,
    SETTING_PARAM_COIN_3_TENDENCY
};

static const GiftAlgorithm_AwardType s_manual_award_type[
    GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT] =
{
    GIFT_ALGORITHM_AWARD_GIFT_1,
    GIFT_ALGORITHM_AWARD_GIFT_2,
    GIFT_ALGORITHM_AWARD_GIFT_3,
    GIFT_ALGORITHM_AWARD_COIN_10,
    GIFT_ALGORITHM_AWARD_COIN_5,
    GIFT_ALGORITHM_AWARD_COIN_3
};

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetManualEligibility）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_RefillManualPool、gift_algorithm.c:GiftAlgorithm_SelectManual。
 * @局部状态 主要临时变量：lit_count、empty_count；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_GetManualEligibility(uint16_t occupied)
{
    uint8_t lit_count = GiftAlgorithm_CountBits(
        (uint16_t)(occupied & GIFT_ALGORITHM_MIDDLE_MASK));
    uint8_t empty_count = (uint8_t)(7U - lit_count);

    if (lit_count == 0U)
    {
        return 0U;
    }
    if (empty_count <= 1U)
    {
        return 1U;
    }
    if (empty_count == 2U)
    {
        return 2U;
    }
    return 3U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ManualAwardAvailable）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_RefillManualPool。
 * @局部状态 主要临时变量：lit_count、empty_count；均只在本次调用中有效。
 * @param kind 按值传入；函数内部修改不会回写调用方变量。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_ManualAwardAvailable(uint8_t kind,
                                                   uint16_t occupied)
{
    uint8_t lit_count = GiftAlgorithm_CountBits(
        (uint16_t)(occupied & GIFT_ALGORITHM_MIDDLE_MASK));
    uint8_t empty_count = (uint8_t)(7U - lit_count);

    if (Setting_GetValue(s_manual_setting_index[kind]) == 0U)
    {
        return 0U;
    }
    if (kind >= GIFT_ALGORITHM_MANUAL_KIND_COIN_10)
    {
        return 1U;
    }
    if (lit_count == 0U)
    {
        return 0U;
    }
    return (empty_count >= (uint8_t)(kind + 1U)) ? 1U : 0U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ClampManualDebt）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_RefillManualPool。
 * @param value 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static int16_t GiftAlgorithm_ClampManualDebt(int32_t value)
{
    if (value > GIFT_ALGORITHM_MANUAL_DEBT_LIMIT)
    {
        return GIFT_ALGORITHM_MANUAL_DEBT_LIMIT;
    }
    if (value < -GIFT_ALGORITHM_MANUAL_DEBT_LIMIT)
    {
        return -GIFT_ALGORITHM_MANUAL_DEBT_LIMIT;
    }
    return (int16_t)value;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_SplitManualMisses）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_RefillManualPool。
 * @局部状态 主要临时变量：tease；均只在本次调用中有效。
 * @param miss_count 按值传入；函数内部修改不会回写调用方变量。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static void GiftAlgorithm_SplitManualMisses(uint8_t miss_count)
{
    uint8_t tease = (uint8_t)(((uint16_t)miss_count * 70U + 50U) / 100U);

    if (miss_count >= 2U)
    {
        if (tease == 0U)
        {
            tease = 1U;
        }
        else if (tease >= miss_count)
        {
            tease = (uint8_t)(miss_count - 1U);
        }
    }
    s_manual_pool_count[GIFT_ALGORITHM_MANUAL_KIND_MISS_TEASE] = tease;
    s_manual_pool_count[GIFT_ALGORITHM_MANUAL_KIND_MISS_EARLY] =
        (uint8_t)(miss_count - tease);
}

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetManualPoolTotal）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_DrawManualKind、gift_algorithm.c:GiftAlgorithm_SelectManual。
 * @局部状态 主要临时变量：total、index；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint16_t GiftAlgorithm_GetManualPoolTotal(void)
{
    uint16_t total = 0U;
    uint8_t index;

    for (index = 0U; index < GIFT_ALGORITHM_MANUAL_KIND_COUNT; index++)
    {
        total = (uint16_t)(total + s_manual_pool_count[index]);
    }
    return total;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_RefillManualPool）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_SelectManual。
 * @局部状态 主要临时变量：score、remainder、score_total、allocated、best_remainder、best_index、intensity、hit_count、miss_count、lit_count、index、level、scaled、paid；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static void GiftAlgorithm_RefillManualPool(uint16_t occupied)
{
    uint32_t score[GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT];
    uint32_t remainder[GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT];
    uint32_t score_total = 0U;
    uint16_t allocated = 0U;
    uint16_t best_remainder;
    uint8_t best_index;
    uint8_t intensity;
    uint8_t hit_count;
    uint8_t miss_count;
    uint8_t lit_count;
    uint8_t index;

    occupied &= GIFT_ALGORITHM_MIDDLE_MASK;
    lit_count = GiftAlgorithm_CountBits(occupied);

    for (index = 0U; index < GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT; index++)
    {
        if (GiftAlgorithm_ManualAwardAvailable(index, occupied) != 0U)
        {
            s_manual_debt[index] = GiftAlgorithm_ClampManualDebt(
                (int32_t)s_manual_debt[index] +
                s_manual_pool_count[index]);
        }
        else if (Setting_GetValue(s_manual_setting_index[index]) == 0U)
        {
            s_manual_debt[index] = 0;
        }
    }
    memset(s_manual_pool_count, 0, sizeof(s_manual_pool_count));

    intensity = (uint8_t)Setting_GetValue(
        SETTING_PARAM_GIFT_AWARD_INTENSITY);
    if (intensity < 1U)
    {
        intensity = 1U;
    }
    else if (intensity > 10U)
    {
        intensity = 10U;
    }
    hit_count = s_manual_hit_count[intensity - 1U];
    miss_count = (uint8_t)(GIFT_ALGORITHM_MANUAL_POOL_TOTAL - hit_count);

    for (index = 0U; index < GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT; index++)
    {
        uint32_t level;

        score[index] = 0U;
        remainder[index] = 0U;
        if (GiftAlgorithm_ManualAwardAvailable(index, occupied) == 0U)
        {
            continue;
        }
        level = Setting_GetValue(s_manual_setting_index[index]);
        score[index] = level * level;

        if ((lit_count >= 1U) && (lit_count <= 2U))
        {
            if (index == GIFT_ALGORITHM_MANUAL_KIND_GIFT_2)
            {
                score[index] = score[index] * 13U / 10U;
            }
            else if (index == GIFT_ALGORITHM_MANUAL_KIND_GIFT_3)
            {
                score[index] = score[index] *
                    ((lit_count == 2U) ? 14U : 12U) / 10U;
            }
        }
        if ((index == s_manual_recent_kind) && (score[index] > 1U))
        {
            score[index] = score[index] * 7U / 10U;
        }
        if (s_manual_debt[index] > 0)
        {
            score[index] += (uint32_t)s_manual_debt[index] * 10U;
        }
        if (score[index] == 0U)
        {
            score[index] = 1U;
        }
        score_total += score[index];
    }

    if (score_total == 0U)
    {
        GiftAlgorithm_SplitManualMisses(GIFT_ALGORITHM_MANUAL_POOL_TOTAL);
    }
    else
    {
        for (index = 0U; index < GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT;
             index++)
        {
            uint32_t scaled;

            if (score[index] == 0U)
            {
                continue;
            }
            scaled = (uint32_t)hit_count * score[index];
            s_manual_pool_count[index] = (uint8_t)(scaled / score_total);
            remainder[index] = scaled % score_total;
            allocated = (uint16_t)(allocated + s_manual_pool_count[index]);
        }
        while (allocated < hit_count)
        {
            best_index = 0xFFU;
            best_remainder = 0U;
            for (index = 0U;
                 index < GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT;
                 index++)
            {
                if ((score[index] != 0U) &&
                    ((best_index == 0xFFU) ||
                     (remainder[index] > best_remainder)))
                {
                    best_index = index;
                    best_remainder = (uint16_t)remainder[index];
                }
            }
            if (best_index == 0xFFU)
            {
                break;
            }
            s_manual_pool_count[best_index]++;
            remainder[best_index] = 0U;
            allocated++;
        }
        for (index = 0U; index < GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT;
             index++)
        {
            if (s_manual_debt[index] > 0)
            {
                int16_t paid = (int16_t)s_manual_pool_count[index];
                if (paid > s_manual_debt[index])
                {
                    paid = s_manual_debt[index];
                }
                s_manual_debt[index] -= paid;
            }
        }
        GiftAlgorithm_SplitManualMisses(miss_count);
    }
    s_manual_settings_signature = Setting_GetGiftStrategySignature();
    s_manual_eligibility = GiftAlgorithm_GetManualEligibility(occupied);
}

/**
 * @brief gift_algorithm 模块：绘制界面（对应符号 GiftAlgorithm_DrawManualKind）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_SelectManual。
 * @局部状态 主要临时变量：total、pick、index；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_DrawManualKind(void)
{
    uint16_t total = GiftAlgorithm_GetManualPoolTotal();
    uint16_t pick;
    uint8_t index;

    if (total == 0U)
    {
        return GIFT_ALGORITHM_MANUAL_KIND_MISS_TEASE;
    }
    pick = (uint16_t)GiftAlgorithm_RandomBelow(&s_pool_random_state, total);
    for (index = 0U; index < GIFT_ALGORITHM_MANUAL_KIND_COUNT; index++)
    {
        if (pick < s_manual_pool_count[index])
        {
            s_manual_pool_count[index]--;
            return index;
        }
        pick = (uint16_t)(pick - s_manual_pool_count[index]);
    }
    return GIFT_ALGORITHM_MANUAL_KIND_MISS_TEASE;
}

/**
 * @brief gift_algorithm 模块：读取（对应符号 GiftAlgorithm_GetLineCount）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_EnumerateCandidates。
 * @局部状态 主要临时变量：tier；均只在本次调用中有效。
 * @param mask 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_GetLineCount(uint16_t mask)
{
    uint8_t tier = Score_GetJackpotTier(mask);

    return (tier >= 5U) ? tier : 4U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ChooseManualRevealOrder）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_EnumerateCandidates。
 * @局部状态 主要临时变量：best_first、best_second、bit、score、best_score、channel；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param mask 按值传入；函数内部修改不会回写调用方变量。
 * @param gift_count 按值传入；函数内部修改不会回写调用方变量。
 * @param first_mask 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @param second_mask 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static void GiftAlgorithm_ChooseManualRevealOrder(
    uint16_t occupied,
    uint16_t mask,
    uint8_t gift_count,
    uint16_t *first_mask,
    uint16_t *second_mask)
{
    uint16_t best_first = 0U;
    uint16_t best_second = 0U;
    uint16_t bit;
    uint16_t score;
    uint16_t best_score = 0xFFFFU;
    uint8_t channel;

    for (channel = 1U; channel <= 7U; channel++)
    {
        bit = (uint16_t)(1U << channel);
        if ((mask & bit) == 0U)
        {
            continue;
        }
        score = Score_CalcLineScore((uint16_t)(occupied | bit));
        if ((score < best_score) ||
            ((score == best_score) &&
             (GiftAlgorithm_RandomBelow(&s_control_random_state, 2U) == 0U)))
        {
            best_score = score;
            best_first = bit;
        }
    }

    if (gift_count >= 2U)
    {
        best_score = 0xFFFFU;
        for (channel = 1U; channel <= 7U; channel++)
        {
            bit = (uint16_t)(1U << channel);
            if (((mask & bit) == 0U) || (bit == best_first))
            {
                continue;
            }
            score = Score_CalcLineScore(
                (uint16_t)(occupied | best_first | bit));
            if ((score < best_score) ||
                ((score == best_score) &&
                 (GiftAlgorithm_RandomBelow(&s_control_random_state, 2U) == 0U)))
            {
                best_score = score;
                best_second = bit;
            }
        }
    }
    *first_mask = best_first;
    *second_mask = best_second;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_EnumerateCandidates）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_SelectManualGift。
 * @局部状态 主要临时变量：available、base_score、bit1、bit2、bit3、mask、final_score、max_line、count、channel1、channel2、channel3；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param gift_count 按值传入；函数内部修改不会回写调用方变量。
 * @param candidate 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_EnumerateCandidates(
    uint16_t occupied,
    uint8_t gift_count,
    GiftAlgorithm_Candidate *candidate)
{
    uint16_t available = (uint16_t)(GIFT_ALGORITHM_MIDDLE_MASK & ~occupied);
    uint16_t base_score = Score_CalcLineScore(occupied);
    uint16_t bit1;
    uint16_t bit2;
    uint16_t bit3;
    uint16_t mask;
    uint16_t final_score;
    uint8_t max_line = (uint8_t)Setting_GetValue(
        SETTING_PARAM_GIFT_MAX_DIRECT_LINE);
    uint8_t count = 0U;
    uint8_t channel1;
    uint8_t channel2;
    uint8_t channel3;

    if ((gift_count == 0U) || (gift_count > 3U))
    {
        return 0U;
    }
    for (channel1 = 1U; channel1 <= 7U; channel1++)
    {
        bit1 = (uint16_t)(1U << channel1);
        if ((available & bit1) == 0U)
        {
            continue;
        }
        if (gift_count == 1U)
        {
            mask = bit1;
            final_score = Score_CalcLineScore((uint16_t)(occupied | mask));
            if (GiftAlgorithm_GetLineCount((uint16_t)(occupied | mask)) >
                max_line)
            {
                continue;
            }
            candidate[count].mask = mask;
            candidate[count].first_mask = mask;
            candidate[count].second_mask = 0U;
            candidate[count].final_score = final_score;
            candidate[count].cost = (final_score > base_score) ?
                                    (uint16_t)(final_score - base_score) : 0U;
            candidate[count].category = 0U;
            count++;
            continue;
        }
        for (channel2 = (uint8_t)(channel1 + 1U);
             channel2 <= 7U;
             channel2++)
        {
            bit2 = (uint16_t)(1U << channel2);
            if ((available & bit2) == 0U)
            {
                continue;
            }
            if (gift_count == 2U)
            {
                mask = (uint16_t)(bit1 | bit2);
                final_score = Score_CalcLineScore(
                    (uint16_t)(occupied | mask));
                if (GiftAlgorithm_GetLineCount((uint16_t)(occupied | mask)) >
                    max_line)
                {
                    continue;
                }
                candidate[count].mask = mask;
                GiftAlgorithm_ChooseManualRevealOrder(
                    occupied, mask, gift_count,
                    &candidate[count].first_mask,
                    &candidate[count].second_mask);
                candidate[count].final_score = final_score;
                candidate[count].cost = (final_score > base_score) ?
                                        (uint16_t)(final_score - base_score) : 0U;
                candidate[count].category = 0U;
                count++;
                continue;
            }
            for (channel3 = (uint8_t)(channel2 + 1U);
                 channel3 <= 7U;
                 channel3++)
            {
                bit3 = (uint16_t)(1U << channel3);
                if ((available & bit3) == 0U)
                {
                    continue;
                }
                mask = (uint16_t)(bit1 | bit2 | bit3);
                final_score = Score_CalcLineScore(
                    (uint16_t)(occupied | mask));
                if (GiftAlgorithm_GetLineCount((uint16_t)(occupied | mask)) >
                    max_line)
                {
                    continue;
                }
                candidate[count].mask = mask;
                GiftAlgorithm_ChooseManualRevealOrder(
                    occupied, mask, gift_count,
                    &candidate[count].first_mask,
                    &candidate[count].second_mask);
                candidate[count].final_score = final_score;
                candidate[count].cost = (final_score > base_score) ?
                                        (uint16_t)(final_score - base_score) : 0U;
                candidate[count].category = 0U;
                count++;
                if (count >= GIFT_ALGORITHM_CANDIDATE_MAX)
                {
                    return count;
                }
            }
        }
    }
    return count;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ScoreManualCandidate）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_SelectManualGift。
 * @局部状态 主要临时变量：final_mask、bit、adjacent、adjacent_tendency、high_tendency、tier、channel、score、line_level；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param candidate 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static int32_t GiftAlgorithm_ScoreManualCandidate(
    uint16_t occupied,
    const GiftAlgorithm_Candidate *candidate)
{
    uint16_t final_mask = (uint16_t)(occupied | candidate->mask);
    uint16_t bit;
    uint8_t adjacent = 0U;
    uint8_t adjacent_tendency = (uint8_t)Setting_GetValue(
        SETTING_PARAM_ADJACENT_GIFT_TENDENCY);
    uint8_t high_tendency = (uint8_t)Setting_GetValue(
        SETTING_PARAM_HIGH_LINE_TENDENCY);
    uint8_t tier = Score_GetJackpotTier(final_mask);
    uint8_t channel;
    int32_t score = 1000L + (int32_t)candidate->cost * 20L;

    for (channel = 1U; channel <= 7U; channel++)
    {
        bit = (uint16_t)(1U << channel);
        if ((candidate->mask & bit) == 0U)
        {
            continue;
        }
        if ((channel > 1U) &&
            ((final_mask & (uint16_t)(bit >> 1U)) != 0U))
        {
            adjacent++;
        }
        if ((channel < 7U) &&
            ((final_mask & (uint16_t)(bit << 1U)) != 0U))
        {
            adjacent++;
        }
    }
    score += (int32_t)adjacent * adjacent_tendency * 80L;

    if (tier >= 5U)
    {
        int32_t line_level = (int32_t)(tier - 4U);
        score += line_level * high_tendency * 200L;
        score -= line_level * (10L - high_tendency) * 120L;
    }
    if (candidate->mask == s_manual_recent_target_mask)
    {
        score -= 2000L;
    }
    return score;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_SelectManualGift）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_SelectManual。
 * @局部状态 主要临时变量：candidate、best_score、score、count、selected、ties、index；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param gift_count 按值传入；函数内部修改不会回写调用方变量。
 * @param result 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_SelectManualGift(uint16_t occupied,
                                               uint8_t gift_count,
                                               GiftAlgorithm_Result *result)
{
    GiftAlgorithm_Candidate candidate[GIFT_ALGORITHM_CANDIDATE_MAX];
    int32_t best_score = (-2147483647L - 1L);
    int32_t score;
    uint8_t count;
    uint8_t selected = 0U;
    uint8_t ties = 0U;
    uint8_t index;

    count = GiftAlgorithm_EnumerateCandidates(occupied, gift_count, candidate);
    for (index = 0U; index < count; index++)
    {
        score = GiftAlgorithm_ScoreManualCandidate(occupied,
                                                    &candidate[index]);
        if (score > best_score)
        {
            best_score = score;
            selected = index;
            ties = 1U;
        }
        else if (score == best_score)
        {
            ties++;
            if (GiftAlgorithm_RandomBelow(&s_control_random_state, ties) == 0U)
            {
                selected = index;
            }
        }
    }
    if (count == 0U)
    {
        return 0U;
    }
    result->target_mask = candidate[selected].mask;
    result->first_target_mask = candidate[selected].first_mask;
    result->second_target_mask = candidate[selected].second_mask;
    result->reserved_cost = candidate[selected].cost;
    s_manual_recent_target_mask = result->target_mask;
    return 1U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_SelectManualCoinFallback）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_SelectManual。
 * @局部状态 主要临时变量：weight、total、pick、offset、level、kind；均只在本次调用中有效。
 * @param result 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_SelectManualCoinFallback(
    GiftAlgorithm_Result *result)
{
    uint16_t weight[3];
    uint16_t total = 0U;
    uint16_t pick;
    uint8_t offset;

    for (offset = 0U; offset < 3U; offset++)
    {
        uint16_t level = Setting_GetValue(
            s_manual_setting_index[GIFT_ALGORITHM_MANUAL_KIND_COIN_10 +
                                   offset]);
        weight[offset] = (uint16_t)(level * level);
        total = (uint16_t)(total + weight[offset]);
    }
    if (total == 0U)
    {
        return 0U;
    }
    pick = (uint16_t)GiftAlgorithm_RandomBelow(&s_control_random_state,
                                                total);
    for (offset = 0U; offset < 3U; offset++)
    {
        if (pick < weight[offset])
        {
            uint8_t kind = (uint8_t)(
                GIFT_ALGORITHM_MANUAL_KIND_COIN_10 + offset);
            result->type = s_manual_award_type[kind];
            result->reserved_cost = (offset == 0U) ? 10U :
                                    ((offset == 1U) ? 5U : 3U);
            s_manual_recent_kind = kind;
            return 1U;
        }
        pick = (uint16_t)(pick - weight[offset]);
    }
    return 0U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_SelectManual）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_Select。
 * @局部状态 主要临时变量：kind、gift_count；均只在本次调用中有效。
 * @param occupied 按值传入；函数内部修改不会回写调用方变量。
 * @param result 输入/输出指针（函数可能通过它回写结果）；调用方必须保证地址有效且容量满足接口约定。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static void GiftAlgorithm_SelectManual(uint16_t occupied,
                                       GiftAlgorithm_Result *result)
{
    uint8_t kind;
    uint8_t gift_count;

    if ((GiftAlgorithm_GetManualPoolTotal() == 0U) ||
        (s_manual_settings_signature != Setting_GetGiftStrategySignature()) ||
        (s_manual_eligibility != GiftAlgorithm_GetManualEligibility(occupied)))
    {
        GiftAlgorithm_RefillManualPool(occupied);
    }
    kind = GiftAlgorithm_DrawManualKind();
    if (kind == GIFT_ALGORITHM_MANUAL_KIND_MISS_TEASE)
    {
        result->miss_style = GIFT_ALGORITHM_MISS_TEASE;
        return;
    }
    if (kind == GIFT_ALGORITHM_MANUAL_KIND_MISS_EARLY)
    {
        result->miss_style = GIFT_ALGORITHM_MISS_EARLY_MISMATCH;
        return;
    }

    result->type = s_manual_award_type[kind];
    if (kind <= GIFT_ALGORITHM_MANUAL_KIND_GIFT_3)
    {
        gift_count = (uint8_t)(kind + 1U);
        if (GiftAlgorithm_SelectManualGift(occupied, gift_count, result) == 0U)
        {
            result->type = GIFT_ALGORITHM_AWARD_NONE;
            if (GiftAlgorithm_SelectManualCoinFallback(result) == 0U)
            {
                result->miss_style = GIFT_ALGORITHM_MISS_TEASE;
            }
            return;
        }
    }
    else
    {
        result->reserved_cost = (kind == GIFT_ALGORITHM_MANUAL_KIND_COIN_10) ?
                                10U :
                                ((kind == GIFT_ALGORITHM_MANUAL_KIND_COIN_5) ?
                                 5U : 3U);
    }
    s_manual_recent_kind = kind;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ChooseAutomaticMissStyle）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_Select。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static GiftAlgorithm_MissStyle GiftAlgorithm_ChooseAutomaticMissStyle(void)
{
    return (GiftAlgorithm_RandomBelow(&s_control_random_state, 100U) < 70U) ?
           GIFT_ALGORITHM_MISS_TEASE :
           GIFT_ALGORITHM_MISS_EARLY_MISMATCH;
}

/**
 * @brief gift_algorithm 模块：校验（对应符号 GiftAlgorithm_StateValid）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_LoadState。
 * @局部状态 主要临时变量：total、manual_total、index；均只在本次调用中有效。
 * @param record 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_StateValid(const GiftAlgorithm_StateRecord *record)
{
    uint16_t total = 0U;
    uint16_t manual_total = 0U;
    uint8_t index;

    if ((record->magic != GIFT_ALGORITHM_STATE_MAGIC) ||
        (record->version != GIFT_ALGORITHM_STATE_VERSION) ||
        (record->length != sizeof(GiftAlgorithm_StateRecord)) ||
        (record->active_mini_pool_count < GIFT_ALGORITHM_MINI_POOL_MIN) ||
        (record->active_mini_pool_count > GIFT_ALGORITHM_MINI_POOL_MAX) ||
        (record->active_difficulty < 1U) ||
        (record->active_difficulty > GIFT_ALGORITHM_PRESET_COUNT) ||
        (record->guarantee_threshold < GIFT_ALGORITHM_GUARANTEE_MIN) ||
        (record->guarantee_threshold > GIFT_ALGORITHM_GUARANTEE_MAX) ||
        (record->miss_streak >= record->guarantee_threshold) ||
        (record->recovery_active > 1U) || (record->budget_initialized > 1U) ||
        (record->same_coin_streak > GIFT_ALGORITHM_COIN3_STREAK_MAX) ||
        (((record->last_coin_award == GIFT_ALGORITHM_AWARD_COIN_5) ||
          (record->last_coin_award == GIFT_ALGORITHM_AWARD_COIN_10)) &&
         (record->same_coin_streak > GIFT_ALGORITHM_HIGH_COIN_STREAK_MAX)) ||
        ((record->last_coin_award != GIFT_ALGORITHM_AWARD_NONE) &&
         (record->last_coin_award != GIFT_ALGORITHM_AWARD_COIN_3) &&
         (record->last_coin_award != GIFT_ALGORITHM_AWARD_COIN_5) &&
         (record->last_coin_award != GIFT_ALGORITHM_AWARD_COIN_10)) ||
        ((record->last_coin_award == GIFT_ALGORITHM_AWARD_NONE) &&
         (record->same_coin_streak != 0U)) ||
        (record->budget_percent > 100U) || (record->budget_drop > SETTING_RECOVERY_DROP_MAX))
    {
        return 0U;
    }
    for (index = 0U; index < GIFT_ALGORITHM_POOL_KIND_COUNT; index++)
    {
        total = (uint16_t)(total + record->pool_count[index]);
    }
    if (total > (uint16_t)(40U * GIFT_ALGORITHM_MINI_POOL_MAX))
    {
        return 0U;
    }
    for (index = 0U; index < GIFT_ALGORITHM_MANUAL_KIND_COUNT; index++)
    {
        manual_total = (uint16_t)(manual_total +
                                  record->manual_pool_count[index]);
    }
    if (manual_total > GIFT_ALGORITHM_MANUAL_POOL_TOTAL)
    {
        return 0U;
    }
    for (index = 0U; index < GIFT_ALGORITHM_MANUAL_AWARD_KIND_COUNT; index++)
    {
        if ((record->manual_debt[index] > GIFT_ALGORITHM_MANUAL_DEBT_LIMIT) ||
            (record->manual_debt[index] < -GIFT_ALGORITHM_MANUAL_DEBT_LIMIT))
        {
            return 0U;
        }
    }
    return (record->crc32 ==
            GiftAlgorithm_Crc32(record,
                (uint16_t)offsetof(GiftAlgorithm_StateRecord, crc32))) ? 1U : 0U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_IsNewer）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_LoadState。
 * @param candidate 按值传入；函数内部修改不会回写调用方变量。
 * @param current 按值传入；函数内部修改不会回写调用方变量。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_IsNewer(uint32_t candidate, uint32_t current)
{
    return ((int32_t)(candidate - current) > 0) ? 1U : 0U;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_ApplyState）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_LoadState。
 * @param record 只读输入指针；调用方必须保证地址有效且容量满足接口约定。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static void GiftAlgorithm_ApplyState(const GiftAlgorithm_StateRecord *record)
{
    memcpy(s_pool_count, record->pool_count, sizeof(s_pool_count));
    memcpy(s_manual_pool_count, record->manual_pool_count,
           sizeof(s_manual_pool_count));
    memcpy(s_manual_debt, record->manual_debt, sizeof(s_manual_debt));
    s_miss_streak = record->miss_streak;
    s_guarantee_threshold = record->guarantee_threshold;
    s_consecutive_wins = record->consecutive_wins;
    s_last_coin_award = record->last_coin_award;
    s_same_coin_streak = record->same_coin_streak;
    s_active_mini_pool_count = record->active_mini_pool_count;
    s_active_difficulty = record->active_difficulty;
    s_gift_one_cost_ema = record->gift_one_cost_ema;
    s_gift_two_cost_ema = record->gift_two_cost_ema;
    s_manual_settings_signature = record->manual_settings_signature;
    s_manual_eligibility = record->manual_eligibility;
    s_manual_recent_kind = record->manual_recent_kind;
    s_manual_recent_target_mask = record->manual_recent_target_mask;
    s_control_random_state = record->control_random_state;
    s_pool_random_state = record->pool_random_state;
    s_state_sequence = record->sequence;
    s_budget_last_game_use = record->budget_last_game_use;
    s_normal_target_scaled = record->normal_target_scaled;
    s_recovery_target_scaled = record->recovery_target_scaled;
    s_recovery_active = record->recovery_active;
    s_budget_percent = record->budget_percent;
    s_budget_drop = record->budget_drop;
    s_budget_initialized = record->budget_initialized;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_LoadState）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_Init。
 * @局部状态 主要临时变量：record、selected、found、slot、address；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_LoadState(void)
{
    GiftAlgorithm_StateRecord record;
    GiftAlgorithm_StateRecord selected;
    uint8_t found = 0U;
    uint8_t slot;

    if (Eeprom_IsReady() == 0U)
    {
        return 0U;
    }
    for (slot = 0U; slot < GIFT_ALGORITHM_STATE_SLOT_COUNT; slot++)
    {
        uint16_t address = (uint16_t)(GIFT_ALGORITHM_STATE_BASE_ADDR +
            (uint16_t)slot * GIFT_ALGORITHM_STATE_SLOT_SIZE);

        if ((Eeprom_Read(address, (uint8_t *)&record, sizeof(record)) == 0U) ||
            (GiftAlgorithm_StateValid(&record) == 0U))
        {
            continue;
        }
        if ((found == 0U) ||
            (GiftAlgorithm_IsNewer(record.sequence, selected.sequence) != 0U))
        {
            selected = record;
            s_state_next_slot = (uint8_t)((slot + 1U) %
                                          GIFT_ALGORITHM_STATE_SLOT_COUNT);
            found = 1U;
        }
    }
    if (found != 0U)
    {
        GiftAlgorithm_ApplyState(&selected);
    }
    return found;
}

/**
 * @brief gift_algorithm 模块：执行内部处理（对应符号 GiftAlgorithm_SaveState）。
 * @调用关系 直接调用者：gift_algorithm.c:GiftAlgorithm_Init、gift_algorithm.c:GiftAlgorithm_Select、gift_algorithm.c:GiftAlgorithm_ResetForAccountClear。
 * @局部状态 主要临时变量：record、address；均只在本次调用中有效。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
static uint8_t GiftAlgorithm_SaveState(void)
{
    GiftAlgorithm_StateRecord record;
    uint16_t address;

    if (Eeprom_IsReady() == 0U)
    {
        return 0U;
    }
    memset(&record, 0, sizeof(record));
    record.magic = GIFT_ALGORITHM_STATE_MAGIC;
    record.version = GIFT_ALGORITHM_STATE_VERSION;
    record.length = sizeof(record);
    record.sequence = s_state_sequence + 1U;
    record.control_random_state = s_control_random_state;
    record.pool_random_state = s_pool_random_state;
    memcpy(record.pool_count, s_pool_count, sizeof(s_pool_count));
    memcpy(record.manual_pool_count, s_manual_pool_count,
           sizeof(s_manual_pool_count));
    memcpy(record.manual_debt, s_manual_debt, sizeof(s_manual_debt));
    record.miss_streak = s_miss_streak;
    record.guarantee_threshold = s_guarantee_threshold;
    record.consecutive_wins = s_consecutive_wins;
    record.last_coin_award = s_last_coin_award;
    record.same_coin_streak = s_same_coin_streak;
    record.active_mini_pool_count = s_active_mini_pool_count;
    record.active_difficulty = s_active_difficulty;
    record.gift_one_cost_ema = s_gift_one_cost_ema;
    record.gift_two_cost_ema = s_gift_two_cost_ema;
    record.manual_settings_signature = s_manual_settings_signature;
    record.manual_eligibility = s_manual_eligibility;
    record.manual_recent_kind = s_manual_recent_kind;
    record.manual_recent_target_mask = s_manual_recent_target_mask;
    record.budget_last_game_use = s_budget_last_game_use;
    record.normal_target_scaled = s_normal_target_scaled;
    record.recovery_target_scaled = s_recovery_target_scaled;
    record.recovery_active = s_recovery_active;
    record.budget_percent = s_budget_percent;
    record.budget_drop = s_budget_drop;
    record.budget_initialized = s_budget_initialized;
    record.crc32 = GiftAlgorithm_Crc32(&record,
        (uint16_t)offsetof(GiftAlgorithm_StateRecord, crc32));
    address = (uint16_t)(GIFT_ALGORITHM_STATE_BASE_ADDR +
        (uint16_t)s_state_next_slot * GIFT_ALGORITHM_STATE_SLOT_SIZE);
    if (Eeprom_Write(address, (const uint8_t *)&record, sizeof(record)) == 0U)
    {
        return 0U;
    }
    s_state_sequence = record.sequence;
    s_state_next_slot = (uint8_t)((s_state_next_slot + 1U) %
                                  GIFT_ALGORITHM_STATE_SLOT_COUNT);
    return 1U;
}

/**
 * @brief gift_algorithm 模块：初始化（对应符号 GiftAlgorithm_Init）。
 * @调用关系 直接调用者：lottery.c:Lottery_Init。
 * @note 位移及按位与/或用于寄存器、掩码或小端字段拼装，不是逻辑与/或。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
void GiftAlgorithm_Init(void)
{
    Account_Data account;
    Account_GetData(&account);
    s_budget_last_game_use = account.game_use_total;
    s_budget_percent = GiftAlgorithm_NormalPercent();
    s_budget_drop = GiftAlgorithm_RecoveryDrop();
    /* 第一次V8启动采用中性起点：历史游戏和历史奖励同时截断，不补发历史预算、
     * 不继承V7假亏空。左屏旧奖仍预留，之后左->中->右结算不凭空增加支出。
     * 右/中屏奖励已在return_commitment_total中，不能再把余额加一遍。 */
    s_normal_target_scaled = (GiftAlgorithm_GetCommitted(&account) +
        (uint64_t)account.game_score * GiftAlgorithm_GetOutputMultiplier()) *
        GIFT_ALGORITHM_BUDGET_SCALE;
    s_recovery_target_scaled = s_normal_target_scaled;
    s_recovery_active = 0U;
    s_budget_initialized = 1U;
    s_budget_checkpoint_pending = 0U;
    memset(s_pool_count, 0, sizeof(s_pool_count));
    memset(s_manual_pool_count, 0, sizeof(s_manual_pool_count));
    memset(s_manual_debt, 0, sizeof(s_manual_debt));
    s_manual_settings_signature = Setting_GetGiftStrategySignature();
    s_manual_eligibility = 0xFFU;
    s_manual_recent_kind = 0xFFU;
    s_manual_recent_target_mask = 0U;
    s_miss_streak = 0U;
    s_consecutive_wins = 0U;
    s_last_coin_award = GIFT_ALGORITHM_AWARD_NONE;
    s_same_coin_streak = 0U;
    s_active_mini_pool_count = 1U;
    s_active_difficulty = GiftAlgorithm_GetDifficulty();
    s_gift_one_cost_ema = 4U;
    s_gift_two_cost_ema = 9U;
    s_control_random_state ^= (Gtim_NowMs() | 1U);
    s_pool_random_state ^= ((Gtim_NowMs() << 1U) | 1U);
    s_state_sequence = 0U;
    s_state_next_slot = 0U;

    if (GiftAlgorithm_LoadState() == 0U)
    {
        s_guarantee_threshold = GiftAlgorithm_ChooseGuaranteeThreshold();
        GiftAlgorithm_RefillPool();
        s_budget_checkpoint_pending = 1U;
        if ((Account_SaveNow() != 0U) && (GiftAlgorithm_SaveState() != 0U))
            s_budget_checkpoint_pending = 0U;
    }
}

/* 调用者Select；仅构造老虎机结果，最终奖励仍由原游戏结算流程入账和发放。 */
static void GiftAlgorithm_SetCoin(uint8_t coins, uint8_t multiplier,
                                  GiftAlgorithm_Result *result)
{
    result->type = (coins == 10U) ? GIFT_ALGORITHM_AWARD_COIN_10 :
                   ((coins == 5U) ? GIFT_ALGORITHM_AWARD_COIN_5 :
                                    GIFT_ALGORITHM_AWARD_COIN_3);
    result->reserved_cost = (uint16_t)(coins * multiplier);
}

/*
 * 有余额的普通开奖：先按当前难度球池选择奖型。
 * 送灯仍要求已有底灯且立即增加连线得分；承担不起就改发币，不随机判空。
 * 正常期保留旧规则：可用预算达到20币时，非送灯奖自动升级为10币。
 * 回收期不套用自动10币：不发普通10币，只有抽到10币且额度够时降为5币。
 */
static void GiftAlgorithm_SelectFunded(uint16_t occupied, int64_t headroom,
                                       GiftAlgorithm_Result *result)
{
    const GiftAlgorithm_Preset *preset = GiftAlgorithm_GetPreset();
    GiftAlgorithm_AwardType drawn = GiftAlgorithm_DrawPool();
    uint8_t multiplier = GiftAlgorithm_GetOutputMultiplier();
    uint8_t gifts = (drawn == GIFT_ALGORITHM_AWARD_GIFT_2) ? 2U :
                    ((drawn == GIFT_ALGORITHM_AWARD_GIFT_1) ? 1U : 0U);
    uint8_t coins = 3U;

    while (gifts != 0U)
    {
        if (GiftAlgorithm_SelectGift(occupied, gifts,
                headroom - (int64_t)(3U * multiplier), preset, result) != 0U)
            return;
        gifts--;
    }
    if (s_recovery_active != 0U)
    {
        if ((drawn == GIFT_ALGORITHM_AWARD_COIN_10) &&
            (headroom >= (int64_t)(8U * multiplier)))
            coins = 5U;
    }
    else if (headroom >= (int64_t)(20U * multiplier))
        coins = 10U;
    else if ((drawn == GIFT_ALGORITHM_AWARD_COIN_10) &&
             (headroom >= (int64_t)(13U * multiplier)))
        coins = 10U;
    else if (((drawn == GIFT_ALGORITHM_AWARD_COIN_5) ||
              (drawn == GIFT_ALGORITHM_AWARD_COIN_10)) &&
             (headroom >= (int64_t)(8U * multiplier)))
        coins = 5U;
    GiftAlgorithm_SetCoin(coins, multiplier, result);
}

/*
 * Lottery_SelectAward唯一生产调用者。普通奖使用当前正常/回收预算，球池无空球。
 * 预算不足时仍有第3/4/5次必出3或5的保底，包括右屏循环游戏币触发的抽奖。
 * 保底优先于目标率；不能保证高自然奖或高频抽奖下仍精确P3，不能抹掉账目。
 */
void GiftAlgorithm_Select(uint16_t occupied_mask,
                          GiftAlgorithm_Result *result)
{
    Account_Data account;
    uint64_t committed;
    int64_t headroom;
    uint8_t old_miss = s_miss_streak;
    uint8_t old_threshold = s_guarantee_threshold;
    uint8_t old_consecutive = s_consecutive_wins;
    uint8_t old_last_coin = s_last_coin_award;
    uint8_t old_same_coin = s_same_coin_streak;
    uint8_t multiplier = GiftAlgorithm_GetOutputMultiplier();
    uint8_t five_percent;

    if (result == NULL) return;
    memset(result, 0, sizeof(*result));
    if (s_budget_checkpoint_pending != 0U)
    {
        if ((Account_SaveNow() == 0U) || (GiftAlgorithm_SaveState() == 0U))
            return;
        s_budget_checkpoint_pending = 0U;
    }
    Account_GetData(&account);
    /* 主账先落盘，再推进游戏消耗检查点；掉电后不能把同一段循环消耗重复计入。 */
    if ((account.game_use_total != s_budget_last_game_use) &&
        (Account_SaveNow() == 0U))
        return;
    occupied_mask &= GIFT_ALGORITHM_MIDDLE_MASK;
    committed = GiftAlgorithm_GetCommitted(&account);
    committed += (uint64_t)Score_CalcLineScore(occupied_mask) * multiplier;
    headroom = GiftAlgorithm_UpdateBudget(&account, committed);

    if (Setting_GetValue(SETTING_PARAM_GIFT_CONTROL_MODE) == 0U)
    {
        /* 手动球池配方保持原样，不计自动保底，但预算跟踪真实账户变化。 */
        GiftAlgorithm_SelectManual(occupied_mask, result);
        if (GiftAlgorithm_SaveState() == 0U) memset(result, 0, sizeof(*result));
        return;
    }

    if ((s_budget_percent != 0U) &&
        !((s_recovery_active != 0U) && (s_consecutive_wins != 0U)))
    {
        if ((uint16_t)s_miss_streak + 1U >= s_guarantee_threshold)
        {
            /* 到选定第3/4/5次，无论赤字深浅都必须中3或5；难度只改金额分布。 */
            five_percent = (uint8_t)(45U - GiftAlgorithm_GetDifficulty() * 5U);
            if (s_recovery_active != 0U) five_percent /= 2U;
            GiftAlgorithm_SetCoin(
                (GiftAlgorithm_RandomBelow(&s_control_random_state, 100U) <
                 five_percent) ? 5U : 3U, multiplier, result);
        }
        else if (headroom >= (int64_t)(((s_recovery_active != 0U) ? 5U : 3U) * multiplier))
            GiftAlgorithm_SelectFunded(occupied_mask, headroom, result);
    }
    /* 正常期限制相同币奖连续出现：3币最多3次，5/10币各最多2次。
     * 达到上限时本次改为空奖；送灯或不同币奖会重新开始计数。 */
    if ((s_recovery_active == 0U) &&
        (((result->type == GIFT_ALGORITHM_AWARD_COIN_3) &&
          (s_last_coin_award == result->type) &&
          (s_same_coin_streak >= GIFT_ALGORITHM_COIN3_STREAK_MAX)) ||
         (((result->type == GIFT_ALGORITHM_AWARD_COIN_5) ||
           (result->type == GIFT_ALGORITHM_AWARD_COIN_10)) &&
          (s_last_coin_award == result->type) &&
          (s_same_coin_streak >= GIFT_ALGORITHM_HIGH_COIN_STREAK_MAX))))
    {
        memset(result, 0, sizeof(*result));
    }
    if (result->type != GIFT_ALGORITHM_AWARD_NONE)
    {
        /* 币奖或实际增加连线奖励的送灯都结束本轮。原Game流程记录全部奖励。 */
        s_miss_streak = 0U;
        s_guarantee_threshold = GiftAlgorithm_ChooseGuaranteeThreshold();
        if (s_consecutive_wins < 255U) s_consecutive_wins++;
        if ((result->type == GIFT_ALGORITHM_AWARD_COIN_3) ||
            (result->type == GIFT_ALGORITHM_AWARD_COIN_5) ||
            (result->type == GIFT_ALGORITHM_AWARD_COIN_10))
        {
            if (s_last_coin_award == result->type)
            {
                if (s_same_coin_streak < 255U) s_same_coin_streak++;
            }
            else
            {
                s_last_coin_award = (uint8_t)result->type;
                s_same_coin_streak = 1U;
            }
        }
        else
        {
            s_last_coin_award = GIFT_ALGORITHM_AWARD_NONE;
            s_same_coin_streak = 0U;
        }
    }
    else
    {
        result->miss_style = GiftAlgorithm_ChooseAutomaticMissStyle();
        if ((s_budget_percent != 0U) && (s_miss_streak + 1U < s_guarantee_threshold))
            s_miss_streak++;
        s_consecutive_wins = 0U;
        s_last_coin_award = GIFT_ALGORITHM_AWARD_NONE;
        s_same_coin_streak = 0U;
    }
    if (GiftAlgorithm_SaveState() == 0U)
    {
        /* 保存失败没有发奖，不能把保底轮次当成已完成；下次仍保留原进度。 */
        s_miss_streak = old_miss;
        s_guarantee_threshold = old_threshold;
        s_consecutive_wins = old_consecutive;
        s_last_coin_award = old_last_coin;
        s_same_coin_streak = old_same_coin;
        memset(result, 0, sizeof(*result));
    }
}

/**
 * @brief gift_algorithm 模块：设置（对应符号 GiftAlgorithm_ResetForAccountClear）。
 * @调用关系 直接调用者：lottery.c:Lottery_ResetForAccountClear。
 * @return 返回值含义由声明类型和调用处分支共同约定；0/1 通常表示失败/成功或否/是。
 * @note AUTO-DOC：调用关系由本工程源码静态检索生成；硬件向量和函数指针调用需结合工程文件确认。
 */
uint8_t GiftAlgorithm_ResetForAccountClear(void)
{
    Account_Data account;
    Account_GetData(&account);
    /* 调用发生在Account_ClearBookData前，标记待重建；不把旧预算带入新账期。 */
    s_budget_last_game_use = account.game_use_total;
    s_normal_target_scaled = 0U;
    s_recovery_target_scaled = 0U;
    s_recovery_active = 0U;
    s_budget_initialized = 0U;
    memset(s_pool_count, 0, sizeof(s_pool_count));
    memset(s_manual_pool_count, 0, sizeof(s_manual_pool_count));
    memset(s_manual_debt, 0, sizeof(s_manual_debt));
    s_manual_settings_signature = Setting_GetGiftStrategySignature();
    s_manual_eligibility = 0xFFU;
    s_manual_recent_kind = 0xFFU;
    s_manual_recent_target_mask = 0U;
    s_miss_streak = 0U;
    s_consecutive_wins = 0U;
    s_last_coin_award = GIFT_ALGORITHM_AWARD_NONE;
    s_same_coin_streak = 0U;
    s_gift_one_cost_ema = 4U;
    s_gift_two_cost_ema = 9U;
    s_guarantee_threshold = GiftAlgorithm_ChooseGuaranteeThreshold();
    GiftAlgorithm_RefillPool();
    return GiftAlgorithm_SaveState();
}
