# BROBSystem

## Purpose

一个只含 BROB 及测试环境的可运行示例。目录为后续 block 调度组件预留，当前没有调度器。
三个具体模块均从 SimModule 的头文件、实现文件和文档模板开始；testbench 使用
SimTestbench 提供的四个 final 生命周期方法。

## Children and internal queues

Build 首先 SetObjectCapacity(4)：两个 child（brob、brob_bench）加两条自有队列。
本父模块无边界端口和嵌入状态。

| 队列 | 唯一生产者 | 唯一消费者 | 容量 |
| --- | --- | --- | --- |
| complete | brob_bench | brob | 1 |
| retire | brob | brob_bench | 1 |

brob_bench 通过 BindModule 引用 brob，每拍至多同步调用一次批量 Allocate。
引用不增加对象容量。complete 为 SimQueue<BlockCompletion>，formatter 为
`bid=value:wrap valid=0|1`；retire 为 SimQueue<Block>，formatter 为 `block=N`。
Block 在退休时仍转发原句柄；完成通知由 bench 创建，只携带分配返回的 BID。
BuildInnerQueues 后 BuildChildren；其余方法只调用标准子模块/队列辅助方法。
Reset 同时清空队列和子模块。父模块不单独报告进展、终止或统计。

## Run and observe

在仓库根目录执行：

```sh
cmake -S . -B build -DCMAKE_CXX_STANDARD=11
cmake --build build
./build/brob_example build/brob.dot build/brob.json
ctest --test-dir build --output-on-failure
```

默认深度 4，分配顺序 0,1,2,3,4,5，完成顺序 2,1,0,3,5,4，退休顺序 0,1,2,3,4,5。
第 1 周期批量分配 B0..B3，返回 BID (0,0)..(3,0)；后续请求遇到满表时保留并重试。
B4/B5 复用槽位 0/1，得到 (0,1)/(1,1)。编号不改变原来的完成和退休时序。
运行在第 18 周期由 bench 终止，分配/完成/退休各 6 次，最终占用 0。
例如第 2 周期 B2 完成、第 4 周期 B1 完成，均不能退休；第 6 周期 B0 完成后，
第 7 周期才能退休 B0。周期数用于理解这个示例，不代表真实硬件性能。

每条队列容量为 1，消费后空间在 Xfer 才释放，所以完成/退休端口可能隔周期传输。
分配最多每拍四项、完成和退休各最多一项，实际吞吐率仍受容量和队列回压限制。
默认无进展阈值 16 周期，运行上限 128 周期。
trace 默认每周期采样，程序在结束前 DisableTrace。

DOT 包含 brob_system 集群、两个子模块集群、两个 cylinder 队列、四条端口边及一条 bench→brob 的虚线 method 边。
Graphviz 可用时 CTest 自动渲染 build/brob.svg。测试还检查所有权与冻结拓扑。
串行运行是默认；测试也覆盖两个 worker 下的相同结果。
