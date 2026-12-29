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

## Its own look

The title says "Frapper Party 4 Ultra Edition" and Party Mode is called "Pull up to Mario's" in the mode select. Both are pictures
in `res/art`, drawn by `tools/art/make_art.py`. Replace the PNG files to change them, or delete them to see the originals.

The ticket for Party Mode has the picture `res/art/ticket-party.png` on it (`src/port/ticket.cpp`). It is printed onto the paper of the game's own ticket, which is read from the player's disc, with worn ink and creases. Any other picture of that size will do.

## Picture: 16:9 and the refresh rate

Both are in **F1 → Settings → Video**, and both only change what is drawn. Players in an online game can have different ones.

- **Picture Shape** (`src/port/widescreen.cpp`). The game goes on believing in a 640x480 picture. For 16:9 that picture is shown on a wider area, and everything drawn into it is made narrower by the same amount: `CMakeLists.txt` renames `GXSetProjection` to `partyboard_set_projection` in the whole game. Cameras see more on both sides, sprites and texts stay in the 4:3 area in the middle, and sprites that reach from the left edge to the right one still do (`SprFullCheck` in `src/game/sprput.c`). Pictures for textures and shadows keep their shape (`partyboard_set_projection_raw`, `partyboard_camera_raw_set`). Effects that put the screen on something use `HU_WIDE(aspect)`.
- **Refresh Rate** (`src/port/frame_rate.cpp`). The game calculates 60 steps in a second, and that stays. Above 60 Hz the last step is drawn several times, with everything that moved put between the last two steps. What moved is found in `extern/aurora/lib/gfx/interpolation.cpp` by matching the draws of both steps: matrices and the positions of vertices are blended, and what jumped too far (a new camera, a particle in the place of another) isn't. The old Nintendo 64 minigames say themselves what belongs together (see there). This shows a movement up to a sixtieth of a second later. If the graphics card is too slow, pictures in between are left out, never steps of the game.
- The changes to Aurora are in `cmake/aurora.patch`, which CMake applies to the submodule.

`PARTYBOARD_FRAME_RATE_TEST=n` draws n pictures per step, however long that takes.

## The new characters: Genie, Toad, Boo and Koopa Kid

The genie from the Magic Lamp and three of the boards' hosts have places of their own next to the eight characters when a party is set up, for players and for the computer. Nothing of them is in this repository: they are made at run time from the player's own disc. The code calls them guests (`include/port/genie.h`).

- **Whose place they take.** Hundreds of the game's tables have eight entries, one per character. At most four play, so there are always characters nobody uses: once all four are chosen, every guest takes the place of one of them (`partyboard_guests_place`). `src/port/genie.cpp` then swaps every file that is read for that character (`GetFileInfo` in `src/game/data.c`). Three bits in the saved player say which guest he is, so a saved party brings him back.
- **The genie's body** (`src/port/genie_model.cpp`). The disc has him as a 3D model, but with a skeleton that no animation of the players fits. A new model file is put together in memory: skeleton and item hooks of the character whose place he has, with the genie's vertices moved limb by limb into that pose and tied to those bones. That is why every animation works, the ones that belong to a single minigame too. `kGenieSize` is how much larger he is than that character.
- **The bodies of Toad, Boo and Koopa Kid** (`src/port/puppet.cpp`). They have other proportions than any of the eight, so here the joints of the skeleton are moved to where the new body has its own. The animations keep turning them (`PUPPET_JOINT_STAY` and `PUPPET_JOINT_NEAR` in `src/game/hsfmotion.c`). `kPlans` has the measurements of all of them.
- **Their pictures** (`src/port/genie_art.cpp`) are drawn from the same models in the style of the originals: status bar, turn sign, character select, results, lottery, minigame scores.
- **Their voices.** Toad, Boo and Koopa Kid have the ones that they have as hosts. The genie's is that of the character whose place he has, only lower.
- Wins on the boards aren't counted for the character whose place they have.
- **Their things in the minigames** (`src/port/genie_props.cpp`, the table `kProps` in `genie.cpp`): crayons, skis, balloons, balls, dragster, slot machine pictures, the head in the snow and so on. They are made from Wario's, in the guest's color (`genie_tint`) and with his face or letter. The names and colors that are written in the code ask `partyboard_guest_at` or `partyboard_guest_color`.
- Only the looks change, the minigames' rules don't.
- They can be chosen in Party Mode and in all four kinds of Mini-Game Mode. Story Mode and the Extra Room have only the eight.

