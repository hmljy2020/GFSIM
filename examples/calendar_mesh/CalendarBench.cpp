#include "CalendarBench.h"
// Lifecycle adapted from templates/SimModule.cpp.in using SimTestbench.
CalendarBench::CalendarBench(gfsim::SimSystem* sim, const std::vector<CalendarInput>& inputs)
    : SimTestbench("calendar_bench", sim), inputs_(inputs) {}

void CalendarBench::Build()
{
    SetObjectCapacity(1);
    mesh_ = std::make_shared<calendar_model::CalendarMesh>("mesh");
    AddSubmodule(mesh_);
#ifdef CALENDAR_HANDWRITTEN
    mesh_->Prepare();
    calendar_ = BindModule(mesh_->GetCalendar());
#else
    mesh_->gfir_prepare();
    calendar_ = BindModule(mesh_->gfir_get_calendar());
#endif
    BuildInnerQueues();
    BuildChildren();
}

void CalendarBench::DriveStimuli()
{
    GFSIM_ASSERT(cursor_ < inputs_.size());
    const auto& row = inputs_[cursor_];
    const auto& h = row.headers;
    fault_ = calendar_->Tick(row.offers, h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], h[8]);
    if (fault_) Log().Error(Name(), "calendar") << "tick=" << cursor_ << " fault_mask=" << fault_;
    ++cursor_;
}

void CalendarBench::CheckOutputs()
{
    // State reads in Work observe the previous committed decision. Check and
    // count its accepted injections; the driver samples all six outputs after Xfer.
    if (cursor_ < 2) return;
    const auto sample = Sample();
    if (!sample.faults) {
        GFSIM_ASSERT(sample.injected == inputs_[cursor_ - 2].offers)
            << "accepted injection mask differs from offers";
        if (sample.injected) RecordOutputChecked("accepted injection mask");
        for (unsigned n = 0; n < 9; ++n) {
            if (sample.injected & (1u << n)) RecordStimulus("accepted local flit");
        }
    }
}

bool CalendarBench::Done() const { return fault_ || cursor_ == inputs_.size(); }
void CalendarBench::ResetBench() { cursor_ = 0; fault_ = 0; }

CalendarSample CalendarBench::Sample() const
{
    return {calendar_->Cycle(), calendar_->Injected(), calendar_->Sent(),
            calendar_->Readable(), calendar_->Delivered(), calendar_->Faults()};
}
