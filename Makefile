# NOVA OS build: the only implemented kernel target in this milestone is x86_64.
ARCH ?= x86_64
CROSS ?=
CC = $(CROSS)gcc
LD = $(CROSS)ld

ifeq ($(ARCH),x86_64)
ARCH_FLAGS := -m64 -march=x86-64 -mtune=generic -mno-red-zone -mcmodel=kernel -mgeneral-regs-only
else
$(error Unsupported ARCH='$(ARCH)'. Implemented target: x86_64. See docs/COMPATIBILITY.md)
endif

CFLAGS := -std=gnu11 -O2 -Wall -Wextra -Werror -ffreestanding \
          -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables \
          -fno-unwind-tables $(ARCH_FLAGS) -Iinclude $(EXTRA_CFLAGS)
LDFLAGS := -nostdlib -z max-page-size=0x1000 -T linker.ld
BUILD := build
KERNEL := $(BUILD)/kernel.elf
ISO := $(BUILD)/novaos.iso
LIMINE_VERSION := 12.9.3
LIMINE_ROOT := vendor/limine
LIMINE_ARCHIVE := $(BUILD)/limine-binary.tar.gz
SOURCES := kernel/kernel.c kernel/cpu.c kernel/serial.c kernel/graphics.c kernel/keyboard.c kernel/sha256.c kernel/pmm.c kernel/vmm.c kernel/vmm_policy.c kernel/vmm_guard_policy.c kernel/user_frame_policy.c kernel/vmm_region_policy.c kernel/heap.c kernel/kstack.c kernel/kstack_policy.c kernel/heap_policy.c kernel/gdt_policy.c kernel/acpi.c kernel/acpi_policy.c kernel/pci.c kernel/pci_policy.c kernel/lapic.c kernel/lapic_policy.c kernel/ioapic.c kernel/ioapic_policy.c kernel/ioapic_route_policy.c kernel/keyboard_policy.c kernel/process_policy.c kernel/task_context_policy.c kernel/process.c
OBJECTS := $(patsubst kernel/%.c,$(BUILD)/%.o,$(SOURCES)) $(BUILD)/entry.o $(BUILD)/interrupt_controller.o $(BUILD)/interrupts.o $(BUILD)/gdt_runtime.o $(BUILD)/gdt.o $(BUILD)/stack_switch.o $(BUILD)/user_mode.o $(BUILD)/task_context.o

.PHONY: all kernel iso run vm debug clean limine check-toolchain info test-host pagefault-test-iso doublefault-test-iso guardfault-test-iso heapguardfault-test-iso heapguardlowfault-test-iso kstackguardlowfault-test-iso kstackguardhighfault-test-iso runtimeguardlowfault-test-iso runtimeguardhighfault-test-iso rsp0guardlowfault-test-iso rsp0guardhighfault-test-iso
all: iso

info:
	@echo "NOVA OS target: $(ARCH)"
	@echo "Compiler: $(CC)"
	@echo "Bootloader: Limine v$(LIMINE_VERSION)"

check-toolchain:
	@command -v $(CC) >/dev/null || (echo "Missing compiler $(CC)"; exit 1)
	@command -v $(LD) >/dev/null || (echo "Missing linker $(LD)"; exit 1)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: kernel/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/entry.o: kernel/entry.S | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/gdt_runtime.o: kernel/gdt.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/gdt.o: kernel/gdt.S | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/stack_switch.o: kernel/stack_switch.S | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/user_mode.o: kernel/user_mode.S | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/task_context.o: kernel/task_context.S | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/interrupt_controller.o: kernel/interrupts.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/interrupts.o: kernel/interrupts.S | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

kernel: info check-toolchain $(KERNEL)

