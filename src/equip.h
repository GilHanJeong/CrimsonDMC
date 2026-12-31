// equip.h - each style can take its own weapon set (one-handed or two-handed), and the current
// style's key pressed once more switches one-handed <-> two-handed.
// On a style switch this asks the game to change the controlled hero's current equipment slot, the way its
// radial menu does, without the menu. ini KliffWeapon / DamianeWeapon / OongkaWeapon (also in the
// mod menu): None (leave it), OneHand (slot "mainweapon"), TwoHand (slot "auxweapon").
// WeaponSwitch=1: the same style's key again switches to the other set (and plays the Switch voice).
// WeaponSwap=0 turns both off (the weapon stays as it is).
//
// Found 2026-12-24 (exe 4090): 0x1423E7600 (a jump to 0x14C78DBA0) changes the current slot:
// (equipment object, &error, &slot hash, &index, flag). With flag 1 it also sets the selected set
// (+0xAC), as the radial does. It checks first whether a change is allowed now (error otherwise),
// takes the character's lock and tells the game the slot changed (vtable +0x200).
// The radial test (17:42 log): left / right-hand gear = mainweapon #0, two-handed = auxweapon #0.
//
// The call is made from the game's own thread, inside a check of the controlled hero's (the real
// character 1, 4 or 6, not a Kliff clone; after the game's handler has returned), never from this
// mod's thread. Since 0.7.6 also for Damiane and Oongka (the same object kind: the vtable is checked).
// A refused change is tried again every 100 ms for EquipRetryMs. After a change, a skill in
// progress may put its own set back (test 18:00:04, 0.1 s later): for EquipHoldMs the wanted set
// is put in again, at most EquipReapplyMax times. Needs eqwatch.h (eqOf, readable, slotName).

#define CHANGESLOT_RVA      0x23E7600u
#define CHANGESLOT_BODY_RVA 0xC78DBA0u
#define EQ_MAIN   0x4425304Du   // mainweapon: the left / right-hand gear
#define EQ_AUX    0x7AA1C455u   // auxweapon: the two-handed weapon
#define EQ_SWITCH 0xFFFFFFFFu   // a switch: the other set, decided when the call is made
typedef uint32_t* (__fastcall *ChangeSlotFn)(void* eq, uint32_t* err, const uint32_t* hash,
                                             const uint32_t* index, uint8_t flag);

enum { WS_NONE, WS_ONE, WS_TWO, NWSET };
static const uint32_t g_eqSetHash[NWSET] = { 0, EQ_MAIN, EQ_AUX };
static const char* const g_eqSetName[NWSET] = { "None", "OneHand", "TwoHand" };
static volatile uint32_t g_eqSet[NSTYLE];    // slot hash per style, 0 = leave it
static int g_eqDef[NSTYLE];                  // the ini's choice (WS_*), the menu's default
static volatile LONG g_eqOn = 1;             // weapon swap at all (the sets and the switch)
static int g_eqDefOn = 1;
static volatile LONG g_eqSwitchOn = 1;       // the same style's key switches the set
static int g_eqDefSwitch = 1;
static uint32_t g_eqVtRva = 0x5BA8648u;      // the equipment object's vtable (checked before a call)
static int g_eqRetryMs = 3000, g_eqHoldMs = 2000, g_eqReapplyMax = 3;
static volatile LONG g_eqWant = -1;          // style whose weapon set is wanted, -1 = none
static volatile LONG g_eqTarget;             // the slot hash wanted (EQ_SWITCH: not decided yet)
static volatile LONG g_eqIsSwitch;           // the request is a switch (a notice when it is done)
static volatile LONG g_eqSeq;                // counts the requests
static volatile LONG g_eqNotice;             // to the worker: 1 one-handed, 2 two-handed, 3 not switched
static volatile ULONGLONG g_eqUntil, g_eqNextTry, g_eqHoldUntil;
static volatile LONG g_eqDone;               // 1 = changed, now holding it for EquipHoldMs
static volatile LONG g_eqBusy;               // one call at a time
static volatile ULONGLONG g_eqCallAt;        // when a call into the game started (0 = none)
static volatile LONG g_eqOff;                // 1 = turned off after a fault
static uint32_t g_eqLastErr;
static int g_eqTries, g_eqReapplied;

static int eqSetIndex(uint32_t h) {
    for (int i = 0; i < NWSET; i++) if (g_eqSetHash[i] == h) return i;
    return WS_NONE;
}

static const char* eqTargetName(uint32_t t) { return t == EQ_SWITCH ? "the other set" : slotName(t); }

