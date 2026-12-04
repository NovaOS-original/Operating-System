#include <stddef.h>
#include <stdint.h>
#include "nova/keyboard.h"

#define PS2_DATA_PORT 0x60u
#define PS2_STATUS_PORT 0x64u
#define PS2_COMMAND_PORT 0x64u
#define PS2_STATUS_OUTPUT_FULL 0x01u
#define PS2_STATUS_INPUT_FULL 0x02u
#define PS2_STATUS_AUXILIARY 0x20u
#define PS2_CONTROLLER_DISABLE_FIRST 0xadu
#define PS2_CONTROLLER_DISABLE_SECOND 0xa7u
#define PS2_CONTROLLER_ENABLE_FIRST 0xaeu
#define PS2_CONTROLLER_SELF_TEST 0xaau
#define PS2_CONTROLLER_READ_CONFIG 0x20u
#define PS2_CONTROLLER_WRITE_CONFIG 0x60u
#define PS2_KEYBOARD_DISABLE_SCAN 0xf5u
#define PS2_KEYBOARD_ENABLE_SCAN 0xf4u
#define PS2_RESPONSE_ACK 0xfau
#define PS2_RESPONSE_RESEND 0xfeu
#define PS2_WAIT_LIMIT 1000000u
#define PS2_FLUSH_LIMIT 64u
#define KEYBOARD_RING_SIZE 256u
#define KEYBOARD_RING_MASK (KEYBOARD_RING_SIZE - 1u)

