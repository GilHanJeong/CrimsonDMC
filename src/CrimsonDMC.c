// CrimsonDMC.asi "Crimson DMC" (formerly CrimsonStyleSwapper.asi and DamianeIdentity.asi):
// Kliff style swapper; the style switch is borrowed from Devil May Cry.
// Kliff (vanilla or the female Kliff of HoP) answers combat checks as Kliff,
// Damiane or Oongka, chosen in game (fists and every weapon alike).
// Game 2.07.03 (exe 1.0.0.4090, PE timestamp 6B2386B5) only.
//
// How it hooks: the game keeps its action-chart condition handlers in one
// table (type T at TABLE_RVA + (T - 0x83) * 8). We swap the table entries for a
// few types with our wrappers. No game code bytes are changed.
//
// Mode=0  observe: answers are never changed, only logged (CrimsonDMC.log)
// Mode=1  apply:   for Kliff, character checks, classindex and skill checks
//                  answer as the chosen style's character
//
// Style keys (default 1 / 2 / 3; only while the game has focus): Kliff / Damiane /
// Oongka. The style is for every check (fists and weapons).
// Settings page: with Crimson Mod Menu loaded, the keys and options are set in its
// menu (cmm_menu.h); the ini gives the defaults. Without it the ini keys work.
// Input (input.h): D-pad Left / Up / Right switch styles, DpadGameButton gives the
// game its D-pad (LB + Left / Up / Right); plain style keys are kept from the game and ElementKeys (4 5 6 7)
// reach it as 1 2 3. Only the game's import entries are redirected.
// StyleVoice: the style's own .wav voice on a style change (on / off).
// Pause key: switches all swapping off and on. Mark key: writes every distinct
// check seen in the last 4 s.
// SuspendWhen (ini): game conditions that pause the swap while they are true
// for Kliff, e.g. "holding an object". Format type:w1:w2:w3[:w4] as in the log.
// Crash recorder: if the game crashes in its own code, the log gets the
// exception and every check seen in the 4 s before it (changed answers marked).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <wchar.h>
#include <wctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <share.h>
#include <ctype.h>

#define CSS_VERSION    "0.7.5"
#define MOD_FILE       "CrimsonDMC"     // file names (asi, ini, log) and the ini section
#define MOD_NAME       "Crimson DMC"
#define PE_TIMESTAMP   0x6B2386B5u
#define TABLE_RVA      0x7115680u
#define FIRST_TYPE     0x83u
#define LAST_TYPE      0x28Fu

#define T_SHAREVALUE   235u
#define T_SKILLUSABLE  238u
#define T_CHARACTER    592u
#define T_KEYCHECK     234u   // key checks: only watched (PassWhenSeen), never changed

#define CHAR_KLIFF        1u
#define CHAR_DAMIAN       4u
#define CHAR_OONGKA       6u
#define CHAR_KLIFF_CLONE  1001367u
#define SHARE_CLASSINDEX  0x0B494C51u

// styles: whose answers Kliff gives
enum { ST_KLIFF = 0, ST_DAMIANE = 1, ST_OONGKA = 2, NSTYLE = 3 };
static const char* const g_styleName[NSTYLE] = { "Kliff", "Damiane", "Oongka" };
static const uint32_t g_styleChar[NSTYLE] = { CHAR_KLIFF, CHAR_DAMIAN, CHAR_OONGKA };
static int g_styleClass[NSTYLE] = { 1, 2, 3 };   // classindex; Oongka's 3 is from the charts (1..3 sets), ini OongkaClassIndex
static volatile int g_style = ST_DAMIANE;   // whose answers Kliff gives, for every chart

typedef uint8_t (__fastcall *CondFn)(void* ctx, void** pnode, void* a3, void* a4,
                                     uint8_t a5, void* a6, void* a7);
typedef uint8_t (__fastcall *CmpIntFn)(int actual, int expected, int op);

// ---- hooked types and their expected original handlers (RVAs) -------------
typedef struct { uint32_t type; uint32_t rva; CondFn orig; } HookDef;
static HookDef g_hooks[] = {
    { T_CHARACTER,   0x3E2600, 0 },   // character check (t592)
    { T_SHAREVALUE,  0x3C6840, 0 },   // CheckShareValue (classindex is one key)
    { T_SKILLUSABLE, 0x3C2440, 0 },   // skill usable
    { 412,           0x3D4F40, 0 },   // equip checks seen around the rapier switch
    { 413,           0x3D4FC0, 0 },
    { 414,           0x3D5110, 0 },
    { 467,           0x3D65A0, 0 },
    { 295,           0,        0 },   // equip slot filled? (RVA 0: the handler found in the table is taken)
    { T_KEYCHECK,    0,        0 },   // key checks: watched for PassWhenSeen, answers never changed
};
#define T_EQUIPPAIR    414u   // { 0x19E, weapon type, other hand type }
#define T_SLOTTYPE     413u   // { 0x19D, slot, weapon type, other hand type }
#define T_SLOTFILLED   295u   // { 0x127, slot }
#define HASH_ANY       0x3208FD35u   // "any"
#define NHOOK (sizeof(g_hooks) / sizeof(g_hooks[0]))
static int g_hookOff[NHOOK];   // 1 = left out (an optional watcher hook whose slot is not the game's)
#define CMPINT_RVA 0x27A71E0u

#define NTYPES (LAST_TYPE - FIRST_TYPE + 1)

static uintptr_t g_base;
static volatile int g_mode = 0; // 0 observe, 1 apply (the pause key flips it in game)
static int g_modeIni = 0;       // Mode from the ini; keys work only if it is 1
static volatile ULONGLONG g_lastKliff;   // when a check of Kliff's ran last (his charts run: in play)
static int g_crashRec = 1;      // 1 = crash recorder on
static int g_logAll = 0;        // 1 = also log checks of other actors
static int g_blackBox = 0;      // 1 = also record every other condition type (observe only)
static CondFn g_bbOrig[NTYPES];
static CondFn g_tableOrig[NTYPES];   // every type's original handler (for SuspendWhen probes)
static uintptr_t g_imageEnd;
static __declspec(thread) int t_inProbe;   // set while we call game code inside __try
static CmpIntFn g_cmpInt;
static char g_dir[MAX_PATH];
static FILE* g_log;
static CRITICAL_SECTION g_logCs;

static void dlog(const char* fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_logCs);
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_logCs);
}