// the game's error codes are numbers it gives out at start: read them to name an error
static const char* eqErrName(uint32_t e) {
    static const struct { uint32_t rva; const char* n; } t[] = {
        { 0x7034C2Cu, "BlockChangeEquipSlotNo" }, { 0x7033C14u, "InvalidEquipSlotNo" },
        { 0x70348A4u, "AlreadyEquipSlot" }, { 0x7034A90u, "CantEquipItem" },
        { 0x7033F14u, "DontEquipItem" }, { 0x7033F18u, "DontSwapEquipItem" },
    };
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        uint32_t v = 0;
        if (g_base + t[i].rva + 4 > g_imageEnd) continue;
        __try { v = *(volatile uint32_t*)(g_base + t[i].rva); } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0; }
        if (v && v == e) return t[i].n;
    }
    return "?";
}

// WS_* for an ini value, -1 = not one this mod knows
static int eqParseSet(const char* v) {
    char t[64]; size_t n = 0;
    while (*v == ' ' || *v == '\t') v++;
    for (; v[n] && v[n] != ' ' && v[n] != ';' && n < sizeof(t) - 1; n++) t[n] = (char)tolower((unsigned char)v[n]);
    t[n] = 0;
    if (!t[0] || !strcmp(t, "none") || !strcmp(t, "0")) return WS_NONE;
    if (!strcmp(t, "onehand") || !strcmp(t, "mainweapon")) return WS_ONE;
    if (!strcmp(t, "twohand") || !strcmp(t, "auxweapon")) return WS_TWO;
    return -1;
}

static int iniInt(const char* ini, const char* key, int def, int lo, int hi) {
    int v = (int)GetPrivateProfileIntA(MOD_FILE, key, def, ini);
    return v < lo ? lo : v > hi ? hi : v;
}

static void equipReadIni(const char* ini) {
    static const char* const key[NSTYLE] = { "KliffWeapon", "DamianeWeapon", "OongkaWeapon" };
    char v[64];
    for (int s = 0; s < NSTYLE; s++) {
        GetPrivateProfileStringA(MOD_FILE, key[s], "None", v, sizeof(v), ini);
        int w = eqParseSet(v);
        if (w < 0) { dlog("note: %s=%s is not None, OneHand or TwoHand: None", key[s], v); w = WS_NONE; }
        g_eqDef[s] = w;
        g_eqSet[s] = g_eqSetHash[w];
    }
    g_eqDefOn = iniInt(ini, "WeaponSwap", 1, 0, 1);
    g_eqOn = g_eqDefOn;
    g_eqDefSwitch = iniInt(ini, "WeaponSwitch", 1, 0, 1);
    g_eqSwitchOn = g_eqDefSwitch;
    GetPrivateProfileStringA(MOD_FILE, "EquipObjectVtable", "0x5BA8648", v, sizeof(v), ini);
    g_eqVtRva = (uint32_t)strtoul(v, 0, 16);
    g_eqRetryMs = iniInt(ini, "EquipRetryMs", 3000, 100, 10000);
    g_eqHoldMs = iniInt(ini, "EquipHoldMs", 2000, 0, 10000);
    g_eqReapplyMax = iniInt(ini, "EquipReapplyMax", 3, 0, 10);
    dlog("weapon swap %s: Kliff %s, Damiane %s, Oongka %s; the same style key again switches one-hand / two-hand: %s; "
         "tried for %d ms, held for %d ms (put in again up to %d times)",
         g_eqOn ? "on" : "off", g_eqSetName[g_eqDef[0]], g_eqSetName[g_eqDef[1]], g_eqSetName[g_eqDef[2]], g_eqSwitchOn ? "on" : "off",
         g_eqRetryMs, g_eqHoldMs, g_eqReapplyMax);
}

// the game's code there is what was read: the jump at 0x1423E7600 and the start of its target
static int eqCodeOk(void) {
    static const uint8_t body[16] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10,
                                      0x48, 0x89, 0x74, 0x24, 0x20, 0x57 };
    static int ok = -1;
    if (ok >= 0) return ok;
    ok = 0;
    __try {
        const uint8_t* p = (const uint8_t*)(g_base + CHANGESLOT_RVA);
        int32_t rel; memcpy(&rel, p + 1, 4);
        if (p[0] == 0xE9 && CHANGESLOT_RVA + 5 + (uint32_t)rel == CHANGESLOT_BODY_RVA &&
            !memcmp((const void*)(g_base + CHANGESLOT_BODY_RVA), body, sizeof(body))) ok = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
    if (!ok) dlog("EQUIP SET: the game's slot change code is not what this build was made for: weapon sets off");
    return ok;
}

