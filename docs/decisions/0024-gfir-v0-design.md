# 0024 — GFIR v0 设计方案

## 定位与决策

GFIR v0 是面向 GFSIM C++ 代码生成的 MLIR dialect，表达已经确定的静态模块结构和显式执行逻辑。上层 IR 负责推导就绪条件、组织事务与控制流、安排操作顺序及处理资源冲突；GFIR 保存这些结果，后端按现有 GFSIM API 和模块模板生成 C++11 模型。

模块引用和跨模块 method 调用属于 v0 的基本能力，与输入、输出队列一起构成模块接口。GFIR 不要求模块具有固定数量的端口，也不强制将结构模块和行为模块分开。

声明区分别描述 state、queue 和 module；行为区统一使用 `gfir.call 对象::@方法(...)`。方法根据接收对象的静态类型解析，保留相应 GFSIM API 的状态、消费和线程语义。

本方案细化 [0018 GFIR 对接建议](0018-gfir-integration.md) 的首版范围。首版实现已位于 [tools/gfir](../../tools/gfir/README.md)，使用手写 MLIR operation/type 注册、自定义 assembly parser 和直接 C++ emitter。本文片段说明设计；完整可执行输入与具体编码见 [GFIR API](../API/GFIR.md) 和 [examples](../../tools/gfir/examples/)。

## 分层与职责

```text
上层 IR
  │ 推导就绪条件、组织控制流、确定副作用顺序
  ▼
GFIR
  │ 明确的结构、队列操作、状态访问和 method 调用
  ▼
GFSIM C++ 后端
  │ 翻译操作、展开模板与生命周期
  ▼
GFSIM 模型
```

| 内容 | 负责方 |
| --- | --- |
| 就绪条件、事务划分、优先级、仲裁和冲突处理 | 上层 IR |
| 条件分支、计算、队列和状态操作的执行顺序 | GFIR 显式表达 |
| 类、构造函数、对象所有权、绑定和生命周期骨架 | GFSIM 后端 |
| Work/Xfer 调度、并行子树和两个阶段屏障 | GFSIM |

GFIR 后端不自动补就绪检查，不根据 peek 插入 pop，不根据 yield 推导输出，不重新排序有副作用的调用，也不自动加入锁、仲裁或事务回滚。没有隐含事务语义的 step 操作。队列到队列的原子事务纪律由上层落实为显式条件和操作次序。

## 首版范围

| 项目 | v0 范围 |
| --- | --- |
| 模块 | 静态定义、实例化、父子层级；一个模块可同时具有结构和行为 |
| 接口 | 任意数量的必需输入、输出和类型化模块引用，包括零接口 |
| 队列 | 标量 payload，静态容量和延迟，允许数据流环和自环 |
| 状态 | 有显式初值的标量 SimState，每个实例一个逻辑字段 |
| 数组 | 一维定长容器，沿用元素的声明与操作，通过下标选择元素 |
| 行为 | 每个模块至多一个 Work region，显式条件和有序操作 |
| 方法 | 普通成员方法、标量参数、零或一个标量返回值、显式同步调用 |
| 控制流 | 直线代码和 scf.if，可嵌套条件，不支持循环和任意跳转 |
| 运行 | 使用现有 GFSIM 调度；入口和 SimTestbench 先手写 |
| 后端 | 直接生成 C++11，不要求先经过其他 C++ 生成 dialect |

暂缓 struct 消息、动态或多维数组、浮点、可选接口、动态拓扑、任意外部 C++ 调用、guest memory 和 RID 恢复。声明中不保存可推导的对象容量，也不加入独立的调度语言。

## 模块定义与接口

gfir.module 定义模块类型，而 gfir.instance 表示父模块拥有的具体实例。定义中的端口名用于实例绑定，实例名用于运行时对象名称；同一个模块类型可以实例化多次。

```mlir
gfir.module @Worker(
    in  %input: i32,
    out %output: i32,
    ref %bank: !gfir.module_ref<@StateBank>
) {
    // 状态、内部队列、子模块、Work 和 method
}
```

in 和 out 后的 i32 表示 payload 类型；%input 和 %output 本身是队列端口引用，不是标量 SSA 数据。实际 block argument 使用 `!gfir.queue<i32, in>` 或 `!gfir.queue<i32, out>`，区分端口引用与 payload。模块引用不是队列，也不能被当成消息隐式传输。

