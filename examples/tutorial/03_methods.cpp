#include <iostream>
#include "TableBench.h"

int main(int argc, char** argv)
{
    try {
        if (argc > 3) throw std::invalid_argument("usage: tutorial_03_methods [workers: 0|1|2|4] [topology.dot]");
        const std::string count = argc > 1 ? argv[1] : "0";
        if (count != "0" && count != "1" && count != "2" && count != "4")
            throw std::invalid_argument("workers must be 0, 1, 2, or 4");
        gfsim::SimSystem sim;
        auto top = std::make_shared<tutorial::TableBench>(&sim);
        sim.AddModule(top);
        if (count != "0") {
            sim.SetWorkerCount(static_cast<std::size_t>(std::stoul(count)));
            sim.SetParallelChildren(top.get()); // 直接 child 子树轮流分配给固定 worker
        }
        sim.GetLogger().SetLevel(gfsim::LogLevel::Debug);
        sim.SetDeadlockThreshold(8);
        sim.Build();
        if (argc == 3) sim.SaveDot(argv[2]);
        sim.Run(8);
        const std::array<int, 4> expected{{12, 12, 22, 22}};
        GFSIM_ASSERT(top->Values() == expected && sim.Cycles() == 5);
        sim.ReportStat(); // 各 worker 已停止本拍工作，可以安全汇总统计
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
