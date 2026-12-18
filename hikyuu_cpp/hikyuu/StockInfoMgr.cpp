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

// 一次性读取整个文件到out，二进制模式；使用u8path兼容Windows中文路径
static bool readWholeFile(const std::string& path, std::string& out) {
    std::ifstream f(fs::u8path(path), std::ios::binary);
    if (!f.is_open()) {
        return false;
    }
    f.seekg(0, std::ios::end);
    const auto sz = static_cast<size_t>(f.tellg());
    f.seekg(0);
    out.resize(sz);
    if (sz > 0) {
        f.read(out.data(), static_cast<std::streamsize>(sz));
    }
    return true;
}

// 去除文件开头UTF‑8 BOM，返回偏移后的view；不修改原始string
static std::string_view stripBomView(const std::string& s) {
    std::string_view v(s);
    if (v.size() >= 3) {
        unsigned char c0 = static_cast<unsigned char>(v[0]);
        unsigned char c1 = static_cast<unsigned char>(v[1]);
        unsigned char c2 = static_cast<unsigned char>(v[2]);
        if (c0 == 0xEF && c1 == 0xBB && c2 == 0xBF) {
            v.remove_prefix(3);
        }
    }
    return v;
}

// trim view：去除前后 空格 \t \r \n
static std::string_view trimView(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

// csv分割：支持双引号，引号内部逗号不分割；剥离字段外层双引号
static void splitCsvLine(std::string_view line, std::vector<std::string_view>& out) {
    out.clear();
    size_t start = 0;
    bool inQuote = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '"') {
            inQuote = !inQuote;
        } else if (c == ',' && !inQuote) {
            out.emplace_back(line.data() + start, i - start);
            start = i + 1;
        }
    }
    out.emplace_back(line.data() + start, line.size() - start);
    // 移除每个字段外层双引号
    for (auto& v : out) {
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
            v = v.substr(1, v.size() - 2);
        }
    }
}

} // namespace

void StockInfoMgr::init() {
    const std::string stock_list_csv = "D:/astock_data/all_stock_meta_info.csv";
    const std::string st_info_csv    = "D:/astock_data/stock_st_info.csv";
    HKU_INFO("StockInfoMgr: start loading stock list csv: {}", stock_list_csv);
    bool ret1 = loadFromCsv(stock_list_csv);
    if(ret1) {
        HKU_INFO("StockInfoMgr: load stock list csv success, total records: {}", m_data.size());
    } else {
        HKU_INFO("StockInfoMgr: load stock list csv FAILED!");
    }

    HKU_INFO("StockInfoMgr: start loading st info csv: {}", st_info_csv);
    bool ret2 = loadStCsv(st_info_csv);
    if(ret2) {
        HKU_INFO("StockInfoMgr: load st info csv success, total st records: {}", m_st_period_map.size());
    } else {
        HKU_INFO("StockInfoMgr: load st info csv FAILED!");
    }
}

bool StockInfoMgr::loadFromCsv(const std::string& filepath) {
    std::string buf;
    if (!readWholeFile(filepath, buf)) {
        HKU_ERROR("StockInfoMgr open csv failed: {}", filepath);
        return false;
    }
    m_data.clear();
    std::string_view content = stripBomView(buf);
    if (content.empty()) {
        return false;
    }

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
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        return line;
    };

    // 跳过表头
    std::string_view header = nextLine();
    if (header.empty()) return false;

    std::vector<std::string_view> cols;
    while (pos < content.size()) {
        std::string_view line = nextLine();
        line = trimView(line);
        if (line.empty()) continue;

        splitCsvLine(line, cols);
        if (cols.size() < 3) continue;

        std::string_view code_sv     = trimView(cols[0]);
        std::string_view list_sv     = trimView(cols[1]);
        std::string_view delist_sv   = trimView(cols[2]);

        if (code_sv.empty()) continue;
        std::string code(code_sv);

        Datetime list_dt = Null<Datetime>();
        Datetime delist_dt = Null<Datetime>();

        // 解析上市日期，业务强制要求必须有效
        if (!list_sv.empty()) {
            try {
                list_dt = Datetime(std::string(list_sv));
            } catch (...) {
                HKU_ERROR("parse list date failed! code={}, raw=[{}]", code, list_sv);
                list_dt = Null<Datetime>();
            }
        } else {
            HKU_ERROR("list_sv empty! code={}", code);
        }

        // 解析退市日期：允许空、允许解析失败，未退市保持Null
        if (!delist_sv.empty()) {
            try {
                delist_dt = Datetime(std::string(delist_sv));
            } catch (...) {
                HKU_WARN("parse delist date warn, code={}, raw=[{}]", code, delist_sv);
                delist_dt = Null<Datetime>();
            }
        }

        // 上市日期无效，直接丢弃本条记录，不存入map
        if(list_dt.isNull())
        {
            HKU_ERROR("drop stock because list_date invalid, code={}", code);
            continue;
        }

        m_data[code] = StockListInfo{list_dt, delist_dt};
    }
    return true;
}