| 接口 | C++ 成员与绑定 |
| --- | --- |
| in | `INPUT SimQueue<T>*`，构造时 `BindInput()` |
| out | `OUTPUT SimQueue<T>*`，构造时 `BindOutput()` |
| ref | `Target*`，通过 `BindModule()` 登记非 owning 引用 |
| const ref | `const Target*`，保留目标类型和只读限定 |

只读引用采用 `!gfir.module_ref<@StateBank, const>`。首版所有接口必须绑定，未连接接口不能静默变为 nullptr，也不能生成占位端口。

实例必须具有稳定、非空的名称。状态名称由所属实例名和字段名确定。后端维护稳定的 C++ 名称映射，对关键字、非法标识符或映射冲突进行转义或诊断。

## 子模块声明与连接

实例的绑定表直接表达连接，不单独引入 connect 操作。下面的 Source 和 Sink 是另外定义的模块，分别具有 out 和 in 队列端口。

```mlir
gfir.module @Top() {
    gfir.queue @requests : i32 {capacity = 2, latency = 1}
    gfir.queue @responses : i32 {capacity = 2, latency = 1}

    gfir.instance @bank of @StateBank {}
    gfir.instance @source of @Source {out = @requests}
    gfir.instance @worker of @Worker {
        input = @requests,
        output = @responses,
        bank = @bank
    }
    gfir.instance @sink of @Sink {in = @responses}
}
```

Top 拥有四个直接子模块和两条物理队列，因此生成 SetObjectCapacity(6)。worker 对 bank 的引用不增加对象数量，不创建第二个 StateBank，也不创建队列。

每条物理队列只创建一次，由声明它的父模块通过 AddInnerQueue() 持有。生产者和消费者取得同一个非 owning 指针。父模块仅拥有队列时，不调用 BindInput/BindOutput；绑定只登记实际的生产者和消费者。首版不引入将同一个队列端口逐层重复绑定的层级转接语义。

每个父模块的 Build 按以下步骤展开：

1. SetObjectCapacity 填写直接子模块数加本模块拥有的物理队列数。
2. 显式 Build 本地嵌入状态，创建并配置内部队列，通过 AddInnerQueue 保存所有权。
3. 创建直接子模块，传入已确定的队列和模块引用，完成必要的延后绑定。
4. 按稳定的 IR 实例顺序 AddSubmodule，构造次序可以因引用依赖而不同。
5. 调用 BuildInnerQueues，再调用 BuildChildren。

模块所有权层级必须无环，队列数据流和模块引用关系允许有环。首版实现统一采用先创建实例、再通过生成的构建期连接函数在调用方内部执行 BindModule，直接覆盖无环、循环及跨层级引用。整个构建协调过程必须在系统 Build 冻结前完成，运行期间不改变连接。

只有根模块注册到 SimSystem。入口负责选定根实例和系统配置；跨根引用的目标也必须在同一系统中。限定路径和构建期连接接口已在 [GFIR API](../API/GFIR.md) 中定义，不支持的引用形式会报错。

## 数组只作为容器

数组采用通用的 `!gfir.array<N x T>` 类型，只记录编译期固定长度和元素类型。数组不增加提交、调度、通信或所有权语义，也不新增 array.get、array.set、array.read、array.write 等操作。下标直接附着在 gfir.call 的接收对象上。

声明沿用现有操作，通过固定长度表示元素集合。以下方括号表示声明维度，不是新增操作：

```mlir
gfir.state @values[16] : i32 = 0
gfir.instance @banks[4] of @Bank {}
gfir.queue @links[4] : i32 {capacity = 2, latency = 1}
```

它们分别声明 16 个独立 state、4 个子模块和 4 条物理队列。长度必须为编译期正整数，每个元素有独立名称，如 values[0]、banks[0]。声明处的长度决定容器形状；状态的 i32 仍是每个 state 的值类型，不能将整个声明解释成单个数组值 state。

模块引用数组采用普通接口类型：

```mlir
gfir.module @Client(
    ref %banks: !gfir.array<4 x !gfir.module_ref<@Bank>>
) {
    // Work 中通过已有操作选择并调用目标。
}
```

