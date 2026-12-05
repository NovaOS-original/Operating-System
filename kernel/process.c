#include <stddef.h>
#include <stdint.h>
#include "nova/process.h"
#include "nova/interrupts.h"
#include "nova/vmm.h"
#include "nova/serial.h"
#include "nova/elf64_loader.h"
#include "nova/elf64_policy.h"
#include "user_probe_elf.h"

#define NOVA_PAGE_SIZE 4096u
#define NOVA_USER_TEST_CODE_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02000000))
#define NOVA_USER_TEST_STACK_BASE (NOVA_VMM_USER_BASE + UINT64_C(0x02002000))
#define NOVA_USER_TEST_MESSAGE_OFFSET 0x100u
#define NOVA_USER_TEST_MESSAGE_BASE (NOVA_USER_TEST_CODE_BASE + NOVA_USER_TEST_MESSAGE_OFFSET)
#define NOVA_USER_TEST_EXIT_SYSCALL 1u
#define NOVA_USER_TEST_WRITE_SYSCALL 2u
#define NOVA_USER_TEST_GETPID_SYSCALL 3u
#define NOVA_USER_TEST_EXIT_STATUS 42u
#define NOVA_USER_FAULT_EXIT_BASE UINT64_C(0xffffffffffff0000)
#define NOVA_USER_FAULT_ADDRESS (NOVA_VMM_USER_BASE + UINT64_C(0x1000))
#define NOVA_USER_PAGE_FAULT_VECTOR 14u
#define NOVA_PROCESS_MAX_WRITE 128u
#define NOVA_PROCESS_EBADF 9
#define NOVA_PROCESS_EFAULT 14
#define NOVA_PROCESS_EINVAL 22
#define NOVA_PROCESS_ENOSYS 38

enum nova_process_state {
    NOVA_PROCESS_FREE = 0,
    NOVA_PROCESS_READY,
    NOVA_PROCESS_RUNNING,
    NOVA_PROCESS_EXITED,
    NOVA_PROCESS_FAULTED
};

struct nova_process_control_block {
    uint64_t process_id;
    uint64_t hhdm_offset;
    uint64_t exit_status;
    struct nova_vmm_address_space address_space;
    enum nova_process_state state;
};

static volatile uint8_t user_context_active;
static struct nova_process_control_block active_process;
static struct nova_process_user_fault last_user_fault;
static uint64_t next_process_id = 1u;

static volatile uint8_t syscall_write_probe_ok;
static volatile uint8_t syscall_bad_pointer_probe_ok;
static volatile uint8_t syscall_range_overflow_probe_ok;
static volatile uint8_t syscall_length_limit_probe_ok;
static volatile uint8_t syscall_readonly_pointer_probe_ok;
static volatile uint8_t syscall_cross_page_atomic_probe_ok;
static volatile uint8_t syscall_getpid_copy_probe_ok;
static volatile uint8_t syscall_elf_bss_zero_probe_ok;
static volatile uint8_t syscall_elf_rejection_probe_ok;

static const uint8_t user_exit_code[] = {
    0xb8u, 0x01u, 0x00u, 0x00u, 0x00u,
    0xbfu, 0x2au, 0x00u, 0x00u, 0x00u,
    0xcdu, 0x80u,
    0x0fu, 0x0bu
};

/* The payload exercises valid/invalid write, range limits, getpid copy-out,
   read-only and cross-page destinations, then exits with status 42. */
