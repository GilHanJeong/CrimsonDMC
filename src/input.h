// ---- the game's input: D-pad styles and moved elemental keys --------------------------
// Only the game's own import entries are redirected (its IAT slots for XInputGetState,
// GetRawInputData and GetAsyncKeyState). Other mods and overlays (Crimson Mod Menu too)
// call these functions through their own imports and keep seeing the real input.
//
// Pad (DpadStyles=1):
//   Left / Up / Right       switch to Kliff / Damiane / Oongka; the game never sees them.
//   DpadGameButton + Left / Up / Right (default LB): the game's own Left / Up / Right,
//                           held as long as the direction (the button itself reaches the game too).
//   Down                    the Crimson Scarlet style (scarlet.h) when that mod is there; without it the game's.
//   DpadGameButton + Down   the game's own Down (with Crimson Scarlet).
// Keyboard:
//   the style keys, when plain keys (1, 2, 3; 4 for Scarlet when that mod is there), never reach the game;
//   ElementKeys (5, 6, 7, 8) reach the game as 1, 2, 3, 4, its elemental skill keys.
// Both only in play: the controlled hero's charts run (PlayGapMs), no game menu is open (GameMenuFlag), no book-like screen
// (PassWhenSeen; PassWhenNoKeysMs if set) and no menu, wheel or dialog of Crimson Mod Menu is open.

#include <xinput.h>

enum { A_STYLE0 = 0, A_PAUSE = NSTYLE, A_SCARLET, NACTION };   // actions: A_STYLE0 + style (0..2), A_PAUSE, A_SCARLET (scarlet.h)
#define NBLOCK (NSTYLE + 1)     // plain keys kept from the game: the style keys and the Scarlet key
static int scarletPadOn(void);  // scarlet.h: the Scarlet style can be chosen (Down and its key are ours)
static volatile LONG g_action;          // to the worker: 1 + action, 0 = nothing (PAD_ACT: from the D-pad)
#define PAD_ACT 0x100
static int g_inputHooks = 1;            // ini InputHooks: 0 = never touch the game's input
static volatile int g_padOn = 1;        // D-pad styles
static volatile int g_padMod = 0;       // the button for the game's own D-pad: an index of g_padMods
static int g_logInput = 0;              // ini LogInput: log Start / View presses (to check GameMenuFlag)
static volatile LONG g_padEvt;          // Start / View presses for that log
static volatile int g_remapOn = 1;      // elemental keys moved
static int g_playGapMs = 500;           // no check of the controlled hero for this long = a menu or loading
static volatile LONG g_hostBusy;        // Crimson Mod Menu has a menu, wheel or dialog open
static volatile LONG g_modOff;          // switched off in Crimson Mod Menu's mod list
static volatile LONG g_xiCalls, g_rawKeys;

static int inputLive(void) {
    if (g_modeIni != 1 || g_modOff || g_hostBusy || gameMenuOpen() || gameScreenSeen() || noKeysSeen()) return 0;
    return !g_playGapMs || GetTickCount64() - g_lastPlay < (ULONGLONG)g_playGapMs;
}