bool StockInfoMgr::getDate(const std::string& code, Datetime& out_listdate, Datetime& out_delistdate) const {
    auto it = m_data.find(code);
    if (it == m_data.end()) {
        out_listdate = Null<Datetime>();
        out_delistdate = Null<Datetime>();
        return false;
    }
    const auto& info = it->second;
    out_listdate  = info.list_date;
    out_delistdate = info.delist_date;
    return true;
}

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
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        return line;
    };

    // 跳过表头
    std::string_view header = nextLine();
    if (header.empty()) return false;

    struct StTmpRow {
        Datetime start;
        Datetime remove_cap;
        Datetime reorganize;
    };
    std::unordered_map<std::string, std::vector<StTmpRow>> tmp_rows;
    std::vector<std::string_view> cols;

    while (pos < content.size()) {
        std::string_view line = nextLine();
        line = trimView(line);
        if (line.empty()) continue;

        splitCsvLine(line, cols);
        if (cols.size() < 5) continue;

        std::string_view code_sv    = trimView(cols[0]);
        std::string_view start_sv   = trimView(cols[2]);
        std::string_view remove_sv  = trimView(cols[3]);
        std::string_view reorganize_sv = trimView(cols[4]);

        if (code_sv.empty()) continue;
        std::string code(code_sv);

        Datetime start_dt = Null<Datetime>();
        Datetime remove_dt = Null<Datetime>();
        Datetime reorganize_dt = Null<Datetime>();

        if (!start_sv.empty()) {
            try { start_dt = Datetime(std::string(start_sv)); } catch (...) { start_dt = Null<Datetime>(); }
        }
        if (!remove_sv.empty()) {
            try { remove_dt = Datetime(std::string(remove_sv)); } catch (...) { remove_dt = Null<Datetime>(); }
        }
        if (!reorganize_sv.empty()) {
            try { reorganize_dt = Datetime(std::string(reorganize_sv)); } catch (...) { reorganize_dt = Null<Datetime>(); }
        }
        tmp_rows[code].push_back({start_dt, remove_dt, reorganize_dt});
    }

    // 聚合每只股票ST记录
    for (auto& item : tmp_rows) {
        const std::string& code = item.first;
        auto& rows = item.second;
        Datetime final_start = Null<Datetime>();
        for (auto& r : rows) {
            if (!r.start.isNull()) {
                if (final_start.isNull() || r.start < final_start) {
                    final_start = r.start;
                }
            }
        }

        std::vector<Datetime> end_candidates;
        for (auto& r : rows) {
            if (!r.remove_cap.isNull()) end_candidates.push_back(r.remove_cap);
            if (!r.reorganize.isNull()) end_candidates.push_back(r.reorganize);
        }

        Datetime final_end;
        if (end_candidates.empty()) {
            final_end = Datetime::today();
        } else {
            final_end = *std::max_element(end_candidates.begin(), end_candidates.end());
        }
        m_st_period_map[code] = std::make_pair(final_start, final_end);
    }
    return true;
}

bool StockInfoMgr::getStPeriod(const std::string& code, Datetime& out_start, Datetime& out_end) const {
    auto it = m_st_period_map.find(code);
    if (it == m_st_period_map.end()) {
        out_start = Null<Datetime>();
        out_end = Null<Datetime>();
        return false;
    }
    out_start = it->second.first;
    out_end = it->second.second;
    return true;
}

bool StockInfoMgr::isST(const std::string& code, const Datetime& date) const {
    Datetime st_start, st_end;
    bool ok = getStPeriod(code, st_start, st_end);
    if (!ok) {
        return false;
    }
    if (st_start.isNull()) {
        return false;
    }
    return (date >= st_start) && (date <= st_end);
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
