#include "BROBSystem.h"

namespace block_example {

BROBSystem::BROBSystem(gfsim::SimSystem* system, unsigned depth, const BROBScenario& scenario)
    : SimModule("brob_system", system), depth_(depth), scenario_(scenario) {}

void BROBSystem::Build()
{
    SetObjectCapacity(4); // two modules and two physical queues
    auto* complete = AddInnerQueue(std::make_shared<gfsim::SimQueue<BlockCompletion>>("complete"));
    auto* retire = AddInnerQueue(std::make_shared<gfsim::SimQueue<Block>>("retire"));
    complete->InitMaxSize(1);
    retire->InitMaxSize(1);
    complete->SetTraceFormatter([](const BlockCompletion& packet) {
        return "bid=" + std::to_string(packet.rid.value) + ":" + std::to_string(packet.rid.wrap)
            + " valid=" + std::to_string(packet.rid.valid);
    });
    retire->SetTraceFormatter([](const Block& block) { return "block=" + std::to_string(block.id); });
    auto brob = std::make_shared<BROB>(complete, retire, depth_);
    AddSubmodule(brob);
    AddSubmodule(std::make_shared<BROBBench>(brob.get(), complete, retire, scenario_));
    BuildInnerQueues();
    BuildChildren();
}

void BROBSystem::Work() { WorkChildren(); }
void BROBSystem::Xfer() { AdvanceInnerQueues(); XferChildren(); }
void BROBSystem::Reset() { ResetInnerQueues(); ResetChildren(); }
void BROBSystem::ReportStat() { ReportChildren(); }

} // namespace block_example