// ---- the import patch ---------------------------------------------------------------
// every entry for dll!name (or the ordinal) in the game's import table -> hook;
// *prev gets what the first entry pointed at (the real function, or another hook)
static int patchImport(const char* dll, const char* name, WORD ordinal, void* hook, void** prev) {
    BYTE* b = (BYTE*)g_base;
    IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY* d = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    DWORD size = nt->OptionalHeader.SizeOfImage;
    if (!d->VirtualAddress || d->VirtualAddress >= size) return 0;
    int n = 0;
    for (IMAGE_IMPORT_DESCRIPTOR* id = (IMAGE_IMPORT_DESCRIPTOR*)(b + d->VirtualAddress); id->Name; id++) {
        if (id->Name >= size || _stricmp((const char*)(b + id->Name), dll)) continue;
        // without the name table the entries are already addresses: nothing to match
        if (!id->OriginalFirstThunk || id->OriginalFirstThunk >= size || id->FirstThunk >= size) continue;
        IMAGE_THUNK_DATA64* nm = (IMAGE_THUNK_DATA64*)(b + id->OriginalFirstThunk);
        IMAGE_THUNK_DATA64* at = (IMAGE_THUNK_DATA64*)(b + id->FirstThunk);
        for (; nm->u1.AddressOfData; nm++, at++) {
            int hit;
            if (IMAGE_SNAP_BY_ORDINAL64(nm->u1.Ordinal)) hit = ordinal && IMAGE_ORDINAL64(nm->u1.Ordinal) == ordinal;
            else hit = name && nm->u1.AddressOfData < size &&
                       !strcmp((const char*)((IMAGE_IMPORT_BY_NAME*)(b + nm->u1.AddressOfData))->Name, name);
            if (!hit) continue;
            void** slot = (void**)&at->u1.Function;
            if (*slot == hook) continue;
            if (!*prev) *prev = *slot;
            else if (*slot != *prev) dlog("note: %s %s: two import entries differ (%p, %p)", dll, name, *slot, *prev);
            DWORD old;
            BOOL prot = VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
            InterlockedExchangePointer(slot, hook);
            if (prot) VirtualProtect(slot, sizeof(void*), old, &old);
            n++;
        }
    }
    return n;
}

static void moduleOf(const void* p, char* out, size_t n) {
    HMODULE m = 0;
    char path[MAX_PATH] = "";
    if (p && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCSTR)p, &m) && GetModuleFileNameA(m, path, MAX_PATH)) {
        const char* s = strrchr(path, '\\');
        strncpy_s(out, n, s ? s + 1 : path, _TRUNCATE);
    } else strncpy_s(out, n, "?", _TRUNCATE);
}

// ---- pad ----------------------------------------------------------------------------
#define DP_UP    XINPUT_GAMEPAD_DPAD_UP
#define DP_DOWN  XINPUT_GAMEPAD_DPAD_DOWN
#define DP_LEFT  XINPUT_GAMEPAD_DPAD_LEFT
#define DP_RIGHT XINPUT_GAMEPAD_DPAD_RIGHT
#define DP_STYLE (DP_LEFT | DP_UP | DP_RIGHT)
#define PAD_MENU (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK)

// DpadGameButton: names as in the ini; trigger 1 / 2 = left / right trigger (held past a quarter)
static const struct { const char* name; WORD bit; int trigger; } g_padMods[] = {
    { "LB", XINPUT_GAMEPAD_LEFT_SHOULDER, 0 }, { "RB", XINPUT_GAMEPAD_RIGHT_SHOULDER, 0 },
    { "LT", 0, 1 }, { "RT", 0, 2 }, { "View", XINPUT_GAMEPAD_BACK, 0 },
    { "LS", XINPUT_GAMEPAD_LEFT_THUMB, 0 }, { "RS", XINPUT_GAMEPAD_RIGHT_THUMB, 0 },
};
#define NPADMOD ((int)(sizeof(g_padMods) / sizeof(g_padMods[0])))

static int padModIndex(const char* name) {
    for (int i = 0; i < NPADMOD; i++) if (!_stricmp(name, g_padMods[i].name)) return i;
    return -1;
}

static int padModHeld(const XINPUT_GAMEPAD* g) {
    int i = g_padMod;
    if (i < 0 || i >= NPADMOD) i = 0;
    if (g_padMods[i].trigger == 1) return g->bLeftTrigger > 64;
    if (g_padMods[i].trigger == 2) return g->bRightTrigger > 64;
    return (g->wButtons & g_padMods[i].bit) != 0;
}

typedef struct {
    WORD was;            // buttons at the last call
    WORD out;            // what the game got at the last call
    WORD pass;           // Left / Up / Right pressed with DpadGameButton: the game's until released
    DWORD rawPacket, packet;
} PadState;
static PadState g_pad[XUSER_MAX_COUNT];

typedef DWORD (WINAPI* XIGetStateFn)(DWORD, XINPUT_STATE*);
static XIGetStateFn g_xiPrev;

