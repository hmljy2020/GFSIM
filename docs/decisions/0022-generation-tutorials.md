# 0022: Small annotated generation tutorials

Provide three independent runnable lessons under `examples/tutorial/`, with Chinese comments and a shared reading guide. Keep all teaching modules, their adjacent documents, entrypoints and focused tests in this directory. Each concrete module follows the existing three-file authoring template; checking roots derive from SimTestbench and use its fixed lifecycle hooks.

The progression is scalar queue transactions plus SimState, immutable shared-message forwarding under backpressure, and module/state tables with synchronous methods and optional parallel execution. Use the current SimQueue::Xfer advancement contract. Each lesson has explicit ownership, exact object counts, reset behavior, completion, progress and deadlock conditions; the table lesson has separate writers for separate state instances.

The examples illustrate generated C++ and do not introduce a GFIR parser, a new public library API, runtime table mutation, or a planner. Existing examples and unrelated workspace changes remain intact. The guide labels IR snippets as pseudocode and explains each phase's observable values.

Validation compiles all entrypoints as C++11. CTest compares each lesson cycle by cycle in serial and 1/2/4-worker configurations, reset replay, queue backpressure and pointer identity, ownership, logs/reports, completion and no-progress deadlock. Additional tests run the entrypoints, parse queue trace JSON, and render DOT when Graphviz is available. Full repository CTest remains the review gate.
