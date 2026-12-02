# ScalarBench

从模块模板的父层 Build 结构展开，派生 SimTestbench；继承基类的四个固定生命周期，实现刺激/检查 hook。

Build 的容量为 3：requests、results 两条 queue 加一个 Accumulator。测试台是 requests 的 OUTPUT 生产者、results 的 INPUT 消费者，Accumulator 为另一端。requests 容量 2，results 容量 1，默认延迟 1。只有根注册到 SimSystem。

DriveStimuli 按序成功发送 1、2、3，之后才 RecordStimulus；CheckOutputs 验证 1、3、6，提出 Pop 后仍断言本拍可见值未变，随后 RecordOutputChecked。Done 在检查三项后成立，由基类请求终止。预计第 7 拍完成。普通诊断 Getter Total 只供控制线程在 Step 后使用。

ResetBench 无额外数据；基类重置统计并遍历 queues/children。报告发送条目数与检查条目数，均自 Reset 起累计；刺激和检查事件记录稳定的 stimulus/check stage，并标记有效进展。标量 queue 默认 formatter 即可，每拍 trace 由系统统一采样。

正常死锁阈值 8。enabled=false 用于测试无刺激时阈值 2 的死锁；tutorial_contract 同时验证两次 Reset 重放、串并行一致性和对象容量。没有额外 PURE/helper 或 module 调用绑定。
