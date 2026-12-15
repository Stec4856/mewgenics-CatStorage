/*
 * cryo_disk.h — per-save-slot cryo ledger storage (header-only, Windows)
 *
 * One file per (steam, slot):  <dir>\<steam>_<slot>.cryo
 *   dir        = CatStorage directory (its parent already exists; this level
 *                is created automatically on save).
 *   capacity   = 2048 cats per file.
 *   atomicity  = write to a temp file in the same directory, flush, then
 *                MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH) so readers never
 *                see a half-written ledger.
 *
 * On-disk layout (all integers little-endian):
 *   offset  size  field
 *   0       8     magic "CRYOCAT1"
 *   8       4     format version (1)
 *   12      4     header CRC32 (bytes 0..11, 16..31 as written, zero here)
 *   16      8     steam id
 *   24      4     slot
 *   28      4     record count
 *   32      8     record CRC32 (over all record bytes)
 *   40     24     reserved, zero
 *   64      n*32  records: int64 id, double x, double y, double w
 *
 * disk_load returns 0 (failure) on any corruption: bad magic/version/size,
 * CRC mismatch, duplicate ids, or steam/slot not matching the request —
 * a wrong-slot file is never loaded into the wrong save.
 * A missing file is not an error: load succeeds with count 0.
 *
 * Only storage lives here; game-side id semantics are out of scope.
 */
#ifndef CRYO_DISK_H
#define CRYO_DISK_H

#include <windows.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { int64_t id; double x, y, w; } DiskCat;

#define CRYO_DISK_CAPACITY 2048

/* ---------------------------------------------------------------
 * crc32 (poly 0xEDB88320), table built on first use.
 * --------------------------------------------------------------- */