static void padOut(PadState* p, XINPUT_STATE* st, WORD o) {
    // the game may skip a call whose packet number did not change: count our own changes too
    if (st->dwPacketNumber != p->rawPacket || o != p->out) { p->packet++; p->rawPacket = st->dwPacketNumber; p->out = o; }
    st->Gamepad.wButtons = o;
    st->dwPacketNumber = p->packet;
}

static void padRewrite(PadState* p, XINPUT_STATE* st) {
    WORD b = st->Gamepad.wButtons;
    WORD rise = (WORD)(b & ~p->was);
    p->was = b;
    if (g_logInput && (rise & PAD_MENU)) InterlockedOr(&g_padEvt, rise & PAD_MENU);
    if (!g_padOn || !inputLive()) {
        p->pass = 0;
        padOut(p, st, b);
        return;
    }
    // ours: Left / Up / Right, and Down for the Crimson Scarlet style while that can be chosen
    WORD mine = (WORD)(DP_STYLE | (scarletPadOn() ? DP_DOWN : 0));
    WORD dirs = (WORD)(rise & mine);
    if (dirs) {
        if (padModHeld(&st->Gamepad)) p->pass |= dirs;   // the game's own direction
        else if (dirs == DP_DOWN) {                       // Down alone (not with Left / Up / Right held)
            if (!(b & DP_STYLE)) InterlockedExchange(&g_action, PAD_ACT | (1 + A_SCARLET));
        }
        else if (!(b & DP_DOWN)) {                        // a diagonal with Down: neither
            if (dirs & DP_LEFT)  InterlockedExchange(&g_action, PAD_ACT | (1 + ST_KLIFF));
            if (dirs & DP_UP)    InterlockedExchange(&g_action, PAD_ACT | (1 + ST_DAMIANE));
            if (dirs & DP_RIGHT) InterlockedExchange(&g_action, PAD_ACT | (1 + ST_OONGKA));
        }
    }
    p->pass &= b;   // released directions are free again
    padOut(p, st, (WORD)((b & ~mine) | (b & p->pass)));
}
static DWORD WINAPI xiHook(DWORD user, XINPUT_STATE* st) {
    if (!g_xiPrev) return ERROR_DEVICE_NOT_CONNECTED;
    DWORD r = g_xiPrev(user, st);
    InterlockedIncrement(&g_xiCalls);
    if (r == ERROR_SUCCESS && st && user < XUSER_MAX_COUNT) padRewrite(&g_pad[user], st);
    return r;
}

// ---- keyboard -----------------------------------------------------------------------
static volatile BYTE g_toGame[256];   // a key pressed -> what the game gets: 0 itself, 0xFF nothing, else that key
static volatile BYTE g_readAs[256];   // the game asks GetAsyncKeyState(k): 0 as is, 0xFF up, else read that key
static BYTE g_down[256], g_sentAs[256];   // per key: held, and what the game got for the press
#define NELEM 4   // the game's elemental skill keys: 1 / 2 / 3 / 4
static const BYTE g_elemGame[NELEM] = { '1', '2', '3', '4' };

// style[s]: a plain key that switches to style s, style[NSTYLE] the Scarlet key (kept from the game), 0 none;
// elem[i]: the key that gives the game g_elemGame[i], 0 none
static void inputSetKeys(const BYTE style[NBLOCK], const BYTE elem[NELEM]) {
    BYTE to[256] = { 0 }, as[256] = { 0 };
    for (int i = 0; i < NELEM; i++) if (elem[i] && elem[i] != g_elemGame[i]) to[elem[i]] = g_elemGame[i];
    for (int s = 0; s < NBLOCK; s++) if (style[s]) to[style[s]] = 0xFF;   // a style key wins over a moved key
    for (int k = 1; k < 255; k++) if (to[k] && to[k] != 0xFF) as[to[k]] = (BYTE)k;
    for (int k = 1; k < 255; k++) if (to[k] && !as[k]) as[k] = 0xFF;
    for (int k = 0; k < 256; k++) { g_toGame[k] = to[k]; g_readAs[k] = as[k]; }
    char list[160] = ""; size_t len = 0;
    for (int k = 1; k < 255 && len + 12 < sizeof(list); k++)
        if (to[k]) len += (size_t)_snprintf_s(list + len, sizeof(list) - len, _TRUNCATE, to[k] == 0xFF ? " %02X->none" : " %02X->%02X",
                                              k, to[k]);
    dlog("keys the game gets:%s", len ? list : " all as pressed");
}