`PARTYBOARD_GUEST_TEST=0,1,2,3` makes the players of a test game (`PARTYBOARD_DX_TEST`) genie, Toad, Boo and Koopa Kid, -1 leaves a player as he is. `PARTYBOARD_DX_TEST_SOLO=n` says who is alone in 1 vs. 3 minigames.

## The Nintendo 64 games: looks, boards and minigames

All of them need the player's own ROM files of Mario Party, Mario Party 2 and Mario Party 3 (North American, `.z64`, `.n64` or `.v64`). Party Board looks for them next to the disc image and next to the program, and in folders called `n64` or `roms` there; **F1 → Settings → N64** shows what it found and takes other files. Nothing of these games is in this repository, except the picture on the arrow sign (`res/art/n64-logo.png`), which can be replaced.

### Looks

X on the character select screens of Party Mode and Mini-Game Mode changes the look of the character under the cursor. Every character has his own, and the line at the bottom says so ("X Change Skin"). The looks come one after the other, those whose ROM file is missing are left out:

1. as in this game,
2. as in Mario Party 3,
3. for Mario, Luigi, Peach, Yoshi, Wario and Donkey Kong, what they wore on the boards of Mario Party 2: pirate, cowboy, astronaut, explorer and wizard (Pirate, Western, Space, Mystery and Horror Land; on Bowser Land they wore what they always wear). Mario Party 2 had no other characters.

- `src/port/n64/rom.cpp` reads the games' file systems and unpacks their formats, `form.cpp` reads their models: stiff pieces that hang on each other.
- `src/port/n64/skin_model.cpp` puts every piece on the bone of this game's skeleton that it belongs to. That is why all animations work. The genie of the old Magic Lamp is a single piece with crossed arms. In the pictures he stays like that; to play he gets arms that move.
- The models of Mario Party 2 have the same joints as those of Mario Party 3 (`kClothes` in `skin_model.cpp`), hats belong to the heads.
- Toad, Boo and Koopa Kid come from Mario Party 3 as well (`old_puppet` in `skin_model.cpp`) and get their skeleton from `puppet.cpp`, like their looks from the disc.
- Pictures of the character (status bar, results and so on) are drawn from the old model as well (`skins.cpp`).
- Only what is drawn changes. Online, X goes through the looks for which at least one of the players has the file, and everybody sees those for which they have it themselves. A saved party keeps them (`look` in `PlayerState`).

`PARTYBOARD_SKIN_TEST=0230` sets the looks for a test game, one digit (`N64_LOOK_...`) for each character, and after the eight for genie, Toad, Boo and Koopa Kid.

### Legacy Boards

The arrow with the N64 logo, left of the hosts on the board select, leads to the 20 boards: 8 from Mario Party, 6 from Mario Party 2 and 6 from Mario Party 3. Left and right change the board, up and down the game.

