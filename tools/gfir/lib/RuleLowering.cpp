#include "RuleIR.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/IRMapping.h"
#include "llvm/ADT/DenseSet.h"
#include <map>
#include <set>

using namespace mlir;
namespace ruleir {
namespace {
struct Error {};
void require(bool ok, Operation *op, const Twine &message) {
  if (!ok) { op->emitError(message); throw Error(); }
}
StringRef name(Operation *op) { return op->getAttrOfType<StringAttr>("sym_name").getValue(); }
StringRef method(Operation *op) { return op->getAttrOfType<StringAttr>("method").getValue(); }
FunctionType signature(Operation *op) {
  return cast<FunctionType>(op->getAttrOfType<TypeAttr>("function_type").getValue());
}
bool flag(Operation *op, StringRef attr) { return op->getAttrOfType<BoolAttr>(attr).getValue(); }
unsigned prefix(Operation *op) { return unsigned(flag(op, "has_receiver")) + unsigned(flag(op, "has_index")); }
Type element(Type t) { if (auto a = dyn_cast<gfir::ArrayType>(t)) return a.element(); return t; }
Operation *owner(Operation *op) { return op->getParentOfType<gfir::ModuleOp>(); }
Operation *make(OpBuilder &b, Location loc, StringRef opName, ValueRange args = {}, TypeRange results = {}) {
  OperationState s(loc, opName); s.addOperands(args); s.addTypes(results); return b.create(s);
}
Value boolean(OpBuilder &b, Location l, bool v) { return arith::ConstantIntOp::create(b, l, v, 1); }
Value zero(OpBuilder &b, Location l, Type t) {
  return arith::ConstantOp::create(b, l, t, b.getIntegerAttr(t, 0));
}
void ret(OpBuilder &b, Location l, ValueRange values = {}) { make(b, l, "gfir.return", values); }

struct Lowering {
  mlir::ModuleOp ir;
  std::map<std::string, Operation *> modules;
  std::map<std::pair<Operation *, std::string>, Operation *> members;
  SmallVector<Operation *> functions;
  std::map<Operation *, unsigned> visiting;

