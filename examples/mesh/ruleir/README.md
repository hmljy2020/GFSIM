# 用 RuleIR 表达普通 Mesh

这个版本复现 [40 节点 Mesh](../MeshBench.md) 的 8×5 拓扑、XY 路由、按输出独立
轮询仲裁和全互发流量。原 C++ 模型与 RuleIR 模型均在第 **132 拍**完成，收发
**1,560 包**，节点间转发 **6,760 跳**，交付总延迟 **19,246 拍**。

输入是 [mesh.mlir](mesh.mlir)，由 [generate.py](generate.py) 静态展开。模型经过
`ruleir-translate → gfir-translate → C++11` 编译，运行时使用原生 GFSIM 队列。
没有预计算流量结果、事件跳拍或专用队列。

## rule 与模块划分

每个 router 先计算所有输入的请求方向，再依次尝试各输出的 Send rule。每个
实际输出一个 rule，独立更新自己的轮询游标；某个输出满时不阻止其他输出。
一条输入在 XY 单播中只请求一个输出，因此同拍不会被两个成功 rule 重复消费。

```text
Work
  Request0 … RequestN         // 非空才读队首，形成请求快照
  Send0(requests)
  Send1(requests)
  …

SendO_guard
  Grant_guard → Grant_body    // 计算轮询获胜者，要求 winner 有效
  ForwardO_guard
    Read_guard                // 仅检查被选输入非空
    outputO.full              // 默认 write guard 要求非满
    Consume_guard             // 被选输入允许消费

SendO_body
  ForwardO_body               // 读包、写输出、再 pop
  更新该输出的 next 游标
  mark_progress
```

同一层仅调用直接子方法的 guard，不将所有检查展开到 Work。Request/Route 是
显式只读 GFIR 查询，Grant/Read/Consume/Forward 是 RuleIR method；Send 是 rule。
实际生成中可能包含必要的重复只读计算，由普通 C++ 优化器处理，未加入专门的
guard 优化 pass。

仅定义 Router3、Router4、Router5 三种端口形状，分别供角、边、内部节点复用，
总共实例化 40 个节点。端口数量包含本地注入/交付，边界没有 dummy queue 或
空绑定。`gfir.param` 提供只读坐标和方向，参数按实例传入，不复制模块定义。

214 条物理队列仍为容量 2、延迟 1。RuleMesh 拥有这些队列、40 个 router 和一个
Traffic 适配模块，直接对象容量为 255；手写 RuleMeshBench 只拥有 RuleMesh。
相比原例，额外增加容器与适配两个模块。每拍调用顺序仍是注入、节点转发、验收，
之后 Xfer；输入消费不会在同拍释放输出容量。

## 消息表示与验证范围

当前 GFIR 尚无 struct/shared_ptr 支持，所以使用一个 i64 保存全部业务字段：

| 字段 | 位段 |
| --- | --- |
| packet ID | 10:0 |
| source | 16:11 |
| destination | 22:17 |
| hops | 26:23 |

当前最大 ID 为 1559、最大节点编号为 39、最大 XY 跳数为 11，均可完整编码。
节点间转发给 hops 加一，本地交付不增加。比较的是字段值与周期行为，不包含
共享指针身份及原地修改对象的语义；不能将这个标量表示直接推广到大载荷模型。

[RuleMeshBench](RuleMeshBench.md)复用同一注入顺序、每源每拍一个包的上限和
逐包检查规则。CTest 验证所有包的注入/交付周期、源/目的、唯一性、曼哈顿跳数、
Reset 重放，并比较全部 214 条队列从初始状态到第 132 拍的 visible/staged/delay
快照。两版队列路径及消息表示不同，比较前仅规范化队列名并解码字段。
另将所有队列暂停推进，验证两拍无进展阈值在第 4 拍报告死锁。

## 构建与运行

先按 [GFIR 工具说明](../../../tools/gfir/README.md)构建两个 translator，然后在
仓库根目录执行：

```sh
python3 examples/mesh/ruleir/generate.py --check
cmake -S examples/mesh/ruleir -B build/mesh-ruleir \
  -DRULEIR_TRANSLATE="$PWD/build/gfir/ruleir-translate" \
  -DGFIR_TRANSLATE="$PWD/build/gfir/gfir-translate" \
  -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG'
cmake --build build/mesh-ruleir -j4
ctest --test-dir build/mesh-ruleir --output-on-failure
```

