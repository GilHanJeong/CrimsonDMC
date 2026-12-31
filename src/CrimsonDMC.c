// CrimsonDMC.asi "Crimson DMC" (formerly CrimsonStyleSwapper.asi and DamianeIdentity.asi):
// style swapper; the style switch is borrowed from Devil May Cry.
// The hero you control (Kliff, vanilla or the female Kliff of HoP; Damiane; Oongka) answers
// combat checks as Kliff, Damiane or Oongka, chosen in game (fists and every weapon alike).
// Which hero you control: the one whose charts ask key checks (t234). Old marks (12-22, 12-23)
// showed only the controlled hero asks them (46-70 kinds per 4 s); the other heroes, whose charts
// run too, asked none. ini Heroes picks the heroes the styles apply to.
// Game 2.07.03 (exe 1.0.0.4090, PE timestamp 6B2386B5) only.
//
// How it hooks: the game keeps its action-chart condition handlers in one
// table (type T at TABLE_RVA + (T - 0x83) * 8). We swap the table entries for a
// few types with our wrappers. No game code bytes are changed.
//
// Mode=0  observe: answers are never changed, only logged (CrimsonDMC.log)
// Mode=1  apply:   for the controlled hero, character checks, classindex and skill checks
//                  answer as the chosen style's character (the hero's own style: as it is)
//
// Style keys (default 1 / 2 / 3; only while the game has focus): Kliff / Damiane /
// Oongka. The style is for every check (fists and weapons).
// Settings page: with Crimson Mod Menu loaded, the keys and options are set in its
// menu (cmm_menu.h); the ini gives the defaults. Without it the ini keys work.
// Input (input.h): D-pad Left / Up / Right switch styles, Down picks the Crimson Scarlet style (scarlet.h; with
// that mod only), DpadGameButton gives the game its D-pad (LB + a direction); plain style keys (1 2 3, and 4 for
// Scarlet) are kept from the game and ElementKeys (5 6 7 8) reach it as 1 2 3 4. Only the game's import entries
// are redirected.
// FlightKliff: every hero in every style flies with Kliff's crow wings (the classindex checks that pick whose
// flight answer as Kliff; see flightSelector).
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

#define CSS_VERSION    "0.7.7"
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

// styles: whose answers the controlled hero gives. A hero's own style is its index too:
// hero tags (1 Kliff, 2 Damiane, 3 Oongka, 0 other) are the style + 1
enum { ST_KLIFF = 0, ST_DAMIANE = 1, ST_OONGKA = 2, NSTYLE = 3 };
static const char* const g_styleName[NSTYLE] = { "Kliff", "Damiane", "Oongka" };
static const uint32_t g_styleChar[NSTYLE] = { CHAR_KLIFF, CHAR_DAMIAN, CHAR_OONGKA };
static int g_styleClass[NSTYLE] = { 1, 2, 3 };   // classindex; Oongka's 3 is from the charts (1..3 sets), ini OongkaClassIndex
static volatile int g_style = ST_DAMIANE;   // whose answers the controlled hero gives, for every chart
static volatile LONG g_csActive;            // the Crimson Scarlet style is chosen (scarlet.h; its style is in g_style)
static volatile LONG g_csState;             // Crimson Scarlet: 0 still looking, 1 ready, -1 not there / another build
enum { HERO_NONE = 0, HERO_KLIFF = 1, HERO_DAMIANE = 2, HERO_OONGKA = 3 };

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
static volatile ULONGLONG g_lastPlay;    // when a check of the controlled hero's ran last (its charts run: in play)
static int g_crashRec = 1;      // 1 = crash recorder on
static int g_logAll = 0;        // 1 = also log checks of other actors
static int g_logIdle = 0;       // 1 = also log checks of the heroes you do not control (ini LogIdleHeroes)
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

// ---- which hero is the condition's owner? (asks the game's own t592 handler) ----
// one 64-bit word per slot: owner pointer | hero tag (pointers are 8-aligned),
// so a reader never pairs one owner with another owner's answer
typedef struct { volatile LONG64 ownerFlag; volatile ULONGLONG tick; } OwnerCache;
#define OC_SIZE 1024
static OwnerCache g_oc[OC_SIZE];

// returns HERO_KLIFF (Kliff or a Kliff clone), HERO_DAMIANE, HERO_OONGKA or HERO_NONE
static int probeHero(void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    CondFn orig = g_hooks[0].orig;
    uint32_t fake[8] = { T_CHARACTER, 0, CHAR_KLIFF, 0, 0, 0, 0, 0 };
    void* p = fake;
    if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return HERO_KLIFF;
    fake[2] = CHAR_KLIFF_CLONE;
    if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return HERO_KLIFF;
    fake[2] = CHAR_DAMIAN;
    if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return HERO_DAMIANE;
    fake[2] = CHAR_OONGKA;
    if (orig(ctx, &p, a3, a4, a5, a6, a7) == 0) return HERO_OONGKA;
    return HERO_NONE;
}

static int heroOf(void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    void* owner = ownerOf(ctx);
    if (!owner) return 0;
    unsigned h = (unsigned)(((uintptr_t)owner >> 4) * 2654435761u) % OC_SIZE;
    ULONGLONG now = GetTickCount64();
    OwnerCache* c = &g_oc[h];
    LONG64 v = c->ownerFlag;
    if ((uintptr_t)(v & ~(LONG64)7) == (uintptr_t)owner && now - c->tick < 5000) return (int)(v & 3);
    int k = probeHero(ctx, a3, a4, a5, a6, a7);
    c->tick = now;
    InterlockedExchange64(&c->ownerFlag, (LONG64)((uintptr_t)owner | (uintptr_t)k));
    return k;
}

// ---- which hero do you control? the one whose charts ask key checks (t234) ----------
// A hero takes over when it asks a key check and the hero before it asked none for CtrlSwitchMs
// (a stray key check of another hero then changes nothing). Until the first key check, and when
// t234 could not be hooked: Kliff, as before 0.7.6.
static volatile LONG g_ctrlHero = HERO_KLIFF;
static volatile ULONGLONG g_ctrlKeyTick;   // the controlled hero's last key check
static int g_ctrlByKeys = 1;               // 0 = t234 not hooked: Kliff counts as controlled
static int g_ctrlSwitchMs = 300;
static int g_heroOn[NSTYLE] = { 1, 1, 1 };  // ini Heroes (and the menu): the styles apply to this hero
static int g_heroDef[NSTYLE] = { 1, 1, 1 };

static void ctrlKeySeen(int hero) {
    ULONGLONG now = GetTickCount64();
    if (hero != g_ctrlHero) {
        if (now - g_ctrlKeyTick < (ULONGLONG)g_ctrlSwitchMs) return;   // the controlled one still asks
        InterlockedExchange(&g_ctrlHero, hero);
    }
    g_ctrlKeyTick = now;
}