test-host: | $(BUILD)
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/sha256.c tests/sha256_test.c -o $(BUILD)/sha256-test
	$(BUILD)/sha256-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/pmm.c tests/pmm_test.c -o $(BUILD)/pmm-test
	$(BUILD)/pmm-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/vmm_policy.c tests/vmm_policy_test.c -o $(BUILD)/vmm-policy-test
	$(BUILD)/vmm-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/user_frame_policy.c tests/user_frame_policy_test.c -o $(BUILD)/user-frame-policy-test
	$(BUILD)/user-frame-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/vmm_region_policy.c tests/vmm_region_policy_test.c -o $(BUILD)/vmm-region-policy-test
	$(BUILD)/vmm-region-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/vmm_policy.c kernel/vmm_guard_policy.c tests/vmm_guard_policy_test.c -o $(BUILD)/vmm-guard-policy-test
	$(BUILD)/vmm-guard-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/kstack_policy.c tests/kstack_policy_test.c -o $(BUILD)/kstack-policy-test
	$(BUILD)/kstack-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/heap_policy.c tests/heap_policy_test.c -o $(BUILD)/heap-policy-test
	$(BUILD)/heap-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/gdt_policy.c tests/gdt_policy_test.c -o $(BUILD)/gdt-policy-test
	$(BUILD)/gdt-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/acpi_policy.c tests/acpi_policy_test.c -o $(BUILD)/acpi-policy-test
	$(BUILD)/acpi-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/pci_policy.c tests/pci_policy_test.c -o $(BUILD)/pci-policy-test
	$(BUILD)/pci-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/lapic_policy.c tests/lapic_policy_test.c -o $(BUILD)/lapic-policy-test
	$(BUILD)/lapic-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/ioapic_policy.c tests/ioapic_policy_test.c -o $(BUILD)/ioapic-policy-test
	$(BUILD)/ioapic-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/ioapic_route_policy.c tests/ioapic_route_policy_test.c -o $(BUILD)/ioapic-route-policy-test
	$(BUILD)/ioapic-route-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/keyboard_policy.c tests/keyboard_policy_test.c -o $(BUILD)/keyboard-policy-test
	$(BUILD)/keyboard-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/process_policy.c tests/process_policy_test.c -o $(BUILD)/process-policy-test
	$(BUILD)/process-policy-test
	gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude kernel/task_context_policy.c tests/task_context_policy_test.c -o $(BUILD)/task-context-policy-test
	$(BUILD)/task-context-policy-test

$(KERNEL): $(OBJECTS) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)

limine: | $(BUILD)
	@if [ ! -f $(LIMINE_ROOT)/limine-bios.sys ] && [ ! -f $(LIMINE_ROOT)/limine/limine-bios.sys ]; then \
		rm -rf $(LIMINE_ROOT) $(BUILD)/limine-unpack; \
		mkdir -p $(LIMINE_ROOT) $(BUILD)/limine-unpack; \
		curl -fL --retry 3 --retry-delay 1 https://github.com/Limine-Bootloader/Limine/releases/download/v$(LIMINE_VERSION)/limine-binary.tar.gz -o $(LIMINE_ARCHIVE) || exit $$?; \
		tar -xzf $(LIMINE_ARCHIVE) -C $(BUILD)/limine-unpack || exit $$?; \
		cp -a $(BUILD)/limine-unpack/. $(LIMINE_ROOT)/; \
	fi
	@LIMINE_BIN="$$(dirname "$$(find $(LIMINE_ROOT) -name limine-bios.sys -type f -print -quit)")"; \
	test -n "$$LIMINE_BIN" || (echo "Limine BIOS binary missing after extracting official v$(LIMINE_VERSION) release."; exit 1); \
	test -f "$$LIMINE_BIN/limine-uefi-cd.bin" || (echo "Limine UEFI CD image missing."; exit 1); \
	test -f "$$LIMINE_BIN/BOOTX64.EFI" || (echo "Limine BOOTX64.EFI missing."; exit 1); \
	if [ ! -x "$$LIMINE_BIN/limine" ]; then \
		if [ -f "$$LIMINE_BIN/Makefile" ]; then $(MAKE) -C "$$LIMINE_BIN" || exit $$?; fi; \
	fi; \
	test -x "$$LIMINE_BIN/limine" || (echo "Limine installer tool missing or not executable."; exit 1)

