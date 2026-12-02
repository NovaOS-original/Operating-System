# Milestone 03 — Limine HHDM and physical page allocation

## Implementation

- Request the Limine Higher Half Direct Map offset; never hard-code its value.
- Read only memory-map entries whose type is `LIMINE_MEMMAP_USABLE`.
- Normalize physical ranges to whole 4 KiB pages, reject arithmetic overflow and skip page zero.
- Store an intrusive free-list link in each free page using its HHDM virtual pointer.
- Allocate one page at a time and zero all 4096 bytes before returning it.
- Report total usable frames, free frames and allocated frames in the shell.
- Run a boot-time allocation probe and verify the first and last bytes are zero.
- Run host-side tests for range alignment and overflow.

## Deliberate limitations

- No free-page operation yet; pages are retained after allocation.
- No allocation bitmap or double-free tracking.
- No page-table mapping/unmapping or address-space support.
- No kernel heap, virtual-memory permissions, NX or W^X enforcement.
- The allocator relies on the Limine HHDM mapping and the current x86_64 single-CPU execution model.

## Verification required

- Host PMM range tests and SHA-256 tests pass.
- Freestanding kernel compiles and links with warnings as errors.
- QEMU boot observes the IDT/PIT timer marker and the PMM zero-page allocation probe marker.