// the hero tag of a check's owner if it is the controlled hero, else 0
static int ctrlHero(int hero) {
    if (!hero) return 0;
    if (!g_ctrlByKeys) return hero == HERO_KLIFF ? hero : 0;
    return hero == g_ctrlHero ? hero : 0;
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
    uint32_t style;   // style the answer was given for, NSTYLE = not the controlled hero (answer as is)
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
    // " as <style>": a check of the controlled hero's, in that style
    _snprintf_s(buf, n, _TRUNCATE, "t%u %s @%p | %08X %08X %08X %08X | orig=%u ans=%u%s%s%s x%ld",
                s->type, s->kliff == 1 ? "KLIFF" : s->kliff == 2 ? "DAMIA" : s->kliff == 3 ? "OONGK" : "other",
                (void*)s->node, s->w[0], s->w[1], s->w[2], s->w[3],
                s->orig, s->ans, extra, s->style < NSTYLE ? " as " : "", s->style < NSTYLE ? g_styleName[s->style] : "",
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
// ini OongkaInHandHeroes: the heroes that get that window. Damiane has no hand-cannon stance: with the
// window her stance looked wrong for its length after each shot (12-30 test), so Kliff only by default
static int g_inHandHero[NSTYLE] = { 1, 0, 0 };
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
    if (style == ST_KLIFF) return 0;
    for (int i = 0; i < g_nTrav[style]; i++) if (g_travFrom[style][i] == key) return g_travTo[style][i];
    return 0;
}
// the other way: Kliff's movement skill -> the hero's own one (Damiane / Oongka), 0 = none
static uint32_t traversalBack(int own, uint32_t kliffKey) {
    if (own == ST_KLIFF) return kliffKey;
    for (int i = 0; i < g_nTrav[own]; i++) if (g_travTo[own][i] == kliffKey) return g_travFrom[own][i];
    return 0;
}

// ---- Kliff's flight for every style and hero (ini FlightKliff, the menu) ----------------------------
// The charts pick whose flight with a classindex check right before that character's flight skill check
// (condition entries are 20 bytes: type and 4 words; read 12-30 in the charts in use, Crimson Scarlet's copies
// of the vanilla ones):
//   basic_upper_fall   [15036 crow wing start] [ci==2] [15065 shield glider start] [ci==3] [15066 rocket pack start]
//   basic_lower_glide  [ci==1] [15031 crow wing fast] [ci==2] [10356 shield glider fast]
// Every other character split in the charts is a [ci==N] [skill] pair too (sword mastery, wrestling, ...), so
// only a classindex check whose next entry asks a skill of FlightSkills answers as Kliff (classindex 1): the
// glide then takes Kliff's crow wings. The flight START is left as each style answers it: the game asks only the
// style's own start skill there (F9 12-30 18:15: Kliff style 15036, Damiane 15065, Oongka 15066 at one list), so
// asking 15065 / 15066 as Kliff made every start fail. A real Damiane / Oongka asks Kliff's wing skills
// (FlightKliffSkills) as in Kliff's style: its own version of the skill decides (TraversalMap, OongkaTraversalMap).
// Off in the Crimson Scarlet style: Scarlet has its own flight.
static volatile LONG g_flightOn = 1;
static int g_flightDef = 1;
static uint32_t g_flightSkills[48], g_flightKliff[24];
static int g_nFlight, g_nFlightKliff;
static int isFlightSkill(uint32_t k) { return inList(g_flightSkills, g_nFlight, k); }
static int isKliffWing(uint32_t k) { return inList(g_flightKliff, g_nFlightKliff, k); }
// the skill key of the entry after this check's node if that is a flight skill check, else 0
static uint32_t flightSelector(void** pnode) {
    __try {
        const uint32_t* n = (const uint32_t*)*pnode;
        return n && n[5] == T_SKILLUSABLE && isFlightSkill(n[6]) ? n[6] : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// a note per node (the first 64): which checks the flight rule answered
static volatile uintptr_t g_flightNoted[64];
static volatile LONG g_nFlightNoted;
static void flightNote(int own, int style, uint32_t type, const uint32_t w[4], uint32_t next, uint8_t r, uint8_t ans, uintptr_t node) {
    LONG n = g_nFlightNoted;
    if (n >= 64) return;
    for (LONG i = 0; i < n; i++) if (g_flightNoted[i] == node) return;
    LONG at = InterlockedIncrement(&g_nFlightNoted) - 1;
    if (at >= 64) return;
    g_flightNoted[at] = node;
    if (type == T_SHAREVALUE) {
        float f; memcpy(&f, &w[2], 4);
        dlog("FLIGHT: %s (%s style) classindex check (%g, op %u) @%p before flight skill %u: as Kliff, %u -> %u%s", g_styleName[own],
             g_styleName[style], f, w[3] & 0xFF, (void*)node, next, r, ans, at == 63 ? " (no more flight notes)" : "");
    } else
        dlog("FLIGHT: %s (%s style) flight skill %u @%p as in Kliff's style: %u -> %u%s", g_styleName[own], g_styleName[style], w[1],
             (void*)node, r, ans, at == 63 ? " (no more flight notes)" : "");
}

// in the character's skill list (Damiane's or Oongka's; Kliff has no list: his are the rest)
static int inSkillList(int style, uint32_t key) {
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

// a skill the hero fails only for the skill-group gate (another character's skill):
// Kliff in a style: that style's listed skills (as before 0.7.6). Damiane or Oongka in another
// style: every skill that is not in the hero's own list (Kliff's skills have no list).
static int isStyleSkill(int own, int style, uint32_t key) {
    if (!g_skillGate) return 0;
    if (own == ST_KLIFF) return inSkillList(style, key);
    return !inSkillList(own, key);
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
// While one of them ran for the controlled hero in the last 300 ms, the D-pad and the keys reach
// the game as they are. Up to 32 (the storage and cooking screens' come from marks).
static Probe g_pass[32];
static int g_nPass;
static volatile ULONGLONG g_passTick;
static int gameScreenSeen(void) { return g_nPass && GetTickCount64() - g_passTick < 300; }
// ini PassWhenNoKeysMs (0 = off): a screen such as storage or cooking has the input. Found in the
// 12-30 marks: with storage open the controlled hero's charts asked only one key check (4B FC1F3C80,
// which runs at all times, ini PassIgnoreKeys) and equipment checks; with cooking open only equipment
// checks. In play they ask 20-70 kinds of key checks and character, classindex and skill checks.
// So: no key check (but the ignored ones) and no t592 / t235 / t238 check for this long = a screen.
static int g_passNoKeysMs = 300;
static Probe g_passIgnore[16];
static int g_nPassIgnore;
static volatile ULONGLONG g_ctrlActTick;   // the controlled hero's last check other than equipment and ignored keys
static int noKeysSeen(void) {
    if (!g_passNoKeysMs || !g_ctrlByKeys || !g_ctrlActTick) return 0;
    return GetTickCount64() - g_ctrlActTick > (ULONGLONG)g_passNoKeysMs;
}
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
// own: the controlled hero's own style (ST_KLIFF, ST_DAMIANE, ST_OONGKA); style: the chosen one
static uint8_t apply(int own, int style, uint32_t type, const uint32_t w[4], uint8_t r, void* ctx, void** pnode,
                     void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    if (r > 1 || style == own) return r;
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
        // movement skills: the style's one -> Kliff's (TraversalMap) -> the hero's own one (the same map
        // read back). Usable when the hero's own version is (its learning, cooldown, cost). With no own
        // version: Kliff's version without the skill-group gate.
        uint32_t kliffKey = style == ST_KLIFF ? w[1] : traversalFor(style, w[1]);
        uint32_t mine = kliffKey ? traversalBack(own, kliffKey) : 0;
        if (mine && mine != w[1]) {
            if (isForcedSkill(own, mine)) return 0;   // e.g. Oongka's rocket pack moves (OongkaForceSkills)
            uint32_t fake[8] = { w[0], mine, w[2], w[3], 0, 0, 0, 0 };
            __try { memcpy(&fake[4], (const uint8_t*)*pnode + 16, 16); } __except (EXCEPTION_EXECUTE_HANDLER) { }
            void* p = fake;
            return g_hooks[2].orig(ctx, &p, a3, a4, a5, a6, a7);
        }
        if (kliffKey && !mine && kliffKey != w[1]) return skillUsableNoGroup(ctx, kliffKey, w[2], a7, r);
        if (isStyleSkill(own, style, w[1])) return skillUsableNoGroup(ctx, w[1], w[2], a7, r);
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
    if (h->type == T_KEYCHECK) {   // watched only: who asks key checks (the controlled hero), and PassWhenSeen
        int hero = heroOf(ctx, a3, a4, a5, a6, a7);
        if (!hero) return r;
        ctrlKeySeen(hero);
        uint32_t k[4];
        if (!readNode(pnode, k)) return r;
        int c = ctrlHero(hero) != 0;
        for (int i = 0; i < g_nPass && c; i++)
            if (k[1] == g_pass[i].n[1] && k[2] == g_pass[i].n[2] && k[3] == g_pass[i].n[3]) { g_passTick = GetTickCount64(); break; }
        if (c) {
            int ign = 0;
            for (int i = 0; i < g_nPassIgnore && !ign; i++)
                ign = k[1] == g_passIgnore[i].n[1] && k[2] == g_passIgnore[i].n[2] && k[3] == g_passIgnore[i].n[3];
            if (!ign) g_ctrlActTick = GetTickCount64();
        }
        // for the mark key: the controlled hero's key checks (a screen's own ones show up here)
        if (c || g_logIdle) record(h->type, hero, k, r, r, (uintptr_t)*pnode, NSTYLE);
        return r;
    }
    uint32_t w[4];
    if (!readNode(pnode, w)) return r;
    // only the types we care about need the owner test
    int hero = heroOf(ctx, a3, a4, a5, a6, a7);
    int ctl = ctrlHero(hero);
    uint8_t ans = r;
    int used = NSTYLE;
    int own = ctl ? ctl - 1 : -1;
    if (ctl && (h->type == T_CHARACTER || h->type == T_SHAREVALUE || h->type == T_SKILLUSABLE)) g_ctrlActTick = GetTickCount64();
    if (ctl && g_heroOn[own]) {
        ULONGLONG now = GetTickCount64();
        g_lastPlay = now;
        if (g_eqWatch) { uintptr_t e = eqOf(ctx); if (e && e != g_eqSeen && isRealHero(own, ctx, a3, a4, a5, a6, a7)) g_eqSeen = e; }   // diagnostic
        int style = g_style;
        // asked even with the swap off, so a dry run can watch the probes either way
        unsigned susp = g_nSuspend ? suspendMask(ctx, a3, a4, a5, a6, a7) : 0;
        if (g_mode == 1 && (!susp || g_suspDry)) {
            // FlightKliff: the checks that pick whose flight, and the flight skills, as in Kliff's style
            int st = style;
            uint32_t next = 0;
            if (g_flightOn && !g_csActive) {
                if (h->type == T_SKILLUSABLE) { if (own != ST_KLIFF && isKliffWing(w[1])) st = ST_KLIFF; }
                else if (h->type == T_SHAREVALUE && w[1] == SHARE_CLASSINDEX && (next = flightSelector(pnode)) != 0) st = ST_KLIFF;
            }
            used = st;
            ans = apply(own, st, h->type, w, r, ctx, pnode, a3, a4, a5, a6, a7);
            if (st != style) flightNote(own, style, h->type, w, next, r, ans, (uintptr_t)*pnode);
        }
        // a weapon set wanted after a style switch: asked here, on the game's thread
        if (g_eqWant >= 0 && g_mode == 1 && !susp && !gameMenuOpen() && !gameScreenSeen()) equipTick(own, ctx, a3, a4, a5, a6, a7);
        // real cannon in the ranged slot? (the game's own answer, whatever the style)
        if (h->type == T_SLOTTYPE && r <= 1 && w[3] == HASH_ANY) {
            for (int s = 1; s < NSTYLE; s++) {
                if (!inList(g_realSlot[s], g_nRealSlot[s], w[1]) || !inList(g_fakeEquip[s], g_nFakeEquip[s], w[2])) continue;
                LONG has = r == 0;
                if (InterlockedExchange(&g_realCannon[s], has) != has) {
                    if (has) g_inHandUntil[s] = 0;
                    dlog("real cannon in the ranged slot: %s (%s style %s)", has ? "yes" : "no", g_styleName[s],
                         has ? "lets the game draw and load it" : "fakes it in hand while firing");
                }
            }
        }
    }
    if (used < NSTYLE && used != own && g_inHandHero[own] && !g_realCannon[used] && h->type == T_SKILLUSABLE && ans == 0 && g_nInHandSkills[used] &&
        inList(g_inHandSkills[used], g_nInHandSkills[used], w[1]))
        g_inHandUntil[used] = GetTickCount64() + (ULONGLONG)g_inHandMs[used];
    if (ctl || g_logIdle || (!hero && g_logAll)) record(h->type, hero, w, r, ans, (uintptr_t)*pnode, (uint32_t)used);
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
        int kl = heroOf(ctx, a3, a4, a5, a6, a7);
        if (kl || g_logAll) record(FIRST_TYPE + (uint32_t)i, kl, w, r, r, (uintptr_t)*pnode, NSTYLE);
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
                    dlog("note: table entry t%u is %p, not in the game's code: PassWhenSeen off, and the styles apply to Kliff only "
                         "(the controlled hero is found by its key checks)", g_hooks[i].type, have);
                    g_hookOff[i] = 1; g_nPass = 0; g_ctrlByKeys = 0; g_passNoKeysMs = 0;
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
    {
        int ch = g_ctrlByKeys ? (int)g_ctrlHero : HERO_KLIFF;
        ULONGLONG kt = g_ctrlKeyTick;
        uint8_t mb = 0xFF;
        if (g_menuFlagRva) { __try { mb = *(volatile uint8_t*)(g_base + g_menuFlagRva); } __except (EXCEPTION_EXECUTE_HANDLER) { mb = 0xFF; } }
        dlog("  controlled hero: %s%s (its last key check %lld ms ago), style %s; game menu byte %u%s%s", g_styleName[(ch - 1) % NSTYLE],
             g_heroOn[(ch - 1) % NSTYLE] ? "" : " (Heroes= leaves it as it is)", kt ? (long long)(now - kt) : -1LL,
             g_styleName[g_style], mb, gameScreenSeen() ? ", PassWhenSeen screen" : "", noKeysSeen() ? ", only equipment checks (PassWhenNoKeysMs: storage, cooking)" : "");
        dlog("  flight: %s; Crimson Scarlet: %s", g_flightOn ? "Kliff's crow wings for everyone (FlightKliff)" : "each style's own",
             g_csState == 1 ? (g_csActive ? "Scarlet style, its moves on" : "found, its moves off") : g_csState ? "not there or another build" : "not found yet");
    }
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
    dlog("  swap: Mode=%d, style %s, controlled hero %s, SuspendWhen true mask 0x%lX%s", g_mode,
         g_styleName[g_style], g_styleName[((g_ctrlByKeys ? (int)g_ctrlHero : HERO_KLIFF) - 1) % NSTYLE], g_suspNow,
         g_suspDry ? " (dry run)" : "");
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
enum { K_STYLE0, K_STYLE1, K_STYLE2, K_PAUSE, K_SCARLET, K_MARK, NKEY };   // K_STYLE0 + style; K_PAUSE, K_SCARLET = the actions' order
static HotKey g_keys[NKEY];
static const char* const g_keyIni[NKEY] = { "KliffKey", "DamianeKey", "OongkaKey", "PauseKey", "ScarletKey", "MarkKey" };
static const char* const g_keyDef[NKEY] = { "1", "2", "3", "Ctrl+0", "4", "None" };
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
    WritePrivateProfileStringA("Saved", "Scarlet", g_csActive ? "1" : "0", g_savedIni);
}

// ---- the style voice on a style change -------------------------------------------
// StyleVoice=1 plays the style's .wav (and Switch, on a weapon switch). Two voice sets (VoiceSet, or the menu): Fast and DMC (the
// same voice with a long reverb tail). Files: KliffWav, DamianeWav, OongkaWav (Fast) and
// KliffWavDMC, DamianeWavDMC, OongkaWavDMC (DMC); SwitchWav, SwitchWavDMC; ScarletWav, ScarletWavDMC (the Scarlet style;
// no file: the Switch voice): paths next to the ASI or full paths.
// A DMC file that is missing falls back to the Fast one. VoiceVolume (0..100) scales 16-bit files.
// Each key may name several files: a list (a.wav|b.wav) and/or patterns (Scarlet_DMC*.wav). Then one of them
// plays at random, never the one that played last time (up to NVAR files a sound).
enum { VS_FAST, VS_DMC, NVSET };
static const char* const g_vsetName[NVSET] = { "Fast", "DMC" };
enum { SND_SWITCH = NSTYLE, SND_SCARLET, NSOUND };   // the sounds: one per style, then Switch and Scarlet
static const char* const g_soundName[NSOUND] = { "Kliff", "Damiane", "Oongka", "Switch", "Scarlet" };
enum { NVAR = 16, WAVSPEC = 1024 };
static int g_voiceOn = 1;
static volatile LONG g_voiceSet = VS_DMC;
static char g_wav[NVSET][NSOUND][WAVSPEC];   // the INI text: one path, a list, patterns
static volatile LONG g_voiceVol = 100;
static volatile ULONGLONG g_previewAt;   // the menu changed the set or the volume: play a sample then

// the .wav files are read once into memory (worker thread only). A 16-bit PCM file plays at
// VoiceVolume: a scaled copy is played, as PlaySound has no volume of its own (a mixer volume
// would turn the whole game down). Other formats play at full volume.
static BYTE* g_wavData[NVSET][NSOUND][NVAR];
static DWORD g_wavLen[NVSET][NSOUND][NVAR], g_wavPcm[NVSET][NSOUND][NVAR], g_wavPcmLen[NVSET][NSOUND][NVAR];
static char g_wavName[NVSET][NSOUND][NVAR][MAX_PATH];
static int g_wavN[NVSET][NSOUND];       // files read
static int g_wavLast[NVSET][NSOUND];    // the one that played last time + 1 (0: none yet)
static int g_wavTried[NVSET][NSOUND];
static BYTE* g_playBuf;
static DWORD g_playCap;

static int voiceSetIndex(const char* t) {
    for (int i = 0; i < NVSET; i++) if (!_stricmp(t, g_vsetName[i])) return i;
    return -1;
}

// takes d (malloc'd, len bytes): keeps it when it is a .wav this mod can play
static void wavAddData(int vs, int s, const char* name, BYTE* d, DWORD got) {
    int k = g_wavN[vs][s];
    DWORD rate = 0, pcm = 0, pcmLen = 0;
    if (k >= NVAR) { dlog("note: more than %d sound files for %s %s: %s left out", NVAR, g_vsetName[vs], g_soundName[s], name); free(d); return; }
    if (!d || got <= 44 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) {
        dlog("note: %s is not a .wav file this mod can read", name);
        free(d);
        return;
    }
    int pcm16 = 0;
    for (DWORD at = 12; at + 8 <= got;) {
        DWORD len = *(DWORD*)(d + at + 4);
        if (!memcmp(d + at, "fmt ", 4) && len >= 16 && at + 24 <= got) {
            pcm16 = *(WORD*)(d + at + 8) == 1 && *(WORD*)(d + at + 22) == 16;
            rate = *(DWORD*)(d + at + 16);
        } else if (!memcmp(d + at, "data", 4)) {
            DWORD n = got - at - 8 < len ? got - at - 8 : len;
            if (pcm16) { pcm = at + 8; pcmLen = n & ~1u; }
            break;
        }
        if (len > got) break;
        at += 8 + len + (len & 1);
    }
    g_wavData[vs][s][k] = d; g_wavLen[vs][s][k] = got; g_wavPcm[vs][s][k] = pcm; g_wavPcmLen[vs][s][k] = pcmLen;
    strncpy_s(g_wavName[vs][s][k], MAX_PATH, name, _TRUNCATE);
    g_wavN[vs][s] = k + 1;
    dlog("sound %s %s #%d: %s (%s, %lu ms)", g_vsetName[vs], g_soundName[s], k + 1, name,
         pcmLen ? "16-bit, follows the volume" : "full volume",
         rate ? (unsigned long)((unsigned long long)pcmLen * 1000 / rate) : 0ul);
}

static void wavAdd(int vs, int s, const char* path) {
    if (g_wavN[vs][s] >= NVAR) { dlog("note: more than %d sound files for %s %s: %s left out", NVAR, g_vsetName[vs], g_soundName[s], path); return; }
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { dlog("note: no sound file %s (error %lu)", path, GetLastError()); return; }
    LARGE_INTEGER sz;
    DWORD got = 0;
    BYTE* d = 0;
    if (GetFileSizeEx(f, &sz) && sz.QuadPart > 44 && sz.QuadPart < 16 * 1024 * 1024 &&
        (d = (BYTE*)malloc((size_t)sz.QuadPart)) != NULL &&
        ReadFile(f, d, (DWORD)sz.QuadPart, &got, NULL) && got == (DWORD)sz.QuadPart) {
        wavAddData(vs, s, path, d, got);
    } else {
        dlog("note: %s is not a .wav file this mod can read", path);
        free(d);
    }
    CloseHandle(f);
}

// The Scarlet voice pack: CrimsonDMC_ScarletVoicePack.asi next to this ASI, a DLL with no code (DMM installs it as an
// ASI, like the audio packs of other mods). Its RCDATA resources SCARLET_DMC_* and SCARLET_FAST_* are the two sets.
// It is read only when the ScarletWav / ScarletWavDMC files are not there (your own files come first).
#define VOICEPACK_FILE MOD_FILE "_ScarletVoicePack.asi"
typedef struct { int vs, s; const char* prefix; HMODULE h; } PackCtx;

static BOOL CALLBACK packName(HMODULE h, LPCSTR type, LPSTR name, LONG_PTR p) {
    PackCtx* c = (PackCtx*)p;
    (void)type;
    if (IS_INTRESOURCE(name) || _strnicmp(name, c->prefix, strlen(c->prefix))) return TRUE;
    HRSRC r = FindResourceA(h, name, MAKEINTRESOURCEA(10));   // RT_RCDATA
    DWORD len = r ? SizeofResource(h, r) : 0;
    HGLOBAL g = r ? LoadResource(h, r) : NULL;
    const void* src = g ? LockResource(g) : NULL;
    if (!src || len <= 44 || len >= 16 * 1024 * 1024) { dlog("note: " VOICEPACK_FILE " %s could not be read", name); return TRUE; }
    BYTE* d = (BYTE*)malloc(len);
    if (!d) return TRUE;
    memcpy(d, src, len);
    char label[MAX_PATH];
    _snprintf_s(label, sizeof(label), _TRUNCATE, VOICEPACK_FILE ":%s", name);
    wavAddData(c->vs, c->s, label, d, len);
    return TRUE;
}

static void wavLoadPack(int vs, int s) {
    char path[MAX_PATH];
    _snprintf_s(path, sizeof(path), _TRUNCATE, "%s%s", g_dir, VOICEPACK_FILE);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return;
    // as data only: nothing of it runs here
    HMODULE h = LoadLibraryExA(path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!h) { dlog("note: " VOICEPACK_FILE " could not be opened (error %lu)", GetLastError()); return; }
    PackCtx c = { vs, s, vs == VS_DMC ? "SCARLET_DMC_" : "SCARLET_FAST_", h };
    EnumResourceNamesA(h, MAKEINTRESOURCEA(10), packName, (LONG_PTR)&c);
    FreeLibrary(h);
    if (!g_wavN[vs][s]) dlog("note: " VOICEPACK_FILE " has no %s voices", g_vsetName[vs]);
}

static int endsWithWav(const char* n) {
    size_t l = strlen(n);
    return l > 4 && !_stricmp(n + l - 4, ".wav");
}

// reads every file the key names: "a.wav|b.wav", patterns with * or ?, paths next to the ASI or full paths;
// the Scarlet voice: the voice pack when none of those files is there
static void wavLoad(int vs, int s) {
    if (g_wavTried[vs][s]) return;
    g_wavTried[vs][s] = 1;
    char list[WAVSPEC], *ctx = NULL;
    strncpy_s(list, sizeof(list), g_wav[vs][s], _TRUNCATE);
    for (char* part = strtok_s(list, "|", &ctx); part; part = strtok_s(NULL, "|", &ctx)) {
        while (*part == ' ' || *part == '\t') part++;
        size_t n = strlen(part);
        while (n && (part[n - 1] == ' ' || part[n - 1] == '\t')) part[--n] = 0;
        if (!n) continue;
        char full[MAX_PATH];
        if (!strchr(part, ':') && part[0] != '\\') _snprintf_s(full, MAX_PATH, _TRUNCATE, "%s%s", g_dir, part);
        else strncpy_s(full, MAX_PATH, part, _TRUNCATE);
        if (!strpbrk(full, "*?")) { wavAdd(vs, s, full); continue; }
        char dir[MAX_PATH];
        strncpy_s(dir, MAX_PATH, full, _TRUNCATE);
        char *sl = strrchr(dir, '\\'), *sl2 = strrchr(dir, '/');
        if (sl2 > sl) sl = sl2;
        if (sl) sl[1] = 0; else dir[0] = 0;
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(full, &fd);
        if (h == INVALID_HANDLE_VALUE) { dlog("note: no sound file matches %s", full); continue; }
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (!endsWithWav(fd.cFileName)) continue;
            char one[MAX_PATH];
            _snprintf_s(one, MAX_PATH, _TRUNCATE, "%s%s", dir, fd.cFileName);
            wavAdd(vs, s, one);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (s == SND_SCARLET && !g_wavN[vs][s]) wavLoadPack(vs, s);
}

// 0 .. m-1 (xorshift seeded from the clock; the high bits pick, as the low ones of xorshift repeat)
static int wavRand(int m) {
    static unsigned x;
    if (!x) { LARGE_INTEGER q; QueryPerformanceCounter(&q); x = (unsigned)(q.QuadPart ^ (q.QuadPart >> 32)) | 1u; }
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return (int)(((unsigned long long)x * (unsigned)m) >> 32);
}
// a file other than the last one (last: -1 none yet)
static int wavPick(int n, int last) {
    if (n < 2) return 0;
    if (last < 0 || last >= n) return wavRand(n);
    int k = wavRand(n - 1);
    return k >= last ? k + 1 : k;
}

// 1 = played (or volume 0), 0 = no file. A missing DMC file falls back to the Fast one.
// Several files: one at random, never the one that played last time.
static int wavPlay(int vs, int s) {
    if (vs < 0 || vs >= NVSET) vs = VS_FAST;
    wavLoad(vs, s);
    if (!g_wavN[vs][s] && vs != VS_FAST) { vs = VS_FAST; wavLoad(vs, s); }
    int n = g_wavN[vs][s];
    if (!n) return 0;
    int k = wavPick(n, g_wavLast[vs][s] - 1);
    g_wavLast[vs][s] = k + 1;
    int vol = g_voiceVol < 0 ? 0 : g_voiceVol > 100 ? 100 : (int)g_voiceVol;
    if (!vol) return 1;
    DWORD len = g_wavLen[vs][s][k];
    if (g_playBuf) PlaySoundA(NULL, NULL, 0);   // stop the last one before its buffer changes
    if (g_playCap < len) {
        BYTE* nb = (BYTE*)realloc(g_playBuf, len);
        if (!nb) return 0;
        g_playBuf = nb; g_playCap = len;
    }
    memcpy(g_playBuf, g_wavData[vs][s][k], len);
    if (g_wavPcmLen[vs][s][k] && vol < 100) {
        short* p = (short*)(g_playBuf + g_wavPcm[vs][s][k]);
        for (DWORD i = 0, m = g_wavPcmLen[vs][s][k] / 2; i < m; i++) p[i] = (short)(p[i] * vol / 100);
    }
    if (n > 1) dlog("voice %s %s: #%d of %d", g_vsetName[vs], g_soundName[s], k + 1, n);
    if (PlaySoundA((LPCSTR)g_playBuf, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT)) return 1;
    dlog("note: could not play %s", g_wavName[vs][s][k]);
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
#include "scarlet.h"
#include "cmm_menu.h"

static void setStyle(int s, const char* via) {
    // leaving the Scarlet style: a style switch even to its own style (Damiane); Scarlet's moves off at once
    int wasCs = g_csActive != 0;
    if (wasCs) { InterlockedExchange(&g_csActive, 0); csTick(); }
    // the current style's key again: the other weapon set (one-handed <-> two-handed), with the Switch voice
    if (!wasCs && s == g_style && g_mode == 1 && equipSwitchRequest(s)) {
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

// the Scarlet style (D-pad Down, ScarletKey): Scarlet's moves on, in its style (Damiane) with its weapon set (the Hwando)
static void setScarlet(const char* via) {
    if (!scarletPadOn()) {
        dlog("SCARLET (%s): %s", via, !g_csOn ? "the Crimson Scarlet style is off in the settings" :
             g_csState == 0 ? "Crimson Scarlet not found yet" : "no Crimson Scarlet of the build this mod knows (see above)");
        return;
    }
    if (g_csActive && g_style == g_csStyle) {   // its key again: only its voice once more (no weapon switch in the Scarlet style)
        dlog("SCARLET key again (%s): the voice only, no weapon switch in the Scarlet style", via);
        if (g_voiceOn && !wavPlay((int)g_voiceSet, SND_SCARLET)) wavPlay((int)g_voiceSet, SND_SWITCH);
        return;
    }
    InterlockedExchange(&g_csActive, 1);
    g_style = g_csStyle; saveStyles();
    csTick();
    if (g_csSet) equipRequestSet(g_style, (uint32_t)g_csSet); else InterlockedExchange(&g_eqWant, -1);
    dlog("STYLE: Crimson Scarlet (%s style, %s weapons, Scarlet's moves on)%s (%s)", g_styleName[g_style],
         g_eqSetName[eqSetIndex((uint32_t)g_csSet)], g_mode == 1 ? "" : " (the swap is paused: Scarlet as it sets itself)", via);
    if (g_voiceOn && !wavPlay((int)g_voiceSet, SND_SCARLET)) wavPlay((int)g_voiceSet, SND_SWITCH);
    cmmScarletNotice();
}

static void setMode(int on, const char* via) {
    g_mode = on ? 1 : 0;
    dlog("PAUSE KEY: Mode=%d (%s) (%s)", g_mode,
         g_mode == 1 ? "on: the styles apply again" : "paused: every hero is itself, no answer is changed", via);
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
    BYTE style[NBLOCK], elem[NELEM];
    EnterCriticalSection(&g_setCs);
    if (g_cmmKeys) {
        // the menu holds the keyboard keys; this mod reads them itself (12-30: the menu's keyboard hotkeys never fired)
        static char logged[NACTION][64];
        for (int a = 0; a < NACTION; a++) {
            HotKey k; int was = g_keys[K_STYLE0 + a].was;
            if (!parseKey(g_kbBind[a], &k)) {
                if (strcmp(logged[a], g_kbBind[a])) dlog("note: the menu's key \"%s\" (%s) is not one this mod reads: no key", g_kbBind[a], g_kbItem[a]);
                k.vk = 0; k.mods = 0;
            }
            setText(logged[a], g_kbBind[a]);
            k.was = was;
            g_keys[K_STYLE0 + a] = k;
        }
    }
    for (int s = 0; s < NSTYLE; s++) style[s] = plainVk(g_cmmKeys ? g_kbBind[A_STYLE0 + s] : g_keys[K_STYLE0 + s].name);
    // the Scarlet key is kept from the game only while the Scarlet style can be chosen
    style[NSTYLE] = scarletPadOn() ? plainVk(g_cmmKeys ? g_kbBind[A_SCARLET] : g_keys[K_SCARLET].name) : 0;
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
        {
            // Crimson Scarlet: look for it about once a second (its switch is then kept as the style wants it)
            static int csTries = 0;
            if (!g_csState && csTries++ % 20 == 0) {
                csFind();
                if (g_csState) InterlockedExchange(&g_keysDirty, 1);
                if (g_csState < 0 && g_csActive) { InterlockedExchange(&g_csActive, 0); saveStyles(); }
            }
            csTick();
        }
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
            if (act == 1 + A_SCARLET) setScarlet(via);
            if (act == 1 + A_PAUSE && GetTickCount64() - lastPause > 800) { lastPause = GetTickCount64(); setMode(g_mode != 1, "menu key"); }
            if (want >= 0 && want != (g_mode == 1)) setMode((int)want, g_modOff ? "switched off in the menu's list" : "menu switch");
        }
        if (g_modeIni == 1 && !g_hostBusy && gameHasFocus()) {
            // style keys only in play (as the D-pad): in a game menu, a book or storage the key is the game's
            int live = !g_inputHooks || inputLive();
            for (int s = 0; s < NSTYLE; s++) if (pressed[K_STYLE0 + s] && live) setStyle(s, "key");
            if (pressed[K_SCARLET] && live) setScarlet("key");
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
            if (live != liveLogged && liveLogs < 200) {
                liveLogged = live;
                if (++liveLogs == 200) dlog("input: (no more in-play notes this session)");
                else dlog("input: %s", live ? "in play: D-pad and keys are ours" :
                          g_hostBusy ? "Crimson Mod Menu is open: D-pad and keys as is" :
                          g_menuNow ? "a game menu is open: D-pad and keys as is" :
                          gameScreenSeen() ? "a game screen (e.g. a book) is open: D-pad and keys as is" :
                          g_modOff ? "switched off in the menu's list: D-pad and keys as is" :
                          noKeysSeen() ? "a screen such as storage or cooking (PassWhenNoKeysMs): D-pad and keys as is" :
                          "no checks of the controlled hero (a menu, loading, or a hero Heroes= leaves alone): D-pad and keys as is");
            }
        }
        {
            // the controlled hero, and whether its key checks stop (a screen with the input; for PassWhenNoKeysMs)
            static LONG heroLogged = -1;
            static int heroLogs = 0, quietLogged = 0, quietLogs = 0;
            LONG ch = g_ctrlByKeys ? g_ctrlHero : HERO_KLIFF;
            if (ch != heroLogged && heroLogs < 200) {
                heroLogged = ch;
                if (++heroLogs == 200) dlog("HERO: (no more notes this session)");
                else dlog("HERO: you control %s%s", g_styleName[(ch - 1) % NSTYLE],
                          !g_ctrlByKeys ? " (key checks not watched: Kliff only)" :
                          g_heroOn[(ch - 1) % NSTYLE] ? ": the styles apply to it" : ": Heroes= leaves it as it is");
            }
            int quiet = noKeysSeen();
            if (quiet != quietLogged && quietLogs < 300) {
                quietLogged = quiet;
                if (++quietLogs == 300) dlog("screen: (no more notes this session)");
                else if (quiet) dlog("screen: the controlled hero asks only equipment checks (storage, cooking, ...): D-pad and keys as is");
                else dlog("screen: closed (it asks key or skill checks again)");
            }
        }
        LONG sn = g_suspNow;
        if (sn != suspLogged) {
            suspLogged = sn;
            char list[64] = ""; size_t len = 0;
            for (int i = 0; i < g_nSuspend && len + 4 < sizeof(list); i++)
                if (sn & (1 << i)) len += (size_t)_snprintf_s(list + len, sizeof(list) - len, _TRUNCATE, " %d", i + 1);
            if (g_suspDry) dlog("PROBES true:%s", sn ? list : " none");
            else if (sn) dlog("PAUSED (SuspendWhen%s true): the controlled hero is itself", list);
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
        static const char* const wavKey[NVSET][NSOUND] = { { "KliffWav", "DamianeWav", "OongkaWav", "SwitchWav", "ScarletWav" },
                                                           { "KliffWavDMC", "DamianeWavDMC", "OongkaWavDMC", "SwitchWavDMC", "ScarletWavDMC" } };
        for (int vs = 0; vs < NVSET; vs++) {
            for (int s = 0; s < NSOUND; s++) {
                char def[MAX_PATH];
                _snprintf_s(def, sizeof(def), _TRUNCATE, s == SND_SCARLET ? "%s_sounds\\%s_%s*.wav" : "%s_sounds\\%s_%s.wav",
                            MOD_FILE, g_soundName[s], g_vsetName[vs]);
                // kept as written (a list, patterns): wavLoad puts each relative path next to the ASI
                GetPrivateProfileStringA(SEC, wavKey[vs][s], def, g_wav[vs][s], WAVSPEC, ini);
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
        // the Crimson Scarlet style (scarlet.h) and Kliff's flight for everyone: before settingsReset, the menu's defaults
        g_csOn = g_csDef = readIniInt(ini, "ScarletLink", 1) != 0;
        char t[64];
        GetPrivateProfileStringA(SEC, "ScarletStyle", "Damiane", t, sizeof(t), ini);
        g_csStyle = parseStyle(t, ST_DAMIANE);
        GetPrivateProfileStringA(SEC, "ScarletWeapon", "TwoHand", t, sizeof(t), ini);
        g_csSetDef = eqParseSet(t);
        if (g_csSetDef < 0) { dlog("note: ScarletWeapon=%s is not None, OneHand or TwoHand: TwoHand", t); g_csSetDef = WS_TWO; }
        g_csSet = (LONG)g_eqSetHash[g_csSetDef];
        g_flightOn = g_flightDef = readIniInt(ini, "FlightKliff", 1) != 0;
        char list[512], *ctxp = 0;
        // crow wing / shield glider / rocket pack: start, wing, move fast, super dash; Kliff's dash, Oongka's vertical boost
        GetPrivateProfileStringA(SEC, "FlightSkills",
                                 "15036,15065,15066,15027,15028,10355,10244,15031,10356,10245,15045,15046,15048,15029,10246,10264",
                                 list, sizeof(list), ini);
        for (char* k = strtok_s(list, ", ", &ctxp); k && g_nFlight < 48; k = strtok_s(0, ", ", &ctxp)) {
            uint32_t v = (uint32_t)strtoul(k, 0, 0); if (v) g_flightSkills[g_nFlight++] = v;
        }
        // Kliff's crow wing skills: start, wing, move, move fast, dash, super dash, enhanced
        GetPrivateProfileStringA(SEC, "FlightKliffSkills", "15036,15027,15028,15031,15029,15045,10264", list, sizeof(list), ini);
        ctxp = 0;
        for (char* k = strtok_s(list, ", ", &ctxp); k && g_nFlightKliff < 24; k = strtok_s(0, ", ", &ctxp)) {
            uint32_t v = (uint32_t)strtoul(k, 0, 0); if (v) g_flightKliff[g_nFlightKliff++] = v;
        }
        dlog("Crimson Scarlet style %s (%s style, %s weapons); Kliff's flight for everyone %s (%d flight skills, %d of Kliff's; "
             "not in the Scarlet style)", g_csOn ? "on (when that mod is there)" : "off", g_styleName[g_csStyle], g_eqSetName[g_csSetDef],
             g_flightOn ? "on" : "off", g_nFlight, g_nFlightKliff);
    }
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
        GetPrivateProfileStringA(SEC, "ElementKeys", "5,6,7,8", list, sizeof(list), ini);
        static const char* const elemDef[NELEM] = { "5", "6", "7", "8" };   // 4 is the Scarlet key (0.7.7)
        for (int d = 0; d < NELEM; d++) setText(g_elemDef[d], elemDef[d]);
        for (char* k = strtok_s(list, ", ", &ctxp); k && e < NELEM; k = strtok_s(0, ", ", &ctxp)) setText(g_elemDef[e++], k);
        if (e < NELEM && e == 3 && !strcmp(g_elemDef[0], "4")) setText(g_elemDef[3], "7");   // an older ini lists 3: the 4th is 7
        if (elemMigrate(g_elemDef, g_keyText[K_SCARLET]))
            dlog("note: ElementKeys 4,5,6,7 (the default before 0.7.7) taken as 5,6,7,8: 4 is the Scarlet key (ScarletKey)");
        g_defVoice = g_voiceOn;
        g_defVoiceSet = (int)g_voiceSet; g_defVol = (int)g_voiceVol;
        g_defToast = readIniInt(ini, "StyleNotice", 1) != 0;
        settingsReset(NULL);
        dlog("input: InputHooks=%d, D-pad styles %s (Down = Crimson Scarlet when that mod is there; the game's own D-pad: %s + a direction), elemental keys %s: %s / %s / %s / %s -> 1 / 2 / 3 / 4, in play = a check of the controlled hero within %d ms",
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
            GetPrivateProfileStringA("Saved", "Scarlet", "0", t, sizeof(t), g_savedIni);
            g_csActive = t[0] == '1' && g_style == g_csStyle;
        }
        dlog("style: %s%s (%s)", g_styleName[g_style], g_csActive ? ", the Crimson Scarlet style (once that mod is found)" : "",
             fromSaved ? "last choice, from " MOD_FILE "_saved.ini" : "from the ini");
    }
    // SuspendWhen=414:2183514B:3208FD35:0, ...  (type in decimal, words in hex, as in the log)
    readProbes(ini, "SuspendWhen", "", g_suspend, &g_nSuspend, 16);
    readProbes(ini, "PassWhenSeen", "234:33:67612A43:0,234:7F:68C60AFE:0,234:81:1E452454:0", g_pass, &g_nPass, 32);
    {
        int n = 0;
        for (int i = 0; i < g_nPass; i++) {
            if (g_pass[i].n[0] == T_KEYCHECK) g_pass[n++] = g_pass[i];
            else dlog("note: PassWhenSeen t%u: only key checks (t234) are watched, left out", g_pass[i].n[0]);
        }
        g_nPass = n;
        dlog("PassWhenSeen: %d key checks (while one runs for the controlled hero: D-pad and keys as is)", g_nPass);
        g_passNoKeysMs = readIniInt(ini, "PassWhenNoKeysMs", 300);
        if (g_passNoKeysMs < 0) g_passNoKeysMs = 0;
        readProbes(ini, "PassIgnoreKeys", "234:4B:FC1F3C80:0", g_passIgnore, &g_nPassIgnore, 16);
        if (g_passNoKeysMs) dlog("PassWhenNoKeysMs=%d: D-pad and keys as is while the controlled hero asks only equipment checks "
                                 "(no key check but %d ignored ones, no character / skill check) for that long: storage, cooking", g_passNoKeysMs, g_nPassIgnore);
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
    g_logIdle = readIniInt(ini, "LogIdleHeroes", readIniInt(ini, "LogDamiane", 0) || readIniInt(ini, "LogOongka", 0));
    g_skillGate = readIniInt(ini, "StyleSkillsUsable", readIniInt(ini, "DamianeSkillsUsable", 1));
    g_blackBox = readIniInt(ini, "BlackBox", 0);
    g_eqWatch = readIniInt(ini, "EquipWatch", 0);
    if (g_eqWatch) dlog("equip watch on (diagnostic, read only): Kliff's equipment slots are logged when they change");
    g_invScan = g_eqWatch ? readIniInt(ini, "InvScan", 0) : 0;
    if (g_invScan) dlog("inventory scan on (diagnostic, read only): the mark key searches Kliff's memory for item numbers seen in the slots");
    equipReadIni(ini);
    {
        // Heroes=Kliff,Damiane,Oongka: the heroes the styles apply to when you control them (Kliff = as before 0.7.6)
        char list[128], *ctxp = 0; int any = 0, on[NSTYLE] = { 0, 0, 0 };
        GetPrivateProfileStringA(SEC, "Heroes", "Kliff,Damiane,Oongka", list, sizeof(list), ini);
        for (char* t = strtok_s(list, ", ", &ctxp); t; t = strtok_s(0, ", ", &ctxp)) {
            if (!_stricmp(t, "None")) { any = 1; continue; }
            int s = parseStyle(t, -1);
            if (s >= 0) { on[s] = 1; any = 1; } else dlog("note: Heroes: %s is not Kliff, Damiane or Oongka", t);
        }
        for (int s = 0; s < NSTYLE; s++) g_heroOn[s] = g_heroDef[s] = any ? on[s] : 1;
        g_ctrlSwitchMs = readIniInt(ini, "CtrlSwitchMs", 300);
        if (g_ctrlSwitchMs < 0) g_ctrlSwitchMs = 0;
        if (g_ctrlSwitchMs > 5000) g_ctrlSwitchMs = 5000;
        dlog("heroes: the styles apply to Kliff %s, Damiane %s, Oongka %s, when you control them (the hero whose key checks run; a switch after %d ms without the last one's)",
             g_heroOn[0] ? "yes" : "no", g_heroOn[1] ? "yes" : "no", g_heroOn[2] ? "yes" : "no", g_ctrlSwitchMs);
    }
    // her shield glider = his crow wing, her air jump = his double jump;
    // his rocket pack = Kliff's crow wing, his double jump / jump step = Kliff's
    readTraversal(ini, "TraversalMap", "15065:15036,10355:15027,10356:15031,15046:15045,10323:10070", ST_DAMIANE);
    readTraversal(ini, "OongkaTraversalMap", "15066:15036,10244:15027,10245:15031,15048:15045,10235:10070,10116:10161,10246:15029",
                  ST_OONGKA);
    readSkillList(ini, "ExtraSkills", ST_DAMIANE);
    readSkillList(ini, "OongkaExtraSkills", ST_OONGKA);
    {
        // rocket pack: 10246 vertical boost, 10245 move fast, 15048 super dash
        static const char* const key[NSTYLE] = { "KliffForceSkills", "DamianeForceSkills", "OongkaForceSkills" };
        static const char* const def[NSTYLE] = { "", "", "10246,10245,15048" };
        for (int s = ST_KLIFF; s < NSTYLE; s++) {
            char list[1024]; char* ctxp = 0;
            GetPrivateProfileStringA(SEC, key[s], def[s], list, sizeof(list), ini);
            for (char* t = strtok_s(list, ", ", &ctxp); t && g_nForce[s] < 64; t = strtok_s(0, ", ", &ctxp)) {
                uint32_t k = (uint32_t)strtoul(t, 0, 0);
                if (k) g_forceSkills[s][g_nForce[s]++] = k;
            }
        }
        dlog("force-usable skills: Kliff %d, Damiane %d, Oongka %d", g_nForce[ST_KLIFF], g_nForce[ST_DAMIANE], g_nForce[ST_OONGKA]);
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
    {
        char list[128], *ctxp = 0;
        GetPrivateProfileStringA(SEC, "OongkaInHandHeroes", "Kliff", list, sizeof(list), ini);
        for (int h = 0; h < NSTYLE; h++) g_inHandHero[h] = 0;
        for (char* t = strtok_s(list, ", ", &ctxp); t; t = strtok_s(0, ", ", &ctxp)) { int h = parseStyle(t, -1); if (h >= 0) g_inHandHero[h] = 1; }
    }
    g_inHandMs[ST_OONGKA] = readIniInt(ini, "OongkaInHandMs", 2000);
    if (g_inHandMs[ST_OONGKA] < 100) g_inHandMs[ST_OONGKA] = 100;
    if (g_inHandMs[ST_OONGKA] > 10000) g_inHandMs[ST_OONGKA] = 10000;
    // the ranged-weapon slot ("subweapon"): a real cannon there turns the in-hand fake off
    g_nRealSlot[ST_OONGKA]  = readHashList(ini, "OongkaRealCannonSlot", "subweapon", g_realSlot[ST_OONGKA], 8);
    g_nRealSlot[ST_DAMIANE] = readHashList(ini, "DamianeRealCannonSlot", "", g_realSlot[ST_DAMIANE], 8);
    dlog("fake equipment: Oongka %d types (first %08X), %d slots (first %08X); Damiane %d types, %d slots; in hand: Oongka %d, while firing %d skills for %d ms (for Kliff %s, Damiane %s); real cannon slot %08X",
         g_nFakeEquip[ST_OONGKA], g_fakeEquip[ST_OONGKA][0], g_nFakeSlot[ST_OONGKA], g_fakeSlot[ST_OONGKA][0],
         g_nFakeEquip[ST_DAMIANE], g_nFakeSlot[ST_DAMIANE], g_fakeInHand[ST_OONGKA],
         g_nInHandSkills[ST_OONGKA], g_inHandMs[ST_OONGKA], g_inHandHero[ST_KLIFF] ? "yes" : "no", g_inHandHero[ST_DAMIANE] ? "yes" : "no",
         g_nRealSlot[ST_OONGKA] ? g_realSlot[ST_OONGKA][0] : 0);
    HANDLE th = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (th) CloseHandle(th);
    return TRUE;
}

#ifdef CSS_SOUNDTEST
// test exe: cl /DCSS_SOUNDTEST ... ; test.exe Kliff.wav Damiane.wav Oongka.wav Switch.wav reads them (nothing is played)
int main(int argc, char** argv) {
    InitializeCriticalSection(&g_logCs);
    g_log = stdout;
    for (int s = 0; s < NSOUND && s + 1 < argc; s++) { strncpy_s(g_wav[VS_FAST][s], WAVSPEC, argv[s + 1], _TRUNCATE); wavLoad(VS_FAST, s); }
    if (argc > 6) { strncpy_s(g_wav[VS_DMC][SND_SCARLET], WAVSPEC, argv[6], _TRUNCATE); wavLoad(VS_DMC, SND_SCARLET); }   // the 6th: ScarletWavDMC
    printf("loaded: Fast Scarlet %d, DMC Scarlet %d\n", g_wavN[VS_FAST][SND_SCARLET], g_wavN[VS_DMC][SND_SCARLET]);
    // the pick: 3000 plays of each sound with several files, never the same twice in a row
    for (int s = 0; s < NSOUND; s++) {
        int n = g_wavN[VS_FAST][s];
        if (n < 2) continue;
        int prev = -1, bad = 0, cnt[NVAR] = { 0 }, after[NVAR][NVAR] = { { 0 } };
        printf("%s:", g_soundName[s]);
        for (int i = 0; i < 3000; i++) {
            int k = wavPick(n, g_wavLast[VS_FAST][s] - 1);
            g_wavLast[VS_FAST][s] = k + 1;
            if (k == prev) bad++;
            if (prev >= 0) after[prev][k]++;
            prev = k;
            cnt[k]++;
            if (i < 15) printf(" %d", k + 1);
        }
        printf(" ...  repeats %d; counts", bad);
        for (int k = 0; k < n; k++) printf(" #%d %d", k + 1, cnt[k]);
        printf("; after #1:");
        for (int k = 0; k < n; k++) printf(" %d", after[0][k]);
        printf("\n");
    }
    return 0;
}
#endif