父模块可以通过 `banks = @banks` 将实例集合绑定到该接口。绑定关系在 Build 期间固定，所有候选目标逐一 BindModule；运行时索引只选择已有目标。相同的定长容器规则也适用于队列端口集合，其每个元素独立 BindInput/BindOutput。连接使用编译期已知的元素或等长集合，不通过运行时下标改变拓扑。

运行时访问沿用现有操作。下面是各操作的独立示例，%i、%j、%k 和 %next 是此前产生的 SSA 值，队列就绪条件由上层另行显式生成：

```mlir
%old = gfir.call @values[%i : i32]::@read() : () -> i32
gfir.call @values[%i : i32]::@write(%next) : (i32) -> ()
%value = gfir.call %banks[%j : i32]::@Get() : !gfir.array<4 x !gfir.module_ref<@Bank>>, () -> i32
%empty = gfir.call %inputs[%k : i32]::@empty() : !gfir.array<4 x !gfir.queue<i32, in>>, () -> i1
gfir.call %outputs[%k : i32]::@write(%next) : !gfir.array<4 x !gfir.queue<i32, out>>, (i32) -> ()
gfir.call %inputs[%k : i32]::@pop() : !gfir.array<4 x !gfir.queue<i32, in>>, () -> ()
```

| 调用的接收对象与方法 | C++ 对应表达式 |
| --- | --- |
| state 元素的 read | `values_[i].Read()` |
| state 元素的 write | `values_[i].Write(next)` |
| module 元素的 Get | `banks_[j]->Get()`，这里 banks_ 是保存非 owning 指针的成员数组 |
| queue 元素的 empty | `inputs_[k]->Empty()` |
| queue 元素的 write | `outputs_[k]->Write(next)` |
| queue 元素的 pop | `inputs_[k]->Pop()` |

实现 MLIR operation 时，下标是 gfir.call 的显式 operand，与方法实参分开编码；标量接收对象具有零个下标 operand，一维数组接收对象具有一个。方括号中的下标附带其 i32/i64 类型；SSA 接收对象的类型写在调用签名前。这些标注让 MLIR parser 可以独立解析操作。方括号只是这些 operand 的可读 assembly 表达，不是在任意 SSA operand 中嵌入未建模的 C++ 表达式。前面的 arith 操作计算下标，调用按原顺序使用它，后端生成普通数组索引。

生成容器可以统一采用 `std::array`。状态元素直接存放 `SimState<T>`；模块和队列的连接容器保存类型化非 owning 指针。真正的子模块和物理队列仍通过 AddSubmodule/AddInnerQueue 持有，不因数组而改变所有权。首版按值传递并复制非 owning 指针数组到固定成员，不复制实际资源，也不保留指向 Build 局部临时数组的指针。

对象容量按实际元素计数：4 个新子模块计 4，4 条新物理队列计 4，已有目标的引用数组不计数，state 元素也不计数。owner 对每个 state 元素分别生成 Build、Xfer、Reset、ReportStat 调用；这属于生命周期展开，不需要 GFIR 数组循环操作。不能生成一个 `SimState<std::array<T, N>>` 来替代多个独立 state。

首版索引使用 i32 或 i64 的无符号数值解释。常量越界静态报错；动态索引在访问前通过 GFSIM_ASSERT 检查小于长度，检查发生在转换为宿主下标类型之前。边界检查不替代上层生成的队列就绪条件。不同数组下标可能选择同一对象，因此每拍消费次数和并发写限制都按实际元素身份判断，不能仅凭两个下标 SSA 值不同就认为互不冲突。

数组不提供整体状态提交、整体资源替换、复制模块、扩容、切片或隐含遍历。普通数据容器也不因加入 array 类型而获得新的读写指令；需要的值访问应使用其所在数据表示已有的操作，独立的数据数组处理不属于本次资源容器支持范围。

## 统一的类型化方法调用

行为操作统一为 `gfir.call receiver::@method(arguments)`。接收对象可以是所属模块内的 state 声明、合法的队列端口引用或经过 BindModule 登记的模块引用，也可以是这些对象的数组元素。调用本身不创建对象或绑定。

