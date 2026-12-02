# Calendar mesh 性能记录

另见[手写 C++ 对照](../handwritten/README.md)：相同优化运行库、测试台和
工具链下重新测量两版，17 拍手写约快 1.19%，256 拍约快 5.62%。
该对照与下文历史优化前后数据是不同的实验。

2026-12-02，在 Kunpeng-920 / aarch64 的 CPU 15 上单线程运行。生成模型和核心运行库均为 C++11，使用 Clang 22.1.8、GCC 14.4.0 标准库与 sysroot、`-O2 -DNDEBUG`。无 LTO；GFSIM_ASSERT 保持启用，日志、CSV 输出和 queue trace 不在测量循环中。

| 窗口 | 上版重新测量（周期/s） | 优化版中位数（周期/s） | 加速 | 优化版最小–最大（周期/s） |
| --- | ---: | ---: | ---: | ---: |
| 17 拍 | 119,038 | **1,515,358** | **12.73×** | 1,514,124–1,516,669 |
| 256 拍 | 129,788 | **2,181,975** | **16.81×** | 2,175,811–2,183,692 |

17 拍窗口的中位吞吐为 267,416 源 flit/s、891,387 flit-hop/s；256 拍窗口为 25,570 源 flit/s、85,233 flit-hop/s。每个 epoch 为 3 次注入、10 个 flit-hop、9 次本地交付；17 拍包含完整传输过程，256 拍追加 239 拍空闲。

两组预热后交错测试 7 次，优化版每样本分别为 71431 和 6836 个 epoch。每周期执行一次 Step（Work + Xfer），每 epoch 执行一次 Reset；计时包含 Reset，但周期数分子只计 17／256 个负载周期。构建、输入预生成、预热和文件输出不计时。逐拍读取六个输出，验证周期和无故障并累计流量，包含在计时内；每样本结束后验证累计 3／10／9。每拍仍调用全部 24 条队列的 Xfer，保持运行时不变量检查。

[优化版 14 条原始数据](kunpeng920-optimized.csv) · [上版重新测量](kunpeng920-before-optimization.csv) · [首轮历史记录](kunpeng920-clang22.csv)。正常轨迹为 [demo-trace.csv](demo-trace.csv) 和 [benchmark-trace.csv](benchmark-trace.csv)。

## 优化来源

[采样结果](profile-before.txt) 显示，原版耗时集中在成功断言的字符串流与 locale 初始化/析构。修正这一路径后，剩余热点转向队列 Xfer 与空模块遍历。中间版本的测量用于确认方向，不能将最后的总加速全部归因于 GFIR 重写。

| 中间版本 | 17 拍（周期/s） | 256 拍（周期/s） |
| --- | ---: | ---: |
| 原 GFIR，仅延迟构造断言流 | 531,910 | 677,106 |
| 加上 Router 复用、按预约调用、空遍历及日志优化 | 1,078,170 | 1,393,919 |
| 最终版本：再优化空队列推进与断言失败路径 | 1,515,358 | 2,181,975 |

原始记录：[断言中间版本](kunpeng920-assertion-intermediate.csv)、[GFIR 中间版本](kunpeng920-gfir-intermediate.csv)。最终版只保留一份 Router 定义、九个实例；Calendar 集中执行队列操作，原生 DOT 因而反映功能级执行结构。详见 [设计决策](../../../docs/decisions/0027-gfir-calendar-performance.md)。

深度 4 和深度 1 各进行 137 组优化前后对照，共 274 组；退出码、六列 CSV、全部队列的 staged/visible/delays 快照一致。核心 38 项 CTest、GFIR 端到端及 Calendar CTest 通过。原始基准二进制保存在本机 `build/calendar-optimization/before`，可用 `compare.py` 重跑对照。

## 复现

本机复现（仓库根目录）：

```sh
cmake -S examples/calendar_mesh -B build/calendar-mesh-clang \
  -DGFIR_TRANSLATE="$PWD/build/gfir/gfir-translate" \
  -DCMAKE_CXX_COMPILER=/home/lc/opt/llvm-22.1.8/bin/clang++ \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS_RELEASE='-O2 -DNDEBUG' \
  -DCMAKE_CXX_FLAGS='--gcc-install-dir=/home/lc/opt/gcc14/lib/gcc/aarch64-conda-linux-gnu/14.4.0 --sysroot=/home/lc/opt/gcc14/aarch64-conda-linux-gnu/sysroot' \
  -DCMAKE_EXE_LINKER_FLAGS='-Wl,-rpath,/home/lc/opt/gcc14/lib'
cmake --build build/calendar-mesh-clang --target calendar-mesh -j 4
ctest --test-dir build/calendar-mesh-clang --output-on-failure
taskset -c 15 build/calendar-mesh-clang/calendar-mesh --benchmark \
  examples/calendar_mesh/benchmark.tsv > build/calendar-mesh-clang/results.csv
```

其他机器应替换工具链路径和 CPU 编号。编译器、标准库以及断言实现都会影响性能，比较时应保持一致。

测量输入的 SHA-256：

- `mesh.mlir`: `20cd9041690dabc0779d5791cba47488f7387af47f399dabd220aebc031c9e90`
- `benchmark.tsv`: `3e340466387855954b73d1b6f6ee5d32eb310ec789235622d3425b94565ddecb`
- 本次 `calendar-mesh` 可执行文件：`2591e86e914068f04536347e56f49f81390f5ba4e37792e98782a99942a767e2`（生成代码包含构建路径，其他目录的二进制 hash 可不同）。
