#include <functional>
#include <sstream>
#include "BROBSystem.h"

namespace {
using namespace block_example;

struct Fixture {
    std::ostringstream log, report, trace;
    gfsim::SimSystem sim;
    std::shared_ptr<BROBSystem> top;
    const unsigned depth;
    BROB* rob;
    BROBBench* bench;

    Fixture(unsigned depth = 4, const BROBScenario& scenario = BROBScenario(), unsigned workers = 0)
        : top(std::make_shared<BROBSystem>(&sim, depth, scenario)), depth(depth), rob(nullptr), bench(nullptr)
    {
        sim.GetLogger().SetOutput(log);
        sim.GetLogger().SetLevel(gfsim::LogLevel::Debug);
        sim.GetReporter().SetOutput(report);
        sim.AddModule(top);
        if (workers) {
            sim.SetWorkerCount(workers);
            sim.SetParallelChildren(top.get());
        }
        sim.SetDeadlockThreshold(100); // Includes deliberate, bounded bench delays.
        sim.Build();
        for (const auto& child : top->Submodules()) {
            if (auto* r = dynamic_cast<BROB*>(child.get())) rob = r;
            if (auto* b = dynamic_cast<BROBBench*>(child.get())) bench = b;
            GFSIM_ASSERT(child->Parent() == top.get() && child->GetSim() == &sim);
        }
        GFSIM_ASSERT(rob && bench && top->Objects().size() == 4);
        GFSIM_ASSERT(rob->Objects().empty() && bench->Objects().empty());
        std::ostringstream dot;
        sim.WriteDot(dot);
        GFSIM_ASSERT(dot.str().find("label=\"method\"") != std::string::npos);
        GFSIM_ASSERT(dot.str().find("Queue\\nallocate") == std::string::npos);
    }

    template <typename T = Block>
    gfsim::SimQueue<T>& Queue(const std::string& name)
    {
        for (auto* obj : top->Objects())
            if (obj->Name() == name) return dynamic_cast<gfsim::SimQueue<T>&>(*obj);
        throw std::logic_error("missing queue " + name);
    }

    void Until(const std::function<bool()>& ready)
    {
        for (unsigned n = 0; n < 128 && !ready(); ++n) {
            GFSIM_ASSERT(!sim.NeedTerminate()) << "terminated before condition";
            sim.Step();
        }
        GFSIM_ASSERT(ready()) << "condition did not arrive";
    }

