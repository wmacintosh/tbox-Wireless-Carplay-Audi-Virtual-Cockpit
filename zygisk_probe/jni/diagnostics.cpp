#include <android/log.h>
#include <pthread.h>
#include <unistd.h>
#include <link.h>
#include <elf.h>
#include <sys/mman.h>
#include <stdio.h>
#include <string.h>
#define DIAG_LOG(...) __android_log_print(ANDROID_LOG_INFO, "TBOX_DIAG", __VA_ARGS__)

#if defined(__arm__)
#include "observe.h"
static unsigned patched = 0;
static int protection(uintptr_t address) {
    FILE *fp = fopen("/proc/self/maps", "r");
    if (!fp) return -1;
    char line[512], perms[5];
    unsigned long lo, hi;
    int result = -1;
    while (fgets(line, sizeof(line), fp)) {
        if (sscanf(line, "%lx-%lx %4s", &lo, &hi, perms) == 3 && address >= lo && address < hi) {
            result = (perms[0]=='r' ? PROT_READ : 0) | (perms[1]=='w' ? PROT_WRITE : 0) | (perms[2]=='x' ? PROT_EXEC : 0);
            break;
        }
    }
    fclose(fp);
    return result;
}
static int inspect(dl_phdr_info *info, size_t, void *) {
    const char *path = info->dlpi_name;
    if (!path || !strstr(path, "/SpeedPlay_chelianyi/")) return 0;
    const char *base_name = strrchr(path, '/');
    if (!base_name) return 0;
    const char *so_name = base_name + 1;
    bool is_core = (strcmp(so_name, "libCoreUtils.so") == 0);
    bool is_airplay = (strcmp(so_name, "libAirPlay.so") == 0);
    bool is_sdcarplay = (strcmp(so_name, "libSdCarplay.so") == 0);
    if (!is_core && !is_airplay && !is_sdcarplay) return 0;
    uintptr_t base = info->dlpi_addr;
    const ElfW(Dyn) *dynamic = nullptr;
    for (unsigned i=0; i<info->dlpi_phnum; ++i)
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) dynamic = reinterpret_cast<const ElfW(Dyn) *>(base + info->dlpi_phdr[i].p_vaddr);
    if (!dynamic) return 0;
    uintptr_t sym=0, str=0, rel=0, hash=0;
    size_t rel_size=0;
    unsigned rel_type=0;
    for (auto d=dynamic; d->d_tag != DT_NULL; ++d) {
        // Bionic keeps the ELF dynamic pointers as image-relative virtual addresses.
        switch (d->d_tag) {
        case DT_SYMTAB: sym=base+d->d_un.d_ptr; break;
        case DT_STRTAB: str=base+d->d_un.d_ptr; break;
        case DT_HASH: hash=base+d->d_un.d_ptr; break;
        case DT_JMPREL: rel=base+d->d_un.d_ptr; break;
        case DT_PLTRELSZ: rel_size=d->d_un.d_val; break;
        case DT_PLTREL: rel_type=d->d_un.d_val; break;
        default: break;
        }
    }
    if (!sym || !str) return 0;
    auto symbols=reinterpret_cast<const ElfW(Sym) *>(sym);
    auto strings=reinterpret_cast<const char *>(str);

    /* Resolve private-namespace exports directly from DT_SYMTAB (bypasses Android 13 clns dlsym isolation). */
    if (hash && (is_core || is_airplay || is_sdcarplay)) {
        uint32_t nchain = reinterpret_cast<const uint32_t *>(hash)[1];
        for (uint32_t i = 0; i < nchain; ++i) {
            if (symbols[i].st_shndx == SHN_UNDEF || symbols[i].st_value == 0) continue;
            const char *sname = strings + symbols[i].st_name;
            uintptr_t addr = base + symbols[i].st_value;
            if (is_core && !strcmp(sname,"CFArrayGetTypeID")) __atomic_store_n(&observe::array_type,addr,__ATOMIC_RELEASE);
            if (is_core && !strcmp(sname,"CFArrayGetCount")) __atomic_store_n(&observe::array_count,addr,__ATOMIC_RELEASE);
            if (is_core && !strcmp(sname,"CFArrayGetValueAtIndex")) __atomic_store_n(&observe::array_item,addr,__ATOMIC_RELEASE);
            if (is_core && !strcmp(sname,"CFEqual")) __atomic_store_n(&observe::cf_equal,addr,__ATOMIC_RELEASE);
            if (is_core && !strcmp(sname,"CFArrayAppendValue")) __atomic_store_n(&observe::append_item,addr,__ATOMIC_RELEASE);
            if (is_core && !strcmp(sname,"CFGetTypeID")) __atomic_store_n(&observe::type_id,addr,__ATOMIC_RELEASE);
            if (is_core && !strcmp(sname,"CFDictionaryGetTypeID")) __atomic_store_n(&observe::dictionary_id,addr,__ATOMIC_RELEASE);
            if (is_core && !__atomic_load_n(&observe::g_cf_str_create, __ATOMIC_ACQUIRE) &&
                strcmp(sname, "CFStringCreateWithCString") == 0) {
                __atomic_store_n(&observe::g_cf_str_create, addr, __ATOMIC_RELEASE);
                DIAG_LOG("resolved CFStringCreateWithCString=%p in %s", reinterpret_cast<void *>(addr), so_name);
            } else if (is_core && !__atomic_load_n(&observe::g_cf_release, __ATOMIC_ACQUIRE) &&
                       strcmp(sname, "CFRelease") == 0) {
                __atomic_store_n(&observe::g_cf_release, addr, __ATOMIC_RELEASE);
                DIAG_LOG("resolved CFRelease=%p in %s", reinterpret_cast<void *>(addr), so_name);
            } else if (is_core && !__atomic_load_n(&observe::g_cf_dict_get, __ATOMIC_ACQUIRE) &&
                       strcmp(sname, "CFDictionaryGetValue") == 0) {
                __atomic_store_n(&observe::g_cf_dict_get, addr, __ATOMIC_RELEASE);
                DIAG_LOG("resolved CFDictionaryGetValue=%p in %s", reinterpret_cast<void *>(addr), so_name);
            } else if (is_core && !__atomic_load_n(&observe::g_cf_plist_parse, __ATOMIC_ACQUIRE) &&
                       strcmp(sname, "CFBinaryPlistV0CreateWithData") == 0) {
                __atomic_store_n(&observe::g_cf_plist_parse, addr, __ATOMIC_RELEASE);
                DIAG_LOG("resolved VC metadata plist parser in %s", so_name);
            } else if (is_airplay && !__atomic_load_n(&observe::g_alt_dict_create, __ATOMIC_ACQUIRE) &&
                       strcmp(sname, "AirPlayAltScreenDictCreate") == 0) {
                __atomic_store_n(&observe::g_alt_dict_create, addr, __ATOMIC_RELEASE);
                DIAG_LOG("resolved AirPlayAltScreenDictCreate=%p in %s", reinterpret_cast<void *>(addr), so_name);
            } else if (is_sdcarplay && !__atomic_load_n(&observe::g_supports_alt_screen, __ATOMIC_ACQUIRE) &&
                       strcmp(sname, "gSupportsAltScreen") == 0) {
                __atomic_store_n(&observe::g_supports_alt_screen, addr, __ATOMIC_RELEASE);
                /* Enable altScreen in extendedFeatures + altScreenSuggestUIURLs when reverse IPC is active. */
                pthread_mutex_lock(&observe::g_lock);
                int has_ipc = observe::vc_mode && (observe::g_has_display || observe::connect_ipc_locked() >= 0);
                pthread_mutex_unlock(&observe::g_lock);
                if (has_ipc) {
                    *reinterpret_cast<uint8_t *>(addr) = 1;
                    DIAG_LOG("enabled gSupportsAltScreen=1 at %p in %s", reinterpret_cast<void *>(addr), so_name);
                } else {
                    DIAG_LOG("resolved gSupportsAltScreen=%p in %s (kept 0; reverse IPC offline)",
                             reinterpret_cast<void *>(addr), so_name);
                }
            }
        }
    }

    if (is_core || !rel || rel_type != DT_REL) return 0;
    auto entries=reinterpret_cast<const ElfW(Rel) *>(rel);
    for (size_t i=0; i<rel_size/sizeof(*entries); ++i) {
        if (ELF32_R_TYPE(entries[i].r_info) != R_ARM_JUMP_SLOT) continue;
        const char *name=strings+symbols[ELF32_R_SYM(entries[i].r_info)].st_name;
        for (unsigned n=0; n<observe::COUNT; ++n) {
            if (!observe::vc_mode && n != observe::SNAPSHOT) continue;
            if (n == observe::SNAPSHOT && !is_airplay) continue;
            if (strcmp(name, observe::names[n])) continue;
            auto slot=reinterpret_cast<uintptr_t *>(base+entries[i].r_offset);
            uintptr_t current=__atomic_load_n(slot, __ATOMIC_ACQUIRE);
            if (!current || current==observe::replacements[n]) continue;
            uintptr_t saved=observe::original(n);
            if (saved && saved!=current) { DIAG_LOG("skip conflicting binding %s", name); continue; }
            long page_size=sysconf(_SC_PAGESIZE);
            if (page_size <= 0) continue;
            uintptr_t page=reinterpret_cast<uintptr_t>(slot) & ~(static_cast<uintptr_t>(page_size)-1);
            int prot=protection(reinterpret_cast<uintptr_t>(slot));
            if (prot < 0 || mprotect(reinterpret_cast<void *>(page), page_size, prot|PROT_WRITE)) continue;
            __atomic_store_n(&observe::originals[n], current, __ATOMIC_RELEASE);
            bool changed=__atomic_compare_exchange_n(slot, &current, observe::replacements[n], false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            int restored=mprotect(reinterpret_cast<void *>(page), page_size, prot);
            if (changed) { ++patched; DIAG_LOG("observing %s in %s protection_restored=%d", name, base_name+1, restored==0); }
        }
    }
    return 0;
}
static void *worker(void *) {
    observe::vc_mode = access("/data/user_de/0/com.suding.speedplay/files/tbox-v05-vc", F_OK) == 0;
    DIAG_LOG("VC_CAPTURE active mode=%s", observe::vc_mode?"vc":"stock");
    for (unsigned i=0; i<360; ++i) { dl_iterate_phdr(inspect, nullptr); usleep(250000); }
    DIAG_LOG("observer discovery finished patched_slots=%u", patched);
    return nullptr;
}
#endif
void tbox_start_diagnostics() {
#if defined(__arm__)
    pthread_t thread;
    int rc=pthread_create(&thread, nullptr, worker, nullptr);
    if (rc==0) pthread_detach(thread);
    else DIAG_LOG("worker creation failed rc=%d", rc);
#endif
}
