#pragma once
#include "../ScoresFilterBase.h"
#include "hikyuu/StockInfoMgr.h"

namespace hku {

/**
 * 坏股票过滤Filter
 * 1. 剔除ST股票
 * 2. 剔除上市未满N年的次新股
 * 3. 剔除退市前N天的临近退市股票
 * 依赖全局单例 StockInfoMgr 预加载csv元数据
 */
class HKU_API BadStockFilter : public ScoresFilterBase {
    SCORESFILTER_IMP(BadStockFilter)
    SCORESFILTER_NO_PRIVATE_MEMBER_SERIALIZATION
public:
    BadStockFilter();
    virtual ~BadStockFilter() override = default;
    virtual void _checkParam(const std::string& name) const override;
};

ScoresFilterPtr HKU_API SCFilter_BadStock(bool remove_st = true,
                                          int min_list_year = 2,
                                          int delist_days = 30);

} // namespace hku