- They are played with this game's rules, including everything from DX: items, shops, hidden blocks, the lottery, Boo, the last five turns and all options from the Mods tab.
- **Board numbers.** `GWSystem.board` 9 to 28 are these boards. `GWBoardGet()` answers with one of the five normal boards for them (the one that lends its host and music), so that every table of the game fits. `GWLegacyGet()` says which one it really is (-1: none). All of them are one overlay, `src/REL/w30Dll`.
- **Ground and spaces.** The boards of the old games are pictures, painted for one camera. `src/port/n64/legacy.cpp` lays the picture on the ground as seen from that camera, and the camera of the board always looks from there. The positions of the spaces come from the ROM, so they are where the old game has them. `legacy_data.inc` says which space leads where, what kind it is, and where shops, lottery, Boo and stars are.
- **Shops, lottery, Boo's house and star.** This game's boards have a raised frame for each of these and an arrow on the path where they are entered, all of it part of the board's model. Here `src/game/board/tile.c` keeps track of them: they lie folded, at three quarters of their size, on a platform next to the path, and grow to full size away from the path while somebody is in there. `DrawPlatform` and `DrawArrow` in `src/REL/w30Dll/main.c` draw platform and arrow. The arrow points to the nearest side of the tile. The star's platform is a little smaller than on this game's boards. Where the old game has a place for the same thing, it is used. The spaces around an arrow are moved along the path (the numbers after the spaces' own in `legacy_data.inc`), so that the arrow is as far from the space before it as from the one after it, and no nearer than spaces usually are to each other. Spaces where ways meet and those on a painted circle stay where they were.
- **Paths.** Forks, one-way paths and connections that change during a game in the old games are all open here. Characters jump over gaps where the old games carry them.
- **Events** of the boards from Mario Party and Mario Party 2 are in `src/REL/w30Dll/events.c` and `events2.c`, those of the boards from Mario Party 3 in `events3.c`, see below.
- **Signs on the ground.** Mario Party 3 marks its shops, banks and Boo with painted signs. This game's own pieces stand there, and there is only one bank, so `src/port/n64/wipe.cpp` paints the signs out when a board is loaded, with the ground around them (`kSigns` in `legacy.cpp` says where they are).
- **Online**, every PC tells the others which ROM files it has, and only boards that everybody has can be chosen.

`PARTYBOARD_DX_TEST=9` to `28` starts a test game on one of them, `PARTYBOARD_DX_TEST_LEGACY=0` to `19` chooses one in the menu instead of the host's board.

### Events on the boards from Mario Party

`src/REL/w30Dll/events.c` has all of them. They change where a space leads (`BoardSpace.link`) or what color it has while the game runs, so forks, computer players and items all go by it. What has to be kept is in `GWSystem.board_data` and is saved with the game. The Whomps, plants and stones are read from the player's ROM (`kProps` in `legacy.cpp`, `prop.cpp`). Numbers of spaces are those of the old game, `Space()` translates them.

- **DK's Jungle Adventure**: Whomps close one way of three forks and want 10 coins to step aside. Coin Stones only let players with 20 coins through. Happening Spaces send a boulder down the path, and who doesn't get away lands near the start.
- **Peach's Birthday Cake**: the Flower Lottery decides between the cake's upper floor and Bowser. Happening Spaces plant a Piranha Plant for 30 coins, and it steals a star from the next one who lands there.
- **Yoshi's Tropical Island**: the Thwomps at the bridges want a coin more than the last one paid. On Happening Spaces Bubba carries the star to the other island.
- **Wario's Battle Canyon**: cannons shoot players to a space of the next hill, and Happening Spaces turn them around. The Fly Guy brings somebody to Bowser's hill for 10 coins. Bowser's cannon costs 20.
- **Luigi's Engine Room**: red and blue doors, one color is open. They change every turn and on Happening Spaces. Pisudon changes them for 20 coins, and steam throws players back.
- **Mario's Rainbow Castle**: at the top is Toad with a star, or Bowser with a false one for 40 coins. The tower turns after every visit and on Happening Spaces.
- **Bowser's Magma Mountain**: the heads at the shortcuts let players try their luck for 10 coins. Happening Spaces make the volcano erupt, and Blue Spaces are Red Spaces for two turns.
- **Eternal Star**: warps that lead somewhere else after every visit to Bowser. Baby Bowser has the star and only gives it to a player who beats him at dice. Happening Spaces send everybody back to the start.

