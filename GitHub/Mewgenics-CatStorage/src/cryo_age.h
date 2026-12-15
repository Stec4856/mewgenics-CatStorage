/*
 * cryo_age.h — keep the frozen cats' age from advancing while they are stored.
 *
 * The game never rewrites a cat's birthday; the visible age is computed at
 * runtime as (current_day - birthday). A cat that spends ten days in the
 * cold box therefore looks ten days older the moment it comes back, even
 * though its archive never changed. To freeze the age the birthday has to be
 * moved forward by exactly the number of days the cat was stored.
 *
 *   new_birthday = birthday + (day_of_thaw - day_of_freeze)
 *
 * The freeze day is kept in a small text sidecar next to the cryo ledger so
 * the binary ledger format stays untouched.
 */
#ifndef CRYO_AGE_H
#define CRYO_AGE_H

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>

/* CatData layout of build 1.1.21239: birthday +0xC38, deathday +0xC40,
 * sql_key +0xC48. The sql_key doubles as a layout check before any write. */
#define CATDATA_BIRTHDAY 0xC38
#define CATDATA_DEATHDAY 0xC40
#define CATDATA_SQLKEY   0xC48
#define CRYO_AGE_MAX_LINES 2048

static uint64_t cryo_age_hash(uint64_t v)
{
    uint64_t h = 0xCBF29CE484222325ULL;
    for (int i = 0; i < 8; i++) { h = (h ^ (v & 0xFF)) * 0x100000001B3ULL; v >>= 8; }
    return h;
}

/* Find the live CatData of one sql key inside the CatDatabase hash map. */
static uintptr_t cryo_age_find_catdata(uintptr_t director, int64_t id)
{
    uintptr_t manager = rd(director + 0x598);
    if (!manager) return 0;
    uintptr_t head = rd(manager + 0xF0);
    uintptr_t buckets = rd(manager + 0x100);
    uint64_t mask = rdu(manager + 0x118);
    if (!head || !buckets || mask > 0x100000 || ((mask + 1) & mask)) return 0;
    uintptr_t bucket = buckets + (cryo_age_hash((uint64_t)id) & mask) * 16;
    uintptr_t node = rd(bucket + 8);
    for (int tries = 0; node && node != head && tries < 100000; tries++) {
        if ((int64_t)rdu(node+0x10) == id) return rd(node + 0x18);
        node = rd(node + 8);
    }
    return 0;
}

static int cryo_age_path(const wchar_t *dir,uint64_t steam,int slot,wchar_t *out,int n){
    int k=_snwprintf(out,n,L"%ls\\%llu_%d.cryoage",dir,(unsigned long long)steam,slot);
    return k>0&&k<n;
}

/* Load the sidecar: returns the number of lines and fills id/day pairs. */
static int cryo_age_load(const wchar_t *dir, uint64_t steam, int slot,
                         int64_t *ids, int *days, int max)
{
    wchar_t path[1024];
    if (!cryo_age_path(dir, steam, slot, path, 1024)) return -1;
    FILE *f = _wfopen(path,L"rb");
    if (!f) return errno==ENOENT?0:-1;
    char line[64];
    int n = 0;
    while (n < max && fgets(line, sizeof line, f)) {
        long long v; int d;
        if (sscanf(line, "%lld %d", &v, &d) != 2||v<=0||d<0){fclose(f);return -1;}
        ids[n] = (int64_t)v; days[n] = d; n++;
    }
    int bad=fgetc(f)!=EOF||ferror(f);fclose(f);
    return bad?-1:n;
}

/* Store the sidecar atomically: write a temp file, then replace. */
static int cryo_age_store(const wchar_t *dir, uint64_t steam, int slot,
                          const int64_t *ids, const int *days, int n)
{
    wchar_t path[1024], tmp[1040];
    if (!cryo_age_path(dir, steam, slot, path, 1024)) return 0;
    swprintf(tmp,1040,L"%ls.tmp",path);
    FILE *f = _wfopen(tmp,L"wb");
    if (!f) return 0;
    for (int i = 0; i < n; i++) fprintf(f, "%lld %d\n", (long long)ids[i], days[i]);
    int failed=fflush(f)||ferror(f);
    if (fclose(f)||failed)return 0;
    if (!MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) { DeleteFileW(tmp); return 0; }
    return 1;
}

/* Shift only a verified live original. The batch commits dates after native save. */
static int age_shift(uintptr_t director,int64_t id,int start,int today){
    if(start<0||start==today)return 1;
    if(start>today)return 0;
    uintptr_t data=cryo_age_find_catdata(director,id);
    if(!data||!readable(data,0xc50)||!writable(data+CATDATA_BIRTHDAY,8)||
       (int64_t)rdu(data+CATDATA_SQLKEY)!=id||rdu(data+CATDATA_DEATHDAY)!=UINT64_MAX)return 0;
    int64_t birthday=(int64_t)rdu(data+CATDATA_BIRTHDAY);
    if(birthday < -1000 || birthday>start)return 0;
    birthday+=today-start;memcpy((void*)(data+CATDATA_BIRTHDAY),&birthday,8);return 1;
}
#endif
