# GFIR Calendar Mesh

使用 GFIR v0 描述一个 3×3、9 路由器的固定预约 NoC，直接生成 GFSIM C++11。模型、输入、验证和测速均自包含，不需要其他模拟器或 Python 仿真库。优化版沿用 v0 语法，并配合生成器的空遍历省略和运行库的断言快速路径。

## 模型

- 24 条有向 FIFO，每条容量 4；默认延迟 2 拍，1→4 为 3 拍。第 t 拍发送，第 t+D 拍最早可读。占用量包括在途和已可见的数据，当拍消费不提前释放写入容量。
- 节点按行编号 0–2、3–5、6–8。21 位头部存放在 i32 中，opcode 在 [20:18]，节点 i 的 P/L 位分别在 2i+1、2i。P 指定路由树，L 指定本地交付。输入只接受确定的 0/1，不建模 X/Z。
- 每个预约选择一个入口，排除入口方向后向所有相邻 P 节点复制头部，可同时交付本地。驱动在注入前验证 P 构成包含源节点的树，且 L 必须伴随 P。
- 输入未就绪、opcode 错误、当前节点不在路径或任一目标 FIFO 满，均产生硬预约违约。当拍全网禁止发送、消费和交付，锁存首个故障节点掩码，Calendar 时间停止。健康时拍号递增，在 255 饱和；Reset 开始新 epoch。
- 模型只表示 flit 导航，不包括核内计算、SRAM、写确认和反向 credit 传播时间。

| 节点 | 预约入口 | 拍号（opcode 均为 1） |
| --- | --- | --- |
| 0 | 本地 | 1、2 |
| 1 | 0 | 5、6 |
| 2 | 1 | 7、8 |
| 4 | 1 | 8、9 |
| 7 | 本地 | 12 |
| 6、8 | 7 | 14 |
| 3、5 | 6、8 | 16 |

## GFIR 表达

[`mesh.mlir`](mesh.mlir) 是独立的编译输入。[`generate.py`](generate.py) 只展开固定拓扑和常量，不负责模拟。路由算法只有一个无状态 `Router` 定义，以 `gfir.instance @routers[9] of @Router {}` 实例化九次。各节点的头部、就绪状态和路径掩码通过普通 method 参数传入，无需新增模块模板语法。

`CalendarMesh` 拥有 24 条队列、9 个 Router 和 1 个 Calendar。Calendar 通过 `!gfir.array<9 x !gfir.module_ref<@Router, const>>` 调用对应逻辑节点：

1. Calendar 只在节点有预约时读取入口、目标容量，调用 `Router::Evaluate(header, available, ownPath, targets, blocked)`。它是仅依赖标量参数的组合方法，返回包含头部、有效位和故障位的 i32 临时决策。
2. 所有 Evaluate 完成后，Calendar 汇总故障，并在任何写入前获取完整可读掩码。
3. 无故障时，Calendar 在同一个 Tick 方法内执行各有效决策：写出所有目标，再 pop 相应输入。有用传输每拍标记一次进展。
4. `SimState` 保存当拍六个输出、下一拍时间及故障历史，在 Xfer 提交。FIFO 在同一 Xfer 推进。

这是模型在 GFIR 中显式写出的控制流。编译器直接翻译，不推导额外就绪条件或事务。两阶段检查保留全网违约取消语义，也使每个预约决策只求值一次。

本版采用功能级执行结构：所有队列的真实生产、消费端都绑定到 Calendar；Router 是逻辑节点的组合计算模块，没有物理队列端口。每条队列仍由 Mesh 拥有，保持唯一生产者/消费者、完整延迟和占用量。原生 DOT 因而显示 Calendar 与队列之间的自环及九条方法关系；逻辑源/目的节点由 `link_a_b` 队列名和 Calendar 连接代码表达。此版本不用于评估逐 Router 并行分区。

输入由 [`CalendarBench`](CalendarBench.md) 在 Work 中调用 `Calendar::Tick`。Router 和 Calendar 自身的 Work 只维护生命周期计数，省略不存在的子对象遍历；每个逻辑 NoC 周期只需要一次 GFSIM Step，包含完整 Work/Xfer。主程序在 Step 后采样保存的当拍决策，CSV 的 cycle 从 0 开始；原生 queue trace 的 cycle 则表示已完成的 Step 数。

## 构建、验证和运行

在仓库根目录执行（先按 [GFIR 文档](../../tools/gfir/README.md) 构建翻译器）：

```sh
cmake -S examples/calendar_mesh -B build/calendar-mesh \
  -DGFIR_TRANSLATE="$PWD/build/gfir/gfir-translate" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE='-O2 -DNDEBUG'
cmake --build build/calendar-mesh --target calendar-mesh -j 4
ctest --test-dir build/calendar-mesh --output-on-failure
build/calendar-mesh/calendar-mesh examples/calendar_mesh/traffic.tsv 21 \
  build/calendar-mesh/mesh.dot build/calendar-mesh/queues.json
```

生成的每个模块的 `.h/.cpp/.md` 位于 `build/calendar-mesh/generated/`，均由 GFIR 模板生成；没有手写或修改生成 C++ 的模型逻辑。DOT 可用 `dot -Tsvg` 渲染。测试脚本检测到 dot 时也会自动生成 SVG。

另有独立的[手写 C++ 对照实现](handwritten/README.md)，复用同一测试台和测速程序，
用于比较直接编写 GFSIM 与 GFIR 生成代码的性能。

