#ifndef NOVA_PROCESS_POLICY_H
#define NOVA_PROCESS_POLICY_H

#include <stdint.h>

#define NOVA_PROCESS_POLICY_CAPACITY 16u

enum nova_process_policy_state {
    NOVA_PROCESS_FREE = 0,
    NOVA_PROCESS_CREATED = 1,
    NOVA_PROCESS_READY = 2,
    NOVA_PROCESS_RUNNING = 3,
    NOVA_PROCESS_EXITED = 4,
    NOVA_PROCESS_FAULTED = 5
};

struct nova_process_policy_slot {
    uint64_t generation;
    uint8_t state;
};

struct nova_process_policy_handle {
    uint64_t generation;
    uint32_t slot;
    uint8_t ready;
};

/* A generation-checked bounded task registry. All calls are policy-only and
   have no privileged CPU dependencies; the current kernel uses one CPU. */
int nova_process_policy_create(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    uint64_t *next_generation, struct nova_process_policy_handle *handle);
int nova_process_policy_transition(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    const struct nova_process_policy_handle *handle,
    enum nova_process_policy_state next_state);
/* Cooperatively return the running task to READY. */
int nova_process_policy_yield(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    const struct nova_process_policy_handle *handle);
/* Pick the next READY task after cursor, transition it to RUNNING, and
   advance cursor. Initialize cursor to capacity - 1 for a first slot-zero pick.
   Returns 0 when invalid or when no READY task can safely be selected. */
int nova_process_policy_schedule_next(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    uint32_t *cursor, struct nova_process_policy_handle *next_handle);
int nova_process_policy_query(
    const struct nova_process_policy_slot *slots, uint32_t capacity,
    const struct nova_process_policy_handle *handle,
    enum nova_process_policy_state *state);
int nova_process_policy_release(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    struct nova_process_policy_handle *handle);

#endif
