// invscan.h - diagnostic, read only: looks for where Kliff's inventory keeps its items.
// Nothing here calls the game or writes its memory. ini InvScan=1 (with EquipWatch=1) turns it on.
//
// What is known (2026-12-24, exe 4090): an item record starts with the item no (a 64-bit number,
// one per item, -1 = none), then the item key (16-bit) and the count; records are 0xF0 bytes.
// The equipment object's slot entries (+0x58, 0x110 bytes each) hold one record per slot at +8.
// When an item is swapped out it goes back to the inventory with its item no. So: every item no
// seen in a slot is remembered, and on the mark key the memory reachable from Kliff's objects
// (the equipment object, its owner, the owner's +0x68 hub) is searched for those numbers.
// Hits are logged with the path of offsets that leads to them, and the bytes around them.

static int g_invScan = 0;

// item numbers seen in the equipment slots (a small open-addressing set)
#define INV_KNOWN 256
static uint64_t g_invKnown[INV_KNOWN];
static int g_invNKnown;

static int invIsKnown(uint64_t v) {
    if (!v || v == ~0ull) return 0;
    for (unsigned i = (unsigned)(v * 0x9E3779B97F4A7C15ull >> 56), k = 0; k < INV_KNOWN; k++, i = (i + 1) % INV_KNOWN) {
        if (!g_invKnown[i]) return 0;
        if (g_invKnown[i] == v) return 1;
    }
    return 0;
}

static void invKnow(uint64_t v) {
    if (!v || v == ~0ull || v > 0xFFFFFFFFFFull || g_invNKnown >= INV_KNOWN * 3 / 4) return;
    for (unsigned i = (unsigned)(v * 0x9E3779B97F4A7C15ull >> 56), k = 0; k < INV_KNOWN; k++, i = (i + 1) % INV_KNOWN) {
        if (g_invKnown[i] == v) return;
        if (!g_invKnown[i]) { g_invKnown[i] = v; g_invNKnown++; return; }
    }
}

// item numbers that left the equipped list (gone back to the inventory, most likely): the scan looks for these
#define INV_GONE 64
static uint64_t g_invGone[INV_GONE], g_invGoneKey[INV_GONE];
static int g_invNGone;
static int invGoneAt(uint64_t v) { for (int i = 0; i < g_invNGone; i++) if (g_invGone[i] == v) return i; return -1; }
static void invGoneAdd(uint64_t v, uint64_t key) {
    if (!v || v == ~0ull || invGoneAt(v) >= 0) return;
    if (g_invNGone == INV_GONE) { memmove(g_invGone, g_invGone + 1, sizeof(uint64_t) * (INV_GONE - 1)); memmove(g_invGoneKey, g_invGoneKey + 1, sizeof(uint64_t) * (INV_GONE - 1)); g_invNGone--; }
    g_invGone[g_invNGone] = v; g_invGoneKey[g_invNGone++] = key;
}
static void invGoneDel(uint64_t v) {
    int i = invGoneAt(v);
    if (i < 0) return;
    memmove(g_invGone + i, g_invGone + i + 1, sizeof(uint64_t) * (size_t)(g_invNGone - i - 1));
    memmove(g_invGoneKey + i, g_invGoneKey + i + 1, sizeof(uint64_t) * (size_t)(g_invNGone - i - 1));
    g_invNGone--;
}
// what the scan looks for: the gone items if there are any, else every item seen in a slot
static int invTarget(uint64_t v) { return g_invNGone ? (v && v != ~0ull && invGoneAt(v) >= 0) : invIsKnown(v); }

// readable regions, cached (VirtualQuery is slow)
#define INV_RC 64
static struct { uintptr_t a, z; int ok; } g_invRc[INV_RC];
static int g_invRcNext;

static int invReadable(uintptr_t p, size_t n) {
    if (p < 0x10000 || p > 0x7FFFFFFEFFFFull || (p & 7)) return 0;
    for (int i = 0; i < INV_RC; i++)
        if (g_invRc[i].z && p >= g_invRc[i].a && p < g_invRc[i].z) return g_invRc[i].ok && p + n <= g_invRc[i].z;
    MEMORY_BASIC_INFORMATION mb;
    if (!VirtualQuery((LPCVOID)p, &mb, sizeof(mb))) return 0;
    int ok = mb.State == MEM_COMMIT && !(mb.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
             (mb.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY)) && mb.Type == MEM_PRIVATE;
    int i = g_invRcNext; g_invRcNext = (g_invRcNext + 1) % INV_RC;
    g_invRc[i].a = (uintptr_t)mb.BaseAddress; g_invRc[i].z = (uintptr_t)mb.BaseAddress + mb.RegionSize; g_invRc[i].ok = ok;
    return ok && p + n <= g_invRc[i].z;
}

