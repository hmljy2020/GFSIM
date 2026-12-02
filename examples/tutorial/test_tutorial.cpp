#include <sstream>
#include <vector>
#include "ScalarBench.h"
#include "PacketBench.h"
#include "TableBench.h"

namespace {
using namespace gfsim;
using namespace tutorial;

std::vector<unsigned> Snapshot(const ScalarBench& bench)
{ return {static_cast<unsigned>(bench.Total())}; }
std::vector<unsigned> Snapshot(const PacketBench& bench)
{ return {bench.BlockedCycles()}; }
std::vector<unsigned> Snapshot(const TableBench& bench)
{
    const auto values = bench.Values();
    return std::vector<unsigned>(values.begin(), values.end());
}

template<class Bench>
std::vector<unsigned> Run(unsigned workers, unsigned cycles, unsigned outputs,
                          unsigned objects, const std::string& event,
                          const std::string& reportLabel)
{
    // 控制线程只在 Step 返回后观察，避免与 worker 的诊断字段竞争。
    std::ostringstream log, report, graph;
    SimSystem sim;
    auto top = std::make_shared<Bench>(&sim);
    sim.AddModule(top);
    if (workers) { sim.SetWorkerCount(workers); sim.SetParallelChildren(top.get()); }
    sim.SetDeadlockThreshold(8);
    sim.GetLogger().SetOutput(log);
    sim.GetLogger().SetLevel(LogLevel::Debug);
    sim.GetReporter().SetOutput(report);
    sim.Build();
    GFSIM_ASSERT(top->Objects().size() == objects);
    for (const auto& child : top->Submodules()) {
        GFSIM_ASSERT(child->Parent() == top.get() && child->GetSim() == &sim);
    }
    sim.WriteDot(graph);
    if (objects == 4) {
        // 两个 caller 各引用两个 bank，测试台还引用两个 bank。
        std::size_t edges = 0, at = 0;
        while ((at = graph.str().find("label=\"method\"", at)) != std::string::npos) { ++edges; ++at; }
        GFSIM_ASSERT(edges == 6 && graph.str().find("field[") == std::string::npos);
    }
    std::vector<unsigned> expected;
    for (unsigned pass = 0; pass < 2; ++pass) {
        std::vector<unsigned> history;
        while (!sim.NeedTerminate() && sim.Cycles() < 32) {
            sim.Step();
            const auto values = Snapshot(*top);
            history.insert(history.end(), values.begin(), values.end());
            history.push_back(static_cast<unsigned>(top->OutputsChecked()));
            history.push_back(static_cast<unsigned>(top->StimuliSent()));
        }
        GFSIM_ASSERT(sim.NeedTerminate() && sim.Cycles() == cycles);
        GFSIM_ASSERT(top->OutputsChecked() == outputs);
        GFSIM_ASSERT(top->StimuliSent() == (objects == 4 ? 0 : 3));
        sim.ReportStat();
        GFSIM_ASSERT(log.str().find(event) != std::string::npos);
        GFSIM_ASSERT(report.str().find(reportLabel) != std::string::npos);
        if (pass == 0) expected = history;
        else GFSIM_ASSERT(history == expected) << "Reset must reproduce every cycle";
        sim.Reset();
        GFSIM_ASSERT(top->OutputsChecked() == 0 && top->StimuliSent() == 0);
    }
    return expected;
}

template<class Bench>
void Deadlock(unsigned workers)
{
    SimSystem sim;
    auto top = std::make_shared<Bench>(&sim, false); // 没有可发送刺激/调用请求
    sim.AddModule(top);
    if (workers) { sim.SetWorkerCount(workers); sim.SetParallelChildren(top.get()); }
    sim.GetLogger().SetLevel(LogLevel::Off);
    sim.SetDeadlockThreshold(2);
    sim.Build();
    const auto initial = Snapshot(*top);
    for (unsigned pass = 0; pass < 2; ++pass) {
        bool caught = false;
        try { sim.Run(16); } catch (const DeadlockError&) { caught = true; }
        GFSIM_ASSERT(caught && sim.IsDeadlocked() && sim.Cycles() == 2);
        GFSIM_ASSERT(!sim.NeedTerminate() && Snapshot(*top) == initial);
        sim.Reset();
    }
}
}

int main()
{
    const auto scalar = Run<ScalarBench>(0, 7, 3, 3, "accumulate", "Accumulated sum");
    const auto packets = Run<PacketBench>(0, 9, 3, 3, "forwarder.blocked", "Output-blocked cycles");
    const auto tables = Run<TableBench>(0, 5, 4, 4, "caller_0.propose", "proposals");
    for (unsigned workers : {1u, 2u, 4u}) {
        GFSIM_ASSERT(scalar == Run<ScalarBench>(workers, 7, 3, 3, "accumulate", "Accumulated sum"));
        GFSIM_ASSERT(packets == Run<PacketBench>(workers, 9, 3, 3, "forwarder.blocked", "Output-blocked cycles"));
        GFSIM_ASSERT(tables == Run<TableBench>(workers, 5, 4, 4, "caller_0.propose", "proposals"));
    }
    for (unsigned workers : {0u, 1u, 2u, 4u}) {
        Deadlock<ScalarBench>(workers);
        Deadlock<PacketBench>(workers);
        Deadlock<TableBench>(workers);
    }
}
