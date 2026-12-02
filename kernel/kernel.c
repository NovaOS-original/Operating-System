#include <stddef.h>
#include <stdint.h>
#include "limine.h"
#include "nova.h"
#include "idt.h"
LIMINE_REQUESTS_START_MARKER
static volatile uint64_t limine_requests_start[] = {0xf6b8f4b39de7d1ae,0xfab91a6940fcb9cf};
LIMINE_BASE_REVISION(3);
static volatile uint64_t limine_requests_end[] LIMINE_REQUESTS_END_MARKER = {0xadc0e0531bb10d03,0x9572709f31764c62};
static volatile struct limine_framebuffer_request framebuffer_request LIMINE_REQUEST = {
 .id={LIMINE_FRAMEBUFFER_REQUEST_ID},.revision=0,.response=0
};
static volatile struct limine_memmap_request memmap_request LIMINE_REQUEST = {
 .id={LIMINE_MEMMAP_REQUEST_ID},.revision=0,.response=0
};
void kernel_main(void){
    serial_init();
    serial_write("\nNOVA OS: kernel entry reached\n");
    if(!LIMINE_BASE_REVISION_SUPPORTED) kernel_panic("Limine base revision unsupported");
    idt_install();
    struct nova_cpu_info cpu;
    cpu_detect(&cpu);
    serial_write("NOVA OS: exception IDT installed\nNOVA OS: CPU vendor: ");
    serial_write(cpu.vendor);
    serial_write("\n");
    const struct limine_memmap_response *memmap=memmap_request.response;
    uint64_t usable=memmap_usable_mib(memmap);
    if(memmap) serial_write("NOVA OS: boot memory map received\n");
    else serial_write("NOVA OS: memory map unavailable\n");
    struct limine_framebuffer_response *fb_response=framebuffer_request.response;
    if(fb_response&&fb_response->framebuffer_count&&fb_response->framebuffers&&fb_response->framebuffers[0]){
        graphics_show_welcome(fb_response->framebuffers[0],&cpu,usable);
        serial_write("NOVA OS: graphical welcome screen ready\n");
    }else serial_write("NOVA OS: framebuffer unavailable; serial-only mode\n");
    serial_write("NOVA OS: initialization complete; interactive terminal starting\n");
    terminal_run(&cpu,memmap,usable);
}
