# 0020: Advance queues through Xfer

## Decision

Move SimQueue's boundary advancement from Work to Xfer. Work is empty and is
not scheduled. Modules continue issuing Write/Pop/Read during their Work;
queue Xfer commits pending consumption, refreshes write admission, and advances
delays and publication unless stalled. Reset and all data-access APIs retain
their existing behavior.

Both SimModule::AdvanceInnerQueues and the worker executor invoke queue Xfer.
Physical ownership, delegated queue assignment, advancement order and the two
system barriers remain unchanged. Each queue still advances once per cycle;
module Work never overlaps queue advancement.

## Migration

This supersedes the queue Work entry point described in decisions 0001, 0014
and 0019, without changing the consumption semantics of 0019. Direct users
replace queue.Work() with queue.Xfer(). Derived queues move advancement hooks
from their Work override to Xfer and call SimQueue<T>::Xfer(). Module Work
overrides and their calls remain unchanged.

Work does not forward to Xfer: invoking an evaluation phase must not silently
publish data, and a caller invoking both lifecycle methods must not advance
twice. No extra phase, synchronization, runtime guard or compatibility mode is
introduced. Raw maintenance APIs and FlushIf are outside this change.

## Validation

The delayed_consume test exercises both methods through SimObj, proving that
Work neither publishes data, decrements delays, commits consumption, clears
the pending flag nor restores capacity, while Xfer performs those operations.
Existing latency, stall, reset, admission and RID tests now advance with Xfer.
Parallel queue instrumentation overrides Xfer and continues checking thread
affinity, exactly-once advancement, overlapping worker commits and exceptions.
Run the full C++11 CTest suite and compile documentation examples.
