#include "StockInfoMgr.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <algorithm>
#include <filesystem>
#include "hikyuu/utilities/Log.h"

namespace fs = std::filesystem;

namespace hku {
namespace {

// ---------------------------------------------------------------------------
// 快速 FNV-1a 64 位字符串哈希
// ---------------------------------------------------------------------------
static inline uint64_t fastHash64(std::string_view s) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

// ---------------------------------------------------------------------------
// 将股票代码编码为 64 位整型 key
//   - 标准格式 "sh/sz/bj + 6 位数字"：编码为 (market<<40)|num，最高位置 1
//   - 其他格式：FNV-1a 64 哈希，最高位清零
//   两类 key 永远不会碰撞（最高位区分）
// ---------------------------------------------------------------------------
static inline uint64_t encodeStockCode(std::string_view code) {
    if (code.size() == 8) {
        char c0 = code[0], c1 = code[1];
        uint64_t market = 0;
        if ((c0 == 's' || c0 == 'S') && (c1 == 'h' || c1 == 'H')) market = 1;
        else if ((c0 == 's' || c0 == 'S') && (c1 == 'z' || c1 == 'Z')) market = 2;
        else if ((c0 == 'b' || c0 == 'B') && (c1 == 'j' || c1 == 'J')) market = 3;

        if (market != 0) {
            uint64_t num = 0;
            bool ok = true;
            for (size_t i = 2; i < 8; ++i) {
                char c = code[i];
                if (c >= '0' && c <= '9') {
                    num = num * 10 + (c - '0');
                } else {
                    ok = false;
                    break;
                }
            }
            if (ok) return (1ULL << 63) | (market << 40) | num;
        }
    }
    return fastHash64(code) & ~(1ULL << 63);
}

// ---------------------------------------------------------------------------
// 原有工具函数（保持不变）
// ---------------------------------------------------------------------------
static bool readWholeFile(const std::string& path, std::string& out) {
    std::ifstream f(fs::u8path(path), std::ios::binary);
    if (!f.is_open()) return false;
    f.seekg(0, std::ios::end);
    const auto sz = static_cast<size_t>(f.tellg());
    f.seekg(0);
    out.resize(sz);
    if (sz > 0) f.read(out.data(), static_cast<std::streamsize>(sz));
    return true;
}

static std::string_view stripBomView(const std::string& s) {
    std::string_view v(s);
    if (v.size() >= 3) {
        unsigned char c0 = static_cast<unsigned char>(v[0]);
        unsigned char c1 = static_cast<unsigned char>(v[1]);
        unsigned char c2 = static_cast<unsigned char>(v[2]);
        if (c0 == 0xEF && c1 == 0xBB && c2 == 0xBF) v.remove_prefix(3);
    }
    return v;
}

static std::string_view trimView(std::string_view s) {
    while (!s.empty() && (s.front()==' '||s.front()=='\t'||s.front()=='\r'||s.front()=='\n'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back()==' '||s.back()=='\t'||s.back()=='\r'||s.back()=='\n'))
        s.remove_suffix(1);
    return s;
}

static void splitCsvLine(std::string_view line, std::vector<std::string_view>& out) {
    out.clear();
    size_t start = 0;
    bool inQuote = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '"') inQuote = !inQuote;
        else if (c == ',' && !inQuote) {
            out.emplace_back(line.data() + start, i - start);
            start = i + 1;
        }
    }
    out.emplace_back(line.data() + start, line.size() - start);
    for (auto& v : out) {
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
            v = v.substr(1, v.size() - 2);
    }
}

static std::string cleanHeader(std::string_view sv) {
    std::string s(sv);
    s.erase(std::remove_if(s.begin(), s.end(), [](char ch) {
        return static_cast<unsigned char>(ch) == 0xE3 ||
               static_cast<unsigned char>(ch) == 0x80 ||
               static_cast<unsigned char>(ch) == 0x8B;
    }), s.end());
    size_t st = s.find_first_not_of(" \t\r\n");
    if (st == std::string::npos) return "";
    size_t ed = s.find_last_not_of(" \t\r\n");
    return s.substr(st, ed - st + 1);
}

} // namespace