  explicit Lowering(mlir::ModuleOp ir) : ir(ir) {
    for (auto mod : ir.getOps<gfir::ModuleOp>()) {
      modules[name(mod).str()] = mod;
      for (auto &op : mod->getRegion(0).front()) {
        if (op.hasAttr("sym_name")) {
          require(members.emplace(std::make_pair(mod, name(&op).str()), &op).second,
                  &op, "duplicate member name");
        }
        if (isa<MethodOp, RuleOp>(op)) functions.push_back(&op);
      }
    }
  }
  Operation *target(Operation *call) {
    Operation *mod = owner(call);
    if (flag(call, "has_receiver")) {
      auto r = dyn_cast<gfir::ResourceType>(element(call->getOperand(0).getType()));
      require(bool(r), call, "expected a GFIR resource receiver");
      if (r.kind() != "module") return nullptr;
      auto it = modules.find(r.target().str());
      require(it != modules.end(), call, "unknown module type"); mod = it->second;
    } else if (call->getAttrOfType<StringAttr>("receiver").getValue() != "self") return nullptr;
    auto it = members.find({mod, method(call).str()});
    require(it != members.end(), call, "unknown module method");
    return it->second;
  }
  bool readOnly(Operation *call) {
    if (auto *callee = target(call)) return callee->hasAttr("const");
    auto m = method(call);
    if (!flag(call, "has_receiver")) return m == "read";
    return m == "peek" || m == "empty" || m == "full";
  }
  void checkFunction(Operation *f) {
    require(visiting[f] != 1, f, "recursive method call chain");
    if (visiting[f] == 2) return;
    visiting[f] = 1;
    auto ft = signature(f);
    auto scalar = [](Type t) { return t.isInteger(1) || t.isInteger(32) || t.isInteger(64); };
    require(ft.getNumResults() <= 1 && llvm::all_of(ft.getInputs(), scalar) &&
            llvm::all_of(ft.getResults(), scalar), f, "expected scalar parameters and at most one scalar result");
    require(!isa<RuleOp>(f) || ft.getNumResults() == 0, f, "rule returns fired implicitly; omit its result type");
    auto &block = f->getRegion(0).front();
    require(!block.empty() && isa<gfir::ReturnOp>(block.back()), f, "body must end in gfir.return");
    require(TypeRange(block.back().getOperandTypes()) == TypeRange(ft.getResults()), f, "return type mismatch");
    unsigned guards = 0;
    f->walk([&](Operation *op) {
      if (auto guard = dyn_cast<GuardOp>(op)) {
        require(op->getParentOp() == f && &block.front() == op && ++guards == 1,
                op, "place one optional guard first in the method or rule");
        auto &gb = guard->getRegion(0).front();
        require(isa<gfir::ReturnOp>(gb.back()) && gb.back().getNumOperands() == 1 &&
                gb.back().getOperand(0).getType().isInteger(1), op, "guard must return i1");
      }
      bool inGuard = bool(op->getParentOfType<GuardOp>());
      if (auto call = dyn_cast<gfir::CallOp>(op)) {
        if (auto *callee = target(call)) {
          require(isa<MethodOp>(callee), op, "rule bodies call ruleir.method; rules are work entry points");
          auto cf = signature(callee);
          require(TypeRange(call->getOperands().drop_front(prefix(call)).getTypes()) == TypeRange(cf.getInputs()) &&
                  TypeRange(call->getResultTypes()) == TypeRange(cf.getResults()), op, "method call signature mismatch");
          checkFunction(callee);
        } else {
          require(!(flag(op, "has_receiver") && method(op) == "read"), op,
                  "use queue peek and pop in RuleIR");
        }
        require(!(inGuard || f->hasAttr("const")) || readOnly(op), op, "guard/const method cannot have side effects");
      } else if (isa<gfir::ProgressOp, gfir::TerminateOp>(op)) {
        require(!inGuard && !f->hasAttr("const"), op, "guard/const method cannot have side effects");
      } else {
        require(op == f || isa<GuardOp, gfir::ReturnOp, scf::IfOp, scf::YieldOp>(op) ||
                op->getName().getDialectNamespace() == "arith", op, "unsupported RuleIR body operation");
      }
    });
    for (StringRef suffix : {"_guard", "_body"})
      require(!members.count({owner(f), (name(f) + suffix).str()}), f, "generated method name collision");
    visiting[f] = 2;
  }

