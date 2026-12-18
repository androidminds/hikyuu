#pragma once
#include <string>
#include <unordered_map>
#include <utility>
#include "utilities/datetime/Datetime.h"

namespace hku {

/**
 * @brief 股票上市退市日期信息
 * @param list_date 上市日期，业务约束：一定有效，不允许Null
 * @param delist_date 退市日期，未退市时为Null
 */
struct StockListInfo {
    Datetime list_date;
    Datetime delist_date;
};

/** ST时间区间：first=戴帽开始时间，second=结束时间(摘帽/重组) */
using StPeriod = std::pair<Datetime, Datetime>;

class HKU_API StockInfoMgr {
public:
    using StockDateMap = std::unordered_map<std::string, StockListInfo>;
    /** code -> ST时间区间 */
    using StPeriodMap = std::unordered_map<std::string, StPeriod>;

    StockInfoMgr() = default;
    ~StockInfoMgr() = default;
    StockInfoMgr(const StockInfoMgr&) = delete;
    StockInfoMgr& operator=(const StockInfoMgr&) = delete;

    /**
     * @brief 初始化，加载上市摘牌csv、ST信息csv
     * @note csv路径硬编码 D:/astock_data/
     */
    void init();

    //===== 上市摘牌相关 =====
    bool loadMetaInfoCsv(const std::string& filepath);

    /**
     * @brief 获取股票上市、退市日期
     * @param code 股票代码
     * @param out_listdate [out]上市日期，返回true时保证一定不为Null
     * @param out_delistdate [out]退市日期，未退市为Null
     * @return true 记录存在且上市日期解析有效；false 不存在或上市日期解析失败被丢弃
     */
    bool getMetaInfo(const std::string& code, Datetime& out_listdate, Datetime& out_delistdate) const;

    //===== ST戴帽摘帽重组相关 =====
    bool loadStCsv(const std::string& filepath);
    bool getStPeriod(const std::string& code, Datetime& out_start, Datetime& out_end) const;
    bool isST(const std::string& code, const Datetime& date) const;

    /** 清空全部内部缓存(上市摘牌+ST) */
    void clear();
    /** 获取上市摘牌记录条数 */
    size_t size() const { return m_data.size(); }
    /** 获取ST记录条数 */
    size_t stRecordCount() const { return m_st_period_map.size(); }

    //===== 单例接口 =====
    static StockInfoMgr& instance();
    static void quit();

private:
    static StockInfoMgr* s_instance;
    std::unordered_map<uint64_t, StockListInfo> m_data;                       
    std::unordered_map<uint64_t, std::pair<Datetime, Datetime>> m_st_period_map; 

};

} // namespace hku
