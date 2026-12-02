#include <stdint.h>
#include "nova.h"

struct rgb { uint8_t r,g,b; };
static uint32_t pack_color(const struct limine_framebuffer *fb, struct rgb c) {
    if (fb->red_mask_size > 8 || fb->green_mask_size > 8 || fb->blue_mask_size > 8 ||
        fb->red_mask_shift > 24 || fb->green_mask_shift > 24 || fb->blue_mask_shift > 24) return 0;
    uint32_t rmask = fb->red_mask_size ? ((1u << fb->red_mask_size) - 1u) : 0xffu;
    uint32_t gmask = fb->green_mask_size ? ((1u << fb->green_mask_size) - 1u) : 0xffu;
    uint32_t bmask = fb->blue_mask_size ? ((1u << fb->blue_mask_size) - 1u) : 0xffu;
    uint32_t r = ((uint32_t)c.r * rmask / 255u) << fb->red_mask_shift;
    uint32_t g = ((uint32_t)c.g * gmask / 255u) << fb->green_mask_shift;
    uint32_t b = ((uint32_t)c.b * bmask / 255u) << fb->blue_mask_shift;
    return r | g | b;
}
static void pixel(struct limine_framebuffer *fb, uint64_t x, uint64_t y, struct rgb c) {
    if (!fb || !fb->address || fb->bpp != 32 || x >= fb->width || y >= fb->height) return;
    if (fb->width > UINT64_MAX / 4u || fb->pitch < fb->width * 4u) return;
    volatile uint32_t *p=(volatile uint32_t *)((uintptr_t)fb->address+y*fb->pitch+x*4u);
    *p=pack_color(fb,c);
}
static void rect(struct limine_framebuffer *fb, uint64_t x,uint64_t y,uint64_t w,uint64_t h,struct rgb c) {
    if (x>=fb->width || y>=fb->height) return;
    if (w>fb->width-x) w=fb->width-x;
    if (h>fb->height-y) h=fb->height-y;
    for(uint64_t yy=y;yy<y+h;yy++) for(uint64_t xx=x;xx<x+w;xx++) pixel(fb,xx,yy,c);
}
static const uint8_t font[36][7]={
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
 {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},
 {14,4,4,4,4,4,14},{7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
 {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
 {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},
 {2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
 {14,17,17,14,17,17,14},{14,17,17,15,1,1,14}
};
static void text(struct limine_framebuffer *fb,uint64_t x,uint64_t y,const char *s,struct rgb c,uint32_t scale) {
    while(*s){char ch=*s++; if(ch=='\n'){y+=9u*scale;x=48;continue;} if(ch==' '){x+=4u*scale;continue;}
        unsigned idx=99; if(ch>='a'&&ch<='z')ch=(char)(ch-'a'+'A');
        if(ch>='A'&&ch<='Z')idx=(unsigned)(ch-'A'); else if(ch>='0'&&ch<='9')idx=26u+(unsigned)(ch-'0');
        if(idx<36){for(unsigned row=0;row<7;row++)for(unsigned col=0;col<5;col++)if(font[idx][row]&(1u<<(4u-col)))rect(fb,x+col*scale,y+row*scale,scale,scale,c);}
        x+=6u*scale;
    }
}
static void card(struct limine_framebuffer *fb,uint64_t x,uint64_t y,uint64_t w,const char *label,const char *value,struct rgb accent) {
    rect(fb,x,y,w,112,(struct rgb){22,32,49});
    rect(fb,x,y,4,112,accent);
    text(fb,x+18,y+18,label,(struct rgb){140,163,190},2);
    text(fb,x+18,y+56,value,(struct rgb){232,241,250},2);
}
void graphics_show_welcome(struct limine_framebuffer *fb,const struct nova_cpu_info *cpu,uint64_t mem_mib) {
    if(!fb||!fb->address||fb->bpp!=32||fb->width<640||fb->height<360||fb->memory_model!=1)return;
    rect(fb,0,0,fb->width,fb->height,(struct rgb){9,15,27});
    for(uint64_t y=0;y<fb->height/3;y++){uint8_t blue=(uint8_t)(22u-(y*10u/(fb->height/3u)));rect(fb,0,y,fb->width,1,(struct rgb){10,18,(uint8_t)(34u+blue)});}
    rect(fb,0,0,fb->width,6,(struct rgb){36,202,190});
    text(fb,48,34,"NOVA OS",(struct rgb){93,226,223},5);
    text(fb,52,92,"A SECURE OPEN COMPUTING PLATFORM",(struct rgb){198,214,232},2);
    rect(fb,48,132,fb->width-96,2,(struct rgb){40,62,86});
    uint64_t available=fb->width-120;
    uint64_t gap=18;
    uint64_t w=(available-gap*2)/3;
    card(fb,48,164,w,"PROCESSOR",cpu->vendor,(struct rgb){52,203,190});
    card(fb,48+w+gap,164,w,"MEMORY MAP","DETECTED",(struct rgb){99,159,240});
    char mem[24];
    const char *suffix = " MiB";
    uint64_t n = mem_mib;
    unsigned pos = 0;
    char digits[20];
    if (n == 0) digits[pos++] = '0';
    while (n && pos < sizeof(digits)) { digits[pos++] = (char)('0' + (n % 10u)); n /= 10u; }
    unsigned out = 0;
    while (pos && out < sizeof(mem)-1) mem[out++] = digits[--pos];
    for (unsigned i=0; suffix[i] && out < sizeof(mem)-1; ++i) mem[out++] = suffix[i];
    mem[out] = '\0';
    card(fb,48+2*(w+gap),164,w,"USABLE RAM",mem,(struct rgb){164,131,236});
    text(fb,52,300,"KERNEL ONLINE",(struct rgb){103,229,165},3);
    text(fb,52,334,"SERIAL TERMINAL READY - TYPE HELP TO EXPLORE",(struct rgb){169,188,210},2);
    text(fb,52,fb->height-34,"NOVA OS  |  EARLY DEVELOPMENT BUILD  |  X86-64",(struct rgb){100,121,146},1);
}