void StockInfoMgr::init() {
    const std::string stock_list_csv = "D:/astock_data/all_stock_meta_info.csv";
    const std::string st_info_csv    = "D:/astock_data/stock_st_info.csv";
    HKU_INFO("StockInfoMgr: start loading stock list csv: {}", stock_list_csv);
    bool ret1 = loadMetaInfoCsv(stock_list_csv);
    if (ret1) HKU_INFO("StockInfoMgr: load stock list csv success, total records: {}", m_data.size());
    else      HKU_INFO("StockInfoMgr: load stock list csv FAILED!");

    HKU_INFO("StockInfoMgr: start loading st info csv: {}", st_info_csv);
    bool ret2 = loadStCsv(st_info_csv);
    if (ret2) HKU_INFO("StockInfoMgr: load st info csv success, total st records: {}", m_st_period_map.size());
    else      HKU_INFO("StockInfoMgr: load st info csv FAILED!");
}

// ---------------------------------------------------------------------------
// loadMetaInfoCsv ：改用整数 key
// ---------------------------------------------------------------------------
bool StockInfoMgr::loadMetaInfoCsv(const std::string& filepath) {
    std::string buf;
    if (!readWholeFile(filepath, buf)) {
        HKU_ERROR("StockInfoMgr open csv failed: {}", filepath);
        return false;
    }
    m_data.clear();
    std::string_view content = stripBomView(buf);
    if (content.empty()) return false;

    size_t pos = 0;
    auto nextLine = [&]() -> std::string_view {
        if (pos >= content.size()) return {};
        size_t end = content.find('\n', pos);
        std::string_view line;
        if (end == std::string_view::npos) { line = content.substr(pos); pos = content.size(); }
        else { line = content.substr(pos, end - pos); pos = end + 1; }
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        return line;
    };

    std::string_view header = nextLine();
    if (header.empty()) return false;

    std::vector<std::string_view> header_cols;
    splitCsvLine(header, header_cols);

    int code_col = -1, list_date_col = -1, delist_date_col = -1;
    for (size_t i = 0; i < header_cols.size(); ++i) {
        std::string h = cleanHeader(header_cols[i]);
        if (h == "代码")     code_col = static_cast<int>(i);
        if (h == "上市日期") list_date_col = static_cast<int>(i);
        if (h == "退市日期") delist_date_col = static_cast<int>(i);
    }
    if (code_col < 0 || list_date_col < 0) {
        HKU_ERROR("StockInfoMgr csv missing key column. code_col={}, list_date_col={}", code_col, list_date_col);
        return false;
    }

    std::vector<std::string_view> cols;
    while (pos < content.size()) {
        std::string_view line = nextLine();
        line = trimView(line);
        if (line.empty()) continue;
        splitCsvLine(line, cols);

        if (static_cast<int>(cols.size()) <= std::max(code_col, list_date_col)) continue;

        std::string_view code_sv = trimView(cols[code_col]);
        std::string_view list_sv = trimView(cols[list_date_col]);
        std::string_view delist_sv;
        if (delist_date_col >= 0 && static_cast<int>(cols.size()) > delist_date_col)
            delist_sv = trimView(cols[delist_date_col]);

        if (code_sv.empty()) continue;

        Datetime list_dt = Null<Datetime>();
        Datetime delist_dt = Null<Datetime>();

        if (!list_sv.empty()) {
            try { list_dt = Datetime(std::string(list_sv)); }
            catch (...) {
                HKU_ERROR("parse list date failed! code={}, raw=[{}]",
                          std::string(code_sv), std::string(list_sv));
                list_dt = Null<Datetime>();
            }
        }

        // ==== 上市日期为空（原始为空 or 解析失败）则跳过，不加入数据集 ====
        if (list_dt.isNull()) {
            continue;
        }

        if (!delist_sv.empty()) {
            try { delist_dt = Datetime(std::string(delist_sv)); }
            catch (...) {
                HKU_WARN("parse delist date warn, code={}, raw=[{}]", std::string(code_sv), std::string(delist_sv));
            }
        }

        const uint64_t key = encodeStockCode(code_sv);
        if (m_data.find(key) != m_data.end()) {
            HKU_WARN("StockInfoMgr: code key collision detected for [{}]", std::string(code_sv));
        }
        m_data[key] = StockListInfo{list_dt, delist_dt};
    }
    return true;
}