### Events on the boards from Mario Party 2

`src/REL/w30Dll/events2.c`, with what both games share in `events.c` (`events_lib.h`). Routes, places and prices were read from the old game's code. `EvPlaceGet()` also knows the places that are not on a player's way: ships, docks, pipes, the rails. The bank and the Item Shops of the old game are not there, this game has its own shops and lottery.

- **Pirate Land**: Happening Spaces make the pirate ship fire at everybody on two of the bridges, and who is hit starts from the beginning. On the Blue Spaces at the docks Sushi takes people to the next dock for 5 coins (`boardSpaceBlueHook`). Thwomps at the shortcuts want a coin more than the last one paid.
- **Western Land**: the Steamer waits at one of three stations. On Happening Spaces it goes to the next one, and throws everybody on its tracks back to the start. A ride is 5 coins, and a block decides whether it goes forward or backward. At the milk bar 20 coins make everybody come over.
- **Space Land**: on Happening Spaces a speeder chases everybody on its lane to the other side. If somebody has paid the Snifit Patrol 5 coins, they go all the way to the middle. Everybody who passes the middle lowers the countdown, and at 0 the Bowser Coin Beam takes all coins of the players on the diagonal.
- **Mystery Land**: Happening Spaces take a player to the next of the four places. A UFO goes between two of them for 10 coins, and gets lost one time in six. The curse for 5 coins lets somebody roll only 1 to 3, like a Poison Mushroom.
- **Horror Land**: day and night, two turns each. Happening Spaces, the lamp in the mansion (10 coins, by day) and a dance with the ghosts (10 coins, by night) change it. The night is the board's other picture (`partyboard_legacy_night`). Whomps guard one way of three forks for 5 coins and don't move at night, Mr. I takes everybody on his way to the other end (10 coins, 5 at night), and at night Big Boo steals from all others at once (15 coins, or 150 for stars).
- **Bowser Land**: every five turns the Bowser Parade takes everybody on its route to the start, for two coins a space. At three offices its route can be changed for 5 coins, footprints show it. Happening Spaces are pipes to another one, or the way onto and off the Bloober ride.

Each of these boards has its two **Skeleton Key gates** where the old game has them, each in the look of its board: a pirate's gate, saloon doors, sliding doors, a stone slab that falls over and is a bridge, a cottage door, and one that Bowser guards. With a key you are asked at the fork. The gate opens, you choose the way, and it shuts behind you. Computer players open one if that brings them much nearer to the Star, and the Item Shops sell keys there now. Some places of the Star are only behind a gate, and so is Big Boo in Horror Land. In Mystery Land the gates connect the islands; the UFO and the Happening Spaces are the other ways between them. Whoever walks backward comes through from the other side without a key. (`gateAt` and `gateDoors` in `events2.c`)

### Events on the boards from Mario Party 3

`src/REL/w30Dll/events3.c`. What it shares with the others, like people running along a way or being knocked over, is in `events_move.c`. In some of them players have to press A at the right moment. Computer players make it as often as their level says (35, 50, 70 or 85 percent). `Events3Walk()` returns 1 if somebody has been moved and walks on from there, and 2 if that was one of his steps. `boardLandHook` comes before what a space does, and `boardRollAgain` gives another roll.

