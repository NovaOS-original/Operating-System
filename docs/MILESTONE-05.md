# Milestone 05 — Physical page ownership and release

## Implementation

- Maintain a bitmap for each usable physical memory region.
- Reserve bitmap pages inside that same usable region so the metadata never enters the free list.
- Keep reserved, bootloader-reclaimable, kernel/module, ACPI, framebuffer and other non-USABLE entries excluded.
- Mark a frame owned when it is allocated; clear all bytes before returning it.
- Free only aligned HHDM pointers that belong to a managed region and have an allocated bit.
- Refuse to free allocator metadata pages, unmanaged frames and already-free frames.
- Expose usable, free, allocated, metadata and region statistics.
- Test allocation exhaustion, release, immediate reuse, zeroing and double-free rejection on the host.
- Repeat the zero/alloc/free/double-free/reuse checks during QEMU boot.

## Deliberate limitations

- Maximum 128 usable memory regions.
- Metadata bitmap pages are permanently reserved.
- No SMP lock; safe under the current single-CPU, no-scheduler kernel model only.
- No page-table page reclamation or per-process memory address spaces yet.
