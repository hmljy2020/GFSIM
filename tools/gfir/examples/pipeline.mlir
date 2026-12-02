// Complete, executable v0 model: generated hierarchy, explicit readiness,
// synchronous methods, delayed queue read, and independent state-array fields.
module {
  gfir.module @Bank() {
    gfir.state @total : i32 = 0
    gfir.method @Get() -> i32 attributes {const} {
      %v = gfir.call @total::@read() : () -> i32
      gfir.return %v : i32
    }
    gfir.method @Set(%next: i32) {
      gfir.call @total::@write(%next) : (i32) -> ()
      gfir.return
    }
  }
  gfir.module @Source(out %output: i32) {
    gfir.state @sent : i32 = 0
    gfir.work {
      %n = gfir.call @sent::@read() : () -> i32
      %three = arith.constant 3 : i32
      %more = arith.cmpi ult, %n, %three : i32
      %full = gfir.call %output::@full() : !gfir.queue<i32, out>, () -> i1
      %true = arith.constant true
      %space = arith.xori %full, %true : i1
      %ready = arith.andi %more, %space : i1
      scf.if %ready {
        %one = arith.constant 1 : i32
        %next = arith.addi %n, %one : i32
        gfir.call %output::@write(%next) : !gfir.queue<i32, out>, (i32) -> ()
        gfir.call @sent::@write(%next) : (i32) -> ()
        gfir.mark_progress
      }
    }
    gfir.method @Sent() -> i32 attributes {const} {
      %n = gfir.call @sent::@read() : () -> i32
      gfir.return %n : i32
    }
  }
  gfir.module @Worker(in %input: i32, out %output: i32, ref %bank: !gfir.module_ref<@Bank>) {
    gfir.state @oldVisible : i1 = true
    gfir.work {
      %empty = gfir.call %input::@empty() : !gfir.queue<i32, in>, () -> i1
      %full = gfir.call %output::@full() : !gfir.queue<i32, out>, () -> i1
      %blocked = arith.ori %empty, %full : i1
      %true = arith.constant true
      %ready = arith.xori %blocked, %true : i1
      scf.if %ready {
        %x = gfir.call %input::@peek() : !gfir.queue<i32, in>, () -> i32
        %old = gfir.call %bank::@Get() : !gfir.module_ref<@Bank>, () -> i32
        %next = arith.addi %old, %x : i32
        gfir.call %output::@write(%next) : !gfir.queue<i32, out>, (i32) -> ()
        gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()
        gfir.call %bank::@Set(%next) : !gfir.module_ref<@Bank>, (i32) -> ()
        %stillOld = gfir.call %bank::@Get() : !gfir.module_ref<@Bank>, () -> i32
        %ok = arith.cmpi eq, %stillOld, %old : i32
        gfir.call @oldVisible::@write(%ok) : (i1) -> ()
        gfir.mark_progress
      }
    }
    gfir.method @OldVisible() -> i1 attributes {const} {
      %ok = gfir.call @oldVisible::@read() : () -> i1
      gfir.return %ok : i1
    }
  }
  gfir.module @Sink(in %input: i32) {
    gfir.state @ticks : i32 = 0
    gfir.state @received : i32 = 0
    gfir.state @values[3] : i32 = 0
    gfir.state @readVisible : i1 = true
    gfir.work {
      %tick = gfir.call @ticks::@read() : () -> i32
      %one = arith.constant 1 : i32
      %nextTick = arith.addi %tick, %one : i32
      gfir.call @ticks::@write(%nextTick) : (i32) -> ()
      %five = arith.constant 5 : i32
      %enabled = arith.cmpi uge, %tick, %five : i32
      %empty = gfir.call %input::@empty() : !gfir.queue<i32, in>, () -> i1
      %true = arith.constant true
      %data = arith.xori %empty, %true : i1
      %ready = arith.andi %enabled, %data : i1
      scf.if %ready {
        %n = gfir.call @received::@read() : () -> i32
        %value = gfir.call %input::@read() : !gfir.queue<i32, in>, () -> i32
        %again = gfir.call %input::@peek() : !gfir.queue<i32, in>, () -> i32
        %ok = arith.cmpi eq, %value, %again : i32
        gfir.call @readVisible::@write(%ok) : (i1) -> ()
        gfir.call @values[%n : i32]::@write(%value) : (i32) -> ()
        %next = arith.addi %n, %one : i32
        gfir.call @received::@write(%next) : (i32) -> ()
        gfir.mark_progress
      }
    }
    gfir.method @Count() -> i32 attributes {const} {
      %n = gfir.call @received::@read() : () -> i32
      gfir.return %n : i32
    }
    gfir.method @Value(%i: i32) -> i32 attributes {const} {
      %v = gfir.call @values[%i : i32]::@read() : () -> i32
      gfir.return %v : i32
    }
    gfir.method @ReadVisible() -> i1 attributes {const} {
      %ok = gfir.call @readVisible::@read() : () -> i1
      gfir.return %ok : i1
    }
  }
  gfir.module @Pipeline() {
    gfir.queue @requests : i32 {capacity = 1, latency = 1}
    gfir.queue @responses : i32 {capacity = 1, latency = 1}
    gfir.instance @bank of @Bank {}
    gfir.instance @source of @Source {output = @requests}
    gfir.instance @worker of @Worker {input = @requests, output = @responses, bank = @bank}
    gfir.instance @sink of @Sink {input = @responses}
  }
}
