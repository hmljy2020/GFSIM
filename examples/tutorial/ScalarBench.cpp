#include "ScalarBench.h"

namespace tutorial {
ScalarBench::ScalarBench(gfsim::SimSystem* sim, bool enabled)
    : SimTestbench("scalar_bench", sim), enabled_(enabled) {}

void ScalarBench::Build()
{
    SetObjectCapacity(3); // 两条物理 queue + 一个直接子模块
    requests_ = BindOutput(AddInnerQueue(std::make_shared<gfsim::SimQueue<int>>("requests")));
    results_ = BindInput(AddInnerQueue(std::make_shared<gfsim::SimQueue<int>>("results")));
    requests_->InitMaxSize(2);
    results_->InitMaxSize(1);
    auto child = std::make_shared<Accumulator>(requests_, results_);
    accumulator_ = child.get();
    AddSubmodule(child); // 持有所有权，局部 shared_ptr 离开 Build 不影响存活
    BuildInnerQueues();
    BuildChildren();
}
void ScalarBench::DriveStimuli()
{
    if (!enabled_ || StimuliSent() == 3 || requests_->Full()) return;
    const int value = static_cast<int>(StimuliSent()) + 1;
    requests_->Write(value);
    RecordStimulus("sent " + std::to_string(value)); // 成功发送后才记数/标记进展
}
void ScalarBench::CheckOutputs()
{
    if (results_->Empty()) return;
    const int expected[] = {1, 3, 6};
    GFSIM_ASSERT(OutputsChecked() < 3);
    const int value = results_->Front();
    GFSIM_ASSERT(value == expected[OutputsChecked()]);
    results_->Pop();
    // Pop 后同拍仍能读取原值，不用 Empty 判断“刚刚消费完成”。
    GFSIM_ASSERT(!results_->Empty() && results_->Front() == value);
    RecordOutputChecked("verified prefix sum " + std::to_string(value));
}
bool ScalarBench::Done() const { return OutputsChecked() == 3; }
void ScalarBench::ResetBench() {} // 基类负责清零发送/检查计数，并 Reset children/queues
}
