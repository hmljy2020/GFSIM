#pragma once
#include "Accumulator.h"
#include "SimTestbench.h"

namespace tutorial {
// Testbench 继承了固定的 Work/Xfer/Reset/ReportStat，填充专用 hook 即可。
class ScalarBench final : public gfsim::SimTestbench {
public:
    explicit ScalarBench(gfsim::SimSystem* sim, bool enabled = true);
    void Build() override;
    int Total() const { return accumulator_->Total(); } // 驱动器仅在 Step 返回后读取

protected:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;

private:
    const bool enabled_;
    // 同一物理 queue 既在父层拥有，又作为父层与 child 的边界端口。
    OUTPUT gfsim::SimQueue<int>* requests_ = nullptr;
    INPUT gfsim::SimQueue<int>* results_ = nullptr;
    Accumulator* accumulator_ = nullptr;
};
}
