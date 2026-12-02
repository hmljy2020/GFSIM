#include "GFIR.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include <cctype>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
using namespace mlir;
namespace gfir {
namespace {
struct InvalidIR {};
void need(bool ok, Operation *op, const Twine &message) {
  if (!ok) { op->emitError(message); throw InvalidIR(); }
}
StringRef str(Operation *op, StringRef key) {
  auto a = op->getAttrOfType<StringAttr>(key);
  need(bool(a), op, "missing string attribute " + key);
  return a.getValue();
}
int64_t number(Operation *op, StringRef key, int64_t fallback) {
  auto a = op->getAttrOfType<IntegerAttr>(key);
  return a ? a.getInt() : fallback;
}
Type element(Type t) { if (auto a = dyn_cast<ArrayType>(t)) return a.element(); return t; }
int64_t count(Type t) { if (auto a = dyn_cast<ArrayType>(t)) return a.size(); return 1; }
int64_t count(Operation *op) { return number(op, "size", 1); }
Type declaredType(Operation *op) {
  auto attr = op->getAttrOfType<TypeAttr>("type");
  need(bool(attr), op, "missing type attribute");
  return attr.getValue();
}
bool scalar(Type t) {
  auto i = dyn_cast<IntegerType>(t);
  return i && i.isSignless() && (i.getWidth() == 1 || i.getWidth() == 32 || i.getWidth() == 64);
}
std::string cppScalar(Type t) {
  auto i = cast<IntegerType>(t);
  return i.getWidth() == 1 ? "bool" : "std::uint" + std::to_string(i.getWidth()) + "_t";
}
std::string cppType(Type t) {
  if (auto a = dyn_cast<ArrayType>(t)) return "std::array<" + cppType(a.element()) + ", " + std::to_string(a.size()) + ">";
  if (auto r = dyn_cast<ResourceType>(t)) {
    if (r.kind() == "module") return (r.readOnly() ? "const " : "") + r.target().str() + "*";
    return "gfsim::SimQueue<" + cppScalar(r.payload()) + ">*";
  }
  return cppScalar(t);
}
std::string quote(StringRef s) {
  // Fixed-width octal escapes also work for arbitrary UTF-8 bytes in C++11.
  std::string out = "\"";
  for (unsigned char c : s.bytes()) {
    if (c >= 32 && c < 127 && c != '"' && c != '\\') out += c;
    else { out += '\\'; out += char('0' + (c >> 6)); out += char('0' + ((c >> 3) & 7)); out += char('0' + (c & 7)); }
  }
  return out + "\"";
}
std::string integer(IntegerAttr value) {
  if (value.getType().isInteger(1)) return value.getValue().getBoolValue() ? "true" : "false";
  return cppScalar(value.getType()) + "(" + std::to_string(value.getValue().getZExtValue()) + "ULL)";
}
void validName(StringRef name, Operation *op) {
  static const std::set<std::string> keywords = {
    "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
    "char", "char16_t", "char32_t", "class", "compl", "const", "constexpr", "const_cast", "continue", "decltype",
    "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false",
    "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept",
    "not", "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
    "reinterpret_cast", "return", "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct",
    "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename",
    "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq"};
  need(!name.empty() && std::isalpha(static_cast<unsigned char>(name[0])) &&
       llvm::all_of(name, [](unsigned char c) { return std::isalnum(c) || c == '_'; }) &&
       !name.contains("__") && !name.starts_with("gfir_") && !keywords.count(name.str()),
       op, "expected a C++ identifier (gfir_ prefix is reserved): " + name);
}
void attributes(Operation *op, std::initializer_list<StringRef> allowed) {
  for (auto a : op->getAttrs())
    need(llvm::is_contained(allowed, a.getName().getValue()), op, "unsupported attribute: " + a.getName().getValue());
}
struct Port { std::string name; Type type; };
struct Module {
  Operation *op;
  std::string name;
  std::vector<Port> ports;
  std::vector<Operation*> states, queues, instances, methods, parameters;
  std::map<std::string, Operation*> symbols;
  Operation *work = nullptr;
};
struct Model {
  std::map<std::string, Module> modules;
  std::vector<std::string> order;
  explicit Model(mlir::ModuleOp ir);
  Module &target(Operation *instance) {
    auto a = instance->getAttrOfType<FlatSymbolRefAttr>("target");
    need(a && modules.count(a.getValue().str()), instance, "unknown module type");
    return modules.at(a.getValue().str());
  }
  void ownership(Module &m, std::set<std::string> &active, std::set<std::string> &done) {
    if (done.count(m.name)) return;
    need(active.insert(m.name).second, m.op, "recursive module ownership");
    for (auto *i : m.instances) ownership(target(i), active, done);
    active.erase(m.name); done.insert(m.name);
  }
};
Model::Model(mlir::ModuleOp ir) {
  for (auto &op : *ir.getBody()) {
    need(isa<ModuleOp>(op), &op, "expected gfir.module at top level");
    attributes(&op, {"sym_name", "arg_names"});
    Module m; m.op = &op; m.name = str(&op, "sym_name").str(); validName(m.name, &op);
    need(m.name != "std" && m.name != "gfsim", &op, "module name conflicts with a C++ namespace");
    auto names = op.getAttrOfType<ArrayAttr>("arg_names");
    auto &block = op.getRegion(0).front();
    need(names && names.size() == block.getNumArguments(), &op, "module argument names must match its block arguments");
    std::set<std::string> used;
    for (auto pair : llvm::zip(names, block.getArguments())) {
      auto n = dyn_cast<StringAttr>(std::get<0>(pair));
      need(bool(n), &op, "expected argument name"); validName(n.getValue(), &op);
      need(used.insert(n.getValue().str()).second, &op, "duplicate interface name");
      auto t = std::get<1>(pair).getType();
      auto r = dyn_cast<ResourceType>(element(t));
      need(r && count(t) > 0, &op, "interface must be a queue or module reference (optionally array)");
      if (r.kind() != "module") need(scalar(r.payload()), &op, "queue payload must be i1, i32, or i64");
      m.ports.push_back({n.getValue().str(), t});
    }
    for (auto &decl : block) {
      if (isa<WorkOp>(decl)) {
        need(!m.work, &decl, "only one Work region is allowed");
        need(!decl.getRegion(0).empty() && decl.getRegion(0).front().getNumArguments() == 0, &decl, "Work requires one block with no arguments");
        attributes(&decl, {}); m.work = &decl; continue;
      }
      need(isa<ParamOp, StateOp, QueueOp, InstanceOp, MethodOp>(decl), &decl, "expected a declaration or gfir.work");
      auto n = str(&decl, "sym_name"); validName(n, &decl);
      need(n != "self", &decl, "self is reserved for the owning module in connections");
      need(used.insert(n.str()).second, &decl, "duplicate module member"); m.symbols[n.str()] = &decl;
      need(count(&decl) > 0, &decl, "array length must be positive");
      if (isa<ParamOp>(decl)) {
        attributes(&decl, {"sym_name", "type", "initial"});
        auto value = decl.getAttrOfType<IntegerAttr>("initial");
        need(scalar(declaredType(&decl)) && value && value.getType() == declaredType(&decl), &decl, "parameter requires a scalar default value");
        m.parameters.push_back(&decl);
      } else if (isa<StateOp, QueueOp>(decl)) {
        need(scalar(declaredType(&decl)), &decl, "payload must be i1, i32, or i64");
        if (isa<StateOp>(decl)) {
          attributes(&decl, {"sym_name", "type", "size", "initial"});
          auto v = decl.getAttrOfType<IntegerAttr>("initial");
          need(v && v.getType() == declaredType(&decl), &decl, "expected explicit typed state initial value");
          m.states.push_back(&decl);
        } else {
          attributes(&decl, {"sym_name", "type", "size", "capacity", "latency"});
          need(number(&decl, "capacity", 0) >= 1 && number(&decl, "capacity", 0) <= 512, &decl, "capacity must be in 1..512");
          need(number(&decl, "latency", 1) >= 0 && uint64_t(number(&decl, "latency", 1)) <= UINT32_MAX, &decl, "latency must fit uint32_t");
          m.queues.push_back(&decl);
        }
      } else if (isa<InstanceOp>(decl)) {
        attributes(&decl, {"sym_name", "target", "size", "bindings", "parameters"}); m.instances.push_back(&decl);
      } else {
        attributes(&decl, {"sym_name", "arg_names", "function_type", "const"});
        need(!decl.hasAttr("const") || isa<UnitAttr>(decl.getAttr("const")), &decl, "const must be a unit attribute");
        static const std::set<std::string> reserved = {"Build", "Work", "Xfer", "Reset", "ReportStat", "GetSim", "Parent", "Name", "Path", "Objects", "Submodules", "BindModule", "BindInput", "BindOutput", "AddSubmodule", "AddInnerQueue", "Log", "Report", "Trace", "SetObjectCapacity", "BuildChildren", "BuildInnerQueues", "WorkChildren", "XferChildren", "ResetChildren", "ResetInnerQueues", "ReportChildren", "AdvanceInnerQueues"};
        need(n != m.name && !reserved.count(n.str()), &decl, "method name conflicts with generated class or lifecycle API");
        auto type = decl.getAttrOfType<TypeAttr>("function_type");
        auto ft = type ? dyn_cast<FunctionType>(type.getValue()) : FunctionType();
        need(ft && ft.getNumResults() <= 1 && llvm::all_of(ft.getInputs(), scalar) && llvm::all_of(ft.getResults(), scalar), &decl, "method requires scalar parameters and zero or one scalar result");
        need(!decl.getRegion(0).empty(), &decl, "method requires a body ending in gfir.return");
        auto &body = decl.getRegion(0).front();
        need(TypeRange(body.getArgumentTypes()) == TypeRange(ft.getInputs()), &decl, "method argument type mismatch");
        need(!body.empty() && isa<ReturnOp>(body.back()), &decl, "method must end in gfir.return");
        m.methods.push_back(&decl);
      }
    }
    need(modules.emplace(m.name, m).second, &op, "duplicate module definition"); order.push_back(m.name);
  }
  need(!modules.empty(), ir, "no module definitions");
  for (auto &entry : modules) for (auto &p : entry.second.ports) {
    auto r = cast<ResourceType>(element(p.type));
    if (r.kind() == "module") need(modules.count(r.target().str()), entry.second.op, "unknown referenced module type");
  }
  std::set<std::string> active, done;
  for (auto &entry : modules) ownership(entry.second, active, done);
}
std::string field(StringRef name) { return "gfir_" + name.str() + "_"; }
std::string item(Operation *op, int64_t i) {
  auto result = field(str(op, "sym_name"));
  if (op->hasAttr("size")) result += "[" + std::to_string(i) + "]";
  return result;
}
std::string objectName(Operation *op, int64_t i) {
  auto s = str(op, "sym_name").str();
  if (op->hasAttr("size")) s += "[" + std::to_string(i) + "]";
  return s;
}
// Resolve the fixed connection graph; runtime indices never change bindings.
struct Connection { Type type; std::string expr, identity; bool port = false; };
Connection connection(Model &model, Module &owner, Operation *instance, ArrayAttr path) {
  need(path && !path.empty(), instance, "expected nonempty connection path");
  Module *context = &owner;
  Connection out;
  std::string prefix;
  for (size_t n = 0; n < path.size(); ++n) {
    auto part = dyn_cast<DictionaryAttr>(path[n]);
    need(bool(part), instance, "invalid connection segment");
    auto name = part.getAs<StringAttr>("name");
    need(bool(name), instance, "connection segment needs a name");
    bool port = bool(part.get("port"));
    if (port) {
      need(n == 0, instance, "only the root of a path may be an interface");
      auto it = llvm::find_if(owner.ports, [&](const Port &p) { return p.name == name.getValue(); });
      need(it != owner.ports.end(), instance, "unknown interface in connection");
      out = {it->type, field(it->name), "%" + it->name, true};
    } else if (name.getValue() == "self" && n == 0) {
      out = {ResourceType::module(owner.op->getContext(), owner.name), "this", "self", false};
    } else {
      auto found = context->symbols.find(name.getValue().str());
      need(found != context->symbols.end(), instance, "unknown instance or queue in connection: " + name.getValue());
      auto *decl = found->second;
      Type t;
      if (isa<InstanceOp>(decl)) t = ResourceType::module(decl->getContext(), model.target(decl).name);
      else { need(isa<QueueOp>(decl), instance, "connection must target module or queue"); t = ResourceType::queue(declaredType(decl), "in"); }
      if (decl->hasAttr("size")) t = ArrayType::get(count(decl), t);
      out = {t, prefix.empty() ? field(name.getValue()) : prefix + "gfir_get_" + name.getValue().str() + "()",
             out.identity + "/" + name.getValue().str(), false};
    }
    if (auto idx = part.getAs<IntegerAttr>("index")) {
      auto a = dyn_cast<ArrayType>(out.type);
      need(a && idx.getInt() >= 0 && idx.getInt() < a.size(), instance, "connection index out of bounds or scalar indexed");
      out.type = a.element(); out.expr += "[" + std::to_string(idx.getInt()) + "]";
      out.identity += "[" + std::to_string(idx.getInt()) + "]";
    }
    if (n + 1 != path.size()) {
      auto r = dyn_cast<ResourceType>(out.type);
      need(r && r.kind() == "module" && !r.readOnly(), instance, "path traversal requires a mutable scalar module instance");
      context = &model.modules.at(r.target().str()); prefix = out.expr + "->";
    }
  }
  return out;
}
Connection bound(Model &model, Module &owner, Operation *instance, const Port &port, int64_t i) {
  auto bindings = instance->getAttrOfType<DictionaryAttr>("bindings");
  need(bool(bindings), instance, "missing instance bindings");
  auto c = connection(model, owner, instance, dyn_cast_or_null<ArrayAttr>(bindings.get(port.name)));
  // An array of instances zips a same-length resource array into scalar ports.
  if (!isa<ArrayType>(port.type) && isa<ArrayType>(c.type) && instance->hasAttr("size")) {
    need(count(c.type) == count(instance), instance, "zip binding length mismatch");
    c.type = element(c.type); c.expr += "[" + std::to_string(i) + "]"; c.identity += "[" + std::to_string(i) + "]";
  }
  auto expected = cast<ResourceType>(element(port.type));
  auto actual = dyn_cast<ResourceType>(element(c.type));
  need(actual && count(port.type) == count(c.type) && isa<ArrayType>(port.type) == isa<ArrayType>(c.type), instance, "binding shape mismatch for " + port.name);
  if (expected.kind() == "module") {
    need(actual.kind() == "module" && expected.target() == actual.target() && (!actual.readOnly() || expected.readOnly()), instance, "module binding type or const mismatch for " + port.name);
  } else {
    need(actual.kind() != "module" && expected.payload() == actual.payload(), instance, "queue payload mismatch for " + port.name);
    auto path = cast<ArrayAttr>(bindings.get(port.name));
    need(!c.port && path.size() == 1, instance, "queue ports bind directly to a physical queue owned by this parent");
  }
  return c;
}
std::string adapted(Connection c, Type destination) {
  // Copy only non-owning handles, never modules or queues. This also converts
  // mutable reference arrays to const-target arrays without a temporary pointer.
  if (auto a = dyn_cast<ArrayType>(destination)) {
    std::string out = cppType(destination) + "{{";
    for (int64_t i = 0; i < a.size(); ++i) { if (i) out += ", "; out += c.expr + "[" + std::to_string(i) + "]"; }
    return out + "}}";
  }
  return c.expr;
}
void checkConnections(Model &model, Module &m) {
  std::map<std::string, std::pair<int, int>> endpoints;
  for (auto *q : m.queues) for (int64_t j = 0; j < count(q); ++j) {
    std::string id = "/" + str(q, "sym_name").str();
    if (q->hasAttr("size")) id += "[" + std::to_string(j) + "]";
    endpoints[id] = {0, 0};
  }
  for (auto *instance : m.instances) {
    auto &child = model.target(instance);
    need(!instance->hasAttr("parameters") || isa<DictionaryAttr>(instance->getAttr("parameters")),
         instance, "instance parameters must be a dictionary");
    if (auto config = instance->getAttrOfType<DictionaryAttr>("parameters")) {
      for (auto entry : config) {
        auto found = child.symbols.find(entry.getName().str());
        need(found != child.symbols.end() && isa<ParamOp>(found->second), instance, "unknown instance parameter");
        auto value = dyn_cast<IntegerAttr>(entry.getValue());
        need(value && value.getType() == declaredType(found->second), instance, "instance parameter type mismatch");
      }
    }
    auto bindings = instance->getAttrOfType<DictionaryAttr>("bindings");
    need(bindings && bindings.size() == child.ports.size(), instance, "instance bindings must match all interfaces");
    for (int64_t i = 0; i < count(instance); ++i) {
      std::set<std::string> refs;
      for (auto &p : child.ports) {
        auto c = bound(model, m, instance, p, i);
        auto r = cast<ResourceType>(element(p.type));
        for (int64_t j = 0; j < count(p.type); ++j) {
          auto id = c.identity;
          if (isa<ArrayType>(p.type)) id += "[" + std::to_string(j) + "]";
          if (r.kind() == "module") need(refs.insert(id).second, instance, "duplicate module target binding");
          else {
            need(endpoints.count(id), instance, "queue connection must target a locally owned queue");
            if (r.kind() == "in") ++endpoints[id].first; else ++endpoints[id].second;
          }
        }
      }
    }
  }
  for (auto &entry : endpoints) need(entry.second.first == 1 && entry.second.second == 1, m.op, "queue " + entry.first + " must have exactly one producer and one consumer");
}
struct BodyEmitter {
  Model &model;
  Module &module;
  Operation *method;
  std::ostringstream out;
  llvm::DenseMap<Value, std::string> values;
  unsigned next = 0;
  bool ro;
  BodyEmitter(Model &model, Module &m, Operation *method) : model(model), module(m), method(method), ro(method && method->hasAttr("const")) {
    for (auto arg : m.op->getRegion(0).front().getArguments()) values[arg] = field(m.ports[arg.getArgNumber()].name);
    if (method) for (auto arg : method->getRegion(0).front().getArguments()) values[arg] = "arg" + std::to_string(arg.getArgNumber());
  }
  void line(unsigned indent, const std::string &s) { out << std::string(indent * 4, ' ') << s << '\n'; }
  std::string value(Value v, Operation *op) {
    auto it = values.find(v); need(it != values.end(), op, "unsupported SSA value"); return it->second;
  }
  std::string define(Value v) { auto s = "v" + std::to_string(next++); values[v] = s; return s; }
  void expression(Operation *op, const std::string &expr, unsigned indent) {
    if (op->getNumResults()) {
      need(op->getNumResults() == 1 && scalar(op->getResult(0).getType()), op, "expected zero or one scalar result");
      line(indent, "const " + cppScalar(op->getResult(0).getType()) + " " + define(op->getResult(0)) + " = " + expr + ";");
    } else line(indent, expr + ";");
  }
  void call(Operation *op, unsigned indent);
  void block(Block &block, unsigned indent, ArrayRef<std::string> yields = {});
};
void BodyEmitter::call(Operation *op, unsigned indent) {
  attributes(op, {"receiver", "method", "has_receiver", "has_index"});
  auto hr = op->getAttrOfType<BoolAttr>("has_receiver"), hi = op->getAttrOfType<BoolAttr>("has_index");
  need(hr && hi, op, "call needs receiver/index segment flags");
  unsigned pos = 0;
  Type targetType;
  std::string receiver, kind;
  need(op->getNumOperands() >= unsigned(hr.getValue()) + unsigned(hi.getValue()), op, "missing receiver or index operand");
  if (hr.getValue()) {
    need(!op->hasAttr("receiver"), op, "call must have only one receiver");
    auto v = op->getOperand(pos++);
    auto arg = dyn_cast<BlockArgument>(v);
    need(arg && arg.getOwner() == &module.op->getRegion(0).front(), op, "receiver must be a module interface argument");
    targetType = v.getType(); receiver = value(v, op);
  } else {
    auto name = str(op, "receiver");
    if (name == "self") {
      targetType = ResourceType::module(op->getContext(), module.name, ro);
      receiver = "this";
    } else {
      auto it = module.symbols.find(name.str());
      need(it != module.symbols.end() && isa<ParamOp, StateOp>(it->second), op, "symbol receiver must be a local state, parameter or self");
      auto *state = it->second;
      targetType = declaredType(state);
      if (state->hasAttr("size")) targetType = ArrayType::get(count(state), targetType);
      receiver = field(name); kind = isa<ParamOp>(state) ? "param" : "state";
    }
  }
  auto array = dyn_cast<ArrayType>(targetType);
  need(bool(array) == hi.getValue(), op, "array call requires exactly one index; scalar call requires none");
  if (array) {
    Value idx = op->getOperand(pos++);
    need(idx.getType().isSignlessInteger(32) || idx.getType().isSignlessInteger(64), op, "index must be i32 or i64");
    auto c = idx.getDefiningOp<arith::ConstantOp>();
    if (c) {
      auto v = dyn_cast<IntegerAttr>(c.getValue());
      need(v && v.getValue().getZExtValue() < uint64_t(array.size()), op, "constant array index out of bounds");
    } else line(indent, "GFSIM_ASSERT(" + value(idx, op) + " < " + std::to_string(array.size()) + "ULL) << \"GFIR array index\";");
    receiver += "[" + value(idx, op) + "]"; targetType = array.element();
  }
  auto args = op->getOperands().drop_front(pos);
  SmallVector<Type> inputs, results;
  auto name = str(op, "method");
  if (kind == "param") {
    need(name == "read" && args.empty() && op->getNumResults() == 1 && op->getResult(0).getType() == targetType,
         op, "parameter only supports read() with its scalar result type");
    expression(op, receiver, indent); return;
  }
  std::string cppMethod;
  bool readOnly = false;
  if (kind == "state") {
    if (name == "read") { results.push_back(targetType); cppMethod = "Read"; readOnly = true; }
    else if (name == "write") { inputs.push_back(targetType); cppMethod = "Write"; }
    else need(false, op, "unknown state method: " + name);
    receiver += ".";
  } else {
    auto r = cast<ResourceType>(targetType);
    receiver += "->";
    if (r.kind() == "module") {
      auto &m = model.modules.at(r.target().str());
      auto it = m.symbols.find(name.str());
      need(it != m.symbols.end() && isa<MethodOp>(it->second), op, "unknown module method: " + name);
      auto *callee = it->second;
      auto ft = cast<FunctionType>(callee->getAttrOfType<TypeAttr>("function_type").getValue());
      inputs.append(ft.getInputs().begin(), ft.getInputs().end()); results.append(ft.getResults().begin(), ft.getResults().end());
      readOnly = callee->hasAttr("const");
      need(!r.readOnly() || readOnly, op, "const reference cannot call mutable method"); cppMethod = name.str();
    } else {
      auto t = r.payload();
      if (name == "empty" && r.kind() == "in") { results.push_back(IntegerType::get(op->getContext(), 1)); cppMethod = "Empty"; readOnly = true; }
      else if (name == "full" && r.kind() == "out") {
        results.push_back(IntegerType::get(op->getContext(), 1)); cppMethod = "Full"; readOnly = true;
        if (!args.empty()) {
          inputs.push_back(IntegerType::get(op->getContext(), 32));
          auto constant = args[0].getDefiningOp<arith::ConstantOp>();
          auto v = constant ? dyn_cast<IntegerAttr>(constant.getValue()) : IntegerAttr();
          need(v && v.getType().isInteger(32) && !v.getValue().isNegative(), op, "full extra must be a nonnegative i32 constant");
        }
      } else if ((name == "peek" || name == "read") && r.kind() == "in") {
        results.push_back(t); cppMethod = name == "peek" ? "Peek" : "Read"; readOnly = name == "peek";
      } else if (name == "pop" && r.kind() == "in") cppMethod = "Pop";
      else if (name == "write" && r.kind() == "out") { inputs.push_back(t); cppMethod = "Write"; }
      else need(false, op, "unknown method or incorrect queue direction: " + name);
    }
  }
  need(TypeRange(args.getTypes()) == TypeRange(inputs) && TypeRange(op->getResultTypes()) == TypeRange(results), op, "call signature mismatch");
  need(!ro || readOnly, op, "const method cannot perform a mutating call");
  std::string expr = receiver + cppMethod + "(";
  for (size_t i = 0; i < args.size(); ++i) { if (i) expr += ", "; expr += value(args[i], op); }
  expression(op, expr + ")", indent);
}
void BodyEmitter::block(Block &block, unsigned indent, ArrayRef<std::string> yields) {
  for (auto &operation : block) {
    auto *op = &operation;
    if (isa<CallOp>(op)) { call(op, indent); continue; }
    if (auto c = dyn_cast<arith::ConstantOp>(op)) {
      auto v = dyn_cast<IntegerAttr>(c.getValue());
      need(v && scalar(v.getType()), op, "only i1/i32/i64 constants are supported");
      attributes(op, {"value"});
      expression(op, integer(v), indent); continue;
    }
    if (auto branch = dyn_cast<scf::IfOp>(op)) {
      attributes(op, {});
      SmallVector<std::string> names;
      for (auto result : op->getResults()) {
        need(scalar(result.getType()), op, "if results must be scalar");
        auto n = define(result); line(indent, cppScalar(result.getType()) + " " + n + ";"); names.push_back(n);
      }
      line(indent, "if (" + value(branch.getCondition(), op) + ") {");
      this->block(branch.getThenRegion().front(), indent + 1, names);
      if (!branch.getElseRegion().empty()) {
        line(indent, "} else {"); this->block(branch.getElseRegion().front(), indent + 1, names);
      }
      line(indent, "}"); continue;
    }
    if (isa<scf::YieldOp>(op)) {
      attributes(op, {});
      need(op->getNumOperands() == yields.size(), op, "yield result mismatch");
      for (size_t i = 0; i < yields.size(); ++i) line(indent, yields[i] + " = " + value(op->getOperand(i), op) + ";");
      continue;
    }
    if (isa<ReturnOp>(op)) {
      attributes(op, {});
      need(method && op->getParentOp() == method, op, "return must terminate a method body");
      auto ft = cast<FunctionType>(method->getAttrOfType<TypeAttr>("function_type").getValue());
      need(TypeRange(op->getOperandTypes()) == TypeRange(ft.getResults()), op, "method return type mismatch");
      line(indent, op->getNumOperands() ? "return " + value(op->getOperand(0), op) + ";" : "return;"); continue;
    }
    if (isa<ProgressOp, TerminateOp>(op)) {
      need(!ro, op, "const method cannot mark progress or terminate");
      if (isa<ProgressOp>(op)) {
        attributes(op, {});
        // Methods may execute on several caller threads. Keep diagnostic
        // counters local to owner Work; do not introduce shared method state.
        if (!method) line(indent, "++gfir_progress_events_;");
        auto sim = "gfir_sim" + std::to_string(next++);
        line(indent, "auto* " + sim + " = GetSim();");
        line(indent, sim + "->MarkProgress();");
        line(indent, "if (" + sim + "->GetLogger().Level() == gfsim::LogLevel::Debug)");
        line(indent + 1, sim + "->GetLogger().Debug(Name(), \"work\") << \"progress event\";");
      } else {
        attributes(op, {"reason"});
        auto reason = str(op, "reason");
        line(indent, "Log().Info(Name(), \"work\") << " + quote(reason) + ";");
        line(indent, "GetSim()->RequestTerminate(" + quote(reason) + ");");
      }
      continue;
    }
    auto name = op->getName().getStringRef();
    bool binary = name == "arith.addi" || name == "arith.subi" || name == "arith.andi" || name == "arith.ori" || name == "arith.xori";
    if (binary || isa<arith::CmpIOp>(op)) {
      attributes(op, {"predicate", "overflowFlags"});
      auto t = op->getOperand(0).getType();
      need(scalar(t), op, "unsupported integer type");
      auto a = value(op->getOperand(0), op), b = value(op->getOperand(1), op);
      std::string sign;
      if (auto cmp = dyn_cast<arith::CmpIOp>(op)) {
        using P = arith::CmpIPredicate;
        auto pred = cmp.getPredicate();
        bool signedCompare = pred == P::slt || pred == P::sle || pred == P::sgt || pred == P::sge;
        if (signedCompare) {
          auto width = cast<IntegerType>(t).getWidth();
          std::string mask = width == 1 ? "true" : "(" + cppScalar(t) + "(1) << " + std::to_string(width - 1) + ")";
          a = "(" + a + " ^ " + mask + ")"; b = "(" + b + " ^ " + mask + ")";
        }
        switch (pred) {
        case P::eq: sign = "=="; break; case P::ne: sign = "!="; break;
        case P::slt: case P::ult: sign = "<"; break; case P::sle: case P::ule: sign = "<="; break;
        case P::sgt: case P::ugt: sign = ">"; break; case P::sge: case P::uge: sign = ">="; break;
        }
      } else {
        if (name == "arith.addi" || name == "arith.subi") {
          need(!t.isInteger(1), op, "i1 add/sub is not supported");
          auto overflow = cast<arith::ArithIntegerOverflowFlagsInterface>(op).getOverflowAttr().getValue();
          need(overflow == arith::IntegerOverflowFlags::none, op, "overflow flags are not supported");
        }
        sign = name == "arith.addi" ? "+" : name == "arith.subi" ? "-" : name == "arith.andi" ? "&" : name == "arith.ori" ? "|" : "^";
      }
      expression(op, "(" + a + " " + sign + " " + b + ")", indent); continue;
    }
    need(false, op, "unsupported operation in GFIR behavior: " + name);
  }
}
std::string params(Module &m, bool refs) {
  std::string out;
  for (auto &p : m.ports) if ((cast<ResourceType>(element(p.type)).kind() == "module") == refs) {
    if (!out.empty()) out += ", "; out += cppType(p.type) + " port_" + p.name;
  }
  return out;
}
std::string methodSignature(Operation *method, StringRef qualifier = {}) {
  auto ft = cast<FunctionType>(method->getAttrOfType<TypeAttr>("function_type").getValue());
  std::string s = ft.getNumResults() ? cppScalar(ft.getResult(0)) : "void";
  bool pure = method->hasAttr("const");
  method->walk([&](Operation *op) { if (isa<CallOp>(op)) pure = false; });
  if (pure) s = "PURE " + s;
  s += " " + qualifier.str() + str(method, "sym_name").str() + "(";
  for (unsigned i = 0; i < ft.getNumInputs(); ++i) {
    if (i) s += ", "; s += cppScalar(ft.getInput(i)) + " arg" + std::to_string(i);
  }
  return s + ")" + (method->hasAttr("const") ? " const" : "");
}
std::string readFile(StringRef path) {
  auto buffer = llvm::MemoryBuffer::getFile(path);
  if (!buffer) throw std::runtime_error("cannot read " + path.str() + ": " + buffer.getError().message());
  return buffer.get()->getBuffer().str();
}
std::string expand(std::string text, const std::map<std::string, std::string> &vars) {
  for (auto &var : vars) {
    std::string marker = "@" + var.first + "@";
    size_t pos = 0;
    while ((pos = text.find(marker, pos)) != std::string::npos) { text.replace(pos, marker.size(), var.second); pos += var.second.size(); }
  }
  return text;
}
std::map<std::string, std::string> generate(Model &model, Module &m) {
  std::map<std::string, std::string> vars;
  vars["MODULE_NAME"] = m.name;
  auto ctorParams = params(m, false);
  for (auto *param : m.parameters) {
    if (!ctorParams.empty()) ctorParams += ", ";
    ctorParams += cppScalar(declaredType(param)) + " config_" + str(param, "sym_name").str();
  }
  vars["CTOR_PARAMS"] = ctorParams.empty() ? "" : ", " + ctorParams;
  vars["REF_PARAMS"] = params(m, true);
  std::ostringstream declarations, init, ctor, prepare, connect, bind, methods, xfer, reset, report, doc, requiredRefs;
  int64_t capacity = 0;
  for (auto *q : m.queues) capacity += count(q);
  for (auto *i : m.instances) capacity += count(i);
  vars["CAPACITY"] = std::to_string(capacity);
  for (auto &p : m.ports) {
    auto r = cast<ResourceType>(element(p.type));
    declarations << "    " << (r.kind() == "in" ? "INPUT " : r.kind() == "out" ? "OUTPUT " : "") << cppType(p.type) << " " << field(p.name) << "{};\n";
    auto &body = r.kind() == "module" ? bind : ctor;
    auto fn = r.kind() == "module" ? "BindModule" : r.kind() == "in" ? "BindInput" : "BindOutput";
    for (int64_t j = 0; j < count(p.type); ++j) {
      auto suffix = isa<ArrayType>(p.type) ? "[" + std::to_string(j) + "]" : "";
      body << "    " << field(p.name) << suffix << " = " << fn << "(port_" << p.name << suffix << ");\n";
      if (r.kind() == "module") requiredRefs << "    GFSIM_ASSERT(" << field(p.name) << suffix << " != nullptr) << " << quote("unbound module reference: " + p.name) << ";\n";
    }
    doc << "- `" << p.name << "`: `" << cppType(p.type) << "`, " << r.kind().str() << ".\n";
  }
  for (auto *param : m.parameters) {
    auto n = str(param, "sym_name");
    declarations << "    const " << cppScalar(declaredType(param)) << " " << field(n) << ";\n";
    init << ",\n      " << field(n) << "(config_" << n.str() << ")";
    doc << "- Parameter `" << n.str() << "`: immutable scalar constructor configuration.\n";
  }
  for (auto *state : m.states) {
    auto type = "gfsim::SimState<" + cppScalar(declaredType(state)) + ">";
    bool array = state->hasAttr("size");
    declarations << "    " << (array ? "std::array<" + type + ", " + std::to_string(count(state)) + ">" : type) << " " << field(str(state, "sym_name")) << ";\n";
    init << ",\n      " << field(str(state, "sym_name")) << (array ? "{{" : "(");
    for (int64_t j = 0; j < count(state); ++j) {
      auto n = objectName(state, j);
      if (j) init << ", ";
      if (array) init << "{";
      init << "name + " << quote("." + n) << ", " << integer(state->getAttrOfType<IntegerAttr>("initial"));
      if (array) init << "}";
      auto e = item(state, j);
      prepare << "    " << e << ".Build();\n";
      xfer << "    " << e << ".Xfer();\n";
      reset << "    " << e << ".Reset();\n";
      report << "    " << e << ".ReportStat();\n";
    }
    init << (array ? "}}" : ")");
    doc << "- State `" << str(state, "sym_name").str() << "`: " << count(state) << " independent field(s), initial `" << integer(state->getAttrOfType<IntegerAttr>("initial")) << "`.\n";
  }
  std::ostringstream accessors;
  for (auto *queue : m.queues) {
    Type t = ResourceType::queue(declaredType(queue), "in");
    if (queue->hasAttr("size")) t = ArrayType::get(count(queue), t);
    declarations << "    INNER " << cppType(t) << " " << field(str(queue, "sym_name")) << "{};\n";
    accessors << "    " << (isa<ArrayType>(t) ? "const " + cppType(t) + "&" : cppType(t)) << " gfir_get_" << str(queue, "sym_name").str() << "() const { return " << field(str(queue, "sym_name")) << "; }\n";
    for (int64_t j = 0; j < count(queue); ++j) {
      auto e = item(queue, j);
      prepare << "    " << e << " = AddInnerQueue(std::make_shared<gfsim::SimQueue<" << cppScalar(declaredType(queue)) << ">>(" << quote(objectName(queue, j)) << "));\n"
              << "    " << e << "->InitMaxSize(" << number(queue, "capacity", 0) << ");\n"
              << "    " << e << "->Setlatency(" << number(queue, "latency", 1) << ");\n";
    }
    doc << "- Queue `" << str(queue, "sym_name").str() << "`: " << count(queue) << " element(s), capacity " << number(queue, "capacity", 0) << ", latency " << number(queue, "latency", 1) << " cycle(s).\n";
  }
  unsigned temp = 0;
  for (auto *instance : m.instances) {
    auto &child = model.target(instance);
    Type t = ResourceType::module(instance->getContext(), child.name);
    if (instance->hasAttr("size")) t = ArrayType::get(count(instance), t);
    declarations << "    " << cppType(t) << " " << field(str(instance, "sym_name")) << "{};\n";
    accessors << "    " << (isa<ArrayType>(t) ? "const " + cppType(t) + "&" : cppType(t)) << " gfir_get_" << str(instance, "sym_name").str() << "() const { return " << field(str(instance, "sym_name")) << "; }\n";
    for (int64_t j = 0; j < count(instance); ++j) {
      auto v = "child" + std::to_string(temp++);
      prepare << "    auto " << v << " = std::make_shared<" << child.name << ">(" << quote(objectName(instance, j));
      for (auto &p : child.ports) if (cast<ResourceType>(element(p.type)).kind() != "module")
        prepare << ", " << adapted(bound(model, m, instance, p, j), p.type);
      for (auto *param : child.parameters) {
        auto value = param->getAttrOfType<IntegerAttr>("initial");
        if (auto config = instance->getAttrOfType<DictionaryAttr>("parameters"))
          if (auto provided = config.getAs<IntegerAttr>(str(param, "sym_name"))) value = provided;
        prepare << ", " << integer(value);
      }
      prepare << ");\n    " << item(instance, j) << " = " << v << ".get();\n    AddSubmodule(" << v << ");\n"
              << "    " << v << "->gfir_prepare();\n";
      connect << "    " << item(instance, j) << "->gfir_bind_refs(";
      bool first = true;
      for (auto &p : child.ports) if (cast<ResourceType>(element(p.type)).kind() == "module") {
        if (!first) connect << ", "; first = false;
        connect << adapted(bound(model, m, instance, p, j), p.type);
      }
      connect << ");\n";
    }
    doc << "- Child `" << str(instance, "sym_name").str() << "`: " << count(instance) << " instance(s) of `" << child.name << "`.\n";
  }
  // Every sibling's references are bound before any child's recursive wiring.
  for (auto *instance : m.instances) for (int64_t j = 0; j < count(instance); ++j)
    connect << "    " << item(instance, j) << "->gfir_connect();\n";
  std::ostringstream methodDecls;
  for (auto *method : m.methods) {
    methodDecls << "    " << methodSignature(method) << ";\n";
    BodyEmitter emitter(model, m, method);
    emitter.block(method->getRegion(0).front(), 1);
    methods << methodSignature(method, m.name + "::") << "\n{\n" << emitter.out.str() << "}\n\n";
  }
  BodyEmitter work(model, m, nullptr);
  if (m.work) work.block(m.work->getRegion(0).front(), 1);
  std::string forwards, includes;
  for (auto &name : model.order) {
    forwards += "class " + name + ";\n";
    if (name != m.name) includes += "#include \"" + name + ".h\"\n";
  }
  vars["FORWARDS"] = forwards; vars["INCLUDES"] = includes;
  vars["MEMBERS"] = declarations.str(); vars["INITIALIZERS"] = init.str();
  vars["CONSTRUCTOR"] = ctor.str(); vars["PREPARE"] = prepare.str();
  vars["CONNECT"] = connect.str(); vars["BIND_REFS"] = bind.str();
  vars["REQUIRED_REFS"] = requiredRefs.str();
  vars["ACCESSORS"] = accessors.str(); vars["METHOD_DECLS"] = methodDecls.str();
  vars["METHODS"] = methods.str(); vars["WORK"] = work.out.str();
  // Static leaf modules have no children/queues to visit. Keep lifecycle
  // methods and their counters, but avoid the helpers' system lookups.
  vars["WORK_CHILDREN"] = m.instances.empty() ? "" : "    WorkChildren();\n";
  vars["ADVANCE_QUEUES"] = m.queues.empty() ? "" : "    AdvanceInnerQueues();\n";
  vars["XFER_CHILDREN"] = m.instances.empty() ? "" : "    XferChildren();\n";
  vars["XFER"] = xfer.str(); vars["RESET"] = reset.str(); vars["REPORT"] = report.str();
  vars["RESOURCES"] = doc.str();
  return vars;
}
} // namespace
LogicalResult emitCpp(mlir::ModuleOp ir, StringRef outputDir, StringRef templateDir) {
  try {
    Model model(ir);
    std::map<std::string, std::string> templates, files;
    for (auto ext : {"h", "cpp", "md"}) templates[ext] = readFile((templateDir + "/SimModule." + ext + ".in").str());
    std::ostringstream cmake;
    cmake << "# Generated GFIR model; include after defining the gfsim target.\nadd_library(gfir_generated_model STATIC\n";
    for (auto &name : model.order) {
      auto &m = model.modules.at(name);
      checkConnections(model, m);
      auto vars = generate(model, m);
      for (auto &t : templates) files[name + "." + t.first] = expand(t.second, vars);
      cmake << "    ${CMAKE_CURRENT_LIST_DIR}/" << name << ".cpp\n";
    }
    cmake << ")\ntarget_include_directories(gfir_generated_model PUBLIC ${CMAKE_CURRENT_LIST_DIR})\n"
          << "target_link_libraries(gfir_generated_model PUBLIC gfsim)\n"
          << "set_target_properties(gfir_generated_model PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)\n";
    files["model.cmake"] = cmake.str();
    // Resolve and emit in memory first so malformed IR does not leave partial files.
    if (auto ec = llvm::sys::fs::create_directories(outputDir)) throw std::runtime_error(ec.message());
    for (auto &file : files) {
      std::error_code ec;
      llvm::raw_fd_ostream stream((outputDir + "/" + file.first).str(), ec);
      if (ec) throw std::runtime_error(ec.message());
      stream << file.second; stream.close();
      if (stream.has_error()) throw std::runtime_error("cannot write " + file.first);
    }
    return success();
  } catch (InvalidIR &) { return failure(); }
    catch (const std::exception &e) { ir.emitError(e.what()); return failure(); }
}
} // namespace gfir
