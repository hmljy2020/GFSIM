#include "BROBBench.h"

#include <algorithm>

namespace block_example {

BROBBench::BROBBench(BROB* brob, gfsim::SimQueue<BlockCompletion>* complete, gfsim::SimQueue<Block>* retire,
                     const BROBScenario& scenario)
    : SimTestbench("brob_bench"), brob_(BindModule(brob)), complete_(BindOutput(complete)),
      retire_(BindInput(retire)), scenario_(scenario)
{
    if (scenario_.allocationWidth == 0 || scenario_.allocationWidth > BROB::AllocationWidth)
        throw std::invalid_argument("allocation width must be 1..4");
    if (scenario_.allocationInterval == 0)
        throw std::invalid_argument("allocation interval must be positive");
    auto order = scenario_.completionOrder;
    std::sort(order.begin(), order.end());
    for (unsigned i = 0; i < order.size(); ++i)
        if (order[i] != i) throw std::invalid_argument("completion order must be a permutation of 0..N-1");
}

void BROBBench::Build()
{
    SetObjectCapacity(0);
    BuildInnerQueues();
    BuildChildren();
}

void BROBBench::DriveStimuli()
{
    if (requests_.empty()) {
        for (unsigned i = 0; i < scenario_.completionOrder.size(); ++i)
            requests_.push_back(std::make_shared<Block>(i));
    }
    if (accepted_ < requests_.size() && (GetSim()->Cycles() - 1) % scenario_.allocationInterval == 0) {
        BROB::AllocationBatch batch;
        const unsigned count = std::min<unsigned>(scenario_.allocationWidth, requests_.size() - accepted_);
        const auto before = brob_->Allocated();
        const auto occupied = brob_->Size();
        const unsigned accepted = brob_->GetAcceptedCount(count);
        GFSIM_ASSERT(brob_->GetAcceptedCount(0) == 0 && brob_->GetAcceptedCount(count) == accepted)
            << "capacity query must not reserve slots or consume the allocation call";
        for (unsigned i = 0; i < BROB::AllocationWidth; ++i)
            if (i < accepted) batch[i] = requests_[accepted_ + i];
        if (accepted != 0) {
            const auto bids = brob_->Allocate(batch, accepted);
            for (unsigned i = 0; i < BROB::AllocationWidth; ++i) {
                GFSIM_ASSERT(bids[i].valid == (i < accepted)) << "allocation BID lane validity";
                if (i < accepted) bids_.push_back(bids[i]);
            }
        }
        if (accepted < count)
            Log().Debug(Name(), "allocate_stall") << "requested=" << count << " accepted=" << accepted;
        GFSIM_ASSERT(accepted <= count &&
                     brob_->Allocated() == before && brob_->Size() == occupied &&
                     brob_->GetAcceptedCount(count) == accepted)
            << "allocation submission changes current only in Xfer";
        for (unsigned i = 0; i < BROB::AllocationWidth; ++i) {
            if (i < accepted) {
                RecordStimulus("allocate");
                RecordOutputChecked("allocation current visibility");
            }
        }
        accepted_ += accepted; // Rejected objects remain in requests_ for the next cycle.
    }
    if (GetSim()->Cycles() < scenario_.completeAfterCycle ||
        completed_ == scenario_.completionOrder.size() || complete_->Full()) return;
    const unsigned index = scenario_.completionOrder[completed_];
    if (index >= accepted_) return;
    complete_->Write(std::make_shared<BlockCompletion>(bids_[index]));
    ++completed_;
    RecordStimulus("complete");
}

void BROBBench::CheckOutputs()
{
    if (GetSim()->Cycles() < scenario_.retireAfterCycle || retire_->Empty()) return;
    const auto block = retire_->Front();
    const unsigned index = retirementOrder_.size();
    GFSIM_ASSERT(index < accepted_ && block == requests_[index] && block->id == index)
        << "out-of-order retirement at index=" << index;
    retirementOrder_.push_back(block->id);
    retire_->Pop();
    RecordOutputChecked("retirement order and identity");
}

bool BROBBench::Done() const
{
    return retirementOrder_.size() == scenario_.completionOrder.size();
}

void BROBBench::ResetBench()
{
    requests_.clear();
    bids_.clear();
    accepted_ = 0;
    retirementOrder_.clear();
    completed_ = 0;
}

} // namespace block_example
