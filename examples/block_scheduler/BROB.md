# BROB：批量分配、完成、退休

## Purpose

这是 block 调度学习示例的第一个组件，尚不是完整调度器。BROB 记录已接收但尚未退休
的 block，允许乱序完成，要求按接收顺序退休。状态为 Free → Allocated → Completed → Free。
Completed 表示外部已确认满足本例的全部完成条件，没有执行引擎或 store 门控。

## Method interface

`GetAcceptedCount(requestCount)` 是无副作用的组合查询，返回
`min(requestCount, depth - current_size)`。允许重复查询，也可在 Allocate 后同拍查询，
结果仍基于旧 current；查询不预留条目、不消耗本拍 Allocate 调用次数、不记录进展。
它只判断容量，不验证对象负载。超过 4 的请求数抛 invalid_argument。

`AllocationIDs Allocate(const AllocationBatch& requests, unsigned acceptedCount)` 只提交已获准的
前 acceptedCount 项，不重新截断。AllocationBatch 为 array<shared_ptr<Block>, 4>。
返回 array<RID, 4>：提交前缀得到有效 BID，其余位置为 invalid；显式空提交返回全 invalid。
调用方先 GetAcceptedCount，再仅填充获准前缀；未提交的数组位置可以为空并被忽略。
一次提交将 tail 暂存为 oldTail + acceptedCount，输入和负载不修改。
BID 用框架已有 RID 承载；序号 s 对应 value=s%depth、wrap=(s/depth)%2、valid=true。
返回的 BID 在调用完成时即可使用，条目里的 BID 仍通过独立 SimState 在 Xfer 提交。
例如深度 5，从序号 3 分配三项，返回 (3,0)、(4,0)、(0,1)。

IsOlder(left, right) 先确认两者是本 BROB 当前有效条目，再比较：wrap 相同用 value 小者老，
不同用 value 大者老。相等返回 false。它不能查询尚未 Xfer 的新分配，也不是全局年龄排序。
只支持单线程、一个在途窗口；一位 wrap 两圈后重复，不能识别任意旧消息。
约定每次分配恰有一次完成，旧消息不能跨越两圈或 Reset；不提供取消/恢复协议。

调用方查询后检查其他条件，数量非零时提交，再推进自己的请求位置；数量为零时只保留
请求，下拍查询重试。剩余请求由调用方持有原对象，不需要送入 Allocate 做校验。
这对应 req_count / accept_count 的数量握手，而不是由调用方维护并扣减 credit。
查询即使返回非零，若未调用 Allocate，也不会发生分配。
提交数量超过当前空位触发断言，且在任何 pending 写入之前失败；不允许静默少分配。

调用方构造时通过 BindModule 注册 BROB 引用，在自己的 Work 中同步调用。
限定一个分配调用方，每周期至多提交一次（显式空提交也占用本拍调用次数），重复调用触发断言。
这个检查不提供并发仲裁或运行时阶段检查；多调用方并发分配不受支持。
同一次调用内，Allocated/Size 仍返回旧 current；当拍 Xfer 后批量分配才对其他 Work 可见。

提交前缀必须非空，acceptedCount 超过 4 或前缀包含空指针抛 invalid_argument。
批内重复对象、重复在途分配触发断言。只对已提交前缀及对应槽位在写入前验证。tail 在 BROB 内部读取，不是调用参数。
源为每次分配创建新 Block，id 仅用于观察；不能据此比较年龄。对象负载不可变。
取消请求和 flush 后的迟到完成尚不支持。

## Ports and ownership

| 端口 | 方向 | 条件 |
| --- | --- | --- |
| complete | INPUT | BlockCompletion.rid 必须匹配一个当前 Allocated 条目的 BID |
| retire | OUTPUT | 队头 Completed 且输出有空间 |

complete 为 SimQueue<BlockCompletion>，消息只含 RID rid，由完成生产者 make_shared 一次；
retire 为 SimQueue<Block>，转发最初的 Block 句柄。两条队列均由 BROBSystem 持有。
原 allocate/allocated 请求应答队列已由批量 method 替代。
BROB 无子模块、自有队列或向外的方法引用，SetObjectCapacity(0)。
BROBBench 是唯一方法调用方，并负责 complete 的生产和 retire 的消费。

## State and cycle behavior

