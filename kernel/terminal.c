#include <stdint.h>
#include <stddef.h>
#include "nova.h"
#include "sha256.h"
static inline void outb(uint16_t port,uint8_t value){__asm__ volatile("outb %0,%1"::"a"(value),"Nd"(port));}
static inline uint8_t inb(uint16_t port){uint8_t v;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(port));return v;}
void serial_init(void){outb(0x3f9,0);outb(0x3fb,0x80);outb(0x3f8,1);outb(0x3f9,0);outb(0x3fb,3);outb(0x3fa,0xc7);outb(0x3fc,0x0b);}
void serial_putc(char c){for(uint32_t n=0;n<1000000u;n++){if(inb(0x3fd)&0x20u){outb(0x3f8,(uint8_t)c);return;}}}
int serial_getc(void){for(;;){if(inb(0x3fd)&1u)return (int)inb(0x3f8);}}
void serial_write(const char *s){if(!s)return;while(*s){if(*s=='\n')serial_putc('\r');serial_putc(*s++);}}
void serial_write_u64(uint64_t n){char buf[21];unsigned i=0;if(n==0){serial_putc('0');return;}while(n&&i<sizeof(buf)){buf[i++]=(char)('0'+n%10);n/=10;}while(i)serial_putc(buf[--i]);}
void kernel_panic(const char *reason){serial_write("\nNOVA PANIC: ");serial_write(reason);serial_write("\n");for(;;)__asm__ volatile("cli; hlt");}
static void print_hex(const uint8_t *p,size_t n){static const char h[]="0123456789abcdef";for(size_t i=0;i<n;i++){serial_putc(h[p[i]>>4]);serial_putc(h[p[i]&15]);}}
static int equals(const char *a,const char *b){while(*a&&*b&&*a==*b){a++;b++;}return *a==*b;}
static const struct limine_memmap_response *active_memmap;
static void show_cpu(const struct nova_cpu_info *cpu){serial_write("Vendor: ");serial_write(cpu->vendor);serial_write("\nCPUID basic leaf: ");serial_write_u64(cpu->max_basic_leaf);serial_write("\nSSE2: ");serial_write(cpu->sse2?"yes":"no");serial_write(" | NX: ");serial_write(cpu->nx?"yes":"no");serial_write(" | SMEP: ");serial_write(cpu->smep?"yes":"no");serial_write(" | SMAP: ");serial_write(cpu->smap?"yes":"no");serial_write("\n");}
static void show_memmap(void){if(!active_memmap||!active_memmap->entries){serial_write("Memory map unavailable.\n");return;}serial_write("Memory regions: ");serial_write_u64(active_memmap->entry_count);serial_write("\nUsable memory: ");serial_write_u64(memmap_usable_mib(active_memmap));serial_write(" MiB\n");}
static int run_selftest(void){uint8_t digest[32];static const uint8_t expected[32]={0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};nova_sha256("abc",3,digest);for(unsigned i=0;i<32;i++)if(digest[i]!=expected[i])return 0;return 1;}
static void help(void){serial_write("\nNOVA TERMINAL COMMANDS\n  help       Show this help\n  about      System build information\n  cpu        CPU and hardware security capabilities\n  mem        Boot memory map summary\n  security   Defensive security status\n  selftest   Run kernel crypto self-test\n  sha256 TXT Hash text using SHA-256\n  clear      Clear serial terminal\n  halt       Halt the virtual machine\n\n");}
static void security_status(const struct nova_cpu_info *cpu){serial_write("\nDEFENSIVE SECURITY STATUS\n  CPU baseline: x86-64 (64-bit)\n  NX support: ");serial_write(cpu->nx?"available":"not reported");serial_write("\n  SMEP: ");serial_write(cpu->smep?"available":"not reported");serial_write("\n  SMAP: ");serial_write(cpu->smap?"available":"not reported");serial_write("\n  Exception IDT: installed for vectors 0-31\n  Crypto: SHA-256 self-test ");serial_write(run_selftest()?"PASS":"FAIL");serial_write("\n  Network firewall: not yet implemented\n  Remote scanning: intentionally unavailable in this build\n  Advice: keep this OS in a VM; do not store secrets on an experimental kernel.\n\n");}
static void execute(char *line,const struct nova_cpu_info *cpu){while(*line==' ')line++;if(*line==0)return;
    char *arg=line;while(*arg&&*arg!=' ')arg++;if(*arg){*arg++=0;while(*arg==' ')arg++;}
    if(equals(line,"help"))help();
    else if(equals(line,"about")){serial_write("NOVA OS development kernel | Limine boot protocol | x86-64 baseline\nThis is an experimental kernel, not yet a general-purpose desktop OS.\n");}
    else if(equals(line,"cpu"))show_cpu(cpu);
    else if(equals(line,"mem"))show_memmap();
    else if(equals(line,"security"))security_status(cpu);
    else if(equals(line,"selftest")){serial_write(run_selftest()?"SHA-256 self-test: PASS\n":"SHA-256 self-test: FAIL\n");}
    else if(equals(line,"sha256")){uint8_t digest[32];if(!*arg){serial_write("Usage: sha256 TEXT\n");return;}size_t n=0;while(arg[n])n++;nova_sha256(arg,n,digest);serial_write("SHA-256: ");print_hex(digest,32);serial_write("\n");}
    else if(equals(line,"clear")){serial_write("\033[2J\033[H");}
    else if(equals(line,"halt")){serial_write("System halted. Power off the VM to continue.\n");for(;;)__asm__ volatile("cli; hlt");}
    else {serial_write("Unknown command. Type 'help'.\n");}
}
void terminal_run(const struct nova_cpu_info *cpu,const struct limine_memmap_response *memmap,uint64_t usable_memory_mib){(void)usable_memory_mib;active_memmap=memmap;serial_write("\nNOVA OS interactive serial terminal\nType 'help' for commands.\n");char line[160];for(;;){serial_write("nova> ");size_t n=0;for(;;){int ch=serial_getc();if(ch=='\r'||ch=='\n'){serial_write("\n");break;}if(ch==8||ch==127){if(n){n--;serial_write("\b \b");}continue;}if(ch>=32&&ch<=126&&n<sizeof(line)-1){line[n++]=(char)ch;serial_putc((char)ch);}}line[n]=0;execute(line,cpu);}}
