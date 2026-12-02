# PipelineBench

Handwritten SimTestbench for generated Pipeline. Its only owned object is the
pipeline; generated code owns the queues and concrete modules. The source emits
1, 2, 3 and the sink must observe 1, 3, 6. Stimuli are counted only after source
admission; outputs only after the sink commits them. The bench binds the four
method targets and observes current state during Work. SimTestbench supplies
Work/Xfer/Reset/ReportStat traversal. ResetBench clears only bench counters.

Sink waits five cycles, forcing backpressure. Work must preserve the waiting
input and bank state. The bench verifies delayed state and queue visibility,
then requests completion after three checked outputs. The runner uses a
20-cycle no-progress threshold, compares serial/parallel cycle signatures,
replays after Reset, and separately verifies a deliberate no-progress model.
Logs use the inherited stimulus/check stages; reports count admitted writes
and verified output entries. Trace uses complete every-cycle snapshots.
