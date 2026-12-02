# GFSIM 生成规范教学例子

这三课集中在本目录，从最小事务开始，逐步加入共享消息、数组和跨模块调用。代码带中文注释。它们是可编译的生成结果示范，不是 GFIR 编译器；下面的 IR 片段都是伪代码。

## 构建与运行

在仓库根目录执行：

```sh
cmake -S . -B build -DCMAKE_CXX_STANDARD=11 -DCMAKE_CXX_STANDARD_REQUIRED=ON
cmake --build build -j 4
./build/tutorial_01_pipeline build/tutorial-01.dot
./build/tutorial_02_backpressure build/tutorial-02.dot build/tutorial-02.json
./build/tutorial_03_methods 0 build/tutorial-03-serial.dot
./build/tutorial_03_methods 4 build/tutorial-03-parallel.dot
ctest --test-dir build -R tutorial --output-on-failure
```

`0` 表示普通串行，`1/2/4` 表示请求的 worker 数。第三课有四个直接子模块，可以实际分配到四个 worker。日志由 Logger 输出，最终计数由 Reporter 输出；并行日志顺序可以不同，逐拍模型值应相同。

安装 Graphviz 后，可以执行：

```sh
dot -Tsvg build/tutorial-03-parallel.dot -o build/tutorial-03-parallel.svg
```

第二课的 JSON 可在 Perfetto UI 中导入，查看 queue 的 staged/visible 快照和 forward 时间片。默认每拍采样；代码在关闭输出流前显式 DisableTrace。

## 推荐阅读顺序

| 课 | 从哪里读 | 学习内容 |
| --- | --- | --- |
| 01 标量与 state | [入口](01_pipeline.cpp) → [ScalarBench](ScalarBench.cpp) → [Accumulator](Accumulator.cpp) | Build 所有权、类型端口、PURE 计算、current/pending、五个生命周期 |
| 02 阻塞与共享消息 | [入口](02_backpressure.cpp) → [PacketBench](PacketBench.cpp) → [Forwarder](Forwarder.cpp) | make_shared 源头分配、共享句柄转发、事务就绪条件、延迟 Pop、日志与 trace |
| 03 method 与 table | [入口](03_methods.cpp) → [TableBench](TableBench.cpp) → [TableCaller](TableCaller.cpp) → [StateBank](StateBank.cpp) | 内部数组、数组指针连接、逐目标 BindModule、动态索引、独立字段并行写 |

每个具体模块都有独立 `.h`、`.cpp`、`.md`，从仓库的 `templates/SimModule.*.in` 结构展开。测试台派生自 SimTestbench：基类已经实现并固定四个运行生命周期，所以测试台只实现 Build 与 DriveStimuli/CheckOutputs/Done/ResetBench。

## 第一课：一个事务同时操作 queue 和 state

对应的 IR 信息可以写成：

```text
module Accumulator(input: queue<int>, output: queue<int>):
  state total: int = 0
  work:
    if input.ready && output.has_space:
      result = total.read + input.peek
      output.write(result)
      input.pop
      total.write(result)

module ScalarBench:
  queue requests: int, capacity=2
  queue results: int, capacity=1
  child accumulator(requests, results)
```

输入 `1, 2, 3`，输出前缀和 `1, 3, 6`。父模块拥有两条 queue 和一个孩子，所以 `SetObjectCapacity(3)`；Accumulator 的 state 和端口不计容量，所以它填 0。

| 拍 | Accumulator 的 Work | 本拍结束后的 total | 测试台本拍接收 |
| ---: | --- | ---: | --- |
| 1 | 输入还不可见 | 0 | — |
| 2 | 消费 1，提出 total=1 | 1 | — |
| 3 | 输出拍初已满，阻塞 | 1 | 1 |
| 4 | 消费 2，提出 total=3 | 3 | — |
| 5 | 输出拍初已满，阻塞 | 3 | 3 |
| 6 | 消费 3，提出 total=6 | 6 | — |
| 7 | 输入为空 | 6 | 6，结束 |

即使测试台在同拍稍后 Pop 输出，也不能给本拍的生产者提供写入额度。这个例子故意用容量 1 的输出说明该规则。

## 第二课：阻塞不能提前消费输入

本课发送三条 `Message{id, value}`，value 为 `10, 11, 12`。只有测试台创建消息，Forwarder 不分配新消息、不复制 payload。输入 queue 的延迟为 2，输出为 1，因此 trace 在阶段边界也能展示暂存区中尚未发布的消息。

完整事务次序：检查输入和输出 → Front 获取句柄 → Write 输出 → Pop 输入。Pop 只提出请求，同拍 Front 和 Size 不变，queue 在系统 Xfer 阶段提交删除。

