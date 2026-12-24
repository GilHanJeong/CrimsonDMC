// eqwatch.h - diagnostic, read only: watches Kliff's equipment-slot object.
// Nothing here calls the game or writes its memory. ini EquipWatch=1 turns it on (default 0).
//
// Found 2026-12-24 (exe 4090) by reading the game's code:
//  - every equip condition (t295, t412, t413, t414) reaches this object as [[[ctx+8]+0x68]+0x38]
//  - +0x58 / +0x60: slot entries (0x110 bytes each, u16 slot number at +0) and their count
//  - +0xB0: the current (in-hand) slot's name hash, +0xB8: which slot of that name (0, 1, ...)
//  - +0xAC: a second slot hash (set with the current one when a flag is given), +0xB4: its last value
//  - the game changes the current slot with 0x1423E7600 (a jump to 0x14C78DBA0):
//    (object, &error, &slot hash, &index, flag); afterwards it calls the object's vtable +0x200
// This watcher logs those fields when they change, so the radial menu's categories can be
// matched with slot hashes, and logs the vtable entries for the next (static) look.

static int g_eqWatch = 0;
static volatile uintptr_t g_eqSeen;   // last equipment object seen in a check of Kliff's

static uintptr_t eqOf(void* ctx) {
    __try {
        uint8_t* comp = *(uint8_t**)((uint8_t*)ctx + 8);
        uint8_t* hub = comp ? *(uint8_t**)(comp + 0x68) : 0;
        return hub ? *(uintptr_t*)(hub + 0x38) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static const struct { uint32_t h; const char* n; } g_slotNames[] = {
    { 0x4425304Du, "mainweapon" }, { 0x0BB2BA9Bu, "subweapon" }, { 0x7AA1C455u, "auxweapon" },
    { 0x54BF2C70u, "tool" }, { 0x97C2FAE8u, "lantern" }, { 0x6D4D3C83u, "backpack" },
    { 0x750BE4D5u, "helm" }, { 0x9EFCCE6Cu, "upperbody" }, { 0xD8434271u, "hand" },
    { 0xCCEDA11Eu, "foot" }, { 0x4A02EE45u, "cloak" }, { 0x0275685Fu, "necklace" },
    { 0xF9946CC1u, "mask" }, { 0x1E003A73u, "glass" }, { 0xA8EC88C6u, "ring" },
    { 0x8146C08Cu, "earring" }, { 0x47D63EEAu, "spraybag" }, { 0x0F51EFD8u, "onehandshield" },
    { 0x4F872F9Bu, "onehandtowershield" }, { 0x1EDAD8DBu, "onehandshieldright" },
    { 0x1101C857u, "armor" }, { 0x749FE5D1u, "hidden" }, { 0x3249321Bu, "gauntlet" },
    { 0x9DBA2C5Au, "weapon" },
};
static const char* slotName(uint32_t h) {
    if (!h) return "none";
    for (size_t i = 0; i < sizeof(g_slotNames) / sizeof(g_slotNames[0]); i++)
        if (g_slotNames[i].h == h) return g_slotNames[i].n;
    return "?";
}

#define EQ_MAXENT 48
typedef struct {
    uintptr_t obj, vt, owner, ownerVt;
    uint32_t ac, b0, b4, b8, cc, n;
    uint8_t a8, c0, f0, ok;
    uint16_t slot[EQ_MAXENT];
    uint64_t q[EQ_MAXENT][3];   // entry +0x08, +0x10, +0x18
    uint64_t sk[EQ_MAXENT];     // first qword behind entry +0x18 (an item's static data, a guess), 0 if not readable
} EqSnap;

// a committed, readable page without a guard flag (so a read never touches a stack guard page)
static int readable(uintptr_t p) {
    if (p < 0x10000 || p > 0x7FFFFFFEFFFFull) return 0;
    MEMORY_BASIC_INFORMATION mb;
    if (!VirtualQuery((LPCVOID)p, &mb, sizeof(mb)) || mb.State != MEM_COMMIT) return 0;
    if (mb.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    if (!(mb.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                        PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
    return (uintptr_t)mb.BaseAddress + mb.RegionSize - p >= 8;
}

static void eqRead(uintptr_t o, EqSnap* s, int withStatic) {
    memset(s, 0, sizeof(*s));
    s->obj = o;
    if (!readable(o) || !readable(o + 0xF8)) return;
    __try {
        const uint8_t* p = (const uint8_t*)o;
        s->vt = *(const uintptr_t*)p;
        s->owner = *(const uintptr_t*)(p + 8);
        s->a8 = p[0xA8]; s->c0 = p[0xC0]; s->f0 = p[0xF0];
        s->ac = *(const uint32_t*)(p + 0xAC); s->b0 = *(const uint32_t*)(p + 0xB0);
        s->b4 = *(const uint32_t*)(p + 0xB4); s->b8 = *(const uint32_t*)(p + 0xB8);
        s->cc = *(const uint32_t*)(p + 0xCC);
        const uint8_t* e = *(const uint8_t* const*)(p + 0x58);
        uint32_t n = *(const uint32_t*)(p + 0x60);
        if (n > EQ_MAXENT) n = EQ_MAXENT;
        if (e && n && readable((uintptr_t)e) && readable((uintptr_t)e + (size_t)n * 0x110 - 8)) {
            s->n = n;
            for (uint32_t i = 0; i < n; i++) {
                const uint8_t* x = e + (size_t)i * 0x110;
                s->slot[i] = *(const uint16_t*)x;
                memcpy(s->q[i], x + 8, 24);
            }
        }
        s->ok = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { s->ok = 0; return; }
    if (s->owner && readable(s->owner)) {
        __try { s->ownerVt = *(const uintptr_t*)s->owner; } __except (EXCEPTION_EXECUTE_HANDLER) { s->ownerVt = 0; }
    }
    if (withStatic) {
        for (uint32_t i = 0; i < s->n; i++) {
            uintptr_t si = (uintptr_t)s->q[i][2];
            if (!readable(si)) continue;
            __try { s->sk[i] = *(const uint64_t*)si; } __except (EXCEPTION_EXECUTE_HANDLER) { s->sk[i] = 0; }
        }
    }
}

// a vtable entry as an RVA of the game (0 if the vtable is not the game's or not readable)
static uint64_t vtRva(uintptr_t vt, unsigned off) {
    if (vt < g_base || vt + off + 8 > g_imageEnd) return 0;
    uintptr_t f = 0;
    __try { f = *(const uintptr_t*)(vt + off); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return f >= g_base && f < g_imageEnd ? (uint64_t)(f - g_base) : 0;
}
static uint64_t rvaOf(uintptr_t p) { return p >= g_base && p < g_imageEnd ? (uint64_t)(p - g_base) : 0; }

static void eqLogEntry(const EqSnap* s, uint32_t i, const char* tag) {
    dlog("EQUIP   %s %2u: slot no %5u | %016llX %016llX %016llX | static %016llX", tag, i, s->slot[i],
         (unsigned long long)s->q[i][0], (unsigned long long)s->q[i][1], (unsigned long long)s->q[i][2],
         (unsigned long long)s->sk[i]);
}

static void eqLogFull(const EqSnap* s, const char* why) {
    dlog("EQUIP %s: object %p, vtable RVA %llX (+158 %llX, +1C0 %llX, +200 %llX); owner %p, vtable RVA %llX (+178 %llX, +240 %llX, +248 %llX)",
         why, (void*)s->obj, (unsigned long long)rvaOf(s->vt), (unsigned long long)vtRva(s->vt, 0x158),
         (unsigned long long)vtRva(s->vt, 0x1C0), (unsigned long long)vtRva(s->vt, 0x200), (void*)s->owner,
         (unsigned long long)rvaOf(s->ownerVt), (unsigned long long)vtRva(s->ownerVt, 0x178),
         (unsigned long long)vtRva(s->ownerVt, 0x240), (unsigned long long)vtRva(s->ownerVt, 0x248));
    dlog("EQUIP   current slot %08X %s #%u | +AC %08X %s | +B4 %08X %s | +A8 %u +C0 %u +CC %08X +F0 %u | %u entries",
         s->b0, slotName(s->b0), s->b8, s->ac, slotName(s->ac), s->b4, slotName(s->b4), s->a8, s->c0, s->cc, s->f0, s->n);
    for (uint32_t i = 0; i < s->n; i++) eqLogEntry(s, i, "entry");
}

// one snapshot per object (Kliff and a clone of his may both be seen)
#define EQ_OBJS 4
static EqSnap g_eqSnap[EQ_OBJS];
static int g_eqNext;
static ULONGLONG g_eqFloodStart;
static int g_eqFloodLines, g_eqEntriesOff;

static EqSnap* eqSlot(uintptr_t o, int* fresh) {
    for (int i = 0; i < EQ_OBJS; i++) if (g_eqSnap[i].obj == o) { *fresh = 0; return &g_eqSnap[i]; }
    *fresh = 1;
    EqSnap* s = &g_eqSnap[g_eqNext]; g_eqNext = (g_eqNext + 1) % EQ_OBJS;
    return s;
}

static void eqPoll(void) {
    uintptr_t o = g_eqSeen;
    if (!o) return;
    eiPoll(o);   // invscan.h: the equipped items at [EQ+0xA0]
    static EqSnap now;
    int fresh;
    EqSnap* was = eqSlot(o, &fresh);
    eqRead(o, &now, 1);
    if (!now.ok) return;
    for (uint32_t i = 0; i < now.n; i++) invKnow(now.q[i][0]);   // invscan.h: item numbers seen in the slots
    if (fresh) { eqLogFull(&now, "object"); *was = now; return; }
    ULONGLONG t = GetTickCount64();
    if (t - g_eqFloodStart > 10000) { g_eqFloodStart = t; g_eqFloodLines = 0; }
    if (now.b0 != was->b0 || now.b8 != was->b8)
        dlog("EQUIP current slot: %08X %s #%u (was %08X %s #%u)", now.b0, slotName(now.b0), now.b8,
             was->b0, slotName(was->b0), was->b8);
    if (now.ac != was->ac || now.b4 != was->b4)
        dlog("EQUIP +AC %08X %s, +B4 %08X %s (was %08X %s, %08X %s)", now.ac, slotName(now.ac), now.b4,
             slotName(now.b4), was->ac, slotName(was->ac), was->b4, slotName(was->b4));
    if (now.a8 != was->a8 || now.c0 != was->c0 || now.cc != was->cc || now.f0 != was->f0)
        dlog("EQUIP +A8 %u +C0 %u +CC %08X +F0 %u (was %u %u %08X %u)", now.a8, now.c0, now.cc, now.f0,
             was->a8, was->c0, was->cc, was->f0);
    if (now.vt != was->vt || now.owner != was->owner) eqLogFull(&now, "object changed");
    else if (now.n != was->n) {
        dlog("EQUIP entries: %u (was %u)", now.n, was->n);
        for (uint32_t i = 0; i < now.n; i++) eqLogEntry(&now, i, "entry");
    } else if (!g_eqEntriesOff) {
        for (uint32_t i = 0; i < now.n; i++) {
            if (now.slot[i] == was->slot[i] && !memcmp(now.q[i], was->q[i], sizeof(now.q[i]))) continue;
            if (++g_eqFloodLines > 120) {
                g_eqEntriesOff = 1;
                dlog("EQUIP note: entries change too often, entry changes are no longer logged (slots still are)");
                break;
            }
            eqLogEntry(was, i, "was  ");
            eqLogEntry(&now, i, "now  ");
        }
    }
    *was = now;
}

static void eqMark(const char* label) {
    uintptr_t o = g_eqSeen;
    if (!o) { dlog("EQUIP %s: no equipment object seen yet", label); return; }
    static EqSnap s;
    eqRead(o, &s, 1);
    if (s.ok) eqLogFull(&s, label);
    if (s.ok) { eiDump(o); invScan(o); }
}
