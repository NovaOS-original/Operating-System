#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/process_policy.h"

int main(void) {
    struct nova_process_policy_slot slots[NOVA_PROCESS_POLICY_CAPACITY] = {0};
    uint64_t next_generation = 1u;
    struct nova_process_policy_handle first = {0};
    struct nova_process_policy_handle stale = {0};
    enum nova_process_policy_state state = NOVA_PROCESS_FREE;

    assert(!nova_process_policy_create(NULL, 1u, &next_generation, &first));
    assert(!nova_process_policy_create(slots, 0u, &next_generation, &first));
    assert(!nova_process_policy_create(slots, NOVA_PROCESS_POLICY_CAPACITY + 1u,
                                       &next_generation, &first));
    assert(!nova_process_policy_create(slots, 1u, NULL, &first));
    assert(!nova_process_policy_create(slots, 1u, &next_generation, NULL));

    next_generation = 0u;
    assert(!nova_process_policy_create(slots, 1u, &next_generation, &first));
    next_generation = 1u;

    assert(nova_process_policy_create(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                      &next_generation, &first));
    assert(first.ready && first.slot == 0u && first.generation == 1u);
    stale = first;
    assert(nova_process_policy_query(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                     &first, &state));
    assert(state == NOVA_PROCESS_CREATED);

    assert(!nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first, NOVA_PROCESS_RUNNING));
    assert(!nova_process_policy_release(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first));
    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first, NOVA_PROCESS_READY));
    assert(!nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first, NOVA_PROCESS_CREATED));
    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first, NOVA_PROCESS_RUNNING));
    assert(!nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first, NOVA_PROCESS_READY));
    assert(nova_process_policy_query(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                     &first, &state));
    assert(state == NOVA_PROCESS_RUNNING);
    assert(!nova_process_policy_release(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first));

    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first, NOVA_PROCESS_EXITED));
    assert(nova_process_policy_query(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                     &first, &state));
    assert(state == NOVA_PROCESS_EXITED);
    assert(nova_process_policy_release(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &first));
    assert(!first.ready && first.generation == 0u);
    assert(!nova_process_policy_query(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                      &stale, &state));
    assert(!nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &stale, NOVA_PROCESS_FAULTED));

    struct nova_process_policy_handle reused = {0};
    assert(nova_process_policy_create(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                      &next_generation, &reused));
    assert(reused.slot == stale.slot);
    assert(reused.generation != stale.generation);
    assert(!nova_process_policy_query(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                      &stale, &state));
    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &reused, NOVA_PROCESS_FAULTED));
    assert(nova_process_policy_query(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                     &reused, &state));
    assert(state == NOVA_PROCESS_FAULTED);
    assert(nova_process_policy_release(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &reused));

    struct nova_process_policy_handle full[NOVA_PROCESS_POLICY_CAPACITY] = {0};
    for (uint32_t i = 0; i < NOVA_PROCESS_POLICY_CAPACITY; ++i) {
        assert(nova_process_policy_create(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                          &next_generation, &full[i]));
        assert(nova_process_policy_transition(
            slots, NOVA_PROCESS_POLICY_CAPACITY, &full[i], NOVA_PROCESS_FAULTED));
    }
    struct nova_process_policy_handle overflow = {0};
    assert(!nova_process_policy_create(slots, NOVA_PROCESS_POLICY_CAPACITY,
                                       &next_generation, &overflow));
    for (uint32_t i = 0; i < NOVA_PROCESS_POLICY_CAPACITY; ++i)
        assert(nova_process_policy_release(
            slots, NOVA_PROCESS_POLICY_CAPACITY, &full[i]));

    /* Deterministic cooperative round-robin selection of two tasks. */
    struct nova_process_policy_handle round_robin[2] = {{0}, {0}};
    struct nova_process_policy_handle scheduled = {0};
    uint32_t cursor = NOVA_PROCESS_POLICY_CAPACITY - 1u;

    assert(nova_process_policy_create(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &next_generation,
        &round_robin[0]));
    assert(nova_process_policy_create(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &next_generation,
        &round_robin[1]));
    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &round_robin[0],
        NOVA_PROCESS_READY));
    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &round_robin[1],
        NOVA_PROCESS_READY));

    assert(nova_process_policy_schedule_next(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &cursor, &scheduled));
    assert(scheduled.slot == round_robin[0].slot &&
           scheduled.generation == round_robin[0].generation);
    assert(!nova_process_policy_schedule_next(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &cursor,
        &(struct nova_process_policy_handle){0}));
    assert(!nova_process_policy_yield(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &round_robin[1]));
    assert(nova_process_policy_yield(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &scheduled));
    scheduled = (struct nova_process_policy_handle){0};

    assert(nova_process_policy_schedule_next(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &cursor, &scheduled));
    assert(scheduled.slot == round_robin[1].slot &&
           scheduled.generation == round_robin[1].generation);
    assert(nova_process_policy_yield(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &scheduled));
    scheduled = (struct nova_process_policy_handle){0};

    /* Wrap-around is deterministic, and terminal tasks are skipped. */
    assert(nova_process_policy_schedule_next(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &cursor, &scheduled));
    assert(scheduled.slot == round_robin[0].slot);
    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &scheduled,
        NOVA_PROCESS_EXITED));
    scheduled = (struct nova_process_policy_handle){0};
    assert(nova_process_policy_schedule_next(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &cursor, &scheduled));
    assert(scheduled.slot == round_robin[1].slot);
    assert(nova_process_policy_transition(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &scheduled,
        NOVA_PROCESS_FAULTED));
    scheduled = (struct nova_process_policy_handle){0};

    assert(!nova_process_policy_schedule_next(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &cursor, &scheduled));
    assert(nova_process_policy_release(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &round_robin[0]));
    assert(nova_process_policy_release(
        slots, NOVA_PROCESS_POLICY_CAPACITY, &round_robin[1]));

    puts("NOVA process lifecycle policy tests passed.");
    return 0;
}
