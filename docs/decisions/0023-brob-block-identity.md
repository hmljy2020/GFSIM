# 0023 — Block identities in the reorder buffer example

## Decision

Use the existing gfsim::RID value/wrap/valid record as a block identity (BID).
No generic-library change or globally ordered RID operator is introduced.
Keep cumulative head/tail sequences internally. A sequence s maps to
RID(s % depth, (s / depth) % 2 != 0), including non-power-of-two depths.

Keep combinational GetAcceptedCount followed by an exact-prefix Allocate call.
Allocate now returns array<RID, 4>: the submitted prefix is valid, unused lanes
are invalid. This is identity output, not a second capacity grant. Validate the
whole submission before writes. Store each BID in an independent embedded
SimState<RID>; returned values are available during the call, but entry queries
still see old current until owner Xfer. An empty submission returns invalid lanes.

Complete uses SimQueue<BlockCompletion>. Each source-created message contains
RID rid, enabling the existing default queue RID extractor. Index by rid.value
only after checking valid and bounds. Require a non-Free entry, exact BID equality,
and Allocated status before consuming or staging completion. This replaces
pointer scanning. Retirement still forwards the original immutable Block and
sets status Free; a retained BID in a Free slot is not a live identity.

IsOlder validates both current live identities in this BROB, then compares value
ascending when wrap is equal and descending when wrap differs. Equal BIDs are
not older. A single stream with ordered allocation/retirement has at most depth
consecutive live sequences, so distinct live sequences differ by less than depth.
Do not use this comparison for arbitrary historical IDs or across streams.

One wrap bit repeats after two laps. Neither BID equality nor a live-entry check
can recognize an arbitrarily delayed old message after such aliasing. The producer
contract permits exactly one completion per allocation and no obsolete messages
surviving two laps or Reset. Flush, cancellation, replay, multi-thread contexts,
and stronger generation identities are separate future work. Invalid, mismatched,
freed and duplicate completions assert; this is not a recovery protocol.

The allocation caller alone writes entry BID and tail; completion and retirement
write only their disjoint current-state classes. The existing two barriers suffice.
Keep all state commits in the owner's Xfer and all queries/calls in Work.

## Validation

Extend the existing brob CTest target with expected allocation IDs, unused lane
validity, batch crossing a physical boundary, 0-to-1 and 1-to-0 wrap comparisons,
exact identity validation, malformed/duplicate/previous-incarnation completion
rejection, and serial/two-worker coverage. A bench-only allocationInterval controls
stimulus spacing to make batch crossing observable; the default remains one cycle.
Existing flow, capacity, reset, backpressure, and termination tests still apply.
The two-queue topology is unchanged; completion formatting now preserves all RID
fields, and module durations include BID beside the original observation label.