static const uint8_t user_syscall_code[] = {
    /* write(stdout, message, message_length) */
    0xb8u,0x02u,0x00u,0x00u,0x00u,
    0xbfu,0x01u,0x00u,0x00u,0x00u,
    0x48u,0xbeu,0x00u,0x01u,0x00u,0x02u,0x00u,0x70u,0x00u,0x00u,
    0xbau,0x2fu,0x00u,0x00u,0x00u,
    0xcdu,0x80u,
    /* write with an out-of-aperture range: must return -EFAULT */
    0xb8u,0x02u,0x00u,0x00u,0x00u,
    0xbfu,0x01u,0x00u,0x00u,0x00u,
    0x48u,0xbeu,0xf8u,0xffu,0xffu,0xffu,0xffu,0xffu,0xffu,0xffu,
    0xbau,0x10u,0x00u,0x00u,0x00u,
    0xcdu,0x80u,
    /* write over the configured maximum: must return -EINVAL */
    0xb8u,0x02u,0x00u,0x00u,0x00u,
    0xbfu,0x01u,0x00u,0x00u,0x00u,
    0x48u,0xbeu,0x00u,0x01u,0x00u,0x02u,0x00u,0x70u,0x00u,0x00u,
    0xbau,0x81u,0x00u,0x00u,0x00u,
    0xcdu,0x80u,
    /* write using an unmapped address inside the user aperture */
    0xb8u,0x02u,0x00u,0x00u,0x00u,
    0xbfu,0x01u,0x00u,0x00u,0x00u,
    0x48u,0xbeu,0x00u,0x10u,0x00u,0x00u,0x00u,0x70u,0x00u,0x00u,
    0xbau,0x04u,0x00u,0x00u,0x00u,
    0xcdu,0x80u,
    /* getpid(copyout -> RX code page): must reject a non-writable user page */
    0xb8u,0x03u,0x00u,0x00u,0x00u,
    0x48u,0xbfu,0x00u,0x00u,0x00u,0x02u,0x00u,0x70u,0x00u,0x00u,
    0xcdu,0x80u,
    /* getpid(copyout -> final four bytes of RW page): no partial write */
    0xb8u,0x03u,0x00u,0x00u,0x00u,
    0x48u,0xbfu,0xfcu,0x2fu,0x00u,0x02u,0x00u,0x70u,0x00u,0x00u,
    0xcdu,0x80u,
    /* getpid(copyout -> normal RW user buffer) */
    0xb8u,0x03u,0x00u,0x00u,0x00u,
    0x48u,0xbfu,0x00u,0x21u,0x00u,0x02u,0x00u,0x70u,0x00u,0x00u,
    0xcdu,0x80u,
    /* exit(42) */
    0xb8u,0x01u,0x00u,0x00u,0x00u,
    0xbfu,0x2au,0x00u,0x00u,0x00u,
    0xcdu,0x80u,
    0x0fu,0x0bu
};

static const uint8_t user_syscall_message[] =
    "NOVA ring-3 syscall: bounded copy-in/out works\n";

/* mov rax,unmapped_user_va; mov rbx,[rax]; ud2. Expected to raise #PF. */
static const uint8_t user_fault_code[] = {
    0x48u, 0xb8u, 0x00u, 0x10u, 0x00u, 0x00u, 0x00u, 0x70u, 0x00u, 0x00u,
    0x48u, 0x8bu, 0x18u,
    0x0fu, 0x0bu
};

extern uint64_t nova_user_context_enter(uint64_t entry, uint64_t stack);
extern __attribute__((noreturn)) void
nova_user_context_exit(uint64_t status);

static int user_span_valid(uint64_t address, size_t length) {
    if (length == 0u)
        return address >= NOVA_VMM_USER_BASE &&
               address <= NOVA_VMM_USER_LIMIT;
    return address >= NOVA_VMM_USER_BASE &&
           address < NOVA_VMM_USER_LIMIT &&
           (uint64_t)length <= NOVA_VMM_USER_LIMIT - address;
}

/* Validate every page before starting a copy. copy_to_user therefore
   cannot partially modify an earlier page when a later page is unmapped. */