  // Track obvious repeated accesses along the call path. This is deliberately
  // not a whole-system alias analysis or a rule scheduler.
  struct Effects {
    std::set<std::string> writes, pops;
    bool consumed = false;
  };
  std::string receiverPath(Operation *call, const std::string &base) {
    std::string path = base;
    if (flag(call, "has_receiver")) {
      auto arg = dyn_cast<BlockArgument>(call->getOperand(0));
      require(arg && arg.getOwner() == &owner(call)->getRegion(0).front(), call,
              "receiver must be a module interface argument");
      auto names = owner(call)->getAttrOfType<ArrayAttr>("arg_names");
      path += "." + cast<StringAttr>(names[arg.getArgNumber()]).getValue().str();
    } else {
      auto receiver = call->getAttrOfType<StringAttr>("receiver").getValue();
      if (receiver != "self") path += "." + receiver.str();
    }
    if (flag(call, "has_index")) {
      auto c = call->getOperand(prefix(call) - 1).getDefiningOp<arith::ConstantOp>();
      auto i = c ? dyn_cast<IntegerAttr>(c.getValue()) : IntegerAttr();
      // Unknown elements share a conservative key within the same array.
      path += "[" + (i ? std::to_string(i.getInt()) : "*") + "]";
    }
    return path;
  }
  void effects(Block &block, const std::string &base, Effects &seen) {
    for (auto &op : block) {
      if (auto branch = dyn_cast<scf::IfOp>(op)) {
        Effects left = seen, right = seen;
        effects(*branch.thenBlock(), base, left);
        if (!branch.getElseRegion().empty()) effects(*branch.elseBlock(), base, right);
        seen = left;
        seen.writes.insert(right.writes.begin(), right.writes.end());
        seen.pops.insert(right.pops.begin(), right.pops.end());
        seen.consumed |= right.consumed;
      }
      if (!isa<gfir::CallOp>(op)) continue;
      auto path = receiverPath(&op, base);
      if (auto *callee = target(&op)) {
        effects(callee->getRegion(0).front(), path, seen);
      } else if (flag(&op, "has_receiver")) {
        if (method(&op) == "write") {
          require(!seen.consumed, &op, "place output writes before input consumption");
          require(seen.writes.insert(path).second, &op, "multiple writes to the same queue in one rule");
        } else if (method(&op) == "pop") {
          require(seen.pops.insert(path).second, &op, "multiple consumes of the same queue in one rule");
          seen.consumed = true;
        } else if (method(&op) == "full") {
          require(!seen.writes.count(path), &op, "capacity query after write is not stable between guard and body");
        }
      }
    }
  }

