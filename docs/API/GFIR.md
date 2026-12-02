# GFIR v0 编译器接口

[`tools/gfir`](../../tools/gfir/README.md) 提供 `GFIRDialect` 和 `gfir-translate`。编译器直接生成 GFSIM C++11；GFSIM 运行库的 API 和调度不变。

## 输入与输出

输入是 MLIR 文本，顶层包含若干 `gfir.module` 定义，可由内建 `module { ... }` 包裹。每个定义生成一个同名 C++ 类、一份头文件、实现文件和模块文档，以及汇总的 `model.cmake`。类位于 `gfir_model`，成员方法保留 GFIR 方法名。

```sh
build/gfir/gfir-translate tools/gfir/examples/pipeline.mlir -o build/generated-pipeline
build/gfir/gfir-translate tools/gfir/examples/pipeline.mlir --emit-mlir
```

`-o` 指定输出目录；生成时覆盖同名文件，不删除目录中的其他文件。输入的语义和连接检查通过后才写文件。`--emit-mlir` 仅解析、进行 MLIR 结构检查并打印，不执行 C++ 翻译检查。

## 声明与类型

| 声明或类型 | 含义 |
| --- | --- |
| `gfir.module @M(in %q: i32, out %r: i64, ref %bank: !gfir.module_ref<@Bank>) { ... }` | 静态模块类型，端口可为零个 |
| `gfir.state @value : i32 = 0` | 私有嵌入状态，必须有初值 |
| `gfir.param @x : i64 = 0` | 只读实例常量，具有默认值，不参与 Xfer/Reset |
| `gfir.queue @link : i32 {capacity = 2, latency = 1}` | 父模块拥有的物理队列；capacity 必需，latency 默认 1 |
| `gfir.instance @child of @M {q = @link, ...}` | 拥有的子模块和完整连接表 |
| `gfir.state @values[4] : i32 = 0` | 四个独立状态，分别初始化、提交和复位 |
| `gfir.queue @links[4] : i32 {capacity = 2}` | 四条独立物理队列 |
| `gfir.instance @banks[4] of @Bank {}` | 四个独立模块 |
| `!gfir.array<4 x T>` | 一维定长容器；用于状态、队列或模块集合的形状 |
| `!gfir.queue<i32, in>` / `!gfir.queue<i32, out>` | 模块体中 SSA 队列端口的实际类型 |
| `!gfir.module_ref<@Bank, const>` | const 非 owning 模块引用 |

端口 `in %inputs: !gfir.array<4 x i32>` 的实际 block argument 类型是 `!gfir.array<4 x !gfir.queue<i32, in>>`。数组形状固定、长度必须为正，不支持动态或多维数组。独立数据数组操作不在 v0 中。

值类型为 signless `i1/i32/i64`，对应 `bool/uint32_t/uint64_t`。支持常量、i32/i64 加减、整数位与或异或、全部整数比较 predicate、`scf.if` 与 `scf.yield`。有符号比较通过翻转符号位后比较，保留位模式；加减使用无符号运算。拒绝 overflow flags、其他类型和未实现的操作。

模块、接口和成员需要可用的 C++ 标识符。关键字、冲突的生命周期方法名、`gfir_` 前缀和保留的 `self` 成员名报错；不会静默生成含义不同的名字。

## Work、方法与统一调用

`gfir.work { ... }` 表达每拍主动逻辑，每个模块最多一个，可为空。没有 Work 的模块仍生成生命周期与子模块遍历。

`gfir.method @Get(...) -> i32 attributes {const} { ... }` 声明同步方法；参数和可选的单一结果均为标量。没有结果时省略箭头。方法必须以 `gfir.return` 或 `gfir.return %value : i32` 结束。

```mlir
// 独立示意片段：接收对象/下标的类型与方法实参分开。
%v = gfir.call @value::@read() : () -> i32
gfir.call @values[%i : i64]::@write(%v) : (i32) -> ()
%full = gfir.call %output::@full() : !gfir.queue<i32, out>, () -> i1
%v2 = gfir.call %bank::@Get() : !gfir.module_ref<@Bank>, () -> i32
%v3 = gfir.call @self::@Get() : () -> i32
```

| 接收对象 | 支持的方法 | C++ 映射 |
| --- | --- | --- |
| state | `read`, `write` | `Read`, `Write` |
| parameter | `read` | 读取 const 标量成员 |
| input queue | `empty`, `peek`, `read`, `pop` | `Empty`, `Peek`, `Read`, `Pop` |
| output queue | `full`, `write` | `Full`, `Write` |
| module reference | 目标声明的 `gfir.method` | 直接同步 C++ 成员调用 |
| `@self` | 当前模块声明的 `gfir.method` | `this->Method(...)`，无新增绑定或对象 |

`full` 无参或接收一个非负 i32 `arith.constant`，表示额外保留的槽位数。`queue.read` 取得队首并请求消费；`peek` 不消费；state read 只返回 current。后端不添加就绪条件、不补 pop，也不重排调用。

索引是 i32 或 i64 的无符号位模式。常量越界在翻译时拒绝；动态下标在数组访问之前用 `GFSIM_ASSERT` 检查。数组生成普通 `std::array`，模块和队列数组保存非 owning 指针；不会复制实际模块或队列。

