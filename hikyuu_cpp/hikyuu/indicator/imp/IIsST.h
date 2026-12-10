#pragma once
#ifndef INDICATOR_IMP_IISST_H_
#define INDICATOR_IMP_IISST_H_

#include "../Indicator.h"
#include <vector>

namespace hku {

class IIsSt : public IndicatorImp {
    INDICATOR_IMP(IIsSt)
    INDICATOR_IMP_NO_PRIVATE_MEMBER_SERIALIZATION
public:
    IIsSt();
    explicit IIsSt(const std::vector<double>& flat_ranges);
    virtual ~IIsSt() override;

    virtual void _checkParam(const string& name) const override;
    virtual bool selfAlike(const IndicatorImp& other) const noexcept override;
};

}
#endif
