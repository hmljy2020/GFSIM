#pragma once
#include "GFIR.h"

namespace ruleir {
class RuleIRDialect : public mlir::Dialect {
public:
  explicit RuleIRDialect(mlir::MLIRContext *ctx);
  static llvm::StringRef getDialectNamespace() { return "ruleir"; }
};
mlir::ParseResult parse(mlir::OpAsmParser &, mlir::OperationState &);
void print(mlir::Operation *, mlir::OpAsmPrinter &);
#define RULEIR_OP(CLASS, NAME, ...) \
class CLASS : public mlir::Op<CLASS, __VA_ARGS__> { \
public: \
  using Op::Op; \
  static llvm::StringRef getOperationName() { return NAME; } \
  static llvm::ArrayRef<llvm::StringRef> getAttributeNames() { return {}; } \
  static mlir::ParseResult parse(mlir::OpAsmParser &p, mlir::OperationState &s) { \
    return ruleir::parse(p, s); \
  } \
  void print(mlir::OpAsmPrinter &p) { ruleir::print(getOperation(), p); } \
};
RULEIR_OP(MethodOp, "ruleir.method", mlir::OpTrait::ZeroOperands,
          mlir::OpTrait::ZeroResults, mlir::OpTrait::OneRegion, mlir::OpTrait::SingleBlock)
RULEIR_OP(RuleOp, "ruleir.rule", mlir::OpTrait::ZeroOperands,
          mlir::OpTrait::ZeroResults, mlir::OpTrait::OneRegion, mlir::OpTrait::SingleBlock)
RULEIR_OP(GuardOp, "ruleir.guard", mlir::OpTrait::ZeroOperands,
          mlir::OpTrait::ZeroResults, mlir::OpTrait::OneRegion, mlir::OpTrait::SingleBlock)
#undef RULEIR_OP
mlir::LogicalResult lowerToGFIR(mlir::ModuleOp ir);
} // namespace ruleir