    void Finish()
    {
        sim.Run(128);
        GFSIM_ASSERT(sim.NeedTerminate() && !sim.IsDeadlocked());
        GFSIM_ASSERT(sim.TerminationReason() == "brob_bench complete");
        const auto count = bench->RetirementOrder().size();
        GFSIM_ASSERT(rob->Size() == 0 && rob->Allocated() == count);
        GFSIM_ASSERT(rob->Completed() == count && rob->Retired() == count);
        GFSIM_ASSERT(bench->StimuliSent() == 2 * count && bench->OutputsChecked() == 2 * count);
        GFSIM_ASSERT(bench->BIDs().size() == count);
        for (unsigned i = 0; i < count; ++i) {
            GFSIM_ASSERT(bench->RetirementOrder()[i] == i);
            GFSIM_ASSERT(bench->BIDs()[i] == gfsim::RID(i % depth, (i / depth) % 2 != 0));
        }
    }
};

std::uint64_t Reordering(unsigned workers)
{
    Fixture f(4, BROBScenario(), workers);
    f.sim.EnableTrace(f.trace);
    f.sim.Step();
    GFSIM_ASSERT(f.rob->Allocated() == 4 && f.rob->Size() == 4 && f.rob->Completed() == 0);
    GFSIM_ASSERT(f.bench->StimuliSent() == 5); // Four allocations plus one completion sent.

    f.Until([&] { return f.rob->Completed() == 2; });
    GFSIM_ASSERT(f.rob->Retired() == 0 && f.Queue("retire").Empty());
    f.Until([&] { return f.rob->Completed() == 3; });
    // Completing head block 0 does not retire it in the same Work phase.
    GFSIM_ASSERT(f.rob->Retired() == 0);
    f.Finish();
    const auto cycles = f.sim.Cycles();
    f.sim.DisableTrace();
    f.sim.ReportStat();
    GFSIM_ASSERT(f.report.str().find("Retired blocks since reset") != std::string::npos);
    GFSIM_ASSERT(f.log.str().find("complete") != std::string::npos);
    GFSIM_ASSERT(f.trace.str().find("allocated_to_retired") != std::string::npos);
    GFSIM_ASSERT(f.trace.str().find("block=2") != std::string::npos);
    GFSIM_ASSERT(f.trace.str().find("block=4 bid=0:1") != std::string::npos);
    GFSIM_ASSERT(f.trace.str().find("bid=2:0 valid=1") != std::string::npos);
    f.sim.Reset();
    GFSIM_ASSERT(f.rob->Size() == 0 && f.rob->Allocated() == 0 && f.rob->Completed() == 0);
    GFSIM_ASSERT(f.rob->Retired() == 0 && f.bench->StimuliSent() == 0);
    GFSIM_ASSERT(f.bench->BIDs().empty());
    f.Finish();
    GFSIM_ASSERT(f.sim.Cycles() == cycles);
    return cycles;
}

void Backpressure()
{
    Fixture f;
    auto& complete = f.Queue<BlockCompletion>("complete");
    complete.setStall();
    f.sim.Step();
    const auto waiting = f.bench->Requests()[2];
    const auto staged = complete.Snapshot();
    GFSIM_ASSERT(staged.visible.empty() && staged.staged.size() == 1);
    GFSIM_ASSERT(staged.staged[0] == "bid=2:0 valid=1" && staged.delays.size() == 1);
    for (unsigned n = 0; n < 3; ++n) f.sim.Step();
    GFSIM_ASSERT(f.rob->Allocated() == 4 && f.rob->Completed() == 0);
    GFSIM_ASSERT(f.bench->Requests()[2] == waiting && waiting->id == 2);
    complete.unsetStall();
    f.sim.Step(); // BID-only completion becomes visible; the Block itself stays unchanged.
    const auto notification = complete.Front();
    GFSIM_ASSERT(notification->rid == f.bench->BIDs()[2]);
    GFSIM_ASSERT(complete.Snapshot().visible[0] == "bid=2:0 valid=1");
    f.sim.Step();
    GFSIM_ASSERT(complete.Empty() && f.rob->Completed() == 1);
    f.Finish();

    f.sim.Reset();
    auto& retire = f.Queue("retire");
    retire.setStall();
    f.Until([&] { return f.rob->Retired() == 1 && f.rob->Completed() >= 3; });
    const auto first = f.bench->Requests()[0];
    const auto second = f.bench->Requests()[1];
    for (unsigned n = 0; n < 4; ++n) f.sim.Step();
    GFSIM_ASSERT(f.rob->Retired() == 1 && retire.SizeW() == 1 && retire.Empty());
    GFSIM_ASSERT(second->id == 1 && f.bench->Requests()[1] == second);
    retire.unsetStall();
    f.sim.Step();
    GFSIM_ASSERT(retire.Front() == first && first->id == 0);
    f.Until([&] { return !retire.Empty() && retire.Front() == second; });
    f.Finish();

    f.sim.Reset();
    retire.setStall();
    f.sim.SetDeadlockThreshold(4);
    bool deadlocked = false;
    try { f.sim.Run(64); }
    catch (const gfsim::DeadlockError&) { deadlocked = true; }
    GFSIM_ASSERT(deadlocked && f.sim.IsDeadlocked() && f.sim.StalledCycles() == 4);
    f.sim.Reset(); // Clear occupied entries, staged queues, and method-call guard.
    GFSIM_ASSERT(!retire.getStall() && retire.Empty() && retire.SizeW() == 0);
    f.sim.SetDeadlockThreshold(16);
    f.Finish();
}

void FullRingAndWrap()
{
    BROBScenario delayed;
    delayed.completionOrder = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    delayed.completeAfterCycle = 40;
    Fixture f(5, delayed, 2);
    f.sim.Step();
    GFSIM_ASSERT(f.rob->Allocated() == 4 && f.rob->Size() == 4);
    const auto lastAccepted = f.bench->Requests()[4];
    const auto rejected = f.bench->Requests()[5];
    f.sim.Step(); // Requests 4..7: only request 4 fits.
    GFSIM_ASSERT(f.rob->Allocated() == 5 && f.rob->Size() == 5);
    GFSIM_ASSERT(f.bench->StimuliSent() == 5 && f.bench->OutputsChecked() == 5);
    for (unsigned n = 0; n < 3; ++n) f.sim.Step(); // Zero accepted on full ring.
    GFSIM_ASSERT(f.rob->Allocated() == 5 && f.rob->Size() == 5);
    GFSIM_ASSERT(f.bench->Requests()[5] == rejected && rejected->id == 5);
    GFSIM_ASSERT(f.bench->Requests()[4] == lastAccepted && lastAccepted->id == 4);
    GFSIM_ASSERT(f.bench->StimuliSent() == 5 && f.bench->OutputsChecked() == 5);
    f.Finish(); // Rejected suffix retries using the original objects, including wrapped slots.

    BROBScenario sequential;
    sequential.completionOrder = {0, 1, 2, 3, 4, 5, 6, 7};
    Fixture single(1, sequential);
    single.Until([&] { return single.rob->Retired() == 1; });
    // Full current state prevents same-cycle reuse, even though head just retired.
    GFSIM_ASSERT(single.rob->Allocated() == 1 && single.rob->Size() == 0);
    single.Finish(); // Eight reuses of one slot must each wait for their own completion.

    // A non-power-of-two ring exercises modulo indexing after many wraps.
    // Concurrent allocation and retirement must preserve occupancy after Xfer.
    sequential.completionOrder = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    sequential.allocationWidth = 1;
    Fixture triple(3, sequential, 2);
    bool simultaneous = false;
    for (unsigned cycle = 0; cycle < 128 && !triple.sim.NeedTerminate(); ++cycle) {
        const auto allocated = triple.rob->Allocated();
        const auto retired = triple.rob->Retired();
        const unsigned occupied = triple.rob->Size();
        triple.sim.Step();
        GFSIM_ASSERT(triple.rob->Size() <= 3);
        if (triple.rob->Allocated() == allocated + 1 && triple.rob->Retired() == retired + 1) {
            simultaneous = true;
            GFSIM_ASSERT(triple.rob->Size() == occupied);
        }
    }
    GFSIM_ASSERT(simultaneous && triple.sim.NeedTerminate());
    triple.Finish();
}

void AdmissionQuery()
{
    BROBScenario delayed;
    delayed.completionOrder = {0, 1, 2, 3, 4, 5};
    delayed.completeAfterCycle = 10;
    for (unsigned depth = 1; depth <= BROB::AllocationWidth; ++depth) {
        Fixture f(depth, delayed);
        GFSIM_ASSERT(f.rob->GetAcceptedCount(0) == 0);
        GFSIM_ASSERT(f.rob->GetAcceptedCount(1) == 1);
        GFSIM_ASSERT(f.rob->GetAcceptedCount(4) == depth);
        bool invalid = false;
        try { f.rob->GetAcceptedCount(5); }
        catch (const std::invalid_argument&) { invalid = true; }
        GFSIM_ASSERT(invalid && f.rob->Size() == 0 && f.rob->Allocated() == 0);
        f.sim.Step(); // Each possible nonzero grant enables only the accepted prefix.
        GFSIM_ASSERT(f.rob->Allocated() == depth && f.rob->GetAcceptedCount(4) == 0);
        f.Finish(); // Original handles must survive masked lanes and later retries.
    }
}

void BIDWrappingAndAge()
{
    BROBScenario scenario;
    scenario.completionOrder = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    scenario.allocationWidth = 3;
    scenario.allocationInterval = 8; // Let earlier entries drain, then cross a boundary in one batch.
    for (unsigned workers : {0u, 2u}) {
        Fixture f(5, scenario, workers);
        bool crossedBatch = false, wrapUp = false, wrapDown = false;
        for (unsigned cycle = 0; cycle < 128 && !f.sim.NeedTerminate(); ++cycle) {
            const auto before = f.rob->Allocated();
            f.sim.Step();
            const auto& bids = f.bench->BIDs();
            if (f.rob->Allocated() - before > 1 &&
                bids[before].wrap != bids.back().wrap) crossedBatch = true;
            for (auto i = f.rob->Retired(); i < f.rob->Allocated(); ++i) {
                for (auto j = f.rob->Retired(); j < f.rob->Allocated(); ++j) {
                    GFSIM_ASSERT(f.rob->IsOlder(bids[i], bids[j]) == (i < j));
                    if (i < j && bids[i].wrap != bids[j].wrap) {
                        if (bids[i].wrap) wrapDown = true;
                        else wrapUp = true;
                    }
                }
            }
        }
        GFSIM_ASSERT(crossedBatch && wrapUp && wrapDown);
        f.Finish();
        // Two turns deliberately repeat the same identity; this is not a permanent generation tag.
        GFSIM_ASSERT(f.bench->BIDs()[0] == f.bench->BIDs()[10]);
        bool freedRejected = false;
        try { f.rob->IsOlder(f.bench->BIDs()[0], f.bench->BIDs()[1]); }
        catch (const gfsim::AssertionError&) { freedRejected = true; }
        GFSIM_ASSERT(freedRejected);
    }
}

void InvalidCompletions()
{
    // Deliberate fault injection at quiescent boundaries; normal producers never mutate packets.
    for (unsigned fault = 0; fault < 5; ++fault) {
        Fixture f;
        auto& complete = f.Queue<BlockCompletion>("complete");
        if (fault == 4) {
            f.Until([&] { return !complete.Empty() && complete.Peek().rid.wrap; });
            // The slot has genuinely been reused: inject its previous incarnation's BID.
            complete.Front()->rid = f.bench->BIDs()[complete.Peek().rid.value];
        } else {
            f.sim.Step(); // B0..B3 allocated; B2 completion visible.
            if (fault == 0) complete.Front()->rid = gfsim::RID();
            if (fault == 1) complete.Front()->rid = gfsim::RID(4, false);
            if (fault == 2) complete.Front()->rid = gfsim::RID(2, true);
            if (fault == 3) {
                const auto duplicate = complete.Peek().rid;
                f.sim.Step(); // Complete B2 once while B0 is still incomplete.
                f.Until([&] { return !complete.Empty(); });
                complete.Front()->rid = duplicate;
            }
        }
        const auto input = complete.Front();
        const auto completed = f.rob->Completed();
        bool rejected = false;
        try { f.sim.Step(); }
        catch (const gfsim::AssertionError&) { rejected = true; }
        GFSIM_ASSERT(rejected && f.rob->Completed() == completed && complete.Front() == input);
    }
}
} // namespace

int main()
{
    const auto serialCycles = Reordering(0);
    GFSIM_ASSERT(Reordering(2) == serialCycles);
    Backpressure();
    FullRingAndWrap();
    AdmissionQuery();
    BIDWrappingAndAge();
    InvalidCompletions();
}
