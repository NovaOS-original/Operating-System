#ifndef NOVA_SYSCALL_H
#define NOVA_SYSCALL_H

#include <stdint.h>

/* Initial x86_64 NOVA user ABI. Arguments use the System V register order:
   syscall number in RAX, then RDI, RSI, RDX, R10, R8, R9. */
#define NOVA_SYSCALL_VECTOR 0x80u
#define NOVA_SYSCALL_EXIT   1u
#define NOVA_SYSCALL_WRITE  2u
/* READ is non-blocking: it returns queued keyboard bytes or zero. */
#define NOVA_SYSCALL_READ   3u
#define NOVA_SYSCALL_YIELD  4u /* Voluntary cooperative task yield. */

/* The first write implementation exposes only the serial-backed stdout sink. */
#define NOVA_SYSCALL_FD_STDIN  0u
#define NOVA_SYSCALL_FD_STDOUT 1u
#define NOVA_SYSCALL_READ_MAX  255u
#define NOVA_SYSCALL_WRITE_MAX 255u

/* Error numbers are returned as negative values in RAX. */
#define NOVA_SYSCALL_ERRNO_EBADF  9u
#define NOVA_SYSCALL_ERRNO_EFAULT 14u
#define NOVA_SYSCALL_ERRNO_EINVAL 22u
#define NOVA_SYSCALL_ERRNO_ENOSYS 38u

static inline uint64_t nova_syscall_error(uint64_t error_number) {
    return (uint64_t)(0u - error_number);
}

#endif
