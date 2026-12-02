# Milestone 06 — Bounded page-backed kernel heap

## Implementation

- Reserve a 16 MiB canonical virtual-address window for kernel heap use.
- Map physical pages on demand using PMM allocations and the active VMM mapper.
- Keep heap pages supervisor-only, writable and non-executable.
- Align payloads to 16 bytes and reject zero-sized or overflow-sized requests.
- Split free blocks when the remainder can hold a header and a minimum payload.
- Coalesce adjacent blocks on release.
- Validate returned pointers against the heap range and current block list.
- Reject invalid pointers and duplicate frees.
- Retain mapped pages for reuse instead of repeatedly mapping/unmapping them.

## Verification

- Host tests cover alignment and overflow handling.
- QEMU boot exercises several aligned allocations, contents, adjacent block coalescing, expansion beyond the first page, reuse, invalid pointer rejection and double-free rejection.

## Deliberate limitations

- Fixed 16 MiB heap range; allocation fails after its capacity is committed.
- No guard page, redzones, canaries, poisoning or per-process heaps.
- No SMP lock; current single-CPU execution only.
- Released blocks are reused, but mapped physical pages are not returned to PMM.
- No `realloc` or `calloc` API yet.