  // A compact dependency slice: only materialize values used by readiness,
  // never execute action methods just to obtain their return values.
  struct GuardBuilder {
    Lowering &lower;
    llvm::DenseSet<Value> needed;
    void need(Value v) {
      if (!needed.insert(v).second) return;
      auto *op = v.getDefiningOp();
      if (!op) return;
      if (auto branch = dyn_cast<scf::IfOp>(op)) {
        need(branch.getCondition());
        unsigned i = cast<OpResult>(v).getResultNumber();
        need(branch.thenBlock()->back().getOperand(i));
        need(branch.elseBlock()->back().getOperand(i));
      } else for (Value arg : op->getOperands()) need(arg);
    }
    GuardBuilder(Lowering &l, Operation *f) : lower(l) {
      f->walk([&](Operation *op) {
        if (isa<gfir::CallOp>(op)) {
          unsigned n = prefix(op);
          if (flag(op, "has_index")) need(op->getOperand(n - 1));
          if (lower.target(op)) for (Value a : op->getOperands().drop_front(n)) need(a);
        }
        if (auto branch = dyn_cast<scf::IfOp>(op)) need(branch.getCondition());
        if (isa<gfir::ReturnOp>(op) && op->getParentOfType<GuardOp>()) need(op->getOperand(0));
      });
    }
    SmallVector<Value> gate(OpBuilder &b, Location l, Value ok, TypeRange types,
                            function_ref<SmallVector<Value>(OpBuilder &)> action) {
      if (auto constant = ok.getDefiningOp<arith::ConstantOp>())
        if (cast<IntegerAttr>(constant.getValue()).getValue().isOne()) return action(b);
      auto branch = scf::IfOp::create(b, l, types, ok, true);
      {
        OpBuilder inner = branch.getThenBodyBuilder();
        auto values = action(inner);
        scf::YieldOp::create(inner, l, values);
      }
      {
        OpBuilder inner = branch.getElseBodyBuilder();
        SmallVector<Value> defaults;
        for (Type t : types) defaults.push_back(zero(inner, l, t));
        scf::YieldOp::create(inner, l, defaults);
      }
      return SmallVector<Value>(branch.getResults());
    }
    Operation *call(OpBuilder &b, Operation *source, IRMapping &map, StringRef callee,
                    TypeRange results, bool arguments = true) {
      OperationState s(source->getLoc(), "gfir.call");
      s.addAttributes(source->getAttrs()); s.attributes.set("method", b.getStringAttr(callee));
      auto operands = source->getOperands();
      if (!arguments) operands = operands.take_front(prefix(source));
      for (Value v : operands) s.addOperands(map.lookupOrDefault(v));
      s.addTypes(results); return b.create(s);
    }
    Value block(OpBuilder &b, Block &source, IRMapping &map, Value ok) {
      for (auto &operation : source) {
        Operation *op = &operation;
        auto l = op->getLoc();
        if (isa<GuardOp, gfir::ReturnOp, scf::YieldOp>(op)) continue;
        if (auto branch = dyn_cast<scf::IfOp>(op)) {
          SmallVector<Type> types{b.getI1Type()};
          SmallVector<unsigned> selected;
          for (auto result : op->getResults()) if (needed.contains(result)) {
            selected.push_back(result.getResultNumber()); types.push_back(result.getType());
          }
          auto copy = scf::IfOp::create(b, l, types, map.lookupOrDefault(branch.getCondition()), true);
          for (unsigned side = 0; side != 2; ++side) {
            OpBuilder inner = side ? copy.getElseBodyBuilder() : copy.getThenBodyBuilder();
            Region &region = branch->getRegion(side);
            IRMapping local = map;
            SmallVector<Value> values;
            if (region.empty()) values.push_back(ok);
            else {
              auto &sb = region.front();
              values.push_back(block(inner, sb, local, ok));
              for (unsigned i : selected) values.push_back(local.lookup(sb.back().getOperand(i)));
            }
            scf::YieldOp::create(inner, l, values);
          }
          ok = copy.getResult(0);
          for (unsigned i = 0; i < selected.size(); ++i) map.map(op->getResult(selected[i]), copy.getResult(i + 1));
          continue;
        }
        if (isa<gfir::CallOp>(op)) {
          Operation *callee = lower.target(op);
          std::string guardName;
          bool invert = false;
          if (callee) guardName = (name(callee) + "_guard").str();
          else if (flag(op, "has_receiver")) {
            if (method(op) == "peek" || method(op) == "pop") { guardName = "empty"; invert = true; }
            if (method(op) == "write") { guardName = "full"; invert = true; }
          }
          if (!guardName.empty()) {
            ok = gate(b, l, ok, TypeRange{b.getI1Type()}, [&](OpBuilder &inner) {
              Value ready = call(inner, op, map, guardName, TypeRange{b.getI1Type()}, bool(callee))->getResult(0);
              if (invert) ready = arith::XOrIOp::create(inner, l, ready, boolean(inner, l, true));
              return SmallVector<Value>{ready};
            })[0];
          }
          if (op->getNumResults() && needed.contains(op->getResult(0))) {
            require(lower.readOnly(op), op, "guard depends on an action method result; use a const query method");
            auto values = gate(b, l, ok, op->getResultTypes(), [&](OpBuilder &inner) {
              auto *result = call(inner, op, map, callee ? (name(callee) + "_body").str() : method(op).str(), op->getResultTypes());
              return SmallVector<Value>(result->getResults());
            });
            map.map(op->getResult(0), values[0]);
          }
          continue;
        }
        if (op->getNumResults() && llvm::any_of(op->getResults(), [&](Value v) { return needed.contains(v); }))
          b.clone(*op, map);
      }
      return ok;
    }
  };

