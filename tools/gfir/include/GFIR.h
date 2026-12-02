#pragma once
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Dialect.h"
#include "mlir/IR/OpImplementation.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/IR/TypeSupport.h"

namespace gfir {
namespace detail {
struct ResourceStorage : mlir::TypeStorage {
  using KeyTy = std::tuple<mlir::Type, mlir::StringAttr, mlir::StringAttr, unsigned>;
  ResourceStorage(KeyTy key) : key(key) {}
  bool operator==(const KeyTy &other) const { return key == other; }
  static ResourceStorage *construct(mlir::TypeStorageAllocator &a, const KeyTy &k) {
    return new (a.allocate<ResourceStorage>()) ResourceStorage(k);
  }
  KeyTy key;
};
struct ArrayStorage : mlir::TypeStorage {
  using KeyTy = std::pair<int64_t, mlir::Type>;
  ArrayStorage(KeyTy key) : key(key) {}
  bool operator==(const KeyTy &other) const { return key == other; }
  static ArrayStorage *construct(mlir::TypeStorageAllocator &a, const KeyTy &k) {
    return new (a.allocate<ArrayStorage>()) ArrayStorage(k);
  }
  KeyTy key;
};
}
class ResourceType : public mlir::Type::TypeBase<ResourceType, mlir::Type, detail::ResourceStorage> {
public:
  using Base::Base;
  static constexpr llvm::StringLiteral name = "gfir.resource";
  static ResourceType queue(mlir::Type payload, llvm::StringRef direction);
  static ResourceType module(mlir::MLIRContext *ctx, llvm::StringRef target, bool ro = false);
  mlir::Type payload() const { return std::get<0>(getImpl()->key); }
  llvm::StringRef kind() const { return std::get<1>(getImpl()->key).getValue(); }
  llvm::StringRef target() const { return std::get<2>(getImpl()->key).getValue(); }
  bool readOnly() const { return std::get<3>(getImpl()->key); }
};
class ArrayType : public mlir::Type::TypeBase<ArrayType, mlir::Type, detail::ArrayStorage> {
public:
  using Base::Base;
  static constexpr llvm::StringLiteral name = "gfir.array";
  static ArrayType get(int64_t n, mlir::Type t) { return Base::get(t.getContext(), n, t); }
  int64_t size() const { return getImpl()->key.first; }
  mlir::Type element() const { return getImpl()->key.second; }
};
class GFIRDialect : public mlir::Dialect {
public:
  explicit GFIRDialect(mlir::MLIRContext *ctx);
  static llvm::StringRef getDialectNamespace() { return "gfir"; }
  mlir::Type parseType(mlir::DialectAsmParser &p) const override;
  void printType(mlir::Type t, mlir::DialectAsmPrinter &p) const override;
};
mlir::ParseResult parseOperation(mlir::OpAsmParser &, mlir::OperationState &);
void printOperation(mlir::Operation *, mlir::OpAsmPrinter &);
// Keep the first version small: handwritten operations, MLIR SSA/region parsing,
// and one translation verifier. No scheduler or transformation passes.
#define GFIR_OP(CLASS, NAME, ...) \
class CLASS : public mlir::Op<CLASS, __VA_ARGS__> { \
public: \
  using Op::Op; \
  static llvm::StringRef getOperationName() { return NAME; } \
  static llvm::ArrayRef<llvm::StringRef> getAttributeNames() { return {}; } \
  static mlir::ParseResult parse(mlir::OpAsmParser &p, mlir::OperationState &s) { \
    return parseOperation(p, s); \
  } \
  void print(mlir::OpAsmPrinter &p) { printOperation(getOperation(), p); } \
  void getAsmBlockArgumentNames(mlir::Region &region, mlir::OpAsmSetValueNameFn setName) { \
    auto names = getOperation()->getAttrOfType<mlir::ArrayAttr>("arg_names"); \
    if (names && !region.empty() && names.size() == region.front().getNumArguments()) \
      for (auto arg : region.front().getArguments()) \
        if (auto name = mlir::dyn_cast<mlir::StringAttr>(names[arg.getArgNumber()])) \
          setName(arg, name.getValue()); \
  } \
};
GFIR_OP(ModuleOp, "gfir.module", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults,
        mlir::OpTrait::OneRegion, mlir::OpTrait::SingleBlock, mlir::OpTrait::NoTerminator,
        mlir::OpTrait::IsIsolatedFromAbove, mlir::OpTrait::SymbolTable, mlir::OpAsmOpInterface::Trait)
GFIR_OP(ParamOp, "gfir.param", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults, mlir::OpTrait::ZeroRegions)
GFIR_OP(StateOp, "gfir.state", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults, mlir::OpTrait::ZeroRegions)
GFIR_OP(QueueOp, "gfir.queue", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults, mlir::OpTrait::ZeroRegions)
GFIR_OP(InstanceOp, "gfir.instance", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults, mlir::OpTrait::ZeroRegions)
GFIR_OP(WorkOp, "gfir.work", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults,
        mlir::OpTrait::OneRegion, mlir::OpTrait::SingleBlock, mlir::OpTrait::NoTerminator)
GFIR_OP(MethodOp, "gfir.method", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults,
        mlir::OpTrait::OneRegion, mlir::OpTrait::SingleBlock, mlir::OpAsmOpInterface::Trait)
GFIR_OP(CallOp, "gfir.call", mlir::OpTrait::VariadicOperands, mlir::OpTrait::VariadicResults, mlir::OpTrait::ZeroRegions)
GFIR_OP(ReturnOp, "gfir.return", mlir::OpTrait::VariadicOperands, mlir::OpTrait::ZeroResults,
        mlir::OpTrait::ZeroRegions, mlir::OpTrait::IsTerminator)
GFIR_OP(ProgressOp, "gfir.mark_progress", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults, mlir::OpTrait::ZeroRegions)
GFIR_OP(TerminateOp, "gfir.request_terminate", mlir::OpTrait::ZeroOperands, mlir::OpTrait::ZeroResults, mlir::OpTrait::ZeroRegions)
#undef GFIR_OP
mlir::LogicalResult emitCpp(mlir::ModuleOp ir, llvm::StringRef outputDir, llvm::StringRef templateDir);
} // namespace gfir
