#ifndef TBOX_CF_H
#define TBOX_CF_H

#include <stdint.h>
#include <stddef.h>

#ifndef TBOX_HOST_TEST
#include <dlfcn.h>
#endif

typedef const void *CFTypeRef;
typedef const void *CFAllocatorRef;
typedef const void *CFDictionaryRef;
typedef void       *CFMutableDictionaryRef;
typedef const void *CFArrayRef;
typedef void       *CFMutableArrayRef;
typedef const void *CFStringRef;
typedef const void *CFDataRef;
typedef unsigned long CFTypeID;
typedef long CFIndex;
typedef uint32_t CFStringEncoding;

#define kCFStringEncodingUTF8 0x08000100u

typedef struct {
    uint8_t opaque[128];
} tbox_aes_ctr_ctx_t;

typedef struct {
    uint8_t opaque[256];
} tbox_sha512_ctx_t;

typedef struct {
    CFTypeID (*CFGetTypeID)(CFTypeRef cf);
    CFTypeID (*CFDictionaryGetTypeID)(void);
    CFTypeID (*CFArrayGetTypeID)(void);
    CFMutableDictionaryRef (*CFDictionaryCreateMutable)(CFAllocatorRef allocator, CFIndex capacity, const void *keyCallBacks, const void *valueCallBacks);
    const void *kCFLDictionaryKeyCallBacksCFLTypes;
    const void *kCFLDictionaryValueCallBacksCFLTypes;
    const void *(*CFDictionaryGetValue)(CFDictionaryRef theDict, const void *key);
    const void *(*CFDictionaryGetTypedValue)(CFDictionaryRef theDict, const void *key, CFTypeID type, int *outErr);
    int64_t (*CFDictionaryGetInt64)(CFDictionaryRef theDict, const void *key, int *outErr);
    const char *(*CFDictionaryGetCString)(CFDictionaryRef theDict, const void *key, char *buf, size_t maxLen, int *outErr);
    int (*CFDictionarySetInt64)(CFMutableDictionaryRef theDict, const void *key, int64_t value);
    int (*CFDictionarySetCString)(CFMutableDictionaryRef theDict, const void *key, const char *str, size_t len);
    void (*CFDictionarySetValue)(CFMutableDictionaryRef theDict, const void *key, const void *value);
    CFMutableArrayRef (*CFArrayCreateMutable)(CFAllocatorRef allocator, CFIndex capacity, const void *callBacks);
    CFIndex (*CFArrayGetCount)(CFArrayRef theArray);
    const void *(*CFArrayGetValueAtIndex)(CFArrayRef theArray, CFIndex idx);
    const void *(*CFArrayGetTypedValueAtIndex)(CFArrayRef theArray, CFIndex idx, CFTypeID type, int *outErr);
    void (*CFArrayAppendValue)(CFMutableArrayRef theArray, const void *value);
    CFStringRef (*CFStringCreateWithCString)(CFAllocatorRef alloc, const char *cStr, CFStringEncoding encoding);
    const char *(*CFStringGetCStringPtr)(CFStringRef theString, CFStringEncoding encoding);
    void (*CFRelease)(CFTypeRef cf);
    int (*SHA512_Init_compat)(tbox_sha512_ctx_t *ctx);
    int (*SHA512_Update_compat)(tbox_sha512_ctx_t *ctx, const void *data, size_t len);
    int (*SHA512_Final_compat)(uint8_t *md, tbox_sha512_ctx_t *ctx);
    int (*AES_CTR_Init)(tbox_aes_ctr_ctx_t *ctx, const uint8_t *key, const uint8_t *iv);
    int (*AES_CTR_Update)(tbox_aes_ctr_ctx_t *ctx, const uint8_t *in, size_t len, uint8_t *out);
    void (*AES_CTR_Final)(tbox_aes_ctr_ctx_t *ctx);
    int (*AirPlayAltScreenDictCreate)(CFMutableDictionaryRef *outDict, CFStringRef uuid,
                                      uint32_t max_fps, uint32_t w_px, uint32_t h_px,
                                      uint32_t w_mm, uint32_t h_mm, CFStringRef initial_url);
    int (*AirPlayInfoArrayAddScreen)(CFMutableArrayRef *ioArray, CFDictionaryRef screenDict);
    int (*AirPlayInfoArrayAddVideoStream)(CFMutableArrayRef *ioArray, CFStringRef uuid,
                                          uint32_t origin_x, uint32_t origin_y, uint32_t z_index);
} tbox_cf_api_t;