接收对象使用局部声明符号或接口引用表达，方法名由接收对象的静态类型解释。state 和 queue 方法来自固定的内建方法表，不需要用户重复定义 gfir.method；module 方法解析到目标模块定义中的 gfir.method，保留用户声明的名称和大小写。内建方法使用小写名称，后端明确映射到 GFSIM API，不能将任意未知名称直接拼接成 C++ 调用。

gfir.call 记录接收对象、可选数组下标、方法名和方法实参，结果使用普通 SSA 值。局部符号目标与接口引用目标是同一操作的两种接收对象编码；下标不属于被调方法的参数。首版以 `receiver` 符号属性或接收对象 operand、`has_receiver`/`has_index` 分段标记、方法名及尾部实参编码；翻译时检查接收对象唯一、类型正确。

| 接收对象 | 方法与签名 | GFSIM 对应与副作用 |
| --- | --- | --- |
| `state<T>` | `read() -> T` | `Read()`，返回 current，不写状态 |
| `state<T>` | `write(T) -> ()` | `Write(value)`，修改 pending |
| `queue<T>` | `empty() -> i1` | `Empty()`，查询可见输入是否为空 |
| `queue<T>` | `full() -> i1` 或 `full(i32) -> i1` | `Full(extra)`，查询所需写入额度，省略参数时 extra 为 0 |
| `queue<T>` | `peek() -> T` | `Peek()`，取得当前队首标量，不消费 |
| `queue<T>` | `read() -> T` | `Read()`，取得当前队首标量，同时请求阶段边界消费 |
| `queue<T>` | `write(T) -> ()` | `Write(value)`，暂存输出 |
| `queue<T>` | `pop() -> ()` | `Pop()`，请求阶段边界消费 |
| `module_ref<@M>` | M 中声明的方法签名 | 普通同步成员调用，副作用由该方法体决定 |

统一调用形式不统一不同对象的方法语义。state 的 read 是只读操作；queue 的 read 包含消费请求，与 peek 不等价。同拍不能对同一个输入先 read 再 pop，也不能重复 read；读取后当前可见队首仍保留到 Xfer，但消费请求已经登记。需要“读取、输出成功、再消费”的序列时，显式使用 peek、write、pop。

v0 将 queue 的 read 纳入固定方法表，要求上层在调用之前完成所有接纳检查。不得因方法名为 read 就标记调用为纯操作，也不得将其移到就绪检查之前。若模块自行声明名为 read 的 method，其含义仍由该模块定义决定，不套用 state 或 queue 的内建规则。

所有调用在编译期静态解析，生成直接的成员函数调用，不引入运行时字符串查找、动态分派或额外调度。内建方法表也不是开放整个 C++ API 的入口；Build、Work、Xfer、Reset、绑定和维护接口不能通过任意 gfir.call 绕过生命周期规则。

## 显式 Work 与队列调用

gfir.work 表达模块每拍主动执行的代码。就绪条件已经由上层生成，后端只翻译现有逻辑。

```mlir
gfir.module @Worker(
    in  %input: i32,
    out %output: i32,
    ref %bank: !gfir.module_ref<@StateBank>
) {
    gfir.work {
        %empty = gfir.call %input::@empty() : !gfir.queue<i32, in>, () -> i1
        %full = gfir.call %output::@full() : !gfir.queue<i32, out>, () -> i1
        %blocked = arith.ori %empty, %full : i1
        %true = arith.constant true
        %ready = arith.xori %blocked, %true : i1

        scf.if %ready {
            %x = gfir.call %input::@peek() : !gfir.queue<i32, in>, () -> i32
            %old = gfir.call %bank::@Get() : !gfir.module_ref<@StateBank>, () -> i32
            %next = arith.addi %old, %x : i32

            gfir.call %output::@write(%next) : !gfir.queue<i32, out>, (i32) -> ()
            gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()
            gfir.call %bank::@Set(%next) : !gfir.module_ref<@StateBank>, (i32) -> ()
            gfir.mark_progress
        }
    }
}
```

| 独立的运行控制操作 | GFSIM 对应与语义 |
| --- | --- |
| gfir.mark_progress | GetSim()->MarkProgress()，显式报告有效工作 |
| gfir.request_terminate | GetSim()->RequestTerminate(reason)，reason 为静态原因字符串 |

