#pragma once
#ifndef INDICATOR_CRT_ISST_H_
#define INDICATOR_CRT_ISST_H_

#include "../Indicator.h"
#include "hikyuu/part/PartRegister.h"
#include <vector>

namespace hku {

/**
 * @brief 时间区间掩码指标 ISST
 * @param flat_ranges 扁平数组 [start1,end1,start2,end2,...]，YYYYMMDD，存入double，数值无损
 * @ingroup Indicator
 */
Indicator HKU_API ISST(const std::vector<double>& flat_ranges);

/**
 * @brief OP模式，跟随输入indicator上下文
 * @param ind 输入指标
 * @param flat_ranges 扁平数组 [start1,end1,start2,end2,...]
 * @ingroup Indicator
 */
Indicator HKU_API ISST(const Indicator& ind, const std::vector<double>& flat_ranges);

inline void registerPart_ISST() {
    PartMeta meta;
    meta.type = PartType::IND;
    meta.name = "ISST";
    registerIndicatorPart("core.ind.isst", meta,
        [](const Parameter&, const PartParamMap&) -> Part {
            return ISST(std::vector<double>{});
        });
}

}
#endif