const 引用只可调用 const 方法。const 方法允许纯计算、state read、队列 empty/full/peek 和 const 方法调用；禁止写状态、写队列、消费、进展或终止。调用不声明为 MLIR pure operation；工具不执行通用副作用优化。

`gfir.mark_progress` 显式调用 `MarkProgress()`；`gfir.request_terminate "reason"` 显式请求终止。直接出现在 Work 中的 progress 计入事件统计。方法中的 progress 不修改共享诊断计数器，避免为跨线程方法引入额外共享可写数据。

## 连接与构建

连接表的值为编译期路径：

| 写法 | 目标 |
| --- | --- |
| `bank = @bank` | 当前父模块拥有的实例 |
| `bank = @banks[1]` | 实例数组的固定元素 |
| `banks = @banks` | 等长引用集合 |
| `bank = %outside` | 当前父模块已绑定的模块接口 |
| `bank = @group::@nested` | 跨层级实例 |
| `bank = @self` | 当前父模块自身 |

实例可在连接表后通过属性覆盖目标模块的标量参数，例如：

```mlir
gfir.instance @bank of @Bank {} attributes {parameters = {tag = 17 : i32}}
```

目标必须声明同名同类型的 `gfir.param`；省略时使用声明的默认值。参数仅支持
i1/i32/i64 标量常量，实例数组的所有元素使用相同参数，不支持参数数组或表达式。
通过 `gfir.call @tag::@read() : () -> i32` 读取，不允许 write。参数生成 const
C++ 成员，不计入对象容量，也不参与状态提交或 Reset。模块定义不会因此复制。

实例数组的标量接口可以连接等长集合，按下标配对，例如 `gfir.instance @lanes[2] of @Lane {input = @links, bank = @banks}`。接口本身是数组时传入整个等长集合；不做广播、切片或运行时接线。

每条物理队列必须被当前 owner 的子模块连接到一个输入和一个输出。v0 不做父端口的逐层转接或跨 owner 队列接线。模块引用允许自身、循环和跨层级路径；跨根引用由手写入口绑定。

生成构造函数接收实例名、按声明顺序排列的队列端口、按声明顺序排列的标量参数，
最后为可选的 `SimSystem*`。生成的父模块自动填入参数覆盖值或默认值；手写 C++
直接构造带参数类时须传入这些标量。队列端口在构造时 `BindInput/BindOutput`。
模块引用统一延后到构建期绑定：

1. `gfir_prepare()` 设置精确对象容量，初始化嵌入状态，创建所有队列和子模块，递归准备实例。
2. `gfir_bind_refs(...)` 按接口声明顺序接收模块引用，并逐元素 `BindModule`。数组按值复制指针集合，成员保存固定生命周期的连接。
3. `gfir_connect()` 完成子模块的模块引用绑定，然后递归连接。
4. `Build()` 自动调用 prepare/connect，随后 `BuildInnerQueues/BuildChildren`。

普通生成父模块自动完成上述步骤。手写入口仅在根模块有 ref 接口或跨根引用时显式调用 `gfir_bind_refs`；若路径需要子实例，应先对相关根调用 `gfir_prepare()`。用生成的 `gfir_get_实例名()` 取得非 owning 实例指针或数组。所有连接必须在系统 Build 冻结前完成，不能在运行时改变。

Work 最后遍历子模块；Xfer 提交本地 state 后依次推进 owned queues、遍历子模块；Reset 复位状态和计数器后遍历队列和子模块；ReportStat 输出自 Reset 起的 Work 次数、直接 Work progress 次数并遍历子模块。对于静态无子模块或无 owned queue 的模块，省略相应 Work/Xfer 空遍历 helper。五个生命周期及计数器保留，不会自动调用目标模块的 method。

仅含标量计算、没有 `gfir.call` 的 const 方法在 C++ 中标记为空宏 `PURE`；这不添加 MLIR 优化 pass。progress 的 debug 日志只在 Debug 级别构造日志流，`MarkProgress()` 始终按 IR 执行。

## 检查范围

翻译器检查符号、类型、方法签名、const 契约、固定数组索引、实例接口、局部队列的唯一端点和所有权环。部分引用别名的最终身份、跨根引用是否属于同一系统、构建后绑定等沿用 GFSIM 的 Build/BindModule 检查。

事务就绪、消费次数、并发写冲突、进展事件的正确性属于模型/上层 IR 的责任；工具不做全程序证明。struct 消息、浮点、循环、动态拓扑、可选接口、外部 C++ 方法、memory 和 RID 恢复暂不支持。

[RuleIR](RuleIR.md) 提供可选的上层 rule/method guard 推导，转换结果是普通 GFIR；
GFIR 的直接调用与执行语义不变。

端到端测试使用[两个可执行输入](../../tools/gfir/examples/)、手写 SimTestbench、C++11 编译和实际模拟。它覆盖累加流水线、背压、同拍可见性、Reset、串并行逐拍结果、数组与模块引用、终止/死锁、DOT 和 queue trace；共享消息的指针身份测试继续留待 struct 支持。

[Calendar mesh](../../examples/calendar_mesh/README.md) 提供完整的 3×3 NoC 应用：24 条原生队列、显式全网预约检查和同步方法提交，以及独立的逐拍验证与性能测量。它完全使用现有 v0 操作。
