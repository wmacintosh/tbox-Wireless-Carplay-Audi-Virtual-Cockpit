#include <assert.h>
#include <stdio.h>
#define DIAG_LOG(...) do {} while (0)
#include "../zygisk_probe/jni/observe.h"

static int stream, dict, uuid, context, calls, completed;
static unsigned char bytes[] = {0,0,0,1,0x65};
static void completion(void *p) { assert(p==&context); ++completed; }
static int mock_screen(void **a, const void *d) { assert(a && *a==&stream && d==&dict); ++calls; return 17; }
static int mock_video(void **a, const void *u, uint32_t t, uint32_t f, uint32_t flags) {
    assert(*a==&stream && u==&uuid && t==110 && f==60 && flags==0x1234); ++calls; return -42;
}
static int mock_start(void *s, uint32_t arg1, const void *name) { assert(s==&stream && arg1==0x87654321 && name==&uuid); ++calls; return 9; }
static void mock_stop(void *s) { assert(s==&stream); ++calls; }
static int mock_data(void *s,const uint8_t *b,size_t len,uint64_t ts,uint32_t flags,void(*done)(void *),void *ctx) {
    assert(s==&stream && b==bytes && len==sizeof(bytes) && ts==0x123456789abcdef0ULL);
    assert(flags==0xaabbccdd && done==completion && ctx==&context);
    ++calls; done(ctx); return -71;
}
int main() {
    observe::originals[observe::SCREEN]=reinterpret_cast<uintptr_t>(mock_screen);
    observe::originals[observe::VIDEO]=reinterpret_cast<uintptr_t>(mock_video);
    observe::originals[observe::START]=reinterpret_cast<uintptr_t>(mock_start);
    observe::originals[observe::DATA]=reinterpret_cast<uintptr_t>(mock_data);
    observe::originals[observe::STOP]=reinterpret_cast<uintptr_t>(mock_stop);
    void *array=&stream;
    assert(observe::screen(&array,&dict)==17);
    assert(observe::video(&array,&uuid,110,60,0x1234)==-42);
    assert(observe::start(&stream,0x87654321,&uuid)==9);
    assert(observe::data(&stream,bytes,sizeof(bytes),0x123456789abcdef0ULL,0xaabbccdd,completion,&context)==-71);
    observe::stop(&stream);
    assert(calls==5 && completed==1 && array==&stream && bytes[4]==0x65);
    for (unsigned i=0;i<observe::COUNT;++i) assert(observe::names[i] && observe::replacements[i]);
    puts("PASS: observer preserves arguments, return values, data and callback ownership");
}
