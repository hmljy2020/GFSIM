#include "RuleIR.h"
#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Parser/Parser.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/ToolOutputFile.h"
#include "llvm/Support/FileSystem.h"

int main(int argc, char **argv) {
  llvm::InitLLVM init(argc, argv);
  llvm::cl::opt<std::string> input(llvm::cl::Positional, llvm::cl::Required);
  llvm::cl::opt<std::string> output("o", llvm::cl::init("-"), llvm::cl::desc("GFIR output file"));
  llvm::cl::opt<bool> print("emit-mlir", llvm::cl::desc("Print RuleIR without lowering"));
  llvm::cl::ParseCommandLineOptions(argc, argv, "RuleIR to GFIR\n");
  mlir::DialectRegistry registry;
  registry.insert<gfir::GFIRDialect, ruleir::RuleIRDialect,
                  mlir::arith::ArithDialect, mlir::scf::SCFDialect>();
  mlir::MLIRContext ctx(registry);
  auto ir = mlir::parseSourceFile<mlir::ModuleOp>(input, &ctx);
  if (!ir || (!print && mlir::failed(ruleir::lowerToGFIR(*ir))) ||
      mlir::failed(mlir::verify(*ir))) return 1;
  std::error_code error;
  llvm::ToolOutputFile file(output, error, llvm::sys::fs::OF_Text);
  if (error) { llvm::errs() << error.message() << '\n'; return 1; }
  ir->print(file.os()); file.os() << '\n'; file.keep();
  return 0;
}
