#pragma once
#include <ntifs.h>
#include <ntstrsafe.h>

#define HWID_SERIAL_MAX 64
#define HWID_SEED_KEY  L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\hwspoof"

typedef struct { UINT64 s; } HWID_RNG;

static __forceinline UINT64 HwidSplitMix(HWID_RNG* r) {
    UINT64 z = (r->s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static __forceinline HWID_RNG HwidStream(UINT64 seed, const char* tag) {
    UINT64 h = 0xCBF29CE484222325ull;
    while (*tag) { h ^= (UINT8)*tag++; h *= 0x100000001B3ull; }
    HWID_RNG r = { seed ^ h };
    HwidSplitMix(&r);
    return r;
}

static __forceinline HWID_RNG HwidStreamW(UINT64 seed, const WCHAR* tag) {
    UINT64 h = 0xCBF29CE484222325ull;
    while (*tag) { h ^= (UINT16)*tag++; h *= 0x100000001B3ull; }
    HWID_RNG r = { seed ^ h };
    HwidSplitMix(&r);
    return r;
}

static __forceinline size_t HwidStrLen(const char* s) {
    size_t n = 0; while (s[n]) n++; return n;
}

/* same length, same charset class, vendor prefix preserved */
static void HwidDeriveSerial(const char* orig, HWID_RNG* r, char* out, size_t cap) {
    static const char alnum[] = "0123456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    size_t n = 0, keep, i;
    while (orig[n] && n + 1 < cap) n++;
    if (!n) { out[0] = 0; return; }
    keep = (n > 6) ? 6 : (n / 2);
    RtlCopyMemory(out, orig, keep);
    for (i = keep; i < n; i++) out[i] = alnum[HwidSplitMix(r) % (sizeof(alnum) - 1)];
    out[n] = 0;
}

static UINT32 HwidDeriveVolumeSerial(UINT64 seed, const WCHAR* name) {
    HWID_RNG r = HwidStreamW(seed, name);
    UINT32 v = (UINT32)HwidSplitMix(&r);
    return v ? v : 1;
}

/* IDENTIFY/SMART strings are big-endian word pairs */
static void HwidAtaString(PUCHAR dst, const char* src, size_t bytes) {
    size_t i;
    for (i = 0; i < bytes; i++) {
        char c = src[i];
        dst[i ^ 1] = (UCHAR)(c ? c : ' ');
    }
}

/* lazy seed read; SYSTEM hive, available during boot-start */
static UINT64 g_hwidSeed;
static LONG   g_hwidState;

static VOID HwidEnsureSeed(VOID) {
    UNICODE_STRING k, v;
    OBJECT_ATTRIBUTES oa;
    HANDLE h;

    if (g_hwidSeed) return;
    if (InterlockedCompareExchange(&g_hwidState, 1, 0) == 0) {
        RtlInitUnicodeString(&k, HWID_SEED_KEY);
        InitializeObjectAttributes(&oa, &k, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        if (NT_SUCCESS(ZwOpenKey(&h, KEY_READ, &oa))) {
            struct { KEY_VALUE_PARTIAL_INFORMATION i; UCHAR d[8]; } kv;
            ULONG got = 0;
            RtlInitUnicodeString(&v, L"Seed");
            if (NT_SUCCESS(ZwQueryValueKey(h, &v, KeyValuePartialInformation, &kv, sizeof(kv), &got))
                && kv.i.Type == REG_QWORD && kv.i.DataLength == sizeof(UINT64)) {
                RtlCopyMemory(&g_hwidSeed, kv.i.Data, sizeof(UINT64));
            }
            ZwClose(h);
        }
        g_hwidState = 2;
    } else {
        while (g_hwidState == 1) KeStallExecutionProcessor(50);
    }
}