#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/thread.h"

static void test_initial_frame_layout(void) {
    uint64_t storage[16] __attribute__((aligned(16))) = {0};
    const uint64_t bottom = (uint64_t)(uintptr_t)&storage[0];
    const uint64_t top = (uint64_t)(uintptr_t)&storage[16];
    const uint64_t entry = 0xffffffff80001000ull;
    const uint64_t argument = 0x12345678abcdef00ull;
    const uint64_t bootstrap = 0xffffffff80002000ull;
    const uint64_t exit_stub = 0xffffffff80003000ull;
    uint64_t saved_rsp = 0;

    assert((top & 15u) == 0u);
    assert(nova_thread_prepare_initial_context(
        bottom, top, entry, argument, bootstrap, exit_stub, &saved_rsp));
    assert(saved_rsp == top - 64u);

    const uint64_t *frame = (const uint64_t *)(uintptr_t)saved_rsp;
    assert(frame[0] == 0u);          /* r15 */
    assert(frame[1] == 0u);          /* r14 */
    assert(frame[2] == argument);    /* r13 */
    assert(frame[3] == entry);       /* r12 */
    assert(frame[4] == 0u);          /* rbx */
    assert(frame[5] == 0u);          /* rbp */
    assert(frame[6] == bootstrap);   /* initial RIP */
    assert(frame[7] == exit_stub);   /* synthetic return address */
}

static void test_rejects_invalid_layouts(void) {
    uint64_t storage[16] __attribute__((aligned(16))) = {0};
    const uint64_t bottom = (uint64_t)(uintptr_t)&storage[0];
    const uint64_t top = (uint64_t)(uintptr_t)&storage[16];
    const uint64_t entry = 0xffffffff80001000ull;
    const uint64_t bootstrap = 0xffffffff80002000ull;
    const uint64_t exit_stub = 0xffffffff80003000ull;
    uint64_t saved_rsp = 0xfeedfaceu;

    assert(!nova_thread_prepare_initial_context(
        bottom, top, entry, 0u, bootstrap, exit_stub, NULL));
    assert(!nova_thread_prepare_initial_context(
        0u, top, entry, 0u, bootstrap, exit_stub, &saved_rsp));
    assert(!nova_thread_prepare_initial_context(
        top, bottom, entry, 0u, bootstrap, exit_stub, &saved_rsp));
    assert(!nova_thread_prepare_initial_context(
        bottom, top - 1u, entry, 0u, bootstrap, exit_stub, &saved_rsp));
    assert(!nova_thread_prepare_initial_context(
        bottom, bottom + 48u, entry, 0u, bootstrap, exit_stub, &saved_rsp));
    assert(!nova_thread_prepare_initial_context(
        bottom, top, 0u, 0u, bootstrap, exit_stub, &saved_rsp));
    assert(!nova_thread_prepare_initial_context(
        bottom, top, entry, 0u, 0x0000800000000000ull, exit_stub, &saved_rsp));
    assert(!nova_thread_prepare_initial_context(
        bottom, top, entry, 0u, bootstrap, 0x0000800000000000ull, &saved_rsp));
    assert(saved_rsp == 0xfeedfaceu);
}

int main(void) {
    test_initial_frame_layout();
    test_rejects_invalid_layouts();
    puts("Cooperative thread initial-context frame layout and validation tests passed.");
    return 0;
}
