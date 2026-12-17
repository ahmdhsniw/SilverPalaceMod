#include <android/log.h>
#include <dlfcn.h>
#include <link.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LOG_TAG "SPMod"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

typedef int (*HookFunType)(void* func, void* replace, void** backup);
typedef int (*UnhookFunType)(void* func);
typedef void (*NativeOnModuleLoaded)(const char* name, void* handle);

typedef struct {
    uint32_t version;
    HookFunType hook_func;
    UnhookFunType unhook_func;
} NativeAPIEntries;

typedef NativeOnModuleLoaded (*NativeInit)(const NativeAPIEntries* entries);

struct Config {
    float dmgMult = 5.0f;
    float defMult = 0.2f;
    uintptr_t takeDamageRva = 0;
    uintptr_t playerPtrRva = 0;
};

static HookFunType g_hook = nullptr;
static Config g_cfg;
static uintptr_t g_base = 0;
static bool g_hooked = false;
static void* g_backup = nullptr;
static float (*orig_TakeDamage)(void*, float, void*, void*, void*) = nullptr;

static void load_config() {
    const char* paths[] = {
        "/sdcard/Android/data/com.silverpalace.game/files/sp_mod.cfg",
        "/sdcard/sp_mod.cfg"
    };
    for (const char* p : paths) {
        FILE* f = fopen(p, "r");
        if (!f) continue;
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            char* eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            char* k = line;
            char* v = eq + 1;
            while (*k == ' ' || *k == '\t') k++;
            while (*v == ' ' || *v == '\t') v++;
            char* nl = strpbrk(v, "\r\n");
            if (nl) *nl = 0;
            if (!strcmp(k, "dmg_mult")) g_cfg.dmgMult = strtof(v, nullptr);
            else if (!strcmp(k, "def_mult")) g_cfg.defMult = strtof(v, nullptr);
            else if (!strcmp(k, "takedamage_rva")) g_cfg.takeDamageRva = strtoull(v, nullptr, 0);
            else if (!strcmp(k, "player_ptr_rva")) g_cfg.playerPtrRva = strtoull(v, nullptr, 0);
        }
        fclose(f);
        break;
    }
}

static int find_base(struct dl_phdr_info* info, size_t, void* data) {
    if (info->dlpi_name && strstr(info->dlpi_name, "libUnreal.so")) {
        *(uintptr_t*)data = (uintptr_t)info->dlpi_addr;
        return 1;
    }
    return 0;
}

static float hook_TakeDamage(void* self, float amount, void* ev, void* inst, void* causer) {
    static thread_local bool in = false;
    if (in) return orig_TakeDamage(self, amount, ev, inst, causer);
    in = true;
    float amt = amount;
    if (g_cfg.playerPtrRva) {
        void* pawn = *(void**)(g_base + g_cfg.playerPtrRva);
        if (pawn && self == pawn) amt *= g_cfg.defMult;
        else if (pawn && (causer == pawn || inst == pawn)) amt *= g_cfg.dmgMult;
    } else {
        amt *= g_cfg.dmgMult;
    }
    float ret = orig_TakeDamage(self, amt, ev, inst, causer);
    in = false;
    return ret;
}

static void on_lib_loaded(const char* name, void* handle) {
    if (g_hooked || !name || !strstr(name, "libUnreal.so")) return;
    uintptr_t base = 0;
    dl_iterate_phdr(find_base, &base);
    if (!base) { LOGE("libUnreal.so base not found"); return; }
    void* target = nullptr;
    const char* syms[] = {
        "_ZN7AActor10TakeDamageEfRK11FDamageEventP11AControllerPS_",
        "_ZN7AActor10TakeDamageEfRK11FDamageEventP11AControllerP6AActor",
        "TakeDamage"
    };
    for (const char* s : syms) {
        target = dlsym(handle, s);
        if (target) { LOGI("resolved %s at %p", s, target); break; }
    }
    if (!target && g_cfg.takeDamageRva) {
        target = (void*)(base + g_cfg.takeDamageRva);
        LOGI("using rva target %p", target);
    }
    if (!target) { LOGE("no TakeDamage target; fill takedamage_rva in cfg"); return; }
    g_base = base;
    if (g_hook(target, (void*)hook_TakeDamage, &g_backup) == 0) {
        orig_TakeDamage = (decltype(orig_TakeDamage))g_backup;
        g_hooked = true;
        LOGI("hooked TakeDamage at %p", target);
    } else {
        LOGE("hook failed at %p", target);
    }
}

extern "C" __attribute__((visibility("default"))) __attribute__((used))
NativeOnModuleLoaded native_init(const NativeAPIEntries* entries) {
    g_hook = entries->hook_func;
    load_config();
    void* h = dlopen("libUnreal.so", RTLD_NOLOAD | RTLD_NOW);
    if (h) { on_lib_loaded("libUnreal.so", h); dlclose(h); }
    return on_lib_loaded;
}