// ---------------------------------------------------------------------------
// getMetaInfo ：整数 key 查找（热路径优化）
// ---------------------------------------------------------------------------
bool StockInfoMgr::getMetaInfo(const std::string& code,
                               Datetime& out_listdate,
                               Datetime& out_delistdate) const {
    const uint64_t key = encodeStockCode(code);
    auto it = m_data.find(key);
    if (it == m_data.end()) {
        out_listdate  = Null<Datetime>();
        out_delistdate = Null<Datetime>();
        return false;
    }
    const StockListInfo& info = it->second;
    out_listdate  = info.list_date;
    out_delistdate = info.delist_date;
    return true;
}

// ---------------------------------------------------------------------------
// loadStCsv ：临时 map 也使用整数 key
// ---------------------------------------------------------------------------
bool StockInfoMgr::loadStCsv(const std::string& filepath) {
    std::string buf;
    if (!readWholeFile(filepath, buf)) {
        HKU_ERROR("StockInfoMgr open st csv failed: {}", filepath);
        return false;
    }
    m_st_period_map.clear();
    std::string_view content = stripBomView(buf);
    if (content.empty()) return false;

    size_t pos = 0;
    auto nextLine = [&]() -> std::string_view {
        if (pos >= content.size()) return {};
        size_t end = content.find('\n', pos);
        std::string_view line;
        if (end == std::string_view::npos) {
            line = content.substr(pos);
            pos = content.size();
        } else {
            line = content.substr(pos, end - pos);
            pos = end + 1;
        }
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        return line;
    };

    // ========== 动态解析表头 ==========
    std::string_view header = nextLine();
    if (header.empty()) return false;

    std::vector<std::string_view> header_cols;
    splitCsvLine(header, header_cols);

    int st_code_col   = -1;
    int st_start_col  = -1;
    int st_remove_col = -1;
    int st_reorg_col  = -1;

    for (size_t i = 0; i < header_cols.size(); ++i) {
        std::string h = cleanHeader(header_cols[i]);
        if (h == "代码")     st_code_col   = static_cast<int>(i);
        if (h == "戴帽时间") st_start_col  = static_cast<int>(i);
        if (h == "摘帽时间") st_remove_col = static_cast<int>(i);
        if (h == "重组时间") st_reorg_col  = static_cast<int>(i);
    }

    if (st_code_col < 0 || st_start_col < 0) {
        HKU_ERROR("StockInfoMgr st csv missing key column");
        return false;
    }

    // ========== 临时行结构，加比较运算符用于去重 ==========
    struct StTmpRow {
        Datetime start;
        Datetime remove_cap;
        Datetime reorganize;

        bool operator<(const StTmpRow& o) const {
            if (start < o.start)             return true;
            if (o.start < start)             return false;
            if (remove_cap < o.remove_cap)   return true;
            if (o.remove_cap < remove_cap)   return false;
            return reorganize < o.reorganize;
        }
        bool operator==(const StTmpRow& o) const {
            return !(*this < o) && !(o < *this);
        }
    };

    auto parseDate = [](std::string_view sv) -> Datetime {
        sv = trimView(sv);
        if (sv.empty()) return Null<Datetime>();
        try { return Datetime(std::string(sv)); }
        catch (...) { return Null<Datetime>(); }
    };

    std::unordered_map<uint64_t, std::vector<StTmpRow>> tmp_rows;
    std::vector<std::string_view> cols;

    // ========== 逐行读取 ==========
    while (pos < content.size()) {
        std::string_view line = nextLine();
        line = trimView(line);
        if (line.empty()) continue;

        splitCsvLine(line, cols);
        if (static_cast<int>(cols.size()) <= st_code_col) continue;

        std::string_view code_sv = trimView(cols[st_code_col]);
        if (code_sv.empty()) continue;

        Datetime start_dt      = Null<Datetime>();
        Datetime remove_dt     = Null<Datetime>();
        Datetime reorganize_dt = Null<Datetime>();

        if (st_start_col  >= 0 && static_cast<int>(cols.size()) > st_start_col)
            start_dt      = parseDate(cols[st_start_col]);
        if (st_remove_col >= 0 && static_cast<int>(cols.size()) > st_remove_col)
            remove_dt     = parseDate(cols[st_remove_col]);
        if (st_reorg_col  >= 0 && static_cast<int>(cols.size()) > st_reorg_col)
            reorganize_dt = parseDate(cols[st_reorg_col]);

        tmp_rows[encodeStockCode(code_sv)].push_back({start_dt, remove_dt, reorganize_dt});
    }

    // ========== 去重 + 合并区间 ==========
    for (auto& item : tmp_rows) {
        const uint64_t key = item.first;
        auto& rows = item.second;

        // 去重：CSV 中可能存在完全重复的行
        std::sort(rows.begin(), rows.end());
        rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
        if (rows.empty()) continue;

        // 取最早戴帽时间
        Datetime final_start = Null<Datetime>();
        for (const auto& r : rows) {
            if (!r.start.isNull() && (final_start.isNull() || r.start < final_start))
                final_start = r.start;
        }

        // 取最晚摘帽/重组时间作为结束；若无则视为至今仍 ST
        std::vector<Datetime> end_candidates;
        for (const auto& r : rows) {
            if (!r.remove_cap.isNull()) end_candidates.push_back(r.remove_cap);
            if (!r.reorganize.isNull()) end_candidates.push_back(r.reorganize);
        }

        Datetime final_end = end_candidates.empty()
                           ? Datetime::today()
                           : *std::max_element(end_candidates.begin(), end_candidates.end());

        m_st_period_map[key] = std::make_pair(final_start, final_end);
    }

    return true;
}

