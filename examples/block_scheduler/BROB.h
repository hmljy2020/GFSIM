#pragma once

#include <array>

#include "RID.h"
#include "SimModule.h"
#include "SimState.h"

namespace block_example {

// A label for observation, not a slot index or an age-comparison key.
// Each allocation uses a fresh object; retirement forwards that same object.
struct Block {
    explicit Block(std::uint64_t number) : id(number) {}
    const std::uint64_t id;
};

// Completion carries only the allocation identity, not the Block pointer.
struct BlockCompletion {
    explicit BlockCompletion(const gfsim::RID& bid) : rid(bid) {}
    gfsim::RID rid;
};

class BROB final : public gfsim::SimModule {
public:
    static constexpr unsigned AllocationWidth = 4;
    typedef std::array<std::shared_ptr<Block>, AllocationWidth> AllocationBatch;
    typedef std::array<gfsim::RID, AllocationWidth> AllocationIDs;

    BROB(gfsim::SimQueue<BlockCompletion>* complete, gfsim::SimQueue<Block>* retire,
         unsigned depth = 4);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;

    // Combinational query: no reservation, no state update, repeatable during Work.
    unsigned GetAcceptedCount(unsigned requestCount) const;

    // Submit exactly the granted prefix; return its BIDs, with unused lanes invalid.
    // One caller, at most one batch per Work phase.
    // Current observations remain unchanged until this owner commits in Xfer.
    AllocationIDs Allocate(const AllocationBatch& requests, unsigned acceptedCount);

    // Current live entries in this single block stream only; invalid/stale BIDs assert.
    bool IsOlder(const gfsim::RID& left, const gfsim::RID& right) const;

    // Current-state queries during Work or at quiescent cycle boundaries.
    unsigned Size() const { return static_cast<unsigned>(tail_.Read() - head_.Read()); }
    std::uint64_t Allocated() const { return tail_.Read(); }
    std::uint64_t Completed() const { return completedCount_.Read(); }
    std::uint64_t Retired() const { return head_.Read(); }

private:
    typedef std::shared_ptr<Block> Handle;
    enum class Status { Free, Allocated, Completed };
    struct Entry {
        explicit Entry(unsigned index);
        gfsim::SimState<Handle> block;
        gfsim::SimState<gfsim::RID> bid;
        gfsim::SimState<Status> status;
        gfsim::SimState<std::uint64_t> startCycle;
    };

    INPUT gfsim::SimQueue<BlockCompletion>* complete_;
    OUTPUT gfsim::SimQueue<Block>* retire_;
    const unsigned depth_;
    std::vector<std::unique_ptr<Entry>> entries_;
    // Cumulative sequences since reset, not wrapped slot indices.
    // Retirement alone writes head; allocation alone writes tail.
    gfsim::SimState<std::uint64_t> head_, tail_, completedCount_;
    // Fixed, non-owning lifecycle list for embedded fields, never topology objects.
    std::vector<gfsim::SimObj*> states_;

    PURE static unsigned Slot(std::uint64_t sequence, unsigned depth) { return sequence % depth; }
    PURE static gfsim::RID MakeBID(std::uint64_t sequence, unsigned depth)
    {
        return gfsim::RID(Slot(sequence, depth), (sequence / depth) % 2 != 0);
    }
    PURE static bool OlderBID(const gfsim::RID& left, const gfsim::RID& right)
    {
        return left.wrap == right.wrap ? left.value < right.value : left.value > right.value;
    }
    PURE static unsigned AcceptCount(unsigned requestCount, unsigned used, unsigned depth)
    {
        const unsigned free = depth - used;
        return requestCount < free ? requestCount : free;
    }
    void ValidateAllocation(const AllocationBatch& requests, unsigned acceptedCount) const;
    const Entry& LiveEntry(const gfsim::RID& bid) const;
    static constexpr unsigned MaxDepth = 512;
    // Accessed only by the sole allocation caller; reset at quiescence.
    bool allocationCalled_ = false;
    std::uint64_t allocationCycle_ = 0;
    void Complete();
    void Retire();
};

} // namespace block_example
