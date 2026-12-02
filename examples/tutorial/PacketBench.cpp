#include "PacketBench.h"

namespace tutorial {
PacketBench::PacketBench(gfsim::SimSystem* sim, bool enabled)
    : SimTestbench("packet_bench", sim), enabled_(enabled) {}
void PacketBench::Build()
{
    SetObjectCapacity(3);
    requests_ = BindOutput(AddInnerQueue(std::make_shared<gfsim::SimQueue<Message>>("requests")));
    results_ = BindInput(AddInnerQueue(std::make_shared<gfsim::SimQueue<Message>>("results")));
    requests_->InitMaxSize(2);
    requests_->Setlatency(2); // 保留一拍 staged 内容，让 trace 展示“已写入但尚不可见”
    results_->InitMaxSize(1); // 故意很小，配合延后接收形成阻塞
    for (auto* queue : {requests_, results_}) {
        queue->SetTraceFormatter([](const Message& p) {
            return "id=" + std::to_string(p.id) + " value=" + std::to_string(p.value);
        });
    }
    auto child = std::make_shared<Forwarder>(requests_, results_);
    forwarder_ = child.get();
    AddSubmodule(child);
    BuildInnerQueues();
    BuildChildren();
}
void PacketBench::DriveStimuli()
{
    if (!enabled_ || sent_.size() == 3 || requests_->Full()) return;
    const unsigned id = static_cast<unsigned>(sent_.size());
    auto packet = std::make_shared<Message>(id, static_cast<int>(id) + 10);
    requests_->Write(packet); // 每条消息只在这里分配一次
    sent_.push_back(packet);
    RecordStimulus("created message " + std::to_string(id));
}
void PacketBench::CheckOutputs()
{
    // 前四拍不取输出：让读者从日志中看到 blocked，输入保持不动。
    if (GetSim()->Cycles() < 5 || results_->Empty()) return;
    const auto packet = results_->Front();
    GFSIM_ASSERT(OutputsChecked() < sent_.size());
    GFSIM_ASSERT(packet == sent_[OutputsChecked()]) << "end-to-end pointer identity";
    GFSIM_ASSERT(packet->id == OutputsChecked() && packet->value == static_cast<int>(packet->id) + 10);
    results_->Pop();
    RecordOutputChecked("verified original message " + std::to_string(packet->id));
}
bool PacketBench::Done() const { return OutputsChecked() == 3; }
void PacketBench::ResetBench() { sent_.clear(); }
}
