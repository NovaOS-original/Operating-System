#ifndef NOVA_THREAD_H
#define NOVA_THREAD_H

#include <stdint.h>

#define NOVA_THREAD_CAPACITY 8u
#define NOVA_THREAD_STACK_PAGES 4u

typedef void (*nova_thread_entry_t)(void *argument);

enum nova_thread_state {
    NOVA_THREAD_FREE = 0,
    NOVA_THREAD_READY = 1,
    NOVA_THREAD_RUNNING = 2,
    NOVA_THREAD_FINISHED = 3
};

struct nova_thread_stats {
    uint64_t created;
    uint64_t completed;
    uint64_t context_switches;
    uint64_t stack_checks_passed;
    uint64_t stack_checks_failed;
    uint32_t ready_threads;
    uint32_t running_threads;
    uint32_t finished_threads;
    uint8_t initialized;
    uint8_t scheduler_running;
};

/* Pure x86_64 initial-context frame builder, shared with host tests. */
int nova_thread_prepare_initial_context(uint64_t stack_bottom,
                                        uint64_t stack_top,
                                        uint64_t entry,
                                        uint64_t argument,
                                        uint64_t bootstrap,
                                        uint64_t exit_stub,
                                        uint64_t *saved_rsp);

/* Initializes the cooperative single-CPU, ring-0 thread subsystem. */
int nova_thread_init(void);

/* Creates a guarded-stack thread. Creation is allowed only outside the scheduler. */
int nova_thread_create(nova_thread_entry_t entry, void *argument,
                       uint64_t *thread_id_out);

/* Voluntarily yields to the next ready thread; no timer preemption is implemented. */
int nova_thread_yield(void);

/* Runs ready threads until all have completed or yielded back to the caller. */
int nova_thread_run(void);

void nova_thread_get_stats(struct nova_thread_stats *stats);

/* Runs a deterministic two-thread context-switch/stack validation probe for boot CI. */
int nova_thread_self_test(void);

/* Internal assembly entry/exit helpers; exported for the x86_64 context trampoline. */
void nova_arch_context_switch(uint64_t *old_rsp, uint64_t new_rsp);
void nova_arch_thread_bootstrap(void);
void nova_thread_exit(void) __attribute__((noreturn));
void nova_thread_validate_active_stack(void);

#endif
