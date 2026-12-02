# PacketBench

从父模块模板展开 Build，派生 SimTestbench。容量为 3：requests(capacity=2, latency=2)、results(capacity=1, latency=1) 和 Forwarder。测试台通过 OUTPUT 写 requests，通过 INPUT 读 results；Forwarder 绑定另外两端，没有悬空 queue。输入延迟 2 让边界 trace 中也能看到等待发布的 staged 数据。

只有 DriveStimuli 使用 make_shared<Message>，成功发送后将句柄保存在测试台独占的 sent_ 中并 RecordStimulus。消息 id 为 0/1/2，value 为 10/11/12。CheckOutputs 在第 5 拍开始接收，核对源头指针和完整字段后 Pop/RecordOutputChecked。三个消息在 5/7/9 拍接收，第 9 拍由 Done 触发终止。

sent_ 是测试记录，不是跨模块共享可变容器，允许在测试台自己的 hook 中增减。ResetBench 清空记录；基类重置计数、queues 和孩子。没有 modeled state、PURE 计算或额外 module method 绑定。

报告和日志沿用测试台的 stimuli/check 计数与事件，成功操作才标记进展。两个 queue formatter 都包含 id 和 value。入口默认每拍 trace，并在销毁流前 DisableTrace。

正常阈值 8 允许刻意制造的等待。enabled=false 的测试在两拍无进展后触发死锁；tutorial_contract 验证 blocked 身份保持、Reset、所有权、串并行结果及日志报告，tutorial_trace 验证 JSON 的可见/暂存内容和 forward 时间片。
