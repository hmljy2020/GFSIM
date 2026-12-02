// Lifecycle adapted from templates/SimModule.cpp.in.
#include "Calendar.h"
#include "Topology.h"

namespace handwritten_model {
Calendar::Calendar(const std::string& name, const std::array<Queue*, 24>& queues,
                   const std::array<const Router*, 9>& routers)
    : SimModule(name), routers_(routers), time_(name + ".time", 0),
      cycle_(name + ".cycle", 0), injected_(name + ".injected", 0),
      sent_(name + ".sent", 0), readable_(name + ".readable", 0),
      delivered_(name + ".delivered", 0), faults_(name + ".faults", 0),
      states_{{&time_, &cycle_, &injected_, &sent_, &readable_, &delivered_, &faults_}}
{
    for (unsigned i = 0; i < 24; ++i) {
        inputs_[i] = BindInput(queues[i]);
        outputs_[i] = BindOutput(queues[i]);
    }
    for (auto& router : routers_) router = BindModule(router);
}

void Calendar::Build()
{
    SetObjectCapacity(0);
    for (auto state : states_) state->Build();
    BuildInnerQueues();
    BuildChildren();
}
void Calendar::Work() { ++workCycles_; }
void Calendar::Xfer() { for (auto state : states_) state->Xfer(); }
void Calendar::Reset()
{
    workCycles_ = progressEvents_ = 0;
    for (auto state : states_) state->Reset();
    ResetInnerQueues();
    ResetChildren();
}
void Calendar::ReportStat()
{
    Report().ReportTitle(Name() + " stats since Reset");
    Report().ReportVal("Work calls (cycles since Reset)", workCycles_);
    Report().ReportVal("Productive cycles (events since Reset)", progressEvents_);
    for (auto state : states_) state->ReportStat();
    ReportChildren();
}

Calendar::Plan Calendar::Evaluate(unsigned node, std::uint32_t offers,
                                const std::array<std::uint32_t, 9>& headers) const
{
    const int input = ingress[node];
    const bool available = input < 0 ? (offers & (1u << node)) != 0 : !inputs_[input]->Empty();
    const std::uint32_t header = input < 0 ? headers[node] :
        (available ? inputs_[input]->Peek() : 0);
    std::uint32_t targets = 0;
    bool room = true;
    for (unsigned e = edgeBegin[node]; e < edgeBegin[node + 1]; ++e) {
        if (input >= 0 && edges[e].to == edges[input].from) continue;
        if (!(header & (2u << (2 * edges[e].to)))) continue;
        targets |= 1u << e;
        if (outputs_[e]->Full()) room = false;
    }
    return {node, input, header & ((1u << 21) - 1), targets,
            routers_[node]->Accept(header, available, node, room)};
}

void Calendar::Commit(const Plan& plan, std::uint32_t& injected,
                      std::uint32_t& sent, std::uint32_t& delivered)
{
    for (std::uint32_t targets = plan.targets; targets; targets &= targets - 1) {
        const unsigned e = __builtin_ctz(targets);
        outputs_[e]->Write(plan.header);
    }
    if (plan.input >= 0) inputs_[plan.input]->Pop();
    else injected |= 1u << plan.node;
    sent |= plan.targets;
    if (plan.header & (1u << (2 * plan.node))) delivered |= 1u << plan.node;
}

std::uint32_t Calendar::Tick(std::uint32_t offers, std::uint32_t h0, std::uint32_t h1,
                             std::uint32_t h2, std::uint32_t h3, std::uint32_t h4,
                             std::uint32_t h5, std::uint32_t h6, std::uint32_t h7,
                             std::uint32_t h8)
{
    const unsigned tick = time_.Read();
    const std::array<std::uint32_t, 9> headers{{h0,h1,h2,h3,h4,h5,h6,h7,h8}};
    const std::uint32_t due = tick < 17 ? reservations[tick] : 0;
    std::array<Plan, 9> plans;
    unsigned count = 0;
    std::uint32_t faults = 0, readable = 0, injected = 0, sent = 0, delivered = 0;
    // First inspect every reservation. No writes or pops until global admission.
    for (std::uint32_t nodes = due; nodes; nodes &= nodes - 1) {
        const unsigned n = __builtin_ctz(nodes);
        plans[count] = Evaluate(n, offers, headers);
        if (!plans[count].accepted) faults |= 1u << n;
        ++count;
    }
    for (unsigned e = 0; e < 24; ++e)
        if (!inputs_[e]->Empty()) readable |= 1u << e;
    if (faults_.Read()) faults = faults_.Read();
    if (!faults) {
        for (unsigned i = 0; i < count; ++i) Commit(plans[i], injected, sent, delivered);
        if (count) {
            ++progressEvents_;
            GetSim()->MarkProgress();
            if (Log().Level() == gfsim::LogLevel::Debug)
                Log().Debug(Name(), "calendar") << "progress event tick=" << tick;
        }
        if (tick < 255) time_.Write(tick + 1);
    }
    cycle_.Write(tick);
    faults_.Write(faults);
    readable_.Write(readable);
    injected_.Write(injected);
    sent_.Write(sent);
    delivered_.Write(delivered);
    return faults;
}
} // namespace handwritten_model
