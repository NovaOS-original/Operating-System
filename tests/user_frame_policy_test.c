#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/user_frame_policy.h"

int main(void) {
    uint32_t references = 0u;
    uint8_t release_pending = 0u;

    assert(nova_user_frame_policy_can_retain(0u, 0u));
    assert(nova_user_frame_policy_retain(&references, release_pending));
    assert(references == 1u);
    assert(nova_user_frame_policy_retain(&references, release_pending));
    assert(references == 2u);
    assert(!nova_user_frame_policy_should_reclaim(references, release_pending));

    assert(nova_user_frame_policy_request_release(references, &release_pending));
    assert(release_pending == 1u);
    assert(!nova_user_frame_policy_can_retain(references, release_pending));
    assert(!nova_user_frame_policy_retain(&references, release_pending));
    assert(nova_user_frame_policy_request_release(references, &release_pending));

    assert(nova_user_frame_policy_drop(&references));
    assert(references == 1u);
    assert(!nova_user_frame_policy_should_reclaim(references, release_pending));
    assert(nova_user_frame_policy_drop(&references));
    assert(references == 0u);
    assert(nova_user_frame_policy_should_reclaim(references, release_pending));
    assert(!nova_user_frame_policy_drop(&references));

    references = UINT32_MAX - 1u;
    assert(nova_user_frame_policy_retain(&references, 0u));
    assert(references == UINT32_MAX);
    assert(!nova_user_frame_policy_can_retain(references, 0u));
    assert(!nova_user_frame_policy_retain(&references, 0u));
    assert(references == UINT32_MAX);

    assert(!nova_user_frame_policy_retain(NULL, 0u));
    assert(!nova_user_frame_policy_drop(NULL));
    assert(!nova_user_frame_policy_request_release(0u, NULL));
    release_pending = 2u;
    assert(!nova_user_frame_policy_request_release(0u, &release_pending));

    puts("NOVA user-frame reference policy tests passed.");
    return 0;
}
