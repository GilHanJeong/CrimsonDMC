// ---- Crimson Mod Menu: the settings page (optional) ------------------------------------
// With Crimson Mod Menu (CrimsonModMenu.asi) loaded, the mod adds its page there: style keys
// (keyboard, other pad keys), the D-pad and elemental-key options, weapon sets, the heroes the
// styles apply to, extras (the Crimson Scarlet style, Kliff's flight for everyone), sound and notices.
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

static char g_kbBind[NACTION][64], g_padBind[NACTION][64], g_elemKey[NELEM][64];
static char g_kbDef[NACTION][64], g_elemDef[NELEM][64];
static int g_defVoice = 1, g_defVoiceSet = 0, g_defVol = 100, g_defToast = 1, g_defPad = 1, g_defPadMod = 0, g_defRemap = 1, g_defStyle;
static const char* const g_kbItem[NACTION]  = { "kliff_key", "damiane_key", "oongka_key", "pause_key", "scarlet_key" };
static const char* const g_padItem[NACTION] = { "kliff_pad", "damiane_pad", "oongka_pad", "pause_pad", "scarlet_pad" };
static const char* const g_elemItem[NELEM] = { "elem1_key", "elem2_key", "elem3_key", "elem4_key" };
static const char* const g_nowItem[NSTYLE] = { "now_kliff", "now_damiane", "now_oongka" };
static const char* const g_weapItem[NSTYLE] = { "kliff_weapon", "damiane_weapon", "oongka_weapon" };
static const char* const g_heroItem[NSTYLE] = { "hero_kliff", "hero_damiane", "hero_oongka" };

#define T(ko, en, zh) (g_lang == LANG_KO ? (ko) : g_lang == LANG_ZH ? (zh) : (en))

static void setText(char* dst, const char* src) { strncpy_s(dst, 64, src ? src : "", _TRUNCATE); }

// elemental keys 4 5 6 7 (the default before 0.7.7) while 4 is the Scarlet key: 5 6 7 8
static int elemMigrate(char e[NELEM][64], const char* scarletKey) {
    if (!scarletKey || strcmp(scarletKey, "4") || strcmp(e[0], "4") || strcmp(e[1], "5") || strcmp(e[2], "6") ||
        (strcmp(e[3], "7") && strcmp(e[3], "8") && e[3][0])) return 0;
    setText(e[0], "5"); setText(e[1], "6"); setText(e[2], "7"); setText(e[3], "8");
    return 1;
}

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
        for (int e = 0; e < NELEM; e++) setText(g_elemKey[e], g_elemDef[e]);
        g_padOn = g_defPad; g_padMod = g_defPadMod; g_remapOn = g_defRemap;
    }
    if (all || !strcmp(tab, "sound")) {
        g_voiceOn = g_defVoice; g_toast = g_defToast;
        g_voiceSet = clampInt(g_defVoiceSet, 0, NVSET - 1); g_voiceVol = clampInt(g_defVol, 0, 100);
    }
    if (all || !strcmp(tab, "weapon")) {
        for (int st = 0; st < NSTYLE; st++) g_eqSet[st] = g_eqSetHash[clampInt(g_eqDef[st], 0, NWSET - 1)];
        g_eqOn = g_eqDefOn; g_eqSwitchOn = g_eqDefSwitch;
    }
    if (all || !strcmp(tab, "heroes")) {
        for (int st = 0; st < NSTYLE; st++) g_heroOn[st] = g_heroDef[st];
    }
    if (all || !strcmp(tab, "extras")) {
        g_csOn = g_csDef; g_csSet = (LONG)g_eqSetHash[clampInt(g_csSetDef, 0, NWSET - 1)]; g_flightOn = g_flightDef;
    }
    LeaveCriticalSection(&g_setCs);
    InterlockedExchange(&g_keysDirty, 1);
}

// ---- the page ----------------------------------------------------------------------
typedef struct { CrimsonModSettingItem it[16]; CrimsonModSection sec[6]; uint32_t n, ns, first; } Page;
static Page g_page[6];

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

static const char* actionTitle(int a) {
    return a < NSTYLE ? styleTitle(a) : a == A_PAUSE ? T("전환 끄기/켜기", "Swap off / on", "切换开/关") :
                                                      T("홍련 (Crimson Scarlet)", "Crimson Scarlet", "Crimson Scarlet");
}

