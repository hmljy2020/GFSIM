# 0025 — GFIR v0 的轻量实现

[0024](0024-gfir-v0-design.md) 的执行语义落地到独立的 [`tools/gfir`](../../tools/gfir/README.md) 编译器。使用真正的 MLIR dialect、SSA、arith 和 scf；自定义 operation/type 采用手写注册和 parser，不引入 TableGen 构建步骤、额外优化管线或另一层中间 AST。

C++ emitter 在一次静态遍历中解析类型、方法和连接，保留行为操作顺序，随后展开模块模板。仅验证生成代码所需的类型、接口、const、数组形状和静态拓扑；不推导就绪条件、不证明消费和并发安全、不插入仲裁。已有的系统身份和冻结验证继续由 GFSIM 负责。

相对语法草案，SSA 调用显式携带接收对象类型，数组下标携带 i32/i64 类型。这让每个 MLIR operation 可以独立解析，无需 parser 保存模块外部的隐含类型环境。局部 state 仍通过符号解析；方法统一为 `gfir.call`，不增加数组操作。

模块引用统一采用创建后绑定：`gfir_prepare` 创建完整实例层级，`gfir_bind_refs/gfir_connect` 完成引用，Build 随后调用标准 helpers。这样无须针对无环引用和循环引用维护两套构造路径。固定引用数组复制非 owning 指针到成员 `std::array`，不借用局部临时容器。

生成器使用从项目 `templates/SimModule.*.in` 生命周期骨架派生的专用展开模板，仍为每种模块生成头文件、实现和附近文档。编译器使用 MLIR 所需的 C++17，生成模型和 GFSIM 保持 C++11；两个构建相互独立。

验证集中在一个端到端 CTest：真实输入经解析、打印重读、生成、C++11 编译后运行，覆盖流水线和容器/引用模型。用少量非法输入验证翻译边界，不重复已有运行库测试，也不增加编译器尚不支持的 struct 消息测试。命令和当前支持范围见 [GFIR API](../API/GFIR.md)。
