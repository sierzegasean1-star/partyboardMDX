# MP4DX native port

Work in progress: Mario Party 4 DX features rebuilt on top of [Party Board](https://github.com/mariopartyrd/partyboard).

- Needs your own Mario Party 4 DX disc image. No game files are included here.
- The DX code lives in `src/game/board/dx.c`. Prices and shop odds are read from your disc.
- Windows builds: [latest build](https://github.com/sierzegasean1-star/partyboardMDX/releases/tag/mp4dx-latest). Unzip it and start
  the game with `Play MP4DX.bat`, which installs newer builds on its own. `partyboard.exe` starts the game without checking.

Done: all 25 DX items, the 7-item shop, real Item Spaces, Skeleton Key gates and minigame doors, sound, DX's CPU item and
shop rules, DX's CPU junction choices, hidden blocks, the lottery, Sparky Stickers that stop players, and duels, triple coins
and the 50 coin prize in the last five turns.

Beyond DX: the item minigames on the boards can also give out DX items (DX itself keeps them to the original ones).

Mario Party 4 DX is by WolfGC64 and contributors
([source](https://github.com/MarioPartyModding/MarioParty4-DX), [PolyForm Shield 1.0.0](https://polyformproject.org/licenses/shield/1.0.0)).
