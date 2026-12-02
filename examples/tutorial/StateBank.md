# StateBank

由 SimModule 模板展开的零端口模块。内部声明两个独立 SimState<int> 的定长数组，每个元素都以实例名加 field[index] 命名，显式接受相同初值。state 和数组都不进入 Objects，容量为 0。

Query(field) 返回 current；Propose(field,value) 写 pending。二者都是普通 method，在调用者线程同步执行，目标 Work 只调用空的 WorkChildren，不会自动产生写入。两个 worker 分别写两个独立元素是合法的；同一元素并发写仍由模型禁止。

Build、Xfer、Reset、ReportStat 逐个访问元素，跳过空的 state Work。只有 bank 自己的 Xfer 提交自己的字段，不访问其他模块或 queue。Reset 恢复保存的初值，table 地址和元素身份不变。

ReportStat 报告每个字段已提交的 value units。method 本身不追加共享日志计数；调用方负责记录有效 proposal 并 MarkProgress。没有 PURE 计算、queue trace 或独立 state 图节点；结束/死锁条件由 TableBench 负责。

tutorial_contract 验证逐拍 current/pending、禁用 caller 后 bank 不自行更新、串行及多个 worker 一致、Reset 和 state 不进入图。
