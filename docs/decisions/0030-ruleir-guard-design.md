# 0030：RuleIR 的 rule 与分层 method guard

状态：设计方案；轻量首版已实现，具体语法与检查范围见
[0031 实现决策](0031-ruleir-v0-implementation.md)及 [RuleIR API](../API/RuleIR.md)。
日期：2026-12-02。

## 目标与分层

在 GFIR 上增加一层显式表达 rule、method 和 guard 的 IR。method 声明调用条件，
编译器沿 method 调用关系推导有效 guard；rule 在全部条件满足后执行完整事务。
lowering 生成普通 GFIR 方法、显式条件计算和 `scf.if`，GFIR 本身不推导就绪条件。

沿用现有模块类型声明、实例化、module 引用、队列连接、state 和定长数组容器。
同一模块类型可以实例化多次；数组只组织对象，不增加访问或调度语义。调用仍通过
接收对象与方法名表达，lower 到 `gfir.call`，不引入运行时动态分派。

本文中的 `ruleir.*`、`*_guard`、`*_body` 和代码块均为语义示意；可执行语法以
RuleIR API 为准。底层接口见 [GFIR API](../API/GFIR.md)和
[GFIR v0 设计](0024-gfir-v0-design.md)。

## method 与 rule

method 包含名称、标量参数、可选的单一标量返回值、显式 guard 和执行体。
guard 省略时为 `true`；执行体可以调用本模块或其他模块的 method。
返回值是业务计算结果，guard 是调用前提，二者独立。

区分两种条件：用户声明的 guard 表达业务约束；有效 guard 还包含方法体内实际
执行路径上的调用前提。用户不必重复声明被调 method 或基础组件已经提供的条件。

rule 是模块内可声明、可调用的命名事务入口，包含参数、可选的显式条件和执行体。
首版无业务返回值，调用结果为 `fired`。rule 声明不导致自动执行，`work` 显式
安排 rule 调用；rule 内复用行为通过 method，首版不嵌套调用其他 rule。

一次 rule 尝试先检查所有前提。失败时，不产生队列写入、消费、状态写入、progress
或终止请求；成功时，执行全部选中的操作。这里的原子性指接纳条件上的全有或全无，
不提供异常回滚、锁或并发事务机制。

```text
method Put(value: i32) -> i32
    guard:
        enabled.read()
    body:
        output.write(value)
        return value

rule Forward()
    body:
        value = input.peek()
        target.Put(value)
        input.pop()

work:
    fired = invoke Forward()
```

`Put` 的有效 guard 为 enabled 且 output 有空间；`Forward` 还要求 input 非空，
以及本次消费符合每拍至多一次的限制。

## guard 函数保留调用层级

每个 method 生成独立的 guard 计算函数和执行函数。**每层 guard 只调用直接
被调用 method 的 guard，更深的条件由子 method 的 guard 继续检查。** 不要求
把全部后代条件展开到 rule，也不要求内联 method 执行体。

对于 `R → A.run → B.send → queue.write`，逻辑结构为：

```text
B.send_guard(args):
    return B自身条件 && queue.write_guard(...)

A.run_guard(args):
    return A自身条件 && B.send_guard(...)

R_guard(args):
    return R自身条件 && A.run_guard(...)

R(args):
    fire = R_guard(args)
    if fire:
        A.run_body(args)
    return fire

A.run_body(args):
    B.send_body(...)

B.send_body(args):
    queue.write(...)
```

内建 `queue.write_guard` 可直接展开为 `!queue.full()`，不要求为基础组件增加
真实成员函数。生成的模块 guard 返回 i1，body 保留原 method 的参数和业务结果。

编译期按调用图自底向上构造条件及资源摘要；运行时仍按直接调用关系计算 guard。
实例和实参逐层代入，不能混淆同一类型的不同实例。模块引用图允许成环，method
调用图首版不允许递归，包括直接递归和间接递归。

## method 调用的保护语义

上层 method 调用隐含要求 guard 成立，这个要求传播到所属 rule。执行阶段直接
调用 body，不在每个 body 入口重新检查 guard 并独立跳过。否则可能前一调用
已经消费或写入，后一调用却失败，造成部分执行。

检查和执行在同一调用线程连续完成，中间不插入其他 rule，也不跨 Work/Xfer
边界。生成的 body 只供已完成检查的执行链使用；原有 GFSIM 运行时断言仍保留。
独立的 `try_call` 包装接口留待后续，它需要同时表达是否执行以及有效业务返回值。

## 条件分支与参数计算

guard 必须无副作用，可以读取 state current、查询队列，以及在非空前提下 peek。
禁止通过 write、pop、消费型 read 或其他副作用来计算 guard。guard 中调用的
只读 method 也有调用前提，必须先满足这些前提，再使用其返回值。

对于 `if select: a.Put(value) else: b.Put(value)`，只检查选中分支：
`select ? a.Put_guard(value) : b.Put_guard(value)`。不能无条件要求两侧同时就绪。

下游 guard 若依赖输入值，必须先满足读取前提。例如 Forward 的分层检查可以是：

```text
Forward_guard():
    if input.empty():
        return false
    value = input.peek()
    return target.Put_guard(value)

Forward_body():
    value = input.peek()
    target.Put_body(value)
    input.pop()
```

