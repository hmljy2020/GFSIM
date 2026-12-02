# GFIR v0

GFIR 是生成 GFSIM C++11 模型的 MLIR dialect。上层已经给出的就绪条件、控制流和调用顺序会直接翻译；后端生成类、静态连接和五个生命周期方法。

GFIR 实现包含 dialect、直接 C++ emitter 和命令行工具。使用 MLIR 自己的 SSA、类型、`arith` 和 `scf.if`，没有另写文本 DSL。上层 RuleIR 另行推导 guard 并转换为 GFIR，GFIR 后端继续直接执行已明确的逻辑。

## 构建和运行

编译器独立构建，需要 LLVM/MLIR 开发包和支持 C++17 的兼容编译器；当前使用 MLIR 22 验证。GFSIM 库和生成模型保持 C++11，不需要链接 MLIR。

```sh
cmake -S tools/gfir -B build/gfir -DMLIR_DIR=/path/to/llvm/lib/cmake/mlir
cmake --build build/gfir -j 4
build/gfir/gfir-translate tools/gfir/examples/pipeline.mlir -o build/generated-pipeline
ctest --test-dir build/gfir --output-on-failure
```

根据 LLVM 安装环境，可用 `CMAKE_C_COMPILER`、`CMAKE_CXX_COMPILER` 指定兼容工具链。输出目录包含每个模块的 `.h`、`.cpp`、`.md`，以及 `model.cmake`。生成的类位于 `gfir_model` 命名空间；文件与类名沿用模块符号。

在已有 `gfsim` target 的 CMake 工程中接入：

```cmake
include("${CMAKE_CURRENT_SOURCE_DIR}/generated-pipeline/model.cmake")
target_link_libraries(my_application PRIVATE gfir_generated_model)
```

入口和 SimTestbench 手写。完整参考是 [PipelineBench](tests/PipelineBench.cpp) 和[运行入口](tests/main.cpp)。`ctest` 会在自己的构建目录完成解析、打印后重读、生成、C++11 编译和模拟，也检查少量错误输入；不需要先构建根目录的示例。

## 语法

完整可运行输入：

- [pipeline.mlir](examples/pipeline.mlir)：`1/2/3 → 1/3/6`，显式就绪条件、跨模块 Get/Set、背压、state 数组和 queue read。
- [containers.mlir](examples/containers.mlir)：数组端口、实例数组、动态下标、const 引用、循环/自身/跨层级引用、整数运算和终止。

统一调用的可执行写法：

```mlir
// 下列是行为片段；变量和接口由所在 module/method 定义。
%old = gfir.call @values[%i : i32]::@read() : () -> i32
gfir.call @values[%i : i32]::@write(%next) : (i32) -> ()
%empty = gfir.call %input::@empty() : !gfir.queue<i32, in>, () -> i1
%v = gfir.call %banks[%i : i32]::@Get() : !gfir.array<2 x !gfir.module_ref<@Cell, const>>, () -> i32
```

SSA 接收对象的类型写在方法签名前，下标的类型写在方括号中。局部 state 用符号解析，不重复写接收对象类型。下标、接收对象和方法实参各有独立编码；数组没有额外 get/set 操作。

`--emit-mlir` 解析并打印规范文本，可用于上层调试；完整 GFIR 语义与连接检查在 C++ 翻译时执行。`--templates DIR` 可以指定模板目录，默认使用本工具随附的模板。

更完整的接口和限制见 [GFIR API](../../docs/API/GFIR.md)，设计依据见 [0024](../../docs/decisions/0024-gfir-v0-design.md)。

## 上层 RuleIR

同一构建还提供 `ruleir-translate`。它增加显式 rule、method 和 guard，保留逐层
guard 调用，再生成 `if fire` 包围的执行逻辑。

```sh
build/gfir/ruleir-translate tools/gfir/examples/ruleir/pipeline.mlir -o build/rules.gfir.mlir
build/gfir/gfir-translate build/rules.gfir.mlir -o build/rules-generated
```

只新增三个 operation，结构、数组和调用沿用 GFIR。完整语法与首版限制见
[RuleIR API](../../docs/API/RuleIR.md)，示例见 [ruleir/pipeline.mlir](examples/ruleir/pipeline.mlir)。
`ruleir_end_to_end` 测试完成转换、C++11 编译、嵌套方法、背压、返回值和实例数组仿真。
