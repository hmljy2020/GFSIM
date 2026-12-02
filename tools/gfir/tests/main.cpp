#include "PipelineBench.h"
#include "Containers.h"
#include "Cell.h"
#include "Lane.h"
#include "ArrayReader.h"
#include "Holder.h"
#include "Reader.h"
#include "Node.h"
#include "Arithmetic.h"
#include "Stop.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <limits>
using namespace gfir_model;

static std::vector<std::string> runPipeline(unsigned workers, const std::string& directory)
{
    gfsim::SimSystem sim;
    std::ostringstream log, report, trace;
    sim.GetLogger().SetOutput(log);
    sim.GetLogger().SetLevel(gfsim::LogLevel::Debug);
    sim.GetReporter().SetOutput(report);
    sim.SetDeadlockThreshold(20);
    auto bench = std::make_shared<PipelineBench>(&sim);
    sim.AddModule(bench);
    if (workers) { sim.SetWorkerCount(workers); sim.SetParallelChildren(bench->pipeline.get()); }
    sim.Build();
    auto top = bench->pipeline;
    GFSIM_ASSERT(top->Objects().size() == 6 && top->Submodules().size() == 4);
    GFSIM_ASSERT(top->gfir_get_bank()->Objects().empty());
    sim.EnableTrace(trace);
    std::vector<std::string> signature;
    for (unsigned round = 0; round < 2; ++round) {
        std::vector<std::string> now;
        while (!sim.NeedTerminate() && sim.Cycles() < 50) {
            // Check a full output leaves both the visible input and current sum intact.
            const auto before = sim.Cycles();
            auto input = top->gfir_get_requests();
            auto output = top->gfir_get_responses();
            const bool blocked = before >= 3 && before < 5;
            if (blocked) GFSIM_ASSERT(!input->Empty() && output->Full() && input->Peek() == 2);
            sim.Step();
            if (blocked) GFSIM_ASSERT(input->Peek() == 2 && top->gfir_get_bank()->Get() == 1);
            std::ostringstream row;
            row << top->gfir_get_source()->Sent() << ',' << top->gfir_get_sink()->Count()
                << ',' << top->gfir_get_bank()->Get() << ',' << input->Size() << ',' << output->Size();
            now.push_back(row.str());
        }
        GFSIM_ASSERT(sim.NeedTerminate() && !sim.IsDeadlocked());
        GFSIM_ASSERT(bench->StimuliSent() == 3 && bench->OutputsChecked() == 3);
        if (round == 0) {
            signature = now;
            sim.ReportStat();
            sim.DisableTrace();
            if (!workers) {
                sim.SaveDot(directory + "/pipeline.dot");
                std::ofstream file(directory + "/pipeline.json"); file << trace.str();
            }
            sim.Reset();
            GFSIM_ASSERT(top->gfir_get_bank()->Get() == 0 && top->gfir_get_sink()->Count() == 0);
        } else GFSIM_ASSERT(now == signature);
    }
    GFSIM_ASSERT(log.str().find("progress event") != std::string::npos);
    GFSIM_ASSERT(report.str().find("cycles since Reset") != std::string::npos);
    return signature;
}
static void containers(const std::string& directory)
{
    gfsim::SimSystem sim;
    std::ostringstream silent;
    sim.GetLogger().SetOutput(silent);
    auto top = std::make_shared<Containers>("containers", &sim);
    sim.AddModule(top);
    sim.SetWorkerCount(4); sim.SetParallelChildren(top.get());
    sim.Build();
    std::ostringstream trace;
    sim.EnableTrace(trace);
    GFSIM_ASSERT(top->Objects().size() == 13);
    GFSIM_ASSERT(top->gfir_get_banks()[0]->Tag() == 17 && top->gfir_get_banks()[1]->Tag() == 17);
    GFSIM_ASSERT(top->gfir_get_holder()->gfir_get_nested()->Tag() == 7);
    for (unsigned i = 0; i < 8; ++i) {
        sim.Step();
        GFSIM_ASSERT(top->gfir_get_left()->Get() == i + 1);
        GFSIM_ASSERT(top->gfir_get_right()->Get() == i + 1);
        GFSIM_ASSERT(top->gfir_get_selfNode()->Get() == i + 1);
    }
    GFSIM_ASSERT(top->gfir_get_reader()->At(0) == 14 && top->gfir_get_reader()->At(1) == 16);
    GFSIM_ASSERT(top->gfir_get_holder()->gfir_get_reader()->Get() == 14);
    GFSIM_ASSERT(top->gfir_get_nestedReader()->Get() == 0);
    sim.SaveDot(directory + "/containers.dot");
    sim.DisableTrace();
    std::ofstream traceFile(directory + "/containers.json"); traceFile << trace.str();
    bool badIndex = false;
    try { top->gfir_get_reader()->At(std::numeric_limits<std::uint64_t>::max()); }
    catch (const gfsim::AssertionError&) { badIndex = true; }
    GFSIM_ASSERT(badIndex);
    sim.Reset();
    GFSIM_ASSERT(top->gfir_get_banks()[0]->Tag() == 17);
    GFSIM_ASSERT(top->gfir_get_reader()->At(0) == 0 && top->gfir_get_reader()->At(1) == 0);
    for (unsigned i = 0; i < 8; ++i) sim.Step();
    GFSIM_ASSERT(top->gfir_get_reader()->At(0) == 14 && top->gfir_get_reader()->At(1) == 16);
}
static void methodsAndControl()
{
    gfsim::SimSystem sim;
    auto a = std::make_shared<Node>("a", &sim), b = std::make_shared<Node>("b", &sim);
    a->gfir_bind_refs(b.get()); b->gfir_bind_refs(a.get());
    sim.AddModule(a); sim.AddModule(b);
    sim.SetDeadlockThreshold(2); sim.Build();
    bool deadlock = false;
    try { sim.Run(10); } catch (const gfsim::DeadlockError&) { deadlock = true; }
    GFSIM_ASSERT(deadlock);
    GFSIM_ASSERT(sim.IsDeadlocked() && sim.Cycles() == 2 && a->Get() == 2 && b->Get() == 2);
    gfsim::SimSystem arithmetic;
    auto calc = std::make_shared<Arithmetic>("arithmetic", &arithmetic);
    arithmetic.AddModule(calc); arithmetic.Build();
    GFSIM_ASSERT(calc->Evaluate(std::numeric_limits<std::uint32_t>::max(), 1) == 0);
    GFSIM_ASSERT(calc->Evaluate(5, 3) == 2 && calc->Bits() == 0);
    gfsim::SimSystem stopping;
    auto stop = std::make_shared<Stop>("stop", &stopping);
    stopping.AddModule(stop); stopping.Build(); stopping.Step();
    GFSIM_ASSERT(stopping.NeedTerminate() && stopping.TerminationReason() == "GFIR finished");
}
int main(int argc, char** argv)
{
    GFSIM_ASSERT(argc == 2);
    const std::string dir = argv[1];
    GFSIM_ASSERT(runPipeline(0, dir) == runPipeline(4, dir));
    containers(dir);
    methodsAndControl();
}
