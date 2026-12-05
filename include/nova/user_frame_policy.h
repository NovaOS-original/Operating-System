#ifndef NOVA_USER_FRAME_POLICY_H
#define NOVA_USER_FRAME_POLICY_H

#include <stdint.h>

/* Pure reference-count policy helpers shared by the kernel and host tests. */
int nova_user_frame_policy_can_retain(uint32_t references,
                                      uint8_t release_pending);
int nova_user_frame_policy_retain(uint32_t *references,
                                  uint8_t release_pending);
int nova_user_frame_policy_drop(uint32_t *references);
int nova_user_frame_policy_request_release(uint32_t references,
                                           uint8_t *release_pending);
int nova_user_frame_policy_should_reclaim(uint32_t references,
                                          uint8_t release_pending);

#endif
