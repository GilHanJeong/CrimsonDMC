// ---- Crimson Mod Menu: the settings page (optional) ------------------------------------
// With Crimson Mod Menu (CrimsonModMenu.asi) loaded, the mod adds its page there: style keys
// (keyboard, other pad keys), the D-pad and elemental-key options, sound and notices.
// The menu draws the page, runs the style hotkeys and keeps the values (its host
// persistence, a file of its own). The ini gives the defaults. Without the menu the ini
// keys and options work as before.
// Text: Korean, Simplified Chinese (also shown for Traditional), English for the rest.
// The Chinese text keeps the characters' English names (no official Chinese names checked).
//
// crimson_mod_menu_api.h comes from Crimson Mod Menu's SDK: MIT License,
// Copyright (c) 2026 dofo7777, Daebak, Ahplla, Ratrider (see THIRD_PARTY_NOTICES.txt).
// This file holds Korean and Chinese text in UTF-8: build with /utf-8.

#pragma warning(push)
#pragma warning(disable : 4201 4214)
#include "crimson_mod_menu_api.h"
#pragma warning(pop)

#define CMM_ID MOD_FILE

static CrimsonModMenuApiV1 g_cmm;
static volatile LONG g_cmmOn;            // registered with the menu
static volatile LONG g_cmmKeys;          // the menu runs the style keys: the ini style keys step aside
enum { LANG_EN, LANG_KO, LANG_ZH };
static volatile LONG g_lang = LANG_KO;   // the menu's language
static volatile LONG g_wantMode = -1;    // the on/off switch: 0 / 1, -1 nothing asked
static volatile LONG g_keysDirty = 1;
static int g_toast = 1;
static CRITICAL_SECTION g_setCs;         // the key texts below

static char g_kbBind[NACTION][64], g_padBind[NACTION][64], g_elemKey[3][64];
static char g_kbDef[NACTION][64], g_elemDef[3][64];
static int g_defVoice = 1, g_defToast = 1, g_defPad = 1, g_defPadMod = 0, g_defRemap = 1, g_defStyle;
static const char* const g_kbItem[NACTION]  = { "kliff_key", "damiane_key", "oongka_key", "pause_key" };
static const char* const g_padItem[NACTION] = { "kliff_pad", "damiane_pad", "oongka_pad", "pause_pad" };
static const char* const g_elemItem[3] = { "elem1_key", "elem2_key", "elem3_key" };
static const char* const g_nowItem[NSTYLE] = { "now_kliff", "now_damiane", "now_oongka" };

#define T(ko, en, zh) (g_lang == LANG_KO ? (ko) : g_lang == LANG_ZH ? (zh) : (en))

static void setText(char* dst, const char* src) { strncpy_s(dst, 64, src ? src : "", _TRUNCATE); }

static void cmmLang(const char* lang) {
    if (!lang || !*lang) return;
    LONG l = !_strnicmp(lang, "kor", 3) ? LANG_KO : !_strnicmp(lang, "zho", 3) ? LANG_ZH : LANG_EN;
    InterlockedExchange(&g_lang, l);
}

