#include "StateBank.h"

namespace tutorial {
StateBank::StateBank(std::string name, int initial)
    : SimModule(name), fields_{{
        {name + ".field[0]", initial},
        {name + ".field[1]", initial}
    }} {}
void StateBank::Build()
{
    SetObjectCapacity(0); // state 数组和数组本身都不计入对象容量
    for (auto& field : fields_) field.Build();
    BuildInnerQueues();
    BuildChildren();
}
int StateBank::Query(std::size_t field) const
{
    GFSIM_ASSERT(field < fields_.size());
    return fields_[field].Read();
}
void StateBank::Propose(std::size_t field, int value)
{
    GFSIM_ASSERT(field < fields_.size());
    fields_[field].Write(value); // 不在此处改 current，也不立即 Xfer
}
void StateBank::Work()
{
    // 目标的 Work 不会自动调用 Query/Propose。
    WorkChildren();
}
void StateBank::Xfer()
{
    for (auto& field : fields_) field.Xfer(); // 只有 owner 提交，每拍每元素一次
    AdvanceInnerQueues();
    XferChildren();
}
void StateBank::Reset()
{
    for (auto& field : fields_) field.Reset();
    ResetInnerQueues();
    ResetChildren();
}
void StateBank::ReportStat()
{
    for (auto& field : fields_) {
        Report().ReportVal(field.Name() + " (committed value units)", field.Read());
        field.ReportStat();
    }
    ReportChildren();
}
}