- **Chilly Waters**: Happening Spaces send a snowball around the middle of the board. Those on its way jump over it with A, or run from it to one of the pink circles. The snowman throws it for 5 coins. On the lake people slip, and with a second player on it the ice breaks and both land at the start.
- **Deep Bloober Sea**: a Bloober's arm carries players over the trench. The big fish swallows who is near its mouth and doesn't tap A, and an arrow says where it blows them to. At Sushi's torpedo one of four buttons is the wrong one.
- **Spiny Desert**: whenever the Star moves there are two, and one is a mirage. Happening Spaces are sand pits that lead to each other. Between the cacti players jump twice.
- **Woody Woods**: Woody gives fruit for 5 coins or another roll, the evil tree fruit that costs 5 coins or makes players walk backward. Monty Mole's signs say which way is open. He turns them every turn, on Happening Spaces, and for 5 coins in his huts.
- **Creepy Cavern**: mine carts take players to the other end of the rails for 5 coins, if they jump on with A in time. On Happening Spaces by the rails one chases everybody there. The Whomp King lies on one of two ways and wants an item to turn over (Skeleton Key, Mushroom or Poison Mushroom).
- **Waluigi's Island**: everybody who passes the island of dynamite counts down from 5, and at 0 the players there lose all of their coins. An arrow in the middle says where to go, and is stopped with A. One of two ways has a trap, pipes lead back to the start, Happening Spaces turn the bridges, and the spaces of the small island change every turn.

Each of these boards has its two **Skeleton Key gates** where the old game has them. They work like the gates of this game: with a key you are asked at the fork, and it is used up. Computer players open one if that brings them much nearer to the Star. On Spiny Desert two of the eight places of the Star, and Boo, are behind the gates, as in the old game; the first cactus is the other way in.

`PARTYBOARD_DX_TEST_SKILL=100` is how often computer players press A in time.

`PARTYBOARD_DX_TEST_EVENT=n,v` sets byte n of what is saved for these boards, such as `8,2`: night in Horror Land. `PARTYBOARD_DX_TEST_YES=1`: computer players take every offer. `PARTYBOARD_DX_TEST_ROLL=1,3,4,6` is a roll for each player.

`PARTYBOARD_DX_TEST_FROM=o26` starts the first turn on that space of the old game (with `PARTYBOARD_DX_TEST_FROM_ALL=1` every turn of everybody), `PARTYBOARD_DX_TEST_ZOOM=0.35` shows more of a board, and `PARTYBOARD_DX_TEST_TOUR=1` stands at every shop, lottery, Boo's house and star of it in turn (2: goes into the first four, 3: stands at its gates instead, shut and open). Test games write what the events say to the log ("DX says").

### Minigames

All minigames of the three games, 190 with the courses of Driver's Ed counted one by one: 51 from Mario Party, 69 from Mario Party 2 and 70 from Mario Party 3.

Mario Party 2 brought 20 minigames of the first game back, three of them under another name: Mario Bandstand as Toad Bandstand, Mushroom Mix-Up as Hexagon Heat and Desert Dash as Dungeon Dash. Only the most recent version of each is offered, in the book and in Party Mode, so 170 are left. (Some of them have another kind there: Face Lift, Grab Bag, Hot Bob-omb and Crazy Cutters are battles, Balloon Burst and Toad Bandstand are two against two.) If the ROM file of Mario Party 2 isn't there, the first version is offered instead. The list is `kAgain` in `n64mg.cpp`.

- **Mini-Game Mode**: the book has one more tab, **N64**, with the minigames of all three games by their names. It is there if any of the ROM files is, and has what those contain. The picture next to the list is the minigame itself, played by computers, with a small sign that says which game it is from. Holding the stick scrolls by whole pages, and from one end of the list it goes to the other. Holding START leaves a minigame.
- **Party Mode**: the roulette after a turn, the choice on Battle Spaces and the duels take from this game as often as each of the old games that are there would come up, and all old minigames of a kind are equally likely. Bowser's Big Blast doesn't come up as long as those of this game do, as Bowser's Bigger Blast is the newer version of it. On Item Spaces it is sometimes an old one-player minigame instead of the two boxes: the item minigames of Mario Party 2 and 3 give the item of DX with the same meaning, the one-player minigames of Mario Party give coins. **Settings → Mods → Turns → Mario Party 1-3 Minigames** turns that off or leaves only the old ones. A list of minigames that you have put together yourself stays as it is, and so does the Story Mode.
- **Only in the book**: Bumper Ball Mazes, Driver's Ed, Game Guy's four games, Stardust Battle and Dizzy Dinghies, which don't belong to a turn. Nobody ever made a computer player for Dizzy Dinghies.
- **Buttons**: A, B, START, the stick, the D-pad and R are what they were. Z or L is the old Z, Y is L, and the C-stick is the four C buttons. The old explanation comes first, with its own practice.
- **Characters**: Mario Party and Mario Party 2 have no Daisy and no Waluigi, so somebody else plays for them there. The four new characters play as the character whose place they have.

