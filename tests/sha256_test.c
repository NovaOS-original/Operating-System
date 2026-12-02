#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sha256.h"
static int expect(const char *input,const char *hex){uint8_t out[32];static const char digits[]="0123456789abcdef";char actual[65];nova_sha256(input,strlen(input),out);for(unsigned i=0;i<32;i++){actual[i*2]=digits[out[i]>>4];actual[i*2+1]=digits[out[i]&15];}actual[64]=0;if(strcmp(actual,hex)!=0){fprintf(stderr,"SHA-256 mismatch for '%s': %s\n",input,actual);return 0;}return 1;}
int main(void){if(!expect("","e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"))return 1;if(!expect("abc","ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"))return 1;if(!expect("The quick brown fox jumps over the lazy dog","d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592"))return 1;puts("SHA-256 tests passed (3 vectors).");return 0;}
