#include "TableCaller.h"

namespace tutorial {
TableCaller::TableCaller(std::string name, const BankTable* banks,
                         std::size_t field, bool enabled)
    : SimModule(std::move(name)), banks_(banks), field_(field), enabled_(enabled)
{
    GFSIM_ASSERT(banks_ != nullptr && field_ < 2);
    // IR 给出候选集合。动态索引不妨碍在 Build 前登记全部 method 关系。
    for (StateBank* bank : *banks_) BindModule(bank);
}
void TableCaller::Build()
{
    SetObjectCapacity(0); // module 引用和指针数组都不是 owned object
    BuildInnerQueues();
    BuildChildren();
}
void TableCaller::UpdateSelectedBank()
{
    if (!enabled_ || GetSim()->Cycles() > 4) return;
    const std::size_t index = static_cast<std::size_t>((GetSim()->Cycles() - 1) % banks_->size());
    StateBank* target = (*banks_)[index];
    const int before = target->Query(field_);
    target->Propose(field_, Increment(before));
    GFSIM_ASSERT(target->Query(field_) == before) << "method write stays pending";
    ++updates_;
    GetSim()->MarkProgress();
    Log().Debug(Name(), "propose") << "bank=" << index << " field=" << field_
        << " current=" << before << " pending=" << Increment(before);
}
void TableCaller::Work() { UpdateSelectedBank(); WorkChildren(); }
void TableCaller::Xfer()
{
    // 调用方不提交目标的 state，也不在 Xfer 查询其他模块。
    AdvanceInnerQueues();
    XferChildren();
}
void TableCaller::Reset()
{
    updates_ = 0;
    ResetInnerQueues();
    ResetChildren();
}
void TableCaller::ReportStat()
{
    Report().ReportVal(Name() + " proposals (writes since reset)", updates_);
    ReportChildren();
}
}