static int invCopy(void* dst, uintptr_t src, size_t n) {
    if (!invReadable(src, n)) return 0;
    __try { memcpy(dst, (const void*)src, n); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return 1;
}

#define INV_DEPTH 4
typedef struct { uintptr_t p; uint16_t off[INV_DEPTH]; uint8_t n; uint8_t root; } InvNode;
#define INV_MAXNODE 40000
#define INV_SEEN (1 << 17)
static InvNode* g_invQ;
static uintptr_t* g_invSeen;
static const char* const g_invRootName[3] = { "EQ", "owner", "hub" };

static int invVisit(uintptr_t p) {
    unsigned i = (unsigned)((p >> 3) * 0x9E3779B97F4A7C15ull >> 47) & (INV_SEEN - 1);
    for (int k = 0; k < 64; k++, i = (i + 1) & (INV_SEEN - 1)) {
        if (g_invSeen[i] == p) return 0;
        if (!g_invSeen[i]) { g_invSeen[i] = p; return 1; }
    }
    return 0;
}

static void invPath(const InvNode* nd, char* buf, size_t n) {
    size_t len = 0;
    int r = _snprintf_s(buf, n, _TRUNCATE, "%s", g_invRootName[nd->root]);
    if (r > 0) len = (size_t)r;
    for (int i = 0; i < nd->n && len < n; i++) {
        r = _snprintf_s(buf + len, n - len, _TRUNCATE, " >+%X", nd->off[i]);
        if (r > 0) len += (size_t)r;
    }
}

static void invDump(uintptr_t at, const char* tag) {
    uint64_t q[16];
    if (!invCopy(q, at - 0x20, sizeof(q))) { dlog("INV     %s: not readable", tag); return; }
    for (int r = 0; r < 4; r++)
        dlog("INV     %s %+04X: %016llX %016llX %016llX %016llX", tag, r * 0x20 - 0x20,
             (unsigned long long)q[r * 4], (unsigned long long)q[r * 4 + 1], (unsigned long long)q[r * 4 + 2],
             (unsigned long long)q[r * 4 + 3]);
}

// on the mark key (this mod's thread)
static void invScan(uintptr_t eq) {
    if (!g_invScan || !eq) return;
    if (!g_invQ) g_invQ = (InvNode*)malloc(sizeof(InvNode) * INV_MAXNODE);
    if (!g_invSeen) g_invSeen = (uintptr_t*)malloc(sizeof(uintptr_t) * INV_SEEN);
    if (!g_invQ || !g_invSeen) return;
    memset(g_invSeen, 0, sizeof(uintptr_t) * INV_SEEN);
    memset(g_invRc, 0, sizeof(g_invRc));
    ULONGLONG t0 = GetTickCount64();
    uintptr_t owner = 0, hub = 0, ents = 0;
    uint32_t nent = 0;
    invCopy(&owner, eq + 8, 8);
    if (owner) invCopy(&hub, owner + 0x68, 8);
    invCopy(&ents, eq + 0x58, 8);
    invCopy(&nent, eq + 0x60, 4);
    uintptr_t entsEnd = ents + (uintptr_t)(nent > 64 ? 64 : nent) * 0x110;
    dlog("INV scan: looking for %s (%d); EQ %p, owner %p, hub %p", g_invNGone ? "the items that left the equipped list" : "the item numbers seen in the slots",
         g_invNGone ? g_invNGone : g_invNKnown, (void*)eq, (void*)owner, (void*)hub);
    int qh = 0, qt = 0, hits = 0, nodes = 0, conts = 0, logged = 0, dumps = 0;
    size_t bytes = 0;
    uintptr_t roots[3] = { eq, owner, hub };
    for (int r = 0; r < 3; r++) {
        if (!roots[r] || !invVisit(roots[r])) continue;
        InvNode* nd = &g_invQ[qt++]; memset(nd, 0, sizeof(*nd)); nd->p = roots[r]; nd->root = (uint8_t)r;
    }
    static uint64_t buf[0x400 / 8];
    static uint64_t cbuf[0x4000 / 8];
    while (qh < qt && nodes < INV_MAXNODE && bytes < 128u * 1024 * 1024) {
        InvNode nd = g_invQ[qh++];
        nodes++;
        size_t sz = nd.n == 0 ? 0x400 : 0x200;
        if (!invCopy(buf, nd.p, sz)) { if (!invCopy(buf, nd.p, sz = 0x80)) continue; }
        bytes += sz;
        for (size_t i = 0; i < sz / 8; i++) {
            uint64_t v = buf[i];
            if (invTarget(v) && !(nd.p + i * 8 >= ents && nd.p + i * 8 < entsEnd)) {
                hits++;
                if (logged++ < 100) {
                    char path[96]; invPath(&nd, path, sizeof(path));
                    dlog("INV hit: item no %llX at %s +%X (object %p)", (unsigned long long)v, path, (unsigned)(i * 8), (void*)nd.p);
                    if (dumps++ < 30) invDump(nd.p + i * 8, "around");
                }
            }
            if (v < 0x10000 || v > 0x7FFFFFFEFFFFull || (v & 7)) continue;
            // a container: {pointer, count, capacity}
            uint32_t cnt = i + 1 < sz / 8 ? (uint32_t)buf[i + 1] : 0, cap = i + 1 < sz / 8 ? (uint32_t)(buf[i + 1] >> 32) : 0;
            if (cnt >= 1 && cnt <= 8192 && cap >= cnt && cap <= 65536 && v != nd.p) {
                size_t span = (size_t)cnt * 0x200, done = 0;
                if (span > 4u * 1024 * 1024) span = 4u * 1024 * 1024;
                int chits = 0, big = cnt > 3000;
                conts++;
                while (done < span && chits < 200) {
                    size_t n = span - done < sizeof(cbuf) ? span - done : sizeof(cbuf);
                    if (!invCopy(cbuf, v + done, n)) break;
                    bytes += n;
                    for (size_t k = 0; k < n / 8; k++) {
                        uintptr_t at = v + done + k * 8;
                        if (!invTarget(cbuf[k]) || (at >= ents && at < entsEnd)) continue;
                        hits++; chits++;
                        if (big || logged++ >= 100) continue;
                        char path[96]; invPath(&nd, path, sizeof(path));
                        dlog("INV hit: item no %llX in a list at %s +%X (list %p, count %u, capacity %u) +%X",
                             (unsigned long long)cbuf[k], path, (unsigned)(i * 8), (void*)v, cnt, cap, (unsigned)(done + k * 8));
                        if (dumps++ < 30) invDump(at, "around");
                    }
                    done += n;
                }
                if (big && chits) {
                    char path[96]; invPath(&nd, path, sizeof(path));
                    dlog("INV big list at %s +%X (list %p, count %u, capacity %u): %d hits (not listed)", path, (unsigned)(i * 8), (void*)v, cnt, cap, chits);
                }
            }
            if (nd.n < INV_DEPTH && qt < INV_MAXNODE && invReadable(v, 0x80) && invVisit(v)) {
                InvNode* c = &g_invQ[qt++];
                *c = nd; c->p = v; c->off[c->n++] = (uint16_t)(i * 8);
            }
        }
    }
    dlog("INV scan done: %d hits, %d objects, %d lists, %llu KB read, %llu ms", hits, nodes, conts,
         (unsigned long long)(bytes / 1024), (unsigned long long)(GetTickCount64() - t0));
    char kl[512]; size_t len = 0;
    for (int i = 0; i < INV_KNOWN && len < sizeof(kl) - 20; i++) {
        if (!g_invKnown[i]) continue;
        int r = _snprintf_s(kl + len, sizeof(kl) - len, _TRUNCATE, "%s%llX", len ? " " : "", (unsigned long long)g_invKnown[i]);
        if (r > 0) len += (size_t)r;
    }
    dlog("INV known item numbers: %s", len ? kl : "-");
    len = 0;
    for (int i = 0; i < g_invNGone && len < sizeof(kl) - 40; i++) {
        int r = _snprintf_s(kl + len, sizeof(kl) - len, _TRUNCATE, "%s%llX (key %llX)", len ? ", " : "", (unsigned long long)g_invGone[i], (unsigned long long)g_invGoneKey[i]);
        if (r > 0) len += (size_t)r;
    }
    dlog("INV gone from the equipped list: %s", len ? kl : "-");
}

// ---- the equipped items and the inventory list (read only) ----------------------------
// [EQ+0xA0] +8 / +0x10: the equipped items, 0xD0 bytes each: an item record at +0, slot no (u16) at +0xC8
// (read from 0x1423E1FA0, which looks up a slot's item key there). Logged when one changes.
// [[[owner+0x218]+0x1B0]+0x190]: a list of 0x108-byte entries holding every item seen in the slots
// (count 167, capacity 210 in the 18:41 log): the inventory, probably. Dumped on the mark key.
#define EI_MAX 64
typedef struct { uint64_t no, key, cnt, x18; uint16_t slot; } EqItem;
static EqItem g_eiPrev[EI_MAX];
static int g_eiN = -1;

static int eiRead(uintptr_t eq, EqItem* out, uintptr_t* arrOut) {
    uintptr_t c = 0, p = 0; uint32_t n = 0;
    if (!invCopy(&c, eq + 0xA0, 8) || !c || !invCopy(&p, c + 8, 8) || !invCopy(&n, c + 0x10, 4)) return -1;
    if (!p || n > EI_MAX) return -1;
    if (arrOut) *arrOut = p;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t q[0xD0 / 8];
        if (!invCopy(q, p + (uintptr_t)i * 0xD0, sizeof(q))) return -1;
        out[i].no = q[0]; out[i].key = q[1]; out[i].cnt = q[2]; out[i].x18 = q[3];
        out[i].slot = (uint16_t)q[0xC8 / 8];
    }
    return (int)n;
}

