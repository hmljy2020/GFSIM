#pragma once
#include <array>
#include "SimModule.h"
#include "SimState.h"

namespace tutorial {
class StateBank final : public gfsim::SimModule {
public:
    StateBank(std::string name, int initial);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;

    // 普通 C++ method：谁调用，函数体就在哪个线程执行。
    int Query(std::size_t field) const;
    void Propose(std::size_t field, int value);

private:
    // 两个独立实例可分别由两个 worker 写；一个 struct state 的两个成员不行。
    std::array<gfsim::SimState<int>, 2> fields_;
};
using BankTable = std::array<StateBank*, 2>;
}
