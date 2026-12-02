#include <fstream>
#include <iostream>
#include "PacketBench.h"

int main(int argc, char** argv)
{
    try {
        if (argc > 3) throw std::invalid_argument("usage: tutorial_02_backpressure [topology.dot] [trace.json]");
        // 输出流先于 sim 构造，异常退出时仍比 sim 活得久。
        std::ofstream trace;
        gfsim::SimSystem sim;
        auto top = std::make_shared<tutorial::PacketBench>(&sim);
        sim.AddModule(top);
        sim.GetLogger().SetLevel(gfsim::LogLevel::Debug);
        sim.SetDeadlockThreshold(8); // 允许例子中人为等待接收的有限空闲拍
        sim.Build();
        if (argc >= 2) sim.SaveDot(argv[1]);
        if (argc == 3) {
            trace.open(argv[2]);
            if (!trace) throw std::runtime_error("cannot open trace output");
            sim.EnableTrace(trace); // 默认每拍采样，包含 cycle 0
        }
        sim.Run(32);
        sim.DisableTrace(); // 在 Reset 或销毁流之前关闭 trace
        GFSIM_ASSERT(top->BlockedCycles() > 0 && top->OutputsChecked() == 3);
        sim.ReportStat();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