static void eiLog(const EqItem* e, int i, const char* tag) {
    dlog("EQITEM %s %2d: slot no %5u | item no %016llX key %016llX count %016llX +18 %016llX", tag, i, e->slot,
         (unsigned long long)e->no, (unsigned long long)e->key, (unsigned long long)e->cnt, (unsigned long long)e->x18);
}

// every 50 ms (this mod's thread)
static void eiPoll(uintptr_t eq) {
    if (!g_invScan || !eq) return;
    static EqItem now[EI_MAX];
    uintptr_t arr = 0;
    memset(g_invRc, 0, sizeof(g_invRc));   // memory may have changed since the last look
    int n = eiRead(eq, now, &arr);
    if (n < 0) return;
    for (int i = 0; i < n; i++) { invKnow(now[i].no); invGoneDel(now[i].no); }
    if (g_eiN > 0) {
        for (int i = 0; i < g_eiN; i++) {
            int still = 0;
            for (int k = 0; k < n && !still; k++) still = now[k].no == g_eiPrev[i].no;
            if (!still && g_eiPrev[i].no && g_eiPrev[i].no != ~0ull) {
                invGoneAdd(g_eiPrev[i].no, g_eiPrev[i].key);
                dlog("EQITEM gone: item no %llX key %llX left slot %u", (unsigned long long)g_eiPrev[i].no, (unsigned long long)g_eiPrev[i].key, g_eiPrev[i].slot);
            }
        }
    }
    if (n != g_eiN) {
        dlog("EQITEM list: %d equipped items at %p (was %d)", n, (void*)arr, g_eiN);
        for (int i = 0; i < n; i++) eiLog(&now[i], i, "item");
    } else {
        for (int i = 0; i < n; i++) {
            if (!memcmp(&now[i], &g_eiPrev[i], sizeof(EqItem))) continue;
            eiLog(&g_eiPrev[i], i, "was ");
            eiLog(&now[i], i, "now ");
        }
    }
    memcpy(g_eiPrev, now, sizeof(EqItem) * (size_t)n);
    g_eiN = n;
}

