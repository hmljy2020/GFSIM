# RuleBench

Adapted from the SimModule templates using SimTestbench's lifecycle traversal.
The bench has no queue ports and owns one RulePipeline child, so its capacity
is exactly one. The generated pipeline owns two scalar queues and six child
modules. Source produces requests, Worker consumes requests, Writer produces
responses through synchronous method calls, and Sink consumes responses.

The source admits 1, 2, 3; the sink verifies accumulated results 1, 3, 6 after
waiting five cycles. Worker.Advance calls Process, Relay.Forward and Writer.Put.
Their generated guards retain that hierarchy. The bench checks parameter-based
rejection, an unselected disabled branch, full-output backpressure, retained
input values, action return values, and current/pending state visibility.
Source, Sink, Worker, Bank and Relay are non-owning BindModule targets; references
add no children or tasks. Only actual admissions and verified outputs count as
stimulus/check events. SimTestbench logs these events and reports counts since
Reset, and requests termination once all three outputs are checked. ResetBench
clears the three local counters; generated owners reset queues and state.

The runner uses a 20-cycle no-progress threshold, replays after Reset, checks
log/report output, saves complete every-cycle queue trace and DOT, and separately
runs a 1-cycle no-progress threshold case. Payloads are integers, not shared messages. This
example executes on one thread and does not introduce a scheduler or arbitration.
