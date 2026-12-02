#pragma once
#include "StateBank.h"
#include "SimTestbench.h"

namespace tutorial {
class TableBench final : public gfsim::SimTestbench {
public:
    explicit TableBench(gfsim::SimSystem* sim, bool enabled = true);
    void Build() override;
    std::array<int, 4> Values() const; // 控制线程可在 Step 返回后读取最终状态

protected:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;

private:
    const bool enabled_;
    BankTable banks_{{nullptr, nullptr}}; // module 内部 table，整个仿真期间地址稳定
};
}