static uint32_t cryo_crc32(const void *data, size_t len)
{
    static uint32_t table[256];
    static int ready = 0;
    const unsigned char *p = (const unsigned char *)data;
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    if (!ready) {
        uint32_t n, k;
        int b;
        for (n = 0; n < 256; n++) {
            uint32_t c = n;
            for (b = 0; b < 8; b++)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[n] = c;
        }
        ready = 1;
        (void)k;
    }
    for (i = 0; i < len; i++)
        crc = table[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

/* ---------------------------------------------------------------
 * little-endian encode/decode helpers (no struct-packing assumptions)
 * --------------------------------------------------------------- */
static void cryo_put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xFFu);
    p[1] = (unsigned char)((v >> 8) & 0xFFu);
    p[2] = (unsigned char)((v >> 16) & 0xFFu);
    p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

static void cryo_put64(unsigned char *p, uint64_t v)
{
    cryo_put32(p, (uint32_t)(v & 0xFFFFFFFFu));
    cryo_put32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t cryo_get32(const unsigned char *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static uint64_t cryo_get64(const unsigned char *p)
{
    return (uint64_t)cryo_get32(p) | ((uint64_t)cryo_get32(p + 4) << 32);
}

/* ---------------------------------------------------------------
 * path building: <dir>\<steam>_<slot>.cryo  (+ ".tmp" for the tempfile)
 * Returns 1 on success, 0 if the path would not fit.
 * --------------------------------------------------------------- */
static int cryo_path(wchar_t *out, size_t cap, const wchar_t *dir,
                     uint64_t steam, int slot, int temp)
{
    int n = _snwprintf(out, cap, L"%ls\\%llu_%d.cryo%ls",
                       dir, (unsigned long long)steam, slot,
                       temp ? L".tmp" : L"");
    if (n < 0 || (size_t)n >= cap) {
        if (cap) out[cap - 1] = L'\0';
        return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------
 * duplicate-id scan over the caller's array (n^2/2, tiny at <=2048)
 * --------------------------------------------------------------- */
static int cryo_has_dup(const DiskCat *cats, int count)
{
    int i, j;
    for (i = 0; i < count; i++)
        for (j = i + 1; j < count; j++)
            if (cats[i].id == cats[j].id)
                return 1;
    return 0;
}

/* ---------------------------------------------------------------
 * disk_save — serialize cats and atomically replace the slot file.
 * Returns 1 on success, 0 on any failure (invalid input, io error).
 * --------------------------------------------------------------- */
static int disk_save(const wchar_t *dir, uint64_t steam, int slot,
                     const DiskCat *cats, int count)
{
    wchar_t path[1024], tmp[1024];
    unsigned char header[64];
    unsigned char *buf = NULL;
    size_t recbytes;
    HANDLE h = INVALID_HANDLE_VALUE;
    int ok = 0;
    int i;

    if (!dir || !cats || count < 0 || count > CRYO_DISK_CAPACITY)
        return 0;
    if (count > 0 && cryo_has_dup(cats, count))
        return 0;
    if (!cryo_path(path, 1024, dir, steam, slot, 0))
        return 0;
    if (!cryo_path(tmp, 1024, dir, steam, slot, 1))
        return 0;

    /* parent of dir is guaranteed to exist; create only this level */
    if (!CreateDirectoryW(dir, NULL)) {
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return 0;
    }

    recbytes = (size_t)count * 32u;
    buf = (unsigned char *)malloc(recbytes ? recbytes : 1);
    if (!buf)
        return 0;

    /* encode records */
    for (i = 0; i < count; i++) {
        unsigned char *r = buf + (size_t)i * 32u;
        union { double d; uint64_t u; } cx, cy, cw;
        cryo_put64(r, (uint64_t)cats[i].id);
        cx.d = cats[i].x; cy.d = cats[i].y; cw.d = cats[i].w;
        cryo_put64(r + 8, cx.u);
        cryo_put64(r + 16, cy.u);
        cryo_put64(r + 24, cw.u);
    }

    /* encode header: bytes 12..15 stay zero while the crc is computed */
    memset(header, 0, sizeof header);
    memcpy(header, "CRYOCAT1", 8);
    cryo_put32(header + 8, 1u);                 /* version */
    cryo_put64(header + 16, steam);
    cryo_put32(header + 24, (uint32_t)slot);
    cryo_put32(header + 28, (uint32_t)count);
    cryo_put64(header + 32, cryo_crc32(buf, recbytes));
    cryo_put32(header + 12, cryo_crc32(header, 64));

    h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        goto out;
    {
        DWORD wr = 0;
        if (!WriteFile(h, header, 64, &wr, NULL) || wr != 64)
            goto out;
        if (recbytes) {
            if (!WriteFile(h, buf, (DWORD)recbytes, &wr, NULL) || wr != recbytes)
                goto out;
        }
        if (!FlushFileBuffers(h))
            goto out;
    }
    CloseHandle(h);
    h = INVALID_HANDLE_VALUE;

    /* atomic replacement within the same directory/volume */
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        goto out;
    ok = 1;

out:
    if (h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
    if (!ok)
        DeleteFileW(tmp);
    free(buf);
    return ok;
}

/* ---------------------------------------------------------------
 * disk_load — read and fully validate the slot file.
 * Missing file => success with *count = 0.
 * Returns 1 on success, 0 on corruption, wrong-slot, or io failure.
 * On success, cats[0..*count) are filled (cats may be NULL only if the
 * file turns out empty or missing — callers should pass a capacity-2048
 * array; a too-small buffer is the caller's bug, count never exceeds
 * CRYO_DISK_CAPACITY).
 * --------------------------------------------------------------- */
static int disk_load(const wchar_t *dir, uint64_t steam, int slot,
                     DiskCat *cats, int *count)
{
    wchar_t path[1024];
    unsigned char header[64];
    unsigned char *buf = NULL;
    HANDLE h = INVALID_HANDLE_VALUE;
    int ok = 0;
    uint32_t count32, hdrcrc, reccrc_lo;
    uint64_t filesize, recbytes;
    int i;

    if (!dir || !count)
        return 0;
    *count = 0;
    if (!cryo_path(path, 1024, dir, steam, slot, 0))
        return 0;

    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        /* missing file — or a not-yet-created CatStorage level — is an
           empty ledger, not corruption */
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND)
            return 1;
        return 0;
    }

    {
        LARGE_INTEGER sz;
        if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 64)
            goto out;
        filesize = (uint64_t)sz.QuadPart;
    }

    {
        DWORD rd = 0;
        if (!ReadFile(h, header, 64, &rd, NULL) || rd != 64)
            goto out;
    }

    /* magic + version */
    if (memcmp(header, "CRYOCAT1", 8) != 0)
        goto out;
    if (cryo_get32(header + 8) != 1u)
        goto out;

    /* header crc: recompute with the crc field zeroed */
    hdrcrc = cryo_get32(header + 12);
    {
        unsigned char z[64];
        memcpy(z, header, 64);
        memset(z + 12, 0, 4);
        if (cryo_crc32(z, 64) != hdrcrc)
            goto out;
    }

    /* wrong save slot / wrong steam account => never load */
    if (cryo_get64(header + 16) != steam)
        goto out;
    if (cryo_get32(header + 24) != (uint32_t)slot)
        goto out;

    count32 = cryo_get32(header + 28);
    if (count32 > CRYO_DISK_CAPACITY)
        goto out;

    /* exact size: header + count*32, no trailing garbage */
    recbytes = (uint64_t)count32 * 32u;
    if (filesize != 64u + recbytes)
        goto out;

    if (recbytes) {
        DWORD rd = 0;
        if (!cats)
            goto out;
        buf = (unsigned char *)malloc((size_t)recbytes);
        if (!buf)
            goto out;
        if (!ReadFile(h, buf, (DWORD)recbytes, &rd, NULL) || rd != recbytes)
            goto out;
        reccrc_lo = cryo_crc32(buf, (size_t)recbytes);
        if ((uint64_t)reccrc_lo != cryo_get64(header + 32))
            goto out;

        for (i = 0; i < (int)count32; i++) {
            const unsigned char *r = buf + (size_t)i * 32u;
            union { uint64_t u; double d; } cx, cy, cw;
            cats[i].id = (int64_t)cryo_get64(r);
            cx.u = cryo_get64(r + 8);
            cy.u = cryo_get64(r + 16);
            cw.u = cryo_get64(r + 24);
            cats[i].x = cx.d;
            cats[i].y = cy.d;
            cats[i].w = cw.d;
        }
        if (cryo_has_dup(cats, (int)count32))
            goto out;
    }

    *count = (int)count32;
    ok = 1;

out:
    if (h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
    free(buf);
    if (!ok)
        *count = 0;
    return ok;
}

#endif /* CRYO_DISK_H */