static int user_range_access_valid(uint64_t address, size_t length,
                                   uint64_t required_flags) {
    if (!user_context_active ||
        active_process.state != NOVA_PROCESS_RUNNING ||
        !active_process.address_space.ready ||
        !user_span_valid(address, length))
        return 0;

    size_t remaining = length;
    uint64_t cursor = address;
    while (remaining > 0u) {
        uint64_t physical = 0u;
        uint64_t flags = 0u;
        if (!nova_vmm_address_space_translate(
                &active_process.address_space, cursor, &physical, &flags) ||
            (flags & required_flags) != required_flags ||
            physical > UINT64_MAX - active_process.hhdm_offset)
            return 0;
        const size_t page_offset = (size_t)(cursor & (NOVA_PAGE_SIZE - 1u));
        size_t chunk = NOVA_PAGE_SIZE - page_offset;
        if (chunk > remaining) chunk = remaining;
        cursor += (uint64_t)chunk;
        remaining -= chunk;
    }
    return 1;
}

/* Read user virtual memory through translations; never dereference user VA
   directly while the kernel is servicing a syscall. */
static int copy_from_user(void *destination, uint64_t source, size_t length) {
    if (destination == NULL ||
        !user_range_access_valid(source, length, NOVA_VMM_USER))
        return 0;

    uint8_t *out = (uint8_t *)destination;
    size_t remaining = length;
    uint64_t cursor = source;

    while (remaining > 0u) {
        uint64_t physical = 0u;
        uint64_t flags = 0u;
        if (!nova_vmm_address_space_translate(
                &active_process.address_space, cursor, &physical, &flags) ||
            (flags & NOVA_VMM_USER) == 0u ||
            physical > UINT64_MAX - active_process.hhdm_offset)
            return 0;

        const size_t page_offset = (size_t)(cursor & (NOVA_PAGE_SIZE - 1u));
        size_t chunk = NOVA_PAGE_SIZE - page_offset;
        if (chunk > remaining) chunk = remaining;

        const volatile uint8_t *in =
            (const volatile uint8_t *)(uintptr_t)
                (active_process.hhdm_offset + physical);
        for (size_t i = 0; i < chunk; ++i)
            out[i] = in[i];

        out += chunk;
        cursor += (uint64_t)chunk;
        remaining -= chunk;
    }
    return 1;
}

/* Write kernel-owned bytes only to user-writable pages. */
static int copy_to_user(uint64_t destination, const void *source,
                        size_t length) {
    if (source == NULL ||
        !user_range_access_valid(
            destination, length, NOVA_VMM_USER | NOVA_VMM_WRITE))
        return 0;

    const uint8_t *in = (const uint8_t *)source;
    size_t remaining = length;
    uint64_t cursor = destination;

    while (remaining > 0u) {
        uint64_t physical = 0u;
        uint64_t flags = 0u;
        if (!nova_vmm_address_space_translate(
                &active_process.address_space, cursor, &physical, &flags) ||
            (flags & (NOVA_VMM_USER | NOVA_VMM_WRITE)) !=
                (NOVA_VMM_USER | NOVA_VMM_WRITE) ||
            physical > UINT64_MAX - active_process.hhdm_offset)
            return 0;

        const size_t page_offset = (size_t)(cursor & (NOVA_PAGE_SIZE - 1u));
        size_t chunk = NOVA_PAGE_SIZE - page_offset;
        if (chunk > remaining) chunk = remaining;

        volatile uint8_t *out =
            (volatile uint8_t *)(uintptr_t)
                (active_process.hhdm_offset + physical);
        for (size_t i = 0; i < chunk; ++i)
            out[i] = in[i];

        in += chunk;
        cursor += (uint64_t)chunk;
        remaining -= chunk;
    }
    return 1;
}

