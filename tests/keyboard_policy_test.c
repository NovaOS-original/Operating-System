#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "nova/keyboard.h"

int main(void) {
    uint8_t shift = 0, extended = 0;

    assert(nova_keyboard_translate_scancode(0x1eu, &shift, &extended) == 'a');
    assert(nova_keyboard_translate_scancode(0x9eu, &shift, &extended) == 0);
    assert(nova_keyboard_translate_scancode(0x2au, &shift, &extended) == 0);
    assert(nova_keyboard_translate_scancode(0x1eu, &shift, &extended) == 'A');
    assert(nova_keyboard_translate_scancode(0xaau, &shift, &extended) == 0);
    assert(nova_keyboard_translate_scancode(0x1eu, &shift, &extended) == 'a');

    assert(nova_keyboard_translate_scancode(0x36u, &shift, &extended) == 0);
    assert(nova_keyboard_translate_scancode(0x10u, &shift, &extended) == 'Q');
    assert(nova_keyboard_translate_scancode(0xb6u, &shift, &extended) == 0);
    assert(nova_keyboard_translate_scancode(0x10u, &shift, &extended) == 'q');

    assert(nova_keyboard_translate_scancode(0xe0u, &shift, &extended) == 0);
    assert(extended == 1u);
    assert(nova_keyboard_translate_scancode(0x4bu, &shift, &extended) == 0);
    assert(extended == 0u);
    assert(nova_keyboard_translate_scancode(0xe1u, &shift, &extended) == 0);
    assert(extended == 5u);
    for (uint8_t i = 0; i < 5u; ++i)
        assert(nova_keyboard_translate_scancode(0x45u, &shift, &extended) == 0);

    assert(nova_keyboard_translate_scancode(0x1eu, &shift, &extended) == 'a');
    assert(nova_keyboard_translate_scancode(0x1cu, &shift, &extended) == '\n');
    assert(nova_keyboard_translate_scancode(0x0eu, &shift, &extended) == '\b');
    assert(nova_keyboard_translate_scancode(0x39u, &shift, &extended) == ' ');
    assert(nova_keyboard_translate_scancode(0x1eu, NULL, &extended) == 0);

    puts("PS/2 Set-1 keyboard scancode tests passed.");
    return 0;
}