#ifndef TBOX_HOST_TEST
static inline void tbox_cf_resolve(tbox_cf_api_t *api) {
    if (api->CFGetTypeID != NULL) {
        return;
    }
    api->CFGetTypeID = dlsym(RTLD_DEFAULT, "CFGetTypeID");
    api->CFDictionaryGetTypeID = dlsym(RTLD_DEFAULT, "CFDictionaryGetTypeID");
    api->CFArrayGetTypeID = dlsym(RTLD_DEFAULT, "CFArrayGetTypeID");
    api->CFDictionaryCreateMutable = dlsym(RTLD_DEFAULT, "CFDictionaryCreateMutable");
    api->kCFLDictionaryKeyCallBacksCFLTypes = dlsym(RTLD_DEFAULT, "kCFLDictionaryKeyCallBacksCFLTypes");
    api->kCFLDictionaryValueCallBacksCFLTypes = dlsym(RTLD_DEFAULT, "kCFLDictionaryValueCallBacksCFLTypes");
    api->CFDictionaryGetValue = dlsym(RTLD_DEFAULT, "CFDictionaryGetValue");
    api->CFDictionaryGetTypedValue = dlsym(RTLD_DEFAULT, "CFDictionaryGetTypedValue");
    api->CFDictionaryGetInt64 = dlsym(RTLD_DEFAULT, "CFDictionaryGetInt64");
    api->CFDictionaryGetCString = dlsym(RTLD_DEFAULT, "CFDictionaryGetCString");
    api->CFDictionarySetInt64 = dlsym(RTLD_DEFAULT, "CFDictionarySetInt64");
    api->CFDictionarySetCString = dlsym(RTLD_DEFAULT, "CFDictionarySetCString");
    api->CFDictionarySetValue = dlsym(RTLD_DEFAULT, "CFDictionarySetValue");
    api->CFArrayCreateMutable = dlsym(RTLD_DEFAULT, "CFArrayCreateMutable");
    api->CFArrayGetCount = dlsym(RTLD_DEFAULT, "CFArrayGetCount");
    api->CFArrayGetValueAtIndex = dlsym(RTLD_DEFAULT, "CFArrayGetValueAtIndex");
    api->CFArrayGetTypedValueAtIndex = dlsym(RTLD_DEFAULT, "CFArrayGetTypedValueAtIndex");
    api->CFArrayAppendValue = dlsym(RTLD_DEFAULT, "CFArrayAppendValue");
    api->CFStringCreateWithCString = dlsym(RTLD_DEFAULT, "CFStringCreateWithCString");
    api->CFStringGetCStringPtr = dlsym(RTLD_DEFAULT, "CFStringGetCStringPtr");
    api->CFRelease = dlsym(RTLD_DEFAULT, "CFRelease");
    api->SHA512_Init_compat = dlsym(RTLD_DEFAULT, "SHA512_Init_compat");
    api->SHA512_Update_compat = dlsym(RTLD_NEXT, "SHA512_Update_compat");
    api->SHA512_Final_compat = dlsym(RTLD_DEFAULT, "SHA512_Final_compat");
    api->AES_CTR_Init = dlsym(RTLD_DEFAULT, "AES_CTR_Init");
    api->AES_CTR_Update = dlsym(RTLD_DEFAULT, "AES_CTR_Update");
    api->AES_CTR_Final = dlsym(RTLD_DEFAULT, "AES_CTR_Final");
    api->AirPlayAltScreenDictCreate = dlsym(RTLD_DEFAULT, "AirPlayAltScreenDictCreate");
    api->AirPlayInfoArrayAddScreen = dlsym(RTLD_DEFAULT, "AirPlayInfoArrayAddScreen");
    api->AirPlayInfoArrayAddVideoStream = dlsym(RTLD_DEFAULT, "AirPlayInfoArrayAddVideoStream");
}
#endif

#endif /* TBOX_CF_H */

