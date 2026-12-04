#include <stddef.h>
#include <stdint.h>
#include "nova/thread.h"

static int canonical_48(uint64_t address) {
    const uint64_t upper = address >> 48;
    const uint64_t sign = (address >> 47) & 1u;
    return sign ? upper == 0xffffu : upper == 0u;
}

int nova_thread_prepare_initial_context(uint64_t stack_bottom,
                                        uint64_t stack_top,
                                        uint64_t entry,
                                        uint64_t argument,
                                        uint64_t bootstrap,
                                        uint64_t exit_stub,
                                        uint64_t *saved_rsp) {
    if (saved_rsp == NULL || stack_bottom == 0u || stack_top <= stack_bottom ||
        (stack_top & 15u) != 0u || stack_top - stack_bottom < 64u ||
        entry == 0u || bootstrap == 0u || exit_stub == 0u ||
        !canonical_48(stack_bottom) || !canonical_48(stack_top) ||
        !canonical_48(entry) || !canonical_48(bootstrap) ||
        !canonical_48(exit_stub))
        return 0;

    /*
     * nova_arch_context_switch restores six callee-saved registers, then RETs.
     * RSP starts at top-64, so bootstrap enters with RSP=top-8 (8 mod 16) and
     * sees exit_stub as its synthetic return address at [RSP].
     *
     * Slot order matches the assembly pop order: r15,r14,r13,r12,rbx,rbp,RIP.
     */
    uint64_t *frame = (uint64_t *)(uintptr_t)(stack_top - 64u);
    frame[0] = 0u;         /* r15 */
    frame[1] = 0u;         /* r14 */
    frame[2] = argument;   /* r13 */
    frame[3] = entry;      /* r12 */
    frame[4] = 0u;         /* rbx */
    frame[5] = 0u;         /* rbp */
    frame[6] = bootstrap;  /* return target */
    frame[7] = exit_stub;  /* synthetic return address */

    *saved_rsp = stack_top - 64u;
    return 1;
}
