#include <stddef.h>
#include <stdint.h>
#include "nova/user_frame_policy.h"

int nova_user_frame_policy_can_retain(uint32_t references,
                                      uint8_t release_pending) {
    return release_pending == 0u && references != UINT32_MAX;
}

int nova_user_frame_policy_retain(uint32_t *references,
                                  uint8_t release_pending) {
    if (references == NULL ||
        !nova_user_frame_policy_can_retain(*references, release_pending))
        return 0;
    ++*references;
    return 1;
}

int nova_user_frame_policy_drop(uint32_t *references) {
    if (references == NULL || *references == 0u)
        return 0;
    --*references;
    return 1;
}

int nova_user_frame_policy_request_release(uint32_t references,
                                           uint8_t *release_pending) {
    (void)references;
    if (release_pending == NULL || *release_pending > 1u)
        return 0;
    /* Idempotent: repeated release requests remain safe while references live. */
    *release_pending = 1u;
    return 1;
}

int nova_user_frame_policy_should_reclaim(uint32_t references,
                                          uint8_t release_pending) {
    return release_pending == 1u && references == 0u;
}
