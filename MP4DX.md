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

## Mods tab

Press F1 in the game and open Settings. Everything on the Mods tab is off by default, and most of it takes effect right away.
Options about how a game starts (turns, coins, items) need a new game. Speedrun Mode turns all of them off.

**Quality of Life**

- Advance Text Automatically: After a Moment, Instantly. Text boxes move on without a button press. Choices still wait for you.
- Instant Text. Text boxes show all of their text at once.
- Faster Board. Players walk faster, shops open faster and Mushrooms take less time to work.
- Skip Genie Cutscene. The Magic Lamp takes you straight to the Star.
- Easier Map Button. The map button also works while other buttons are held or pressed at the same moment.
- Taunts: Normal, Any Time, Off. Any Time also lets you taunt during your own turn, as fast as you like.
- Show Who Paused. The minigame pause screen shows the number of the controller that paused.
- Protect Final Results. The A Button only leaves the final results screen while the L or R trigger is held, so they can't be skipped by accident.

**Turns**

- Double the Turns. A new game lasts twice as many turns as you pick, up to 99.
- Hot Potato: Half of the Turns, Every Turn. Everyone trades places on the board at the end of the turn.
- Skip Most Turn-End Minigames. Only the turn before the last five and the last turn end in a minigame. The game saves after minigames, so it saves less often too.
- Last Five Turns Event: Random, Coins Doubled, Red to Bowser Spaces, Red to Fortune Spaces, Free Stars. Decides what the roulette lands on when the last five turns begin.
- End the Game From the Pause Menu. Press Z on the board's pause screen to end the game.

**Boards**

- More Item Spaces. Some of the Blue Spaces on every board become Item Spaces.
- Fortune Spaces Become Item Spaces. Replaces the spaces that start Reversal of Fortune.
- Hidden Blocks: Normal, Coins Only, No Coins, No Stars, No Items, None. Chooses what hidden blocks can hold. Coins Only hides three coin blocks.
- Hidden Block Ztars. Hidden blocks that hold a Star take one away instead.
- Toad: Teacups Are Junctions: Both, Bottom Right Only. Choose your own way instead of riding the teacups in Toad's Midway Madness.
- Goomba: Never Sent to Start. You always win the dice game against Goomba in Goomba's Greedy Gala.
- Boo: Red Boo Bridges Always On. The bridges in Boo's Haunted Bash never disappear.
- Koopa: Banana Peels Are Junctions. Choose your own way instead of slipping in Koopa's Seaside Soiree.
- Bowser: Bridges Fall After One Cross. The bridges in Bowser's Gnarly Party normally hold for three.

**Economy**

- Star Price: 20 Coins, Free, 40 Coins. The price is what you pay. Messages on the board still say 20.
- Bonus Ztars. Bonus Stars at the end of the game take a Star away.
- Starting Coins: 10, 20. How many coins everyone gets at the start of a new game.
- Blue Spaces Give: 3 Coins, 5 Coins. Still tripled in the last five turns.
- Red Spaces Take: 3 Coins, 20 Coins. Still tripled in the last five turns.
- Minigames Pay: 10 Coins, 20 Coins. What the winners of a minigame get. Coin and battle minigames stay the same.
- Boo Coin Steals: 5 Coins, Free. What Boo's house charges to steal coins.
- Boo Star Steals: 50 Coins, 40 Coins. What Boo's house charges to steal a Star.
- Boo Steals at Least 15 Coins. However hard the victim mashes, unless they have less.
- Bowser Spaces: Mostly Koopa Kid, 50/50, Always Bowser, Always Koopa Kid. Who shows up on a Bowser Space. Normally it is Bowser one time in five.
- Koopa Kid's Pity Coins: 20 Coins, 10 Coins, 50 Coins. What Koopa Kid gives to a player who has no coins.
- Reversal of Fortune Limit: 50 Coins, 80 Coins. The most coins that can change hands.

**Lottery**

- Lottery Price: 5 Coins, Free, 10 Coins. What a try at the lottery costs.
- Lottery Game: Random, Ball Machine, Scratch Ticket. Always play the same lottery game.
- Third Prize: Item Bag, Gaddlight or Warp Pipe, Magic Lamp or Crystal Ball. What third place wins.
- CPU Scratch Tickets: Can Win, Always Lose. Computer players never win with scratch tickets.

**Items**

- Use Any Number of Items. Use as many items as you like on one turn.
- Throw Items Away. Press X in the item menu to throw away the item you are looking at.
- Start With Mini and Mega Mushrooms. Everyone starts a new game with both.
- Events Work at Any Size. Mega players and players in a Bowser Suit can use Stars, shops, Boo and other events.
- Mini Mushroom Rolls: 1 to 10, 1 to 5. 1 to 5 is how the original game did it.
- Mini Pipes at Normal Size. Walk through the small pipes without a Mini Mushroom.
- Mega Players Don't Steal. Mega players no longer squash others for their coins.
- Bowser Suit Rolls Two Dice. The Bowser Suit also gives you a second die.
- Bowser Suit Steals: 30 Coins, 20 Coins. How much each player you pass loses.
- Item Space Items: DX Odds, One Item Only, Anything, Anything but Wacky Watch, Mini and Mega Only. One Item Only takes away the Item Bag. Anything gives every item the same odds, for hidden blocks too.
- Rare Items Any Time. Rare items normally show up on Item Spaces only near the end of the game.
- Item Bags Hold: DX Items, Any Item. Any Item includes the ones that are normally kept out of bags. On Item Spaces the rare ones still are.
- Shop Items: DX Odds, Anything, Anything but Wacky Watch. Anything gives every item the same odds in shops, all game long.
- Reserved Shop Items: Mushroom and Key, Warp Block Instead of Golden Mushroom, Skeleton Key Only, None. The items that every shop always has.
- Shops Open on the Last Turn. Shops are normally closed on the last turn.

**Minigames**

- Same-Space Duels: Last Five Turns, Always, Never. When landing on another player's space starts a duel.
- Battle Minigames Always 50 Coins. Everyone always has to put in 50 coins.
- Lucky Minigames: Normal, Only x2 and x3. Lucky minigames always multiply the prize, with even odds for x2 and x3.
- Manta Rings: No Mashing. Swim at full speed without mashing A.
- Kareening Koopas: Slower Tilt. The board tilts much more slowly.

The ideas come from the Gecko codes of the [Mario Party Netplay build of Dolphin](https://github.com/MarioPartyNetplay/Dolphin-MPN), by
gamemasterplc, WolfGC64, Rain, Aurelia, Ralf, Airsola, UnclePunch, Celerizer, SilverRoxas and others. The code behind them here is
written for this port.

Not included: 30Hz Gameplay, Debt Demolishers, the two "Balanced" item tables, More Whomps, and the codes for Three Throw,
Fish n' Drips and the shells in Kareening Koopas.

The Audio tab has the master, music and sound effects volume.

Mario Party 4 DX is by WolfGC64 and contributors
([source](https://github.com/MarioPartyModding/MarioParty4-DX), [PolyForm Shield 1.0.0](https://polyformproject.org/licenses/shield/1.0.0)).
