#pragma once
#include "SimModule.h"
#include "SimState.h"

namespace tutorial {
// 从 templates/SimModule.h.in 展开：只声明 IR 中真实存在的两个端口。
class Accumulator final : public gfsim::SimModule {
public:
    Accumulator(gfsim::SimQueue<int>* input, gfsim::SimQueue<int>* output);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;
    int Total() const { return total_.Read(); }

private:
    INPUT gfsim::SimQueue<int>* input_;   // 借用，queue 由父模块拥有
    OUTPUT gfsim::SimQueue<int>* output_;
    gfsim::SimState<int> total_;          // 嵌入式字段，不是 child
    void Accumulate();
    PURE static int Add(int total, int value) { return total + value; }
};
}
