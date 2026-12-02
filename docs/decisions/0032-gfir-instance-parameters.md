# 0032：GFIR 标量实例常量

状态：已实现。日期：2026-12-02。

普通 Mesh 的不同节点共享路由算法，但坐标和实际方向不同。使用
`gfir.param @name : type = default` 声明只读配置，实例连接表后以
`attributes {parameters = {name = value : type}}` 覆盖。参数使用现有 i1/i32/i64
标量；不支持表达式、参数数组或运行时修改。

参数生成普通 const C++ 成员，并通过构造函数传入。缺省值由生成的父模块选择，
实例数组的所有元素使用相同覆盖值。读取沿用 `gfir.call @name::@read()`，不新增
行为操作；write 被拒绝。参数不是 SimState，不产生对象、端口、线程任务、Xfer
提交或 Reset 操作，不能通过配置改变实例的静态对象形状。

构造函数顺序为 name、队列端口、标量参数、可选 system。现有无参数模块的接口
保持原状。模块引用仍在 Build 前绑定；实例的连接表仍只包含原有接口。

以普通 Mesh 的三种端口形状复用 40 个节点，验证不同坐标/方向的逐拍行为和 Reset。
原 GFIR containers 端到端用例同时检查默认值、实例数组覆盖值、打印重读及 Reset
保持配置。接口见 [GFIR API](../API/GFIR.md)。
