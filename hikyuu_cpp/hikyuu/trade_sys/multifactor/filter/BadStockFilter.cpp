#include "BadStockFilter.h"
#include "hikyuu/utilities/datetime/TimeDelta.h"


#if HKU_SUPPORT_SERIALIZATION
BOOST_CLASS_EXPORT(hku::BadStockFilter)
#endif

namespace hku {

BadStockFilter::BadStockFilter()
: ScoresFilterBase("SCFilter_BadStock") {
    setParam<bool>("remove_st", true);
    setParam<int>("min_list_year", 2);
    setParam<int>("delist_days", 30);
}

void BadStockFilter::_checkParam(const std::string& name) const {
    if (name == "min_list_year") {
        int y = getParam<int>("min_list_year");
        HKU_ASSERT(y >= 0);
    } else if (name == "delist_days") {
        int d = getParam<int>("delist_days");
        HKU_ASSERT(d >= 0);
    }
}

ScoreRecordList BadStockFilter::_filter(const ScoreRecordList& scores,
                                          const Datetime& date,
                                          const KQuery& query) {
    ScoreRecordList ret;
    ret.reserve(scores.size());


    bool remove_st = getParam<bool>("remove_st");
    int min_year = getParam<int>("min_list_year");
    int delist_days = getParam<int>("delist_days");

    // 只读访问单例，【禁止在此处第一次触发instance()】，主线程提前初始化
    auto& mgr = StockInfoMgr::instance();

    for (const auto& item : scores) {
        const Stock& stk = item.stock;

        if (stk.isNull()) {
            continue;
        }
        std::string code = stk.market_code();

        // 1. 剔除ST股票
        if (remove_st) {
            bool is_st = mgr.isST(code, date);
            if (is_st) {
                continue;
            }
        }

        Datetime list_dt, delist_dt;
        bool has_info = mgr.getMetaInfo(code, list_dt, delist_dt);

        if (min_year > 0 && has_info && !list_dt.isNull()) {
            // 2. 次新股过滤：上市满 min_year 年才保留
            Datetime threshold_dt = list_dt;
            for (int i = 0; i < min_year; ++i) { 
                threshold_dt = threshold_dt.nextYear();
            }
            if (date < threshold_dt) {
                continue;
            }
        }

        // 3. 临近退市过滤：delist_days>0，且退市日期有效，则退市前N天剔除
        if (delist_days > 0 && !delist_dt.isNull()) {
            HKU_INFO("filter: , delist stock {} {} {}", code, date, delist_dt);
            Datetime cutoff = date + Days(delist_days);
            if (cutoff >= delist_dt) {
                HKU_INFO("filter: , pass delist stock {} {} {}", code, date, delist_dt);
                continue;
            }
        }

        // 全部条件通过，保留
        ret.push_back(item);
    }

    return ret;
}

ScoresFilterPtr HKU_API SCFilter_BadStock(bool remove_st, int min_list_year, int delist_days) {
    HKU_CHECK(min_list_year >= 0, "min_list_year must >=0");
    HKU_CHECK(delist_days >= 0, "delist_days must >=0");
    auto p = std::make_shared<BadStockFilter>();
    p->setParam<bool>("remove_st", remove_st);
    p->setParam<int>("min_list_year", min_list_year);
    p->setParam<int>("delist_days", delist_days);
    return p;
}

} // namespace hku

