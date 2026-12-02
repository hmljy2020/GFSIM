// Lifecycle adapted from templates/SimModule.cpp.in; leaf traversal is empty.
#include "Router.h"

namespace handwritten_model {
Router::Router(const std::string& name) : SimModule(name) {}
void Router::Build() { SetObjectCapacity(0); BuildInnerQueues(); BuildChildren(); }
void Router::Work() { ++workCycles_; }
void Router::Xfer() {}
void Router::Reset() { workCycles_ = 0; ResetInnerQueues(); ResetChildren(); }
void Router::ReportStat()
{
    Report().ReportTitle(Name() + " stats since Reset");
    Report().ReportVal("Work calls (cycles since Reset)", workCycles_);
    ReportChildren();
}
} // namespace handwritten_model