iso: kernel limine
	@command -v xorriso >/dev/null || (echo "Missing xorriso."; exit 1)
	rm -rf $(BUILD)/iso
	mkdir -p $(BUILD)/iso/boot/limine $(BUILD)/iso/EFI/BOOT
	@LIMINE_BIN="$$(dirname "$$(find $(LIMINE_ROOT) -name limine-bios.sys -type f -print -quit)")"; \
	cp $(KERNEL) $(BUILD)/iso/boot/kernel.elf && \
	cp limine.conf $(BUILD)/iso/limine.conf && \
	cp "$$LIMINE_BIN/limine-bios.sys" "$$LIMINE_BIN/limine-bios-cd.bin" "$$LIMINE_BIN/limine-uefi-cd.bin" $(BUILD)/iso/boot/limine/ && \
	cp "$$LIMINE_BIN/BOOTX64.EFI" $(BUILD)/iso/EFI/BOOT/ && \
	xorriso -as mkisofs -R -r -J -b boot/limine/limine-bios-cd.bin -no-emul-boot -boot-load-size 4 -boot-info-table --efi-boot boot/limine/limine-uefi-cd.bin -efi-boot-part --efi-boot-image --protective-msdos-label $(BUILD)/iso -o $(ISO) && \
	"$$LIMINE_BIN/limine" bios-install $(ISO)

run: iso
	qemu-system-x86_64 -machine q35 -m 512M -cdrom $(ISO) -boot d -serial stdio -monitor none -no-reboot -no-shutdown

vm: run

# Starts a GDB server on TCP port 1234 and pauses before the first instruction.
debug: iso
	qemu-system-x86_64 -machine q35 -m 512M -cdrom $(ISO) -boot d -S -s -serial stdio -monitor none -no-reboot -no-shutdown

clean:
	rm -rf $(BUILD)

# Build a separate ISO that deliberately faults after the new IDT/TSS are live.
pagefault-test-iso:
	$(MAKE) BUILD=build-pagefault EXTRA_CFLAGS=-DNOVA_TEST_PAGE_FAULT iso

# Build a separate ISO that escalates a controlled #PF delivery failure into #DF.
doublefault-test-iso:
	$(MAKE) BUILD=build-doublefault EXTRA_CFLAGS=-DNOVA_TEST_DOUBLE_FAULT iso

# Build a separate ISO that accesses a reserved, unmapped guard page.
guardfault-test-iso:
	$(MAKE) BUILD=build-guardfault EXTRA_CFLAGS=-DNOVA_TEST_GUARD_FAULT iso

# Build a separate ISO that writes into the heap's reserved upper boundary guard.
heapguardfault-test-iso:
	$(MAKE) BUILD=build-heapguardfault EXTRA_CFLAGS=-DNOVA_TEST_HEAP_GUARD_FAULT iso

# Build a separate ISO that writes into the heap's reserved lower boundary guard.
heapguardlowfault-test-iso:
	$(MAKE) BUILD=build-heapguardlowfault EXTRA_CFLAGS=-DNOVA_TEST_HEAP_GUARD_LOW_FAULT iso

# Build separate ISOs that fault against each boundary of a dynamic kernel stack.
kstackguardlowfault-test-iso:
	$(MAKE) BUILD=build-kstackguardlowfault EXTRA_CFLAGS=-DNOVA_TEST_KSTACK_GUARD_LOW_FAULT iso

kstackguardhighfault-test-iso:
	$(MAKE) BUILD=build-kstackguardhighfault EXTRA_CFLAGS=-DNOVA_TEST_KSTACK_GUARD_HIGH_FAULT iso

# Build separate ISOs that fault on the active guarded kernel execution stack.
runtimeguardlowfault-test-iso:
	$(MAKE) BUILD=build-runtimeguardlowfault EXTRA_CFLAGS=-DNOVA_TEST_RUNTIME_STACK_GUARD_LOW_FAULT iso

runtimeguardhighfault-test-iso:
	$(MAKE) BUILD=build-runtimeguardhighfault EXTRA_CFLAGS=-DNOVA_TEST_RUNTIME_STACK_GUARD_HIGH_FAULT iso

# Build separate ISOs that fault against each guard around the dedicated TSS.RSP0 stack.
rsp0guardlowfault-test-iso:
	$(MAKE) BUILD=build-rsp0guardlowfault EXTRA_CFLAGS=-DNOVA_TEST_RSP0_GUARD_LOW_FAULT iso

rsp0guardhighfault-test-iso:
	$(MAKE) BUILD=build-rsp0guardhighfault EXTRA_CFLAGS=-DNOVA_TEST_RSP0_GUARD_HIGH_FAULT iso
