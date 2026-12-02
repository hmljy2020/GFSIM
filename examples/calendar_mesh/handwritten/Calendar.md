# Handwritten Calendar

基于 `templates/SimModule.h.in`、`SimModule.cpp.in`、`SimModule.md.in` 的叶模块。
功能与 GFIR Calendar 一致；直接编写 C++，不读取 MLIR 或生成的 C++。

24 个 `INPUT SimQueue<uint32_t>*` 和 24 个 `OUTPUT SimQueue<uint32_t>*`
分别绑定 Mesh 拥有的 24 条队列，同一队列只有本模块一个生产者和消费者。
负载是标量头部，没有共享指针负载。对象容量为 0。
九个 const Router 方法目标由构造函数 BindModule 注册，生命周期由 Mesh 管理。

测试台在 Work 中调用 Tick；自身 Work 只统计周期数。Topology.h 保存固定预约
及连接，不预计算传输结果。Evaluate 只处理当前预约节点，推测读取使用 Peek，
仅对头部选中的出口检查 Full。所有节点检查完成后，任一故障取消全网当拍事务。
健康时 Commit 写入所有目标后 Pop 输入；各预约使用不同的输入和输出队列，
不会重复消费，也不会向同一输出产生多次写入。Readable 在修改队列前取样。

time、cycle、injected、sent、readable、delivered、faults 各有一个明确初始化为 0
的 SimState，名字为模块名加字段名。Build/Xfer/Reset/ReportStat 显式遍历这些
状态。状态不进入对象表。Xfer 只提交状态，不访问队列或其他模块状态。
健康时间在 255 饱和；故障锁存并停止时间推进，清零当拍事务输出。
Reset 清除全部状态及统计计数。叶模块省略空 Work/Xfer 子对象遍历。

有有效预约事务的周期调用一次 MarkProgress，并在 Debug 级别记录
`calendar/calendar` 的 progress event。ReportStat 报告 Work 周期和产生进展的
周期数，分母都是自 Reset 起的运行。故障日志、窗口完成及 RequestTerminate
由共享 CalendarBench 处理；死锁阈值为 300，测试中另验证阈值 1。

沿用原生队列逐拍 trace，不增加模块时间事件。只在单线程测试台内执行，
同一 SimState 不被并发写入。测试覆盖完整轨迹、延迟、故障全局取消、阻塞时
头部保留、复位、饱和、终止、死锁、日志和报告；对比工具比较完整 queue JSON。