static volatile uint8_t scancode_ring[KEYBOARD_RING_SIZE];
static volatile uint16_t ring_head;
static volatile uint16_t ring_tail;
static volatile uint32_t irq_count;
static volatile uint32_t queue_overflows;
static volatile uint32_t spurious_irqs;
static uint8_t shift_mask;
static uint8_t extended_state;
static uint8_t controller_ready;
static uint8_t irq_enabled;
static uint8_t irq_setup_stage;
static uint8_t irq_config_before;
static uint8_t irq_config_written;
static uint8_t irq_config_after;

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static int wait_input_empty(void) {
    for (uint32_t i = 0; i < PS2_WAIT_LIMIT; ++i) {
        if ((inb(PS2_STATUS_PORT) & PS2_STATUS_INPUT_FULL) == 0u)
            return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int wait_output_full(void) {
    for (uint32_t i = 0; i < PS2_WAIT_LIMIT; ++i) {
        if ((inb(PS2_STATUS_PORT) & PS2_STATUS_OUTPUT_FULL) != 0u)
            return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int controller_command(uint8_t command) {
    if (!wait_input_empty()) return 0;
    outb(PS2_COMMAND_PORT, command);
    return wait_input_empty();
}

static int controller_data_write(uint8_t value) {
    if (!wait_input_empty()) return 0;
    outb(PS2_DATA_PORT, value);
    return wait_input_empty();
}

static int controller_read_config(uint8_t *config) {
    if (config == NULL || !controller_command(PS2_CONTROLLER_READ_CONFIG) ||
        !wait_output_full())
        return 0;
    *config = inb(PS2_DATA_PORT);
    return 1;
}

static int controller_write_config(uint8_t config) {
    return controller_command(PS2_CONTROLLER_WRITE_CONFIG) &&
           controller_data_write(config);
}

static void flush_output(void) {
    for (uint32_t i = 0; i < PS2_FLUSH_LIMIT; ++i) {
        if ((inb(PS2_STATUS_PORT) & PS2_STATUS_OUTPUT_FULL) == 0u)
            break;
        (void)inb(PS2_DATA_PORT);
    }
}

static int keyboard_send_command(uint8_t command) {
    for (uint8_t attempt = 0; attempt < 3u; ++attempt) {
        if (!controller_data_write(command) || !wait_output_full())
            return 0;
        const uint8_t response = inb(PS2_DATA_PORT);
        if (response == PS2_RESPONSE_ACK) return 1;
        if (response != PS2_RESPONSE_RESEND) return 0;
    }
    return 0;
}

int nova_keyboard_prepare(void) {
    if (controller_ready) return 1;

    ring_head = 0;
    ring_tail = 0;
    irq_count = 0;
    queue_overflows = 0;
    spurious_irqs = 0;
    shift_mask = 0;
    extended_state = 0;
    irq_enabled = 0;
    irq_setup_stage = 0;
    irq_config_before = 0;
    irq_config_written = 0;
    irq_config_after = 0;

    if (!controller_command(PS2_CONTROLLER_DISABLE_FIRST) ||
        !controller_command(PS2_CONTROLLER_DISABLE_SECOND))
        return 0;
    flush_output();

    if (!controller_command(PS2_CONTROLLER_SELF_TEST) || !wait_output_full())
        return 0;
    if (inb(PS2_DATA_PORT) != 0x55u)
        return 0;

    /* The controller self-test may reset its command byte. Keep both IRQs
       disabled and both clocks stopped until a route is ready. Bit 6 selects
       the translated Set-1 stream expected by the current keymap. */
    if (!controller_command(PS2_CONTROLLER_DISABLE_FIRST) ||
        !controller_command(PS2_CONTROLLER_DISABLE_SECOND))
        return 0;

    uint8_t config = 0;
    if (!controller_read_config(&config)) return 0;
    config = (uint8_t)((config | 0x70u) & (uint8_t)~0x03u);
    if (!controller_write_config(config)) return 0;

    if (!controller_command(PS2_CONTROLLER_ENABLE_FIRST))
        return 0;

    if (!keyboard_send_command(PS2_KEYBOARD_DISABLE_SCAN) ||
        !keyboard_send_command(PS2_KEYBOARD_ENABLE_SCAN))
        return 0;

    /* Drain any stale byte before declaring the controller prepared. */
    flush_output();
    controller_ready = 1u;
    return 1;
}

int nova_keyboard_enable_irq(void) {
    if (!controller_ready) {
        irq_setup_stage = 1u;
        return 0;
    }
    if (irq_enabled) return 1;

    uint8_t config = 0;
    irq_setup_stage = 2u; /* Read controller command byte. */
    if (!controller_read_config(&config)) return 0;
    irq_config_before = config;

    /* Enable keyboard IRQ1, keep auxiliary IRQ12 disabled, and make sure
       the first-port clock is enabled. Preserve all unrelated command bits. */
    config = (uint8_t)((config | 0x01u) & (uint8_t)~0x12u);
    irq_config_written = config;
    irq_setup_stage = 3u; /* Write controller command byte. */
    if (!controller_write_config(config)) return 0;

    uint8_t verified = 0;
    irq_setup_stage = 4u; /* Read command byte back. */
    if (!controller_read_config(&verified)) return 0;
    irq_config_after = verified;

    /* Only claim IRQ mode if all safety-relevant bits match the requested
       controller state. The diagnostic snapshot is retained on failure. */
    if ((verified & 0x01u) == 0u ||
        (verified & 0x02u) != 0u ||
        (verified & 0x10u) != 0u) {
        irq_setup_stage = 5u;
        return 0;
    }

    irq_setup_stage = 0u;
    irq_enabled = 1u;
    return 1;
}

int nova_keyboard_disable_irq(void) {
    if (!controller_ready) return 0;
    if (!irq_enabled) return 1;

    uint8_t config = 0;
    irq_setup_stage = 6u; /* Read command byte for rollback. */
    if (!controller_read_config(&config)) return 0;
    config &= (uint8_t)~0x01u;

    irq_setup_stage = 7u; /* Disable controller IRQ1 output. */
    if (!controller_write_config(config)) return 0;

    uint8_t verified = 0;
    irq_setup_stage = 8u;
    if (!controller_read_config(&verified)) return 0;
    irq_config_after = verified;
    if ((verified & 0x01u) != 0u) {
        irq_setup_stage = 9u;
        return 0;
    }

    irq_setup_stage = 0u;
    irq_enabled = 0u;
    return 1;
}

void nova_keyboard_irq_handler(void) {
    const uint8_t status = inb(PS2_STATUS_PORT);
    if ((status & PS2_STATUS_OUTPUT_FULL) == 0u) {
        ++spurious_irqs;
        return;
    }

    const uint8_t scancode = inb(PS2_DATA_PORT);
    if ((status & PS2_STATUS_AUXILIARY) != 0u) {
        ++spurious_irqs;
        return;
    }
    const uint16_t head = ring_head;
    const uint16_t next = (uint16_t)((head + 1u) & KEYBOARD_RING_MASK);
    if (next == ring_tail) {
        ++queue_overflows;
    } else {
        scancode_ring[head] = scancode;
        __asm__ volatile ("" : : : "memory");
        ring_head = next;
    }
    ++irq_count;
}

static int dequeue_scancode(uint8_t *scancode) {
    if (scancode == NULL) return 0;
    const uint16_t tail = ring_tail;
    if (tail == ring_head) return 0;
    *scancode = scancode_ring[tail];
    __asm__ volatile ("" : : : "memory");
    ring_tail = (uint16_t)((tail + 1u) & KEYBOARD_RING_MASK);
    return 1;
}

static int poll_scancode(uint8_t *scancode) {
    if (scancode == NULL) return 0;
    const uint8_t status = inb(PS2_STATUS_PORT);
    if ((status & PS2_STATUS_OUTPUT_FULL) == 0u ||
        (status & PS2_STATUS_AUXILIARY) != 0u)
        return 0;
    *scancode = inb(PS2_DATA_PORT);
    return 1;
}

char nova_keyboard_read_char(void) {
    uint8_t scancode = 0;
    while (irq_enabled ? dequeue_scancode(&scancode) : poll_scancode(&scancode)) {
        const char translated = nova_keyboard_translate_scancode(
            scancode, &shift_mask, &extended_state);
        if (translated != 0) return translated;
    }
    return 0;
}

void nova_keyboard_get_stats(struct nova_keyboard_stats *stats) {
    if (stats == NULL) return;
    stats->irq_count = irq_count;
    stats->queue_overflows = queue_overflows;
    stats->spurious_irqs = spurious_irqs;
    stats->controller_ready = controller_ready;
    stats->irq_enabled = irq_enabled;
    stats->irq_setup_stage = irq_setup_stage;
    stats->irq_config_before = irq_config_before;
    stats->irq_config_written = irq_config_written;
    stats->irq_config_after = irq_config_after;
}
