#pragma once
#include "StateBank.h"

namespace tutorial {
class TableCaller final : public gfsim::SimModule {
public:
    TableCaller(std::string name, const BankTable* banks, std::size_t field, bool enabled);
    void Build() override;
    void Work() override;
    void Xfer() override;
    void Reset() override;
    void ReportStat() override;

private:
    const BankTable* const banks_; // 数组地址及元素连接固定；不拥有数组或目标
    const std::size_t field_;      // 本调用方独占每个 bank 的这个 state 字段
    const bool enabled_;
    unsigned updates_ = 0;         // 独占诊断计数
    void UpdateSelectedBank();
    PURE static int Increment(int value) { return value + 1; }
};
}