上层可以为同一输出的 N 次写入生成 full(N - 1) 调用，对应 Full(N - 1)。v0 的 extra 实参采用由 arith.constant 产生的非负 i32 常量，其值必须能由 GFSIM 参数类型表示；无参调用等价于 extra 为 0。GFIR 不隐式限制一个 Work 只有一个事务，但上层必须保证每个物理输入队列每拍至多一次 Pop/Read 请求，包括通过 module method 发起的请求。

Pop 不立刻改变当前可见队首、大小和 Empty 结果，也不返还本拍写入额度。Write 的数据到队列 Xfer 才按延迟发布；latency 为 0 或 1 都不能让消息在同一次 Work 内穿透到消费者。后端不能根据源代码顺序制造跨模块的同拍传播。

输出接纳条件、输入可读条件及其他阻塞条件必须在计算和副作用之前成立。背压时不得提前 Pop，不得提前修改 state。GFIR 不提供隐式回滚，方法调用也不是原子事务容器。

## 状态与跨模块方法

```mlir
gfir.module @StateBank() {
    gfir.state @value : i32 = 0

    gfir.method @Get() -> i32 attributes {const} {
        %v = gfir.call @value::@read() : () -> i32
        gfir.return %v : i32
    }

    gfir.method @Set(%next: i32) {
        gfir.call @value::@write(%next) : (i32) -> ()
        gfir.return
    }
}
```

state 生成私有 `SimState<T>` 成员，构造时提供显式初值。Read 返回 current，Write 只修改 pending；同拍写后再读仍是旧值。顺序写入以最后一次为准，重复 `Write(Read()+1)` 不累加。提交由 owner 的 Xfer 执行一次，Reset 恢复构造初值并清除 written 标志。

state 不进入 Objects、Submodules、根对象、DOT 节点或 worker 任务，不计入对象容量，也不自动获得 Parent/GetSim。owner 显式调用其 Build、Xfer、Reset、ReportStat，跳过空 Work。

gfir.method 生成普通成员函数，接收对象为 module 的 gfir.call 生成对指定实例的同步调用。方法不会因 BindModule 或目标 Work 自动执行，而是在调用方当前线程上运行。调用 Set 后立刻调用 Get 仍然读取旧 current，后端不得插入目标 Xfer 或把 pending 当成新 current。

method 可以访问状态，也可以执行合法的队列操作；引用本身不授予额外端点权限。对外调用仅用于 Work 及其调用链，不允许模型在 Xfer 中查询其他 owner 的状态或队列就绪条件。

const method 必须显式标记，首版按保守的只读契约检查：允许纯计算、state 的 read、合法的只读队列查询和对 const module method 的调用，不允许状态写入、队列写入或消费、进展或终止操作。queue 的 read 包含消费请求，不能出现在 const method 中；不能仅根据方法拼写或 C++ const 限定认定调用无副作用。

同一调用方的多个 method 调用共用同一条模块引用；不为每个方法重复 BindModule。首版拒绝同一调用方用多个接口重复绑定同一个目标。绑定后的指针和目标生命周期保持固定，const 引用只能调用 const method。

并行时，不同 worker 可以写不同的 SimState 实例，但不能并发写同一个实例。普通 method 的其他共享可变数据也必须满足并发访问约束。GFIR 后端不生成锁、原子变量或隐含仲裁。

## 生命周期与 C++ 生成

每种具体模块从 templates/SimModule.h.in、SimModule.cpp.in、SimModule.md.in 展开，生成同名 .h、.cpp 和相邻 .md。所有具体模块实现五个标准生命周期。

| 方法 | 生成内容 |
| --- | --- |
| 构造函数 | 稳定名称、状态初值、INPUT/OUTPUT 标记对应的绑定、类型化模块引用 |
| Build | 精确对象容量、对象创建与连接、状态 Build、BuildInnerQueues、BuildChildren |
| Work | 原顺序翻译 gfir.work，随后 WorkChildren；无 work 时仍生成遍历 |
| Xfer | 本地 state 各提交一次，然后 AdvanceInnerQueues、XferChildren |
| Reset | 状态和诊断计数器复位，然后 ResetInnerQueues、ResetChildren |
| ReportStat | 有单位与统计范围的报告、状态 ReportStat，然后 ReportChildren |

