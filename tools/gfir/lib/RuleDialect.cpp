#include "RuleIR.h"
#include "mlir/IR/Builders.h"
using namespace mlir;
namespace ruleir {
RuleIRDialect::RuleIRDialect(MLIRContext *ctx)
    : Dialect(getDialectNamespace(), ctx, TypeID::get<RuleIRDialect>()) {
  addOperations<MethodOp, RuleOp, GuardOp>();
}
ParseResult parse(OpAsmParser &p, OperationState &s) {
  if (s.name.getStringRef() == "ruleir.guard")
    return p.parseRegion(*s.addRegion());
  // Reuse the GFIR signature and body grammar without duplicating its parser.
  OperationState signature(s.location, "gfir.method");
  if (failed(gfir::parseOperation(p, signature))) return failure();
  s.addAttributes(signature.attributes);
  for (auto &region : signature.regions) s.addRegion(std::move(region));
  return success();
}
void print(Operation *op, OpAsmPrinter &p) {
  if (isa<GuardOp>(op)) {
    p << " "; p.printRegion(op->getRegion(0), false, true); return;
  }
  p << " "; p.printSymbolName(op->getAttrOfType<StringAttr>("sym_name").getValue());
  p << "(";
  llvm::interleaveComma(op->getRegion(0).front().getArguments(), p,
    [&](BlockArgument a) { p << a << ": " << a.getType(); });
  p << ")";
  auto ft = cast<FunctionType>(op->getAttrOfType<TypeAttr>("function_type").getValue());
  if (ft.getNumResults()) p << " -> " << ft.getResult(0);
  p.printOptionalAttrDictWithKeyword(op->getAttrs(), {"sym_name", "arg_names", "function_type"});
  p << " "; p.printRegion(op->getRegion(0), false, true);
}
} // namespace ruleir
