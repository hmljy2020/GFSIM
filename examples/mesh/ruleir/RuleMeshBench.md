# RuleMeshBench

Adapted from the SimModule templates using SimTestbench lifecycle helpers. The
bench owns one generated RuleMesh child and binds its Traffic adapter for queue
access. RuleMesh owns all 214 physical queues and 41 child modules: 40 routers
and the adapter. Each router has only its actual 3, 4 or 5 input/output pairs.

The workload matches the ordinary MeshBench: each of 40 sources sends one packet
to each other node. Queue capacity is 2 and latency is 1. Destination order,
source admission, XY routing and output round-robin order are preserved. An i64
carries packet ID, source, destination and hop count; it does not carry shared
pointer identity. Each output has its own rule and cursor state. Cursor updates
only on successful forwarding; consumers free capacity at Xfer, not in Work.

DriveStimuli records only admitted injections; CheckOutputs verifies destination,
ID, uniqueness, Manhattan hops and delivery time before consuming and counting
an output. RecordStimulus/RecordOutputChecked provide progress and event logs.
Routers mark progress only when their output rule fires. Done terminates after
1,560 deliveries; the runner sets the no-progress threshold to 32 cycles. Reset
clears bench counters and timings, while generated owners reset state and queues;
immutable router coordinates/directions survive Reset. Reports use cycles,
delivered hops and cycles per delivered packet. Validation captures complete
queue snapshots and compares them with the ordinary model after decoding i64.
Benchmark runs disable trace and logging and include Reset plus simulation and
per-packet checks, excluding Build and cross-model comparison.
The no-progress check stalls all queues: 80 initial injections fill their
capacity, then a two-cycle threshold detects deadlock at cycle 4.