子模块 Work 的内容来自子模块自己的定义。父模块不内联或逐个显式调度孩子的 Work，统一使用 WorkChildren。局部阻塞不得跳过这一遍历；v0 的条件分支自然跳过受阻行为，若生成辅助函数，其 return 只能退出辅助函数。

Xfer 只提交本地状态并调用标准 helpers，不复制 Work 的条件，不查询队列，不调用跨模块行为。队列推进由 GFSIM 处理 owner 与 worker 的委派关系。系统保留 Work 完成后的屏障和 Xfer 完成后的屏障。

纯计算可提取为 PURE static helper，输入值显式传入，helper 不读模块状态、不访问队列。状态读取、队列读取和 method 调用保留在原执行位置，不跨过副作用或条件进行提取。

基础报告记录 Work 调用次数和直接出现在 Work 中的显式进展事件次数，并注明自 Reset 起的单位与范围；方法中的进展事件不修改共享诊断计数器；不能把没有事务定义的任意分支计作“成功事务”。日志使用 Log，报告使用 Report，禁止模块直接输出到 cout/cerr。mark_progress 只由 IR 中的显式操作生成，纯记账不自动视为有效进展。终止条件、死锁阈值以及 trace 开关先由入口或测试台配置，模块文档记录相应契约。

静态拓扑通过 AddSubmodule、AddInnerQueue、BindInput/BindOutput 和 BindModule 登记，沿用现有 DOT 与 trace 能力。方法引用生成虚线 method 边，不新增节点；state 不进入图。生成结果和绑定顺序应可重复。

## 操作与类型集合

| 类别 | 操作 |
| --- | --- |
| 结构 | gfir.module、gfir.queue、gfir.instance、gfir.state |
| 行为入口 | gfir.work |
| 模块方法定义 | gfir.method、gfir.return |
| 统一行为调用 | gfir.call，通过接收对象类型解析 state、queue 和 module 方法 |
| 运行控制 | gfir.mark_progress、gfir.request_terminate |
| 计算和条件 | 明确支持的 arith 子集、scf.if 及其必要的 region terminator |

首版值类型使用 i1、i32、i64。i1 对应 bool；i32/i64 用 std::uint32_t/std::uint64_t 存储固定位宽位模式，加减按模 2^N 计算，不能依赖 C++ 有符号溢出。首版算术白名单为常量、i32/i64 加减、整数位与或异或、整数比较；i1 用于布尔位运算和比较，不支持其算术加减。比较的有符号或无符号含义由 predicate 明确指定，后端须保留该含义，不能通过未经保证的越界有符号转换实现。

不支持的类型、运算或属性必须报错，包括尚未实现的 overflow flags。首版不接受任意 arith 操作后再尝试用近似的 C++ 表达式替代。

queue 和 module_ref 是结构引用，不能按普通整数值计算、返回或写入标量队列。state 使用所属模块内的声明符号解析；跨模块状态访问通过 method 表达。

未来加入 struct 消息时，按 GFSIM 的共享消息规则增加句柄类型，并在 queue 方法表中加入 front 到 Front() 的映射，继续使用 gfir.call：`SimQueue<T>` 的 T 仍是消息类型，源头分配一次，后续转发 shared_ptr，不能把现有标量 peek 的复制语义直接套用到大对象。

## 验证边界

GFIR verifier 和静态实例展开检查负责：

- 符号、名称、类型、状态初值、方法参数与返回值正确。
- gfir.call 的接收对象及数组元素类型可解析；内建方法存在于该类型的方法表，模块方法存在于目标定义；实参数量、类型、结果和 full 的常量额度合法。
- 实例接口完整，队列方向、payload 和模块引用目标类型匹配。
- 队列容量在 1..512，延迟符合 GFSIM 可接受的配置范围。
- 每条物理队列具有一个 owner、一个生产者和一个消费者，禁止悬空队列。
- 所有权层级无环；明显重复的模块绑定静态拒绝。引用别名的最终身份和跨根目标是否属于同一系统沿用 GFSIM 的 BindModule/Build 验证。
- const 引用和 method 的只读限制成立。
- 数组长度为编译期正整数，集合绑定长度和元素类型匹配；下标数量与类型正确，常量下标不越界。队列端点和模块引用检查展开到各元素。
- 队列和状态操作出现在合法的 Work 或 method 执行区域，声明不能动态执行。
- 仅使用 v0 支持的操作，不直接调用框架生命周期。

