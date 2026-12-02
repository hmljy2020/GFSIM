#include "RuleMeshBench.h"
#include <cstdlib>

RuleMeshBench::RuleMeshBench(gfsim::SimSystem* sim) : SimTestbench("mesh", sim) {}
void RuleMeshBench::Build()
{
    SetObjectCapacity(1);
    mesh_ = std::make_shared<gfir_model::RuleMesh>("network");
    AddSubmodule(mesh_);
    mesh_->gfir_prepare();
    traffic_ = BindModule(mesh_->gfir_get_traffic());
    BuildInnerQueues();
    BuildChildren();
}
void RuleMeshBench::Inject(unsigned src)
{
    const unsigned seq = sent_[src];
    if (seq == 39 || traffic_->Full(src)) return;
    const unsigned id = src * 39 + seq;
    const unsigned dest = (src + seq + 1) % 40;
    const std::uint64_t packet = id | (std::uint64_t(src) << 11) | (std::uint64_t(dest) << 17);
    traffic_->Inject(src, packet);
    timings_[id].injected = GetSim()->Cycles();
    ++sent_[src];
    RecordStimulus("packet " + std::to_string(id));
}
void RuleMeshBench::Check(unsigned dest)
{
    if (traffic_->Empty(dest)) return;
    const auto packet = traffic_->Peek(dest);
    const unsigned id = packet & 2047;
    const unsigned src = (packet >> 11) & 63;
    const unsigned destination = (packet >> 17) & 63;
    const unsigned hops = (packet >> 23) & 15;
    GFSIM_ASSERT(id < 1560 && src == id / 39);
    const unsigned expectedDest = (src + id % 39 + 1) % 40;
    GFSIM_ASSERT(destination == expectedDest && dest == expectedDest);
    auto& timing = timings_[id];
    GFSIM_ASSERT(timing.injected && !timing.delivered);
    GFSIM_ASSERT(hops == unsigned(std::abs(int(src % 8) - int(dest % 8)) +
                                std::abs(int(src / 8) - int(dest / 8))));
    timing.delivered = GetSim()->Cycles();
    totalHops_ += hops;
    totalLatency_ += timing.delivered - timing.injected;
    traffic_->Pop(dest);
    RecordOutputChecked("packet " + std::to_string(id));
}
void RuleMeshBench::DriveStimuli() { for (unsigned n = 0; n < 40; ++n) Inject(n); }
void RuleMeshBench::CheckOutputs() { for (unsigned n = 0; n < 40; ++n) Check(n); }
bool RuleMeshBench::Done() const { return OutputsChecked() == 1560; }
void RuleMeshBench::ResetBench()
{
    sent_.fill(0); timings_.fill(mesh_example::PacketTiming{});
    totalHops_ = totalLatency_ = 0;
}
void RuleMeshBench::ReportBench()
{
    Report().ReportVal("Simulation cycles", GetSim()->Cycles());
    Report().ReportVal("Delivered inter-node hops", totalHops_);
    Report().ReportAvg("Mean latency (cycles/delivered packet)", totalLatency_, OutputsChecked());
}
