#include "PipelineBench.h"
PipelineBench::PipelineBench(gfsim::SimSystem* system)
    : SimTestbench("bench", system), pipeline(std::make_shared<gfir_model::Pipeline>("pipeline")) {}
void PipelineBench::Build()
{
    SetObjectCapacity(1);
    AddSubmodule(pipeline);
    pipeline->gfir_prepare();
    source_ = BindModule(pipeline->gfir_get_source());
    sink_ = BindModule(pipeline->gfir_get_sink());
    worker_ = BindModule(pipeline->gfir_get_worker());
    bank_ = BindModule(pipeline->gfir_get_bank());
    BuildInnerQueues();
    BuildChildren();
}
void PipelineBench::DriveStimuli()
{
    // The generated source drives its own queue. Count only admitted writes.
    while (sent_ < source_->Sent()) { ++sent_; RecordStimulus("source write"); }
}
void PipelineBench::CheckOutputs()
{
    const std::uint32_t expected[] = {1, 3, 6};
    GFSIM_ASSERT(worker_->OldVisible() && sink_->ReadVisible());
    while (checked_ < sink_->Count()) {
        GFSIM_ASSERT(checked_ < 3);
        ExpectEqual(sink_->Value(checked_), expected[checked_], "accumulated value");
        ++checked_;
    }
    if (Done()) GFSIM_ASSERT(bank_->Get() == 6);
}
bool PipelineBench::Done() const { return checked_ == 3; }
void PipelineBench::ResetBench() { sent_ = 0; checked_ = 0; }
