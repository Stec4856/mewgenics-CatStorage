/* CatStorage 1.0.0 - Steam build 25143593. */
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "vendor/mewjector.h"

#define OWNER "CatStorage"
#define RVA_DIRECTOR      0x13DAC30u
#define RVA_HOUSE_UPDATE  0x1E5110u
#define RVA_CREATE_ENTITY 0x96B3E0u
#define RVA_CREATE_HOUSECAT 0x1F5F00u
#define RVA_PLACE_CAT     0x2E88D0u
#define RVA_REMOVE_CAT    0x2E89C0u
#define RVA_AUTOSAVE      0x3BDCF0u
#define RVA_COMPONENT_DESTROY 0x94EBA0u

/* HouseCat fields, verified for build 25143593. */
#define HC_ID       0x80   /* int64 sql key */
#define HC_EXISTS   0x88   /* uint8 active flag */
#define HC_CATART   0x70   /* CatParts* */
#define HC_LOCATION 0xE8   /* CatPlacementArea* , null = outdoors */
#define HC_DEPARTED 0xDC   /* uint8 departed flag */

static MewjectorAPI mj;
static UINT_PTR g_base;
static uint64_t (__fastcall *g_house_update)(uint64_t) = 0;
static void*  (__fastcall *g_create_entity)(void*) = 0;
static void*  (__fastcall *g_create_housecat)(void*, void*, int64_t*) = 0;
static void   (__fastcall *g_remove_cat)(void*, void*) = 0;
static void   (__fastcall *g_autosave)(void*) = 0;
static void   (__fastcall *g_destroy)(void*) = 0;
static char g_dir[MAX_PATH];

static void lg(const char *fmt, ...){
    char buf[1024];
    va_list ap; va_start(ap, fmt);
    int n = _vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if(n < 0) return;
    if(n > (int)sizeof buf - 3) n = (int)sizeof buf - 3;
    buf[n] = '\r'; buf[n+1] = '\n'; buf[n+2] = 0;
    char path[MAX_PATH];
    _snprintf(path, sizeof path, "%s\\cryo_log.txt", g_dir);
    HANDLE h = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ|FILE_SHARE_WRITE, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if(h != INVALID_HANDLE_VALUE){ DWORD w=0; WriteFile(h, buf, (DWORD)(n+2), &w, 0); CloseHandle(h); }
    if(mj.Log) mj.Log(OWNER, "%s", buf);
}

