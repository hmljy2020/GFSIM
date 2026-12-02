# 0021 — Minimal block reorder buffer example

## Context

A block scheduler contains several independently teachable mechanisms. Its first
example should isolate bounded allocation, completion tracking, and ordered
retirement without introducing a complete execution pipeline.

## Decision

Keep the example in examples/block_scheduler, outside the generic library.
BROB uses a fixed ring of entries and separate embedded SimState fields for each
handle, status, allocation timestamp, cumulative head/tail, and completion count.
Depth is configurable from 1 to 512; one logical block stream is modeled.

Allocation alone increments tail; retirement alone increments head. Occupancy is
derived as tail minus head, removing a shared read-modify-write occupancy field.
These uint64_t sequences also supply allocated/retired statistics without duplicate
counters. Only entry lookup takes sequence modulo depth. Empty and full remain
distinct even when their physical head/tail slots coincide. Sequence overflow
within a reset interval is unsupported; check the entire accepted batch before writes.

Use a synchronous Allocate method for a batch of up to four ordered requests.
One caller registered through BindModule submits at most once per Work phase.
Query GetAcceptedCount for a combinational grant, then submit only that prefix
through Allocate(batch, acceptedCount). Stage exactly those entries and one
tail update; leave unsubmitted objects at the caller for retry. Ignore unused
batch positions. Reject capacity violations before writes instead of silently
truncating the submission. Read tail inside BROB, not from caller arguments. Guard sequential repeated
calls without adding concurrency arbitration. Current reads remain unchanged until
owner Xfer. Allocation no longer has request/reply queues. Retain two typed queues
for completion and retirement. A fresh immutable Block originates at the bench;
retirement preserves its shared handle. Allocation establishes shared entry state
through the method; subsequent completion/retirement transport uses queues.
The BID extension in decision 0023 returns per-lane identities and sends separate
BID-only completion messages without modifying the original Block.

Expose GetAcceptedCount(requestCount) as a separate side-effect-free capacity
query, using the PURE AcceptCount helper. It reserves nothing;
only Allocate stages updates. This expresses count-based combinational admission
without a caller-owned credit counter or an extra modeled response cycle.
Use a compile-time AllocationWidth=4, fixed-bound lane loops, and request/grant
conditions to enable lanes. Model validation is separated into ValidateAllocation;
its duplicate checks have fixed 4x4 and 4x512 maximum bounds with depth masking.
This is a structural modeling choice, not a guarantee of compiler unrolling or
a claim that validation represents additional physical write ports.
The numeric Block label is for observation only. Decision 0023 replaces the initial
pointer-matched completion interface with a wrap-aware BID and exact live-entry
validation. Duplicate or unknown completions are model errors; canceled or
speculative work is outside this slice.

Each cycle can allocate up to four blocks through the explicit caller; BROB Work
can complete and retire at most one block each. Current state
alone controls readiness; full-to-not-full and complete-to-retire bypasses are
absent. Xfer publishes the independently staged head and tail updates.
A retirement frees a slot only after successful output admission. Allocation writes
only currently Free entries, completion only Allocated entries, and retirement
only the Completed head, so parallel method and owner work write disjoint state
instances. The allocation-call guard belongs exclusively to the sole caller;
quiescent Reset clears it. No locks, atomics, or framework changes are needed.

Completion lookup directly indexes a slot and validates its BID (decision 0023).
No rename, issue selection, execution, store draining, exception, flush,
non-flush frontier, multi-thread state, or group commit is modeled. The completion
producer must already have resolved any such completion prerequisites.

## Consequences and validation

This demonstrates out-of-order completion with in-order retirement using existing
queues and phase barriers; no framework or public library API change is needed.
The demonstration can reuse ring slots under its fresh-object and bounded-BID contracts,
but does not establish recovery semantics or realistic pipeline throughput.

A concrete testbench and parent keep topology and stimulus outside the component.
Tests cover four-wide and partial-prefix acceptance, zero acceptance, original
object retry, unchanged current observations inside Work, blocked queues, full-ring admission,
head-of-line blocking, ring reuse at depths 1 and 3, simultaneous allocation and
retirement, reset, termination/deadlock, ownership,
observability, and equivalent serial/two-worker results. CTest also runs the
example used in the documentation and renders its DOT graph when available.