| 私有状态 | 初值 | 含义 |
| --- | --- | --- |
| head / tail | 0 / 0 | uint64_t 累计退休/分配序号，同时用于统计 |
| 每项 block / bid / status / startCycle | 空 / invalid / Free / 0 | 原始对象、分配身份、状态、分配周期 |
| completedCount | 0 | 完成事件数 |
| allocationCalled / allocationCycle | false / 0 | 唯一调用方使用的每周期调用次数守卫 |

微架构字段独立使用 SimState；固定 states_ 表只用于显式生命周期遍历，不注册为对象。
调用次数守卫是普通私有记账，只由唯一调用方访问，并在 quiescent Reset 中清空。

Size = tail - head，空为 0，满为 depth。head/tail 本身不按深度取模。
PURE helper Slot(sequence, depth) 用 sequence % depth 定位槽位；
MakeBID(sequence, depth) 生成编号；OlderBID(left, right) 在有效窗口前提下比较年龄；
AcceptCount(requestCount, used, depth) 只根据显式参数计算接受数量。四者均为 PURE static。
序号不得溢出，批量更新前检查上限。
分配 method 独写 tail；BROB Work 的退休逻辑独写 head。没有共享的 size 增减写操作。

AllocationWidth 为编译期常量 4。分配及请求/槽位校验循环上界固定为 4，
以 i < acceptedCount 控制有效路；批内查重固定 4×4。
ValidateAllocation 的全表在途查重是模型诊断，上界固定 MaxDepth=512，并用 slot < depth
屏蔽未配置的槽位。此处没有 512 个分配口，也不保证 C++ 编译器展开全部循环。
条目构造、生命周期遍历按配置的实际深度进行，完成按 BID 直接索引。

BROB 的 Work 只尝试 Complete 和 Retire，每种至多一次，不自动执行 Allocate。
Complete 先校验 BID 有效且下标合法，再按 value 索引，检查条目非 Free、保存的 BID 完全
相等、状态为 Allocated，然后暂存 Completed 并 Pop 输入。错误或重复通知在消费之前触发断言。
退休把条目标记 Free，保留的旧 bid 不代表有效；下一次分配覆盖 bid，Reset 恢复 invalid。
Retire 只检查 head，成功写输出后暂存释放条目并推进 head。
Xfer 只提交本模块所有 SimState 和标准遍历，不查询队列或其他模块状态。

所有决策读取 current：完成不能同拍退休，满表不能使用同拍刚退休的空位。
因此分配只写当前 Free 项，完成只写当前 Allocated 项，退休只写当前 Completed 队头；
这三类写入不会落到同一个条目状态实例。无需锁、atomic 或调度器改动。

成功接受至少一个请求、完成或退休时 MarkProgress。零接受、空请求和轮询不算进展。
BROB 自身不终止；bench 验证全部退休后请求终止。Reset 清空所有状态及调用次数守卫。

例如 B0/B1/B2 同拍分配，B2、B1 先完成时仍不能退休；B0 完成后按 B0→B1→B2 退休。

## Log, report and trace

Info 阶段为 brob.allocate/complete/retire，逐 block 记录标签和 bid=value:wrap；Debug 分配停顿由调用方记录为 brob_bench.allocate_stall，
退休停顿由 BROB 记录为 brob.retire_stall。报告自 reset 起分配、完成、退休数（block）和占用（entry）。
分配日志由调用方线程发出，但使用稳定的 BROB 名称。

brob_system/brob lane 的 allocated_to_retired 持续时间从成功分配 method 的调用周期
到退休输出写入周期，detail 为 block=N bid=value:wrap。complete formatter 为
bid=value:wrap valid=0|1，retire formatter 为 block=N。默认每周期
完整快照。容量查询不自动生成 trace，分配时间由条目 startCycle 显式保存。

## Tests and parallel execution

brob 测试同拍四分配、部分前缀接受、满表零接受、原对象重试、乱序完成/顺序退休、
组合查询不预留及前后可见性、0..4 接受数、非法查询数、完成/退休队列回压、槽位复用、同拍分配与退休、reset、终止与死锁、
所有权、日志报告和 trace。另外验证批量跨边界、wrap 的 0→1→0、新老比较、未使用返回位 invalid、
错误/重复/旧代完成拒绝。串行/两个 worker 的结果及周期数一致。

测试将 BROB 与 bench 分配给不同 worker，方法在 bench worker 上同步执行，
BROB owner 在自己的 Xfer 提交所有状态；两个阶段屏障保护 current/pending。
共享负载始终只读。brob_example 是可编译用例，brob_graph_render 渲染方法绑定拓扑。
