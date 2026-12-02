# Build status

## v0.8 bounded kernel heap milestone

The v0.8 branch adds a page-backed kernel heap in a reserved 16 MiB virtual window. It maps physical frames from PMM through the VMM when more space is needed, uses 16-byte-aligned payloads, splits blocks on allocation, coalesces adjacent free blocks on release, and validates pointers against the heap block list. Zero-size and overflow-sized requests fail cleanly; allocation fails when the virtual capacity or physical memory is exhausted.

Host tests cover zero-size requests, 16-byte alignment and integer-overflow boundaries. QEMU boot allocates aligned blocks, checks read/write access, frees and coalesces them, forces expansion past the initial page, tests reuse, and rejects invalid/double frees.

The heap retains mapped pages after blocks are freed. It has no guard pages, SMP locks, per-process arenas or complete corruption-hardening. The PMM is also currently limited to 128 regions and the VMM remains a single-address-space mapper.

## Release discipline

Do not begin Oracle VirtualBox acceptance testing until every required release item in `docs/RELEASE-GATE.md` has implementation and passing test evidence. A successful compile is not a boot test. A QEMU test is not a physical-device test. A VirtualBox test on one host is not proof of support for every processor.
