#include "Accumulator.h"

namespace tutorial {
Accumulator::Accumulator(gfsim::SimQueue<int>* input, gfsim::SimQueue<int>* output)
    : SimModule("accumulator"), input_(BindInput(input)),
      output_(BindOutput(output)), total_("accumulator.total", 0) {}

void Accumulator::Build()
{
    SetObjectCapacity(0); // 边界端口和 state 都不计入 owned object 数量
    total_.Build();
    BuildInnerQueues();
    BuildChildren();
}

void Accumulator::Accumulate()
{
    // 先检查整个事务。阻塞时不修改 state，也不消费输入。
    if (input_->Empty()) return;
    if (output_->Full()) {
        Log().Debug(Name(), "blocked") << "output full";
        return;
    }
    const int before = total_.Read();
    const int result = Add(before, input_->Peek());
    output_->Write(result); // int 直接按值传递
    input_->Pop();          // 仅提出消费请求，实际删除在 queue Xfer
    total_.Write(result);   // 仅写 pending，实际提交在本模块 Xfer
    GFSIM_ASSERT(total_.Read() == before) << "same-cycle state read";
    GetSim()->MarkProgress();
    Log().Debug(Name(), "accumulate") << "current=" << before << " pending=" << result;
}

void Accumulator::Work()
{
    Accumulate();
    WorkChildren(); // 局部函数的 return 不会跳过 children
}
void Accumulator::Xfer()
{
    total_.Xfer();
    AdvanceInnerQueues(); // 无内部 queue 时是空操作
    XferChildren();       // 不在 Xfer 查询输入输出就绪情况
}
void Accumulator::Reset()
{
    total_.Reset();
    ResetInnerQueues();
    ResetChildren();
}
void Accumulator::ReportStat()
{
    Report().ReportVal("Accumulated sum (value units since reset)", total_.Read());
    total_.ReportStat();
    ReportChildren();
}
}
