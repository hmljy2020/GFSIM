# 手写 GFSIM Calendar 对照

直接编写 C++11 实现同一 3×3 Calendar NoC，复用上一级的 CalendarBench、
main.cpp、输入、oracle 和 benchmark。无需 GFIR 翻译器。

源码：[Calendar.cpp](Calendar.cpp) 实现预约检查和事务提交，
[Topology.h](Topology.h) 声明预约及连接，[Router.h](Router.h) 定义可内联的
标量判定，[CalendarMesh.cpp](CalendarMesh.cpp) 创建队列和模块。
各模块生命周期及端口说明见 [Calendar](Calendar.md)、[Router](Router.md)、
[CalendarMesh](CalendarMesh.md)，设计取舍见
[决策 0028](../../../docs/decisions/0028-handwritten-calendar-baseline.md)。

## 实测

2026-12-02，Kunpeng-920，单线程 CPU 15，Clang 22.1.8、GCC 14.4 标准库及
sysroot、C++11、`-O2 -DNDEBUG`，无 LTO。两版使用相同运行库，保留全部断言。
以下为最后一轮每窗口七个样本的中位数，与同一轮重新测量的生成版比较。

| 窗口 | GFIR 生成版（周期/s） | 手写版（周期/s） | 手写/生成 | 手写版最小–最大（周期/s） |
| --- | ---: | ---: | ---: | ---: |
| 17 拍 | 1,487,808 | 1,505,522 | 1.0119×（+1.19%） | 1,504,047–1,507,195 |
| 256 拍 | 2,134,557 | 2,254,479 | 1.0562×（+5.62%） | 2,251,214–2,255,196 |

首轮先运行生成版、再运行手写版，分别为 +0.95% 和 +5.81%；最后一轮交换
执行顺序，测速期间没有运行其他构建或验证任务。两轮结果相近，17 拍的差距
较小，应按这个规模理解，不推广为普遍收益。

原始数据：[生成版首轮](../results/kunpeng920-gfir-comparison-first.csv)、
[手写版首轮](../results/kunpeng920-handwritten-comparison-first.csv)、
[生成版末轮](../results/kunpeng920-gfir-comparison-final.csv)、
[手写版末轮](../results/kunpeng920-handwritten-comparison-final.csv)。

手写版使用预约表和循环，仅查询选中出口的容量，并内联简单 Router 判定和
状态 getter。两版均保留 24 条原生 SimQueue、九个 Router 实例、Calendar、
七个 SimState、完整延迟、故障全网取消及逐拍 Work/Xfer。
这个对照表明：在当前模型、结构和工具链下，优化后的 GFIR 生成版已经接近
这份手写 C++ 的速度；单纯改成手写没有再出现数量级提升。这不是手写模型的
性能上限，也不能用于断言 GFIR 对所有模型都只有这一比例的开销。

本次构建的 SHA-256（构建路径可能影响二进制）：

- 生成版：`f8c9182383961c8fe75538258a74abb688f596fb10162f8d9709d59eb0825a00`
- 手写版：`601bd2395c4b5a956568dbc7e70608e9f4f367489cba47ebfd82d6d9274a6531`

计时包含每个 epoch 的 Reset、每拍 Step、六个输出读取、周期/故障检查和
流量累计。排除输入读取、模型构建、预热、文件输出；关闭日志和 trace。
17 拍窗口包含完整传输，256 拍使用同一流量再追加 239 拍空闲。每 epoch
校验 3 次注入、10 个 flit-hop、9 次交付。沿用每样本约 0.8 秒、两窗口交错
七次的公共测量代码；没有复用此前的历史性能数字作为本轮分母。

## 构建与运行

从仓库根目录执行，普通 C++11 编译器即可构建：

```sh
cmake -S examples/calendar_mesh/handwritten -B build/calendar-handwritten \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE='-O2 -DNDEBUG'
cmake --build build/calendar-handwritten --target calendar-mesh-handwritten -j 4
ctest --test-dir build/calendar-handwritten --output-on-failure
build/calendar-handwritten/calendar-mesh-handwritten \
  examples/calendar_mesh/traffic.tsv 21
taskset -c 15 build/calendar-handwritten/calendar-mesh-handwritten \
  --benchmark examples/calendar_mesh/benchmark.tsv
```

复现实测工具链：

```sh
cmake -S examples/calendar_mesh/handwritten -B build/calendar-handwritten-clang \
  -DCMAKE_CXX_COMPILER=/home/lc/opt/llvm-22.1.8/bin/clang++ \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE='-O2 -DNDEBUG' \
  -DCMAKE_CXX_FLAGS='--gcc-install-dir=/home/lc/opt/gcc14/lib/gcc/aarch64-conda-linux-gnu/14.4.0 --sysroot=/home/lc/opt/gcc14/aarch64-conda-linux-gnu/sysroot' \
  -DCMAKE_EXE_LINKER_FLAGS='-Wl,-rpath,/home/lc/opt/gcc14/lib'
cmake --build build/calendar-handwritten-clang --target calendar-mesh-handwritten -j 4
ctest --test-dir build/calendar-handwritten-clang --output-on-failure
taskset -c 15 build/calendar-handwritten-clang/calendar-mesh-handwritten \
  --benchmark examples/calendar_mesh/benchmark.tsv
taskset -c 15 build/calendar-mesh-clang/calendar-mesh \
  --benchmark examples/calendar_mesh/benchmark.tsv
```

生成版的构建参数见 [原有性能记录](../results/README.md)，应保持一致。
在其他机器上替换工具链路径和 CPU 编号。

## 验证

共享 oracle 检查两套完整流量、延迟、FIFO 顺序、全网故障取消、opcode 故障，
并执行 C++ 自测：Reset 重放、时间饱和、对象所有权、日志、报告、正常终止和
无进展死锁。容量 1 的 CTest 另外检查第二次注入受阻时第一份头部完整保留，
不发生第二次写入。核心 38 项 CTest 通过。

```sh
python3 examples/calendar_mesh/compare.py \
  build/calendar-mesh-clang/calendar-mesh \
  build/calendar-handwritten-clang/calendar-mesh-handwritten \
  build/calendar-handwritten-clang/differential
cmake -S examples/calendar_mesh/handwritten -B build/calendar-handwritten-depth1 \
  -DCALENDAR_QUEUE_DEPTH=1 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS_RELEASE='-O2 -DNDEBUG'
cmake --build build/calendar-handwritten-depth1 --target calendar-mesh-handwritten -j 4
ctest --test-dir build/calendar-handwritten-depth1 --output-on-failure
```

深度 4 和深度 1 各对照 137 组输入，共 274 组，退出码、六列逐拍 CSV、全部
队列 JSON 完全一致。深度 1 的生成版需用 `generate.py --depth 1` 生成输入并
通过 `CALENDAR_IR` 构建；不能将两种不同容量的模型相互比较。
DOT 保留 24 个队列节点、九个逻辑 Router 和十条方法引用，已用 Graphviz 渲染。