static int64_t syscall_write(uint64_t descriptor, uint64_t user_buffer,
                             uint64_t length) {
    if (descriptor != 1u && descriptor != 2u)
        return -NOVA_PROCESS_EBADF;
    if (length > NOVA_PROCESS_MAX_WRITE) {
        if (user_buffer == NOVA_USER_TEST_MESSAGE_BASE && length == 129u)
            syscall_length_limit_probe_ok = 1u;
        return -NOVA_PROCESS_EINVAL;
    }
    uint8_t buffer[NOVA_PROCESS_MAX_WRITE];
    if (length != 0u &&
        !copy_from_user(buffer, user_buffer, (size_t)length)) {
        if (user_buffer == NOVA_USER_FAULT_ADDRESS && length == 4u)
            syscall_bad_pointer_probe_ok = 1u;
        if (user_buffer == UINT64_MAX - 7u && length == 16u)
            syscall_range_overflow_probe_ok = 1u;
        return -NOVA_PROCESS_EFAULT;
    }

    if (user_buffer == NOVA_USER_TEST_MESSAGE_BASE &&
        length == sizeof(user_syscall_message) - 1u) {
        size_t i = 0u;
        while (i < (size_t)length &&
               buffer[i] == user_syscall_message[i])
            ++i;
        if (i == (size_t)length)
            syscall_write_probe_ok = 1u;
    }

    for (size_t i = 0; i < (size_t)length; ++i) {
        if (buffer[i] == '\n')
            nova_serial_putc('\r');
        nova_serial_putc((char)buffer[i]);
    }
    return (int64_t)length;
}

static int64_t syscall_getpid(uint64_t user_output) {
    const uint64_t pid = active_process.process_id;
    uint64_t round_trip = 0u;
    if (!copy_to_user(user_output, &pid, sizeof(pid))) {
        if (user_output == NOVA_USER_TEST_CODE_BASE)
            syscall_readonly_pointer_probe_ok = 1u;
        if (user_output == NOVA_USER_TEST_STACK_BASE +
                           NOVA_PAGE_SIZE - 4u) {
            uint32_t before = UINT32_MAX;
            if (copy_from_user(&before, user_output, sizeof(before)) &&
                before == 0u)
                syscall_cross_page_atomic_probe_ok = 1u;
        }
        return -NOVA_PROCESS_EFAULT;
    }
    if (!copy_from_user(&round_trip, user_output, sizeof(round_trip)) ||
        round_trip != pid)
        return -NOVA_PROCESS_EFAULT;
    syscall_getpid_copy_probe_ok = 1u;
    return (int64_t)pid;
}

