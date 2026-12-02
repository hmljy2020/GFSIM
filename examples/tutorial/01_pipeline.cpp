#include <iostream>
#include "ScalarBench.h"

int main(int argc, char** argv)
{
    try {
        if (argc > 2) throw std::invalid_argument("usage: tutorial_01_pipeline [topology.dot]");
        gfsim::SimSystem sim;
        auto top = std::make_shared<tutorial::ScalarBench>(&sim);
        sim.AddModule(top); // 系统只注册根，内部对象由根 Build
        sim.GetLogger().SetLevel(gfsim::LogLevel::Debug);
        sim.SetDeadlockThreshold(8);
        sim.Build();
        if (argc == 2) sim.SaveDot(argv[1]);
        sim.Run(32);
        GFSIM_ASSERT(top->Total() == 6 && top->OutputsChecked() == 3);
        sim.ReportStat();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; // 入口负责呈现异常，module 用 Log/Report
        return 1;
    }
}
