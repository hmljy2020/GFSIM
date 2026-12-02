# BROBBench

## Purpose

派生自 SimTestbench，批量分配 block，模拟乱序完成，并验证顺序退休。
它是测试环境，没有执行引擎或发射器。

## Ports and method reference

构造函数通过 BindModule(brob) 绑定唯一的 BROB 分配目标；引用不增加对象容量。
OUTPUT complete 和 INPUT retire 在构造时绑定，队列由 BROBSystem 持有。
本模块无子模块或自有队列，SetObjectCapacity(0)。

## State and cycle behavior

completionOrder 为 0..N-1 的排列，默认 2,1,0,3,5,4。
allocationWidth 为每次最多提交数，范围 1..4，默认 4。
allocationInterval 是正整数刺激间隔（周期），默认 1；在 1、1+interval 等周期尝试分配，
便于验证先释放容量、再批量跨环边界的情况，不改变 BROB 的分配带宽。
completeAfterCycle/retireAfterCycle 分别控制开始发送完成、开始消费退休的周期。
非法排列或宽度抛 invalid_argument。完成顺序必须适合 BROB 分配窗口，否则可能死锁。

DriveStimuli 在首次执行时 make_shared 创建所有源请求，每个对象仅创建一次。
每拍对尚未接受的前缀先 GetAcceptedCount，仅填充获准前缀，数量非零时调用一次 Allocate(batch, accepted)，将提交数量累加到 accepted_；
零接受时不调用 Allocate，保留原对象，下拍重试。requests_ 包括尚未发送的源请求，不能把其长度当成刺激数。
Allocate 返回本批 BID，检查有效位覆盖且仅覆盖提交前缀，按分配顺序记录在 bids_；
检查重复查询、空请求查询及提交后查询均不预留容量，
也不改变本拍 Size/Allocated 的 current。未获准位置保持空句柄，提交端只处理获准前缀。请求准备及接受记账按固定四路循环。
每个成功接受的请求记录一次刺激及一次 current 可见性检查；零接受不记录进展。

完成消息只从已接受的 BID 中选择，在 complete 有空间时 make_shared<BlockCompletion>(bid)，
每次完成只创建一个消息，消息仅含 RID rid，不包含原 Block 指针。
允许分配成功同拍发送完成消息：队列直到 Xfer 才发布，消费它时条目也已提交。
CheckOutputs 验证退休顺序、原对象身份及标签后 Pop。基类提供四个 final 生命周期方法。

requests_、bids_、accepted_、retirementOrder_、completed_ 仅由 bench 访问；ResetBench 全部清空。
Done 在 N 个退休验证完后返回 true，由基类请求终止，原因 brob_bench complete。
空排列直接完成。刻意延迟需配合足够长的无进展阈值。
Requests()/BIDs()/RetirementOrder() 只用于测试驱动在周期边界观察，不可并发访问。

## Observability and tests

正常 N 个 block 的刺激数为 2N（分配接受 + 完成发送），检查数为 2N（分配后 current 可见性验证 + 退休验证）。
基类负责报告；部分接受或零接受在 brob_bench.allocate_stall 记录请求数和获准数。无独立 duration。完成快照显示 bid=value:wrap valid=0|1，退休快照显示 block=N。
方法在本 bench 的线程上执行，BROB Xfer 在其 owner 线程上提交。
brob 测试覆盖批量接受、部分拒绝重试、回压、reset、结束与死锁。
