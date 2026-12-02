module {
  gfir.module @Empty() {}
  gfir.module @Idle() { gfir.work {} }
  gfir.module @Cell() {
    gfir.param @tag : i32 = 7
    gfir.state @value : i32 = 0
    gfir.method @Tag() -> i32 attributes {const} {
      %v = gfir.call @tag::@read() : () -> i32
      gfir.return %v : i32
    }
    gfir.method @Get() -> i32 attributes {const} {
      %v = gfir.call @value::@read() : () -> i32
      gfir.return %v : i32
    }
    gfir.method @Set(%v: i32) {
      gfir.call @value::@write(%v) : (i32) -> ()
      gfir.return
    }
  }
  gfir.module @ArraySource(out %outputs: !gfir.array<2 x i32>) {
    gfir.state @selector : i32 = 0
    gfir.state @sent[2] : i1 = false
    gfir.work {
      %i = gfir.call @selector::@read() : () -> i32
      %one = arith.constant 1 : i32
      %next = arith.xori %i, %one : i32
      gfir.call @selector::@write(%next) : (i32) -> ()
      %sent = gfir.call @sent[%i : i32]::@read() : () -> i1
      %full = gfir.call %outputs[%i : i32]::@full(%one) : !gfir.array<2 x !gfir.queue<i32, out>>, (i32) -> i1
      %blocked = arith.ori %sent, %full : i1
      %true = arith.constant true
      %ready = arith.xori %blocked, %true : i1
      scf.if %ready {
        %seven = arith.constant 7 : i32
        %v = arith.addi %seven, %i : i32
        gfir.call %outputs[%i : i32]::@write(%v) : !gfir.array<2 x !gfir.queue<i32, out>>, (i32) -> ()
        gfir.call %outputs[%i : i32]::@write(%v) : !gfir.array<2 x !gfir.queue<i32, out>>, (i32) -> ()
        gfir.call @sent[%i : i32]::@write(%true) : (i1) -> ()
        gfir.mark_progress
      }
    }
  }
  gfir.module @Lane(in %input: i32, ref %bank: !gfir.module_ref<@Cell>) {
    gfir.state @received : i32 = 0
    gfir.work {
      %empty = gfir.call %input::@empty() : !gfir.queue<i32, in>, () -> i1
      %true = arith.constant true
      %ready = arith.xori %empty, %true : i1
      scf.if %ready {
        %v = gfir.call %input::@peek() : !gfir.queue<i32, in>, () -> i32
        %old = gfir.call %bank::@Get() : !gfir.module_ref<@Cell>, () -> i32
        %sum = arith.addi %old, %v : i32
        gfir.call %bank::@Set(%sum) : !gfir.module_ref<@Cell>, (i32) -> ()
        gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()
        %n = gfir.call @received::@read() : () -> i32
        %one = arith.constant 1 : i32
        %next = arith.addi %n, %one : i32
        gfir.call @received::@write(%next) : (i32) -> ()
        gfir.mark_progress
      }
    }
  }
  gfir.module @ArrayReader(ref %banks: !gfir.array<2 x !gfir.module_ref<@Cell, const>>) {
    gfir.method @At(%i: i64) -> i32 attributes {const} {
      %v = gfir.call %banks[%i : i64]::@Get() : !gfir.array<2 x !gfir.module_ref<@Cell, const>>, () -> i32
      gfir.return %v : i32
    }
  }
  gfir.module @Reader(ref %bank: !gfir.module_ref<@Cell, const>) {
    gfir.method @Get() -> i32 attributes {const} {
      %v = gfir.call %bank::@Get() : !gfir.module_ref<@Cell, const>, () -> i32
      gfir.return %v : i32
    }
  }
  gfir.module @Holder(ref %outside: !gfir.module_ref<@Cell>) {
    gfir.instance @nested of @Cell {}
    gfir.instance @reader of @Reader {bank = %outside}
  }
  gfir.module @Node(ref %peer: !gfir.module_ref<@Node, const>) {
    gfir.state @tick : i64 = 0
    gfir.work {
      %old = gfir.call %peer::@Get() : !gfir.module_ref<@Node, const>, () -> i64
      %one = arith.constant 1 : i64
      %next = arith.addi %old, %one : i64
      gfir.call @tick::@write(%next) : (i64) -> ()
    }
    gfir.method @Get() -> i64 attributes {const} {
      %v = gfir.call @tick::@read() : () -> i64
      gfir.return %v : i64
    }
  }
  gfir.module @Containers() {
    gfir.queue @links[2] : i32 {capacity = 2, latency = 2}
    gfir.instance @banks[2] of @Cell {} attributes {parameters = {tag = 17 : i32}}
    gfir.instance @source of @ArraySource {outputs = @links}
    gfir.instance @lanes[2] of @Lane {input = @links, bank = @banks}
    gfir.instance @reader of @ArrayReader {banks = @banks}
    gfir.instance @left of @Node {peer = @right}
    gfir.instance @right of @Node {peer = @left}
    gfir.instance @selfNode of @Node {peer = @selfNode}
    gfir.instance @holder of @Holder {outside = @banks[0]}
    gfir.instance @nestedReader of @Reader {bank = @holder::@nested}
  }
  gfir.module @Arithmetic() {
    gfir.state @bits : i64 = -1
    gfir.method @Evaluate(%a: i32, %b: i32) -> i32 attributes {const} {
      %less = arith.cmpi slt, %a, %b : i32
      %value = scf.if %less -> (i32) {
        %v = arith.addi %a, %b : i32
        scf.yield %v : i32
      } else {
        %v = arith.subi %a, %b : i32
        scf.yield %v : i32
      }
      gfir.return %value : i32
    }
    gfir.method @Bits() -> i64 attributes {const} {
      %v = gfir.call @bits::@read() : () -> i64
      %one = arith.constant 1 : i64
      %wrapped = arith.addi %v, %one : i64
      gfir.return %wrapped : i64
    }
  }
  gfir.module @Stop() {
    gfir.work {
      gfir.request_terminate "GFIR finished"
    }
  }
}