static int eqUsable(void) {
    if (g_eqOff || !g_eqOn) return 0;
    if (!eqCodeOk()) { InterlockedExchange(&g_eqOff, 1); return 0; }
    return 1;
}

// this mod's thread: notes what is wanted (the game's thread does it)
static void eqStart(int style, uint32_t target, int isSwitch) {
    InterlockedExchange(&g_eqWant, -1);   // the fields below belong to the new request
    InterlockedIncrement(&g_eqSeq);
    InterlockedExchange(&g_eqTarget, (LONG)target);
    InterlockedExchange(&g_eqIsSwitch, isSwitch);
    g_eqUntil = GetTickCount64() + (ULONGLONG)g_eqRetryMs;
    g_eqNextTry = 0;
    g_eqLastErr = 0xFFFFFFFFu;
    g_eqTries = 0; g_eqReapplied = 0;
    InterlockedExchange(&g_eqDone, 0);
    InterlockedExchange(&g_eqWant, style);
}

// a set for this style (the Scarlet style: its own set)
static void equipRequestSet(int style, uint32_t t) {
    if (!t || !eqUsable()) { InterlockedExchange(&g_eqWant, -1); return; }
    eqStart(style, t, 0);
}

// on a style switch: the style's own set
static void equipRequest(int style) { equipRequestSet(style, g_eqSet[style]); }

// the same style's key again: the other set. 0 = not done (off), the key acts as before
static int equipSwitchRequest(int style) {
    if (!g_eqSwitchOn || !eqUsable()) return 0;
    eqStart(style, EQ_SWITCH, 1);
    return 1;
}

// is the check's owner the real hero (character 1, 4 or 6; not a Kliff clone)? asks the game's t592 handler
static int isRealHero(int own, void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    if (own < 0 || own >= NSTYLE) return 0;
    uint32_t fake[8] = { T_CHARACTER, 0, g_styleChar[own], 0, 0, 0, 0, 0 };
    void* p = fake;
    uint8_t r = 1;
    __try { r = g_hooks[0].orig(ctx, &p, a3, a4, a5, a6, a7); } __except (EXCEPTION_EXECUTE_HANDLER) { r = 1; }
    return r == 0;
}

// ends the request, unless a newer one came in meanwhile
static void eqFinish(LONG want, LONG seq) {
    if (g_eqSeq == seq) InterlockedCompareExchange(&g_eqWant, -1, want);
}

