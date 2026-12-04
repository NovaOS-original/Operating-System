#ifndef NOVA_KEYBOARD_H
#define NOVA_KEYBOARD_H

#include <stdint.h>

struct nova_keyboard_stats {
    uint32_t irq_count;
    uint32_t queue_overflows;
    uint32_t spurious_irqs;
    uint8_t controller_ready;
    uint8_t irq_enabled;
    uint8_t irq_setup_stage;
    uint8_t irq_config_before;
    uint8_t irq_config_written;
    uint8_t irq_config_after;
};

char nova_keyboard_translate_scancode(uint8_t scancode,
                                      uint8_t *shift_mask,
                                      uint8_t *extended_state);
int nova_keyboard_prepare(void);
int nova_keyboard_enable_irq(void);
int nova_keyboard_disable_irq(void);
void nova_keyboard_irq_handler(void);
char nova_keyboard_read_char(void);
void nova_keyboard_get_stats(struct nova_keyboard_stats *stats);

#endif
