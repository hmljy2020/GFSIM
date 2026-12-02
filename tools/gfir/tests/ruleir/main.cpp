#include "RuleBench.h"
#include "ArrayTop.h"
#include "Cell.h"
#include <fstream>
#include <sstream>
#include <vector>

int main(int argc, char** argv)
{
    GFSIM_ASSERT(argc == 2);
    gfsim::SimSystem sim;
    std::ostringstream logs, reports, trace;
    sim.GetLogger().SetOutput(logs);
    sim.GetLogger().SetLevel(gfsim::LogLevel::Debug);
    sim.GetReporter().SetOutput(reports);
    sim.SetDeadlockThreshold(20);
    auto bench = std::make_shared<RuleBench>(&sim);
    sim.AddModule(bench);
    sim.Build();
    auto model = bench->Model();
    GFSIM_ASSERT(model->Objects().size() == 8 && model->Submodules().size() == 6);
    sim.EnableTrace(trace);
    std::vector<std::string> first;
    for (unsigned round = 0; round < 2; ++round) {
        std::vector<std::string> signature;
        while (!sim.NeedTerminate() && sim.Cycles() < 30) {
            auto input = model->gfir_get_requests();
            auto output = model->gfir_get_responses();
            bool blocked = !input->Empty() && output->Full();
            auto beforeInput = blocked ? input->Peek() : 0;
            auto beforeState = model->gfir_get_bank()->Get_body();
            sim.Step();
            if (blocked) {
                GFSIM_ASSERT(!input->Empty() && input->Peek() == beforeInput);
                GFSIM_ASSERT(model->gfir_get_bank()->Get_body() == beforeState);
            }
            std::ostringstream row;
            row << model->gfir_get_source()->Sent() << ',' << model->gfir_get_sink()->Count()
                << ',' << model->gfir_get_bank()->Get_body() << ',' << input->Size() << ',' << output->Size();
            signature.push_back(row.str());
        }
        GFSIM_ASSERT(sim.NeedTerminate() && !sim.IsDeadlocked());
        GFSIM_ASSERT(bench->StimuliSent() == 3 && bench->OutputsChecked() == 3);
        if (!round) {
            first = signature;
            sim.ReportStat();
            sim.DisableTrace();
            sim.SaveDot(std::string(argv[1]) + "/ruleir.dot");
            std::ofstream file(std::string(argv[1]) + "/ruleir.json"); file << trace.str();
            sim.Reset();
            GFSIM_ASSERT(bench->BlockedCycles() == 0 && model->gfir_get_bank()->Get_body() == 0);
        } else GFSIM_ASSERT(signature == first);
    }
    GFSIM_ASSERT(logs.str().find("progress event") != std::string::npos);
    GFSIM_ASSERT(reports.str().find("cycles since Reset") != std::string::npos);
    gfsim::SimSystem arrays;
    auto arrayModel = std::make_shared<gfir_model::ArrayTop>("arrays", &arrays);
    arrays.AddModule(arrayModel); arrays.Build();
    for (unsigned i = 0; i < 4; ++i) arrays.Step();
    GFSIM_ASSERT(arrayModel->gfir_get_cells()[0]->Get_body() == 2);
    GFSIM_ASSERT(arrayModel->gfir_get_cells()[1]->Get_body() == 3);
    // No special scheduler: the ordinary no-progress threshold remains active.
    sim.Reset(); sim.SetDeadlockThreshold(1);
    bool deadlocked = false;
    try { sim.Run(30); } catch (const gfsim::DeadlockError&) { deadlocked = true; }
    GFSIM_ASSERT(deadlocked && sim.IsDeadlocked() && sim.Cycles() == 5);
}
