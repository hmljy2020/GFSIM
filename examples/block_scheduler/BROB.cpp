#include "BROB.h"

#include <limits>

namespace block_example {

constexpr unsigned BROB::AllocationWidth;
constexpr unsigned BROB::MaxDepth;

BROB::Entry::Entry(unsigned index)
    : block("brob.entry" + std::to_string(index) + ".block", Handle()),
      bid("brob.entry" + std::to_string(index) + ".bid", gfsim::RID()),
      status("brob.entry" + std::to_string(index) + ".status", Status::Free),
      startCycle("brob.entry" + std::to_string(index) + ".start_cycle", 0) {}

BROB::BROB(gfsim::SimQueue<BlockCompletion>* complete, gfsim::SimQueue<Block>* retire,
           unsigned depth)
    : SimModule("brob"), complete_(BindInput(complete)), retire_(BindOutput(retire)), depth_(depth),
      head_("brob.head", 0), tail_("brob.tail", 0), completedCount_("brob.completed", 0)
{
    if (depth == 0 || depth > MaxDepth) throw std::invalid_argument("BROB depth must be 1..512");
    states_ = {&head_, &tail_, &completedCount_};
    for (unsigned i = 0; i < depth_; ++i) {
        entries_.emplace_back(new Entry(i));
        states_.push_back(&entries_.back()->block);
        states_.push_back(&entries_.back()->bid);
        states_.push_back(&entries_.back()->status);
        states_.push_back(&entries_.back()->startCycle);
    }
}

void BROB::Build()
{
    SetObjectCapacity(0);
    for (auto* state : states_) state->Build();
    BuildInnerQueues();
    BuildChildren();
}

unsigned BROB::GetAcceptedCount(unsigned requestCount) const
{
    if (requestCount > AllocationWidth) throw std::invalid_argument("allocation batch exceeds 4");
    const auto tail = tail_.Read();
    const auto head = head_.Read();
    GFSIM_ASSERT(tail >= head && tail - head <= depth_);
    return AcceptCount(requestCount, static_cast<unsigned>(tail - head), depth_);
}

void BROB::ValidateAllocation(const AllocationBatch& requests, unsigned acceptedCount) const
{
    if (acceptedCount > AllocationWidth) throw std::invalid_argument("allocation batch exceeds 4");
    const auto tail = tail_.Read();
    const auto head = head_.Read();
    GFSIM_ASSERT(tail >= head && tail - head <= depth_);
    GFSIM_ASSERT(acceptedCount <= depth_ - (tail - head))
        << "allocation submission exceeds current capacity; query before submitting";
    GFSIM_ASSERT(acceptedCount <= std::numeric_limits<std::uint64_t>::max() - tail)
        << "BROB allocation sequence exhausted; reset before counter overflow";
    // Fixed bounds: request-valid and grant conditions enable individual lanes.
    // Full-table checks are model diagnostics, not extra allocation ports.
    for (unsigned i = 0; i < AllocationWidth; ++i) {
        if (i >= acceptedCount) continue;
        if (!requests[i]) throw std::invalid_argument("null allocation request");
        for (unsigned j = 0; j < AllocationWidth; ++j) {
            if (j < i)
                GFSIM_ASSERT(requests[i] != requests[j]) << "duplicate block in allocation batch";
        }
        for (unsigned slot = 0; slot < MaxDepth; ++slot) {
            if (slot < depth_)
                GFSIM_ASSERT(entries_[slot]->block.Read() != requests[i]) << "block object allocated twice";
        }
        GFSIM_ASSERT(entries_[Slot(tail + i, depth_)]->status.Read() == Status::Free);
    }
}

BROB::AllocationIDs BROB::Allocate(const AllocationBatch& requests, unsigned acceptedCount)
{
    // Commit the caller's granted prefix exactly, rather than computing a new grant.
    const auto tail = tail_.Read();
    const auto cycle = GetSim()->Cycles();
    GFSIM_ASSERT(!allocationCalled_ || allocationCycle_ != cycle)
        << "only one allocation batch per cycle is supported";
    ValidateAllocation(requests, acceptedCount);

    allocationCalled_ = true;
    allocationCycle_ = cycle;
    AllocationIDs bids = {};
    for (unsigned i = 0; i < AllocationWidth; ++i) {
        if (i < acceptedCount) {
            auto& entry = *entries_[Slot(tail + i, depth_)];
            bids[i] = MakeBID(tail + i, depth_);
            entry.block.Write(requests[i]);
            entry.bid.Write(bids[i]);
            entry.status.Write(Status::Allocated);
            entry.startCycle.Write(cycle);
            Log().Info(Name(), "allocate") << "block=" << requests[i]->id
                << " bid=" << bids[i].value << ":" << bids[i].wrap;
        }
    }
    if (acceptedCount) {
        tail_.Write(tail + acceptedCount);
        GetSim()->MarkProgress();
    }
    return bids;
}

const BROB::Entry& BROB::LiveEntry(const gfsim::RID& bid) const
{
    GFSIM_ASSERT(bid.valid && bid.value < depth_) << "invalid or out-of-range BID";
    const auto& entry = *entries_[bid.value];
    GFSIM_ASSERT(entry.status.Read() != Status::Free && entry.bid.Read() == bid)
        << "BID does not identify a live allocation: " << bid.value << ":" << bid.wrap;
    return entry;
}

bool BROB::IsOlder(const gfsim::RID& left, const gfsim::RID& right) const
{
    LiveEntry(left);
    LiveEntry(right);
    return OlderBID(left, right);
}

void BROB::Complete()
{
    if (complete_->Empty()) return;
    const auto bid = complete_->Peek().rid;
    const auto& live = LiveEntry(bid);
    GFSIM_ASSERT(live.status.Read() == Status::Allocated) << "duplicate completion";
    const auto block = live.block.Read();
    entries_[bid.value]->status.Write(Status::Completed);
    complete_->Pop();
    completedCount_.Write(completedCount_.Read() + 1);
    Log().Info(Name(), "complete") << "block=" << block->id
        << " bid=" << bid.value << ":" << bid.wrap;
    GetSim()->MarkProgress();
}

void BROB::Retire()
{
    if (Size() == 0) return;
    auto& entry = *entries_[Slot(head_.Read(), depth_)];
    if (entry.status.Read() != Status::Completed || retire_->Full()) {
        Log().Debug(Name(), "retire_stall") << "head=" << head_.Read();
        return;
    }
    const auto block = entry.block.Read();
    const auto bid = entry.bid.Read();
    retire_->Write(block);
    entry.block.Write(Handle());
    entry.status.Write(Status::Free);
    head_.Write(head_.Read() + 1);
    Log().Info(Name(), "retire") << "block=" << block->id
        << " bid=" << bid.value << ":" << bid.wrap;
    if (Trace()) Trace()->AddDuration(Path(), "allocated_to_retired", entry.startCycle.Read(),
                                     GetSim()->Cycles(), "block=" + std::to_string(block->id)
                                     + " bid=" + std::to_string(bid.value) + ":"
                                     + std::to_string(bid.wrap));
    GetSim()->MarkProgress();
}

void BROB::Work()
{
    // All decisions read current state. Completion cannot bypass into retirement,
    // and a full ring cannot reuse the slot retired in this same Work phase.
    Complete();
    Retire();
    WorkChildren();
}

void BROB::Xfer()
{
    for (auto* state : states_) state->Xfer();
    AdvanceInnerQueues();
    XferChildren();
}

void BROB::Reset()
{
    allocationCalled_ = false;
    allocationCycle_ = 0;
    for (auto* state : states_) state->Reset();
    ResetInnerQueues();
    ResetChildren();
}

void BROB::ReportStat()
{
    Report().ReportTitle("BROB");
    Report().ReportVal("Allocated blocks since reset", Allocated());
    Report().ReportVal("Completed blocks since reset", Completed());
    Report().ReportVal("Retired blocks since reset", Retired());
    Report().ReportVal("Occupied entries now", Size());
    for (auto* state : states_) state->ReportStat();
    ReportChildren();
}

} // namespace block_example
