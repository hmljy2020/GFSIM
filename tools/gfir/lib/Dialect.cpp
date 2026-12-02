#include "GFIR.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/DialectImplementation.h"
#include "llvm/ADT/TypeSwitch.h"
using namespace mlir;
namespace gfir {
ResourceType ResourceType::queue(Type t, StringRef dir) {
  auto *c = t.getContext();
  return Base::get(c, t, StringAttr::get(c, dir), StringAttr::get(c, ""), false);
}
ResourceType ResourceType::module(MLIRContext *c, StringRef target, bool ro) {
  return Base::get(c, Type(), StringAttr::get(c, "module"), StringAttr::get(c, target), ro);
}
GFIRDialect::GFIRDialect(MLIRContext *ctx) : Dialect(getDialectNamespace(), ctx, TypeID::get<GFIRDialect>()) {
  addTypes<ResourceType, ArrayType>();
  addOperations<ModuleOp, ParamOp, StateOp, QueueOp, InstanceOp, WorkOp, MethodOp,
                CallOp, ReturnOp, ProgressOp, TerminateOp>();
}
Type GFIRDialect::parseType(DialectAsmParser &p) const {
  StringRef kind;
  if (p.parseKeyword(&kind) || p.parseLess()) return {};
  if (kind == "array") {
    int64_t size;
    Type element;
    if (p.parseInteger(size) || p.parseXInDimensionList() || p.parseType(element) || p.parseGreater()) return {};
    if (size <= 0) { p.emitError(p.getCurrentLocation(), "array length must be positive"); return {}; }
    return ArrayType::get(size, element);
  }
  if (kind == "queue") {
    Type payload;
    StringRef dir;
    if (p.parseType(payload) || p.parseComma() || p.parseKeyword(&dir) || p.parseGreater()) return {};
    if (dir != "in" && dir != "out") { p.emitError(p.getCurrentLocation(), "expected in or out"); return {}; }
    return ResourceType::queue(payload, dir);
  }
  if (kind == "module_ref") {
    FlatSymbolRefAttr target;
    bool ro = false;
    if (p.parseAttribute(target)) return {};
    if (succeeded(p.parseOptionalComma())) {
      if (p.parseKeyword("const")) return {};
      ro = true;
    }
    if (p.parseGreater()) return {};
    return ResourceType::module(getContext(), target.getValue(), ro);
  }
  p.emitError(p.getCurrentLocation(), "unknown GFIR type");
  return {};
}
void GFIRDialect::printType(Type t, DialectAsmPrinter &p) const {
  if (auto a = dyn_cast<ArrayType>(t)) { p << "array<" << a.size() << " x " << a.element() << ">"; return; }
  auto r = cast<ResourceType>(t);
  if (r.kind() == "module") {
    p << "module_ref<" << FlatSymbolRefAttr::get(getContext(), r.target());
    if (r.readOnly()) p << ", const";
  } else p << "queue<" << r.payload() << ", " << r.kind();
  p << ">";
}
static ParseResult symbol(OpAsmParser &p, OperationState &s) {
  StringAttr name;
  return p.parseSymbolName(name, "sym_name", s.attributes);
}
static ParseResult extent(OpAsmParser &p, OperationState &s) {
  if (failed(p.parseOptionalLSquare())) return success();
  int64_t n;
  if (p.parseInteger(n) || p.parseRSquare()) return failure();
  if (n <= 0) return p.emitError(p.getCurrentLocation(), "array length must be positive");
  s.addAttribute("size", p.getBuilder().getI64IntegerAttr(n));
  return success();
}
// A connection path is encoded as an array of {name, optional index} segments.
// %port and @instance have separate roots; subsequent segments use ::@child.
static ParseResult path(OpAsmParser &p, Attribute &result) {
  SmallVector<Attribute> parts;
  bool first = true;
  do {
    NamedAttrList item;
    StringAttr name;
    OpAsmParser::UnresolvedOperand arg;
    if (first) {
      auto present = p.parseOptionalOperand(arg, false);
      if (present.has_value()) {
        if (failed(*present)) return failure();
        item.set("port", p.getBuilder().getUnitAttr());
        name = p.getBuilder().getStringAttr(arg.name.drop_front());
      }
    }
    if (!name && p.parseSymbolName(name)) return failure();
    item.set("name", name);
    if (succeeded(p.parseOptionalLSquare())) {
      int64_t i;
      if (p.parseInteger(i) || p.parseRSquare()) return failure();
      item.set("index", p.getBuilder().getI64IntegerAttr(i));
    }
    parts.push_back(item.getDictionary(p.getContext()));
    first = false;
    if (failed(p.parseOptionalColon())) break;
    if (p.parseColon()) return failure();
  } while (true);
  result = p.getBuilder().getArrayAttr(parts);
  return success();
}
ParseResult parseOperation(OpAsmParser &p, OperationState &s) {
  auto name = s.name.getStringRef();
  auto &b = p.getBuilder();
  if (name == "gfir.module" || name == "gfir.method") {
    bool module = name == "gfir.module";
    if (symbol(p, s) || p.parseLParen()) return failure();
    SmallVector<OpAsmParser::Argument> args;
    SmallVector<Attribute> names;
    if (failed(p.parseOptionalRParen())) {
      do {
        StringRef direction;
        OpAsmParser::Argument arg;
        if (module && p.parseKeyword(&direction)) return failure();
        if (p.parseArgument(arg, true)) return failure();
        names.push_back(b.getStringAttr(arg.ssaName.name.drop_front()));
        if (module && (direction == "in" || direction == "out")) {
          if (auto a = dyn_cast<ArrayType>(arg.type))
            arg.type = ArrayType::get(a.size(), ResourceType::queue(a.element(), direction));
          else arg.type = ResourceType::queue(arg.type, direction);
        } else if (module && direction != "ref") return p.emitError(p.getCurrentLocation(), "expected in, out, or ref");
        args.push_back(arg);
      } while (succeeded(p.parseOptionalComma()));
      if (p.parseRParen()) return failure();
    }
    s.addAttribute("arg_names", b.getArrayAttr(names));
    if (!module) {
      SmallVector<Type> results;
      if (succeeded(p.parseOptionalArrow()) && p.parseTypeList(results)) return failure();
      SmallVector<Type> inputs;
      for (auto &a : args) inputs.push_back(a.type);
      s.addAttribute("function_type", TypeAttr::get(b.getFunctionType(inputs, results)));
      if (p.parseOptionalAttrDictWithKeyword(s.attributes)) return failure();
    }
    auto *region = s.addRegion();
    if (p.parseRegion(*region, args)) return failure();
    if (region->empty()) region->emplaceBlock();
    return success();
  }
  if (name == "gfir.work") {
    auto *region = s.addRegion();
    if (p.parseRegion(*region)) return failure();
    if (region->empty()) region->emplaceBlock();
    return success();
  }
  if (name == "gfir.param" || name == "gfir.state" || name == "gfir.queue") {
    Type t;
    if (symbol(p, s) || extent(p, s) || p.parseColonType(t)) return failure();
    s.addAttribute("type", TypeAttr::get(t));
    if (name == "gfir.state" || name == "gfir.param") {
      Attribute value;
      if (p.parseEqual() || p.parseAttribute(value, t, "initial", s.attributes)) return failure();
    } else if (p.parseOptionalAttrDict(s.attributes)) return failure();
    return success();
  }
  if (name == "gfir.instance") {
    FlatSymbolRefAttr target;
    if (symbol(p, s) || extent(p, s) || p.parseKeyword("of") ||
        p.parseAttribute(target, "target", s.attributes) || p.parseLBrace()) return failure();
    NamedAttrList bindings;
    if (failed(p.parseOptionalRBrace())) {
      do {
        StringRef key;
        Attribute value;
        if (p.parseKeyword(&key) || p.parseEqual() || path(p, value)) return failure();
        if (bindings.get(key)) return p.emitError(p.getCurrentLocation(), "duplicate binding");
        bindings.set(key, value);
      } while (succeeded(p.parseOptionalComma()));
      if (p.parseRBrace()) return failure();
    }
    s.addAttribute("bindings", bindings.getDictionary(p.getContext()));
    return p.parseOptionalAttrDictWithKeyword(s.attributes);
  }
  if (name == "gfir.call") {
    OpAsmParser::UnresolvedOperand receiver, index;
    bool hasReceiver = false, hasIndex = false;
    auto present = p.parseOptionalOperand(receiver);
    if (present.has_value()) { if (failed(*present)) return failure(); hasReceiver = true; }
    else {
      StringAttr target;
      if (p.parseSymbolName(target, "receiver", s.attributes)) return failure();
    }
    Type indexType;
    if (succeeded(p.parseOptionalLSquare())) {
      if (p.parseOperand(index) || p.parseColonType(indexType) || p.parseRSquare()) return failure();
      hasIndex = true;
    }
    StringAttr method;
    SmallVector<OpAsmParser::UnresolvedOperand> args;
    if (p.parseColon() || p.parseColon() || p.parseSymbolName(method, "method", s.attributes) ||
        p.parseOperandList(args, OpAsmParser::Delimiter::Paren) || p.parseColon()) return failure();
    if (hasReceiver) {
      Type type;
      if (p.parseType(type) || p.parseComma() || p.resolveOperand(receiver, type, s.operands)) return failure();
    }
    if (hasIndex && p.resolveOperand(index, indexType, s.operands)) return failure();
    FunctionType sig;
    if (p.parseType(sig) || p.resolveOperands(args, sig.getInputs(), p.getCurrentLocation(), s.operands)) return failure();
    s.addTypes(sig.getResults());
    s.addAttribute("has_receiver", b.getBoolAttr(hasReceiver));
    s.addAttribute("has_index", b.getBoolAttr(hasIndex));
    return success();
  }
  if (name == "gfir.return") {
    SmallVector<OpAsmParser::UnresolvedOperand> args;
    SmallVector<Type> types;
    if (p.parseOperandList(args)) return failure();
    if (!args.empty() && (p.parseColon() || p.parseTypeList(types))) return failure();
    return p.resolveOperands(args, types, p.getCurrentLocation(), s.operands);
  }
  if (name == "gfir.request_terminate") {
    StringAttr reason;
    return p.parseAttribute(reason, "reason", s.attributes);
  }
  return success();
}
static void printPath(OpAsmPrinter &p, ArrayAttr parts) {
  bool first = true;
  for (auto part : parts) {
    auto item = cast<DictionaryAttr>(part);
    if (!first) p << "::";
    auto name = item.getAs<StringAttr>("name").getValue();
    if (item.get("port")) p << "%" << name;
    else p.printSymbolName(name);
    if (auto i = item.getAs<IntegerAttr>("index")) p << "[" << i.getInt() << "]";
    first = false;
  }
}
void printOperation(Operation *op, OpAsmPrinter &p) {
  auto name = op->getName().getStringRef();
  auto str = [&](StringRef k) { return op->getAttrOfType<StringAttr>(k).getValue(); };
  if (isa<ModuleOp, MethodOp>(op)) {
    bool module = isa<ModuleOp>(op);
    p << " "; p.printSymbolName(str("sym_name")); p << "(";
    auto &block = op->getRegion(0).front();
    llvm::interleaveComma(block.getArguments(), p, [&](BlockArgument arg) {
      Type t = arg.getType();
      if (module) {
        auto a = dyn_cast<ArrayType>(t);
        auto r = cast<ResourceType>(a ? a.element() : t);
        p << (r.kind() == "module" ? "ref" : r.kind()) << " ";
        if (r.kind() != "module") t = a ? Type(ArrayType::get(a.size(), r.payload())) : r.payload();
      }
      p << arg << ": " << t;
    });
    p << ")";
    if (!module) {
      auto ft = cast<FunctionType>(op->getAttrOfType<TypeAttr>("function_type").getValue());
      if (ft.getNumResults()) p << " -> " << ft.getResult(0);
      p.printOptionalAttrDictWithKeyword(op->getAttrs(), {"sym_name", "arg_names", "function_type"});
    }
    p << " "; p.printRegion(op->getRegion(0), false, true);
    return;
  }
  if (isa<WorkOp>(op)) { p << " "; p.printRegion(op->getRegion(0), false, true); return; }
  if (isa<ParamOp, StateOp, QueueOp, InstanceOp>(op)) {
    p << " "; p.printSymbolName(str("sym_name"));
    if (auto n = op->getAttrOfType<IntegerAttr>("size")) p << "[" << n.getInt() << "]";
    if (isa<InstanceOp>(op)) {
      p << " of " << op->getAttr("target") << " {";
      llvm::interleaveComma(op->getAttrOfType<DictionaryAttr>("bindings"), p, [&](NamedAttribute a) {
        p << a.getName().getValue() << " = "; printPath(p, cast<ArrayAttr>(a.getValue()));
      }); p << "}";
      p.printOptionalAttrDictWithKeyword(op->getAttrs(), {"sym_name", "target", "size", "bindings"});
    } else {
      p << " : " << op->getAttrOfType<TypeAttr>("type").getValue();
      if (isa<ParamOp, StateOp>(op)) { p << " = "; p.printAttributeWithoutType(op->getAttr("initial")); }
      else p.printOptionalAttrDict(op->getAttrs(), {"sym_name", "size", "type"});
    }
    return;
  }
  if (isa<CallOp>(op)) {
    bool receiver = op->getAttrOfType<BoolAttr>("has_receiver").getValue();
    bool index = op->getAttrOfType<BoolAttr>("has_index").getValue();
    unsigned pos = 0;
    p << " ";
    if (receiver) p << op->getOperand(pos++); else p.printSymbolName(str("receiver"));
    if (index) { auto v = op->getOperand(pos++); p << "[" << v << " : " << v.getType() << "]"; }
    p << "::"; p.printSymbolName(str("method")); p << "(";
    p.printOperands(op->getOperands().drop_front(pos)); p << ") : ";
    if (receiver) p << op->getOperand(0).getType() << ", ";
    p.printFunctionalType(op->getOperands().drop_front(pos).getTypes(), op->getResultTypes());
    return;
  }
  if (isa<ReturnOp>(op) && op->getNumOperands()) {
    p << " "; p.printOperands(op->getOperands()); p << " : "; p.printType(op->getOperand(0).getType());
  }
  if (isa<TerminateOp>(op)) p << " " << op->getAttr("reason");
}
} // namespace gfir
