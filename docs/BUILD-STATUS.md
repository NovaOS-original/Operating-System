# Build status

## v0.7 physical-page lifecycle milestone

The physical-memory allocator now keeps a bitmap for each usable memory region. It reserves the bitmap storage pages at the beginning of that region and exposes only the remaining frames to the free list. Each allocation marks its frame owned and clears all 4096 bytes. The new free operation checks HHDM address alignment, region membership, reserved-metadata exclusion and the allocation bit before releasing a frame. A second free is rejected without corrupting the free list.

Host-side tests cover range normalization, overflow rejection, reserved-region exclusion, metadata ownership, all-frame exhaustion, zeroing, free/reuse and double-free rejection. CI must also build/link the kernel and ISO and boot QEMU, where the kernel repeats the allocate/free/double-free/reuse probe.

The allocator is bounded to 128 usable memory regions and is not SMP-safe yet. The virtual-memory manager still does not reclaim page-table pages or provide process address spaces.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required release item in `docs/RELEASE-GATE.md` has implementation and passing test evidence. A successful compile is not a boot test. A QEMU test is not a physical-device test. A VirtualBox test on one host is not proof of support for every processor.
