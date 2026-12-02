#pragma once

#include "BROB.h"
#include "SimTestbench.h"

namespace block_example {

struct BROBScenario {
    // Permutation of allocation indices; no execution engine is modeled.
    std::vector<unsigned> completionOrder = {2, 1, 0, 3, 5, 4};
    unsigned allocationWidth = 4;
    unsigned allocationInterval = 1; // Stimulus spacing, in cycles; not a BROB restriction.
    std::uint64_t completeAfterCycle = 0;
    std::uint64_t retireAfterCycle = 0;
};

class BROBBench final : public gfsim::SimTestbench {
public:
    BROBBench(BROB* brob, gfsim::SimQueue<BlockCompletion>* complete, gfsim::SimQueue<Block>* retire,
              const BROBScenario& scenario);
    void Build() override;
    const std::vector<std::shared_ptr<Block>>& Requests() const { return requests_; }
    const std::vector<gfsim::RID>& BIDs() const { return bids_; }
    const std::vector<std::uint64_t>& RetirementOrder() const { return retirementOrder_; }

private:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;

    BROB* brob_; // non-owning method target, bound in the constructor
    OUTPUT gfsim::SimQueue<BlockCompletion>* complete_;
    INPUT gfsim::SimQueue<Block>* retire_;
    const BROBScenario scenario_;
    std::vector<std::shared_ptr<Block>> requests_;
    std::vector<gfsim::RID> bids_;
    unsigned accepted_ = 0;
    std::vector<std::uint64_t> retirementOrder_;
    unsigned completed_ = 0;
};

} // namespace block_example
