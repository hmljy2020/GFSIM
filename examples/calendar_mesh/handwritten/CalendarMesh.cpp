// Lifecycle adapted from templates/SimModule.cpp.in.
#include "CalendarMesh.h"
#include "Topology.h"

#ifndef CALENDAR_QUEUE_DEPTH
#define CALENDAR_QUEUE_DEPTH 4
#endif

namespace handwritten_model {
CalendarMesh::CalendarMesh(const std::string& name) : SimModule(name) {}
void CalendarMesh::Prepare()
{
    if (calendar_) return;
    SetObjectCapacity(34);
    std::array<Calendar::Queue*, 24> queues;
    for (unsigned e = 0; e < 24; ++e) {
        const auto edge = edges[e];
        const std::string name = "link_" + std::to_string(edge.from) + "_" + std::to_string(edge.to);
        queues[e] = AddInnerQueue(std::make_shared<Calendar::Queue>(name));
        queues[e]->InitMaxSize(CALENDAR_QUEUE_DEPTH);
        queues[e]->Setlatency(edge.from == 1 && edge.to == 4 ? 3 : 2);
    }
    std::array<const Router*, 9> routers;
    for (unsigned n = 0; n < 9; ++n) {
        auto router = std::make_shared<Router>("routers[" + std::to_string(n) + "]");
        routers[n] = router.get();
        AddSubmodule(router);
    }
    auto calendar = std::make_shared<Calendar>("calendar", queues, routers);
    calendar_ = calendar.get();
    AddSubmodule(calendar);
}
void CalendarMesh::Build() { Prepare(); BuildInnerQueues(); BuildChildren(); }
void CalendarMesh::Work() { ++workCycles_; WorkChildren(); }
void CalendarMesh::Xfer() { AdvanceInnerQueues(); XferChildren(); }
void CalendarMesh::Reset()
{
    workCycles_ = 0;
    ResetInnerQueues();
    ResetChildren();
}
void CalendarMesh::ReportStat()
{
    Report().ReportTitle(Name() + " stats since Reset");
    Report().ReportVal("Work calls (cycles since Reset)", workCycles_);
    ReportChildren();
}
} // namespace handwritten_model
