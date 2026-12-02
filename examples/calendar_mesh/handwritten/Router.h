#pragma once
// Lifecycle adapted from templates/SimModule.h.in.
#include "SimModule.h"

namespace handwritten_model {
class Router final : public gfsim::SimModule {
public:
    explicit Router(const std::string& name);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;

    PURE bool Accept(std::uint32_t header, bool available, unsigned node,
                     bool room) const
    {
        return available && (header & (7u << 18)) == (1u << 18) &&
               (header & (2u << (2 * node))) && room;
    }
private:
    std::uint64_t workCycles_ = 0;
};
} // namespace handwritten_model
