#include <CoreFoundation/CoreFoundation.h>
#include <cassert>
#include <cstdio>
#define DIAG_LOG(...) do { if(false) printf(__VA_ARGS__); } while(0)
#include "observe.h"
static auto A= kCFAllocatorDefault;
static CFPropertyListRef parse(const uint8_t*b,size_t n,int *err){
 auto d=CFDataCreate(A,b,n);auto v=CFPropertyListCreateWithData(A,d,kCFPropertyListMutableContainersAndLeaves,nullptr,nullptr);CFRelease(d);*err=v?0:1;return v;
}
static uint8_t* serialize(const void*v,size_t*n,int*err){
 auto d=CFPropertyListCreateData(A,v,kCFPropertyListBinaryFormat_v1_0,0,nullptr);assert(d);*n=CFDataGetLength(d);auto out=(uint8_t*)malloc(*n);memcpy(out,CFDataGetBytePtr(d),*n);CFRelease(d);*err=0;return out;
}
int main(){
 using namespace observe;
 type_id=(uintptr_t)CFGetTypeID;dictionary_id=(uintptr_t)CFDictionaryGetTypeID;
 array_type=(uintptr_t)CFArrayGetTypeID;array_count=(uintptr_t)CFArrayGetCount;array_item=(uintptr_t)CFArrayGetValueAtIndex;
 cf_equal=(uintptr_t)CFEqual;append_item=(uintptr_t)CFArrayAppendValue;g_cf_str_create=(uintptr_t)CFStringCreateWithCString;g_cf_dict_get=(uintptr_t)CFDictionaryGetValue;g_cf_release=(uintptr_t)CFRelease;g_cf_plist_parse=(uintptr_t)parse;originals[SNAPSHOT]=(uintptr_t)serialize;
 int err;auto d=parse(audi_vc::display,sizeof audi_vc::display,&err);auto p=parse(audi_vc::panel,sizeof audi_vc::panel,&err);
 const void* v[]={d,p,CFSTR("vocoderInfo")};
 auto root=CFDictionaryCreateMutable(A,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
 CFStringRef keys[]={CFSTR("displays"),CFSTR("displayPanels"),CFSTR("extendedFeatures")};
 for(int i=0;i<3;++i){auto arr=CFArrayCreate(A,&v[i],1,&kCFTypeArrayCallBacks);CFDictionarySetValue(root,keys[i],arr);CFRelease(arr);}
 for(int mode=0;mode<3;++mode){vc_mode=mode!=0;if(mode==2)CFDictionaryRemoveValue(root,keys[1]);size_t n;auto bytes=snapshot(root,&n,&err);auto copy=(CFDictionaryRef)parse(bytes,n,&err);auto f=(CFArrayRef)CFDictionaryGetValue(copy,keys[2]);assert(CFArrayGetCount(f)==(mode==1?3:1));assert(CFEqual(CFArrayGetValueAtIndex(f,0),v[2]));if(mode==1){assert(CFEqual(CFArrayGetValueAtIndex(f,1),CFSTR("altScreen")));assert(CFEqual(CFArrayGetValueAtIndex(f,2),CFSTR("viewAreas")));}free(bytes);CFRelease(copy);}
 puts("PASS: decoded output in stock, VC and missing-panel modes");
}
