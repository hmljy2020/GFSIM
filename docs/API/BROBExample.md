# BROB example interface

This interface belongs to brob_example_model, not the generic gfsim library.
Include BROB.h or BROBSystem.h. All code requires C++11.

- Block(number) contains an immutable uint64_t observation label id.
- BROB(complete, retire, depth=4) binds a SimQueue<BlockCompletion> input and
  a SimQueue<Block> retirement output.
  Depth must be 1..512. A parent owns both queues with one producer/consumer each.
- BROB::AllocationWidth is the compile-time constant 4; AllocationBatch is
  std::array<std::shared_ptr<Block>, AllocationWidth>. AllocationIDs is
  std::array<gfsim::RID, AllocationWidth>, used for block identities (BIDs).
- unsigned GetAcceptedCount(unsigned requestCount) const is a side-effect-free
  current-state capacity query during Work or at a quiescent cycle boundary.
  Return min(requestCount, depth - Size()); count above 4 raises invalid_argument.
  Querying reserves no entries and consumes no allocation call. Repeated queries,
  including after Allocate in the same Work, observe the same current capacity.
  This query does not validate request objects or authorize multiple allocators.
- AllocationIDs Allocate(const AllocationBatch& requests, unsigned acceptedCount) submits
  exactly an already-granted prefix during Work. Bind the target through BindModule.
  One caller may submit at most one batch per cycle; multiple concurrent callers
  are unsupported. Repeated submissions assert, including after an explicit empty
  submission. A caller normally skips Allocate when the grant is zero.
- acceptedCount is 0..4. Only the submitted prefix must be non-null and oldest-first;
  the remaining positions are ignored and may be null. Invalid count/null raises
  invalid_argument. Duplicate submitted objects or live reallocation assert.
  Fresh objects are required per allocation. Tail is read internally.
- Submission exceeding current free capacity asserts before any pending writes;
  Allocate never truncates the submitted count. It immediately returns valid BIDs
  for that prefix; unused result lanes are invalid. An empty submission returns
  all invalid lanes. The caller
  queries GetAcceptedCount first, submits that prefix when ready, then consumes
  exactly those requests. Unsubmitted objects stay at the caller for retry.
  No payload is modified. Tail is staged once by acceptedCount. Space released by
  same-cycle retirement is unavailable. Empty submission makes no progress.
  Allocation loops have fixed bounds with lane enables.
- Size(), Allocated(), Completed(), Retired() read committed current values during
  Work or at quiescent cycle boundaries, including immediately after Allocate.
  Owner Xfer commits the new entries and tail. Size derives tail minus head;
  only slot indexing uses modulo depth. Sequence overflow is guarded before writes.
- For each accepted sequence s, BID.value = s % depth and BID.wrap = (s / depth) % 2.
  The entry stores its BID in an independent SimState<RID>; method results are
  available immediately, while current entry state changes only in Xfer.
- BlockCompletion(bid) contains a RID rid field. The completion producer creates
  one shared BlockCompletion message per completion. BROB indexes by rid.value,
  checks valid/range, exact entry BID, and Allocated status before updating or
  consuming. Invalid, stale, unknown and duplicate completions assert. It no
  longer searches for a matching Block pointer. Retirement still forwards the
  original immutable Block. Completion can be enqueued in the allocation cycle
  because the queue and entry both publish at Xfer.
- bool IsOlder(left, right) const is a current-state query restricted to live BIDs
  in this single BROB. It validates both entries, then compares value ascending
  for equal wraps and descending for different wraps. Equal BIDs are not older.
  A newly returned BID is not queryable until allocation commits. Freed, invalid,
  out-of-range and mismatched identities assert.
- One wrap bit is not a permanent generation identifier: after two laps the BID
  repeats. Exactly one completion is allowed per allocation; no obsolete message
  may survive two laps or Reset. No flush, cancellation, execution, multi-thread,
  or architecture commit interface is provided. The common RID API is unchanged;
  its default is invalid and equality includes valid.
- BROBSystem(&sim, depth=4, scenario=BROBScenario()) owns BROB, BROBBench, and two
  queues. Register only the root. DOT includes a bench-to-BROB method edge.
- BROBScenario has completionOrder (permutation of 0..N-1), allocationWidth (1..4,
  default 4), allocationInterval (positive cycles, default 1), completeAfterCycle
  and retireAfterCycle. Allocation stimulus runs on cycles 1, 1+interval, etc. Choose an order compatible
  with the allocation window and a deadlock threshold allowing intentional delays.
- BROBBench::Requests(), BIDs() and RetirementOrder() are read-only driver observations
  at quiescent boundaries; Requests includes unsent source objects, while BIDs
  contains only accepted allocation results. Reset clears
  them, all counters, queues, and the allocation method call guard.

The direct-call usage in [BROBBench.cpp](../../examples/block_scheduler/BROBBench.cpp)
and executable [main.cpp](../../examples/block_scheduler/main.cpp) compile in CTest.
See [component contract](../../examples/block_scheduler/BROB.md),
[run guide](../../examples/block_scheduler/BROBSystem.md), and
[initial design decision](../decisions/0021-minimal-block-reorder-buffer.md), and
[BID decision](../decisions/0023-brob-block-identity.md).
