#pragma once

#include "BROBBench.h"

namespace block_example {

class BROBSystem final : public gfsim::SimModule {
public:
    explicit BROBSystem(gfsim::SimSystem* system, unsigned depth = 4,
                        const BROBScenario& scenario = BROBScenario());
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;

private:
    const unsigned depth_;
    const BROBScenario scenario_;
};

} // namespace block_example
