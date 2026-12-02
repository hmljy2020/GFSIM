#pragma once
#include "Message.h"
#include "SimModule.h"

namespace tutorial {
class Forwarder final : public gfsim::SimModule {
public:
    Forwarder(gfsim::SimQueue<Message>* input, gfsim::SimQueue<Message>* output);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;
    unsigned BlockedCycles() const { return blockedCycles_; }
    unsigned Forwarded() const { return forwarded_; }

private:
    INPUT gfsim::SimQueue<Message>* input_;
    OUTPUT gfsim::SimQueue<Message>* output_;
    // 这些是独占访问的诊断数据，外部只在 worker 静止后读取。
    unsigned blockedCycles_ = 0;
    unsigned forwarded_ = 0;
    std::shared_ptr<Message> blockedPacket_;
    void Forward();
};
}
