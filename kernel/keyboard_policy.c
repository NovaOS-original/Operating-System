#include <stddef.h>
#include <stdint.h>
#include "nova/keyboard.h"

char nova_keyboard_translate_scancode(uint8_t scancode,
                                      uint8_t *shift_mask,
                                      uint8_t *extended_state) {
    if (shift_mask == NULL || extended_state == NULL) return 0;

    if (scancode == 0xe0u) { *extended_state = 1u; return 0; }
    if (scancode == 0xe1u) { *extended_state = 5u; return 0; }
    if (*extended_state != 0u) { --*extended_state; return 0; }

    if (scancode == 0x2au) { *shift_mask |= 1u; return 0; }
    if (scancode == 0x36u) { *shift_mask |= 2u; return 0; }
    if (scancode == 0xaau) { *shift_mask &= (uint8_t)~1u; return 0; }
    if (scancode == 0xb6u) { *shift_mask &= (uint8_t)~2u; return 0; }
    if ((scancode & 0x80u) != 0u) return 0;

    static const char normal[128] = {
        [0x02]='1',[0x03]='2',[0x04]='3',[0x05]='4',[0x06]='5',
        [0x07]='6',[0x08]='7',[0x09]='8',[0x0a]='9',[0x0b]='0',
        [0x0c]='-',[0x0d]='=',[0x0e]='\b',[0x0f]='\t',
        [0x10]='q',[0x11]='w',[0x12]='e',[0x13]='r',[0x14]='t',
        [0x15]='y',[0x16]='u',[0x17]='i',[0x18]='o',[0x19]='p',
        [0x1a]='[',[0x1b]=']',[0x1c]='\n',[0x1e]='a',[0x1f]='s',
        [0x20]='d',[0x21]='f',[0x22]='g',[0x23]='h',[0x24]='j',
        [0x25]='k',[0x26]='l',[0x27]=';',[0x28]=0x27,[0x29]=0x60,
        [0x2b]=0x5c,[0x2c]='z',[0x2d]='x',[0x2e]='c',[0x2f]='v',
        [0x30]='b',[0x31]='n',[0x32]='m',[0x33]=',',[0x34]='.',
        [0x35]='/',[0x39]=' '
    };
    static const char shifted[128] = {
        [0x02]='!',[0x03]='@',[0x04]='#',[0x05]='$',[0x06]='%',
        [0x07]='^',[0x08]='&',[0x09]='*',[0x0a]='(',[0x0b]=')',
        [0x0c]='_',[0x0d]='+',[0x0e]='\b',[0x0f]='\t',
        [0x10]='Q',[0x11]='W',[0x12]='E',[0x13]='R',[0x14]='T',
        [0x15]='Y',[0x16]='U',[0x17]='I',[0x18]='O',[0x19]='P',
        [0x1a]='{',[0x1b]='}',[0x1c]='\n',[0x1e]='A',[0x1f]='S',
        [0x20]='D',[0x21]='F',[0x22]='G',[0x23]='H',[0x24]='J',
        [0x25]='K',[0x26]='L',[0x27]=':',[0x28]=0x22,[0x29]='~',
        [0x2b]='|',[0x2c]='Z',[0x2d]='X',[0x2e]='C',[0x2f]='V',
        [0x30]='B',[0x31]='N',[0x32]='M',[0x33]='<',[0x34]='>',
        [0x35]='?',[0x39]=' '
    };

    return *shift_mask != 0u ? shifted[scancode] : normal[scancode];
}