static uint64_t run_user_payload(uint64_t hhdm_offset,
                                 const uint8_t *payload, size_t payload_size,
                                 const uint8_t *extra, size_t extra_size,
                                 size_t extra_offset) {
    struct nova_vmm_address_space space = {0};
    struct nova_vmm_user_region code_region = {0};
    struct nova_vmm_user_region stack_region = {0};
    uint64_t code_physical = 0u;
    uint64_t result = UINT64_MAX;
    int address_space_active = 0;

    if (hhdm_offset == 0u || payload == NULL || payload_size == 0u ||
        payload_size > NOVA_PAGE_SIZE || user_context_active ||
        (extra_size != 0u &&
         (extra == NULL || extra_offset > NOVA_PAGE_SIZE ||
          extra_size > NOVA_PAGE_SIZE - extra_offset)))
        return UINT64_MAX;

    if (!nova_vmm_address_space_create(&space))
        goto cleanup;
    if (!nova_vmm_address_space_alloc_region(
            &space, NOVA_USER_TEST_CODE_BASE, 1u,
            NOVA_VMM_USER | NOVA_VMM_EXECUTE, &code_region) ||
        !nova_vmm_address_space_alloc_region(
            &space, NOVA_USER_TEST_STACK_BASE, 1u,
            NOVA_VMM_USER | NOVA_VMM_WRITE, &stack_region))
        goto cleanup;

    if (!nova_vmm_address_space_translate(
            &space, NOVA_USER_TEST_CODE_BASE, &code_physical, NULL) ||
        code_physical == 0u || code_physical > UINT64_MAX - hhdm_offset)
        goto cleanup;

    volatile uint8_t *destination =
        (volatile uint8_t *)(uintptr_t)(hhdm_offset + code_physical);
    for (size_t i = 0; i < payload_size; ++i)
        destination[i] = payload[i];
    for (size_t i = 0; i < extra_size; ++i)
        destination[extra_offset + i] = extra[i];

    if (next_process_id == 0u || next_process_id == UINT64_MAX)
        goto cleanup;
    active_process.process_id = next_process_id++;
    active_process.hhdm_offset = hhdm_offset;
    active_process.address_space = space;
    active_process.exit_status = UINT64_MAX;
    active_process.state = NOVA_PROCESS_READY;

    if (!nova_vmm_address_space_activate(&space))
        goto cleanup;
    address_space_active = 1;
    user_context_active = 1u;
    active_process.state = NOVA_PROCESS_RUNNING;

    const uint64_t user_stack =
        NOVA_USER_TEST_STACK_BASE + NOVA_PAGE_SIZE - 16u;
    result = nova_user_context_enter(NOVA_USER_TEST_CODE_BASE, user_stack);
    user_context_active = 0u;

    if (active_process.state == NOVA_PROCESS_RUNNING) {
        active_process.state = NOVA_PROCESS_EXITED;
        active_process.exit_status = result;
    }

    if (!nova_vmm_address_space_activate_kernel())
        goto cleanup;
    address_space_active = 0;

cleanup:
    user_context_active = 0u;
    if (address_space_active &&
        !nova_vmm_address_space_activate_kernel())
        for (;;) __asm__ volatile ("cli; hlt");

    if (code_region.ready &&
        !nova_vmm_address_space_free_region(&space, &code_region))
        for (;;) __asm__ volatile ("cli; hlt");
    if (stack_region.ready &&
        !nova_vmm_address_space_free_region(&space, &stack_region))
        for (;;) __asm__ volatile ("cli; hlt");
    if (space.ready && !nova_vmm_address_space_destroy(&space))
        for (;;) __asm__ volatile ("cli; hlt");

    active_process = (struct nova_process_control_block){0};
    return result;
}


static void elf_copy_bytes(uint8_t *destination,
                           const uint8_t *source, size_t length) {
    for (size_t i = 0; i < length; ++i)
        destination[i] = source[i];
}

static void elf_store_u16(uint8_t *image, size_t offset, uint16_t value) {
    image[offset] = (uint8_t)value;
    image[offset + 1u] = (uint8_t)(value >> 8);
}

static void elf_store_u32(uint8_t *image, size_t offset, uint32_t value) {
    for (size_t i = 0; i < 4u; ++i)
        image[offset + i] = (uint8_t)(value >> (i * 8u));
}

static void elf_store_u64(uint8_t *image, size_t offset, uint64_t value) {
    for (size_t i = 0; i < 8u; ++i)
        image[offset + i] = (uint8_t)(value >> (i * 8u));
}

static int elf_rejects_image_without_mapping(
    struct nova_vmm_address_space *space,
    const uint8_t *candidate, size_t image_size, uint64_t hhdm_offset) {
    struct nova_elf64_loaded_image rejected = {0};
    if (nova_elf64_load_user_image(
            space, candidate, image_size, hhdm_offset, &rejected))
        return 0;
    if (rejected.entry_point != 0u || rejected.segment_count != 0u)
        return 0;

    uint64_t physical = 0u;
    return !nova_vmm_address_space_translate(
               space, NOVA_USER_TEST_CODE_BASE, &physical, NULL) &&
           !nova_vmm_address_space_translate(
               space, NOVA_USER_TEST_CODE_BASE + NOVA_PAGE_SIZE,
               &physical, NULL);
}

