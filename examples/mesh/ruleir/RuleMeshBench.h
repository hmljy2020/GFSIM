#pragma once
// Adapted from templates/SimModule.h.in; SimTestbench provides traversal.
#include <array>
#include "SimTestbench.h"
#include "RuleMesh.h"
#include "Traffic.h"
#include "MeshBench.h"

class RuleMeshBench final : public gfsim::SimTestbench {
public:
    explicit RuleMeshBench(gfsim::SimSystem* sim);
    void Build() override;
    const std::array<mesh_example::PacketTiming, 1560>& Timings() const { return timings_; }
    std::uint64_t TotalHops() const { return totalHops_; }
protected:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;
    void ReportBench() override;
private:
    void Inject(unsigned src);
    void Check(unsigned dest);
    std::shared_ptr<gfir_model::RuleMesh> mesh_;
    gfir_model::Traffic* traffic_ = nullptr;
    std::array<unsigned, 40> sent_{};
    std::array<mesh_example::PacketTiming, 1560> timings_{};
    std::uint64_t totalHops_ = 0, totalLatency_ = 0;
};