static void rawRewrite(RAWKEYBOARD* k) {
    USHORT vk = k->VKey;
    if (!vk || vk >= 255) return;
    BYTE to;
    if (k->Flags & RI_KEY_BREAK) {
        if (!g_down[vk]) return;
        g_down[vk] = 0;
        to = g_sentAs[vk];            // the release matches what the press gave
    } else {
        if (!g_down[vk]) { g_down[vk] = 1; g_sentAs[vk] = inputLive() ? g_toGame[vk] : 0; }
        to = g_sentAs[vk];            // repeats keep the press's answer
    }
    if (!to) return;
    if (to == 0xFF) {
        k->VKey = 0xFF;               // "no key": what Windows sends for fake keys
        k->MakeCode = KEYBOARD_OVERRUN_MAKE_CODE;
        k->Flags = (USHORT)(k->Flags & RI_KEY_BREAK);
        return;
    }
    UINT sc = MapVirtualKeyW(to, MAPVK_VK_TO_VSC_EX);
    k->VKey = to;
    k->MakeCode = (USHORT)(sc & 0xFF);
    k->Flags = (USHORT)((k->Flags & RI_KEY_BREAK) | ((sc >> 8) == 0xE0 ? RI_KEY_E0 : 0));
}

typedef UINT (WINAPI* GetRawInputDataFn)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
static GetRawInputDataFn g_ridPrev;
static UINT WINAPI ridHook(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT hdr) {
    if (!g_ridPrev) return (UINT)-1;
    UINT r = g_ridPrev(h, cmd, data, size, hdr);
    if (cmd == RID_INPUT && data && r != (UINT)-1 && r >= sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD)) {
        RAWINPUT* ri = (RAWINPUT*)data;
        if (ri->header.dwType == RIM_TYPEKEYBOARD) { InterlockedIncrement(&g_rawKeys); rawRewrite(&ri->data.keyboard); }
    }
    return r;
}

typedef SHORT (WINAPI* GetAsyncKeyStateFn)(int);
static GetAsyncKeyStateFn g_gaksPrev;
static SHORT WINAPI gaksHook(int vk) {
    if (!g_gaksPrev) return 0;
    if (vk > 0 && vk < 255) {
        BYTE m = g_readAs[vk];
        if (m && inputLive()) return m == 0xFF ? 0 : g_gaksPrev(m);
    }
    return g_gaksPrev(vk);
}

static void inputInstall(void) {
    if (!g_inputHooks) { dlog("input: InputHooks=0, the game's pad and keys are left alone"); return; }
    char m[64];
    // the previous function is stored before the entry is switched (patchImport): the game may call at once
    int n = patchImport("xinput1_4.dll", "XInputGetState", 2, (void*)xiHook, (void**)&g_xiPrev);
    if (n) { moduleOf((void*)g_xiPrev, m, sizeof(m)); dlog("input: pad hooked (%d entry, was %s)", n, m); }
    else dlog("input: the game imports no XInputGetState: no D-pad styles");
    n = patchImport("user32.dll", "GetRawInputData", 0, (void*)ridHook, (void**)&g_ridPrev);
    if (n) { moduleOf((void*)g_ridPrev, m, sizeof(m)); dlog("input: raw keys hooked (%d entry, was %s)", n, m); }
    else dlog("input: the game imports no GetRawInputData: keys are not moved");
    n = patchImport("user32.dll", "GetAsyncKeyState", 0, (void*)gaksHook, (void**)&g_gaksPrev);
    if (n) dlog("input: key state hooked (%d entry)", n);
}
