#pragma once
// Lifecycle adapted from templates/SimModule.h.in.
#include "Calendar.h"

namespace handwritten_model {
class CalendarMesh final : public gfsim::SimModule {
public:
    explicit CalendarMesh(const std::string& name);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;
    // Construction only, so the testbench can bind Calendar before child Build.
    void Prepare();
    Calendar* GetCalendar() const { return calendar_; }
private:
    Calendar* calendar_ = nullptr;
    std::uint64_t workCycles_ = 0;
};
} // namespace handwritten_model