`traffic.tsv` 产生 3 次源注入、10 个 flit-hop、7 次本地交付；`benchmark.tsv` 使用另一组 L 位，产生 3／10／9。CSV 的六列为 cycle、injected、sent、readable、delivered、faults，节点掩码的位号为节点编号，边掩码按 `(源, 目的)` 字典序排列。故障返回码 2，非法输入返回码 1。

`generate.py --depth 1 output.mlir` 可生成小容量版本。CMake 的 `CALENDAR_IR` 可指定其他 GFIR 文件；默认验证轨迹针对深度 4 的内置模型，改变预约或深度后应使用对应预期。

深度 1 的补充实测中，第 1 拍发出的头部仍在途，第 2 拍第二次注入被阻塞，输出为 `2,0,0,0,0,1`，程序返回 2。queue trace 确认第一份头部完整保留并按原延迟变为可见，没有第二次写入。

若保留了优化前的可执行文件，可对两版运行 137 组相同输入并比较退出码、完整 CSV 和 queue trace；这项工具不依赖旧版源码或其他模拟器：

```sh
python3 examples/calendar_mesh/compare.py \
  build/calendar-optimization/before build/calendar-mesh-clang/calendar-mesh \
  build/calendar-optimization/differential
```

## 测速

```sh
taskset -c 15 build/calendar-mesh/calendar-mesh --benchmark \
  examples/calendar_mesh/benchmark.tsv > build/calendar-mesh/results.csv
```

单线程、CPU 15，关闭日志和 trace。复用已构建模型；预生成输入、构建、预热、文件输出不计时，Reset、Step、六个输出读取、逐拍周期/故障检查和计数包含在计时内。累计计数在计时后验证。每个 epoch 必须产生 3 次源注入、10 个 flit-hop、9 次交付。

预热并标定每样本约 0.8 秒，17 拍和 256 拍窗口交错测量 7 次。17 拍是 t=0..16 的完整传输窗口；256 拍使用相同流量，增加 239 拍空闲。分子只统计工作负载的逻辑 NoC 周期，Reset 开销计入分母。具体机器、工具链和原始结果见 [results/README.md](results/README.md)。

## 性能对比结论

在当前模型、相同队列和模块结构下，**优化后的 GFIR 生成版已经接近这份手写
GFSIM C++ 的速度**。手写版在 17 拍窗口快约 1.19%，在 256 拍窗口快约
5.62%，没有再次出现数量级提升。

2026-12-02 在 Kunpeng-920 上实测，固定 CPU 15、单线程，统一使用
Clang 22.1.8、GCC 14.4 标准库及 sysroot、C++11、`-O2 -DNDEBUG`，无 LTO。
两版共用运行库、测试台、输入和上述计时程序，全部 GFSIM_ASSERT 保持启用。
以下是最后一轮每窗口七次采样的中位数，生成版也在本轮重新测量：

| 窗口 | GFIR 生成版（周期/s） | 手写 C++（周期/s） | 手写版提升 |
| --- | ---: | ---: | ---: |
| 17 拍 | 1,487,808 | 1,505,522 | 1.19% |
| 256 拍 | 2,134,557 | 2,254,479 | 5.62% |

首轮按“生成版、手写版”的顺序测量，提升分别为 0.95% 和 5.81%；末轮交换
顺序，结果相近。256 拍比 17 拍多出的 239 拍为空闲，周期吞吐更高不代表有效
flit 吞吐更高。17 拍差距较小；这些结果只适用于本次模型、结构和工具链，
不代表手写代码的性能上限或 GFIR 对其他模型的固定开销。

手写版使用常量预约表和循环，仅检查选中出口的容量，并允许 C++ 内联简单
Router 判定和状态 getter。两版均保留 24 条原生 SimQueue、同一 Router 类型
的九个实例、一个 Calendar、七个 SimState、完整队列延迟、全网故障取消和
逐拍 Work/Xfer，没有通过跳过空闲周期或预计算输出加速。

正确性方面，深度 4 和深度 1 各对照 137 组输入，共 274 组，退出码、六列
逐拍输出及完整队列 trace JSON 一致。容量 1 的阻塞测试确认首个头部完整
保留、第二次写入取消；复位、时间饱和、终止、死锁、日志、报告及拓扑验证
均通过，核心 C++11 构建与 38 项 CTest 也通过。

此前 GFIR 模型、生成器和运行库的联合优化，相对优化前 GFIR 版已获得
17 拍 12.73×、256 拍 16.81× 的提升。这是另一次优化前后实验，不能将全部
收益归因于 GFIR 表达重写，也不能与本次手写对照混用基准数据。

手写核心实现见 [Calendar.cpp](handwritten/Calendar.cpp)，构建和复现说明见
[手写版 README](handwritten/README.md)。本轮原始结果为
[GFIR 生成版](results/kunpeng920-gfir-comparison-final.csv)和
[手写版](results/kunpeng920-handwritten-comparison-final.csv)；此前优化过程见
[性能记录](results/README.md)。

后续提速方向记录于[稀疏激活调度预想](../../docs/decisions/0029-sparse-activation-scheduling-proposal.md)：
先尝试活跃队列列表，再考虑按依赖变化及预约时间唤醒模块，保留逐拍 Work/Xfer
语义。该方案尚未实现，暂无性能数据。
