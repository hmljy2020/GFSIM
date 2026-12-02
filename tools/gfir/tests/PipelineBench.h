#pragma once
// Testbench lifecycle follows templates/SimModule.h.in and SimTestbench.
#include "SimTestbench.h"
#include "Pipeline.h"
#include "Source.h"
#include "Sink.h"
#include "Worker.h"
#include "Bank.h"
class PipelineBench final : public gfsim::SimTestbench {
public:
    explicit PipelineBench(gfsim::SimSystem* system);
    void Build() override;
    std::shared_ptr<gfir_model::Pipeline> pipeline;
protected:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;
private:
    gfir_model::Source* source_ = nullptr;
    gfir_model::Sink* sink_ = nullptr;
    gfir_model::Worker* worker_ = nullptr;
    gfir_model::Bank* bank_ = nullptr;
    std::uint32_t sent_ = 0;
    std::uint32_t checked_ = 0;
};