static int elf64_rejection_smoke_test(
    struct nova_vmm_address_space *space, uint64_t hhdm_offset) {
    uint8_t candidate[NOVA_USER_PROBE_ELF_IMAGE_SIZE];

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    candidate[0] ^= 0xffu;
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    elf_store_u16(candidate, 16u, 3u); /* ET_DYN is not accepted. */
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    elf_store_u16(candidate, 18u, 3u); /* Not x86-64. */
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    elf_store_u64(candidate, 24u,
                  NOVA_USER_TEST_CODE_BASE + NOVA_PAGE_SIZE); /* NX entry. */
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    elf_store_u32(candidate, 68u,
                  NOVA_ELF64_PF_R | NOVA_ELF64_PF_W | NOVA_ELF64_PF_X);
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    elf_store_u64(candidate, 136u,
                  NOVA_USER_TEST_CODE_BASE + 0x800u); /* Same page as text. */
    elf_store_u64(candidate, 144u,
                  NOVA_USER_TEST_CODE_BASE + 0x800u);
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    elf_store_u32(candidate, 64u, 2u); /* PT_DYNAMIC is rejected. */
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    elf_store_u64(candidate, 32u, UINT64_MAX); /* PHDR offset overflow. */
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate), hhdm_offset))
        return 0;

    elf_copy_bytes(candidate, nova_user_probe_elf_image,
                   sizeof(candidate));
    if (!elf_rejects_image_without_mapping(
            space, candidate, sizeof(candidate) - 1u, hhdm_offset))
        return 0;

    return 1;
}

