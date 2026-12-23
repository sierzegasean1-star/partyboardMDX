# MP4DX native port

Work in progress: Mario Party 4 DX features rebuilt on top of [Party Board](https://github.com/mariopartyrd/partyboard).

- Needs your own Mario Party 4 DX disc image. No game files are included here.
- The DX code lives in `src/game/board/dx.c`. Prices and shop odds are read from your disc.
- Windows builds: **Actions** tab > **MP4DX Windows build** > newest run > **MP4DX-Windows** under Artifacts.

Done: all 25 DX items, the 7-item shop, real Item Spaces, Skeleton Key gates and minigame doors, sound.

Not done yet: DX's full CPU item logic (CPU players use simpler rules and do not trade Skeleton Keys), DX items in the
board item minigames, and DX's changes to hidden blocks, the lottery and last-five-turns duels.

Mario Party 4 DX is by WolfGC64 and contributors
([source](https://github.com/MarioPartyModding/MarioParty4-DX), [PolyForm Shield 1.0.0](https://polyformproject.org/licenses/shield/1.0.0)).
