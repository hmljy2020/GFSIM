# RuleIR 首版接口

RuleIR 为 GFIR 增加带 guard 的 method 和 rule。`ruleir-translate` 将其转换为
普通 GFIR，再由 `gfir-translate` 生成 GFSIM C++11。编译器与现有 GFIR 工具一起
构建，运行库没有新增调度器或事务对象。

## 构建与运行

```sh
cmake -S tools/gfir -B build/gfir -DMLIR_DIR=/path/to/llvm/lib/cmake/mlir
cmake --build build/gfir -j4
build/gfir/ruleir-translate tools/gfir/examples/ruleir/pipeline.mlir -o build/rules.gfir.mlir
build/gfir/gfir-translate build/rules.gfir.mlir -o build/rules-generated
ctest --test-dir build/gfir --output-on-failure
```

`ruleir-translate input.mlir` 默认将 GFIR 输出到 stdout；`-o FILE` 写入指定文件。
`--emit-mlir` 只解析并打印 RuleIR，可用于打印后重读。结构、连接和底层调用的
完整 GFIR 验证仍由后续 `gfir-translate` 完成。

完整可运行输入为 [pipeline.mlir](../../tools/gfir/examples/ruleir/pipeline.mlir)。
端到端测试生成并编译模型，运行背压流水线和实例数组用例，生成输出位于
`build/gfir/ruleir-e2e/`，其中 `pipeline.mlir` 是转换结果，`generated/` 是 C++。

## 声明与调用

只新增三个 operation：`ruleir.method`、`ruleir.rule`、`ruleir.guard`。
模块、实例、state、队列、数组、类型、调用和 return 沿用 [GFIR](GFIR.md)。
`gfir.param` 及实例的 `parameters` 属性可为复用的模块定义提供只读坐标等配置；
参数 read 没有阻塞条件，guard 可以直接使用它。
以下为行为片段，`%output` 和 `@enabled` 由所在模块声明。

```mlir
ruleir.method @Put(%value: i32) -> i32 {
  ruleir.guard {
    %enabled = gfir.call @enabled::@read() : () -> i1
    gfir.return %enabled : i1
  }
  gfir.call %output::@write(%value) : !gfir.queue<i32, out>, (i32) -> ()
  gfir.return %value : i32
}

ruleir.rule @Send(%value: i32) {
  %result = gfir.call @self::@Put(%value) : (i32) -> i32
  gfir.mark_progress
  gfir.return
}

gfir.work {
  %value = arith.constant 7 : i32
  %fired = gfir.call @self::@Send(%value) : (i32) -> i1
}
```

method 的参数和可选的单一返回值支持 i1/i32/i64。只读方法使用
`attributes {const}`。rule 接收同样的标量参数，声明不写返回类型，体末尾使用
无值 `gfir.return`；调用 rule 返回 i1，表示本次是否执行。

guard 可省略，省略表示显式条件为 true。有 guard 时，将它放在 method/rule
体的第一项，使用 `gfir.return %condition : i1` 结束。guard 可引用方法参数和
模块资源，其内部 SSA 值不直接导出给执行体。

module 引用调用仍为 `gfir.call %target::@Method(...)`；数组下标仍附在接收对象上。
本模块调用使用 `gfir.call @self::@Method(...)`，生成 `this->Method(...)`。
这是普通本地调用，不创建额外引用、绑定、对象或调度任务。

rule 仅从 `gfir.work` 调用，不自动执行，也不在 rule 内调用其他 rule。
rule/method 内的模块调用必须指向 `ruleir.method`，以便推导其完整条件。
原有 `gfir.method` 可作为独立、显式管理条件的接口保留，例如示例中的观测 getter。
work 不直接调用未检查的 `ruleir.method`。

## 分层 guard 与执行体

名为 `Put` 的 method 生成 `Put_guard` 和 `Put_body`；名为 `Send` 的 rule 生成
`Send_guard`、`Send_body` 和 `Send`。这些名字不能与已有模块成员冲突。

guard 返回 i1，声明为 const；method body 保留业务返回值和原 const 属性。
rule 的尝试入口等价于：先调用 `Send_guard`，若为真则调用 `Send_body`，返回 fire。
body 只供已经检查的调用链执行，手写接入方也应遵守该契约。

每层 guard 只调用直接子 method 的 guard。对于
`Advance → Process → Relay.Forward → Writer.Put`，Advance_guard 调用
Process_guard，后者调用 Forward_guard，再由 Forward_guard 调用 Put_guard。
执行函数沿同样层级调用 body，不重新逐个检查并跳过。不会把深层 guard 全部
展开进 rule，也不把函数调用变成模块实例或队列通信。

有效 guard 包括显式条件和执行路径中各调用的前提：peek/pop 要求非空，write
要求非满；state.read/write 和 empty/full 查询本身没有默认阻塞条件。输入未就绪
时不执行 peek。分支只检查选中侧，支持带标量结果的 `scf.if`。

guard 计算只复制其需要的值；只读 method 返回值可以用于后续参数或条件。
有副作用 method 的返回值可以在执行体继续使用，例如写入 state；若该结果又被
用于后续 method 的参数或分支条件，首版拒绝，要求拆出 const 查询方法。
guard 不执行写入、消费、progress 或终止请求。首版使用 peek/write/pop，不接收
消费型 queue.read。

## 资源与调度边界

首版要求同一 rule 的每条执行路径对同一物理队列最多写一次、消费一次，输出
写入在消费之前。转换器沿调用路径检查明显的重复访问，互斥分支分别检查后合并；
动态数组元素使用保守路径标记。没有增加通用别名分析、跨 rule 冲突证明或仲裁。
复杂绑定导致的同一物理资源别名、多个 rule 同拍重复消费、并发写状态，以及检查
与执行之间的外部干扰，仍由模型保证不发生。单独相与多个 guard 不能预留多个槽位。

work 按写出的顺序尝试 rule，每次检查后立即执行。本实现不支持递归调用、一般
循环或嵌套 rule。队列方法、算术类型与操作的最终支持范围沿用 GFIR 后端。

state.write 仍只写 pending，后续 read 返回 current；消费在 Xfer 才释放容量。
不要依赖前一次 write 后变化的 Full 结果来决定同一 rule 的执行路径，转换器对
同一路径上的直接情况报错；它不证明复杂别名下的条件稳定性。生成模型沿用
GFSIM 的 Work/Xfer 屏障、queue ownership 和模块引用规则，运行时断言继续保留。

实现取舍见 [0031](../decisions/0031-ruleir-v0-implementation.md)，完整设计背景见
[0030](../decisions/0030-ruleir-guard-design.md)。

[普通 Mesh 示例](../../examples/mesh/ruleir/README.md)将 40 个节点建模为三种
实际端口数量的 Router 实例，每个输出独立尝试一个 rule，支持同拍多输出转发。