上层 lowering 负责，并通过模型测试验证：

- 所有输入、输出及其他阻塞条件在副作用前检查完毕。
- 输出接纳成功之后才消费输入；一次事务失败时不写、不 pop。
- 每个输入每拍至多一次消费请求，包括跨 method 调用链。
- 多次输出写入具有足够额度。
- method 的队列操作遵循端点和线程访问规则。
- 不并发写同一 SimState 或其他共享可变数据。
- 有效进展和终止事件准确，不以无效记账掩盖死锁。

v0 不证明任意控制流和调用链的事务安全，也不修复非法输入 IR。GFSIM 的运行时断言继续保留；静态检查不能被描述成覆盖全部模型语义的证明。

gfir.call 不因返回 SSA 值、方法名为 read 或目标具有 const 限定而自动成为纯操作。首版保守保留调用顺序，不执行通用副作用重排；未来添加 MLIR effects 接口时需根据解析后的接收对象类型和方法区分 current/pending、visible/staged 及模块方法体影响，不能错误标记为无副作用。

## 实现与验收

首版实现路径为 GFIR 解析与验证、静态实例检查、直接 C++ emitter、CMake 编译和 CTest。MLIR 依赖属于编译器工具链；GFSIM 库和生成模型不引入 MLIR 或其他模拟器的源代码、构建或命名依赖。

先验证以下生成模型：

| 模型 | 主要验收点 |
| --- | --- |
| 标量累加器 | 显式就绪检查、write/pop 次序、输入 1/2/3 得到 1/3/6、state 提交 |
| 模块引用与 Get/Set | 同步调用、同拍读旧值、owner Xfer、const 与绑定验证 |
| 父模块组合 | 精确容量、唯一队列 owner、子模块遍历、循环引用和连接验证 |
| 定长容器 | state 元素独立提交、下标 method 调用、队列元素访问、逐元素绑定和容量计数 |

测试使用手写 SimTestbench 和固定入口，记录实际发送与实际核验的数据。覆盖背压不消费、同拍可见性、Reset 重放、正常终止、无进展死锁、日志和报告，以及串行和合法并行模型的逐拍结果。统一调用测试区分 state 的 read 只读语义、queue 的 peek 观察语义和 read 延迟消费语义，并验证 read 后同拍再次 read/pop 被拒绝。负例覆盖未知方法、调用签名错误、连接错误、容量越界、类型错误、重复绑定和 const method 中调用 queue 的 read。拓扑检查同时验证 DOT 并用 Graphviz 渲染，trace 检查 staged/visible 内容和周期。

将来支持共享消息后，必须增加输出阻塞期间输入指针身份和 payload 保持不变的测试。标量测试不能替代共享句柄测试。

首版 parser、统一调用解析、静态连接检查和 C++ emitter 已实现。独立 CTest 将 [pipeline.mlir](../../tools/gfir/examples/pipeline.mlir) 与 [containers.mlir](../../tools/gfir/examples/containers.mlir) 解析、打印重读、生成并编译为 C++11 模型，再进行模拟验证；不对上层事务安全做全程序证明。现有 [中文教程](../../examples/tutorial/README.md)、[Accumulator](../../examples/tutorial/Accumulator.cpp) 和 [StateBank](../../examples/tutorial/StateBank.cpp) 继续提供手写 C++ 参考。

## 相关约定

- [GFSIM 项目规则](../../AGENTS.md)
- [GFIR 对接建议](0018-gfir-integration.md)
- [SimModule API](../API/SimModule.md)
- [SimQueue API](../API/SimQueue.md)
- [SimState API](../API/SimState.md)
- [模块方法引用](0017-module-method-bindings.md)
- [延迟消费语义](0019-delayed-queue-consumption.md)
- [队列 Xfer 入口](0020-queue-xfer-entrypoint.md)
- [RuleIR 的 rule 与分层 method guard 设计](0030-ruleir-guard-design.md)