How it works: `src/port/n64/console` is a small Nintendo 64. `cpu.cpp` runs the old program from the ROM file, `signal.cpp` the program that makes its sound, `display.cpp` turns its drawing commands into triangles and `screen.cpp` draws them with everything else. So a minigame plays as it did, with its own computer players and pauses. `quick.cpp` does the common instructions of the processor from a list in which they are taken apart already, and leaves everything unusual to `cpu.cpp`; both have to do exactly the same. The sound program calculates with eight numbers at once (`eight.hpp`). The console is started once for each game, up to the place where the old program opens its first menu, and that state is kept (nothing is written to the disk). A minigame begins from there: `minigame.cpp` writes who plays into the memory and asks the program for one minigame instead of its menu, and when it wants to leave, the result is read from the memory. `minigames.inc` lists them. `src/port/n64/n64mg.cpp` connects that with this game and `src/REL/n64mgDll` is the overlay they all play in.

The old program calculates on a thread of its own (`runner.cpp`) while this game shows its pictures, so it doesn't take their time. What it has made is fetched one step later, on every PC, so an online game stays the same.

The old games make a new picture only for every second step, 30 in a second. `motion.cpp` puts everything that moved on its way between the last two of them, so that it moves with each picture of the chosen frame rate, also in the explanation before a minigame and in the book. The pieces of a model are recognized by the place in the memory that their points came from. Pieces that hang together move together or not at all, and what jumped, turned around at once or would be torn apart is shown where it is. The textures that flow and the light go the same way. `AuroraSetDrawMovement` tells the drawing library how the corners were at the beginning of a step.

Online it is the same: everybody's console gets the same buttons and the same random numbers. Only old games that everybody has the ROM of are there.

`PARTYBOARD_DX_TEST_MG64=n` starts entry n of `minigames.inc`, with `PARTYBOARD_DX_TEST_RULES=1` from its explanation. `PARTYBOARD_DX_TEST_SOLO64=n` is what comes up on Item Spaces. `PARTYBOARD_DX_TEST_MENU=10` opens the book. `PARTYBOARD_DX_TEST_MG64_TOUR=from,frames` shows them all in turn. `PARTYBOARD_DX_TEST_POOL=n` writes n choices of each kind to the log.

## Multiplayer tab

Up to four people play together online, each on their own PC. **F1 → Settings → Multiplayer** has everything:

- **Create Room**: give it a name, a password if you want one, and the number of players. All of it can stay as it is.
- **Copy Invite**, in the room: copies a link. Send it to your friends.
- **Join with Invite**: copy the link that a friend sent you and press this. The server, the room and its password are all in it, so there is nothing to type. Whoever has the link can join until the game starts.
- **Search for Rooms**: the list of open rooms with their host, players and whether they need a password. Pick one to join.
- In the room everyone sees who is there and which mods the host has turned on. The host can remove players and starts the game.
  It restarts for everyone and goes on together.

Before the first time, one of you has to set up a small server that keeps the list of rooms. It is free and takes a few minutes.
[server/README.md](server/README.md) says what it is and how to do it. The others don't need its address, the invite has it.

Good to know:

- Everyone needs the same build (Play MP4DX.bat takes care of that) and the same MP4DX disc image.
- Everyone uses the controller of port 1 on their own PC. Player 1 is the host, the others follow in the order they joined.
- The host's mods, cheats and save file count for everyone. Nobody else's save file is touched.
- Every PC runs the game itself and only button presses are sent. The better the connection, the shorter the delay between a
  press and what it does. **Settings → Multiplayer** shows ping and delay during a game.
