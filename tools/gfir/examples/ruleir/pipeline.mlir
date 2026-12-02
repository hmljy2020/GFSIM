// RuleIR reuses GFIR structure, types, calls and return operations.
module {
  gfir.module @Bank() {
    gfir.state @total : i32 = 0
    ruleir.method @Get() -> i32 attributes {const} {
      %v = gfir.call @total::@read() : () -> i32
      gfir.return %v : i32
    }
    ruleir.method @Set(%v: i32) {
      gfir.call @total::@write(%v) : (i32) -> ()
      gfir.return
    }
  }
  gfir.module @Source(out %output: i32) {
    gfir.state @sent : i32 = 0
    ruleir.rule @Send() {
      ruleir.guard {
        %n = gfir.call @sent::@read() : () -> i32
        %three = arith.constant 3 : i32
        %more = arith.cmpi ult, %n, %three : i32
        gfir.return %more : i1
      }
      %n = gfir.call @sent::@read() : () -> i32
      %one = arith.constant 1 : i32
      %next = arith.addi %n, %one : i32
      gfir.call %output::@write(%next) : !gfir.queue<i32, out>, (i32) -> ()
      gfir.call @sent::@write(%next) : (i32) -> ()
      gfir.mark_progress
      gfir.return
    }
    gfir.work {
      %fired = gfir.call @self::@Send() : () -> i1
    }
    gfir.method @Sent() -> i32 attributes {const} {
      %n = gfir.call @sent::@read() : () -> i32
      gfir.return %n : i32
    }
  }
  gfir.module @Writer(out %output: i32) {
    ruleir.method @Put(%value: i32) -> i32 {
      ruleir.guard {
        %zero = arith.constant 0 : i32
        %positive = arith.cmpi ugt, %value, %zero : i32
        gfir.return %positive : i1
      }
      gfir.call %output::@write(%value) : !gfir.queue<i32, out>, (i32) -> ()
      gfir.return %value : i32
    }
  }
  gfir.module @Relay(ref %writer: !gfir.module_ref<@Writer>) {
    ruleir.method @Disabled(%value: i32) -> i32 {
      ruleir.guard {
        %false = arith.constant false
        gfir.return %false : i1
      }
      gfir.return %value : i32
    }
    ruleir.method @Forward(%value: i32) -> i32 {
      %limit = arith.constant 100 : i32
      %small = arith.cmpi ult, %value, %limit : i32
      %result = scf.if %small -> (i32) {
        %v = gfir.call %writer::@Put(%value) : !gfir.module_ref<@Writer>, (i32) -> i32
        scf.yield %v : i32
      } else {
        %v = gfir.call @self::@Disabled(%value) : (i32) -> i32
        scf.yield %v : i32
      }
      gfir.return %result : i32
    }
  }
  gfir.module @Worker(in %input: i32, ref %bank: !gfir.module_ref<@Bank>, ref %relay: !gfir.module_ref<@Relay>) {
    gfir.state @oldVisible : i1 = true
    gfir.state @returned : i32 = 0
    ruleir.method @Process() {
      %x = gfir.call %input::@peek() : !gfir.queue<i32, in>, () -> i32
      %old = gfir.call %bank::@Get() : !gfir.module_ref<@Bank>, () -> i32
      %next = arith.addi %old, %x : i32
      %echo = gfir.call %relay::@Forward(%next) : !gfir.module_ref<@Relay>, (i32) -> i32
      gfir.call @returned::@write(%echo) : (i32) -> ()
      gfir.call %bank::@Set(%next) : !gfir.module_ref<@Bank>, (i32) -> ()
      %stillOld = gfir.call %bank::@Get() : !gfir.module_ref<@Bank>, () -> i32
      %ok = arith.cmpi eq, %old, %stillOld : i32
      gfir.call @oldVisible::@write(%ok) : (i1) -> ()
      gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()
      gfir.mark_progress
      gfir.return
    }
    ruleir.rule @Advance() {
      gfir.call @self::@Process() : () -> ()
      gfir.return
    }
    gfir.work {
      %fired = gfir.call @self::@Advance() : () -> i1
    }
    gfir.method @OldVisible() -> i1 attributes {const} {
      %v = gfir.call @oldVisible::@read() : () -> i1
      gfir.return %v : i1
    }
    gfir.method @Returned() -> i32 attributes {const} {
      %v = gfir.call @returned::@read() : () -> i32
      gfir.return %v : i32
    }
  }
  gfir.module @Sink(in %input: i32) {
    gfir.state @ticks : i32 = 0
    gfir.state @received : i32 = 0
    gfir.state @values[3] : i32 = 0
    ruleir.rule @Receive() {
      ruleir.guard {
        %tick = gfir.call @ticks::@read() : () -> i32
        %five = arith.constant 5 : i32
        %enabled = arith.cmpi uge, %tick, %five : i32
        gfir.return %enabled : i1
      }
      %n = gfir.call @received::@read() : () -> i32
      %value = gfir.call %input::@peek() : !gfir.queue<i32, in>, () -> i32
      gfir.call @values[%n : i32]::@write(%value) : (i32) -> ()
      %one = arith.constant 1 : i32
      %next = arith.addi %n, %one : i32
      gfir.call @received::@write(%next) : (i32) -> ()
      gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()
      gfir.mark_progress
      gfir.return
    }
    gfir.work {
      %tick = gfir.call @ticks::@read() : () -> i32
      %one = arith.constant 1 : i32
      %next = arith.addi %tick, %one : i32
      gfir.call @ticks::@write(%next) : (i32) -> ()
      %fired = gfir.call @self::@Receive() : () -> i1
    }
    gfir.method @Count() -> i32 attributes {const} {
      %n = gfir.call @received::@read() : () -> i32
      gfir.return %n : i32
    }
    gfir.method @Value(%i: i32) -> i32 attributes {const} {
      %v = gfir.call @values[%i : i32]::@read() : () -> i32
      gfir.return %v : i32
    }
  }
  // Fixed arrays remain containers. Calls use an ordinary dynamic index.
  gfir.module @Cell() {
    gfir.state @value : i32 = 0
    ruleir.method @Get() -> i32 attributes {const} {
      %v = gfir.call @value::@read() : () -> i32
      gfir.return %v : i32
    }
    ruleir.method @Add(%amount: i32) -> i32 {
      ruleir.guard {
        %zero = arith.constant 0 : i32
        %positive = arith.cmpi ugt, %amount, %zero : i32
        gfir.return %positive : i1
      }
      %v = gfir.call @value::@read() : () -> i32
      %next = arith.addi %v, %amount : i32
      gfir.call @value::@write(%next) : (i32) -> ()
      gfir.return %next : i32
    }
  }
  gfir.module @ArrayDriver(ref %cells: !gfir.array<2 x !gfir.module_ref<@Cell>>) {
    gfir.state @index : i32 = 0
    ruleir.rule @Update(%amount: i32) {
      ruleir.guard {
        %i = gfir.call @index::@read() : () -> i32
        %two = arith.constant 2 : i32
        %valid = arith.cmpi ult, %i, %two : i32
        gfir.return %valid : i1
      }
      %i = gfir.call @index::@read() : () -> i32
      %old = gfir.call %cells[%i : i32]::@Get() : !gfir.array<2 x !gfir.module_ref<@Cell>>, () -> i32
      %zero = arith.constant 0 : i32
      %one = arith.constant 1 : i32
      %first = arith.cmpi eq, %i, %zero : i32
      %delta = scf.if %first -> (i32) {
        %v = arith.addi %old, %amount : i32
        scf.yield %v : i32
      } else {
        %v = arith.addi %amount, %one : i32
        scf.yield %v : i32
      }
      %result = gfir.call %cells[%i : i32]::@Add(%delta) : !gfir.array<2 x !gfir.module_ref<@Cell>>, (i32) -> i32
      %next = arith.addi %i, %one : i32
      gfir.call @index::@write(%next) : (i32) -> ()
      gfir.mark_progress
      gfir.return
    }
    gfir.work {
      %two = arith.constant 2 : i32
      %fired = gfir.call @self::@Update(%two) : (i32) -> i1
    }
  }
  gfir.module @ArrayTop() {
    gfir.instance @cells[2] of @Cell {}
    gfir.instance @driver of @ArrayDriver {cells = @cells}
  }
  gfir.module @RulePipeline() {
    gfir.queue @requests : i32 {capacity = 1, latency = 1}
    gfir.queue @responses : i32 {capacity = 1, latency = 2}
    gfir.instance @bank of @Bank {}
    gfir.instance @source of @Source {output = @requests}
    gfir.instance @worker of @Worker {input = @requests, bank = @bank, relay = @relay}
    gfir.instance @relay of @Relay {writer = @writer}
    gfir.instance @writer of @Writer {output = @responses}
    gfir.instance @sink of @Sink {input = @responses}
  }
}
