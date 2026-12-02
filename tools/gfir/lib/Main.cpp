#include "GFIR.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Parser/Parser.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/ToolOutputFile.h"
int main(int argc, char **argv) {
  llvm::InitLLVM init(argc, argv);
  llvm::cl::opt<std::string> input(llvm::cl::Positional, llvm::cl::Required, llvm::cl::desc("input.mlir"));
  llvm::cl::opt<std::string> output("o", llvm::cl::init("generated"), llvm::cl::desc("C++ output directory"));
  llvm::cl::opt<bool> print("emit-mlir", llvm::cl::desc("Parse and print MLIR to stdout"));
  llvm::cl::opt<std::string> templates("templates", llvm::cl::init(GFIR_TEMPLATE_DIR));
  llvm::cl::ParseCommandLineOptions(argc, argv, "GFIR to GFSIM C++11\n");
  mlir::DialectRegistry registry;
  registry.insert<gfir::GFIRDialect, mlir::arith::ArithDialect, mlir::scf::SCFDialect>();
  mlir::MLIRContext ctx(registry);
  auto ir = mlir::parseSourceFile<mlir::ModuleOp>(input, &ctx);
  if (!ir) return 1;
  if (print) { ir->print(llvm::outs()); llvm::outs() << "\n"; return 0; }
  return mlir::failed(gfir::emitCpp(*ir, output, templates));
}
