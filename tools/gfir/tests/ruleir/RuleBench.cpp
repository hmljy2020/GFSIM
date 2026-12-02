#include "RuleBench.h"

RuleBench::RuleBench(gfsim::SimSystem* system) : SimTestbench("rulebench", system) {}
void RuleBench::Build()
{
    SetObjectCapacity(1);
    model_ = std::make_shared<gfir_model::RulePipeline>("pipeline");
    AddSubmodule(model_);
    model_->gfir_prepare();
    source_ = BindModule(model_->gfir_get_source());
    sink_ = BindModule(model_->gfir_get_sink());
    worker_ = BindModule(model_->gfir_get_worker());
    bank_ = BindModule(model_->gfir_get_bank());
    relay_ = BindModule(model_->gfir_get_relay());
    BuildInnerQueues();
    BuildChildren();
}
void RuleBench::DriveStimuli()
{
    while (sent_ < source_->Sent()) { ++sent_; RecordStimulus("source admission"); }
    GFSIM_ASSERT(!relay_->Forward_guard(0)); // deepest explicit data guard
    GFSIM_ASSERT(!relay_->Forward_guard(100)); // selected disabled branch
    auto input = model_->gfir_get_requests();
    auto output = model_->gfir_get_responses();
    GFSIM_ASSERT(relay_->Forward_guard(1) == !output->Full());
    if (!input->Empty() && output->Full()) {
        ++blockedCycles_;
        GFSIM_ASSERT((input->Peek() == 2 && bank_->Get_body() == 1) ||
                     (input->Peek() == 3 && bank_->Get_body() == 3));
        GFSIM_ASSERT(!worker_->Advance_guard());
    }
    GFSIM_ASSERT(worker_->OldVisible());
    GFSIM_ASSERT(worker_->Returned() == bank_->Get_body());
}
void RuleBench::CheckOutputs()
{
    const unsigned expected[] = {1, 3, 6};
    while (checked_ < sink_->Count()) {
        GFSIM_ASSERT(checked_ < 3);
        ExpectEqual(sink_->Value(checked_), expected[checked_], "accumulated output");
        ++checked_;
    }
    if (Done()) GFSIM_ASSERT(bank_->Get_body() == 6 && blockedCycles_ >= 2);
}
bool RuleBench::Done() const { return checked_ == 3; }
void RuleBench::ResetBench() { sent_ = checked_ = blockedCycles_ = 0; }