// ---------------------------------------------------------------------------
// getStPeriod ：整数 key 查找
// ---------------------------------------------------------------------------
bool StockInfoMgr::getStPeriod(const std::string& code,
                               Datetime& out_start,
                               Datetime& out_end) const {
    const uint64_t key = encodeStockCode(code);
    auto it = m_st_period_map.find(key);
    if (it == m_st_period_map.end()) {
        out_start = Null<Datetime>();
        out_end   = Null<Datetime>();
        return false;
    }
    out_start = it->second.first;
    out_end   = it->second.second;
    return true;
}

// ---------------------------------------------------------------------------
// isST ：内联查找，避免 2 次函数调用 + 2 次 Datetime 拷贝
// ---------------------------------------------------------------------------
bool StockInfoMgr::isST(const std::string& code, const Datetime& date) const {
    if (m_st_period_map.empty()) return false;   // 快速退出
    const uint64_t key = encodeStockCode(code);
    auto it = m_st_period_map.find(key);
    if (it == m_st_period_map.end()) return false;
    const auto& p = it->second;
    if (p.first.isNull()) return false;
    return (date >= p.first) && (date <= p.second);
}

void StockInfoMgr::clear() {
    m_data.clear();
    m_st_period_map.clear();
}

StockInfoMgr* StockInfoMgr::s_instance = nullptr;

StockInfoMgr& StockInfoMgr::instance() {
    if (!s_instance) {
        s_instance = new StockInfoMgr();
        s_instance->init();
    }
    return *s_instance;
}

void StockInfoMgr::quit() {
    if (s_instance) {
        delete s_instance;
        s_instance = nullptr;
    }
}

} // namespace hku