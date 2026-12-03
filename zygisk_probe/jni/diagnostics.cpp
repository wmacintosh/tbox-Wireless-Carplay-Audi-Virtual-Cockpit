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
    if (!base_name || (strcmp(base_name+1, "libSdCarplay.so") && strcmp(base_name+1, "libAirPlay.so"))) return 0;
    uintptr_t base = info->dlpi_addr;
    const ElfW(Dyn) *dynamic = nullptr;
    for (unsigned i=0; i<info->dlpi_phnum; ++i)
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) dynamic = reinterpret_cast<const ElfW(Dyn) *>(base + info->dlpi_phdr[i].p_vaddr);
    if (!dynamic) return 0;
    uintptr_t sym=0, str=0, rel=0;
    size_t rel_size=0;
    unsigned rel_type=0;
    for (auto d=dynamic; d->d_tag != DT_NULL; ++d) {
        // Bionic keeps the ELF dynamic pointers as image-relative virtual addresses.
        switch (d->d_tag) {
        case DT_SYMTAB: sym=base+d->d_un.d_ptr; break;
        case DT_STRTAB: str=base+d->d_un.d_ptr; break;
        case DT_JMPREL: rel=base+d->d_un.d_ptr; break;
        case DT_PLTRELSZ: rel_size=d->d_un.d_val; break;
        case DT_PLTREL: rel_type=d->d_un.d_val; break;
        default: break;
        }
    }
    if (!sym || !str || !rel || rel_type != DT_REL) return 0;
    auto symbols=reinterpret_cast<const ElfW(Sym) *>(sym);
    auto strings=reinterpret_cast<const char *>(str);
    auto entries=reinterpret_cast<const ElfW(Rel) *>(rel);
    for (size_t i=0; i<rel_size/sizeof(*entries); ++i) {
        if (ELF32_R_TYPE(entries[i].r_info) != R_ARM_JUMP_SLOT) continue;
        const char *name=strings+symbols[ELF32_R_SYM(entries[i].r_info)].st_name;
        for (unsigned n=0; n<observe::COUNT; ++n) {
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
    DIAG_LOG("observer worker started; no stream injection or crypto changes");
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
