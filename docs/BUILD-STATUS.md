# Build status

## v0.5 physical memory development milestone

The v0.5 branch adds a Limine HHDM request and an x86_64 physical page allocator. It builds a free list only from memory-map entries marked USABLE, excludes physical page zero, checks range and HHDM arithmetic, and returns zero-filled 4 KiB frames. The shell exposes `pmm` statistics and `memory` includes allocator status.

Host tests cover range alignment, zero-length ranges, page-zero exclusion and integer-overflow rejection. CI must also compile/link the freestanding kernel, create the hybrid ISO and observe the boot-time page-allocation probe marker in QEMU.

This is not a virtual-memory manager. The current allocator does not yet free pages, track double frees, map/unmap virtual pages or enforce permissions. It is a foundation for subsequent page-table and heap work.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required release item in `docs/RELEASE-GATE.md` has an implementation and passing test evidence. A successful compile is not a boot test. A QEMU test is not a physical-device test. A VirtualBox test on one host is not proof of support for every processor.
