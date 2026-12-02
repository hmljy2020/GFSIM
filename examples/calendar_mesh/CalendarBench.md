# CalendarBench

生命周期从 `templates/SimModule.h.in`、`.cpp.in`、`.md.in` 的模式派生，使用 `SimTestbench` 的 Work/Xfer/Reset/ReportStat 实现。

本模块拥有一个生成的 `CalendarMesh`，对象容量为 1，无队列端口。Build 准备 Mesh，通过 `BindModule` 保存其中 Calendar 的非 owning 指针，然后构建子模块。所有 24 条物理队列由 Mesh 拥有，Mesh 的直接对象容量为 34（24 条队列、9 个路由器、1 个 Calendar）。

手写对照目标定义 `CALENDAR_HANDWRITTEN`，将模型类型别名切换到
`handwritten_model`，并使用其 Prepare/GetCalendar 构建接口。驱动、采样、检查、
终止和计时代码共用，不增加运行时选择分支。Controller 提供统一的 Calendar 访问。

`DriveStimuli()` 在 Work 阶段显式调用 GFIR 生成的 `Calendar::Tick`，传入当拍 offers 和九个头部。输入预先读入；驱动不做路由、时隙选择或链路容量决策。方法调用在当前线程同步完成，目标模块自身的 Work 不会再次执行 Tick。

`CheckOutputs()` 查看前一拍已提交的注入掩码，验证它与当拍 offers 一致，再记录实际接受的源 flit 和已验证的非零注入掩码。内置流量最后一次注入在第 12 拍，因此这些计数在 17 拍窗口结束前已完整收集。`OutputsChecked` 的单位是非零注入掩码，不是本地交付数。主程序在每次 Step 后采样六个决策输出，测试脚本验证完整轨迹，测速驱动累计源 flit、flit-hop 和本地交付。

游标和故障码在 ResetBench 清零；基类复位计数器及所有子模块。正常完成窗口或发生预约违约时 Done 返回 true，基类请求终止。默认死锁阈值 300 拍，超过最长 256 拍测试窗口；自测另外使用 1 拍阈值验证无进展死锁。

有用的路由传输通过 Calendar 中生成的 `gfir.mark_progress` 每拍标记一次进展；仅在 Debug 级别构造对应日志流。违约记录在 `calendar_bench/calendar` 日志中；测试台报告实际注入计数和验证掩码计数，生成模块报告生命周期次数。CSV 和性能结果只由主程序输出。

单线程执行。所有状态写入发生于 Work，队列推进和状态提交发生于 Xfer。可选 queue trace 逐拍包含 24 条队列的 staged/visible 状态；关闭 trace 后方可复位或关闭输出流。测试覆盖两套流量、延迟、分叉、全网取消、复位重放、终止、死锁、日志、报告和拓扑。

优化版由 Calendar 绑定全部队列的输入与输出端；九个 Router 实例共享一个无状态类型，通过普通方法接收标量配置、返回决策。物理执行拓扑与逻辑 NoC 节点划分不同，队列名称及每拍内容保持一致。
