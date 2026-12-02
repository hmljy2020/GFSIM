#pragma once
// Lifecycle adapted from templates/SimModule.h.in using SimTestbench.
#include "SimTestbench.h"
#include "CalendarMesh.h"
#include "Calendar.h"
#include <array>
#include <vector>

#ifdef CALENDAR_HANDWRITTEN
namespace calendar_model = handwritten_model;
#else
namespace calendar_model = gfir_model;
#endif

struct CalendarInput {
    std::uint32_t offers = 0;
    std::array<std::uint32_t, 9> headers{};
};

struct CalendarSample {
    std::uint32_t cycle, injected, sent, readable, delivered, faults;
};

class CalendarBench final : public gfsim::SimTestbench {
public:
    CalendarBench(gfsim::SimSystem* sim, const std::vector<CalendarInput>& inputs);
    void Build() override;
    CalendarSample Sample() const;
    calendar_model::CalendarMesh* Mesh() const { return mesh_.get(); }
    calendar_model::Calendar* Controller() const { return calendar_; }
protected:
    void DriveStimuli() override;
    void CheckOutputs() override;
    bool Done() const override;
    void ResetBench() override;
private:
    const std::vector<CalendarInput>& inputs_;
    std::shared_ptr<calendar_model::CalendarMesh> mesh_;
    calendar_model::Calendar* calendar_ = nullptr;
    unsigned cursor_ = 0;
    std::uint32_t fault_ = 0;
};