// ---- safe node read ----------------------------------------------------------
static int readNode(void** pnode, uint32_t out[4]) {
    __try {
        const uint32_t* n = (const uint32_t*)*pnode;
        if (!n) return 0;
        out[0] = n[0]; out[1] = n[1]; out[2] = n[2]; out[3] = n[3];
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void* ownerOf(void* ctx) {
    __try { return *(void**)((uint8_t*)ctx + 8); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// ---- is the condition's owner Kliff? (asks the game's own t592 handler) ----
// one 64-bit word per slot: owner pointer | 1 if Kliff (pointers are 8-aligned),
// so a reader never pairs one owner with another owner's answer
typedef struct { volatile LONG64 ownerFlag; volatile ULONGLONG tick; } OwnerCache;
#define OC_SIZE 1024
static OwnerCache g_oc[OC_SIZE];

static int g_logDamian = 0;   // 1 = also record checks of the real Damiane (tag DAMIA)
static int g_logOongka = 0;   // 1 = also record checks of the real Oongka (tag OONGK)

// returns 1 = Kliff, 2 = real Damiane (LogDamiane=1), 3 = real Oongka (LogOongka=1), 0 = other
static int probeKliff(void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    CondFn orig = g_hooks[0].orig;
    uint32_t fake[8] = { T_CHARACTER, 0, CHAR_KLIFF, 0, 0, 0, 0, 0 };
    void* p = fake;
    if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return 1;
    fake[2] = CHAR_KLIFF_CLONE;
    if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return 1;
    if (g_logDamian) {
        fake[2] = CHAR_DAMIAN;
        if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return 2;
    }
    if (g_logOongka) {
        fake[2] = CHAR_OONGKA;
        if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return 3;
    }
    return 0;
}

static int isKliff(void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    void* owner = ownerOf(ctx);
    if (!owner) return 0;
    unsigned h = (unsigned)(((uintptr_t)owner >> 4) * 2654435761u) % OC_SIZE;
    ULONGLONG now = GetTickCount64();
    OwnerCache* c = &g_oc[h];
    LONG64 v = c->ownerFlag;
    if ((uintptr_t)(v & ~(LONG64)7) == (uintptr_t)owner && now - c->tick < 5000) return (int)(v & 3);
    int k = probeKliff(ctx, a3, a4, a5, a6, a7);
    c->tick = now;
    InterlockedExchange64(&c->ownerFlag, (LONG64)((uintptr_t)owner | (uintptr_t)k));
    return k;
}

// ---- lock-free table of distinct checks ------------------------------------
typedef struct {
    volatile LONG64 key;
    volatile LONG ready;
    volatile LONG logged;
    volatile LONG count;
    volatile ULONGLONG last;
    uint32_t type, kliff, w[4], orig, ans;
    uintptr_t node;   // node address: tells which loaded chart asked
    uint32_t style;   // style the answer was given for
} Seen;
#define SEEN_SIZE 65536
static Seen g_seen[SEEN_SIZE];
static volatile LONG g_seenFull;

static uint64_t mix64(uint64_t x) {
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL; x ^= x >> 33; return x | 1;
}

static void record(uint32_t type, int kliff, const uint32_t w[4], uint8_t orig, uint8_t ans, uintptr_t node,
                   uint32_t style) {
    if (!kliff && !g_logAll) return;
    uint64_t k = mix64(((uint64_t)type << 40) ^ ((uint64_t)kliff << 38) ^ ((uint64_t)orig << 36) ^ ((uint64_t)ans << 33)
                       ^ ((uint64_t)style << 30));
    k = mix64(k ^ (uint64_t)node);
    k = mix64(k ^ w[0]); k = mix64(k ^ w[1]); k = mix64(k ^ w[2]); k = mix64(k ^ w[3]);
    unsigned i = (unsigned)(k % SEEN_SIZE);
    for (int probe = 0; probe < 64; probe++, i = (i + 1) % SEEN_SIZE) {
        Seen* s = &g_seen[i];
        LONG64 cur = s->key;
        if (cur == (LONG64)k) {
            if (s->ready) { InterlockedIncrement(&s->count); s->last = GetTickCount64(); }
            return;
        }
        if (cur == 0 && InterlockedCompareExchange64(&s->key, (LONG64)k, 0) == 0) {
            s->type = type; s->kliff = (uint32_t)kliff;
            memcpy(s->w, w, sizeof(s->w)); s->orig = orig; s->ans = ans; s->node = node;
            s->style = style;
            s->count = 1; s->last = GetTickCount64();
            MemoryBarrier(); s->ready = 1;
            return;
        }
    }
    g_seenFull = 1;
}

static const char* charName(uint32_t k) {
    switch (k) {
    case CHAR_KLIFF: return "Kliff"; case CHAR_DAMIAN: return "Damian";
    case CHAR_OONGKA: return "Oongka"; case CHAR_KLIFF_CLONE: return "Kliff_Clone";
    default: return "?";
    }
}

static void describe(const Seen* s, char* buf, size_t n) {
    char extra[96] = "";
    if (s->type == T_CHARACTER) _snprintf_s(extra, sizeof(extra), _TRUNCATE, " char=%s", charName(s->w[2]));
    else if (s->type == T_SHAREVALUE) {
        float f; memcpy(&f, &s->w[2], 4);
        _snprintf_s(extra, sizeof(extra), _TRUNCATE, " key=%08X%s value=%g op=%u", s->w[1],
                    s->w[1] == SHARE_CLASSINDEX ? "(classindex)" : "", f, s->w[3] & 0xFF);
    } else if (s->type == T_SKILLUSABLE) _snprintf_s(extra, sizeof(extra), _TRUNCATE, " skill=%u arg=%u", s->w[1], s->w[2]);
    _snprintf_s(buf, n, _TRUNCATE, "t%u %s @%p | %08X %08X %08X %08X | orig=%u ans=%u%s%s%s x%ld",
                s->type, s->kliff == 1 ? "KLIFF" : s->kliff == 2 ? "DAMIA" : s->kliff == 3 ? "OONGK" : "other",
                (void*)s->node, s->w[0], s->w[1], s->w[2], s->w[3],
                s->orig, s->ans, extra, s->kliff == 1 ? " as " : "", s->kliff == 1 ? g_styleName[s->style % NSTYLE] : "",
                s->count);
}

// ---- Damiane's skills count as hers for Kliff ----------------------------------
// The game's skill-usable check (t238) is: skill-group gate (fn 0x5A2F00),
// then a blocked test (0x630C70), then the usable test with costs and cooldowns
// (0x252EB40). Kliff fails the group gate for Damiane's skills; we run the same
// check without that one gate, so cooldowns and costs still apply.
#include "damian_skills.h"
#define SKILLMGR_RVA  0x70AB1C8u
#define BLOCKED_RVA   0x630C70u
#define USABLE_RVA    0x252EB40u
typedef uint8_t (__fastcall *BlockedFn)(void* comp, uint16_t* idx);
typedef void* (__fastcall *UsableFn)(void* sys, void* out, uint16_t* idx, uint32_t arg,
                                     uint8_t b1, uint8_t b2, void* a7);
#include "oongka_skills.h"
static uint32_t g_extraSkills[NSTYLE][256];   // ini ExtraSkills (Damiane), OongkaExtraSkills
static int g_nExtra[NSTYLE];
static int g_skillGate = 1;
// ini OongkaForceSkills / DamianeForceSkills: always usable for Kliff in that style
// (counts as learned; no cooldown or cost check), e.g. the rocket pack's vertical boost
static uint32_t g_forceSkills[NSTYLE][64];
static int g_nForce[NSTYLE];
static int isForcedSkill(int style, uint32_t key) {
    for (int i = 0; i < g_nForce[style]; i++) if (g_forceSkills[style][i] == key) return 1;
    return 0;
}
// ini OongkaFakeEquip / OongkaFakeSlot: equipment the style counts as worn, e.g. Oongka's
// one-hand cannon, which his jijeongta (his cannon shot, Skill_Oongka_CloseShot) asks for.
// The game names equipment by Jenkins lookup3 hashes (hashlittle, seed 0xC5EDE).
static uint32_t g_fakeEquip[NSTYLE][16], g_fakeSlot[NSTYLE][16];
static int g_nFakeEquip[NSTYLE], g_nFakeSlot[NSTYLE];
// ini OongkaFakeInHand=1 also answers "a cannon is in hand" (t414). Off by default: that check picks
// the whole body's stance (stand, walk, run), so with no cannon in hand the stance looked wrong.
static int g_fakeInHand[NSTYLE];
// ...but while she fires, the cannon is "in hand": a usable answer for one of these skills
// (ini OongkaInHandSkills: 15062 cannon shot, 15072 its deep version, 10347 its elemental one)
// opens a window of OongkaInHandMs, so a second press fires again instead of putting it away
static uint32_t g_inHandSkills[NSTYLE][16];
static int g_nInHandSkills[NSTYLE], g_inHandMs[NSTYLE];
static volatile ULONGLONG g_inHandUntil[NSTYLE];
// ...unless Kliff wears a real cannon (ini OongkaRealCannonSlot, the ranged-weapon slot): then the
// game draws and loads it itself, and the fake "in hand" answer would skip that (no ammo, no
// second shot). The branchset asks "cannon in that slot?" all the time, so its true answer is fresh.
static uint32_t g_realSlot[NSTYLE][8];
static int g_nRealSlot[NSTYLE];
static volatile LONG g_realCannon[NSTYLE];
static int inList(const uint32_t* l, int n, uint32_t v) { for (int i = 0; i < n; i++) if (l[i] == v) return 1; return 0; }
#define ROT32(x, k) (((x) << (k)) | ((x) >> (32 - (k))))
static uint32_t gameHash(const char* s) {
    size_t len = strlen(s);
    const uint8_t* k = (const uint8_t*)s;
    uint32_t a, b, c;
    a = b = c = 0xdeadbeefu + (uint32_t)len + 0xC5EDEu;
    while (len > 12) {
        a += k[0] | (uint32_t)k[1] << 8 | (uint32_t)k[2] << 16 | (uint32_t)k[3] << 24;
        b += k[4] | (uint32_t)k[5] << 8 | (uint32_t)k[6] << 16 | (uint32_t)k[7] << 24;
        c += k[8] | (uint32_t)k[9] << 8 | (uint32_t)k[10] << 16 | (uint32_t)k[11] << 24;
        a -= c; a ^= ROT32(c, 4);  c += b; b -= a; b ^= ROT32(a, 6);  a += c; c -= b; c ^= ROT32(b, 8);  b += a;
        a -= c; a ^= ROT32(c, 16); c += b; b -= a; b ^= ROT32(a, 19); a += c; c -= b; c ^= ROT32(b, 4);  b += a;
        len -= 12; k += 12;
    }
    switch (len) {
    case 12: c += (uint32_t)k[11] << 24; /* fall through */
    case 11: c += (uint32_t)k[10] << 16; /* fall through */
    case 10: c += (uint32_t)k[9] << 8;   /* fall through */
    case 9:  c += k[8];                  /* fall through */
    case 8:  b += (uint32_t)k[7] << 24;  /* fall through */
    case 7:  b += (uint32_t)k[6] << 16;  /* fall through */
    case 6:  b += (uint32_t)k[5] << 8;   /* fall through */
    case 5:  b += k[4];                  /* fall through */
    case 4:  a += (uint32_t)k[3] << 24;  /* fall through */
    case 3:  a += (uint32_t)k[2] << 16;  /* fall through */
    case 2:  a += (uint32_t)k[1] << 8;   /* fall through */
    case 1:  a += k[0]; break;
    case 0:  return c;
    }
    c ^= b; c -= ROT32(b, 14); a ^= c; a -= ROT32(c, 11); b ^= a; b -= ROT32(a, 25);
    c ^= b; c -= ROT32(b, 16); a ^= c; a -= ROT32(c, 4);  b ^= a; b -= ROT32(a, 14);
    c ^= b; c -= ROT32(b, 24);
    return c;
}
// "onehandcannon, 0x431523EB": names are hashed, 0x... taken as a hash
static int readHashList(const char* ini, const char* key, const char* def, uint32_t* out, int max) {
    char list[1024], *ctxp = 0; int n = 0;
    GetPrivateProfileStringA(MOD_FILE, key, def, list, sizeof(list), ini);
    for (char* t = strtok_s(list, ", ", &ctxp); t && n < max; t = strtok_s(0, ", ", &ctxp)) {
        if (t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) out[n++] = (uint32_t)strtoul(t, 0, 16);
        else { for (char* p = t; *p; p++) *p = (char)tolower((unsigned char)*p); out[n++] = gameHash(t); }
    }
    return n;
}

// the style's movement skill -> Kliff's skill whose answer it takes
// (ini TraversalMap for Damiane, OongkaTraversalMap for Oongka)
static uint32_t g_travFrom[NSTYLE][64], g_travTo[NSTYLE][64];
static int g_nTrav[NSTYLE];
static uint32_t traversalFor(int style, uint32_t key) {
    for (int i = 0; i < g_nTrav[style]; i++) if (g_travFrom[style][i] == key) return g_travTo[style][i];
    return 0;
}

static int isStyleSkill(int style, uint32_t key) {
    if (!g_skillGate) return 0;
    if (style == ST_DAMIANE) {
        for (size_t i = 0; i < sizeof(g_damianSkills) / sizeof(g_damianSkills[0]); i++)
            if (g_damianSkills[i] == key) return 1;
    } else if (style == ST_OONGKA) {
        for (size_t i = 0; i < sizeof(g_oongkaSkills) / sizeof(g_oongkaSkills[0]); i++)
            if (g_oongkaSkills[i] == key) return 1;
    }
    for (int i = 0; i < g_nExtra[style]; i++) if (g_extraSkills[style][i] == key) return 1;
    return 0;
}

static int skillIndex(uint32_t key, uint16_t* idx) {
    uint8_t* mgr = *(uint8_t**)(g_base + SKILLMGR_RVA);
    if (!mgr || !*(uint32_t*)(mgr + 0x5C)) return 0;
    uint32_t n = *(uint32_t*)(mgr + 0x58);
    if (!n) return 0;
    uint8_t* b = *(uint8_t**)(mgr + 0x68) + (size_t)(key % n) * 256;
    uint32_t cnt = *(uint32_t*)b;
    for (uint32_t j = 0; j < cnt; j++) {
        if (*(uint32_t*)(b + 8 + j * 8) != key) continue;
        uint32_t ix = *(uint32_t*)(b + 0xC + j * 8);
        uint8_t* rec = *(uint8_t**)(*(uint8_t**)(mgr + 0x70) + (size_t)ix * 8);
        if (rec && *(uint32_t*)(rec + 4) == key) { *idx = *(uint16_t*)(rec + 8); return *idx != 0xFFFF; }
    }
    return 0;
}

static uint8_t skillUsableNoGroup(void* ctx, uint32_t key, uint32_t arg, void* a7, uint8_t fallback) {
    __try {
        uint8_t* comp = *(uint8_t**)((uint8_t*)ctx + 8);
        uint8_t* s = comp ? *(uint8_t**)(comp + 0x68) : 0;
        void* sys = s ? *(void**)(s + 0xF0) : 0;
        if (!sys) return fallback;
        uint16_t idx = 0xFFFF;
        if (!skillIndex(key, &idx)) return fallback;
        t_inProbe = 1;
        if (((BlockedFn)(g_base + BLOCKED_RVA))(comp, &idx)) { t_inProbe = 0; return 1; }
        uint32_t out[16] = { 0 };
        ((UsableFn)(g_base + USABLE_RVA))(sys, out, &idx, arg, 1, 1, a7);
        t_inProbe = 0;
        return out[0] != 0 ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { t_inProbe = 0; return fallback; }
}

// ---- SuspendWhen: pause the swap while one of these game conditions is true -----
typedef struct { uint32_t n[5]; } Probe;
static Probe g_suspend[16];
static int g_nSuspend;
static int g_suspDry = 0;         // 1 = only log which probes are true, never pause
static OwnerCache g_sc[OC_SIZE];
static volatile LONG g_suspNow;   // bit i set = SuspendWhen probe i+1 is true for Kliff

// every probe is asked; bit i = probe i+1 answered true
static unsigned probeList(const Probe* list, int n, void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    unsigned mask = 0;
    for (int i = 0; i < n; i++) {
        CondFn f = g_tableOrig[list[i].n[0] - FIRST_TYPE];
        if (!f) continue;
        uint32_t fake[8] = { list[i].n[0], list[i].n[1], list[i].n[2], list[i].n[3], list[i].n[4], 0, 0, 0 };
        void* p = fake;
        uint8_t r = 2;
        t_inProbe = 1;
        __try { r = f(ctx, &p, a3, a4, a5, a6, a7); } __except (EXCEPTION_EXECUTE_HANDLER) { r = 2; }
        t_inProbe = 0;
        if (r == 0) mask |= 1u << i;
    }
    return mask;
}

// cached per owner for 100 ms: holding an object changes fast, but not every frame.
// one 64-bit word per slot: owner pointer (below 2^48) | mask << 48
static unsigned suspendMask(void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    if (!g_nSuspend) return 0;
    void* owner = ownerOf(ctx);
    if (!owner) return 0;
    unsigned h = (unsigned)(((uintptr_t)owner >> 4) * 2654435761u) % OC_SIZE;
    ULONGLONG now = GetTickCount64();
    OwnerCache* c = &g_sc[h];
    uint64_t v = (uint64_t)c->ownerFlag;
    if ((v & 0xFFFFFFFFFFFFull) == (uint64_t)(uintptr_t)owner && now - c->tick < 100) return (unsigned)(v >> 48);
    unsigned m = probeList(g_suspend, g_nSuspend, ctx, a3, a4, a5, a6, a7);
    c->tick = now;
    InterlockedExchange64(&c->ownerFlag, (LONG64)(((uint64_t)(uintptr_t)owner & 0xFFFFFFFFFFFFull) | ((uint64_t)m << 48)));
    InterlockedExchange(&g_suspNow, (LONG)m);
    return m;
}

// ---- the game's own menus: a byte that is 1 in play and 0 with a menu open ---------
// While a menu is open, the D-pad and the keys reach the game as they are (input.h).
// Found 2026-12-22 (exe 4090) by comparing the exe's data with the menus open and closed: the
// byte at RVA 0x708B068 is 1 in play and 0 with the Start or View menu open (within 0.2 s).
// ini GameMenuFlag (0 = not used) and GameMenuPlay (its value in play). Read only.
static uint32_t g_menuFlagRva = 0x708B068u;
static int g_menuFlagPlay = 1;
static volatile LONG g_menuNow;          // 1 = a game menu is open (for the log)
// ini PassWhenSeen: key checks (t234) that run only on a game screen that uses the D-pad, e.g.
// while Kliff holds a book (found 2026-12-23: these three ran for Kliff only with a book open).
// While one of them ran in the last 300 ms, the D-pad and the keys reach the game as they are.
static Probe g_pass[16];
static int g_nPass;
static volatile ULONGLONG g_passTick;
static int gameScreenSeen(void) { return g_nPass && GetTickCount64() - g_passTick < 300; }
static int gameMenuOpen(void) {
    if (!g_menuFlagRva) return 0;
    __try { return *(volatile uint8_t*)(g_base + g_menuFlagRva) != (uint8_t)g_menuFlagPlay; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void readProbes(const char* ini, const char* key, const char* def, Probe* out, int* n, int max) {
    // type:w1:w2:w3[:w4], type in decimal, words in hex (as in the log)
    char list[1024]; char* ctxp = 0;
    GetPrivateProfileStringA(MOD_FILE, key, def, list, sizeof(list), ini);
    for (char* t = strtok_s(list, ", ;", &ctxp); t && *n < max; t = strtok_s(0, ", ;", &ctxp)) {
        Probe p = { { 0 } };
        char* q = t;
        p.n[0] = (uint32_t)strtoul(q, &q, 10);
        for (int k = 1; k < 5 && *q == ':'; k++) p.n[k] = (uint32_t)strtoul(q + 1, &q, 16);
        if (p.n[0] >= FIRST_TYPE && p.n[0] <= LAST_TYPE) out[(*n)++] = p;
    }
}

#include "invscan.h"
#include "eqwatch.h"
#include "equip.h"

// ---- the wrappers -------------------------------------------------------------
static uint8_t apply(int style, uint32_t type, const uint32_t w[4], uint8_t r, void* ctx, void** pnode,
                     void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    if (r > 1 || style == ST_KLIFF) return r;
    if (type == T_CHARACTER) {
        uint32_t c = w[2];
        if (w[1] == 0 && (c == CHAR_KLIFF || c == CHAR_DAMIAN || c == CHAR_OONGKA || c == CHAR_KLIFF_CLONE))
            return c == g_styleChar[style] ? 0 : 1;
    } else if (type == T_SHAREVALUE && w[1] == SHARE_CLASSINDEX) {
        float f; memcpy(&f, &w[2], 4);
        int op = (int)(w[3] & 0xFF);
        if (op <= 5) return g_cmpInt(g_styleClass[style], (int)f, op) ? 0 : 1;
    } else if (type == T_SKILLUSABLE && r == 1) {
        if (isForcedSkill(style, w[1])) return 0;
        // the style's movement skills: usable when Kliff's own version is (his learning, cooldown, cost)
        uint32_t mapped = traversalFor(style, w[1]);
        if (mapped) {
            uint32_t fake[8] = { w[0], mapped, w[2], w[3], 0, 0, 0, 0 };
            __try { memcpy(&fake[4], (const uint8_t*)*pnode + 16, 16); } __except (EXCEPTION_EXECUTE_HANDLER) { }
            void* p = fake;
            return g_hooks[2].orig(ctx, &p, a3, a4, a5, a6, a7);
        }
        if (isStyleSkill(style, w[1])) return skillUsableNoGroup(ctx, w[1], w[2], a7, r);
    } else if (r == 1 && type == T_EQUIPPAIR) {
        if (!g_realCannon[style] && (g_fakeInHand[style] || GetTickCount64() < g_inHandUntil[style]) && w[2] == HASH_ANY &&
            inList(g_fakeEquip[style], g_nFakeEquip[style], w[1])) return 0;
    } else if (r == 1 && type == T_SLOTTYPE) {
        if (inList(g_fakeSlot[style], g_nFakeSlot[style], w[1]) && inList(g_fakeEquip[style], g_nFakeEquip[style], w[2]))
            return 0;
    } else if (r == 1 && type == T_SLOTFILLED) {
        if (inList(g_fakeSlot[style], g_nFakeSlot[style], w[1])) return 0;
    }
    return r;
}

static uint8_t common(int hi, void* ctx, void** pnode, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    HookDef* h = &g_hooks[hi];
    uint8_t r = h->orig(ctx, pnode, a3, a4, a5, a6, a7);
    if (h->type == T_KEYCHECK) {   // watched only: is one of the PassWhenSeen checks running for Kliff?
        uint32_t k[4];
        if (!(g_nPass || g_blackBox) || !readNode(pnode, k)) return r;
        int hit = 0;
        for (int i = 0; i < g_nPass && !hit; i++)
            hit = k[1] == g_pass[i].n[1] && k[2] == g_pass[i].n[2] && k[3] == g_pass[i].n[3];
        if (!hit && !g_blackBox) return r;
        int kk = isKliff(ctx, a3, a4, a5, a6, a7);
        if (hit && kk == 1) g_passTick = GetTickCount64();
        if (g_blackBox) record(h->type, kk, k, r, r, (uintptr_t)*pnode, ST_KLIFF);
        return r;
    }
    uint32_t w[4];
    if (!readNode(pnode, w)) return r;
    // only the types we care about need the owner test
    int kl = isKliff(ctx, a3, a4, a5, a6, a7);
    uint8_t ans = r;
    int used = ST_KLIFF;
    if (kl == 1) {
        ULONGLONG now = GetTickCount64();
        g_lastKliff = now;
        if (g_eqWatch) { uintptr_t e = eqOf(ctx); if (e && e != g_eqSeen && isRealKliff(ctx, a3, a4, a5, a6, a7)) g_eqSeen = e; }   // diagnostic: the real Kliff's
        int style = g_style;
        // asked even with the swap off, so a dry run can watch the probes either way
        unsigned susp = g_nSuspend ? suspendMask(ctx, a3, a4, a5, a6, a7) : 0;
        if (g_mode == 1 && (!susp || g_suspDry)) {
            used = style;
            ans = apply(style, h->type, w, r, ctx, pnode, a3, a4, a5, a6, a7);
        }
        // a weapon set wanted after a style switch (TEST): asked here, on the game's thread
        if (g_eqWant >= 0 && g_mode == 1 && !susp && !gameMenuOpen() && !gameScreenSeen()) equipTick(ctx, a3, a4, a5, a6, a7);
    }
    // real cannon in the ranged slot? (the game's own answer, whatever the style)
    if (kl == 1 && h->type == T_SLOTTYPE && r <= 1 && w[3] == HASH_ANY) {
        for (int s = 1; s < NSTYLE; s++) {
            if (!inList(g_realSlot[s], g_nRealSlot[s], w[1]) || !inList(g_fakeEquip[s], g_nFakeEquip[s], w[2])) continue;
            LONG now = r == 0;
            if (InterlockedExchange(&g_realCannon[s], now) != now) {
                if (now) g_inHandUntil[s] = 0;
                dlog("real cannon in the ranged slot: %s (%s style %s)", now ? "yes" : "no", g_styleName[s],
                     now ? "lets the game draw and load it" : "fakes it in hand while firing");
            }
        }
    }
    if (used != ST_KLIFF && !g_realCannon[used] && h->type == T_SKILLUSABLE && ans == 0 && g_nInHandSkills[used] &&
        inList(g_inHandSkills[used], g_nInHandSkills[used], w[1]))
        g_inHandUntil[used] = GetTickCount64() + (ULONGLONG)g_inHandMs[used];
    record(h->type, kl, w, r, ans, (uintptr_t)*pnode, (uint32_t)used);
    return ans;
}

#define WRAP(i) static uint8_t __fastcall wrap##i(void* c, void** p, void* a3, void* a4, uint8_t a5, void* a6, void* a7) \
    { return common(i, c, p, a3, a4, a5, a6, a7); }
WRAP(0) WRAP(1) WRAP(2) WRAP(3) WRAP(4) WRAP(5) WRAP(6) WRAP(7) WRAP(8)
static CondFn g_wraps[] = { wrap0, wrap1, wrap2, wrap3, wrap4, wrap5, wrap6, wrap7, wrap8 };

// ---- black box: every other condition type, observe only -----------------------
static uint8_t bbCommon(int i, void* ctx, void** pnode, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    uint8_t r = g_bbOrig[i](ctx, pnode, a3, a4, a5, a6, a7);
    uint32_t w[4];
    if (readNode(pnode, w)) {
        int kl = isKliff(ctx, a3, a4, a5, a6, a7);
        if (kl || g_logAll) record(FIRST_TYPE + (uint32_t)i, kl, w, r, r, (uintptr_t)*pnode, ST_KLIFF);
    }
    return r;
}
#define BBW(i) static uint8_t __fastcall bb##i(void* c, void** p, void* a3, void* a4, uint8_t a5, void* a6, void* a7) \
    { return bbCommon(i, c, p, a3, a4, a5, a6, a7); }
#include "bbwraps.h"

static int isKeyType(uint32_t t) {
    for (size_t i = 0; i < NHOOK; i++) if (g_hooks[i].type == t) return 1;
    return 0;
}

// ---- setup ---------------------------------------------------------------------
static int readIniInt(const char* ini, const char* key, int def) {
    char buf[64];
    GetPrivateProfileStringA(MOD_FILE, key, "", buf, sizeof(buf), ini);
    if (!buf[0]) return def;
    return (int)strtol(buf, 0, 0);
}

static int install(void) {
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)g_base;
    IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(g_base + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != PE_TIMESTAMP) {
        dlog("STOP: game exe timestamp %08X, this build is for %08X (2.07.03). Nothing hooked.",
             nt->FileHeader.TimeDateStamp, PE_TIMESTAMP);
        return 0;
    }
    void** table = (void**)(g_base + TABLE_RVA);
    // wait until the game has filled its table
    for (int tries = 0; tries < 3000; tries++) {   // up to 10 minutes
        if (table[T_SHAREVALUE - FIRST_TYPE] == (void*)(g_base + 0x3C6840)) break;
        Sleep(200);
    }
    for (size_t i = 0; i < NHOOK; i++) {
        void* have = table[g_hooks[i].type - FIRST_TYPE];
        if (!g_hooks[i].rva) {
            // no expected RVA: take the game's handler if it lies in the game's code
            uintptr_t rva = (uintptr_t)have - g_base;
            if (!have || rva < 0x1000 || rva >= 0x57F9000) {
                if (g_hooks[i].type == T_KEYCHECK) {   // only a watcher: go on without it
                    dlog("note: table entry t%u is %p, not in the game's code: PassWhenSeen off", g_hooks[i].type, have);
                    g_hookOff[i] = 1; g_nPass = 0;
                    continue;
                }
                dlog("STOP: table entry t%u is %p, not in the game's code. Nothing hooked.", g_hooks[i].type, have);
                return 0;
            }
            g_hooks[i].rva = (uint32_t)rva;
        }
        void* want = (void*)(g_base + g_hooks[i].rva);
        if (have != want) {
            dlog("STOP: table entry t%u is %p, expected %p (another mod hooked it, or a different game build). Nothing hooked.",
                 g_hooks[i].type, have, want);
            return 0;
        }
    }
    g_cmpInt = (CmpIntFn)(g_base + CMPINT_RVA);
    for (uint32_t t = FIRST_TYPE; t <= LAST_TYPE; t++) g_tableOrig[t - FIRST_TYPE] = (CondFn)table[t - FIRST_TYPE];
    for (int i = 0; i < g_nSuspend; i++) {
        const uint32_t* n = g_suspend[i].n;
        dlog("SuspendWhen %d: t%u | %08X %08X %08X %08X%s", i + 1, n[0], n[1], n[2], n[3], n[4],
             g_tableOrig[n[0] - FIRST_TYPE] ? "" : "  (no handler for this type: ignored)");
    }
    for (size_t i = 0; i < NHOOK; i++) if (!g_hookOff[i]) g_hooks[i].orig = (CondFn)(g_base + g_hooks[i].rva);
    // probe is used by every wrapper, so the t592 original must be set first (done above)
    for (size_t i = 0; i < NHOOK; i++) {
        if (g_hookOff[i]) continue;
        void** slot = &table[g_hooks[i].type - FIRST_TYPE];
        DWORD old;
        BOOL prot = VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
        InterlockedExchangePointer(slot, (void*)g_wraps[i]);
        if (prot) VirtualProtect(slot, sizeof(void*), old, &old);
        dlog("hooked t%u (handler RVA 0x%X)", g_hooks[i].type, g_hooks[i].rva);
    }
    if (g_blackBox) {
        int n = 0;
        for (uint32_t t = FIRST_TYPE; t <= LAST_TYPE; t++) {
            if (isKeyType(t)) continue;
            void** slot = &table[t - FIRST_TYPE];
            if (!*slot) continue;
            g_bbOrig[t - FIRST_TYPE] = (CondFn)*slot;
            DWORD old;
            BOOL prot = VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
            InterlockedExchangePointer(slot, (void*)g_bbWraps[t - FIRST_TYPE]);
            if (prot) VirtualProtect(slot, sizeof(void*), old, &old);
            n++;
        }
        dlog("black box: %d more condition types recorded (observe only, answers unchanged)", n);
    }
    return 1;
}

static int byType(const void* a, const void* b) {
    const Seen* x = &g_seen[*(const int*)a]; const Seen* y = &g_seen[*(const int*)b];
    if (x->type != y->type) return x->type < y->type ? -1 : 1;
    return x->w[2] < y->w[2] ? -1 : x->w[2] > y->w[2];
}

static int g_recent[SEEN_SIZE];
static void dumpRecent(const char* label) {
    ULONGLONG now = GetTickCount64();
    int n = 0, changed = 0;
    for (int i = 0; i < SEEN_SIZE; i++)
        if (g_seen[i].ready && now - g_seen[i].last <= 4000) {
            g_recent[n++] = i;
            if (g_seen[i].orig != g_seen[i].ans) changed++;
        }
    qsort(g_recent, n, sizeof(int), byType);
    dlog("===== %s: %d distinct checks in the last 4 s, %d with a changed answer =====", label, n, changed);
    char buf[256];
    for (int j = 0; j < n; j++) {
        const Seen* s = &g_seen[g_recent[j]];
        describe(s, buf, sizeof(buf));
        dlog("  %s%s", buf, s->orig != s->ans ? "   <== changed" : "");
    }
    dlog("===== %s end =====", label);
}

// ---- crash recorder ---------------------------------------------------------------
// First-chance exceptions in the game's own code: log them with what we answered in
// the last 4 s. In another module (another mod, a driver, Windows): one line with the module
// name, up to 5 (many are handled there and are harmless). Never handles anything; the game's
// crash reporter still runs.
static volatile LONG g_crashes, g_otherCrashes;
static HMODULE g_selfMod;

static void crashOther(EXCEPTION_RECORD* er, uintptr_t at) {
    HMODULE m = 0;
    char path[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &m) && m == g_selfMod)
        return;   // our own reads of memory that may be gone are guarded
    if (InterlockedIncrement(&g_otherCrashes) > 5) return;
    if (m) GetModuleFileNameA(m, path, MAX_PATH);
    const char* n = strrchr(path, '\\');
    n = n ? n + 1 : (path[0] ? path : "no module");
    char acc[64] = "";
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        _snprintf_s(acc, sizeof(acc), _TRUNCATE, ", %s of %p", er->ExceptionInformation[0] == 1 ? "write" :
                    er->ExceptionInformation[0] == 8 ? "execute" : "read", (void*)er->ExceptionInformation[1]);
    dlog("EXCEPTION %08X in %s+0x%llX%s, thread %lu (outside the game's code: often handled there; if the game closes now, look at %s)",
         er->ExceptionCode, n, (unsigned long long)(m ? at - (uintptr_t)m : at), acc, GetCurrentThreadId(), n);
}

static LONG CALLBACK crashRecorder(PEXCEPTION_POINTERS ep) {
    EXCEPTION_RECORD* er = ep->ExceptionRecord;
    DWORD code = er->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_PRIV_INSTRUCTION)
        return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t at = (uintptr_t)er->ExceptionAddress;
    if (t_inProbe) return EXCEPTION_CONTINUE_SEARCH;
    if (at < g_base || at >= g_imageEnd) { crashOther(er, at); return EXCEPTION_CONTINUE_SEARCH; }
    LONG no = InterlockedIncrement(&g_crashes);
    if (no > 3) return EXCEPTION_CONTINUE_SEARCH;
    const CONTEXT* c = ep->ContextRecord;
    dlog("EXCEPTION %08X at game+0x%llX, thread %lu (if the game closes now, this is the crash)",
         code, (unsigned long long)(at - g_base), GetCurrentThreadId());
    if (code == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        dlog("  %s of %p", er->ExceptionInformation[0] == 1 ? "write" : er->ExceptionInformation[0] == 8 ? "execute" : "read",
             (void*)er->ExceptionInformation[1]);
    dlog("  rax=%llX rbx=%llX rcx=%llX rdx=%llX rsi=%llX rdi=%llX rbp=%llX rsp=%llX",
         c->Rax, c->Rbx, c->Rcx, c->Rdx, c->Rsi, c->Rdi, c->Rbp, c->Rsp);
    dlog("  r8=%llX r9=%llX r10=%llX r11=%llX r12=%llX r13=%llX r14=%llX r15=%llX",
         c->R8, c->R9, c->R10, c->R11, c->R12, c->R13, c->R14, c->R15);
    dlog("  swap: Mode=%d, style %s, SuspendWhen true mask 0x%lX%s", g_mode,
         g_styleName[g_style], g_suspNow, g_suspDry ? " (dry run)" : "");
    char label[32];
    _snprintf_s(label, sizeof(label), _TRUNCATE, "CRASH %ld", no);
    dumpRecent(label);
    return EXCEPTION_CONTINUE_SEARCH;
}

static int gameHasFocus(void) {
    DWORD pid = 0;
    HWND w = GetForegroundWindow();
    if (w) GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId();
}

// ---- keys: "Ctrl+1", "Ctrl+Shift+F2", "Alt+Num5", "0x78", "None" -------------------
typedef struct { int vk, mods, was; char name[40]; } HotKey;   // mods: 1 Ctrl, 2 Shift, 4 Alt
enum { K_STYLE0, K_STYLE1, K_STYLE2, K_PAUSE, K_MARK, NKEY };   // K_STYLE0 + style
static HotKey g_keys[NKEY];
static const char* const g_keyIni[NKEY] = { "KliffKey", "DamianeKey", "OongkaKey", "PauseKey", "MarkKey" };
static const char* const g_keyDef[NKEY] = { "1", "2", "3", "Ctrl+0", "None" };
static char g_keyText[NKEY][64];   // as written in the ini (the settings page's defaults)

// our names and Crimson Mod Menu's (Numpad5, Backtick, Semicolon...)
static int vkFromName(const char* t) {
    static const struct { const char* n; int vk; } names[] = {
        { "Insert", VK_INSERT }, { "Delete", VK_DELETE }, { "Home", VK_HOME }, { "End", VK_END },
        { "PageUp", VK_PRIOR }, { "PageDown", VK_NEXT }, { "Pause", VK_PAUSE }, { "ScrollLock", VK_SCROLL },
        { "Space", VK_SPACE }, { "Tab", VK_TAB }, { "Enter", VK_RETURN }, { "Backspace", VK_BACK },
        { "Up", VK_UP }, { "Down", VK_DOWN }, { "Left", VK_LEFT }, { "Right", VK_RIGHT },
        { "Minus", VK_OEM_MINUS }, { "Equals", VK_OEM_PLUS }, { "Plus", VK_OEM_PLUS }, { "Backquote", VK_OEM_3 },
        { "Backtick", VK_OEM_3 }, { "Comma", VK_OEM_COMMA }, { "Period", VK_OEM_PERIOD }, { "Slash", VK_OEM_2 },
        { "Semicolon", VK_OEM_1 }, { "Quote", VK_OEM_7 }, { "LeftBracket", VK_OEM_4 }, { "RightBracket", VK_OEM_6 },
        { "Backslash", VK_OEM_5 }, { "CapsLock", VK_CAPITAL }, { "Escape", VK_ESCAPE }, { "Esc", VK_ESCAPE },
        { "NumpadMultiply", VK_MULTIPLY }, { "NumpadAdd", VK_ADD }, { "NumpadSubtract", VK_SUBTRACT },
        { "NumpadDecimal", VK_DECIMAL }, { "NumpadDivide", VK_DIVIDE }, { "Apps", VK_APPS },
    };
    size_t n = strlen(t);
    if (n == 1) {
        char c = (char)toupper((unsigned char)t[0]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    if ((t[0] == 'F' || t[0] == 'f') && (n == 2 || n == 3) && isdigit((unsigned char)t[1]) &&
        (n == 2 || isdigit((unsigned char)t[2]))) {
        int f = atoi(t + 1);
        if (f >= 1 && f <= 24) return VK_F1 + f - 1;
    }
    if (n == 4 && !_strnicmp(t, "Num", 3) && isdigit((unsigned char)t[3])) return VK_NUMPAD0 + (t[3] - '0');
    if (n == 7 && !_strnicmp(t, "Numpad", 6) && isdigit((unsigned char)t[6])) return VK_NUMPAD0 + (t[6] - '0');
    if (n > 2 && !_strnicmp(t, "0x", 2)) { int v = (int)strtol(t, 0, 16); return v > 0 && v < 256 ? v : 0; }
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) if (!_stricmp(t, names[i].n)) return names[i].vk;
    return 0;
}

// 0 = not a key the parser knows; "None" or empty = no key (returns 1 with vk 0)
static int parseKey(const char* text, HotKey* k) {
    char buf[64]; char* ctx = 0;
    k->vk = 0; k->mods = 0; k->was = 0;
    strcpy_s(k->name, sizeof(k->name), "None");
    strncpy_s(buf, sizeof(buf), text, _TRUNCATE);
    for (char* t = strtok_s(buf, "+", &ctx); t; t = strtok_s(0, "+", &ctx)) {
        while (*t == ' ' || *t == '\t') t++;
        char* e = t + strlen(t);
        while (e > t && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
        if (!*t) continue;
        if (!_stricmp(t, "Ctrl") || !_stricmp(t, "Control")) k->mods |= 1;
        else if (!_stricmp(t, "Shift")) k->mods |= 2;
        else if (!_stricmp(t, "Alt")) k->mods |= 4;
        else if (!_stricmp(t, "None") || !_stricmp(t, "Off")) { k->vk = 0; k->mods = 0; return 1; }
        else if (k->vk || !(k->vk = vkFromName(t))) { k->vk = 0; k->mods = 0; return 0; }
    }
    if (!k->vk) { k->mods = 0; return 1; }
    strncpy_s(k->name, sizeof(k->name), text, _TRUNCATE);
    return 1;
}

static int modsDown(void) {
    return ((GetAsyncKeyState(VK_CONTROL) & 0x8000) ? 1 : 0) | ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 2 : 0) |
           ((GetAsyncKeyState(VK_MENU) & 0x8000) ? 4 : 0);
}

// true once per press, and only while exactly the key's modifiers are held
static int keyPressed(HotKey* k, int mods) {
    if (!k->vk) return 0;
    int down = (GetAsyncKeyState(k->vk) & 0x8000) != 0;
    int edge = down && !k->was && mods == k->mods;
    k->was = down;
    return edge;
}

// ---- styles: ini, saved choice, beeps -------------------------------------------------
#define SEC MOD_FILE
static char g_savedIni[MAX_PATH];
static int g_remember = 1;

static int parseStyle(const char* s, int def) {
    while (*s == ' ') s++;
    if (!_strnicmp(s, "Kliff", 5) || !_strnicmp(s, "Cliff", 5) || !strcmp(s, "0")) return ST_KLIFF;
    if (!_strnicmp(s, "Damian", 6) || !strcmp(s, "1")) return ST_DAMIANE;
    if (!_strnicmp(s, "Oongka", 6) || !strcmp(s, "2")) return ST_OONGKA;
    return def;
}

static void saveStyles(void) {
    if (!g_remember) return;
    WritePrivateProfileStringA("Saved", "Style", g_styleName[g_style], g_savedIni);
}

// ---- the style voice on a style change -------------------------------------------
// StyleVoice=1 plays the style's .wav (and Switch, on a weapon switch). Two voice sets (VoiceSet, or the menu): Fast and DMC (the
// same voice with a long reverb tail). Files: KliffWav, DamianeWav, OongkaWav (Fast) and
// KliffWavDMC, DamianeWavDMC, OongkaWavDMC (DMC); SwitchWav, SwitchWavDMC: paths next to the ASI or full paths.
// A DMC file that is missing falls back to the Fast one. VoiceVolume (0..100) scales 16-bit files.
enum { VS_FAST, VS_DMC, NVSET };
static const char* const g_vsetName[NVSET] = { "Fast", "DMC" };
enum { SND_SWITCH = NSTYLE, NSOUND };   // the sounds: one per style, then Switch
static const char* const g_soundName[NSOUND] = { "Kliff", "Damiane", "Oongka", "Switch" };
static int g_voiceOn = 1;
static volatile LONG g_voiceSet = VS_DMC;
static char g_wav[NVSET][NSOUND][MAX_PATH];
static volatile LONG g_voiceVol = 100;
static volatile ULONGLONG g_previewAt;   // the menu changed the set or the volume: play a sample then

// the .wav files are read once into memory (worker thread only). A 16-bit PCM file plays at
// VoiceVolume: a scaled copy is played, as PlaySound has no volume of its own (a mixer volume
// would turn the whole game down). Other formats play at full volume.
static BYTE* g_wavData[NVSET][NSOUND];
static DWORD g_wavLen[NVSET][NSOUND], g_wavPcm[NVSET][NSOUND], g_wavPcmLen[NVSET][NSOUND];
static int g_wavTried[NVSET][NSOUND];
static BYTE* g_playBuf;
static DWORD g_playCap;

static int voiceSetIndex(const char* t) {
    for (int i = 0; i < NVSET; i++) if (!_stricmp(t, g_vsetName[i])) return i;
    return -1;
}

static void wavLoad(int vs, int s) {
    if (g_wavTried[vs][s] || !g_wav[vs][s][0]) return;
    g_wavTried[vs][s] = 1;
    HANDLE f = CreateFileA(g_wav[vs][s], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { dlog("note: no sound file %s (error %lu)", g_wav[vs][s], GetLastError()); return; }
    LARGE_INTEGER sz;
    DWORD got = 0, rate = 0;
    BYTE* d = 0;
    if (GetFileSizeEx(f, &sz) && sz.QuadPart > 44 && sz.QuadPart < 16 * 1024 * 1024 &&
        (d = (BYTE*)malloc((size_t)sz.QuadPart)) != NULL &&
        ReadFile(f, d, (DWORD)sz.QuadPart, &got, NULL) && got == (DWORD)sz.QuadPart &&
        !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WAVE", 4)) {
        int pcm16 = 0;
        for (DWORD at = 12; at + 8 <= got;) {
            DWORD len = *(DWORD*)(d + at + 4);
            if (!memcmp(d + at, "fmt ", 4) && len >= 16 && at + 24 <= got) {
                pcm16 = *(WORD*)(d + at + 8) == 1 && *(WORD*)(d + at + 22) == 16;
                rate = *(DWORD*)(d + at + 16);
            } else if (!memcmp(d + at, "data", 4)) {
                DWORD n = got - at - 8 < len ? got - at - 8 : len;
                if (pcm16) { g_wavPcm[vs][s] = at + 8; g_wavPcmLen[vs][s] = n & ~1u; }
                break;
            }
            if (len > got) break;
            at += 8 + len + (len & 1);
        }
        g_wavData[vs][s] = d; g_wavLen[vs][s] = got; d = 0;
        dlog("sound %s %s: %s (%s, %lu ms)", g_vsetName[vs], g_soundName[s], g_wav[vs][s],
             g_wavPcmLen[vs][s] ? "16-bit, follows the volume" : "full volume",
             rate ? (unsigned long)((unsigned long long)g_wavPcmLen[vs][s] * 1000 / rate) : 0ul);
    } else dlog("note: %s is not a .wav file this mod can read", g_wav[vs][s]);
    free(d);
    CloseHandle(f);
}

// 1 = played (or volume 0), 0 = no file. A missing DMC file falls back to the Fast one.
static int wavPlay(int vs, int s) {
    if (vs < 0 || vs >= NVSET) vs = VS_FAST;
    wavLoad(vs, s);
    if (!g_wavData[vs][s] && vs != VS_FAST) { vs = VS_FAST; wavLoad(vs, s); }
    if (!g_wavData[vs][s]) return 0;
    int vol = g_voiceVol < 0 ? 0 : g_voiceVol > 100 ? 100 : (int)g_voiceVol;
    if (!vol) return 1;
    if (g_playBuf) PlaySoundA(NULL, NULL, 0);   // stop the last one before its buffer changes
    if (g_playCap < g_wavLen[vs][s]) {
        BYTE* nb = (BYTE*)realloc(g_playBuf, g_wavLen[vs][s]);
        if (!nb) return 0;
        g_playBuf = nb; g_playCap = g_wavLen[vs][s];
    }
    memcpy(g_playBuf, g_wavData[vs][s], g_wavLen[vs][s]);
    if (g_wavPcmLen[vs][s] && vol < 100) {
        short* p = (short*)(g_playBuf + g_wavPcm[vs][s]);
        for (DWORD i = 0, n = g_wavPcmLen[vs][s] / 2; i < n; i++) p[i] = (short)(p[i] * vol / 100);
    }
    if (PlaySoundA((LPCSTR)g_playBuf, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT)) return 1;
    dlog("note: could not play %s", g_wav[vs][s]);
    return 0;
}

static void styleSound(int style) {
    if (g_voiceOn) wavPlay((int)g_voiceSet, style);
}

static void switchSound(void) {
    if (g_voiceOn) wavPlay((int)g_voiceSet, SND_SWITCH);
}

// worker: a sample of the chosen set at the chosen volume, 0.3 s after the menu's last change
static void voicePreview(void) {
    ULONGLONG at = g_previewAt;
    if (!at || GetTickCount64() < at) return;
    g_previewAt = 0;
    wavPlay((int)g_voiceSet, g_style);
}

#include "input.h"
#include "cmm_menu.h"

static void setStyle(int s, const char* via) {
    // the current style's key again: the other weapon set (one-handed <-> two-handed), with the Switch voice
    if (s == g_style && g_mode == 1 && equipSwitchRequest(s)) {
        dlog("WEAPON SWITCH: %s style key again (%s)", g_styleName[s], via);
        switchSound();
        return;
    }
    g_style = s; saveStyles();
    equipRequest(s);
    dlog("STYLE: %s%s (%s)", g_styleName[s], g_mode == 1 ? "" : " (the swap is paused)", via);
    styleSound(s);
    cmmStyleNotice(s);
}

static void setMode(int on, const char* via) {
    g_mode = on ? 1 : 0;
    dlog("PAUSE KEY: Mode=%d (%s) (%s)", g_mode,
         g_mode == 1 ? "on: the styles apply again" : "paused: Kliff is Kliff, no answer is changed", via);
    cmmModeNotice(g_mode == 1);
}

// "1" -> '1'; keys with Ctrl / Shift / Alt, "None" and unknown names -> 0
static BYTE plainVk(const char* text) {
    HotKey k;
    if (!text || !text[0] || !parseKey(text, &k) || k.mods) return 0;
    return (BYTE)(k.vk > 0 && k.vk < 255 ? k.vk : 0);
}

// the key tables of input.h, from the menu's keys (or the ini's without the menu)
static void updateKeys(void) {
    BYTE style[NSTYLE], elem[NELEM];
    EnterCriticalSection(&g_setCs);
    for (int s = 0; s < NSTYLE; s++) style[s] = plainVk(g_cmmKeys ? g_kbBind[A_STYLE0 + s] : g_keys[K_STYLE0 + s].name);
    for (int e = 0; e < NELEM; e++) elem[e] = g_remapOn ? plainVk(g_elemKey[e]) : 0;
    LeaveCriticalSection(&g_setCs);
    inputSetKeys(style, elem);
}

static DWORD WINAPI worker(LPVOID unused) {
    (void)unused;
    Sleep(2000);
    if (!install()) return 0;
    dlog("READY: Mode=%d (%s). Style %s. Movement pairs: Damiane %d, Oongka %d. Black box %s.", g_mode,
         g_mode == 1 ? "apply" : "observe only, no answer is changed", g_styleName[g_style],
         g_nTrav[ST_DAMIANE], g_nTrav[ST_OONGKA], g_blackBox ? "on" : "off");
    if (g_crashRec) AddVectoredExceptionHandler(1, crashRecorder);
    if (g_modeIni == 1) inputInstall();
    for (int vs = 0; vs < NVSET; vs++)   // read the .wav files now (the menu may pick the other set later)
        for (int s = 0; s < NSOUND; s++) wavLoad(vs, s);
    int marks = 0, warnedFull = 0;
    LONG suspLogged = 0;
    ULONGLONG lastPause = 0;
    int cmmTries = 0, cmmDone = 0, liveLogged = -1, liveLogs = 0;
    ULONGLONG started = GetTickCount64();
    int inputReported = 0;
    char buf[256];
    for (;;) {
        Sleep(50);
        if (g_eqWatch) eqPoll();
        equipWatchdog();
        voicePreview();
        {
            LONG n = InterlockedExchange(&g_eqNotice, 0);   // a weapon switch done (or not)
            if (n) cmmWeaponNotice((int)n);
        }
        // Crimson Mod Menu: look for it once a second for the first minute
        if (!cmmDone && cmmTries++ % 20 == 0) {
            int r = cmmAttach();
            if (r) cmmDone = 1;
            else if (cmmTries > 20 * 60) { cmmDone = 1; dlog("no Crimson Mod Menu found: the ini keys and options are used"); }
        }
        InterlockedExchange(&g_hostBusy, cmmBusy());
        if (InterlockedExchange(&g_keysDirty, 0)) updateKeys();
        int mods = modsDown();
        int pressed[NKEY];
        for (int i = 0; i < NKEY; i++) pressed[i] = keyPressed(&g_keys[i], mods);
        if (pressed[K_MARK]) {
            char label[32];
            _snprintf_s(label, sizeof(label), _TRUNCATE, "MARK %d", ++marks);
            dumpRecent(label);
            if (g_eqWatch) eqMark(label);
        }
        // from the menu, its hotkeys and the D-pad (taken even when unused, so nothing fires late)
        LONG act = InterlockedExchange(&g_action, 0);
        LONG want = InterlockedExchange(&g_wantMode, -1);
        const char* via = (act & PAD_ACT) ? "D-pad" : "menu";
        act &= ~PAD_ACT;
        if (g_modeIni == 1) {
            if (act > 0 && act <= NSTYLE) setStyle((int)act - 1, via);
            if (act == 1 + A_PAUSE && GetTickCount64() - lastPause > 800) { lastPause = GetTickCount64(); setMode(g_mode != 1, "menu key"); }
            if (want >= 0 && want != (g_mode == 1)) setMode((int)want, g_modOff ? "switched off in the menu's list" : "menu switch");
        }
        if (g_modeIni == 1 && !g_cmmKeys && gameHasFocus()) {
            for (int s = 0; s < NSTYLE; s++) if (pressed[K_STYLE0 + s]) setStyle(s, "key");
            // a second press within 0.8 s is ignored: the 12-22 log showed off/on pairs 0.3-0.4 s apart
            if (pressed[K_PAUSE] && GetTickCount64() - lastPause > 800) {
                lastPause = GetTickCount64();
                setMode(g_mode != 1, "key");
            }
        }
        // input: what the hooks saw in the first 20 s, and when they step aside (menus, loading)
        if (g_modeIni == 1 && g_inputHooks && !inputReported && GetTickCount64() - started > 20000) {
            inputReported = 1;
            dlog("input: in 20 s the game read the pad %ld times and %ld raw key events", g_xiCalls, g_rawKeys);
        }
        if (g_modeIni == 1 && g_inputHooks) {
            static LONG menuLogged = 0;
            static int menuLogs = 0;
            LONG mn = gameMenuOpen();
            InterlockedExchange(&g_menuNow, mn);
            if (mn != menuLogged && menuLogs < 400) {
                menuLogged = mn;
                if (++menuLogs == 400) dlog("game menu: (no more notes this session)");
                else dlog("game menu: %s", mn ? "open: D-pad and keys as is" : "closed");
            }
            static int scrLogged = 0, scrLogs = 0;
            int sc = gameScreenSeen();
            if (sc != scrLogged && scrLogs < 400) {
                scrLogged = sc;
                if (++scrLogs == 400) dlog("game screen: (no more notes this session)");
                else dlog("game screen (PassWhenSeen): %s", sc ? "open (e.g. a book): D-pad and keys as is" : "closed");
            }
            LONG ev = InterlockedExchange(&g_padEvt, 0);
            if (ev) dlog("pad: %s%s%s pressed", (ev & XINPUT_GAMEPAD_START) ? "Start" : "",
                         (ev & XINPUT_GAMEPAD_START) && (ev & XINPUT_GAMEPAD_BACK) ? " and " : "",
                         (ev & XINPUT_GAMEPAD_BACK) ? "View" : "");
            int live = inputLive();
            if (live != liveLogged && liveLogs < 40) {
                liveLogged = live;
                if (++liveLogs == 40) dlog("input: (no more in-play notes this session)");
                else dlog("input: %s", live ? "in play: D-pad and keys are ours" :
                          g_hostBusy ? "Crimson Mod Menu is open: D-pad and keys as is" :
                          g_menuNow ? "a game menu is open: D-pad and keys as is" :
                          gameScreenSeen() ? "a game screen (e.g. a book) is open: D-pad and keys as is" :
                          g_modOff ? "switched off in the menu's list: D-pad and keys as is" :
                          "no Kliff checks (a menu or loading): D-pad and keys as is");
            }
        }
        LONG sn = g_suspNow;
        if (sn != suspLogged) {
            suspLogged = sn;
            char list[64] = ""; size_t len = 0;
            for (int i = 0; i < g_nSuspend && len + 4 < sizeof(list); i++)
                if (sn & (1 << i)) len += (size_t)_snprintf_s(list + len, sizeof(list) - len, _TRUNCATE, " %d", i + 1);
            if (g_suspDry) dlog("PROBES true:%s", sn ? list : " none");
            else if (sn) dlog("PAUSED (SuspendWhen%s true): Kliff is Kliff", list);
            else dlog("RESUMED: the styles apply again");
        }
        static int tick = 0;
        if (++tick % 10 == 0) {   // every 0.5 s: log first sightings
            for (int i = 0; i < SEEN_SIZE; i++) {
                Seen* s = &g_seen[i];
                if (s->ready && !s->logged) {
                    s->logged = 1;
                    if (!isKeyType(s->type) || s->type == T_KEYCHECK) continue;   // black-box and key checks: MARK dumps only
                    describe(s, buf, sizeof(buf));
                    dlog("NEW %s", buf);
                }
            }
            if (g_seenFull && !warnedFull) { warnedFull = 1; dlog("note: distinct-check table is full, new kinds are not logged"); }
        }
    }
}

// "15065:15036, 10355:15027" -> the style's movement pairs
static void readTraversal(const char* ini, const char* key, const char* def, int style) {
    char list[1024]; char* ctxp = 0;
    GetPrivateProfileStringA(SEC, key, def, list, sizeof(list), ini);
    for (char* t = strtok_s(list, ", ", &ctxp); t && g_nTrav[style] < 64; t = strtok_s(0, ", ", &ctxp)) {
        char* colon = strchr(t, ':');
        if (!colon) continue;
        uint32_t from = (uint32_t)strtoul(t, 0, 0), to = (uint32_t)strtoul(colon + 1, 0, 0);
        if (from && to) { g_travFrom[style][g_nTrav[style]] = from; g_travTo[style][g_nTrav[style]] = to; g_nTrav[style]++; }
    }
}

static void readSkillList(const char* ini, const char* key, int style) {
    char list[4096]; char* ctxp = 0;
    GetPrivateProfileStringA(SEC, key, "", list, sizeof(list), ini);
    for (char* t = strtok_s(list, ", ", &ctxp); t && g_nExtra[style] < 256; t = strtok_s(0, ", ", &ctxp))
        g_extraSkills[style][g_nExtra[style]++] = (uint32_t)strtoul(t, 0, 0);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    g_selfMod = (HMODULE)inst;
    {
        // the ASI loader also loads us into the game's crash handler: do nothing there,
        // or its start would wipe the game's log
        char host[MAX_PATH]; GetModuleFileNameA(NULL, host, MAX_PATH);
        const char* hn = strrchr(host, '\\'); hn = hn ? hn + 1 : host;
        if (!_stricmp(hn, "crashpad_handler.exe")) return TRUE;
    }
    g_base = (uintptr_t)GetModuleHandleA(NULL);
    GetModuleFileNameA(inst, g_dir, MAX_PATH);
    char* slash = strrchr(g_dir, '\\'); if (slash) slash[1] = 0;
    char ini[MAX_PATH], logp[MAX_PATH];
    _snprintf_s(ini, sizeof(ini), _TRUNCATE, "%s" MOD_FILE ".ini", g_dir);
    _snprintf_s(logp, sizeof(logp), _TRUNCATE, "%s" MOD_FILE ".log", g_dir);
    _snprintf_s(g_savedIni, sizeof(g_savedIni), _TRUNCATE, "%s" MOD_FILE "_saved.ini", g_dir);
    InitializeCriticalSection(&g_logCs);
    {
        // keep the last session's log (a crash's evidence) as CrimsonDMC_prev.log
        char prevp[MAX_PATH];
        _snprintf_s(prevp, sizeof(prevp), _TRUNCATE, "%s" MOD_FILE "_prev.log", g_dir);
        MoveFileExA(logp, prevp, MOVEFILE_REPLACE_EXISTING);
    }
    g_log = _fsopen(logp, "w", _SH_DENYNO);   // readable while the game runs
    dlog(MOD_NAME " %s for game 2.07.03", CSS_VERSION);
    InitializeCriticalSection(&g_setCs);

    g_mode = g_modeIni = readIniInt(ini, "Mode", 0);
    g_crashRec = readIniInt(ini, "CrashRecorder", 1);
    g_suspDry = readIniInt(ini, "SuspendDryRun", 0);
    g_remember = readIniInt(ini, "RememberStyle", 1);
    g_voiceOn = readIniInt(ini, "StyleVoice", 1) != 0;
    {
        static const char* const wavKey[NVSET][NSOUND] = { { "KliffWav", "DamianeWav", "OongkaWav", "SwitchWav" },
                                                           { "KliffWavDMC", "DamianeWavDMC", "OongkaWavDMC", "SwitchWavDMC" } };
        for (int vs = 0; vs < NVSET; vs++) {
            for (int s = 0; s < NSOUND; s++) {
                char def[MAX_PATH], t[MAX_PATH];
                _snprintf_s(def, sizeof(def), _TRUNCATE, "%s_sounds\\%s_%s.wav", MOD_FILE, g_soundName[s], g_vsetName[vs]);
                GetPrivateProfileStringA(SEC, wavKey[vs][s], def, t, sizeof(t), ini);
                if (t[0] && !strchr(t, ':') && t[0] != '\\') _snprintf_s(g_wav[vs][s], MAX_PATH, _TRUNCATE, "%s%s", g_dir, t);
                else strncpy_s(g_wav[vs][s], MAX_PATH, t, _TRUNCATE);
            }
        }
        g_voiceVol = clampInt(readIniInt(ini, "VoiceVolume", 100), 0, 100);
        char vsName[32];
        GetPrivateProfileStringA(SEC, "VoiceSet", "DMC", vsName, sizeof(vsName), ini);
        int vsi = voiceSetIndex(vsName);
        if (vsi < 0) { dlog("note: VoiceSet=%s is not Fast or DMC: using DMC", vsName); vsi = VS_DMC; }
        g_voiceSet = vsi;
    }
    g_styleClass[ST_OONGKA] = readIniInt(ini, "OongkaClassIndex", 3);
    {
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)g_base;
        IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(g_base + dos->e_lfanew);
        g_imageEnd = g_base + nt->OptionalHeader.SizeOfImage;
    }
    for (int i = 0; i < NKEY; i++) {
        char t[64];
        GetPrivateProfileStringA(SEC, g_keyIni[i], g_keyDef[i], t, sizeof(t), ini);
        if (!parseKey(t, &g_keys[i])) {
            dlog("note: %s=%s is not a key this mod knows, using %s", g_keyIni[i], t, g_keyDef[i]);
            parseKey(g_keyDef[i], &g_keys[i]);
        }
        // the settings page writes "" for no key
        setText(g_keyText[i], g_keys[i].vk ? g_keys[i].name : "");
    }
    for (int a = 0; a < NACTION; a++) setText(g_kbDef[a], g_keyText[K_STYLE0 + a]);   // K_PAUSE follows the styles
    {
        // input: the D-pad and the elemental keys (input.h); the settings page may change them
        g_inputHooks = readIniInt(ini, "InputHooks", 1);
        g_defPad = readIniInt(ini, "DpadStyles", 1) != 0;
        {
            char m[32];
            GetPrivateProfileStringA(SEC, "DpadGameButton", "LB", m, sizeof(m), ini);
            g_defPadMod = padModIndex(m);
            if (g_defPadMod < 0) { dlog("note: DpadGameButton=%s is not LB, RB, LT, RT, View, LS or RS: using LB", m); g_defPadMod = 0; }
        }
        g_logInput = readIniInt(ini, "LogInput", 0);
        g_defRemap = readIniInt(ini, "MoveElementKeys", 1) != 0;
        g_playGapMs = readIniInt(ini, "PlayGapMs", 500);
        if (g_playGapMs < 0) g_playGapMs = 0;
        char list[128], *ctxp = 0; int e = 0;
        GetPrivateProfileStringA(SEC, "ElementKeys", "4,5,6,7", list, sizeof(list), ini);
        static const char* const elemDef[NELEM] = { "4", "5", "6", "7" };   // an older ini lists 3: the 4th is 7
        for (int d = 0; d < NELEM; d++) setText(g_elemDef[d], elemDef[d]);
        for (char* k = strtok_s(list, ", ", &ctxp); k && e < NELEM; k = strtok_s(0, ", ", &ctxp)) setText(g_elemDef[e++], k);
        g_defVoice = g_voiceOn;
        g_defVoiceSet = (int)g_voiceSet; g_defVol = (int)g_voiceVol;
        g_defToast = readIniInt(ini, "StyleNotice", 1) != 0;
        settingsReset(NULL);
        dlog("input: InputHooks=%d, D-pad styles %s (the game's own D-pad: %s + Left / Up / Right), elemental keys %s: %s / %s / %s / %s -> 1 / 2 / 3 / 4, in play = a Kliff check within %d ms",
             g_inputHooks, g_padOn ? "on" : "off", g_padMods[g_padMod].name, g_remapOn ? "moved" : "as is",
             g_elemKey[0][0] ? g_elemKey[0] : "-", g_elemKey[1][0] ? g_elemKey[1] : "-", g_elemKey[2][0] ? g_elemKey[2] : "-",
             g_elemKey[3][0] ? g_elemKey[3] : "-", g_playGapMs);
    }
    {
        char kl[512] = ""; size_t len = 0;
        for (int i = 0; i < NKEY; i++) {
            int r = _snprintf_s(kl + len, sizeof(kl) - len, _TRUNCATE, "%s%s=%s (vk %02X mods %d)", i ? ", " : "",
                                g_keyIni[i], g_keys[i].name, g_keys[i].vk, g_keys[i].mods);
            if (r > 0) len += (size_t)r;
        }
        dlog("keys: %s", kl);
    }
    {
        char t[64];
        GetPrivateProfileStringA(SEC, "Style", "Damiane", t, sizeof(t), ini);
        g_style = g_defStyle = parseStyle(t, ST_DAMIANE);
        int fromSaved = 0;
        if (g_remember) {
            GetPrivateProfileStringA("Saved", "Style", "", t, sizeof(t), g_savedIni);
            if (t[0]) { g_style = parseStyle(t, g_style); fromSaved = 1; }
        }
        dlog("style: %s (%s)", g_styleName[g_style],
             fromSaved ? "last choice, from " MOD_FILE "_saved.ini" : "from the ini");
    }
    // SuspendWhen=414:2183514B:3208FD35:0, ...  (type in decimal, words in hex, as in the log)
    readProbes(ini, "SuspendWhen", "", g_suspend, &g_nSuspend, 16);
    readProbes(ini, "PassWhenSeen", "234:33:67612A43:0,234:7F:68C60AFE:0,234:81:1E452454:0", g_pass, &g_nPass, 16);
    {
        int n = 0;
        for (int i = 0; i < g_nPass; i++) {
            if (g_pass[i].n[0] == T_KEYCHECK) g_pass[n++] = g_pass[i];
            else dlog("note: PassWhenSeen t%u: only key checks (t234) are watched, left out", g_pass[i].n[0]);
        }
        g_nPass = n;
        dlog("PassWhenSeen: %d key checks (while one runs for Kliff: D-pad and keys as is)", g_nPass);
    }
    {
        char m[32];
        GetPrivateProfileStringA(SEC, "GameMenuFlag", "0x708B068", m, sizeof(m), ini);
        g_menuFlagRva = (uint32_t)strtoul(m, 0, 16);
        g_menuFlagPlay = readIniInt(ini, "GameMenuPlay", 1);
        if (g_menuFlagRva && g_base + g_menuFlagRva >= g_imageEnd) {
            dlog("note: GameMenuFlag=%s is outside the game: game menus not detected", m);
            g_menuFlagRva = 0;
        }
        if (g_menuFlagRva) dlog("game menu flag: RVA %07X, %d in play (now %d)", g_menuFlagRva, g_menuFlagPlay,
                                *(volatile uint8_t*)(g_base + g_menuFlagRva));
    }
    g_logAll = readIniInt(ini, "LogOtherActors", 0);
    g_skillGate = readIniInt(ini, "StyleSkillsUsable", readIniInt(ini, "DamianeSkillsUsable", 1));
    g_blackBox = readIniInt(ini, "BlackBox", 0);
    g_eqWatch = readIniInt(ini, "EquipWatch", 0);
    if (g_eqWatch) dlog("equip watch on (diagnostic, read only): Kliff's equipment slots are logged when they change");
    g_invScan = g_eqWatch ? readIniInt(ini, "InvScan", 0) : 0;
    if (g_invScan) dlog("inventory scan on (diagnostic, read only): the mark key searches Kliff's memory for item numbers seen in the slots");
    equipReadIni(ini);
    g_logDamian = readIniInt(ini, "LogDamiane", 0);
    g_logOongka = readIniInt(ini, "LogOongka", 0);
    // her shield glider = his crow wing, her air jump = his double jump;
    // his rocket pack = Kliff's crow wing, his double jump / jump step = Kliff's
    readTraversal(ini, "TraversalMap", "15065:15036,10355:15027,10356:15031,15046:15045,10323:10070", ST_DAMIANE);
    readTraversal(ini, "OongkaTraversalMap", "15066:15036,10244:15027,10245:15031,15048:15045,10235:10070,10116:10161",
                  ST_OONGKA);
    readSkillList(ini, "ExtraSkills", ST_DAMIANE);
    readSkillList(ini, "OongkaExtraSkills", ST_OONGKA);
    {
        // rocket pack: 10246 vertical boost, 10245 move fast, 15048 super dash
        static const char* const key[NSTYLE] = { 0, "DamianeForceSkills", "OongkaForceSkills" };
        static const char* const def[NSTYLE] = { 0, "", "10246,10245,15048" };
        for (int s = ST_DAMIANE; s < NSTYLE; s++) {
            char list[1024]; char* ctxp = 0;
            GetPrivateProfileStringA(SEC, key[s], def[s], list, sizeof(list), ini);
            for (char* t = strtok_s(list, ", ", &ctxp); t && g_nForce[s] < 64; t = strtok_s(0, ", ", &ctxp)) {
                uint32_t k = (uint32_t)strtoul(t, 0, 0);
                if (k) g_forceSkills[s][g_nForce[s]++] = k;
            }
        }
        dlog("force-usable skills: Damiane %d, Oongka %d", g_nForce[ST_DAMIANE], g_nForce[ST_OONGKA]);
    }
    g_nFakeEquip[ST_DAMIANE] = readHashList(ini, "DamianeFakeEquip", "", g_fakeEquip[ST_DAMIANE], 16);
    g_nFakeSlot[ST_DAMIANE]  = readHashList(ini, "DamianeFakeSlot", "", g_fakeSlot[ST_DAMIANE], 16);
    g_nFakeEquip[ST_OONGKA]  = readHashList(ini, "OongkaFakeEquip", "onehandcannon", g_fakeEquip[ST_OONGKA], 16);
    g_nFakeSlot[ST_OONGKA]   = readHashList(ini, "OongkaFakeSlot", "0x431523EB", g_fakeSlot[ST_OONGKA], 16);
    g_fakeInHand[ST_DAMIANE] = readIniInt(ini, "DamianeFakeInHand", 0);
    g_fakeInHand[ST_OONGKA]  = readIniInt(ini, "OongkaFakeInHand", 0);
    {
        // skill keys are numbers, not names: read them as decimal
        char list[256], *ctxp = 0; int n = 0;
        GetPrivateProfileStringA(SEC, "OongkaInHandSkills", "15062,15072,10347", list, sizeof(list), ini);
        for (char* t = strtok_s(list, ", ", &ctxp); t && n < 16; t = strtok_s(0, ", ", &ctxp)) {
            uint32_t k = (uint32_t)strtoul(t, 0, 0); if (k) g_inHandSkills[ST_OONGKA][n++] = k;
        }
        g_nInHandSkills[ST_OONGKA] = n;
    }
    g_inHandMs[ST_OONGKA] = readIniInt(ini, "OongkaInHandMs", 2000);
    if (g_inHandMs[ST_OONGKA] < 100) g_inHandMs[ST_OONGKA] = 100;
    if (g_inHandMs[ST_OONGKA] > 10000) g_inHandMs[ST_OONGKA] = 10000;
    // the ranged-weapon slot ("subweapon"): a real cannon there turns the in-hand fake off
    g_nRealSlot[ST_OONGKA]  = readHashList(ini, "OongkaRealCannonSlot", "subweapon", g_realSlot[ST_OONGKA], 8);
    g_nRealSlot[ST_DAMIANE] = readHashList(ini, "DamianeRealCannonSlot", "", g_realSlot[ST_DAMIANE], 8);
    dlog("fake equipment: Oongka %d types (first %08X), %d slots (first %08X); Damiane %d types, %d slots; in hand: Oongka %d, while firing %d skills for %d ms; real cannon slot %08X",
         g_nFakeEquip[ST_OONGKA], g_fakeEquip[ST_OONGKA][0], g_nFakeSlot[ST_OONGKA], g_fakeSlot[ST_OONGKA][0],
         g_nFakeEquip[ST_DAMIANE], g_nFakeSlot[ST_DAMIANE], g_fakeInHand[ST_OONGKA],
         g_nInHandSkills[ST_OONGKA], g_inHandMs[ST_OONGKA], g_nRealSlot[ST_OONGKA] ? g_realSlot[ST_OONGKA][0] : 0);
    HANDLE th = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (th) CloseHandle(th);
    return TRUE;
}

#ifdef CSS_SOUNDTEST
// test exe: cl /DCSS_SOUNDTEST ... ; test.exe Kliff.wav Damiane.wav Oongka.wav Switch.wav reads them (nothing is played)
int main(int argc, char** argv) {
    InitializeCriticalSection(&g_logCs);
    g_log = stdout;
    for (int s = 0; s < NSOUND && s + 1 < argc; s++) { strncpy_s(g_wav[VS_FAST][s], MAX_PATH, argv[s + 1], _TRUNCATE); wavLoad(VS_FAST, s); }
    return 0;
}
#endif