- `build/mesh-ruleir/mesh.gfir.mlir`：lower 后的 GFIR。
- `build/mesh-ruleir/generated/`：三种 Router、Traffic、RuleMesh 的 C++ 和模块文档。
- `build/mesh-ruleir/validation/`：两版逐包时序、完整 trace 和 DOT。

基准将原例的 MeshNode/MeshBench 与生成模型链接进同一个可执行文件，使用同一份
GFSIM 运行库。默认单线程，不增加 fake ALU 负载。

```sh
taskset -c 15 build/mesh-ruleir/ruleir-mesh \
  --benchmark build/mesh-ruleir/results.csv 400 7
```

最后两个参数为每个样本的完整运行次数和样本数。每轮完整运行都先 Reset，再运行
到全部包交付；两种模型每个样本交替先后顺序。计时包含 Reset、132 拍仿真、模型
内部的逐包检查和进展记录；不包含 Build、预热、trace、日志、文件输出及跨模型
结果比较。计时期间保留 GFSIM_ASSERT，输出 cycles/s 表示整个网络的逻辑拍数。

## 本机性能

测量使用 Kunpeng-920，固定 CPU 15，Clang 22.1.8、GCC 14.4 sysroot/标准库、
C++11、`-O2 -DNDEBUG`，无 LTO。两版采用相同编译选项。先预热，再每组重复 400
轮完整流量，采集 7 组样本，整组复测一次；测量时不并行运行构建或测试。

具体结果见下表及随附原始 CSV。

| 模型 | 每轮 132 拍耗时中位数 | 网络拍/秒中位数 | 交付包/秒中位数 | 相对原 C++ |
| --- | ---: | ---: | ---: | ---: |
| 原 C++，shared_ptr Packet | 4.251 ms | 31,054 | 367,005 | 1.00× |
| RuleIR → GFIR，i64 消息 | 2.673 ms | 49,378 | 583,560 | **1.59×** |

复测 7 组样本的拍/秒范围：原 C++ 为 31,046～31,098，RuleIR 为 49,360～49,405。
第一轮中位数分别为 31,083 和 49,340 拍/秒，比值 1.587；复测比值为 1.590。

- [第一轮原始数据](results/kunpeng920-clang22-first.csv)
- [复测原始数据](results/kunpeng920-clang22-final.csv)

这是当前完整模型的端到端速度对照，**不是单独测量 RuleIR 编译开销**。两版消息
表示不同：原版包含消息分配与共享句柄传递，新版传递一个整数；新版还有独立
Traffic 适配与容器模块、SimState 轮询游标、分层 guard/body 调用。没有进一步
分离各项成本，不能把 1.59× 全部归因于 rule 或 guard，也不代表大消息或其他
负载的收益。

本机测量构建使用以下额外选项（本机路径按实际安装调整）：

```sh
cmake -S examples/mesh/ruleir -B build/mesh-ruleir-clang \
  -DRULEIR_TRANSLATE="$PWD/build/gfir/ruleir-translate" \
  -DGFIR_TRANSLATE="$PWD/build/gfir/gfir-translate" \
  -DCMAKE_CXX_COMPILER=/home/lc/opt/llvm-22.1.8/bin/clang++ \
  -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG' \
  '-DCMAKE_CXX_FLAGS=--gcc-install-dir=/home/lc/opt/gcc14/lib/gcc/aarch64-conda-linux-gnu/14.4.0 --sysroot=/home/lc/opt/gcc14/aarch64-conda-linux-gnu/sysroot' \
  -DCMAKE_EXE_LINKER_FLAGS=-Wl,-rpath,/home/lc/opt/gcc14/lib
cmake --build build/mesh-ruleir-clang -j4
ctest --test-dir build/mesh-ruleir-clang --output-on-failure
taskset -c 15 build/mesh-ruleir-clang/ruleir-mesh \
  --benchmark build/mesh-ruleir-clang/results.csv 400 7
```

测量可执行文件 SHA-256：
`eb1ba662ae70602ec5debe88ab7b3f1e3ebe4d0520042b1fd92e56ffc868033d`。

设计取舍见 [0033](../../../docs/decisions/0033-ruleir-ordinary-mesh.md)，实例参数见
[0032](../../../docs/decisions/0032-gfir-instance-parameters.md)。