static CrimsonSettingValue vBool(int b) {
    CrimsonSettingValue v; memset(&v, 0, sizeof(v)); v.type = CRIMSON_VALUE_BOOL; v.bool_val = (uint8_t)(b != 0); return v;
}
static CrimsonSettingValue vInt(int i) {
    CrimsonSettingValue v; memset(&v, 0, sizeof(v)); v.type = CRIMSON_VALUE_INT; v.int_val = i; return v;
}
static CrimsonSettingValue vStr(const char* s) {
    CrimsonSettingValue v; memset(&v, 0, sizeof(v)); v.type = CRIMSON_VALUE_STRING; v.str_val = s; return v;
}
static int valInt(const CrimsonSettingValue* v, int* out) {
    if (v->type == CRIMSON_VALUE_INT) *out = v->int_val;
    else if (v->type == CRIMSON_VALUE_FLOAT) *out = (int)(v->float_val + (v->float_val < 0 ? -0.5f : 0.5f));
    else if (v->type == CRIMSON_VALUE_BOOL) *out = v->bool_val;
    else return 0;
    return 1;
}
static int clampInt(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// the ini's values become the menu's defaults and the values in use (until the menu's own load)
static void settingsReset(const char* tab) {
    int all = !tab;
    EnterCriticalSection(&g_setCs);
    if (all || !strcmp(tab, "keys")) {
        for (int a = 0; a < NACTION; a++) { setText(g_kbBind[a], g_kbDef[a]); g_padBind[a][0] = 0; }
        for (int e = 0; e < 3; e++) setText(g_elemKey[e], g_elemDef[e]);
        g_padOn = g_defPad; g_padMod = g_defPadMod; g_remapOn = g_defRemap;
    }
    if (all || !strcmp(tab, "sound")) {
        g_voiceOn = g_defVoice; g_toast = g_defToast;
    }
    LeaveCriticalSection(&g_setCs);
    InterlockedExchange(&g_keysDirty, 1);
}

// ---- the page ----------------------------------------------------------------------
typedef struct { CrimsonModSettingItem it[16]; CrimsonModSection sec[6]; uint32_t n, ns, first; } Page;
static Page g_page[3];

static CrimsonModSettingItem* pItem(Page* p, const char* key, const char* title, const char* desc, CrimsonControlType type) {
    CrimsonModSettingItem* it = &p->it[p->n++];
    memset(it, 0, sizeof(*it));
    it->key = key; it->title = title; it->description = desc; it->control_type = type;
    return it;
}
// closes a section around the items added since the last one
static void pSection(Page* p, const char* key, const char* title, int collapsed) {
    CrimsonModSection* s = &p->sec[p->ns++];
    memset(s, 0, sizeof(*s));
    s->key = key; s->title = title; s->items = &p->it[p->first]; s->item_count = p->n - p->first;
    s->collapsible = 1; s->default_collapsed = (uint8_t)(collapsed != 0);
    p->first = p->n;
}
static CrimsonModSettingItem* pBind(Page* p, const char* key, const char* title, const char* desc, CrimsonControlType type,
                                    const char* def, const char* cur) {
    CrimsonModSettingItem* it = pItem(p, key, title, desc, type);
    it->default_value = vStr(def); it->current_value = vStr(cur);
    return it;
}
static CrimsonModSettingItem* pToggle(Page* p, const char* key, const char* title, const char* desc, int def, int cur) {
    CrimsonModSettingItem* it = pItem(p, key, title, desc, CRIMSON_CONTROL_TOGGLE);
    it->default_value = vBool(def); it->current_value = vBool(cur);
    return it;
}

static const char* styleTitle(int s) {
    switch (s) {
    case ST_KLIFF:   return T("클리프", "Kliff", "Kliff");
    case ST_DAMIANE: return T("데미안", "Damiane", "Damiane");
    default:         return T("웅카", "Oongka", "Oongka");
    }
}

static void pageMain(Page* p) {
    static const char* styleOpt[NSTYLE];
    for (int s = 0; s < NSTYLE; s++) styleOpt[s] = styleTitle(s);

    CrimsonModSettingItem* it = pToggle(p, "enabled", T("스타일 전환", "Style swap", "风格切换"),
        T("끄면 클리프는 원래 클리프로 싸웁니다. '전환 끄기/켜기' 키와 같습니다. 게임을 다시 켜면 다시 켜집니다.",
          "Off: Kliff fights as Kliff. Same as the swap off / on key. On again at the next start.",
          "关闭后 Kliff 以原本的 Kliff 战斗。与“切换开/关”键相同。重新启动游戏后会再次开启。"),
        1, g_mode == 1);
    if (g_modeIni != 1) {
        it->read_only = 1;
        it->description = T("ini가 Mode=0 (관찰만 함)이라 전환이 꺼져 있습니다. CrimsonDMC.ini에서 Mode=1로 바꾸고 게임을 다시 켜세요.",
                             "The ini has Mode=0 (observe only), so the swap is off. Set Mode=1 in CrimsonDMC.ini and restart.",
                             "ini 中为 Mode=0（仅观察），切换已关闭。请在 CrimsonDMC.ini 中改为 Mode=1 并重新启动游戏。");
    }
    it = pItem(p, "style", T("현재 스타일", "Current style", "当前风格"),
               T("클리프가 누구의 기술로 싸울지 고릅니다.", "Whose moves Kliff fights with.", "选择 Kliff 使用谁的招式战斗。"),
               CRIMSON_CONTROL_DROPDOWN);
    it->default_value = vInt(g_defStyle); it->current_value = vInt(g_style);
    it->constraints.options = styleOpt; it->constraints.option_count = NSTYLE;
    pSection(p, "now", T("스타일", "Style", "风格"), 0);

    for (int s = 0; s < NSTYLE; s++) {
        const char* title =
            s == ST_KLIFF   ? T("클리프로 바꾸기", "Switch to Kliff", "切换为 Kliff") :
            s == ST_DAMIANE ? T("데미안으로 바꾸기", "Switch to Damiane", "切换为 Damiane") :
                              T("웅카로 바꾸기", "Switch to Oongka", "切换为 Oongka");
        it = pItem(p, g_nowItem[s], title,
                   T("원형 메뉴(F6)에 넣어 두면 메뉴를 열지 않고 바로 바꿀 수 있습니다.",
                     "Add it to the radial menu (F6) to switch without opening the menu.",
                     "加入轮盘菜单（F6）后，无需打开菜单即可直接切换。"),
                   CRIMSON_CONTROL_BUTTON);
        it->constraints.button_text = T("바꾸기", "Switch", "切换");
    }
    pSection(p, "quick", T("원형 메뉴용 버튼", "Buttons for the radial menu", "轮盘菜单按钮"), 0);

    pItem(p, "about", T("이 모드는", "About", "关于"),
        T("스타일을 고르면 게임이 클리프를 그 캐릭터로 판정해서, 무기 공격과 맨손 격투가 그 캐릭터의 기술로 나갑니다.\n\n"
          "• 클리프: 원래 클리프.\n"
          "• 데미안: 데미안의 전투 기술.\n"
          "• 웅카: 웅카의 전투 기술과 로켓 등짐 비행. 지정타가 웅카의 포격으로 나갑니다. "
          "원거리 무기 칸에 손대포를 끼면 탄환 소모와 연속 포격이 게임 그대로 동작합니다. "
          "손대포 없이 쏘는 지상 포격은 아직 한 발씩만 나갑니다.\n\n"
          "고른 스타일은 다음에 게임을 켤 때도 유지됩니다.\n\n"
          "스타일 전환은 데빌 메이 크라이의 스타일 시스템에서 빌려 온 아이디어입니다. Capcom과는 관계없는 팬 모드입니다.",
          "Pick a style and the game takes Kliff for that character: weapon attacks and unarmed fighting use that character's moves.\n\n"
          "• Kliff: Kliff as he is.\n"
          "• Damiane: Damiane's combat moves.\n"
          "• Oongka: Oongka's combat moves, rocket pack flight and cannon shot. With a hand cannon in the ranged-weapon slot, "
          "ammo and chained shots work as in the game; without one, ground shots fire one at a time for now.\n\n"
          "The chosen style is kept for the next start.\n\n"
          "The style switch is an idea borrowed from Devil May Cry's style system. A fan mod, not affiliated with Capcom.",
          "选择风格后，游戏会把 Kliff 判定为该角色，武器攻击和徒手格斗都会使用该角色的招式。\n\n"
          "• Kliff：原本的 Kliff。\n"
          "• Damiane：Damiane 的战斗招式。\n"
          "• Oongka：Oongka 的战斗招式、火箭背包飞行和炮击。远程武器栏装备手炮时，弹药消耗和连续炮击与游戏原本一致；"
          "没有手炮时，地面炮击目前只能一发一发地打。\n\n"
          "选择的风格在下次启动游戏时也会保留。\n\n"
          "风格切换的点子借鉴自《鬼泣》（Devil May Cry）的风格系统。本模组为粉丝作品，与 Capcom 无关。"),
        CRIMSON_CONTROL_LONG_TEXT);
    pSection(p, "about", T("설명", "About", "说明"), 0);
}

static void pageKeys(Page* p) {
    for (int a = 0; a < NACTION; a++)
        pBind(p, g_kbItem[a], a < NSTYLE ? styleTitle(a) : T("전환 끄기/켜기", "Swap off / on", "切换开/关"),
              T("Ctrl / Shift / Alt 없이 쓰는 키(예: 1)는 게임에 전달되지 않습니다.",
                "A key without Ctrl / Shift / Alt (like 1) is kept from the game.",
                "不带 Ctrl / Shift / Alt 的按键（如 1）不会传给游戏。"),
              CRIMSON_CONTROL_KEYBIND, g_kbDef[a], g_kbBind[a]);
    pSection(p, "keyboard", T("스타일 키 (키보드)", "Style keys (keyboard)", "风格键（键盘）"), 0);

    pToggle(p, "remap_on", T("속성 기술 키 옮기기", "Move the elemental skill keys", "移动属性技能键"),
            T("켜면 아래 키를 누를 때 게임에는 1 / 2 / 3이 들어갑니다. 게임 설정에서 속성 기술 키를 직접 바꿨다면 끄세요.",
              "On: the keys below reach the game as 1 / 2 / 3. Turn it off if you moved the skills in the game's own settings.",
              "开启后，按下面的键时游戏会收到 1 / 2 / 3。如果你已在游戏设置中自行更改了属性技能键，请关闭此项。"),
            g_defRemap, g_remapOn);
    for (int e = 0; e < 3; e++) {
        const char* title =
            e == 0 ? T("속성 기술 1 (게임의 1 키)", "Elemental skill 1 (the game's 1 key)", "属性技能 1（游戏的 1 键）") :
            e == 1 ? T("속성 기술 2 (게임의 2 키)", "Elemental skill 2 (the game's 2 key)", "属性技能 2（游戏的 2 键）") :
                     T("속성 기술 3 (게임의 3 키)", "Elemental skill 3 (the game's 3 key)", "属性技能 3（游戏的 3 键）");
        pBind(p, g_elemItem[e], title, "", CRIMSON_CONTROL_KEYBIND, g_elemDef[e], g_elemKey[e]);
    }
    pSection(p, "elements", T("속성 기술 키", "Elemental skill keys", "属性技能键"), 0);

    pToggle(p, "dpad_on", T("십자키로 스타일 전환", "D-pad styles", "用十字键切换风格"),
            T("← / ↑ / → = 클리프 / 데미안 / 웅카 (게임에는 전달되지 않음). ↓는 원래대로.\n"
              "원래 ← / ↑ / → 기능은 아래 버튼을 누른 채 ← / ↑ / →를 누릅니다.\n"
              "게임 메뉴가 열려 있으면 십자키는 원래대로 동작합니다.",
              "Left / Up / Right = Kliff / Damiane / Oongka (kept from the game). Down works as usual.\n"
              "For the game's own Left / Up / Right, hold the button below and press the direction.\n"
              "With a game menu open, the D-pad works as usual.",
              "← / ↑ / → = Kliff / Damiane / Oongka（不会传给游戏）。↓ 保持原样。\n"
              "需要游戏原本的 ← / ↑ / → 时，按住下面的按键再按方向。\n"
              "游戏菜单打开时，十字键保持原样。"),
            g_defPad, g_padOn);
    static const char* modOpt[NPADMOD];
    for (int i = 0; i < NPADMOD; i++) modOpt[i] = g_padMods[i].name;
    CrimsonModSettingItem* it = pItem(p, "dpad_mod",
        T("원래 십자키를 쓸 때 누를 버튼", "Button for the game's own D-pad", "使用游戏原本十字键时按住的键"),
        T("이 버튼을 누른 채 ← / ↑ / →를 누르면 게임의 원래 기능이 나갑니다. 이 버튼 자체도 게임에 들어갑니다.",
          "Hold it and press Left / Up / Right for the game's own functions. The button itself reaches the game too.",
          "按住此键再按 ← / ↑ / →，会使用游戏原本的功能。此键本身也会传给游戏。"),
        CRIMSON_CONTROL_DROPDOWN);
    it->default_value = vInt(g_defPadMod); it->current_value = vInt(clampInt(g_padMod, 0, NPADMOD - 1));
    it->constraints.options = modOpt; it->constraints.option_count = NPADMOD;
    pSection(p, "dpad", T("십자키", "D-pad", "十字键"), 0);

    for (int a = 0; a < NACTION; a++)
        pBind(p, g_padItem[a], a < NSTYLE ? styleTitle(a) : T("전환 끄기/켜기", "Swap off / on", "切换开/关"),
              T("십자키 전환을 끈 경우에 쓰는 패드 키입니다. 이 버튼들은 게임에도 함께 들어갑니다.",
                "Pad keys for when the D-pad styles are off. These buttons reach the game too.",
                "关闭十字键切换时使用的手柄键。这些按键也会同时传给游戏。"),
              CRIMSON_CONTROL_GAMEPAD_BIND, "", g_padBind[a]);
    pSection(p, "gamepad", T("다른 패드 키", "Other pad keys", "其他手柄键"), 1);

    pItem(p, "keys_note", T("안내", "Notes", "提示"),
        T("키보드 기본값: 1 / 2 / 3 = 클리프 / 데미안 / 웅카, Ctrl+0 = 전환 끄기/켜기.\n"
          "속성 기술 키 옮기기가 켜져 있으면 4 / 5 / 6이 게임의 1 / 2 / 3이 됩니다. 게임 설정의 키는 바꾸지 않아도 됩니다.\n"
          "게임 메뉴나 크림슨 모드 메뉴가 열려 있을 때, 로딩 중일 때는 키와 십자키가 원래대로 동작합니다.",
          "Keyboard defaults: 1 / 2 / 3 = Kliff / Damiane / Oongka, Ctrl+0 = swap off / on.\n"
          "With the elemental keys moved, 4 / 5 / 6 are the game's 1 / 2 / 3; the game's own settings stay as they are.\n"
          "With a game menu or Crimson Mod Menu open, or while loading, keys and D-pad work as usual.",
          "键盘默认：1 / 2 / 3 = Kliff / Damiane / Oongka，Ctrl+0 = 切换开/关。\n"
          "开启“移动属性技能键”后，4 / 5 / 6 会变成游戏的 1 / 2 / 3，无需修改游戏设置。\n"
          "游戏菜单或 Crimson Mod Menu 打开时、加载中，按键和十字键保持原样。"),
        CRIMSON_CONTROL_LONG_TEXT);
    pSection(p, "keys_note", T("안내", "Notes", "提示"), 0);
}

static void pageSound(Page* p) {
    pToggle(p, "voice_on", T("스타일 음성", "Style voice", "风格语音"),
            T("스타일을 바꾸면 그 스타일의 음성을 재생합니다 (ASI 옆 CrimsonDMC_sounds 폴더의 wav 파일).",
              "Plays the style's voice on a style change (the .wav files in the CrimsonDMC_sounds folder next to the ASI).",
              "切换风格时播放该风格的语音（ASI 旁边 CrimsonDMC_sounds 文件夹中的 wav 文件）。"),
            g_defVoice, g_voiceOn);
    pToggle(p, "toast", T("화면 알림", "On-screen notice", "屏幕提示"),
            T("스타일을 바꾸면 화면에 잠깐 표시합니다.", "Shows the new style on screen for a moment.", "切换风格时在屏幕上短暂显示。"),
            g_defToast, g_toast);
    pSection(p, "sound", T("소리와 알림", "Sound and notices", "声音与提示"), 0);
}

// ---- callbacks (the menu's threads) ---------------------------------------------------
static int cmmInfo(const char* lang, CrimsonModInfo* out, void* ud) {
    (void)ud;
    cmmLang(lang);
    out->mod_name = MOD_NAME;
    out->mod_description = T("클리프가 클리프 / 데미안 / 웅카의 기술로 싸우게 합니다. 키보드나 십자키로 언제든 바꿀 수 있습니다.",
                             "Kliff fights with Kliff's, Damiane's or Oongka's moves; switch any time with keys or the D-pad.",
                             "让 Kliff 使用 Kliff / Damiane / Oongka 的招式战斗，可随时用按键或十字键切换。");
    return 1;
}

static int cmmTabs(const char* lang, CrimsonModTabList* out, void* ud) {
    static CrimsonModTabDescriptor tabs[3];
    (void)ud;
    cmmLang(lang);
    tabs[0].key = "main";  tabs[0].title = T("스타일", "Styles", "风格");
    tabs[1].key = "keys";  tabs[1].title = T("키 설정", "Keys", "按键设置");
    tabs[2].key = "sound"; tabs[2].title = T("소리와 알림", "Sound and notices", "声音与提示");
    out->tabs = tabs; out->tab_count = 3;
    return 1;
}

static int cmmTab(const char* tab, const char* lang, CrimsonModTabContent* out, void* ud) {
    (void)ud;
    if (!tab) return 0;
    cmmLang(lang);
    int i = !strcmp(tab, "main") ? 0 : !strcmp(tab, "keys") ? 1 : !strcmp(tab, "sound") ? 2 : -1;
    if (i < 0) return 0;
    Page* p = &g_page[i];
    EnterCriticalSection(&g_setCs);
    memset(p, 0, sizeof(*p));
    if (i == 0) pageMain(p); else if (i == 1) pageKeys(p); else pageSound(p);
    LeaveCriticalSection(&g_setCs);
    out->sections = p->sec; out->section_count = p->ns;
    return 1;
}

static void valText(const CrimsonSettingValue* v, char* buf, size_t n) {
    if (v->type == CRIMSON_VALUE_STRING) _snprintf_s(buf, n, _TRUNCATE, "\"%s\"", v->str_val ? v->str_val : "");
    else if (v->type == CRIMSON_VALUE_FLOAT) _snprintf_s(buf, n, _TRUNCATE, "%.2f", v->float_val);
    else if (v->type == CRIMSON_VALUE_INT) _snprintf_s(buf, n, _TRUNCATE, "%d", v->int_val);
    else if (v->type == CRIMSON_VALUE_BOOL) _snprintf_s(buf, n, _TRUNCATE, "%s", v->bool_val ? "on" : "off");
    else _snprintf_s(buf, n, _TRUNCATE, "(type %d)", (int)v->type);
}

static void cmmChanged(const char* tab, const char* item, const CrimsonSettingValue* v, void* ud) {
    (void)ud;
    if (!item || !v) return;
    char vt[96];
    valText(v, vt, sizeof(vt));
    dlog("menu: %s.%s = %s", tab ? tab : "?", item, vt);
    int i;
    if (!strcmp(item, "enabled")) { if (valInt(v, &i)) InterlockedExchange(&g_wantMode, i ? 1 : 0); }
    else if (!strcmp(item, "style")) { if (valInt(v, &i) && i >= 0 && i < NSTYLE && i != g_style) InterlockedExchange(&g_action, 1 + i); }
    else if (!strcmp(item, "voice_on")) { if (valInt(v, &i)) g_voiceOn = i != 0; }
    else if (!strcmp(item, "toast")) { if (valInt(v, &i)) g_toast = i != 0; }
    else if (!strcmp(item, "dpad_on")) { if (valInt(v, &i)) g_padOn = i != 0; }
    else if (!strcmp(item, "dpad_mod")) { if (valInt(v, &i)) g_padMod = clampInt(i, 0, NPADMOD - 1); }
    else if (!strcmp(item, "remap_on")) { if (valInt(v, &i)) { g_remapOn = i != 0; InterlockedExchange(&g_keysDirty, 1); } }
    else if (v->type == CRIMSON_VALUE_STRING) {
        EnterCriticalSection(&g_setCs);
        for (int a = 0; a < NACTION; a++) {
            if (!strcmp(item, g_kbItem[a])) setText(g_kbBind[a], v->str_val);
            if (!strcmp(item, g_padItem[a])) setText(g_padBind[a], v->str_val);
        }
        for (int e = 0; e < 3; e++) if (!strcmp(item, g_elemItem[e])) setText(g_elemKey[e], v->str_val);
        LeaveCriticalSection(&g_setCs);
        InterlockedExchange(&g_keysDirty, 1);
    }
}

static void cmmButton(const char* tab, const char* item, void* ud) {
    (void)tab; (void)ud;
    if (!item) return;
    for (int s = 0; s < NSTYLE; s++) if (!strcmp(item, g_nowItem[s])) InterlockedExchange(&g_action, 1 + s);
}

static void cmmReset(const char* tab, void* ud) {
    (void)ud;
    if (tab && !strcmp(tab, "main")) return;   // the style and the switch are not settings
    settingsReset(tab);
    dlog("menu: defaults restored (%s)", tab ? tab : "all tabs");
}

static void cmmHotkey(const CrimsonHotkeyEvent* e, void* ud) {
    (void)e;
    InterlockedExchange(&g_action, 1 + (LONG)(intptr_t)ud);
}

static void cmmEnabled(void* ud, int enabled) {
    (void)ud;
    InterlockedExchange(&g_modOff, !enabled);
    InterlockedExchange(&g_wantMode, enabled ? 1 : 0);
}

// ---- the worker's side ----------------------------------------------------------------
static int cmmGet(const char* tab, const char* item, CrimsonSettingValue* v, char* buf, uint32_t n) {
    memset(v, 0, sizeof(*v));
    return g_cmm.get_stored_value(CMM_ID, tab, item, v, buf, n, NULL) == CRIMSON_STORED_VALUE_FOUND;
}

static void cmmLoadStored(void) {
    char buf[128];
    CrimsonSettingValue v;
    int n = 0, i;
    EnterCriticalSection(&g_setCs);
    for (int a = 0; a < NACTION; a++) {
        if (cmmGet("keys", g_kbItem[a], &v, buf, sizeof(buf)) && v.type == CRIMSON_VALUE_STRING) { setText(g_kbBind[a], v.str_val); n++; }
        if (cmmGet("keys", g_padItem[a], &v, buf, sizeof(buf)) && v.type == CRIMSON_VALUE_STRING) { setText(g_padBind[a], v.str_val); n++; }
    }
    for (int e = 0; e < 3; e++)
        if (cmmGet("keys", g_elemItem[e], &v, buf, sizeof(buf)) && v.type == CRIMSON_VALUE_STRING) { setText(g_elemKey[e], v.str_val); n++; }
    LeaveCriticalSection(&g_setCs);
    if (cmmGet("keys", "dpad_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_padOn = i != 0; n++; }
    if (cmmGet("keys", "dpad_mod", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_padMod = clampInt(i, 0, NPADMOD - 1); n++; }
    if (cmmGet("keys", "remap_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_remapOn = i != 0; n++; }
    if (cmmGet("sound", "voice_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_voiceOn = i != 0; n++; }
    if (cmmGet("sound", "toast", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_toast = i != 0; n++; }
    dlog("menu: %d saved values loaded", n);
}

// 1 registered, 0 not yet (try again later), -1 give up
static int cmmAttach(void) {
    HMODULE m = GetModuleHandleW(L"CrimsonModMenu.asi");
    if (!m) return 0;
    CrimsonModMenuGetApiFn getApi = (CrimsonModMenuGetApiFn)GetProcAddress(m, "CrimsonModMenu_GetApi");
    if (!getApi) { dlog("note: CrimsonModMenu.asi has no CrimsonModMenu_GetApi: no settings page"); return -1; }
    CrimsonModMenuApiV1 api;
    memset(&api, 0, sizeof(api));
    if (!getApi(CRIMSON_MOD_MENU_API_VERSION_1, &api, (uint32_t)sizeof(api))) return 0;   // not ready yet
    if (api.struct_size < CRIMSON_MOD_MENU_API_V1_BASE_SIZE || !api.register_mod) {
        dlog("note: this Crimson Mod Menu is too old for the settings page");
        return -1;
    }
    g_cmm = api;
    char lc[32] = "";
    if (CRIMSON_API_HAS(g_cmm, copy_active_language) && g_cmm.copy_active_language(lc, sizeof(lc)) > 0) cmmLang(lc);
    int persist = CRIMSON_API_HAS(g_cmm, enable_host_persistence) &&
                  g_cmm.enable_host_persistence(CMM_ID, CRIMSON_HOST_PERSISTENCE_DEFAULT) == 1;
    if (persist && CRIMSON_API_HAS(g_cmm, get_stored_value)) cmmLoadStored();
    static CrimsonModRegistration r;
    memset(&r, 0, sizeof(r));
    r.abi_version = CRIMSON_MOD_SETTINGS_ABI_VERSION;
    r.struct_size = sizeof(r);
    r.mod_id = CMM_ID;
    r.fallback_name = MOD_NAME;
    r.mod_version = CSS_VERSION;
    r.mod_author = "";
    r.get_mod_info = cmmInfo;
    r.get_tabs = cmmTabs;
    r.get_tab_content = cmmTab;
    r.on_setting_changed = cmmChanged;
    r.on_button_clicked = cmmButton;
    r.reset_defaults = cmmReset;
    if (!g_cmm.register_mod(&r)) { dlog("note: Crimson Mod Menu refused the registration: no settings page"); return -1; }
    // the style and the switch act at once and are not saved by the menu
    if (CRIMSON_API_HAS(g_cmm, set_tab_managed)) g_cmm.set_tab_managed(CMM_ID, "main", 1);
    int nl = 0;
    if (CRIMSON_API_HAS(g_cmm, set_hotkey_listener)) {
        for (int pad = 0; pad < 2; pad++) {
            for (int a = 0; a < NACTION; a++) {
                CrimsonHotkeyListener l;
                memset(&l, 0, sizeof(l));
                l.struct_size = sizeof(l);
                l.tab_key = "keys";
                l.item_key = pad ? g_padItem[a] : g_kbItem[a];
                l.on_triggered = cmmHotkey;
                l.user_data = (void*)(intptr_t)a;
                l.flags = pad ? CRIMSON_HOTKEY_EXACT_GAMEPAD : 0;
                l.enabled = 1;
                nl += g_cmm.set_hotkey_listener(CMM_ID, l.item_key, &l) == 1;
            }
        }
    }
    if (CRIMSON_API_HAS(g_cmm, set_enabled_listener)) g_cmm.set_enabled_listener(CMM_ID, cmmEnabled, NULL, CRIMSON_MOD_ENABLE_DEFAULT);
    if (CRIMSON_API_HAS(g_cmm, is_mod_enabled) && g_cmm.is_mod_enabled(CMM_ID) == 0) {
        dlog("menu: this mod is switched off in Crimson Mod Menu's list: Kliff is Kliff, input as is");
        cmmEnabled(NULL, 0);
    }
    InterlockedExchange(&g_cmmKeys, nl > 0);
    InterlockedExchange(&g_cmmOn, 1);
    InterlockedExchange(&g_keysDirty, 1);
    EnterCriticalSection(&g_setCs);
    dlog("menu: settings page in Crimson Mod Menu (language %s; %d of %d hotkeys; values %s). Keys: %s / %s / %s, off-on %s; pad %s / %s / %s",
         lc[0] ? lc : "?", nl, 2 * NACTION, persist ? "kept by the menu" : "not kept (old menu)",
         g_kbBind[0], g_kbBind[1], g_kbBind[2], g_kbBind[3], g_padBind[0], g_padBind[1], g_padBind[2]);
    dlog("menu: D-pad styles %s (the game's own D-pad: %s + Left / Up / Right), elemental keys %s: %s / %s / %s -> 1 / 2 / 3, style voice %s, notice %s",
         g_padOn ? "on" : "off", g_padMods[clampInt(g_padMod, 0, NPADMOD - 1)].name, g_remapOn ? "moved" : "as is", g_elemKey[0], g_elemKey[1], g_elemKey[2],
         g_voiceOn ? "on" : "off", g_toast ? "on" : "off");
    LeaveCriticalSection(&g_setCs);
    return 1;
}

static int cmmBusy(void) {
    if (!g_cmmOn) return 0;
    if (g_cmm.is_menu_open && g_cmm.is_menu_open()) return 1;
    return CRIMSON_API_HAS(g_cmm, is_input_captured) && g_cmm.is_input_captured();
}

static void cmmRefresh(void) {
    if (g_cmmOn && g_cmm.refresh) g_cmm.refresh(CMM_ID, "main", CRIMSON_REFRESH_TAB);
}

static void cmmToast(const char* msg) {
    if (!g_cmmOn || !g_toast || !CRIMSON_API_HAS(g_cmm, show_toast)) return;
    CrimsonToast t = CrimsonToastDefaults();
    t.message = msg;
    t.duration_ms = 1500;
    t.fade_in_ms = 120;
    t.fade_out_ms = 300;
    g_cmm.show_toast(CMM_ID, &t);
}

static void cmmStyleNotice(int s) {
    const char* name =
        s == ST_KLIFF   ? T("클리프 스타일", "Kliff style", "Kliff 风格") :
        s == ST_DAMIANE ? T("데미안 스타일", "Damiane style", "Damiane 风格") :
                          T("웅카 스타일", "Oongka style", "Oongka 风格");
    char m[128];
    _snprintf_s(m, sizeof(m), _TRUNCATE, "%s%s", name, g_mode == 1 ? "" : T(" (전환 꺼짐)", " (swap off)", "（切换已关闭）"));
    cmmToast(m);
    cmmRefresh();
}

static void cmmModeNotice(int on) {
    cmmToast(on ? T("스타일 전환 켜짐", "Style swap on", "风格切换已开启")
                : T("스타일 전환 꺼짐: 클리프는 클리프", "Style swap off: Kliff is Kliff", "风格切换已关闭：Kliff 恢复原样"));
    cmmRefresh();
}
