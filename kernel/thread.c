#include <stddef.h>
#include <stdint.h>
#include "nova/thread.h"
#include "nova/kstack.h"

struct nova_thread {
    struct nova_kernel_stack stack;
    uint64_t saved_rsp;
    uint64_t id;
    nova_thread_entry_t entry;
    void *argument;
    enum nova_thread_state state;
};

static struct nova_thread threads[NOVA_THREAD_CAPACITY];
static struct nova_thread *current_thread;
static uint64_t main_saved_rsp;
static uint64_t next_thread_id = 1u;
static uint64_t total_created;
static uint64_t total_completed;
static uint64_t total_context_switches;
static uint64_t stack_checks_passed;
static uint64_t stack_checks_failed;
static uint8_t thread_initialized;
static uint8_t scheduler_running;

static void thread_halt_forever(void) __attribute__((noreturn));
static void thread_halt_forever(void) {
    for (;;) __asm__ volatile ("cli; hlt");
}

static size_t thread_index(const struct nova_thread *thread) {
    if (thread == NULL) return NOVA_THREAD_CAPACITY;
    for (size_t i = 0; i < NOVA_THREAD_CAPACITY; ++i) {
        if (&threads[i] == thread) return i;
    }
    return NOVA_THREAD_CAPACITY;
}

static struct nova_thread *find_ready_after(size_t index) {
    for (size_t offset = 1u; offset <= NOVA_THREAD_CAPACITY; ++offset) {
        const size_t candidate = (index + offset) % NOVA_THREAD_CAPACITY;
        if (threads[candidate].state == NOVA_THREAD_READY)
            return &threads[candidate];
    }
    return NULL;
}

static struct nova_thread *find_first_ready(void) {
    for (size_t i = 0; i < NOVA_THREAD_CAPACITY; ++i) {
        if (threads[i].state == NOVA_THREAD_READY)
            return &threads[i];
    }
    return NULL;
}

static void switch_finished_thread(struct nova_thread *finished) {
    if (finished == NULL || finished != current_thread ||
        finished->state != NOVA_THREAD_FINISHED)
        thread_halt_forever();

    struct nova_thread *next = find_ready_after(thread_index(finished));
    if (next != NULL) {
        next->state = NOVA_THREAD_RUNNING;
        current_thread = next;
        ++total_context_switches;
        nova_arch_context_switch(&finished->saved_rsp, next->saved_rsp);
        /* A finished thread must never be scheduled again. */
        thread_halt_forever();
    }

    /* Return to the caller's saved context when no ready thread remains. */
    current_thread = NULL;
    ++total_context_switches;
    nova_arch_context_switch(&finished->saved_rsp, main_saved_rsp);
    thread_halt_forever();
}

int nova_thread_init(void) {
    if (thread_initialized || scheduler_running) return 0;

    for (size_t i = 0; i < NOVA_THREAD_CAPACITY; ++i)
        threads[i] = (struct nova_thread){0};
    current_thread = NULL;
    main_saved_rsp = 0u;
    next_thread_id = 1u;
    total_created = 0u;
    total_completed = 0u;
    total_context_switches = 0u;
    stack_checks_passed = 0u;
    stack_checks_failed = 0u;
    thread_initialized = 1u;
    return 1;
}

int nova_thread_create(nova_thread_entry_t entry, void *argument,
                       uint64_t *thread_id_out) {
    if (!thread_initialized || scheduler_running || entry == NULL ||
        next_thread_id == 0u || next_thread_id == UINT64_MAX)
        return 0;

    size_t slot = NOVA_THREAD_CAPACITY;
    for (size_t i = 0; i < NOVA_THREAD_CAPACITY; ++i) {
        if (threads[i].state == NOVA_THREAD_FREE) {
            slot = i;
            break;
        }
    }
    if (slot == NOVA_THREAD_CAPACITY) return 0;

    struct nova_thread *thread = &threads[slot];
    if (!nova_kstack_alloc(NOVA_THREAD_STACK_PAGES, &thread->stack))
        return 0;

    const uint64_t entry_address = (uint64_t)(uintptr_t)entry;
    const uint64_t argument_value = (uint64_t)(uintptr_t)argument;
    const uint64_t bootstrap_address =
        (uint64_t)(uintptr_t)nova_arch_thread_bootstrap;
    const uint64_t exit_address = (uint64_t)(uintptr_t)nova_thread_exit;

    if (!nova_thread_prepare_initial_context(
            thread->stack.bottom, thread->stack.top,
            entry_address, argument_value,
            bootstrap_address, exit_address, &thread->saved_rsp)) {
        if (nova_kstack_free(&thread->stack)) {
            *thread = (struct nova_thread){0};
        } else {
            /* Keep ownership visible; the scheduler will retry release. */
            thread->state = NOVA_THREAD_FINISHED;
        }
        return 0;
    }

    thread->id = next_thread_id++;
    thread->entry = entry;
    thread->argument = argument;
    thread->state = NOVA_THREAD_READY;
    ++total_created;
    if (thread_id_out != NULL) *thread_id_out = thread->id;
    return 1;
}

