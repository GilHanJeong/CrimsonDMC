// ---- Crimson Scarlet: its moves as a style of their own (ScarletLink, the menu) ----------------
// Crimson Scarlet (CrimsonScarlet.asi 0.8.7 by CS; this link is made with the author's permission)
// plays its Hwando moves in place of Damiane's (phw) nodes while the player has the Hwando drawn.
// Its stance runtime has one switch, a byte read at every call of each of its hooks (0: the game's
// own node) and by the five functions Kinetic's Combat Tweaks calls; Scarlet writes it once, from
// its ini (Enabled), when it starts. Found 2026-12-30 by reading the ASI (not run): the byte at
// RVA 0x1381B8 and Gate at 0x1381B4 in the build of 12-12 (PE timestamp 6B1CF06C).
//
// Here the Scarlet style (D-pad Down, ScarletKey) sets that byte to 1, and the other styles to 0, so
// the Hwando is a plain greatsword until Down is pressed. Our swap paused, the mod off in the menu's
// list or ScarletLink off: the byte is Scarlet's own ini value again (its own behaviour).
// Nothing is written before the build is checked: PE timestamp, image size, and two of Scarlet's own
// instructions that read those two addresses (mov ebx,[Gate] at RVA 0x30EE7, movzx esi,[Enabled]
// at RVA 0x30EED). Another build: the Scarlet style is off and the log says so. Only that one byte
// is written; no code of Scarlet's or the game's is changed and nothing of the game's is called.

#define CS_TIMESTAMP    0x6B1CF06Cu
#define CS_IMAGESIZE    0x1D7000u
#define CS_GATE_RVA     0x1381B4u
#define CS_ENABLED_RVA  0x1381B8u
#define CS_READGATE_RVA 0x30EE7u   // 8B 1D rel32: mov ebx,[Gate]
#define CS_READEN_RVA   0x30EEDu   // 0F B6 35 rel32: movzx esi,byte ptr [Enabled]

static volatile LONG g_csOn = 1;          // ScarletLink / the menu: the Scarlet style is offered
static int g_csDef = 1;
static int g_csStyle = ST_DAMIANE;        // ScarletStyle: the style it plays in (Scarlet replaces Damiane's nodes)
static volatile LONG g_csSet = 0;         // ScarletWeapon: the weapon set it takes (the Hwando is two-handed)
static int g_csSetDef = WS_TWO;           // the menu's default (WS_*)
static volatile BYTE* g_csByte;           // Scarlet's switch, 0 = not found
static BYTE g_csIniEnabled = 1;           // Scarlet's own ini value
static ULONGLONG g_csStart;

// the Scarlet style can be chosen (and the D-pad Down / its key are ours)
static int scarletPadOn(void) { return g_csOn && g_csState == 1; }

// worker, about once a second for the first two minutes
static void csFind(void) {
    if (g_csState) return;
    if (!g_csStart) g_csStart = GetTickCount64();
    HMODULE m = GetModuleHandleW(L"CrimsonScarlet.asi");
    if (!m) {
        if (GetTickCount64() - g_csStart > 120000) {
            InterlockedExchange(&g_csState, -1);
            dlog("Crimson Scarlet: not loaded: no Scarlet style (D-pad Down and its key stay the game's)");
        }
        return;
    }
    const uint8_t* b = (const uint8_t*)m;
    const char* why = 0;
    uint32_t ts = 0, size = 0, gate = 0;
    BYTE en = 0;
    __try {
        const IMAGE_NT_HEADERS64* nt = (const IMAGE_NT_HEADERS64*)(b + ((const IMAGE_DOS_HEADER*)b)->e_lfanew);
        ts = nt->FileHeader.TimeDateStamp; size = nt->OptionalHeader.SizeOfImage;
        if (ts != CS_TIMESTAMP || size != CS_IMAGESIZE) why = "another build than 0.8.7 of 12-12";
        else {
            const uint8_t* p = b + CS_READGATE_RVA;
            const uint8_t* q = b + CS_READEN_RVA;
            int32_t r1, r2;
            memcpy(&r1, p + 2, 4); memcpy(&r2, q + 3, 4);
            if (p[0] != 0x8B || p[1] != 0x1D || (uint32_t)((int64_t)CS_READGATE_RVA + 6 + r1) != CS_GATE_RVA ||
                q[0] != 0x0F || q[1] != 0xB6 || q[2] != 0x35 || (uint32_t)((int64_t)CS_READEN_RVA + 7 + r2) != CS_ENABLED_RVA)
                why = "its code does not read the switch where this build expects it";
            else {
                gate = *(const uint32_t*)(b + CS_GATE_RVA);
                en = b[CS_ENABLED_RVA];
                if (gate > 2 || en > 1) why = "its switch holds an unexpected value";
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { why = "its image could not be read"; }
    if (why) {
        InterlockedExchange(&g_csState, -1);
        dlog("Crimson Scarlet: found (PE timestamp %08X, image %X) but %s: no Scarlet style, nothing written", ts, size, why);
        return;
    }
    char path[MAX_PATH] = "";
    GetModuleFileNameA(m, path, MAX_PATH);
    char* dot = strrchr(path, '.');
    if (dot) strcpy_s(dot, (size_t)(path + MAX_PATH - dot), ".ini");
    g_csIniEnabled = GetPrivateProfileIntA("ScarletStance", "Enabled", 1, path) != 0;
    if (!g_csIniEnabled) {
        InterlockedExchange(&g_csState, -1);
        dlog("Crimson Scarlet: off in its own ini (Enabled=0): left alone, no Scarlet style");
        return;
    }
    g_csByte = (volatile BYTE*)(b + CS_ENABLED_RVA);
    InterlockedExchange(&g_csState, 1);
    dlog("Crimson Scarlet 0.8.7 found (switch at +%X now %u, Gate %u): the Scarlet style is %s (%s style, %s weapons); "
         "its moves only in that style",
         CS_ENABLED_RVA, en, gate, g_csOn ? "on" : "off in the settings", g_styleName[g_csStyle], g_eqSetName[eqSetIndex((uint32_t)g_csSet)]);
}

// worker (and right after a switch): the byte as it should be now
static void csTick(void) {
    if (g_csState != 1 || !g_csByte) return;
    int own = !g_csOn || g_mode != 1 || g_modOff;
    BYTE want = own ? g_csIniEnabled : (BYTE)(g_csActive ? 1 : 0);
    static int logged = -1, logs = 0;
    __try {
        if (*g_csByte != want) *g_csByte = want;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedExchange(&g_csState, -1);
        dlog("Crimson Scarlet: its switch could not be written: no Scarlet style until restart");
        return;
    }
    int now = own ? 2 : want;
    if (now != logged && logs < 300) {
        logged = now;
        if (++logs == 300) dlog("Crimson Scarlet: (no more notes this session)");
        else dlog("Crimson Scarlet: its moves %s", now == 2 ? "as Scarlet itself sets them (our swap off, or the Scarlet link off)" :
                  now ? "on (Scarlet style)" : "off (another style: the Hwando is a plain greatsword)");
    }
}