// inside a check of the controlled hero's (the game's thread), after the game's handler has returned
static void equipTick(int own, void* ctx, void* a3, void* a4, uint8_t a5, void* a6, void* a7) {
    if (g_eqWant < 0 || g_eqOff || !g_eqOn) return;
    ULONGLONG now = GetTickCount64();
    if (now < g_eqNextTry) return;
    if (InterlockedCompareExchange(&g_eqBusy, 1, 0) != 0) return;
    LONG seq = g_eqSeq;
    LONG want = g_eqWant;
    if (want < 0 || want >= NSTYLE || !isRealHero(own, ctx, a3, a4, a5, a6, a7)) { InterlockedExchange(&g_eqBusy, 0); return; }
    uint32_t target = (uint32_t)g_eqTarget;
    int isSwitch = g_eqIsSwitch != 0;
    int done = g_eqDone;
    if (done && now > g_eqHoldUntil) { eqFinish(want, seq); InterlockedExchange(&g_eqBusy, 0); return; }
    if (!done && now > g_eqUntil) {
        dlog("EQUIP SET: gave up (%s style, %s%s): the game refused for %d ms, %d tries (last error %u %s)",
             g_styleName[want], isSwitch ? "switch to " : "", eqTargetName(target), g_eqRetryMs, g_eqTries, g_eqLastErr,
             eqErrName(g_eqLastErr));
        if (isSwitch) InterlockedExchange(&g_eqNotice, 3);
        eqFinish(want, seq); InterlockedExchange(&g_eqBusy, 0);
        return;
    }
    g_eqNextTry = now + (done ? 50 : 100);
    uintptr_t eq = eqOf(ctx);
    uintptr_t vt = 0;
    uint32_t ac = 0, b0 = 0;
    if (eq && readable(eq) && readable(eq + 0xB8)) {
        __try {
            vt = *(volatile uintptr_t*)eq;
            ac = *(volatile uint32_t*)(eq + 0xAC);
            b0 = *(volatile uint32_t*)(eq + 0xB0);
        } __except (EXCEPTION_EXECUTE_HANDLER) { vt = 0; }
    }
    if (!vt || vt != g_base + g_eqVtRva) {   // not the object this was made for: never call
        if (g_eqLastErr != 0xFFFFFFFEu) {
            g_eqLastErr = 0xFFFFFFFEu;
            dlog("EQUIP SET: no equipment object of the expected kind here (object %p, vtable RVA %llX, want %X), waiting",
                 (void*)eq, (unsigned long long)(vt >= g_base && vt < g_imageEnd ? vt - g_base : 0), g_eqVtRva);
        }
        InterlockedExchange(&g_eqBusy, 0);
        return;
    }
    if (target == EQ_SWITCH) {   // a switch: two-handed now -> one-handed, else -> two-handed
        target = ac == EQ_AUX ? EQ_MAIN : EQ_AUX;
        if (InterlockedCompareExchange(&g_eqTarget, (LONG)target, (LONG)EQ_SWITCH) != (LONG)EQ_SWITCH || g_eqSeq != seq) {
            InterlockedExchange(&g_eqBusy, 0);   // a newer request came in
            return;
        }
        dlog("EQUIP SET: switch (%s style): selected %08X %s, in hand %08X %s -> %s", g_styleName[want], ac, slotName(ac),
             b0, slotName(b0), slotName(target));
    }
    if (ac == target && (b0 == 0 || b0 == target)) {   // the wanted set is (still) there
        if (!done) {
            dlog("EQUIP SET: %s style: %s is already the selected set (in hand %08X %s), nothing to do",
                 g_styleName[want], slotName(target), b0, slotName(b0));
            eqFinish(want, seq);
        }
        InterlockedExchange(&g_eqBusy, 0);
        return;
    }
    if (done) {   // changed, and the game put another set in since
        if (g_eqReapplied >= g_eqReapplyMax) {
            dlog("EQUIP SET: the game put %08X %s back again (%s style); left as it is after %d times",
                 ac, slotName(ac), g_styleName[want], g_eqReapplied);
            eqFinish(want, seq); InterlockedExchange(&g_eqBusy, 0);
            return;
        }
        g_eqReapplied++;
        dlog("EQUIP SET: the game put %08X %s back (in hand %08X %s); %s again (%d of %d)", ac, slotName(ac), b0,
             slotName(b0), slotName(target), g_eqReapplied, g_eqReapplyMax);
    }
    uint32_t err = 0, hash = target, index = 0;
    g_eqTries++;
    g_eqCallAt = now ? now : 1;
    __try {
        ((ChangeSlotFn)(g_base + CHANGESLOT_RVA))((void*)eq, &err, &hash, &index, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_eqCallAt = 0;
        InterlockedExchange(&g_eqOff, 1);
        InterlockedExchange(&g_eqWant, -1);
        dlog("EQUIP SET: the game's code faulted (%08X) in the slot change: weapon sets turned off until restart",
             GetExceptionCode());
        InterlockedExchange(&g_eqBusy, 0);
        return;
    }
    ULONGLONG took = GetTickCount64() - now;
    g_eqCallAt = 0;
    uint32_t ac2 = 0, b02 = 0;
    __try { ac2 = *(volatile uint32_t*)(eq + 0xAC); b02 = *(volatile uint32_t*)(eq + 0xB0); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
    if (!err) {
        if (!done) {
            dlog("EQUIP SET: %s style -> %s%s (%s; in hand %08X %s, was %08X %s; selected %08X %s, was %08X %s; try %d, %llu ms)",
                 g_styleName[want], slotName(target), isSwitch ? " (switch)" : "", g_styleName[own], b02, slotName(b02), b0, slotName(b0),
                 ac2, slotName(ac2), ac, slotName(ac), g_eqTries, (unsigned long long)took);
            if (isSwitch) InterlockedExchange(&g_eqNotice, target == EQ_AUX ? 2 : 1);
        }
        if (g_eqHoldMs > 0) {
            if (!done) { g_eqHoldUntil = now + (ULONGLONG)g_eqHoldMs; InterlockedExchange(&g_eqDone, 1); }
        } else eqFinish(want, seq);
    } else if (err != g_eqLastErr) {
        g_eqLastErr = err;
        dlog("EQUIP SET: the game refused for now (error %u %s, %s style -> %s), trying again", err, eqErrName(err),
             g_styleName[want], slotName(target));
    }
    InterlockedExchange(&g_eqBusy, 0);
}

// this mod's thread: tells if a call into the game has not come back
static void equipWatchdog(void) {
    static int warned;
    ULONGLONG at = g_eqCallAt;
    if (!at) { warned = 0; return; }
    if (!warned && GetTickCount64() - at > 2000) {
        warned = 1;
        dlog("EQUIP SET: a slot change call has not returned for 2 s (the game may be stuck in it)");
    }
}