static uint64_t run_user_elf_image(uint64_t hhdm_offset) {
    struct nova_vmm_address_space space = {0};
    struct nova_elf64_loaded_image loaded = {0};
    struct nova_vmm_user_region stack_region = {0};
    uint64_t result = UINT64_MAX;
    int address_space_active = 0;

    if (hhdm_offset == 0u || user_context_active)
        return UINT64_MAX;
    if (!nova_vmm_address_space_create(&space))
        goto cleanup;

    if (!elf64_rejection_smoke_test(&space, hhdm_offset))
        goto cleanup;
    syscall_elf_rejection_probe_ok = 1u;

    if (!nova_elf64_load_user_image(
            &space, nova_user_probe_elf_image,
            NOVA_USER_PROBE_ELF_IMAGE_SIZE, hhdm_offset, &loaded) ||
        loaded.segment_count != 2u ||
        loaded.entry_point != NOVA_USER_TEST_CODE_BASE)
        goto cleanup;

    if (!nova_vmm_address_space_alloc_region(
            &space, NOVA_USER_TEST_STACK_BASE, 1u,
            NOVA_VMM_USER | NOVA_VMM_WRITE, &stack_region))
        goto cleanup;

    uint64_t entry_physical = 0u, entry_flags = 0u;
    uint64_t data_physical = 0u, data_flags = 0u;
    if (!nova_vmm_address_space_translate(
            &space, loaded.entry_point, &entry_physical, &entry_flags) ||
        (entry_flags & (NOVA_VMM_USER | NOVA_VMM_EXECUTE)) !=
            (NOVA_VMM_USER | NOVA_VMM_EXECUTE) ||
        (entry_flags & NOVA_VMM_WRITE) != 0u ||
        !nova_vmm_address_space_translate(
            &space, NOVA_USER_TEST_CODE_BASE + NOVA_PAGE_SIZE,
            &data_physical, &data_flags) ||
        (data_flags & (NOVA_VMM_USER | NOVA_VMM_WRITE)) !=
            (NOVA_VMM_USER | NOVA_VMM_WRITE) ||
        (data_flags & NOVA_VMM_EXECUTE) != 0u ||
        entry_physical > UINT64_MAX - hhdm_offset ||
        data_physical > UINT64_MAX - hhdm_offset)
        goto cleanup;

    const volatile uint8_t *file_data =
        (const volatile uint8_t *)(uintptr_t)(hhdm_offset + data_physical);
    static const uint8_t expected_data[8] = {
        0x4eu, 0x4fu, 0x56u, 0x41u, 0x44u, 0x41u, 0x54u, 0x41u
    };
    for (size_t i = 0; i < sizeof(expected_data); ++i) {
        if (file_data[i] != expected_data[i])
            goto cleanup;
    }

    uint64_t bss_physical = 0u;
    uint64_t bss_flags = 0u;
    if (!nova_vmm_address_space_translate(
            &space, NOVA_USER_TEST_CODE_BASE + NOVA_PAGE_SIZE + 8u,
            &bss_physical, &bss_flags) ||
        (bss_flags & (NOVA_VMM_USER | NOVA_VMM_WRITE)) !=
            (NOVA_VMM_USER | NOVA_VMM_WRITE) ||
        bss_physical > UINT64_MAX - hhdm_offset)
        goto cleanup;
    const volatile uint64_t *bss_value =
        (const volatile uint64_t *)(uintptr_t)(hhdm_offset + bss_physical);
    if (*bss_value != 0u)
        goto cleanup;
    syscall_elf_bss_zero_probe_ok = 1u;

    if (next_process_id == 0u || next_process_id == UINT64_MAX)
        goto cleanup;
    active_process.process_id = next_process_id++;
    active_process.hhdm_offset = hhdm_offset;
    active_process.address_space = space;
    active_process.exit_status = UINT64_MAX;
    active_process.state = NOVA_PROCESS_READY;

    if (!nova_vmm_address_space_activate(&space))
        goto cleanup;
    address_space_active = 1;
    user_context_active = 1u;
    active_process.state = NOVA_PROCESS_RUNNING;

    const uint64_t user_stack =
        NOVA_USER_TEST_STACK_BASE + NOVA_PAGE_SIZE - 16u;
    result = nova_user_context_enter(loaded.entry_point, user_stack);
    user_context_active = 0u;

    if (active_process.state == NOVA_PROCESS_RUNNING) {
        active_process.state = NOVA_PROCESS_EXITED;
        active_process.exit_status = result;
    }
    if (!nova_vmm_address_space_activate_kernel())
        goto cleanup;
    address_space_active = 0;

cleanup:
    user_context_active = 0u;
    if (address_space_active &&
        !nova_vmm_address_space_activate_kernel())
        for (;;) __asm__ volatile ("cli; hlt");

    if (loaded.segment_count != 0u &&
        !nova_elf64_unload_user_image(&space, &loaded))
        for (;;) __asm__ volatile ("cli; hlt");
    if (stack_region.ready &&
        !nova_vmm_address_space_free_region(&space, &stack_region))
        for (;;) __asm__ volatile ("cli; hlt");
    if (space.ready && !nova_vmm_address_space_destroy(&space))
        for (;;) __asm__ volatile ("cli; hlt");

    active_process = (struct nova_process_control_block){0};
    return result;
}

void nova_process_handle_syscall(struct nova_interrupt_frame *frame) {
    if (frame == NULL || !user_context_active ||
        (frame->cs & 3u) != 3u ||
        active_process.state != NOVA_PROCESS_RUNNING) {
        if (frame != NULL)
            frame->rax = (uint64_t)(int64_t)-NOVA_PROCESS_ENOSYS;
        return;
    }

    switch (frame->rax) {
        case NOVA_USER_TEST_EXIT_SYSCALL:
            active_process.state = NOVA_PROCESS_EXITED;
            active_process.exit_status = frame->rdi;
            nova_user_context_exit(frame->rdi);
            break;
        case NOVA_USER_TEST_WRITE_SYSCALL:
            frame->rax = (uint64_t)syscall_write(
                frame->rdi, frame->rsi, frame->rdx);
            break;
        case NOVA_USER_TEST_GETPID_SYSCALL:
            frame->rax = (uint64_t)syscall_getpid(frame->rdi);
            break;
        default:
            frame->rax = (uint64_t)(int64_t)-NOVA_PROCESS_ENOSYS;
            break;
    }
}

