#pragma once
#include <vector>
#include "Forwarder.h"
#include "SimTestbench.h"

namespace tutorial {
class PacketBench final : public gfsim::SimTestbench {
public:
    explicit PacketBench(gfsim::SimSystem* sim, bool enabled = true);
    void Build() override;
    unsigned BlockedCycles() const { return forwarder_->BlockedCycles(); }

protected:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;

private:
    const bool enabled_;
    OUTPUT gfsim::SimQueue<Message>* requests_ = nullptr;
    INPUT gfsim::SimQueue<Message>* results_ = nullptr;
    Forwarder* forwarder_ = nullptr;
    std::vector<std::shared_ptr<Message>> sent_; // 测试台独占记录，用于核对身份
};
}
