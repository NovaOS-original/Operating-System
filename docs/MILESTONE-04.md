# Milestone 04 — Four-level virtual-memory mapper

## Implementation

- Detect whether four-level paging is active; refuse unsupported five-level CR4.LA57 mode.
- Detect physical address width and NX support through CPUID.
- Enable EFER.NXE and CR0.WP before making new mappings.
- Validate 48-bit canonical virtual addresses and page alignment.
- Walk the active CR3 four-level tree and allocate missing intermediate tables from the physical page allocator.
- Map, translate and unmap 4 KiB pages in the active address space.
- Apply supervisor/user, writable and executable leaf permissions.
- Reject W+X permissions for every new mapping.
- Invalidate the local TLB for the changed page.
- Preserve user/supervisor permissions in every level when a user mapping is requested.
- Avoid creating page tables when an unmap target is not mapped.

## Verification

- Host tests cover low/high canonical edges, the non-canonical gap, known permission combinations, W+X rejection and unknown flags.
- QEMU boot allocates a real physical frame, maps it into an unused test virtual range, writes a test signature, verifies the page translation and effective NX/write flags, unmaps it and confirms it is no longer translatable.

## Deliberate limitations

- One active address space only; no new CR3 roots, per-process mappings or scheduler integration.
- No mapped-frame or page-table-page release yet.
- No page-protection replacement API or complete audit of Limine's original mappings.
- No guard pages, kernel heap, copy-on-user validation, SMEP/SMAP enablement or ring-3 mode.
- Requires x86_64 four-level paging and NX capability.
