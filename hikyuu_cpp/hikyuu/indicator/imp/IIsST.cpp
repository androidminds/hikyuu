#include "IIsST.h"
#include "hikyuu/KData.h"
#if HKU_SUPPORT_SERIALIZATION
BOOST_CLASS_EXPORT(hku::IIsSt)
#endif
namespace hku {

IIsSt::IIsSt() : IndicatorImp("ISST", 1) {
    m_need_self_alike_compare = true;
    std::vector<double> empty;
    setParam<std::vector<double>>("ranges", empty);
}

IIsSt::IIsSt(const std::vector<double>& flat_ranges)
: IndicatorImp("ISST", 1) {
    m_need_self_alike_compare = true;
    setParam<std::vector<double>>("ranges", flat_ranges);
}

IIsSt::~IIsSt() {}

void IIsSt::_checkParam(const string& name) const {
    if ("ranges" == name) {
        const auto& flat = getParam<std::vector<double>>("ranges");
        HKU_ASSERT(flat.size() % 2 == 0);
        for (size_t j = 0; j < flat.size(); j += 2) {
            HKU_ASSERT(flat[j] <= flat[j+1]);
        }
    }
}

bool IIsSt::selfAlike(const IndicatorImp& other) const noexcept {
    HKU_IF_RETURN(isLeaf() && other.isLeaf(), true);
    return m_right && m_right->alike(*other.getRightNode());
}

void IIsSt::_calculate(const Indicator& data) {

    const auto& flat = getParam<std::vector<double>>("ranges");

    size_t total = 0;

    if (isLeaf()) {
        // 叶子模式：clone之后已经setContext，此处getContext()有效！
        const KData& k = getContext();
        if (k.getStock().isNull()) {
            _readyBuffer(1, 1);
            m_discard = 1;
            return;
        }
        total = k.size();
        m_discard = 0;
        _readyBuffer(total, 1);
        HKU_IF_RETURN(0 == total, void());
        auto* dst = this->data(0);
        for (size_t i = m_discard; i < total; ++i) {
            int64_t bar_dt = k[i].datetime.number();
            bool hit = false;
            for (size_t j = 0; j < flat.size(); j += 2) {
                int64_t s = static_cast<int64_t>(flat[j]);
                int64_t e = static_cast<int64_t>(flat[j+1]);
                if (bar_dt >= s && bar_dt <= e) {
                    hit = true;
                    break;
                }
            }
            dst[i] = hit ? 1.0 : 0.0;
        }
        return;
    } else {
        // 非叶子OP模式，全部从入参data拿尺寸
        total = data.size();
        m_discard = data.discard();
    }

    size_t ret_num = data.getResultNumber();
    if (ret_num == 0) ret_num = 1;
    m_result_num = ret_num;
    _readyBuffer(total, ret_num);

    for (size_t r = 0; r < ret_num; ++r) {
        auto* dst = this->data(r);
        for (size_t i = m_discard; i < total; ++i) {
            // OP模式：KData依然从入参data.getContext()
            const KData& k = data.getContext();
            int64_t bar_dt = k[i].datetime.number();
            bool hit = false;
            for (size_t j = 0; j < flat.size(); j += 2) {
                int64_t s = static_cast<int64_t>(flat[j]);
                int64_t e = static_cast<int64_t>(flat[j+1]);
                if (bar_dt >= s && bar_dt <= e) {
                    hit = true;
                    break;
                }
            }
            dst[i] = hit ? 1.0 : 0.0;
        }
    }
}

// ========== 工厂函数 完全抄CVAL写法 ==========
Indicator HKU_API ISST(const std::vector<double>& flat_ranges) {
    return make_shared<IIsSt>(flat_ranges)->calculate();
}

Indicator HKU_API ISST(const Indicator& ind, const std::vector<double>& flat_ranges) {
    auto p = make_shared<IIsSt>(flat_ranges);
    if (ind.getContext() == Null<KData>()) {
        return ind.discard() == ind.size() ? Indicator(p) : Indicator(p)(ind);
    }
    p->setContext(ind.getContext());
    return Indicator(p);
}

}