- If someone leaves, the computer takes over for them. If the host leaves, the game ends. Joining a running game is not possible.
- Players connect to each other directly, so they can find out each other's IP address. Play with people you trust.

It uses [libjuice](https://github.com/paullouisageneau/libjuice) (MPL 2.0), [IXWebSocket](https://github.com/machinezone/IXWebSocket)
(BSD 3-Clause), [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (Apache 2.0) and Mozilla's list of certificate authorities (MPL 2.0),
all unchanged, except that IXWebSocket accepts longer headers (`CMakeLists.txt`).

## Spotify as game music

**F1 → Settings → Audio → Spotify**, on Windows. The songs come from the Spotify app on your own PC, with your own account.

- **Use Spotify as Game Music**: plays the songs of the queue. While Spotify plays, the game's own music is silent, also the one of the old Nintendo 64 minigames. Sound effects and voices stay. When the queue is over, the game's music comes back.
- **Add a song**: in Spotify, right-click it, choose **Share** and **Copy Song Link**. Then press **F2** in the game, or **Add Copied Song** in the menu.
- **Together**: everybody in a room has the same queue, before the start and during the game. Each one can add songs, take their own out again and skip the song that plays. The host can take out every song. Everybody's own Spotify app plays them, so everyone who wants to hear the music needs the app. Whoever has it turned off hears the game's music and can still add songs.
- **Spotify Queue Sidebar** (**F3**): shows next to the game what plays, who made it, who added it and what comes next. The picture makes room for it and keeps its shape, 16:9 or 4:3 (Stretch becomes 4:3 as long). A window gets wider instead if there is room on the screen.

Good to know:

- If Spotify opens a song without starting it, press play in Spotify once.
- How loud it is, is set in Spotify or in the volume mixer of Windows. The volumes in the Audio tab are for the game.
- Whoever pauses Spotify or chooses something else there is left alone. **Song Queue → Go On with the Queue** joins the others again.
- Without Spotify Premium there is advertising between the songs, and whoever hears it is a little behind the others.

How it works (`src/port/music`): the game opens the link of a song, as a click on it in the browser does, and Windows tells what plays and how far it is (the media controls that also the keyboard's play button uses). Title, artist and length come from the public page of the song. There is no Spotify login in the game and nothing of Spotify in this project. The Web API of Spotify is not used, because its [rules](https://developer.spotify.com/policy) don't allow games. The host's PC keeps the queue (`music.cpp`), the others send it what they want through the lobby server, which needs no update for it. None of it touches the game itself, so an online game stays the same on every PC.

The old minigames mix their songs with everything else, so `Console::calm_task` lets their sound program run twice, the first time without the voices that play a song. That also gives the Music and Sound Effects volumes their meaning there.

For tests: `PARTYBOARD_SPOTIFY_TEST=file.json` is a pretend Spotify (`player_test.cpp` says what is in the file), `PARTYBOARD_SPOTIFY_CHECK=page:<id>` looks up a song and `PARTYBOARD_SPOTIFY_CHECK=media` tests the media controls of Windows. The Windows build does the last two.

## Mods tab

Press F1 in the game and open Settings. Everything on the Mods tab is off by default, except that Party Mode mixes in the old minigames if there are ROM files, and most of it takes effect right away.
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
- Mario Party 1-3 Minigames: Mixed In, Off, Only These. Whether Party Mode also plays the minigames of the Nintendo 64 games.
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

The Audio tab has the master, music and sound effects volume, and Spotify (see above).

Mario Party 4 DX is by WolfGC64 and contributors
([source](https://github.com/MarioPartyModding/MarioParty4-DX), [PolyForm Shield 1.0.0](https://polyformproject.org/licenses/shield/1.0.0)).
