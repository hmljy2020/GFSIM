#pragma once
// Lifecycle/ownership adapted from templates/SimModule.h.in via SimTestbench.
#include "SimTestbench.h"
#include "RulePipeline.h"
#include "Source.h"
#include "Sink.h"
#include "Worker.h"
#include "Bank.h"
#include "Relay.h"

class RuleBench final : public gfsim::SimTestbench {
public:
    explicit RuleBench(gfsim::SimSystem* system);
    void Build() override;
    std::shared_ptr<gfir_model::RulePipeline> Model() const { return model_; }
    unsigned BlockedCycles() const { return blockedCycles_; }
protected:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;
private:
    std::shared_ptr<gfir_model::RulePipeline> model_;
    gfir_model::Source* source_ = nullptr;
    gfir_model::Sink* sink_ = nullptr;
    gfir_model::Worker* worker_ = nullptr;
    gfir_model::Bank* bank_ = nullptr;
    gfir_model::Relay* relay_ = nullptr;
    unsigned sent_ = 0, checked_ = 0, blockedCycles_ = 0;
};
