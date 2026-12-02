#include <fstream>
#include <iostream>
#include "BROBSystem.h"

int main(int argc, char** argv)
{
    try {
        if (argc > 3) throw std::invalid_argument("usage: brob_example [topology.dot] [trace.json]");
        std::ofstream trace;
        gfsim::SimSystem sim;
        auto top = std::make_shared<block_example::BROBSystem>(&sim);
        sim.AddModule(top);
        sim.GetLogger().SetLevel(gfsim::LogLevel::Info);
        sim.SetDeadlockThreshold(16);
        sim.Build();
        if (argc > 1) sim.SaveDot(argv[1]);
        if (argc > 2) {
            trace.open(argv[2]);
            if (!trace) throw std::runtime_error("cannot open trace file");
            sim.EnableTrace(trace);
        }
        sim.Run(128);
        sim.DisableTrace();
        sim.ReportStat();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