每拍消费唯一性在这个示意之外由静态检查保证。检查阶段的 peek 不消费输入；
在合法、无干扰的执行链中可以在 body 再读稳定的队首。逻辑上的总 guard 允许
由嵌套条件计算组成，不能把所有读取提前到一个无保护的布尔表达式中。

若后续 guard 使用一个有副作用 method 的返回值，只有编译器能够提取等价、
无副作用且安全的结果计算时才能支持；首版不能证明时拒绝。检查和执行使用的
分支及参数必须一致，不能因前面的写入改变 Full 查询而走到未检查的分支。
首版拒绝无法证明稳定的情况，不引入运行时事务计划对象或回滚。

## 基础组件与资源限制

基础组件由内建方法表提供默认条件和资源效果，用户无需为每个队列手写 guard。

| 操作 | 默认前提 | 效果 |
| --- | --- | --- |
| state.read | true | 读取 current |
| state.write | true | 写 pending |
| queue.empty/full | true | 查询状态与容量 |
| queue.peek | 非空 | 观察队首 |
| queue.pop | 非空且本拍尚未消费 | 请求消费 |
| queue.write | 有足够空间 | 暂存输出 |

当前 GFIR 没有队列“本拍已消费”的查询。首版通过全调用路径的静态检查排除
重复消费，不能用非空替代这一约束。优先使用 peek/write/pop；消费型 queue.read
首版暂不纳入 RuleIR，以后可考虑拆成受保护的 peek 与执行阶段消费。

仅有独立布尔 guard 不能解决资源累加：两个子 method 若都写同一物理队列，
各自检查一个空位无法保证总共两个空位。因此编译器仍须形成资源效果摘要，
解析实例绑定与别名，在整个 rule 范围检查实际执行路径的资源访问。

首版限制每个 rule 每条路径对同一物理队列最多写一次、消费一次，允许多次只读
观察；互斥分支中的操作不算同时发生。无法证明互斥或资源不同的别名访问先拒绝。
以后支持多次写入时，再汇总需求 N 并检查 `full(N - 1)`，不能简单相与 N 个 guard。

rule 按 work 的显式顺序逐个尝试，每次重新检查并立即执行。跨 rule 可能发生的
同拍重复消费和状态写冲突首版保守拒绝，除非能够证明互斥；同一输出的顺序写入
可利用已更新的容量重新检查。检查范围包含子模块 Work、跨模块 method 及所有
调用入口，不能仅检查一个局部函数。首版不推导多线程调度，也不自动插入仲裁。

## lowering 与周期语义

| RuleIR 概念 | GFIR 表达 |
| --- | --- |
| method 有效 guard | 返回 i1 的 const gfir.method |
| method 执行体 | 保留参数和可选返回值的 gfir.method |
| rule guard | 返回 i1 的 const gfir.method |
| rule 尝试入口 | 调用 guard、scf.if 执行 body、返回 fired 的 gfir.method |
| 方法调用 | gfir.call |
| work 中尝试 rule | 显式 gfir.call |

guard 是无副作用但可以读状态的函数，不因此成为不读内存的纯计算函数。遵守
当前 GFIR const 验证与优化边界，不将它的所有调用标为 MLIR pure。

所有检查和执行都发生在 Work 及其同步调用链中。state.write 只写 pending，
后续 state.read 仍读 current；owner 在 Xfer 提交。Pop 不在 Work 释放容量，
本拍 Write 不立即成为可读输入。检查阶段不推进队列或提交状态。

执行体保持显式调用关系和可验证的副作用顺序，输出写入后再消费输入；无法
满足该顺序的组合首版拒绝，不依靠 GFIR 后端修复。既有端点权限、BindModule、
对象所有权和两道阶段屏障保持不变。progress 仍表达实际有用工作，不能仅因
一个空 rule 的 guard 为 true 就计为进展。

## 首版范围与验证要求

首版支持静态拓扑、标量值、显式 guard、有限的非递归 method 调用链和 if。
暂不支持一般循环、rule 嵌套、自动仲裁、异常回滚、并行调度推导和资源多写合并。
独立 guard/body 的具体符号命名、MLIR region 语法和诊断格式留给实现阶段。

实现时至少验证以下场景，并将生成 GFIR 编译为 C++11 后逐拍仿真：

- 三层以上 method 嵌套，生成的 guard 只调用直接子 guard；深层阻塞时整个 rule 无副作用。
- 带参数和返回值的方法；参数逐层传递；同类型不同实例及资源别名的正确解析。
- 输入为空时不 peek；数据相关 guard；未选分支阻塞不影响选中分支。
- 输出满时输入不消费，状态与输出保持不变；恢复空间后完整执行一次。
- 重复消费、多次写同一队列、递归、含副作用的 guard 和无法安全计算的条件报错。
- 多 rule 的顺序容量检查与冲突诊断；同拍读旧 state、延迟释放容量、队列延迟不变。
- Reset 重放、正常终止、无进展死锁，以及 staged/visible 的逐拍 trace 对照。

本设计独立于[稀疏激活调度预想](0029-sparse-activation-scheduling-proposal.md)。
guard 与资源摘要将来可提供依赖信息，但首版不因此改变调度，也不承诺性能收益。
