#include "RuleMeshBench.h"
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
template<class Bench> struct Fixture {
    gfsim::SimSystem sim;
    std::shared_ptr<Bench> bench;
    Fixture() : bench(std::make_shared<Bench>(&sim)) {
        sim.GetLogger().SetLevel(gfsim::LogLevel::Off);
        sim.SetDeadlockThreshold(32); sim.AddModule(bench); sim.Build();
    }
    void Run() { sim.Reset(); sim.Run(10000); }
    void Check() const {
        GFSIM_ASSERT(sim.NeedTerminate() && !sim.IsDeadlocked() && sim.Cycles() == 132);
        GFSIM_ASSERT(bench->StimuliSent() == 1560 && bench->OutputsChecked() == 1560);
        GFSIM_ASSERT(bench->TotalHops() == 6760);
        std::uint64_t latency = 0;
        for (const auto& t : bench->Timings()) { GFSIM_ASSERT(t.delivered > t.injected); latency += t.delivered - t.injected; }
        GFSIM_ASSERT(latency == 19246);
    }
    void Capture(const std::string& prefix) {
        std::ofstream trace(prefix + ".json");
        sim.Reset(); sim.EnableTrace(trace); sim.Run(10000); sim.DisableTrace(); Check();
        sim.SaveDot(prefix + ".dot");
        std::ofstream timing(prefix + ".tsv");
        timing << "packet_id\tinjected_cycle\tdelivered_cycle\n";
        unsigned id = 0;
        for (const auto& t : bench->Timings()) timing << id++ << '\t' << t.injected << '\t' << t.delivered << '\n';
    }
    double Measure(unsigned epochs) {
        const auto start = Clock::now();
        for (unsigned e = 0; e < epochs; ++e) Run();
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        Check(); return seconds;
    }
};
void Compare(const Fixture<mesh_example::MeshBench>& a, const Fixture<RuleMeshBench>& b) {
    for (unsigned id = 0; id < 1560; ++id) {
        const auto &x = a.bench->Timings()[id], &y = b.bench->Timings()[id];
        GFSIM_ASSERT(x.injected == y.injected && x.delivered == y.delivered) << "packet=" << id;
    }
}
}
int main(int argc, char** argv)
{
    try {
        if (argc < 3) throw std::invalid_argument("usage: ruleir-mesh --check DIR | --benchmark CSV [epochs=500] [samples=7]");
        Fixture<mesh_example::MeshBench> native;
        Fixture<RuleMeshBench> rule;
        if (std::string(argv[1]) == "--check") {
            native.Capture(std::string(argv[2]) + "/native");
            rule.Capture(std::string(argv[2]) + "/ruleir");
            Compare(native, rule);
            native.Run(); rule.Run(); native.Check(); rule.Check(); Compare(native, rule);
            Fixture<RuleMeshBench> stopped;
            for (auto* object : stopped.bench->Objects().front()->Objects())
                if (auto* queue = dynamic_cast<gfsim::SimQueue<std::uint64_t>*>(object)) queue->setStall();
            stopped.sim.SetDeadlockThreshold(2);
            bool deadlocked = false;
            try { stopped.sim.Run(100); } catch (const gfsim::DeadlockError&) { deadlocked = true; }
            GFSIM_ASSERT(deadlocked && stopped.sim.Cycles() == 4 && stopped.bench->StimuliSent() == 80);
            std::cout << "PASS: 132 cycles, 1560 packets, 6760 hops, latency 19246; all packet timings and Reset match\n";
        } else if (std::string(argv[1]) == "--benchmark") {
            const unsigned epochs = argc > 3 ? std::stoul(argv[3]) : 500;
            const unsigned samples = argc > 4 ? std::stoul(argv[4]) : 7;
            if (!epochs || !samples) throw std::invalid_argument("positive epochs and samples required");
            native.Run(); rule.Run(); native.Check(); rule.Check(); Compare(native, rule);
            std::ofstream out(argv[2]);
            if (!out) throw std::runtime_error("cannot open benchmark output");
            out << "model,sample,epochs,seconds,cycles_per_second,packets_per_second\n" << std::fixed << std::setprecision(9);
            for (unsigned sample = 0; sample < samples; ++sample) {
                for (unsigned position = 0; position < 2; ++position) {
                    const bool rir = (position + sample) % 2;
                    const double seconds = rir ? rule.Measure(epochs) : native.Measure(epochs);
                    out << (rir ? "ruleir_i64" : "native_shared_packet") << ',' << sample << ',' << epochs << ',' << seconds
                        << ',' << (132.0 * epochs / seconds) << ',' << (1560.0 * epochs / seconds) << '\n';
                }
                Compare(native, rule);
            }
        } else throw std::invalid_argument("unknown command");
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
