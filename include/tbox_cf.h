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
    CFTypeID (*CFGetTypeID)(CFTypeRef cf);
    CFTypeID (*CFDictionaryGetTypeID)(void);
    CFTypeID (*CFArrayGetTypeID)(void);
    CFMutableDictionaryRef (*CFDictionaryCreateMutable)(CFAllocatorRef allocator, CFIndex capacity, const void *keyCallBacks, const void *valueCallBacks);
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
    int (*AES_CTR_Init)(tbox_aes_ctr_ctx_t *ctx, const uint8_t *key, const uint8_t *iv);
    int (*AES_CTR_Update)(tbox_aes_ctr_ctx_t *ctx, const uint8_t *in, size_t len, uint8_t *out);
    void (*AES_CTR_Final)(tbox_aes_ctr_ctx_t *ctx);
    int (*AirPlayAltScreenDictCreate)(CFMutableDictionaryRef *outDict, CFStringRef uuid,
                                      uint32_t w_px, uint32_t h_px, uint32_t w_mm,
                                      uint32_t h_mm, uint32_t max_fps, CFArrayRef urls);
    int (*AirPlayInfoArrayAddScreen)(CFMutableArrayRef *ioArray, CFDictionaryRef screenDict);
    int (*AirPlayInfoArrayAddVideoStream)(CFMutableArrayRef *ioArray, const char *uuid,
                                          uint32_t type, uint32_t max_fps, uint32_t flags);
    int (*simGetStreamSecurityKeys)(void *session, const char *key_salt, const char *iv_salt,
                                    uint8_t *out_key, size_t key_len, uint8_t *out_iv, size_t iv_len);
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
    api->AES_CTR_Init = dlsym(RTLD_DEFAULT, "AES_CTR_Init");
    api->AES_CTR_Update = dlsym(RTLD_DEFAULT, "AES_CTR_Update");
    api->AES_CTR_Final = dlsym(RTLD_DEFAULT, "AES_CTR_Final");
    api->AirPlayAltScreenDictCreate = dlsym(RTLD_DEFAULT, "AirPlayAltScreenDictCreate");
    api->AirPlayInfoArrayAddScreen = dlsym(RTLD_DEFAULT, "AirPlayInfoArrayAddScreen");
    api->AirPlayInfoArrayAddVideoStream = dlsym(RTLD_DEFAULT, "AirPlayInfoArrayAddVideoStream");
    /* Skip our interposer: RTLD_DEFAULT can resolve back to the hook. */
    api->simGetStreamSecurityKeys = dlsym(RTLD_NEXT, "simGetStreamSecurityKeys");
}
#endif

#endif /* TBOX_CF_H */