static void pageMain(Page* p) {
    static const char* styleOpt[NSTYLE];
    for (int s = 0; s < NSTYLE; s++) styleOpt[s] = styleTitle(s);

    CrimsonModSettingItem* it = pToggle(p, "enabled", T("스타일 전환", "Style swap", "风格切换"),
        T("끄면 모든 캐릭터가 원래 기술로 싸웁니다. '전환 끄기/켜기' 키와 같습니다. 게임을 다시 켜면 다시 켜집니다.",
          "Off: every hero fights with its own moves. Same as the swap off / on key. On again at the next start.",
          "关闭后所有角色都以原本的招式战斗。与“切换开/关”键相同。重新启动游戏后会再次开启。"),
        1, g_mode == 1);
    if (g_modeIni != 1) {
        it->read_only = 1;
        it->description = T("ini가 Mode=0 (관찰만 함)이라 전환이 꺼져 있습니다. CrimsonDMC.ini에서 Mode=1로 바꾸고 게임을 다시 켜세요.",
                             "The ini has Mode=0 (observe only), so the swap is off. Set Mode=1 in CrimsonDMC.ini and restart.",
                             "ini 中为 Mode=0（仅观察），切换已关闭。请在 CrimsonDMC.ini 中改为 Mode=1 并重新启动游戏。");
    }
    it = pItem(p, "style", T("현재 스타일", "Current style", "当前风格"),
               T("지금 조작하는 캐릭터가 누구의 기술로 싸울지 고릅니다.", "Whose moves the hero you control fights with.", "选择当前操控的角色使用谁的招式战斗。"),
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
    it = pItem(p, "now_scarlet", T("홍련으로 바꾸기", "Switch to Crimson Scarlet", "切换为 Crimson Scarlet"),
               T("Crimson Scarlet이 있을 때만 동작합니다 ('추가 기능' 탭).", "Works only with Crimson Scarlet (the Extras tab).",
                 "仅在安装了 Crimson Scarlet 时有效（“附加功能”标签）。"),
               CRIMSON_CONTROL_BUTTON);
    it->constraints.button_text = T("바꾸기", "Switch", "切换");
    pSection(p, "quick", T("원형 메뉴용 버튼", "Buttons for the radial menu", "轮盘菜单按钮"), 0);

    pItem(p, "about", T("이 모드는", "About", "关于"),
        T("스타일을 고르면 게임이 지금 조작하는 캐릭터(클리프, 데미안, 웅카)를 그 캐릭터로 판정해서, 무기 공격과 맨손 격투가 그 캐릭터의 기술로 나갑니다. "
          "자기 스타일이면 원래 그대로입니다. 어느 캐릭터에 적용할지는 '캐릭터' 탭에서 고릅니다.\n\n"
          "• 클리프: 클리프의 전투 기술.\n"
          "• 데미안: 데미안의 전투 기술.\n"
          "• 웅카: 웅카의 전투 기술과 로켓 등짐 비행. 지정타가 웅카의 포격으로 나갑니다. "
          "원거리 무기 칸에 손대포를 끼면 탄환 소모와 연속 포격이 게임 그대로 동작합니다. "
          "손대포 없이 쏘는 지상 포격은 아직 한 발씩만 나갑니다.\n\n"
          "고른 스타일은 다음에 게임을 켤 때도 유지됩니다.\n\n"
          "스타일 전환은 데빌 메이 크라이의 스타일 시스템에서 빌려 온 아이디어입니다. Capcom과는 관계없는 팬 모드입니다.",
          "Pick a style and the game takes the hero you control (Kliff, Damiane or Oongka) for that character: weapon attacks and unarmed fighting use that character's moves. "
          "A hero in its own style is as it is. The Heroes tab picks the heroes it applies to.\n\n"
          "• Kliff: Kliff's combat moves.\n"
          "• Damiane: Damiane's combat moves.\n"
          "• Oongka: Oongka's combat moves, rocket pack flight and cannon shot. With a hand cannon in the ranged-weapon slot, "
          "ammo and chained shots work as in the game; without one, ground shots fire one at a time for now.\n\n"
          "The chosen style is kept for the next start.\n\n"
          "The style switch is an idea borrowed from Devil May Cry's style system. A fan mod, not affiliated with Capcom.",
          "选择风格后，游戏会把当前操控的角色（Kliff、Damiane、Oongka）判定为该角色，武器攻击和徒手格斗都会使用该角色的招式。"
          "处于自身风格时保持原样。可在“角色”标签中选择适用的角色。\n\n"
          "• Kliff：Kliff 的战斗招式。\n"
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
        pBind(p, g_kbItem[a], actionTitle(a),
              T("Ctrl / Shift / Alt 없이 쓰는 키(예: 1)는 게임에 전달되지 않습니다.",
                "A key without Ctrl / Shift / Alt (like 1) is kept from the game.",
                "不带 Ctrl / Shift / Alt 的按键（如 1）不会传给游戏。"),
              CRIMSON_CONTROL_KEYBIND, g_kbDef[a], g_kbBind[a]);
    pSection(p, "keyboard", T("스타일 키 (키보드)", "Style keys (keyboard)", "风格键（键盘）"), 0);

    pToggle(p, "remap_on", T("속성 기술 키 옮기기", "Move the elemental skill keys", "移动属性技能键"),
            T("켜면 아래 키를 누를 때 게임에는 1 / 2 / 3 / 4가 들어갑니다. 게임 설정에서 속성 기술 키를 직접 바꿨다면 끄세요.",
              "On: the keys below reach the game as 1 / 2 / 3 / 4. Turn it off if you moved the skills in the game's own settings.",
              "开启后，按下面的键时游戏会收到 1 / 2 / 3 / 4。如果你已在游戏设置中自行更改了属性技能键，请关闭此项。"),
            g_defRemap, g_remapOn);
    for (int e = 0; e < NELEM; e++) {
        const char* title =
            e == 0 ? T("속성 기술 1 (게임의 1 키)", "Elemental skill 1 (the game's 1 key)", "属性技能 1（游戏的 1 键）") :
            e == 1 ? T("속성 기술 2 (게임의 2 키)", "Elemental skill 2 (the game's 2 key)", "属性技能 2（游戏的 2 键）") :
            e == 2 ? T("속성 기술 3 (게임의 3 키)", "Elemental skill 3 (the game's 3 key)", "属性技能 3（游戏的 3 键）") :
                     T("속성 기술 4 (게임의 4 키)", "Elemental skill 4 (the game's 4 key)", "属性技能 4（游戏的 4 键）");
        pBind(p, g_elemItem[e], title, "", CRIMSON_CONTROL_KEYBIND, g_elemDef[e], g_elemKey[e]);
    }
    pSection(p, "elements", T("속성 기술 키", "Elemental skill keys", "属性技能键"), 0);

    pToggle(p, "dpad_on", T("십자키로 스타일 전환", "D-pad styles", "用十字键切换风格"),
            T("← / ↑ / → = 클리프 / 데미안 / 웅카 (게임에는 전달되지 않음). ↓ = 홍련 (Crimson Scarlet이 있을 때만, 없으면 원래대로).\n"
              "원래 십자키 기능은 아래 버튼을 누른 채 그 방향을 누릅니다.\n"
              "게임 메뉴가 열려 있으면 십자키는 원래대로 동작합니다.",
              "Left / Up / Right = Kliff / Damiane / Oongka (kept from the game). Down = Crimson Scarlet (with that mod only; else as usual).\n"
              "For the game's own direction, hold the button below and press it.\n"
              "With a game menu open, the D-pad works as usual.",
              "← / ↑ / → = Kliff / Damiane / Oongka（不会传给游戏）。↓ = Crimson Scarlet（仅在安装该模组时，否则保持原样）。\n"
              "需要游戏原本的十字键功能时，按住下面的按键再按该方向。\n"
              "游戏菜单打开时，十字键保持原样。"),
            g_defPad, g_padOn);
    static const char* modOpt[NPADMOD];
    for (int i = 0; i < NPADMOD; i++) modOpt[i] = g_padMods[i].name;
    CrimsonModSettingItem* it = pItem(p, "dpad_mod",
        T("원래 십자키를 쓸 때 누를 버튼", "Button for the game's own D-pad", "使用游戏原本十字键时按住的键"),
        T("이 버튼을 누른 채 십자키를 누르면 게임의 원래 기능이 나갑니다. 이 버튼 자체도 게임에 들어갑니다.",
          "Hold it and press a direction for the game's own function. The button itself reaches the game too.",
          "按住此键再按十字键，会使用游戏原本的功能。此键本身也会传给游戏。"),
        CRIMSON_CONTROL_DROPDOWN);
    it->default_value = vInt(g_defPadMod); it->current_value = vInt(clampInt(g_padMod, 0, NPADMOD - 1));
    it->constraints.options = modOpt; it->constraints.option_count = NPADMOD;
    pSection(p, "dpad", T("십자키", "D-pad", "十字键"), 0);

    for (int a = 0; a < NACTION; a++)
        pBind(p, g_padItem[a], actionTitle(a),
              T("십자키 전환을 끈 경우에 쓰는 패드 키입니다. 이 버튼들은 게임에도 함께 들어갑니다.",
                "Pad keys for when the D-pad styles are off. These buttons reach the game too.",
                "关闭十字键切换时使用的手柄键。这些按键也会同时传给游戏。"),
              CRIMSON_CONTROL_GAMEPAD_BIND, "", g_padBind[a]);
    pSection(p, "gamepad", T("다른 패드 키", "Other pad keys", "其他手柄键"), 1);

    pItem(p, "keys_note", T("안내", "Notes", "提示"),
        T("키보드 기본값: 1 / 2 / 3 = 클리프 / 데미안 / 웅카, 4 = 홍련 (Crimson Scarlet이 있을 때), Ctrl+0 = 전환 끄기/켜기.\n"
          "속성 기술 키 옮기기가 켜져 있으면 5 / 6 / 7 / 8이 게임의 1 / 2 / 3 / 4가 됩니다. 게임 설정의 키는 바꾸지 않아도 됩니다.\n"
          "게임 메뉴나 크림슨 모드 메뉴가 열려 있을 때, 로딩 중일 때는 키와 십자키가 원래대로 동작합니다.",
          "Keyboard defaults: 1 / 2 / 3 = Kliff / Damiane / Oongka, 4 = Crimson Scarlet (with that mod), Ctrl+0 = swap off / on.\n"
          "With the elemental keys moved, 5 / 6 / 7 / 8 are the game's 1 / 2 / 3 / 4; the game's own settings stay as they are.\n"
          "With a game menu or Crimson Mod Menu open, or while loading, keys and D-pad work as usual.",
          "键盘默认：1 / 2 / 3 = Kliff / Damiane / Oongka，4 = Crimson Scarlet（安装该模组时），Ctrl+0 = 切换开/关。\n"
          "开启“移动属性技能键”后，5 / 6 / 7 / 8 会变成游戏的 1 / 2 / 3 / 4，无需修改游戏设置。\n"
          "游戏菜单或 Crimson Mod Menu 打开时、加载中，按键和十字键保持原样。"),
        CRIMSON_CONTROL_LONG_TEXT);
    pSection(p, "keys_note", T("안내", "Notes", "提示"), 0);
}

static void pageWeapon(Page* p) {
    static const char* setOpt[NWSET];
    setOpt[WS_NONE] = T("바꾸지 않음", "Leave as is", "不更换");
    setOpt[WS_ONE]  = T("한손 무기", "One-handed", "单手武器");
    setOpt[WS_TWO]  = T("양손 무기", "Two-handed", "双手武器");
    pToggle(p, "weapon_on", T("무기 실시간 전환", "Live weapon swap", "实时切换武器"),
            T("끄면 스타일을 바꿔도 무기는 그대로이고, 같은 스타일 키를 다시 눌러도 무기를 바꾸지 않습니다. 무기는 게임의 원형 메뉴로 직접 고릅니다.",
              "Off: weapons stay as they are on a style switch, and the same style key does not switch them. Pick weapons in the game's radial menu yourself.",
              "关闭后，切换风格时武器保持不变，再按同一风格键也不会切换武器。请用游戏的轮盘菜单自行选择武器。"),
            g_eqDefOn, g_eqOn != 0);
    for (int s = 0; s < NSTYLE; s++) {
        CrimsonModSettingItem* it = pItem(p, g_weapItem[s], styleTitle(s),
            T("이 스타일로 바꾸면 이 무기를 손에 듭니다. 다음 전환부터 적용됩니다.",
              "Switching to this style takes this weapon in hand. Applies from the next switch.",
              "切换为此风格时手持此武器。从下一次切换开始生效。"),
            CRIMSON_CONTROL_DROPDOWN);
        it->default_value = vInt(g_eqDef[s]); it->current_value = vInt(eqSetIndex(g_eqSet[s]));
        it->constraints.options = setOpt; it->constraints.option_count = NWSET;
    }
    pSection(p, "sets", T("스타일별 무기", "Weapon per style", "各风格的武器"), 0);
    pToggle(p, "weapon_switch", T("같은 스타일 키로 무기 바꾸기", "Same style key switches weapons", "再按同一风格键切换武器"),
            T("지금 스타일의 키(또는 십자키)를 한 번 더 누르면 한손 무기 ↔ 양손 무기로 바꾸고 Switch 음성을 재생합니다. 끄면 스타일만 다시 고릅니다.",
              "Press the current style's key (or D-pad direction) once more to switch one-handed <-> two-handed, with the Switch voice. Off: it just picks the style again.",
              "再按一次当前风格的键（或十字键）即可在单手武器与双手武器之间切换，并播放 Switch 语音。关闭后只会重新选择该风格。"),
            g_eqDefSwitch, g_eqSwitchOn != 0);
    pSection(p, "switch", T("무기 전환", "Weapon switch", "武器切换"), 0);
    pItem(p, "weapon_note", T("안내", "Notes", "提示"),
        T("• 한손 무기는 왼손·오른손 장비, 양손 무기는 양손 무기 칸에 낀 무기입니다. 원형 메뉴로 고르는 것과 같고, 메뉴는 뜨지 않습니다.\n"
          "• 쓰려는 칸에 무기를 끼워 두세요.\n"
          "• 기술을 쓰는 중이라 게임이 바로 바꾸지 못하면 3초 동안 다시 시도합니다.\n"
          "• 스타일 전환이 꺼져 있으면 무기도 바꾸지 않습니다.",
          "• One-handed is the left / right-hand gear, two-handed the weapon in the two-handed slot. The same as picking it in the radial menu, without the menu.\n"
          "• Keep a weapon in the slot you want to use.\n"
          "• If the game cannot switch right away (a skill in progress), it is tried again for 3 seconds.\n"
          "• With the style swap off, weapons are not switched either.",
          "• 单手武器是左手/右手装备，双手武器是双手武器栏中的武器。与在轮盘菜单中选择相同，但不会弹出菜单。\n"
          "• 请在要使用的栏位中装备武器。\n"
          "• 如果正在使用技能、游戏无法立即切换，会在 3 秒内反复尝试。\n"
          "• 风格切换关闭时，也不会更换武器。"),
        CRIMSON_CONTROL_LONG_TEXT);
    pSection(p, "weapon_note", T("안내", "Notes", "提示"), 0);
}

static void pageHeroes(Page* p) {
    for (int s = 0; s < NSTYLE; s++)
        pToggle(p, g_heroItem[s], styleTitle(s),
                T("이 캐릭터를 조작할 때 고른 스타일로 싸웁니다. 끄면 이 캐릭터는 원래 기술로 싸우고, 스타일 키와 십자키도 원래대로 동작합니다.",
                  "When you control this hero it fights in the chosen style. Off: it fights with its own moves, and the style keys and D-pad work as usual.",
                  "操控此角色时以所选风格战斗。关闭后此角色以原本的招式战斗，风格键和十字键也保持原样。"),
                g_heroDef[s], g_heroOn[s] != 0);
    pSection(p, "heroes", T("스타일을 적용할 캐릭터", "Heroes the styles apply to", "适用风格的角色"), 0);
    pItem(p, "heroes_note", T("안내", "Notes", "提示"),
        T("• 지금 조작하는 캐릭터에만 적용됩니다. 게임이 키 입력을 확인하는 캐릭터를 조작 중인 캐릭터로 봅니다.\n"
          "• 조작하지 않는 캐릭터는 원래대로 둡니다.\n"
          "• 스타일과 무기 설정은 세 캐릭터가 함께 씁니다.",
          "• Only the hero you control: the one whose key input the game checks.\n"
          "• Heroes you do not control are left as they are.\n"
          "• The style and the weapon settings are shared by all three.",
          "• 只适用于当前操控的角色：游戏检查按键输入的那个角色。\n"
          "• 未操控的角色保持原样。\n"
          "• 风格和武器设置由三个角色共用。"),
        CRIMSON_CONTROL_LONG_TEXT);
    pSection(p, "heroes_note", T("안내", "Notes", "提示"), 0);
}

static void pageExtras(Page* p) {
    static char csDesc[1400];
    const char* st = g_csState == 1 ? T("상태: Crimson Scarlet 0.8.7을 찾았습니다.", "Status: Crimson Scarlet 0.8.7 found.", "状态：已找到 Crimson Scarlet 0.8.7。") :
                     g_csState == 0 ? T("상태: Crimson Scarlet을 찾는 중입니다.", "Status: looking for Crimson Scarlet.", "状态：正在查找 Crimson Scarlet。") :
                                      T("상태: Crimson Scarlet이 없거나, 이 모드가 아는 버전(0.8.7)이 아니거나, 그 모드의 ini에서 꺼져 있습니다. 홍련 스타일은 쓰지 않고 ↓와 4 키는 원래대로입니다.",
                                        "Status: Crimson Scarlet is not there, not the version this mod knows (0.8.7), or off in its own ini. No Scarlet style; Down and 4 work as usual.",
                                        "状态：未安装 Crimson Scarlet、不是本模组支持的版本（0.8.7），或在其 ini 中已关闭。不使用该风格，↓ 和 4 键保持原样。");
    _snprintf_s(csDesc, sizeof(csDesc), _TRUNCATE, "%s\n\n%s",
        T("켜면 홍련 동작은 ↓ (키보드 4)를 눌렀을 때만 나갑니다. 데미안 스타일과 아래 무기로 바꾸고 Crimson Scarlet의 동작을 켭니다. "
          "← / ↑ / →로 바꾸면 다시 꺼져서 환도도 보통 대검으로 싸웁니다. 끄면 Crimson Scarlet이 원래대로 동작합니다 (환도를 뽑으면 홍련). "
          "스타일 전환을 끈 동안에도 원래대로입니다. 홍련 스타일에서 ↓ (4)를 다시 누르면 무기는 바꾸지 않고 음성만 다시 나옵니다.",
          "On: Crimson Scarlet's moves only after Down (key 4): Damiane style with the weapon below, and Scarlet's moves on. "
          "Left / Up / Right turn them off again, so the Hwando fights as a plain greatsword. Off: Crimson Scarlet works as on its own "
          "(the Hwando drawn = its moves). The same while the style swap is off. In the Scarlet style, Down (4) again only plays its voice again (no weapon switch).",
          "开启后，只有按 ↓（键盘 4）时才使用 Crimson Scarlet 的招式：切换为 Damiane 风格并换成下面的武器，开启其招式。"
          "按 ← / ↑ / → 切换后再次关闭，环刀也作为普通大剑战斗。关闭后 Crimson Scarlet 按原本方式运作（拔出环刀即使用其招式）。风格切换关闭时也一样。"
          "在该风格中再次按 ↓（4）只会再次播放语音，不切换武器。"),
        st);
    pToggle(p, "scarlet_on", T("홍련 (Crimson Scarlet) 스타일", "Crimson Scarlet style", "Crimson Scarlet 风格"), csDesc, g_csDef, g_csOn != 0);
    static const char* setOpt[NWSET];
    setOpt[WS_NONE] = T("바꾸지 않음", "Leave as is", "不更换");
    setOpt[WS_ONE]  = T("한손 무기", "One-handed", "单手武器");
    setOpt[WS_TWO]  = T("양손 무기 (환도)", "Two-handed (the Hwando)", "双手武器（环刀）");
    CrimsonModSettingItem* it = pItem(p, "scarlet_weapon", T("홍련 스타일의 무기", "Weapon of the Scarlet style", "该风格的武器"),
        T("홍련 동작은 환도를 뽑아 들었을 때 나옵니다. 환도를 양손 무기 칸에 끼워 두세요. 무기 실시간 전환이 꺼져 있으면 바꾸지 않습니다.",
          "Scarlet's moves need the Hwando drawn: keep it in the two-handed slot. With the live weapon swap off, nothing is switched.",
          "其招式需要拔出环刀：请把环刀装备在双手武器栏。关闭“实时切换武器”时不会更换。"),
        CRIMSON_CONTROL_DROPDOWN);
    it->default_value = vInt(g_csSetDef); it->current_value = vInt(eqSetIndex((uint32_t)g_csSet));
    it->constraints.options = setOpt; it->constraints.option_count = NWSET;
    pSection(p, "scarlet", T("홍련 (Crimson Scarlet)", "Crimson Scarlet", "Crimson Scarlet"), 0);

    pToggle(p, "flight_kliff", T("비행은 클리프 비행으로", "Kliff's flight for everyone", "统一使用 Kliff 的飞行"),
            T("켜면 어느 스타일이든, 데미안이나 웅카를 직접 조작할 때도 클리프의 까마귀 날개 비행이 나갑니다 (데미안의 방패 글라이더, 웅카의 로켓 등짐 대신). "
              "배웠는지와 쿨타임은 조작하는 캐릭터의 같은 비행 기술 기준입니다. 홍련 스타일은 홍련 자체 비행입니다. 끄면 스타일마다 자기 비행입니다. 다음 비행부터 적용됩니다.",
              "On: Kliff's crow wing flight in every style, also when you control Damiane or Oongka (instead of her shield glider or his rocket pack). "
              "Learning and cooldowns are those of the controlled hero's own flight skill. The Crimson Scarlet style keeps its own flight. Off: each style flies its own way. From the next flight on.",
              "开启后，无论哪种风格，直接操控 Damiane 或 Oongka 时也使用 Kliff 的乌鸦之翼飞行（代替 Damiane 的盾牌滑翔与 Oongka 的火箭背包）。"
              "是否已学会及冷却时间以当前操控角色的同类飞行技能为准。Crimson Scarlet 风格保留其自身的飞行。关闭后各风格使用各自的飞行。从下一次飞行开始生效。"),
            g_flightDef, g_flightOn != 0);
    pSection(p, "flight", T("비행", "Flight", "飞行"), 0);
}

static void pageSound(Page* p) {
    pToggle(p, "voice_on", T("스타일 음성", "Style voice", "风格语音"),
            T("스타일을 바꾸면 그 스타일의 음성을, 무기를 바꾸면 Switch 음성을 재생합니다 (ASI 옆 CrimsonDMC_sounds 폴더의 wav 파일).",
              "Plays the style's voice on a style change and the Switch voice on a weapon switch (the .wav files in the CrimsonDMC_sounds folder next to the ASI).",
              "切换风格时播放该风格的语音，切换武器时播放 Switch 语音（ASI 旁边 CrimsonDMC_sounds 文件夹中的 wav 文件）。"),
            g_defVoice, g_voiceOn);
    static const char* setOpt[NVSET];
    setOpt[VS_FAST] = T("Fast (짧고 또렷하게)", "Fast (short and clear)", "Fast（短促清晰）");
    setOpt[VS_DMC]  = T("DMC (잔향이 길게)", "DMC (long reverb)", "DMC（长混响）");
    CrimsonModSettingItem* it = pItem(p, "voice_set", T("음성 종류", "Voice set", "语音类型"),
        T("Fast는 짧은 음성, DMC는 같은 음성에 잔향이 길게 남습니다. 바꾸면 지금 스타일의 음성을 한 번 들려줍니다.",
          "Fast: a short voice. DMC: the same voice with a long reverb. A change plays the current style's voice once.",
          "Fast 为短促的语音，DMC 为同一语音加上较长的混响。更改后会播放一次当前风格的语音。"),
        CRIMSON_CONTROL_DROPDOWN);
    it->default_value = vInt(g_defVoiceSet); it->current_value = vInt(clampInt((int)g_voiceSet, 0, NVSET - 1));
    it->constraints.options = setOpt; it->constraints.option_count = NVSET;
    it = pItem(p, "volume", T("음성 크기", "Voice volume", "语音音量"),
        T("0이면 소리가 나지 않습니다. 바꾸면 그 크기로 한 번 들려줍니다.",
          "0 is silent. A change plays the voice once at that volume.",
          "为 0 时没有声音。更改后会以该音量播放一次。"),
        CRIMSON_CONTROL_SLIDER);
    it->default_value = vInt(g_defVol); it->current_value = vInt(clampInt((int)g_voiceVol, 0, 100));
    it->constraints.min_value = 0; it->constraints.max_value = 100; it->constraints.step = 5;
    it->constraints.is_integer = 1; it->constraints.value_format = "%d";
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
    out->mod_description = T("조작하는 캐릭터가 클리프 / 데미안 / 웅카의 기술로 싸우게 합니다. 키보드나 십자키로 언제든 바꿀 수 있습니다.",
                             "The hero you control fights with Kliff's, Damiane's or Oongka's moves; switch any time with keys or the D-pad.",
                             "让当前操控的角色使用 Kliff / Damiane / Oongka 的招式战斗，可随时用按键或十字键切换。");
    return 1;
}

static int cmmTabs(const char* lang, CrimsonModTabList* out, void* ud) {
    static CrimsonModTabDescriptor tabs[6];
    (void)ud;
    cmmLang(lang);
    tabs[0].key = "main";   tabs[0].title = T("스타일", "Styles", "风格");
    tabs[1].key = "weapon"; tabs[1].title = T("무기", "Weapons", "武器");
    tabs[2].key = "keys";   tabs[2].title = T("키 설정", "Keys", "按键设置");
    tabs[3].key = "heroes"; tabs[3].title = T("캐릭터", "Heroes", "角色");
    tabs[4].key = "extras"; tabs[4].title = T("추가 기능", "Extras", "附加功能");
    tabs[5].key = "sound";  tabs[5].title = T("소리와 알림", "Sound and notices", "声音与提示");
    out->tabs = tabs; out->tab_count = 6;
    return 1;
}

static int cmmTab(const char* tab, const char* lang, CrimsonModTabContent* out, void* ud) {
    (void)ud;
    if (!tab) return 0;
    cmmLang(lang);
    int i = !strcmp(tab, "main") ? 0 : !strcmp(tab, "weapon") ? 1 : !strcmp(tab, "keys") ? 2 : !strcmp(tab, "heroes") ? 3 :
            !strcmp(tab, "extras") ? 4 : !strcmp(tab, "sound") ? 5 : -1;
    if (i < 0) return 0;
    Page* p = &g_page[i];
    EnterCriticalSection(&g_setCs);
    memset(p, 0, sizeof(*p));
    if (i == 0) pageMain(p); else if (i == 1) pageWeapon(p); else if (i == 2) pageKeys(p); else if (i == 3) pageHeroes(p);
    else if (i == 4) pageExtras(p); else pageSound(p);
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

static int weapItemIndex(const char* item) {
    for (int s = 0; s < NSTYLE; s++) if (!strcmp(item, g_weapItem[s])) return s;
    return -1;
}
static int heroItemIndex(const char* item) {
    for (int s = 0; s < NSTYLE; s++) if (!strcmp(item, g_heroItem[s])) return s;
    return -1;
}

static void cmmChanged(const char* tab, const char* item, const CrimsonSettingValue* v, void* ud) {
    (void)ud;
    if (!item || !v) return;
    char vt[96];
    valText(v, vt, sizeof(vt));
    dlog("menu: %s.%s = %s", tab ? tab : "?", item, vt);
    int i;
    if (!strcmp(item, "enabled")) { if (valInt(v, &i)) InterlockedExchange(&g_wantMode, i ? 1 : 0); }
    else if (!strcmp(item, "style")) { if (valInt(v, &i) && i >= 0 && i < NSTYLE && (i != g_style || g_csActive)) InterlockedExchange(&g_action, 1 + i); }
    else if (!strcmp(item, "voice_on")) { if (valInt(v, &i)) g_voiceOn = i != 0; }
    else if (!strcmp(item, "voice_set")) { if (valInt(v, &i)) { g_voiceSet = clampInt(i, 0, NVSET - 1); g_previewAt = GetTickCount64() + 300; } }
    else if (!strcmp(item, "volume")) { if (valInt(v, &i)) { g_voiceVol = clampInt(i, 0, 100); g_previewAt = GetTickCount64() + 300; } }
    else if (!strcmp(item, "toast")) { if (valInt(v, &i)) g_toast = i != 0; }
    else if (!strcmp(item, "weapon_on")) { if (valInt(v, &i)) { g_eqOn = i != 0; if (!i) InterlockedExchange(&g_eqWant, -1); } }
    else if (!strcmp(item, "weapon_switch")) { if (valInt(v, &i)) g_eqSwitchOn = i != 0; }
    else if (weapItemIndex(item) >= 0) { if (valInt(v, &i)) g_eqSet[weapItemIndex(item)] = g_eqSetHash[clampInt(i, 0, NWSET - 1)]; }
    else if (heroItemIndex(item) >= 0) { if (valInt(v, &i)) g_heroOn[heroItemIndex(item)] = i != 0; }
    else if (!strcmp(item, "scarlet_on")) { if (valInt(v, &i)) { g_csOn = i != 0; InterlockedExchange(&g_keysDirty, 1); } }
    else if (!strcmp(item, "scarlet_weapon")) { if (valInt(v, &i)) g_csSet = (LONG)g_eqSetHash[clampInt(i, 0, NWSET - 1)]; }
    else if (!strcmp(item, "flight_kliff")) { if (valInt(v, &i)) g_flightOn = i != 0; }
    else if (!strcmp(item, "dpad_on")) { if (valInt(v, &i)) g_padOn = i != 0; }
    else if (!strcmp(item, "dpad_mod")) { if (valInt(v, &i)) g_padMod = clampInt(i, 0, NPADMOD - 1); }
    else if (!strcmp(item, "remap_on")) { if (valInt(v, &i)) { g_remapOn = i != 0; InterlockedExchange(&g_keysDirty, 1); } }
    else if (v->type == CRIMSON_VALUE_STRING) {
        EnterCriticalSection(&g_setCs);
        for (int a = 0; a < NACTION; a++) {
            if (!strcmp(item, g_kbItem[a])) setText(g_kbBind[a], v->str_val);
            if (!strcmp(item, g_padItem[a])) setText(g_padBind[a], v->str_val);
        }
        for (int e = 0; e < NELEM; e++) if (!strcmp(item, g_elemItem[e])) setText(g_elemKey[e], v->str_val);
        LeaveCriticalSection(&g_setCs);
        InterlockedExchange(&g_keysDirty, 1);
    }
}

static void cmmButton(const char* tab, const char* item, void* ud) {
    (void)tab; (void)ud;
    if (!item) return;
    for (int s = 0; s < NSTYLE; s++) if (!strcmp(item, g_nowItem[s])) InterlockedExchange(&g_action, 1 + s);
    if (!strcmp(item, "now_scarlet")) InterlockedExchange(&g_action, 1 + A_SCARLET);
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
    for (int e = 0; e < NELEM; e++)
        if (cmmGet("keys", g_elemItem[e], &v, buf, sizeof(buf)) && v.type == CRIMSON_VALUE_STRING) { setText(g_elemKey[e], v.str_val); n++; }
    int moved = elemMigrate(g_elemKey, g_kbBind[A_SCARLET]);
    LeaveCriticalSection(&g_setCs);
    if (moved) dlog("menu: saved elemental keys 4 / 5 / 6 / 7 (the default before 0.7.7) taken as 5 / 6 / 7 / 8: 4 is the Scarlet key");
    if (cmmGet("keys", "dpad_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_padOn = i != 0; n++; }
    if (cmmGet("keys", "dpad_mod", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_padMod = clampInt(i, 0, NPADMOD - 1); n++; }
    if (cmmGet("keys", "remap_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_remapOn = i != 0; n++; }
    if (cmmGet("sound", "voice_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_voiceOn = i != 0; n++; }
    if (cmmGet("sound", "voice_set", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_voiceSet = clampInt(i, 0, NVSET - 1); n++; }
    if (cmmGet("sound", "volume", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_voiceVol = clampInt(i, 0, 100); n++; }
    if (cmmGet("sound", "toast", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_toast = i != 0; n++; }
    for (int s = 0; s < NSTYLE; s++)
        if (cmmGet("weapon", g_weapItem[s], &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_eqSet[s] = g_eqSetHash[clampInt(i, 0, NWSET - 1)]; n++; }
    if (cmmGet("weapon", "weapon_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_eqOn = i != 0; n++; }
    if (cmmGet("weapon", "weapon_switch", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_eqSwitchOn = i != 0; n++; }
    for (int s = 0; s < NSTYLE; s++)
        if (cmmGet("heroes", g_heroItem[s], &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_heroOn[s] = i != 0; n++; }
    if (cmmGet("extras", "scarlet_on", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_csOn = i != 0; n++; }
    if (cmmGet("extras", "scarlet_weapon", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_csSet = (LONG)g_eqSetHash[clampInt(i, 0, NWSET - 1)]; n++; }
    if (cmmGet("extras", "flight_kliff", &v, buf, sizeof(buf)) && valInt(&v, &i)) { g_flightOn = i != 0; n++; }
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
        for (int pad = 1; pad < 2; pad++) {   // keyboard keys: polled by the mod (see updateKeys)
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
        dlog("menu: this mod is switched off in Crimson Mod Menu's list: every hero is itself, input as is");
        cmmEnabled(NULL, 0);
    }
    InterlockedExchange(&g_cmmKeys, 1);   // the page holds the keys (pad: the menu's listeners, keyboard: polled)
    InterlockedExchange(&g_cmmOn, 1);
    InterlockedExchange(&g_keysDirty, 1);
    EnterCriticalSection(&g_setCs);
    dlog("menu: settings page in Crimson Mod Menu (language %s; %d of %d pad hotkeys, keyboard keys read by this mod; values %s). Keys: %s / %s / %s, off-on %s, Scarlet %s; pad %s / %s / %s",
         lc[0] ? lc : "?", nl, NACTION, persist ? "kept by the menu" : "not kept (old menu)",
         g_kbBind[0], g_kbBind[1], g_kbBind[2], g_kbBind[3], g_kbBind[A_SCARLET], g_padBind[0], g_padBind[1], g_padBind[2]);
    dlog("menu: Crimson Scarlet style %s (%s weapons); Kliff's flight for everyone %s",
         g_csOn ? "on" : "off", g_eqSetName[eqSetIndex((uint32_t)g_csSet)], g_flightOn ? "on" : "off");
    dlog("menu: D-pad styles %s (Down = Crimson Scarlet when that mod is there; the game's own D-pad: %s + a direction), elemental keys %s: %s / %s / %s / %s -> 1 / 2 / 3 / 4, style voice %s (%s, volume %d), notice %s",
         g_padOn ? "on" : "off", g_padMods[clampInt(g_padMod, 0, NPADMOD - 1)].name, g_remapOn ? "moved" : "as is", g_elemKey[0], g_elemKey[1], g_elemKey[2], g_elemKey[3],
         g_voiceOn ? "on" : "off", g_vsetName[clampInt((int)g_voiceSet, 0, NVSET - 1)], (int)g_voiceVol, g_toast ? "on" : "off");
    dlog("menu: live weapon swap %s: Kliff %s, Damiane %s, Oongka %s; the same style key switches weapons: %s",
         g_eqOn ? "on" : "off", g_eqSetName[eqSetIndex(g_eqSet[0])], g_eqSetName[eqSetIndex(g_eqSet[1])], g_eqSetName[eqSetIndex(g_eqSet[2])],
         g_eqSwitchOn ? "on" : "off");
    dlog("menu: the styles apply to Kliff %s, Damiane %s, Oongka %s (when you control them)",
         g_heroOn[0] ? "yes" : "no", g_heroOn[1] ? "yes" : "no", g_heroOn[2] ? "yes" : "no");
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

static void cmmScarletNotice(void) {
    char m[128];
    _snprintf_s(m, sizeof(m), _TRUNCATE, "%s%s", T("홍련 스타일", "Crimson Scarlet style", "Crimson Scarlet 风格"),
                g_mode == 1 ? "" : T(" (전환 꺼짐)", " (swap off)", "（切换已关闭）"));
    cmmToast(m);
    cmmRefresh();
}

// a weapon switch: 1 one-handed, 2 two-handed, 3 could not switch
static void cmmWeaponNotice(int n) {
    cmmToast(n == 1 ? T("한손 무기", "One-handed", "单手武器") :
             n == 2 ? T("양손 무기", "Two-handed", "双手武器") :
                      T("무기를 바꾸지 못했습니다", "Could not switch weapons", "无法切换武器"));
}

static void cmmModeNotice(int on) {
    cmmToast(on ? T("스타일 전환 켜짐", "Style swap on", "风格切换已开启")
                : T("스타일 전환 꺼짐: 모두 원래대로", "Style swap off: every hero as it is", "风格切换已关闭：所有角色恢复原样"));
    cmmRefresh();
}