__attribute__((noreturn))
void nova_process_handle_user_exception(struct nova_interrupt_frame *frame) {
    if (frame == NULL || !user_context_active ||
        active_process.state != NOVA_PROCESS_RUNNING ||
        (frame->cs & 3u) != 3u ||
        frame->vector == 2u || frame->vector == 8u || frame->vector == 18u) {
        for (;;) __asm__ volatile ("cli; hlt");
    }

    last_user_fault.vector = frame->vector;
    last_user_fault.error_code = frame->error_code;
    last_user_fault.instruction_pointer = frame->rip;
    last_user_fault.fault_address = 0u;
    active_process.state = NOVA_PROCESS_FAULTED;
    if (frame->vector == NOVA_USER_PAGE_FAULT_VECTOR) {
        uint64_t fault_address = 0u;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(fault_address));
        last_user_fault.fault_address = fault_address;
    }

    nova_user_context_exit(NOVA_USER_FAULT_EXIT_BASE | frame->vector);
}

int nova_process_get_last_user_fault(struct nova_process_user_fault *fault) {
    if (fault == NULL || last_user_fault.vector == 0u)
        return 0;
    *fault = last_user_fault;
    return 1;
}

int nova_process_run_user_mode_smoke_test(uint64_t hhdm_offset) {
    last_user_fault = (struct nova_process_user_fault){0};
    return run_user_payload(hhdm_offset, user_exit_code,
                            sizeof(user_exit_code), NULL, 0u, 0u) ==
           NOVA_USER_TEST_EXIT_STATUS;
}

int nova_process_run_syscall_smoke_test(uint64_t hhdm_offset) {
    syscall_write_probe_ok = 0u;
    syscall_bad_pointer_probe_ok = 0u;
    syscall_range_overflow_probe_ok = 0u;
    syscall_length_limit_probe_ok = 0u;
    syscall_readonly_pointer_probe_ok = 0u;
    syscall_cross_page_atomic_probe_ok = 0u;
    syscall_getpid_copy_probe_ok = 0u;
    syscall_elf_bss_zero_probe_ok = 0u;
    syscall_elf_rejection_probe_ok = 0u;

    const uint64_t exit_status = run_user_elf_image(hhdm_offset);
    return exit_status == NOVA_USER_TEST_EXIT_STATUS &&
           syscall_write_probe_ok &&
           syscall_bad_pointer_probe_ok &&
           syscall_range_overflow_probe_ok &&
           syscall_length_limit_probe_ok &&
           syscall_readonly_pointer_probe_ok &&
           syscall_cross_page_atomic_probe_ok &&
           syscall_getpid_copy_probe_ok &&
           syscall_elf_bss_zero_probe_ok &&
           syscall_elf_rejection_probe_ok;
}

int nova_process_run_user_fault_smoke_test(uint64_t hhdm_offset) {
    last_user_fault = (struct nova_process_user_fault){0};
    const uint64_t exit_status =
        run_user_payload(hhdm_offset, user_fault_code,
                         sizeof(user_fault_code), NULL, 0u, 0u);
    struct nova_process_user_fault fault = {0};
    return exit_status ==
               (NOVA_USER_FAULT_EXIT_BASE | NOVA_USER_PAGE_FAULT_VECTOR) &&
           nova_process_get_last_user_fault(&fault) &&
           fault.vector == NOVA_USER_PAGE_FAULT_VECTOR &&
           (fault.error_code & (1u << 2)) != 0u &&
           fault.fault_address == NOVA_USER_FAULT_ADDRESS &&
           fault.instruction_pointer >= NOVA_USER_TEST_CODE_BASE &&
           fault.instruction_pointer <
               NOVA_USER_TEST_CODE_BASE + NOVA_PAGE_SIZE;
}