  Operation *newMethod(Operation *f, StringRef suffix, TypeRange results, bool ro) {
    OpBuilder b(f);
    OperationState s(f->getLoc(), "gfir.method");
    s.addAttribute("sym_name", b.getStringAttr(name(f) + suffix));
    s.addAttribute("arg_names", f->getAttr("arg_names"));
    s.addAttribute("function_type", TypeAttr::get(b.getFunctionType(signature(f).getInputs(), results)));
    if (ro) s.addAttribute("const", b.getUnitAttr());
    auto *region = s.addRegion(); region->emplaceBlock();
    for (Type t : signature(f).getInputs()) region->front().addArgument(t, f->getLoc());
    return b.create(s);
  }
  void generate(Operation *f) {
    auto l = f->getLoc();
    Builder types(ir.getContext());
    auto *guard = newMethod(f, "_guard", TypeRange{types.getI1Type()}, true);
    auto &source = f->getRegion(0).front();
    auto &gb = guard->getRegion(0).front();
    IRMapping map;
    map.map(source.getArguments(), gb.getArguments());
    OpBuilder b = OpBuilder::atBlockEnd(&gb);
    Value ready = boolean(b, l, true);
    GuardBuilder generator(*this, f);
    if (auto explicitGuard = dyn_cast<GuardOp>(source.front())) {
      auto &eb = explicitGuard->getRegion(0).front();
      ready = generator.block(b, eb, map, ready);
      ready = arith::AndIOp::create(b, l, ready, map.lookup(eb.back().getOperand(0)));
    }
    ready = generator.block(b, source, map, ready);
    ret(b, l, ready);

    auto *body = newMethod(f, "_body", signature(f).getResults(), f->hasAttr("const"));
    IRMapping bodyMap;
    bodyMap.map(source.getArguments(), body->getRegion(0).front().getArguments());
    b.setInsertionPointToEnd(&body->getRegion(0).front());
    for (auto &op : source) if (!isa<GuardOp>(op)) b.clone(op, bodyMap);
    body->walk([&](gfir::CallOp call) {
      if (auto *callee = target(call)) call->setAttr("method", types.getStringAttr(name(callee) + "_body"));
    });
    if (!isa<RuleOp>(f)) return;
    auto *entry = newMethod(f, "", TypeRange{types.getI1Type()}, false);
    auto &eb = entry->getRegion(0).front();
    b.setInsertionPointToEnd(&eb);
    auto selfCall = [&](OpBuilder &builder, StringRef suffix, TypeRange results) {
      OperationState s(l, "gfir.call"); s.addOperands(eb.getArguments()); s.addTypes(results);
      s.addAttribute("receiver", builder.getStringAttr("self"));
      s.addAttribute("has_receiver", builder.getBoolAttr(false));
      s.addAttribute("has_index", builder.getBoolAttr(false));
      s.addAttribute("method", builder.getStringAttr(name(f) + suffix));
      return builder.create(s);
    };
    Value fire = selfCall(b, "_guard", TypeRange{b.getI1Type()})->getResult(0);
    scf::IfOp::create(b, l, fire, [&](OpBuilder &inner, Location loc) {
      selfCall(inner, "_body", {}); scf::YieldOp::create(inner, loc);
    });
    ret(b, l, fire);
  }
  void run() {
    for (auto *f : functions) checkFunction(f);
    for (auto *f : functions) if (isa<RuleOp>(f)) {
      Effects seen;
      effects(f->getRegion(0).front(), "self", seen);
    }
    // Only rules may be entered from Work. Other ordinary GFIR code is kept.
    ir.walk([&](gfir::CallOp call) {
      if (call->getParentOfType<MethodOp>() || call->getParentOfType<RuleOp>()) return;
      if (auto *callee = target(call)) {
        require(!isa<MethodOp>(callee), call, "invoke a rule from work, not an unchecked RuleIR method");
        if (isa<RuleOp>(callee)) {
          require(bool(call->getParentOfType<gfir::WorkOp>()), call, "rule invocation belongs in work");
          require(call->getNumResults() == 1 && call->getResult(0).getType().isInteger(1), call, "rule invocation returns i1 fired");
        }
      }
    });
    for (auto *f : functions) generate(f);
    for (auto *f : functions) f->erase();
  }
};
} // namespace
LogicalResult lowerToGFIR(mlir::ModuleOp ir) {
  ir.getContext()->getOrLoadDialect<arith::ArithDialect>();
  ir.getContext()->getOrLoadDialect<scf::SCFDialect>();
  try { Lowering(ir).run(); return success(); }
  catch (const Error &) { return failure(); }
}
} // namespace ruleir
