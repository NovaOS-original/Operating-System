#include <stddef.h>
#include <stdint.h>
#include "nova/process_policy.h"

static int handle_valid(const struct nova_process_policy_slot *slots,
                        uint32_t capacity,
                        const struct nova_process_policy_handle *handle) {
    if (slots == NULL || capacity == 0u ||
        capacity > NOVA_PROCESS_POLICY_CAPACITY ||
        handle == NULL || !handle->ready ||
        handle->slot >= capacity || handle->generation == 0u)
        return 0;

    const struct nova_process_policy_slot *slot = &slots[handle->slot];
    return slot->generation == handle->generation &&
           slot->state >= NOVA_PROCESS_CREATED &&
           slot->state <= NOVA_PROCESS_FAULTED;
}

int nova_process_policy_create(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    uint64_t *next_generation, struct nova_process_policy_handle *handle) {
    if (slots == NULL || capacity == 0u ||
        capacity > NOVA_PROCESS_POLICY_CAPACITY ||
        next_generation == NULL || *next_generation == 0u ||
        *next_generation == UINT64_MAX ||
        handle == NULL || handle->ready)
        return 0;

    for (uint32_t i = 0; i < capacity; ++i) {
        if (slots[i].state != NOVA_PROCESS_FREE ||
            slots[i].generation != 0u)
            continue;

        const uint64_t generation = (*next_generation)++;
        slots[i].generation = generation;
        slots[i].state = NOVA_PROCESS_CREATED;
        *handle = (struct nova_process_policy_handle){
            .generation = generation,
            .slot = i,
            .ready = 1u
        };
        return 1;
    }
    return 0;
}

static int transition_allowed(enum nova_process_policy_state current,
                              enum nova_process_policy_state next) {
    switch (current) {
    case NOVA_PROCESS_CREATED:
        return next == NOVA_PROCESS_READY ||
               next == NOVA_PROCESS_FAULTED;
    case NOVA_PROCESS_READY:
        return next == NOVA_PROCESS_RUNNING ||
               next == NOVA_PROCESS_FAULTED;
    case NOVA_PROCESS_RUNNING:
        return next == NOVA_PROCESS_EXITED ||
               next == NOVA_PROCESS_FAULTED;
    case NOVA_PROCESS_EXITED:
    case NOVA_PROCESS_FAULTED:
    case NOVA_PROCESS_FREE:
    default:
        return 0;
    }
}

int nova_process_policy_transition(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    const struct nova_process_policy_handle *handle,
    enum nova_process_policy_state next_state) {
    if (next_state < NOVA_PROCESS_CREATED ||
        next_state > NOVA_PROCESS_FAULTED ||
        !handle_valid(slots, capacity, handle))
        return 0;

    struct nova_process_policy_slot *slot = &slots[handle->slot];
    const enum nova_process_policy_state current =
        (enum nova_process_policy_state)slot->state;
    if (!transition_allowed(current, next_state))
        return 0;

    slot->state = (uint8_t)next_state;
    return 1;
}

int nova_process_policy_query(
    const struct nova_process_policy_slot *slots, uint32_t capacity,
    const struct nova_process_policy_handle *handle,
    enum nova_process_policy_state *state) {
    if (state == NULL || !handle_valid(slots, capacity, handle))
        return 0;
    *state = (enum nova_process_policy_state)slots[handle->slot].state;
    return 1;
}

int nova_process_policy_release(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    struct nova_process_policy_handle *handle) {
    if (!handle_valid(slots, capacity, handle))
        return 0;

    const uint8_t state = slots[handle->slot].state;
    if (state != NOVA_PROCESS_EXITED && state != NOVA_PROCESS_FAULTED)
        return 0;

    slots[handle->slot] = (struct nova_process_policy_slot){0};
    *handle = (struct nova_process_policy_handle){0};
    return 1;
}

int nova_process_policy_yield(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    const struct nova_process_policy_handle *handle) {
    if (!handle_valid(slots, capacity, handle))
        return 0;

    struct nova_process_policy_slot *slot = &slots[handle->slot];
    if (slot->state != NOVA_PROCESS_RUNNING)
        return 0;

    slot->state = NOVA_PROCESS_READY;
    return 1;
}

int nova_process_policy_schedule_next(
    struct nova_process_policy_slot *slots, uint32_t capacity,
    uint32_t *cursor, struct nova_process_policy_handle *next_handle) {
    if (slots == NULL || capacity == 0u ||
        capacity > NOVA_PROCESS_POLICY_CAPACITY ||
        cursor == NULL || *cursor >= capacity ||
        next_handle == NULL || next_handle->ready)
        return 0;

    /* This first implementation is single-CPU and cooperative: never select
       another task while any slot is still RUNNING. */
    for (uint32_t i = 0; i < capacity; ++i) {
        if (slots[i].state == NOVA_PROCESS_RUNNING)
            return 0;
    }

    uint32_t candidate = *cursor;
    for (uint32_t scanned = 0; scanned < capacity; ++scanned) {
        ++candidate;
        if (candidate == capacity)
            candidate = 0u;

        if (slots[candidate].state != NOVA_PROCESS_READY)
            continue;
        if (slots[candidate].generation == 0u)
            return 0;

        slots[candidate].state = NOVA_PROCESS_RUNNING;
        *next_handle = (struct nova_process_policy_handle){
            .generation = slots[candidate].generation,
            .slot = candidate,
            .ready = 1u
        };
        *cursor = candidate;
        return 1;
    }

    return 0;
}
