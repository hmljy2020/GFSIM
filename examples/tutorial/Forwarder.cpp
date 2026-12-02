#include "Forwarder.h"

namespace tutorial {
Forwarder::Forwarder(gfsim::SimQueue<Message>* input, gfsim::SimQueue<Message>* output)
    : SimModule("forwarder"), input_(BindInput(input)), output_(BindOutput(output)) {}
void Forwarder::Build()
{
    SetObjectCapacity(0);
    BuildInnerQueues();
    BuildChildren();
}
void Forwarder::Forward()
{
    if (blockedPacket_) {
        GFSIM_ASSERT(!input_->Empty() && input_->Front() == blockedPacket_)
            << "blocked input must retain the original shared handle";
        GFSIM_ASSERT(input_->Peek().value == static_cast<int>(blockedPacket_->id) + 10);
    }
    if (input_->Empty()) return;
    if (output_->Full()) {
        blockedPacket_ = input_->Front(); // 只观察，不 Read/Pop
        ++blockedCycles_;
        Log().Debug(Name(), "blocked") << "id=" << blockedPacket_->id;
        return; // 阻塞不算 MarkProgress
    }
    const auto packet = input_->Front(); // 复制共享句柄，不复制 Message
    const auto visibleSize = input_->Size();
    output_->Write(packet);
    input_->Pop();
    GFSIM_ASSERT(input_->Front() == packet && input_->Size() == visibleSize);
    blockedPacket_.reset();
    ++forwarded_;
    GetSim()->MarkProgress();
    Log().Debug(Name(), "forward") << "id=" << packet->id << " value=" << packet->value;
    if (auto* trace = Trace()) {
        trace->AddDuration(Path(), "forward", GetSim()->Cycles() - 1, GetSim()->Cycles());
    }
}
void Forwarder::Work() { Forward(); WorkChildren(); }
void Forwarder::Xfer() { AdvanceInnerQueues(); XferChildren(); }
void Forwarder::Reset()
{
    blockedCycles_ = forwarded_ = 0;
    blockedPacket_.reset();
    ResetInnerQueues();
    ResetChildren();
}
void Forwarder::ReportStat()
{
    Report().ReportVal("Forwarded messages (since reset)", forwarded_);
    Report().ReportVal("Output-blocked cycles (since reset)", blockedCycles_);
    ReportChildren();
}
}
