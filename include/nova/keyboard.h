#ifndef NOVA_KEYBOARD_H
#define NOVA_KEYBOARD_H

/* Returns one translated ASCII key, or zero when no key is ready. */
char nova_keyboard_poll(void);

#endif
