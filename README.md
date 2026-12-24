# Crimson DMC

Real-time combat style switching for Kliff in **Crimson Desert**, inspired by Devil May Cry.

Press a set key (**1 / 2 / 3**, or **D-pad ← / ↑ / →** on a gamepad, rebindable) to switch between **Kliff, Damiane and Oongka** combat styles. It works with fists and every weapon.

- Compatible with **Heroine of Pywel** (female Kliff) and **Damiane Combat Overhaul Rebound (DCOR)**. It also works on vanilla Kliff.
- Game version: **Crimson Desert 2.07.03 (Steam build 4090) only**. On any other build it does nothing and writes `STOP` to its log.

[한국어 설명은 아래에 있습니다.](#한국어)

## Download

The packaged mod (ASI, ini and style voices) is on the [Releases](../../releases) page.

## Features

- **Three styles:** Kliff, Damiane and Oongka. In combat checks the game treats Kliff as the chosen character, so he uses that character's moveset and skills.
- **Keyboard:** 1 / 2 / 3. The game's elemental skill keys 1 / 2 / 3 move to 4 / 5 / 6 automatically. Set `MoveElementKeys=0` to turn this off.
- **Gamepad:** D-pad ← / ↑ / →. Hold LB with ← / ↑ / → for the game's own D-pad functions. D-pad ↓ is unchanged.
- **Automatic pass-through:** the D-pad and keys work as normal in game menus (Start / View), while you read books and documents, and during loading.
- **Style voice:** a short voice line plays on each style change. It can be turned off.
- **Remembers your style:** the last style is kept between sessions.
- **Pause key (Ctrl+0):** turns style switching off and on, e.g. for a scripted scene.
- **Crimson Mod Menu page (optional):** rebind keys, turn features on or off, show an on-screen style notice, and add radial-menu buttons.
- **Only Kliff is affected.** The real Damiane and Oongka, NPCs and enemies are not touched.
- **No code patches.** No game code bytes are patched. It swaps a few entries in the game's action-chart condition-handler table and redirects the game's own input imports. Nothing is written to your save.

## Skills

- **Skills follow what the style's character has learned in your save.** In Damiane style, a skill works only if Damiane herself has learned it. This includes Axiom Force levels. For example, Axiom Force level 2 in the air and Damiane's max-charge Y-hold both need Damiane to learn them. Costs and cooldowns apply as usual.
- **Movement is the exception.** Crow-wing flight works in every style and needs Kliff's own crow wing skills. The air moves depend on the style:
  - **Sky step:** Damiane style only. It works once Kliff has learned his double jump.
  - **Oongka's rocket moves** (vertical boost, fast flight, rocket dash): Oongka style only. They are always usable in that style.

## Recommended mods

| Mod | Author | Notes |
|---|---|---|
| [Damiane Combat Overhaul Rebound](https://www.nexusmods.com/crimsondesert/mods/4874) | quanticX | Recommended. Damiane style uses its expanded moveset. |
| [Crimson Mod Menu](https://www.nexusmods.com/crimsondesert/mods/4701) | dofo7777 | In-game settings page. |
| [Combat Evolved](https://www.nexusmods.com/crimsondesert/mods/3668) | AerowynX | Lets Kliff hold Damiane / Oongka weapons. Use only its weapon-slot data and Equip Everything, and **turn off CombatEvolved.asi**. |
| [Heroine of Pywel](https://www.nexusmods.com/crimsondesert/mods/3724) | AerowynX | Optional, for female Kliff. |

## Install

**With DMM**
1. Install the zip in DMM, or extract it into DMM's `mods` folder.
2. In the ASI tab, enable **CrimsonDMC** and make sure **CombatEvolved** (ASI) is off.
3. Mount and start the game.

If the style voice doesn't play, copy the `CrimsonDMC_sounds` folder into `bin64`, next to `CrimsonDMC.asi`.

**Manual:** copy `CrimsonDMC.asi`, `CrimsonDMC.ini` and the `CrimsonDMC_sounds` folder into the game's `bin64` folder. You need an ASI loader.

**Do not run it together with:**
- **CombatEvolved.asi.** Both mods change the same checks. If both are on, Crimson DMC stops itself and changes nothing.
- **Damiane Identity.** Crimson DMC replaces it.

## Settings

Change these in `CrimsonDMC.ini` or on the Crimson Mod Menu page.

| Key | Default | Meaning |
|---|---|---|
| `KliffKey` / `DamianeKey` / `OongkaKey` | `1` / `2` / `3` | Style keys, e.g. `Ctrl+F1`, `Num5`, `None` |
| `PauseKey` | `Ctrl+0` | Turns style switching off and on |
| `MoveElementKeys`, `ElementKeys` | `1`, `4,5,6` | Where the elemental skill keys go |
| `DpadStyles` | `1` | `0` leaves the D-pad as it is |
| `DpadGameButton` | `LB` | Hold it to use the game's own D-pad functions |
| `StyleVoice` | `1` | Turns the style voice on or off |
| `VoiceVolume` | `100` | 0–100. The voice plays through Windows, not through the game's volume settings. |
| `StyleNotice` | `1` | On-screen notice (needs Crimson Mod Menu) |
| `Style`, `RememberStyle` | `Damiane`, `1` | `Style` is the start style. `RememberStyle=1` starts with the last style used instead. |
| `Mode` | `1` | `0` only observes and writes to the log. Nothing changes in game. |

The other keys are described in the ini.

## Known issues

- **Oongka style without a real cannon:** ground cannon shots don't chain, and the ammo check sometimes reads "no ammo". With a real one-hand cannon equipped, it works normally.
- **Oongka's rocket dash (B in flight)** hides the crow-wing visual.
- **Other D-pad screens:** not every screen that uses the D-pad has been tested (map, shops, dialogue). If the D-pad is blocked somewhere, hold LB or press Ctrl+0.
- **Quests and cutscenes:** character checks there may also answer as the chosen style. If something looks wrong, switch to Kliff style or pause.

## Bug reports

Open an issue and attach `bin64\CrimsonDMC.log`.

For a detailed report:
1. Set `MarkKey=F9` in the ini.
2. Press F9 right after the problem. This writes the last 4 seconds of checks to the log.

## Building

You need MSVC x64 (Visual Studio 2022 Build Tools). In the `src` folder, run:

```
cl /O2 /MT /W4 /utf-8 /LD CrimsonDMC.c /Fe:CrimsonDMC.asi /link user32.lib winmm.lib
```

## How it works

- **Condition handlers:** the game keeps its action-chart condition handlers in one table (type `T` at `TABLE_RVA + (T - 0x83) * 8`). Crimson DMC swaps the entries for a few types with its own wrappers. These are the character check, the classindex share value, skill-usable, equipment checks and key checks.
- **Answers:** for Kliff, the wrappers answer as the chosen style's character. Everyone else gets the game's original answer.
- **Start-up check:** before hooking, it checks the exe's PE timestamp and the expected table entries. If either differs, it hooks nothing.
- **Input:** it redirects only the game's own import entries (XInput, raw keyboard input, GetAsyncKeyState). Other mods still see the real input.

## Credits and license

- The style switch idea comes from the style system of *Devil May Cry*. This is a fan mod and is not affiliated with or endorsed by Capcom. No Devil May Cry audio is included. The voice clips are the author's own TTS recordings.
- `src/crimson_mod_menu_api.h` is from [Crimson Mod Menu](https://github.com/dofo7777/Crimson-Mod-Menu) (MIT License; dofo7777, Daebak, Ahplla, Ratrider). See `THIRD_PARTY_NOTICES.txt`.
- The rest of the code is under the MIT License. See `LICENSE`.

---

## 한국어

캐릭터의 스타일을 Devil May Cry처럼 실시간으로 변환시킵니다!
지정된 키(**1/2/3**, 패드 **십자키 ←/↑/→**, 수정 가능)를 누르면 **클리프, 데미안, 웅카** 전투 스타일로 전환합니다. 맨손이든 어떤 무기든 똑같이 적용됩니다.

- **Heroine of Pywel**(여성 클리프), **DCOR**과 호환됩니다. 순정 클리프에서도 작동합니다.
- **붉은사막 2.07.03 (스팀 빌드 4090) 전용**입니다. 다른 버전에서는 아무것도 하지 않고 로그에 `STOP`을 남깁니다.
- 배포 파일(ASI, ini, 스타일 음성)은 [Releases](../../releases)에 있습니다.

### 기능

- **조작**
  - 키보드: 1 / 2 / 3. 원래 1 / 2 / 3에 있던 속성 기술은 자동으로 4 / 5 / 6으로 옮겨집니다.
  - 패드: 십자키 ← / ↑ / →. LB를 누른 채 ← / ↑ / →를 누르면 게임 원래 기능이 나갑니다. ↓는 그대로입니다.
  - 게임 메뉴(Start / View), 책·문서를 읽는 중, 로딩 중에는 십자키와 키가 자동으로 원래대로 돌아갑니다.
- **편의 기능**
  - 스타일 음성: 스타일을 바꿀 때 음성이 나옵니다. 끌 수 있습니다.
  - 마지막으로 쓴 스타일을 기억합니다.
  - 일시정지 키 Ctrl+0으로 스타일 전환 전체를 끄고 켤 수 있습니다.
  - Crimson Mod Menu 설정 페이지(선택): 키 변경, 기능 켜기·끄기, 화면 알림, 원형 메뉴용 버튼을 지원합니다.
- **안전성**
  - 진짜 데미안·웅카, NPC, 적에게는 영향이 없습니다.
  - 게임 코드를 고치지 않습니다. 세이브에도 아무것도 쓰지 않습니다.

### 스타일 참고

- 스킬은 세이브에서 **그 스타일의 진짜 캐릭터가 배운 것**만 나갑니다. 섭리의 힘 단계도 마찬가지입니다. 예를 들어 데미안 스타일에서 섭리의 힘 2단계 공중 기동이나 Y 꾹 누르기 최대 차지를 쓰려면 데미안으로 배워야 합니다.
- 이동기는 예외입니다. 까마귀 비행은 어느 스타일이든 되며, 클리프가 배운 까마귀 날개 스킬을 따릅니다. 공중 기술은 스타일마다 다릅니다.
  - **하늘 밟기:** 데미안 스타일에서만 나갑니다. 클리프가 이단 점프를 배웠으면 쓸 수 있습니다.
  - **웅카 로켓 기술**(상승, 고속 비행, 로켓 대시): 웅카 스타일에서만 나갑니다. 웅카 스타일이면 항상 쓸 수 있습니다.
- 웅카 포격은 원거리 무기 칸에 한손 대포를 끼고 포탄이 있을 때 나갑니다.
- 데미안·웅카 무기를 들려면 무기 슬롯 모드가 필요합니다(Combat Evolved의 데이터와 Equip Everything).

### 설치 (DMM)

1. DMM에서 zip을 설치합니다.
2. ASI 탭에서 CrimsonDMC를 켜고, CombatEvolved (ASI)는 끕니다.
3. 마운트한 뒤 게임을 실행합니다.

음성이 안 나오면 `CrimsonDMC_sounds` 폴더를 `bin64`에 직접 복사해 주세요.

CombatEvolved.asi, Damiane Identity와는 같이 쓰지 마세요.

### 알려진 문제

- 진짜 대포 없이 웅카 스타일로 포격하면 연속으로 나가지 않고, 가끔 "탄환 부족"이 뜹니다. 한손 대포를 끼면 정상입니다.
- 웅카 로켓 대시(비행 중 B)를 쓰면 까마귀 날개 모습이 사라집니다.
- 지도, 상점, 대화 화면은 다 확인하지 못했습니다. 십자키가 막히면 LB를 누른 채 쓰거나 Ctrl+0을 누르세요.

### 버그 제보

이슈에 `bin64\CrimsonDMC.log`를 첨부해 주세요. ini에서 `MarkKey=F9`로 설정하고 문제가 생긴 직후 F9를 누르면 직전 4초의 판정이 로그에 기록됩니다.