int nova_thread_yield(void) {
    if (!thread_initialized || !scheduler_running || current_thread == NULL ||
        current_thread->state != NOVA_THREAD_RUNNING)
        return 0;

    struct nova_thread *previous = current_thread;
    const size_t previous_index = thread_index(previous);
    if (previous_index == NOVA_THREAD_CAPACITY) return 0;

    struct nova_thread *next = find_ready_after(previous_index);
    if (next == NULL) return 0; /* No other runnable thread; keep executing. */

    previous->state = NOVA_THREAD_READY;
    next->state = NOVA_THREAD_RUNNING;
    current_thread = next;
    ++total_context_switches;
    nova_arch_context_switch(&previous->saved_rsp, next->saved_rsp);
    return 1;
}

void nova_thread_exit(void) {
    if (!thread_initialized || !scheduler_running || current_thread == NULL ||
        current_thread->state != NOVA_THREAD_RUNNING)
        thread_halt_forever();

    struct nova_thread *finished = current_thread;
    finished->state = NOVA_THREAD_FINISHED;
    ++total_completed;
    switch_finished_thread(finished);
    thread_halt_forever();
}

void nova_thread_validate_active_stack(void) {
    uint64_t current_rsp = 0u;
    __asm__ volatile ("mov %%rsp, %0" : "=r"(current_rsp));

    if (current_thread != NULL && current_thread->stack.ready &&
        current_rsp >= current_thread->stack.bottom &&
        current_rsp < current_thread->stack.top) {
        ++stack_checks_passed;
    } else {
        ++stack_checks_failed;
    }
}

int nova_thread_run(void) {
    if (!thread_initialized || scheduler_running || current_thread != NULL)
        return 0;

    scheduler_running = 1u;
    for (;;) {
        struct nova_thread *next = find_first_ready();
        if (next == NULL) break;

        next->state = NOVA_THREAD_RUNNING;
        current_thread = next;
        ++total_context_switches;
        nova_arch_context_switch(&main_saved_rsp, next->saved_rsp);
        current_thread = NULL;
    }
    scheduler_running = 0u;

    int cleanup_ok = 1;
    for (size_t i = 0; i < NOVA_THREAD_CAPACITY; ++i) {
        struct nova_thread *thread = &threads[i];
        if (thread->state == NOVA_THREAD_FINISHED) {
            if (!nova_kstack_free(&thread->stack)) {
                cleanup_ok = 0;
                continue; /* Keep the record quarantined by retaining its state. */
            }
            *thread = (struct nova_thread){0};
        } else if (thread->state != NOVA_THREAD_FREE) {
            cleanup_ok = 0;
        }
    }
    return cleanup_ok;
}

void nova_thread_get_stats(struct nova_thread_stats *stats) {
    if (stats == NULL) return;
    stats->created = total_created;
    stats->completed = total_completed;
    stats->context_switches = total_context_switches;
    stats->stack_checks_passed = stack_checks_passed;
    stats->stack_checks_failed = stack_checks_failed;
    stats->ready_threads = 0u;
    stats->running_threads = 0u;
    stats->finished_threads = 0u;
    for (size_t i = 0; i < NOVA_THREAD_CAPACITY; ++i) {
        if (threads[i].state == NOVA_THREAD_READY) ++stats->ready_threads;
        else if (threads[i].state == NOVA_THREAD_RUNNING) ++stats->running_threads;
        else if (threads[i].state == NOVA_THREAD_FINISHED) ++stats->finished_threads;
    }
    stats->initialized = thread_initialized;
    stats->scheduler_running = scheduler_running;
}

static volatile uint64_t self_test_steps[2];

static void self_test_worker(void *argument) {
    const uintptr_t worker_index = (uintptr_t)argument;
    if (worker_index >= 2u) return;

    for (uint64_t step = 0u; step < 5u; ++step) {
        ++self_test_steps[worker_index];
        (void)nova_thread_yield();
    }
}

int nova_thread_self_test(void) {
    if (!nova_thread_init()) return 0;
    self_test_steps[0] = 0u;
    self_test_steps[1] = 0u;

    uint64_t first_id = 0u, second_id = 0u;
    if (!nova_thread_create(self_test_worker, (void *)(uintptr_t)0u,
                            &first_id))
        return 0;
    if (!nova_thread_create(self_test_worker, (void *)(uintptr_t)1u,
                            &second_id)) {
        (void)nova_thread_run();
        return 0;
    }
    if (first_id == 0u || second_id == 0u || first_id == second_id) {
        (void)nova_thread_run();
        return 0;
    }

    const uint64_t checks_before = stack_checks_passed;
    const uint64_t failures_before = stack_checks_failed;
    const uint64_t switches_before = total_context_switches;
    if (!nova_thread_run()) return 0;

    struct nova_thread_stats stats;
    nova_thread_get_stats(&stats);
    return self_test_steps[0] == 5u &&
           self_test_steps[1] == 5u &&
           stats.completed >= 2u &&
           stats.stack_checks_passed - checks_before == 2u &&
           stats.stack_checks_failed == failures_before &&
           stats.context_switches - switches_before >= 8u &&
           stats.ready_threads == 0u &&
           stats.running_threads == 0u &&
           stats.finished_threads == 0u &&
           !stats.scheduler_running;
}
