# Crimson DMC

Real-time combat style switching in **Crimson Desert**, inspired by Devil May Cry.

Press a set key (**1 / 2 / 3**, or **D-pad ← / ↑ / →** on a gamepad, rebindable) to switch between **Kliff, Damiane and Oongka** combat styles. It works with fists and every weapon, and for every hero you control. With Crimson Scarlet installed, **D-pad ↓ (key 4)** adds its Hwando style.

- Compatible with **Heroine of Pywel** (female Kliff), **Damiane Combat Overhaul Rebound (DCOR)** and **Crimson Scarlet**. It also works on vanilla Kliff.
- Game version: **Crimson Desert 2.07.03 (Steam build 4090) only**. On any other build it does nothing and writes `STOP` to its log.

[한국어 설명은 아래에 있습니다.](#한국어)

## Download

The packaged mod (ASI, ini and style voices) is on the [Releases](../../releases) page.

The optional **Scarlet style change Voice Pack** is a separate download on the [Nexus Mods page](https://www.nexusmods.com/crimsondesert/mods/5135). It is not part of this repository.

## Features

- **Three styles:** Kliff, Damiane and Oongka. In combat checks the game treats the hero you control as the chosen character, so it uses that character's moveset and skills.
- **Every hero:** the styles work when you control Kliff, Damiane or Oongka. Pick which ones in the menu or with `Heroes=` in the ini.
- **Crimson Scarlet style** (needs the Crimson Scarlet mod; linked with its author's permission): D-pad ↓ / key 4. Scarlet's Hwando moves play only in this style. In the other styles the Hwando fights as a plain greatsword. Pressing the key again in this style only replays its voice (no weapon switch).
- **Kliff's crow flight for everyone:** every hero flies with Kliff's crow flight in every style, instead of Damiane's shield glider or Oongka's rocket pack (`FlightKliff=1`, menu toggle).
- **Keyboard:** 1 / 2 / 3 (4 = Scarlet). The game's elemental skill keys 1 / 2 / 3 / 4 move to 5 / 6 / 7 / 8 automatically. Set `MoveElementKeys=0` to turn this off.
- **Gamepad:** D-pad ← / ↑ / → (↓ = Scarlet). Hold LB with a direction for the game's own D-pad functions. Without Crimson Scarlet, D-pad ↓ is unchanged.
- **Automatic pass-through:** the D-pad and keys work as normal in game menus (Start / View), while you read books and documents, in the storage and cooking screens, and during loading.
- **Weapon per style:** on a switch, each style takes its own weapon set in hand: one-handed (the left / right-hand gear), two-handed (the two-handed slot), or leave it. Defaults: Kliff one-handed, Damiane one-handed, Oongka two-handed. No menu shows.
- **Same key again:** press the current style's key (or D-pad direction) once more to swap one-handed ↔ two-handed, with a "Switch" voice. It also works mid-skill.
- **Style voice:** a voice line plays on each style change, in two sets: DMC (default, with a long reverb) or Fast (short). Pick the set and the volume in Crimson Mod Menu or the ini. It can be turned off. A voice can have several files (a list such as `a.wav|b.wav`, or a pattern such as `Scarlet_DMC*.wav`). One plays at random, never the same one twice in a row.
- **Remembers your style:** the last style is kept between sessions.
- **Pause key (Ctrl+0):** turns style switching off and on, e.g. for a scripted scene.
- **Crimson Mod Menu page (optional):** rebind keys, turn features on or off, pick the weapon per style and the voice set, show an on-screen style notice, and add radial-menu buttons.
- **Only the hero you control is affected.** NPCs and enemies are not touched.
- **No code patches.** No game code bytes are patched. It swaps a few entries in the game's action-chart condition-handler table and redirects the game's own input imports. For the weapon swap it asks the game's own equipment code to change the weapon set, as the radial menu does. With Crimson Scarlet it sets that mod's own on / off switch (one byte). Nothing is written to your save.

## Skills

- **Skills follow what the style's character has learned in your save.** In Damiane style, a skill works only if Damiane herself has learned it. This includes Axiom Force levels. For example, Axiom Force level 2 in the air and Damiane's max-charge Y-hold both need Damiane to learn them. Costs and cooldowns apply as usual.
- **Movement is the exception.** Crow-wing flight works in every style and for every hero, and needs Kliff's own crow wing skills. The air moves depend on the style:
  - **Sky step:** Damiane style only. It works once Kliff has learned his double jump.
  - **Oongka's rocket moves** (vertical boost, fast flight, rocket dash): Oongka style only. They are always usable in that style.
- **Oongka's cannon shot** works with a real one-hand cannon in the ranged-weapon slot and cannonballs in your inventory.

## Recommended mods

| Mod | Author | Notes |
|---|---|---|
| [Damiane Combat Overhaul Rebound](https://www.nexusmods.com/crimsondesert/mods/4874) | quanticX | Recommended. Damiane style uses its expanded moveset. |
| [Crimson Mod Menu](https://www.nexusmods.com/crimsondesert/mods/4701) | dofo7777 | In-game settings page. |
| [Combat Evolved](https://www.nexusmods.com/crimsondesert/mods/3668) | AerowynX | Lets Kliff hold Damiane / Oongka weapons. Use only its weapon-slot data and Equip Everything, and **turn off CombatEvolved.asi**. |
| [Heroine of Pywel](https://www.nexusmods.com/crimsondesert/mods/3724) | AerowynX | Optional, for female Kliff. |
| Crimson Scarlet 0.8.7 | CS | Optional, for the Scarlet style. |

## Install

**With DMM**
1. Install the zip in DMM, or extract it into DMM's `mods` folder.
2. In the ASI tab, enable **CrimsonDMC** and make sure **CombatEvolved** (ASI) is off.
3. Mount and start the game.

If the style voice doesn't play, copy the `CrimsonDMC_sounds` folder into `bin64`, next to `CrimsonDMC.asi`.

Voice pack: install its zip in DMM and enable **CrimsonDMC_ScarletVoicePack** in the ASI tab.

**Manual:** copy `CrimsonDMC.asi`, `CrimsonDMC.ini` and the `CrimsonDMC_sounds` folder into the game's `bin64` folder. You need an ASI loader. For the voice pack, copy `CrimsonDMC_ScarletVoicePack.asi` into `bin64` as well.

**Do not run it together with:**
- **CombatEvolved.asi.** Both mods change the same checks. If both are on, Crimson DMC stops itself and changes nothing.
- **Damiane Identity.** Crimson DMC replaces it.

## Settings

Change these in `CrimsonDMC.ini` or on the Crimson Mod Menu page.

| Key | Default | Meaning |
|---|---|---|
| `KliffKey` / `DamianeKey` / `OongkaKey` | `1` / `2` / `3` | Style keys, e.g. `Ctrl+F1`, `Num5`, `None` |
| `ScarletKey` | `4` | The Crimson Scarlet style |
| `PauseKey` | `Ctrl+0` | Turns style switching off and on |
| `Heroes` | `Kliff,Damiane,Oongka` | The heroes the styles apply to |
| `MoveElementKeys`, `ElementKeys` | `1`, `5,6,7,8` | Where the elemental skill keys go |
| `DpadStyles` | `1` | `0` leaves the D-pad as it is |
| `DpadGameButton` | `LB` | Hold it to use the game's own D-pad functions |
| `WeaponSwap` | `1` | `0` never changes weapons |
| `KliffWeapon` / `DamianeWeapon` / `OongkaWeapon` | `OneHand` / `OneHand` / `TwoHand` | `OneHand`, `TwoHand` or `None` (leave it) |
| `WeaponSwitch` | `1` | The same style key again swaps one-handed ↔ two-handed |
| `StyleVoice` | `1` | Turns the style voice on or off |
| `VoiceSet` | `DMC` | `DMC` (long reverb) or `Fast` (short) |
| `VoiceVolume` | `100` | 0–100. The voice plays through Windows, not through the game's volume settings. |
| `StyleNotice` | `1` | On-screen notice (needs Crimson Mod Menu) |
| `ScarletLink` | `1` | `0` lets Crimson Scarlet work as it does on its own |
| `FlightKliff` | `1` | `0` gives each style its own flight |
| `Style`, `RememberStyle` | `Damiane`, `1` | `Style` is the start style. `RememberStyle=1` starts with the last style used instead. |
| `Mode` | `1` | `0` only observes and writes to the log. Nothing changes in game. |

The other keys are described in the ini. An ini from 0.7.5 still works: `ElementKeys=4,5,6,7` is read as `5,6,7,8`.

## Known issues

- **Oongka style without a real cannon:** ground cannon shots don't chain, and the ammo check sometimes reads "no ammo". With a real one-hand cannon equipped, it works normally.
- **Oongka's rocket dash (B in flight)** hides the crow-wing visual.
- **Crow wings on Damiane-bodied heroes** (Damiane, Heroine of Pywel's female Kliff): they fly with Kliff's flight but show the crow wings only with DCOR (its glide charts). Without it they glide in Damiane's shield-glider pose.
- **Crimson Scarlet** is made for Character Creator (CC). The Scarlet style was made and tested with Heroine of Pywel.
  - With HoP, Crimson Scarlet's air moves (its own flight) play as the normal flight. Its flight probably needs CC.
  - Crimson Scarlet changes the Hwando's model, so the new model shows in every style.
- **Controlling Damiane:** after Oongka style's cannon shot (R3), her movement can look off for a moment.
- **Weapon swap:** it switches between the gear you have equipped (the left / right-hand slots and the two-handed slot). It does not take items out of your inventory. If a skill keeps the game from switching, it is tried again for 3 seconds.
- **Other D-pad screens:** not every screen that uses the D-pad has been tested (map, shops, dialogue). If the D-pad is blocked somewhere, hold LB or press Ctrl+0.
- **Quests and cutscenes:** character checks there may also answer as the chosen style. If something looks wrong, switch to Kliff style or pause.

## Bug reports

Open an issue and attach `bin64\CrimsonDMC.log`.

For a detailed report:
1. Set `MarkKey=F9` in the ini.
2. Press F9 right after the problem. This writes the last 4 seconds of checks to the log.

If the game closes by itself, the log may end with an `EXCEPTION` line. It names the module where the error happened (the game, another mod or a driver).

## Changes

**0.7.7**
- New: every hero. The styles also work when you control Damiane or Oongka (`Heroes`).
- New: Crimson Scarlet style on D-pad ↓ / key 4. The elemental skill keys are now 5 / 6 / 7 / 8.
- New: Kliff's crow flight in every style and for every hero (`FlightKliff`).
- New: the D-pad and keys pass to the game in the storage and cooking screens.
- New: several voice files per style, played at random (never the same twice in a row), and the optional Scarlet style change Voice Pack.
- Fix: keyboard style keys 1 / 2 / 3 work again with Crimson Mod Menu 1.0.0.

**0.7.5**
- New: weapon per style (one-handed / two-handed / leave it).
- New: the same style key again swaps one-handed ↔ two-handed, with a Switch voice.
- New: voice sets DMC (long reverb, now the default) and Fast, and a volume slider in the menu.
- Fix: the game's 4th elemental skill now moves to key 7 (keys 4/5/6/7 = the game's 1/2/3/4). Before, it had no key.
- The log now names the module when an error happens outside the game's code.

**Not possible for now:** picking specific weapons per style (e.g. Kliff: sword and shield, Damiane: dual swords). The game equips items from the inventory inside its protected code, which the mod can't reach. Replaying the radial menu input worked, but it took about a second with the wheel on screen, so it was dropped.

## Building

You need MSVC x64 (Visual Studio 2022 Build Tools). In the `src` folder, run:

```
cl /O2 /MT /W4 /utf-8 /LD CrimsonDMC.c /Fe:CrimsonDMC.asi /link user32.lib winmm.lib
```

## How it works

- **Condition handlers:** the game keeps its action-chart condition handlers in one table (type `T` at `TABLE_RVA + (T - 0x83) * 8`). Crimson DMC swaps the entries for a few types with its own wrappers. These are the character check, the classindex share value, skill-usable, equipment checks and key checks.
- **Answers:** for the hero you control, the wrappers answer as the chosen style's character. Everyone else gets the game's original answer. With `FlightKliff`, the classindex checks that pick whose flight answer as Kliff.
- **Start-up check:** before hooking, it checks the exe's PE timestamp and the expected table entries. If either differs, it hooks nothing.
- **Input:** it redirects only the game's own import entries (XInput, raw keyboard input, GetAsyncKeyState). Other mods still see the real input.
- **Weapon swap:** on the game's thread, inside a check for the hero you control, it calls the game's own function that changes the current equipment slot (the same change the radial menu makes) with the one-handed or two-handed slot. It checks the function's first bytes before the first call.
- **Crimson Scarlet link:** Crimson Scarlet has one on / off byte that its hooks read. The Scarlet style sets it to 1 and the other styles to 0. Before writing, it checks Crimson Scarlet's PE timestamp, image size and the two instructions that read that byte. On another build the Scarlet style stays off. No code of Crimson Scarlet's is changed.
- **Voices:** `.wav` files next to the ASI, played through Windows (winmm). The voice pack is a resource-only DLL (`CrimsonDMC_ScarletVoicePack.asi`, no code) that is read as data when no Scarlet voice file is found.

## Credits and license

- The style switch idea comes from the style system of *Devil May Cry*. This is a fan mod and is not affiliated with or endorsed by Capcom. No Devil May Cry audio is included. The voice clips are the author's own TTS recordings.
- `src/crimson_mod_menu_api.h` is from [Crimson Mod Menu](https://github.com/dofo7777/Crimson-Mod-Menu) (MIT License; dofo7777, Daebak, Ahplla, Ratrider). See `THIRD_PARTY_NOTICES.txt`.
- Crimson Scarlet by CS: the Scarlet style link is made with the author's permission. No file of Crimson Scarlet is included.
- The rest of the code is under the MIT License. See `LICENSE`.

---

## 한국어

캐릭터의 스타일을 Devil May Cry처럼 실시간으로 변환시킵니다!
지정된 키(**1/2/3**, 패드 **십자키 ←/↑/→**, 수정 가능)를 누르면 **클리프, 데미안, 웅카** 전투 스타일로 전환합니다. 맨손이든 어떤 무기든, 어느 캐릭터를 조작하든 똑같이 적용됩니다. Crimson Scarlet(홍련)이 있으면 **십자키 ↓(키보드 4)**로 환도 스타일도 쓸 수 있습니다.

- **Heroine of Pywel**(여성 클리프), **DCOR**, **Crimson Scarlet**과 호환됩니다. 순정 클리프에서도 작동합니다.
- **붉은사막 2.07.03 (스팀 빌드 4090) 전용**입니다. 다른 버전에서는 아무것도 하지 않고 로그에 `STOP`을 남깁니다.
- 배포 파일(ASI, ini, 스타일 음성)은 [Releases](../../releases)에 있습니다.
- 선택 파일 **Scarlet style change Voice Pack**은 [넥서스 모드 페이지](https://www.nexusmods.com/crimsondesert/mods/5135)에서 따로 받습니다. 이 저장소에는 들어 있지 않습니다.

### 기능

- **조작**
  - 키보드: 1 / 2 / 3 (4 = 홍련). 원래 1 / 2 / 3 / 4에 있던 속성 기술은 자동으로 5 / 6 / 7 / 8로 옮겨집니다.
  - 패드: 십자키 ← / ↑ / → (↓ = 홍련). LB를 누른 채 방향키를 누르면 게임 원래 기능이 나갑니다. Crimson Scarlet이 없으면 ↓는 그대로입니다.
  - 게임 메뉴(Start / View), 책·문서를 읽는 중, 창고·요리 화면, 로딩 중에는 십자키와 키가 자동으로 원래대로 돌아갑니다.
- **캐릭터**
  - 모든 캐릭터: 클리프, 데미안, 웅카 중 누구를 조작하든 스타일이 적용됩니다 (메뉴 또는 ini의 `Heroes=`에서 고름).
  - 홍련 스타일 (Crimson Scarlet 모드 필요, 제작자 허락을 받아 연동): 홍련 환도 동작은 이 스타일에서만 나가고, 다른 스타일에서는 환도가 보통 대검으로 싸웁니다. 홍련 스타일에서 한 번 더 누르면 무기는 그대로 두고 음성만 다시 나옵니다.
  - 클리프 까마귀 비행: 어느 스타일, 어느 캐릭터든 클리프 비행으로 납니다 (`FlightKliff=1`, 메뉴에서 끄기 가능).
- **무기**
  - 스타일별 무기: 스타일을 바꿀 때 정한 무기 세트를 듭니다. 한손 무기(왼손·오른손 장비), 양손 무기(양손 무기 칸), 그대로 중에서 고릅니다. 기본값은 클리프 한손, 데미안 한손, 웅카 양손입니다.
  - 지금 스타일 키를 한 번 더 누르면 한손 ↔ 양손으로 바꾸고 "Switch" 음성이 나옵니다. 기술 중에도 됩니다.
  - 지금 장착한 장비 사이에서만 바꿉니다. 인벤토리에서 꺼내지는 않습니다.
- **편의 기능**
  - 스타일 음성: 스타일을 바꿀 때 음성이 나옵니다. DMC(기본, 긴 잔향)와 Fast(짧음) 중에서 고르고, 음량도 조절합니다. 끌 수 있습니다.
  - 음성 하나에 파일을 여러 개 지정할 수 있습니다 (목록 또는 `Scarlet_DMC*.wav` 같은 패턴). 그중 하나가 랜덤으로 나오고, 직전에 나온 것은 연달아 나오지 않습니다.
  - 마지막으로 쓴 스타일을 기억합니다.
  - 일시정지 키 Ctrl+0으로 스타일 전환 전체를 끄고 켤 수 있습니다.
  - Crimson Mod Menu 설정 페이지(선택): 키 변경, 기능 켜기·끄기, 스타일별 무기, 음성 세트, 화면 알림, 원형 메뉴용 버튼을 지원합니다.
- **안전성**
  - 지금 조작하는 캐릭터에만 적용됩니다. NPC와 적에게는 영향이 없습니다.
  - 게임 코드를 고치지 않습니다. Crimson Scarlet이 있으면 그 모드의 켜기/끄기 스위치(1바이트)만 바꿉니다. 세이브에도 아무것도 쓰지 않습니다.

### 스타일 참고

- 스킬은 세이브에서 **그 스타일의 진짜 캐릭터가 배운 것**만 나갑니다. 섭리의 힘 단계도 마찬가지입니다. 예를 들어 데미안 스타일에서 섭리의 힘 2단계 공중 기동이나 Y 꾹 누르기 최대 차지를 쓰려면 데미안으로 배워야 합니다.
- 이동기는 예외입니다. 까마귀 비행은 어느 스타일, 어느 캐릭터든 되며, 클리프가 배운 까마귀 날개 스킬을 따릅니다. 공중 기술은 스타일마다 다릅니다.
  - **하늘 밟기:** 데미안 스타일에서만 나갑니다. 클리프가 이단 점프를 배웠으면 쓸 수 있습니다.
  - **웅카 로켓 기술**(상승, 고속 비행, 로켓 대시): 웅카 스타일에서만 나갑니다. 웅카 스타일이면 항상 쓸 수 있습니다.
- 웅카 포격은 원거리 무기 칸에 한손 대포를 끼고 포탄이 있을 때 나갑니다.
- 데미안·웅카 무기를 들려면 무기 슬롯 모드가 필요합니다(Combat Evolved의 데이터와 Equip Everything).

### 설치 (DMM)

1. DMM에서 zip을 설치합니다.
2. ASI 탭에서 CrimsonDMC를 켜고, CombatEvolved (ASI)는 끕니다.
3. 마운트한 뒤 게임을 실행합니다.

음성이 안 나오면 `CrimsonDMC_sounds` 폴더를 `bin64`에 직접 복사해 주세요.

음성 팩: zip을 DMM에 설치하고 ASI 탭에서 CrimsonDMC_ScarletVoicePack을 켜 주세요.

CombatEvolved.asi, Damiane Identity와는 같이 쓰지 마세요.

0.7.5의 ini도 그대로 쓸 수 있습니다. `ElementKeys=4,5,6,7`은 `5,6,7,8`로 읽습니다.

### 알려진 문제

- 진짜 대포 없이 웅카 스타일로 포격하면 연속으로 나가지 않고, 가끔 "탄환 부족"이 뜹니다. 한손 대포를 끼면 정상입니다.
- 웅카 로켓 대시(비행 중 B)를 쓰면 까마귀 날개 모습이 사라집니다.
- 데미안 체형 캐릭터(데미안, Heroine of Pywel 여성 클리프)는 클리프 비행으로 날지만, 까마귀 날개 모습은 DCOR(활강 차트)이 있어야 나옵니다. 없으면 데미안 방패 글라이더 자세로 납니다.
- Crimson Scarlet은 Character Creator(CC) 기반입니다. 홍련 스타일은 Heroine of Pywel(HoP) 기준으로 만들고 테스트했습니다.
  - HoP에서는 Crimson Scarlet의 공중 기동(홍련 자체 비행)이 기본 캐릭터 비행으로 나갑니다. 홍련 비행에는 CC가 필요한 것으로 보입니다.
  - Crimson Scarlet을 쓰면 환도 모델이 바뀌어서, 다른 스타일에서도 바뀐 모델로 보입니다.
- 데미안 조작 시: 웅카 스타일 포격(R3) 뒤 잠깐 움직임이 어색할 수 있습니다.
- 지도, 상점, 대화 화면은 다 확인하지 못했습니다. 십자키가 막히면 LB를 누른 채 쓰거나 Ctrl+0을 누르세요.

### 버그 제보

이슈에 `bin64\CrimsonDMC.log`를 첨부해 주세요. ini에서 `MarkKey=F9`로 설정하고 문제가 생긴 직후 F9를 누르면 직전 4초의 판정이 로그에 기록됩니다. 게임이 저절로 꺼졌다면 로그 끝의 `EXCEPTION` 줄에 오류가 난 모듈 이름이 남습니다.

### 변경 내역

**0.7.7**
- 추가: 모든 캐릭터. 데미안, 웅카를 조작할 때도 스타일이 적용됩니다 (`Heroes`).
- 추가: 십자키 ↓ / 키보드 4에 홍련(Crimson Scarlet) 스타일. 속성 기술 키는 5 / 6 / 7 / 8로 바뀝니다.
- 추가: 어느 스타일, 어느 캐릭터든 클리프 까마귀 비행 (`FlightKliff`).
- 추가: 창고·요리 화면에서 십자키와 키가 게임으로 넘어갑니다.
- 추가: 스타일 음성 파일 여러 개를 랜덤 재생(직전 것은 제외), 선택 파일 Scarlet style change Voice Pack.
- 수정: Crimson Mod Menu 1.0.0에서 키보드 스타일 키 1 / 2 / 3이 다시 작동합니다.

**0.7.5**
- 추가: 스타일별 무기(한손 / 양손 / 그대로).
- 추가: 같은 스타일 키를 한 번 더 누르면 한손 ↔ 양손 전환과 Switch 음성.
- 추가: 음성 세트 DMC(긴 잔향, 새 기본값)와 Fast, 메뉴의 음량 슬라이더.
- 수정: 게임의 4번 속성 기술을 7번 키로 옮깁니다(4/5/6/7 = 게임의 1/2/3/4). 전에는 누를 키가 없었습니다.
- 게임 코드 밖에서 오류가 나면 모듈 이름을 로그에 남깁니다.

**이번에 못 한 것:** 스타일별 특정 무기 지정(예: 클리프 검방, 데미안 쌍검). 게임이 인벤토리 장비를 끼우는 처리가 보호된 코드 안에 있어서 모드가 접근하지 못했습니다. 원형 메뉴 입력을 대신 눌러 주는 방식은 작동했지만, 메뉴가 뜬 채로 1초쯤 걸려서 뺐습니다.