/* ---- memory helpers (SEH is unavailable under zig cc, so gate on VirtualQuery) ---- */
static int readable(uintptr_t a, size_t n){
    if(a < 0x10000 || n > UINTPTR_MAX-a) return 0;
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t end = a + n;
    uintptr_t cur = a;
    while(cur < end){
        if(!VirtualQuery((void*)cur, &mbi, sizeof mbi)) return 0;
        if(mbi.State != MEM_COMMIT) return 0;
        if(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
        uintptr_t region_end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if(region_end <= cur) return 0;
        cur = region_end;
    }
    return 1;
}
static int writable(uintptr_t a, size_t n){
    if(a < 0x10000 || n > UINTPTR_MAX-a) return 0;
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t end = a + n;
    uintptr_t cur = a;
    while(cur < end){
        if(!VirtualQuery((void*)cur, &mbi, sizeof mbi)) return 0;
        if(mbi.State != MEM_COMMIT) return 0;
        if(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
        if(!(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE))) return 0;
        uintptr_t region_end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if(region_end <= cur) return 0;
        cur = region_end;
    }
    return 1;
}
static uintptr_t rd(uintptr_t a){ uintptr_t v = 0; if(readable(a, sizeof v)) memcpy(&v, (void*)a, sizeof v); return v; }
static uint64_t rdu(uintptr_t a){ uint64_t v = 0; if(readable(a, sizeof v)) memcpy(&v, (void*)a, sizeof v); return v; }
static uint32_t rdw(uintptr_t a){ uint32_t v = 0; if(readable(a, sizeof v)) memcpy(&v, (void*)a, sizeof v); return v; }
static uint8_t rdb(uintptr_t a){ uint8_t v = 0; if(readable(a, sizeof v)) memcpy(&v, (void*)a, sizeof v); return v; }
static void wdb(uintptr_t a, uint8_t v){ if(writable(a, sizeof v)) memcpy((void*)a, &v, sizeof v); }

/* ---- house scene discovery ---- */
static int scene_of_house(uint64_t house, uintptr_t *out_scene){
    uintptr_t holder = rd(house + 0x18);
    uintptr_t scene = holder ? rd(holder + 8) : 0;
    if(!scene) return 0;
    *out_scene = scene;
    return 1;
}

static int is_type(uintptr_t comp, const char *want){
    uintptr_t table = rd(comp);
    if(table < g_base + 8 || table - g_base > 0x3000000) return 0;
    uintptr_t locator = rd(table - 8);
    if(locator < g_base || locator - g_base > 0x3000000) return 0;
    uint32_t info[6];
    if(!readable(locator, sizeof info)) return 0;
    memcpy(info, (void*)locator, sizeof info);
    if(info[0] != 1 || info[3] > 0x3000000 || g_base + info[5] != locator) return 0;
    size_t len = strlen(want) + 1;
    char name[128];
    if(len > sizeof name) return 0;
    if(!readable(g_base + info[3] + 16, len)) return 0;
    memcpy(name, (void*)(g_base + info[3] + 16), len);
    return memcmp(name, want, len) == 0;
}

typedef struct { uint32_t cap, size; uintptr_t data; } CompList;

static int scene_components(uintptr_t scene, CompList *out){
    uintptr_t p = rd(scene + 0x18);
    if(!p) return 0;
    if(!readable(p, sizeof *out)) return 0;
    memcpy(out, (void*)p, sizeof *out);
    if(out->size > out->cap || out->size > 100000 || (out->size && !readable(out->data,sizeof(uintptr_t)*out->size))) return 0;
    return 1;
}

static int rebuild_one(uintptr_t scene, int64_t id, double px, double py, double pz){
    if(!g_create_entity || !g_create_housecat){ lg("RECALL failed: builder unavailable"); return 0; }
    void *ent = g_create_entity((void*)scene);
    if(!ent){ lg("RECALL failed: no entity for %lld", (long long)id); return 0; }
    int64_t key = id;
    void *hc = g_create_housecat((void*)scene, ent, &key);
    if(!hc){ lg("RECALL failed: no housecat for %lld", (long long)id); return 0; }
    int64_t got = (int64_t)rdu((uintptr_t)hc + HC_ID);
    uintptr_t tr = rd((uintptr_t)hc + 0x40);
    if(tr && writable(tr + 0x80, 24)){
        memcpy((void*)(tr + 0x80), &px, 8);
        memcpy((void*)(tr + 0x88), &py, 8);
        memcpy((void*)(tr + 0x90), &pz, 8);
    }
    lg("RECALL built %lld -> key %lld exists=%u pos %.3f %.3f", (long long)id, (long long)got,
       rdb((uintptr_t)hc + HC_EXISTS), px, py);
    if(got != id) lg("RECALL MISMATCH: asked %lld, builder produced %lld", (long long)id, (long long)got);
    return got == id && rdb((uintptr_t)hc+HC_EXISTS);
}

#include "detail.h"
#include "session.h"
static uint64_t __fastcall h_house_update(uint64_t house){
    uint64_t r = g_house_update(house);
    uintptr_t scene = 0;
    if(scene_of_house(house,&scene))session_tick(scene);
    return r;
}

/* Resolve the loader API from the proxy that actually exports it: the system
 * version.dll may also be loaded, and GetModuleHandleA cannot tell them apart. */
static int resolve_loader(void){
    HMODULE cand[8]; int n = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if(snap != INVALID_HANDLE_VALUE){
        MODULEENTRY32 me; me.dwSize = sizeof me;
        if(Module32First(snap, &me)){
            do{
                if(_stricmp(me.szModule, "version.dll") == 0 && n < 8) cand[n++] = me.hModule;
            } while(Module32Next(snap, &me));
        }
        CloseHandle(snap);
    }
    for(int i = 0; i < n; i++){
        FARPROC v = GetProcAddress(cand[i], "MJ_GetVersion");
        if(!v) continue;
        mj.GetVersion = (MJ_fn_GetVersion)v;
        mj.InstallHook = (MJ_fn_InstallHook)GetProcAddress(cand[i], "MJ_InstallHook");
        mj.QueryHook = (MJ_fn_QueryHook)GetProcAddress(cand[i], "MJ_QueryHook");
        mj.AllocTypeIdPair = (MJ_fn_AllocTypeIdPair)GetProcAddress(cand[i], "MJ_AllocTypeIdPair");
        mj.RegisterName = (MJ_fn_RegisterName)GetProcAddress(cand[i], "MJ_RegisterName");
        mj.LookupName = (MJ_fn_LookupName)GetProcAddress(cand[i], "MJ_LookupName");
        mj.GetGameBase = (MJ_fn_GetGameBase)GetProcAddress(cand[i], "MJ_GetGameBase");
        mj.Log = (MJ_fn_Log)GetProcAddress(cand[i], "MJ_Log");
        mj.VerifyHooks = (MJ_fn_VerifyHooks)GetProcAddress(cand[i], "MJ_VerifyHooks");
        if(mj.InstallHook && mj.GetGameBase && mj.Log && mj.GetVersion) return 1;
    }
    return 0;
}

static DWORD WINAPI init_thread(LPVOID param){
    (void)param;
    g_base = mj.GetGameBase();
    if(!g_base || rdw(g_base+rdw(g_base+0x3c)+8)!=0x6a9c51e5 || !init_paths() || !init_sql())return 1;
    g_create_entity   = (void*(__fastcall*)(void*))(g_base + RVA_CREATE_ENTITY);
    g_create_housecat = (void*(__fastcall*)(void*,void*,int64_t*))(g_base + RVA_CREATE_HOUSECAT);
    g_remove_cat      = (void(__fastcall*)(void*,void*))(g_base + RVA_REMOVE_CAT);
    g_autosave        = (void(__fastcall*)(void*))(g_base + RVA_AUTOSAVE);
    g_destroy         = (void(__fastcall*)(void*))(g_base + RVA_COMPONENT_DESTROY);
    void *tramp = 0;
    int ok = mj.InstallHook(RVA_HOUSE_UPDATE, 15, (void*)h_house_update, &tramp, 0, OWNER);
    if(!ok){ lg("InstallHook failed for House::update"); return 1; }
    g_house_update = (uint64_t(__fastcall*)(uint64_t))tramp;
    HANDLE ui=CreateThread(NULL,0,overlay_main,NULL,0,NULL);
    if(ui)CloseHandle(ui);
    lg("v1.0.0 managed ready: base=%p house_update=%p scene_entity=%p housecat=%p remove=%p autosave=%p",
       (void*)g_base, (void*)tramp, (void*)g_create_entity, (void*)g_create_housecat, (void*)g_remove_cat, (void*)g_autosave);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved){
    (void)module; (void)reserved;
    if(reason == DLL_PROCESS_ATTACH){
        DisableThreadLibraryCalls(module);
        if(!resolve_loader()) return FALSE;
        /* g_dir = directory of the running game executable */
        {
            char exe[MAX_PATH];
            DWORD n = GetModuleFileNameA(NULL, exe, MAX_PATH);
            if(n && n < MAX_PATH){
                strncpy(g_dir, exe, MAX_PATH - 1); g_dir[MAX_PATH-1] = 0;
                char *slash = strrchr(g_dir, '\\');
                if(slash) *slash = 0;
            }
        }
        if(!g_dir[0]){
            HMODULE ver = GetModuleHandleA("version.dll");
            if(ver) GetModuleFileNameA(ver, g_dir, MAX_PATH);
            char *slash = strrchr(g_dir, '\\');
            if(slash) *slash = 0;
        }
        CreateThread(0, 0, init_thread, 0, 0, 0);
    }
    return TRUE;
}
