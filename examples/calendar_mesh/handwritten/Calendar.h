#pragma once
// Lifecycle adapted from templates/SimModule.h.in.
#include "Router.h"
#include "SimState.h"
#include <array>

namespace handwritten_model {
class Calendar final : public gfsim::SimModule {
public:
    using Queue = gfsim::SimQueue<std::uint32_t>;
    Calendar(const std::string& name, const std::array<Queue*, 24>& queues,
             const std::array<const Router*, 9>& routers);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;
    std::uint32_t Tick(std::uint32_t offers, std::uint32_t h0, std::uint32_t h1,
                       std::uint32_t h2, std::uint32_t h3, std::uint32_t h4,
                       std::uint32_t h5, std::uint32_t h6, std::uint32_t h7,
                       std::uint32_t h8);
    std::uint32_t Time() const { return time_.Read(); }
    std::uint32_t Cycle() const { return cycle_.Read(); }
    std::uint32_t Injected() const { return injected_.Read(); }
    std::uint32_t Sent() const { return sent_.Read(); }
    std::uint32_t Readable() const { return readable_.Read(); }
    std::uint32_t Delivered() const { return delivered_.Read(); }
    std::uint32_t Faults() const { return faults_.Read(); }

private:
    INPUT Queue* inputs_[24]{};
    OUTPUT Queue* outputs_[24]{};
    std::array<const Router*, 9> routers_;
    gfsim::SimState<std::uint32_t> time_, cycle_, injected_, sent_, readable_, delivered_, faults_;
    std::array<gfsim::SimState<std::uint32_t>*, 7> states_;
    std::uint64_t workCycles_ = 0, progressEvents_ = 0;

    struct Plan {
        unsigned node;
        int input;
        std::uint32_t header, targets;
        bool accepted;
    };
    Plan Evaluate(unsigned node, std::uint32_t offers,
                  const std::array<std::uint32_t, 9>& headers) const;
    void Commit(const Plan& plan, std::uint32_t& injected,
                std::uint32_t& sent, std::uint32_t& delivered);
};
} // namespace handwritten_model
