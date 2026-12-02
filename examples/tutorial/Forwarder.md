# Forwarder

由 SimModule 模板展开。INPUT/OUTPUT 为 `SimQueue<Message>*`，物理 queue 属于 PacketBench。没有子模块、内部 queue 或 modeled state，容量 0。Message 使用源头分配的 shared_ptr 传递，字段不可变。

Work 的 Forward 先检查输入和输出，就绪后 Front 获取句柄、Write 输出、Pop 输入。Pop 后可见队首和 Size 仍相同，实际删除在 queue Xfer。输出满时只保存用于核对的共享句柄，下一拍验证输入身份和内容保持；不消费、不 MarkProgress。成功转发不分配或深拷贝消息。

blockedCycles_ 和 forwarded_ 是本模块独占的诊断计数，外部只在 Step 返回后读取；Reset 清零并释放 blockedPacket_。没有纯计算过程，不增加无意义 PURE 函数。

成功事件记录 forward 日志并 MarkProgress；阻塞记录 blocked。报告转发消息数与输出阻塞拍数，分母范围均为 since reset。启用 trace 时，每次成功转发生成路径 `packet_bench/forwarder` 上的 forward 时间片，范围为 cycle-1 到 cycle。queue formatter 由父层配置。

Xfer 只执行标准 helper，目标队列按框架归属推进。终止由测试台在核对三条消息后触发，正常阈值 8。tutorial_contract 验证背压、共享指针身份、Reset、日志报告、串并行一致性和无刺激死锁。
