#include <stdio.h>
#include <string.h>
#include "nova/sha256.h"

static int check_vector(const char *input, const char *expected) {
    uint8_t digest[32];
    char actual[65];
    static const char hex[] = "0123456789abcdef";
    const size_t length = strlen(input);
    nova_sha256((const uint8_t *)input, length, digest);
    for (size_t i = 0; i < sizeof(digest); ++i) {
        actual[i * 2] = hex[digest[i] >> 4];
        actual[i * 2 + 1] = hex[digest[i] & 0x0f];
    }
    actual[64] = '\0';
    if (strcmp(actual, expected) == 0) return 0;
    fprintf(stderr, "SHA-256 mismatch\nexpected: %s\nactual:   %s\n", expected, actual);
    return 1;
}

int main(void) {
    if (check_vector("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")) return 1;
    if (check_vector("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")) return 1;
    if (check_vector("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")) return 1;
    if (check_vector("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
                     "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
        "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1")) return 1;
    puts("SHA-256 test vectors passed.");
    return 0;
}
