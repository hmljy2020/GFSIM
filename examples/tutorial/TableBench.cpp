#include "TableBench.h"
#include "TableCaller.h"

namespace tutorial {
TableBench::TableBench(gfsim::SimSystem* sim, bool enabled)
    : SimTestbench("table_bench", sim), enabled_(enabled) {}
void TableBench::Build()
{
    SetObjectCapacity(4); // 两个 bank + 两个 caller；没有 queue
    for (std::size_t i = 0; i < banks_.size(); ++i) {
        auto bank = std::make_shared<StateBank>("bank_" + std::to_string(i), i == 0 ? 10 : 20);
        banks_[i] = BindModule(bank.get()); // 测试台也会通过 method 检查这些目标
        AddSubmodule(bank);
    }
    // 先填完整数组，再将其地址传给 caller；不能传局部临时数组的地址。
    for (std::size_t field = 0; field < 2; ++field) {
        AddSubmodule(std::make_shared<TableCaller>("caller_" + std::to_string(field),
                                                  &banks_, field, enabled_));
    }
    BuildInnerQueues();
    BuildChildren();
}
void TableBench::DriveStimuli() {} // 刺激由 caller 的 Work 产生；测试台不虚构发送计数
std::array<int, 4> TableBench::Values() const
{
    return {{banks_[0]->Query(0), banks_[0]->Query(1),
             banks_[1]->Query(0), banks_[1]->Query(1)}};
}
void TableBench::CheckOutputs()
{
    if (!enabled_) return;
    const auto cycle = GetSim()->Cycles();
    // children Work 已完成，但还没 Xfer，查询只能看到前 cycle-1 拍的提交。
    const unsigned completed = static_cast<unsigned>(cycle - 1);
    GFSIM_ASSERT(completed <= 4);
    const auto values = Values();
    for (std::size_t i = 0; i < values.size(); ++i) {
        const int expected = i < 2 ? 10 + (completed + 1) / 2 : 20 + completed / 2;
        GFSIM_ASSERT(values[i] == expected) << "current must be stable throughout Work";
        if (cycle == 5) RecordOutputChecked("verified field " + std::to_string(i));
    }
}
bool TableBench::Done() const { return OutputsChecked() == 4; }
void TableBench::ResetBench() {} // Reset 不重建 table，owner Reset 恢复所有元素初值
}