测试台直到第 5 拍才开始接收，容量 1 的输出会让 Forwarder 阻塞。模块保留阻塞时的共享句柄，下次执行时检查输入身份和字段值；最终接收端还会与源头保存的句柄逐一比较。三个消息分别在第 5、7、9 拍接收，最后在第 9 拍结束。

Message 的字段声明为 const，明确表示转发过程中不修改 payload。queue 结构的拍内稳定不代表任意共享对象都自动成为快照；若引入 payload 修改，需要重新证明独占访问。

## 第三课：module 内部声明数组，再传递数组指针

```text
module StateBank:
  table fields: state<int>[2]
  method Query(field) -> fields[field].read
  method Propose(field, value) -> fields[field].write(value)

module TableBench:
  table banks: StateBank[2]
  child caller_0(targets=banks, field=0)
  child caller_1(targets=banks, field=1)
```

`TableBench::banks_` 是父模块的固定数组成员。Build 先创建两个 bank，再把 `&banks_` 传给 caller。数组本身不拥有 module，AddSubmodule 保存所有权；不能传一个 Build 局部数组的地址。

每个 caller 构造时逐个 BindModule 登记两个候选目标，Work 再通过动态索引选择目标。`const BankTable*` 禁止调用方改写连接，但目标对象仍可调用 Propose。测试台也登记两个目标用于查询，因此 DOT 有六条虚线 method 边。没有 queue 节点，也没有 state 节点。

前四拍两个 caller 分别更新 field 0 和 field 1，选择 bank 的顺序都是 `0, 1, 0, 1`。同拍调用 Propose 后 Query 仍返回旧值。

| 阶段 | bank_0 两个字段 | bank_1 两个字段 |
| --- | --- | --- |
| 初始 | 10, 10 | 20, 20 |
| 第 1 拍 Xfer 后 | 11, 11 | 20, 20 |
| 第 2 拍 Xfer 后 | 11, 11 | 21, 21 |
| 第 3 拍 Xfer 后 | 12, 12 | 21, 21 |
| 第 4 拍 Xfer 后 | 12, 12 | 22, 22 |
| 第 5 拍 Work | 核对最终值 | 核对最终值并结束 |

并行时，bank 的 Work 可以先于、后于或同时于 caller 执行，因为 bank Work 不会自动调用 method，也不改 current。method 在 caller 线程同步执行，所有 Work 完成后，owner 的 Xfer 才提交 state。

两个 caller 写的是不同 SimState 实例，因此合法。若把两者的 field 都改成 0，就破坏了单写者约定；框架不会加锁或仲裁。同一个 struct state 的两个成员也不能当作两个独立实例。

## 三课共同遵循的生成骨架

| IR 信息 | 生成位置 |
| --- | --- |
| 输入、输出 queue 类型 | typed 指针成员、构造参数、BindInput/BindOutput |
| 子模块、内部物理 queue | 父 Build 的创建、连接和 AddSubmodule/AddInnerQueue |
| state 与固定 state 数组 | private 成员、显式初值、owner 的生命周期调用 |
| 普通过程和控制流 | Work 调用的局部函数；PURE 接收显式输入 |
| 对外 method 与 module 引用 | 普通成员函数与 BindModule；不自动调度 method |
| 数组连接 | 固定数组指针、候选元素逐个登记、运行时索引 |
| 提交 | module Xfer 中提交本地 state，再 AdvanceInnerQueues/XferChildren |

物理 queue 的推进调用是 **SimQueue::Xfer()**。SimQueue::Work() 为空，不应被调度。module 的 Xfer 不查询 queue 或其他模块状态；系统保证 `Work → 同步 → Xfer → 同步`。

普通 parent 自身逻辑后调用 WorkChildren；测试台固定执行 `DriveStimuli → WorkChildren → CheckOutputs → Done`。跨 module 普通调用发生在 Work，主线程只在 Step 返回后读取诊断数据和输出报告。

## 验证

[test_tutorial.cpp](test_tutorial.cpp) 对三课做逐拍串行与 1/2/4 worker 比较、Reset 重放、父子所有权、对象容量和日志/报告检查。第二课检查阻塞消息身份和 payload；第三课检查图引用以及 state 不进入图。关闭有效刺激时，三课都在阈值 2 触发无进展死锁，Reset 后可重放。正常入口用阈值 8，允许有限的背压等待。

CTest 还运行三个入口，并解析第二课的 JSON。若 PATH 中有 Graphviz，则自动渲染三张图。所有验证均通过 GFSIM_ASSERT 保留必要运行时检查；测试与例子不依赖其他模拟器。

完整对接建议见 [GFIR 生成规范](../../docs/decisions/0018-gfir-integration.md)，基础规则见 [SimModule API](../../docs/API/SimModule.md)。
