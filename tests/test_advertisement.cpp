#include <assert.h>
#include <stdio.h>
#define DIAG_LOG(...) do { if (false) printf(__VA_ARGS__); } while (0)
#include "../zygisk_probe/jni/observe.h"
static int display, panel, extra, token, count, parsed, result;
static bool fail;
static const void *str(const void *,const char *s,uint32_t) { return s; }
static void release(const void *) {}
static const void *get(const void *d,const void *k) {
 if(d==&display && !strcmp((const char*)k,"maxFPS")) return d;
 if(d==&panel && !strcmp((const char*)k,"initialVideoStreams")) return d;
 return nullptr;
}
static const void *parse(const uint8_t *b,size_t n,int *err) {
 ++parsed; assert(n>8 && !memcmp(b,"bplist00",8)); *err=fail?-1:0;
 return fail?nullptr:&extra;
}
static int append(void **a,const void *d) {
 assert(*a==&token && (d==&display || d==&panel || d==&extra)); ++count; return result;
}
int main() {
 observe::g_cf_str_create=(uintptr_t)str; observe::g_cf_release=(uintptr_t)release;
 observe::g_cf_dict_get=(uintptr_t)get; observe::g_cf_plist_parse=(uintptr_t)parse;
 observe::originals[observe::SCREEN]=(uintptr_t)append; observe::g_has_display=1;
 strcpy(observe::g_display.uuid,audi_vc::UUID);
 observe::g_display.width_px=1440; observe::g_display.height_px=542; observe::g_display.max_fps=30;
 void *a=&token;
 assert(observe::screen(&a,&display)==0 && count==2);
 assert(observe::screen(&a,&panel)==0 && count==4);
 result=17; assert(observe::screen(&a,&display)==17 && count==5 && parsed==2);
 result=0; fail=true; assert(observe::screen(&a,&display)==0 && count==6 && parsed==3);
 fail=false; observe::g_display.width_px=1280;
 assert(observe::screen(&a,&display)==0 && count==7 && parsed==3);
}
