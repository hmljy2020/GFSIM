# TableBench

从父模块模板展开 Build，派生 SimTestbench。内部 BankTable 保存两个 StateBank*；数组直接作为模块成员，生命周期覆盖所有 caller。AddSubmodule 持有两个 bank 和两个 caller，容量为 4，没有物理 queue。bank 的 state 数组不计容量。

Build 先完整填充 banks_，bank_0 初值 10、bank_1 初值 20，再给两个 TableCaller 传 &banks_，分别指定 field 0 和 1。测试台自己也 BindModule 两个 bank，用于 Work 中查询；因此总共有六条虚线 method 边，只有四个 child 任务。

DriveStimuli 为空：刺激由 caller 产生，StimuliSent 保持 0。CheckOutputs 在每拍 children Work 之后检查前一边界的 current，前四拍不把重复观察计为进展。第 5 拍验证最终四个值 12/12/22/22，各 RecordOutputChecked 一次后 Done，基类请求终止。基础检查失败抛出 GFSIM_ASSERT，不依赖日志判断正确性。

ReportStat 使用基类检查条目统计及子模块字段/写入报告。ResetBench 无附加数据，基类遍历孩子恢复初值与诊断计数；不能重新分配 table。没有 queue snapshot 或额外 trace，正常阈值 8；disabled caller 时阈值 2 检测无进展。

选择本测试台为并行父模块后，四个直接子树按注册顺序轮流分配，method 边不改变分配。tutorial_contract 比较串行与 1/2/4 worker 每拍值、Reset 重放、对象容量、图边、终止与死锁。控制线程在 Step 返回后可以通过 Values 查看状态，Xfer 中不调用它。