// on the mark key: the container at [EQ+0xA0] and the whole entries of the weapon slots
// (0 left hand, 1 right hand, 13 two-handed; 22 / 23 hold the one-hand pair while the radial swaps)
static void eiDump(uintptr_t eq) {
    if (!g_invScan || !eq) return;
    memset(g_invRc, 0, sizeof(g_invRc));
    uintptr_t c = 0, p = 0; uint32_t n = 0;
    if (!invCopy(&c, eq + 0xA0, 8) || !c || !invCopy(&p, c + 8, 8) || !invCopy(&n, c + 0x10, 4) || !p || n > EI_MAX) {
        dlog("EQITEM dump: no container"); return;
    }
    uint64_t h[12];
    if (invCopy(h, c, sizeof(h)))
        dlog("EQITEM container %p: %016llX %016llX %016llX %016llX %016llX %016llX | %016llX %016llX %016llX %016llX %016llX %016llX",
             (void*)c, (unsigned long long)h[0], (unsigned long long)h[1], (unsigned long long)h[2], (unsigned long long)h[3],
             (unsigned long long)h[4], (unsigned long long)h[5], (unsigned long long)h[6], (unsigned long long)h[7],
             (unsigned long long)h[8], (unsigned long long)h[9], (unsigned long long)h[10], (unsigned long long)h[11]);
    for (uint32_t i = 0; i < n; i++) {
        uint64_t q[0xD0 / 8];
        if (!invCopy(q, p + (uintptr_t)i * 0xD0, sizeof(q))) continue;
        uint16_t slot = (uint16_t)q[0xC8 / 8];
        if (slot != 0 && slot != 1 && slot != 13 && slot != 22 && slot != 23) continue;
        for (int r = 0; r < 0xD0 / 8; r += 6) {
            char line[200]; size_t len = 0;
            for (int k = r; k < r + 6 && k < 0xD0 / 8; k++) {
                int w = _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " %016llX", (unsigned long long)q[k]);
                if (w > 0) len += (size_t)w;
            }
            dlog("EQITEM slot %2u (entry %2u) +%02X:%s", slot, i, r * 8, line);
        }
    }
}
