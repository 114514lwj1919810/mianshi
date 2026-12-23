/* AUTO-FILE-DOC
 * 文件职责：gift_algorithm 模块。
 * 阅读方法：函数注释列出直接调用者、参数/指针方向和关键位运算；文件级变量的完整引用位置见工程根目录《代码阅读说明.md》。
 * 范围声明：本注释描述当前源码，不替代原理图、电气极性和硬件实测。
 */
#ifndef GIFT_ALGORITHM_H
#define GIFT_ALGORITHM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    GIFT_ALGORITHM_AWARD_NONE = 0U,
    GIFT_ALGORITHM_AWARD_GIFT_1,
    GIFT_ALGORITHM_AWARD_GIFT_2,
    GIFT_ALGORITHM_AWARD_COIN_5,
    GIFT_ALGORITHM_AWARD_COIN_3,
    GIFT_ALGORITHM_AWARD_GIFT_3,
    GIFT_ALGORITHM_AWARD_COIN_10
} GiftAlgorithm_AwardType;

typedef enum
{
    GIFT_ALGORITHM_MISS_TEASE = 0U,
    GIFT_ALGORITHM_MISS_EARLY_MISMATCH = 1U
} GiftAlgorithm_MissStyle;

typedef struct
{
    GiftAlgorithm_AwardType type;
    uint16_t target_mask;
    uint16_t first_target_mask;
    uint16_t second_target_mask;
    uint16_t reserved_cost;
    GiftAlgorithm_MissStyle miss_style;
} GiftAlgorithm_Result;

/** 初始化奖型球池、正常/回收预算及3~5次保底；旧策略迁移不清查账。 */
void GiftAlgorithm_Init(void);

/**
 * 自动模式按难度球池选择结果；亏空阶段用P3-P26累积后续预算。
 * 正常期3币最多连续3次，5/10币各最多连续2次；5/10球数量已降低。
 * 正常可用预算达到20币时仍保留自动10币；亏空期不使用该升级规则。
 * 亏空期中奖后下一次老虎机必空、普通开奖门槛提高且10币降档；3/4/5次保底保留。
 * 预算根据每次实际游戏扣币增加，循环币同样计入；转屏/现金投币/兑现不增加预算。
 * 新奖励计一次，兑现已有奖励不重复计入；C1/C2经营账不变。手动配球保持原样。
 * 保存失败返回NONE并保留原保底进度；实际奖励由原游戏结算流程记账发放。
 * 送灯结果在返回前已经确定最终目标，动画层不得再次随机改目标。
 */
void GiftAlgorithm_Select(uint16_t occupied_mask,
                          GiftAlgorithm_Result *result);

/** 清账时丢弃旧球池并生成一套全新球池。 */
uint8_t GiftAlgorithm_ResetForAccountClear(void);

#ifdef __cplusplus
}
#endif

#endif
