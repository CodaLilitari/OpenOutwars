# How the original's network games work

What the GOG release does when several people play it with one another: who decides what, what goes over the wire, and by which rules somebody wins. The addresses are those of its `outwars.exe`. It was read there on 29 December 2026 and then [checked by letting the program play with itself](#the-check): up to eight copies in emulators, which our engine then plays the same, down to every byte that one tells another.

How to play it today, and what is planned, is in [multiplayer.md](multiplayer.md).

## Who decides what

There is no server. Every machine runs the whole mission, and each is in charge of one thing: the player who sits at it.

- **His own player** is the only one that a machine asks for keys, and the only one whom shots, falls and fires hurt there (`0x471C5C` does nothing for the others). He says himself that he has been hit and by whom, that he is dead, and that he is back.
- **The others** go on by themselves, as if each still held the keys that he held when last heard of (`0x428980` with 1 in EDX), until the next word of him.
- **Shots** fly on every machine. The one who fires only says that he has fired, and with what. On each machine the shot leaves from where that machine has him.
- **What there is only one of** is up to the host: who has a flag or the ball, whom an assassin is after, how late it is, and which pickup comes back.
- **The squads** of a mission act on every machine for themselves, each with random numbers of its own. Only that one of them has died, or that a structure is destroyed, is told. Of the eleven network missions two have any: `oasis1m`, whose dropships bring some, and `rag3m`, which has vehicles.

So two machines never have quite the same picture. In a recording with three players of whom one runs about, the others have him up to a few hundred units from where he is, and right again within a quarter of a second after he has stopped.

## How they meet

**A lobby** can start the game. The program asks for a lobby's connection as soon as it runs (`0x48C163` calls `0x4DA52C`: `IDirectPlayLobby2A`, `GetConnectionSettings`, `SetConnectionSettings`, `Connect`). If it gets one, the movies and the main menu are left out, and the first thing that one sees is the waiting room (`0x4C4F04`, `0x465E48`), as the host or as a guest. The trial has the same function (`trial:0x4D98CC`, called at `trial:0x48BB5C`).

**Without a lobby** one hosts or joins from the game's own screens (**Group Maneuvers**).

**Everybody has a slot** of eight in the session's object (`[0x71EAFC]`). In it are his DirectPlay number, his team (+8: 1 blue, 2 red), his own number (+0xC, 0 to 7), whether he has a disc (+0x10), his name (+0x98) and what he has put on (+0x118):

| Bits of +0x118 | |
| --- | --- |
| 0–3 | his suit, less one |
| 4 | a woman |
| 5–9, 10–14, 15–19, 20–24, 25–29 | his five weapons |
| 30–31 | his team |

**The host's choice** is in another object (`[0x71EAA8]`): the kind of game at +0x54, and at +0x68 the [word of rules](multiplayer.md#local-match-settings). A mission's file has a default for both.

| Kind | Game | Announcer | How it is won |
| ---: | --- | --- | --- |
| 0 | Free For All | `0x39`, `0x3B` | whoever does the others most harm |
| 1 | Assassin | `0x3C`, `0x3F` | everybody has a victim, and is somebody's |
| 2 | Smear the Cyborg | `0x41` | whoever carries the ball is hunted by all |
| 3 | Team War | `0x45` | the same as 0 for two teams |
| 4 | Capture the Flag | `0x48`, `0x49` | the other team's flag has to come to one's own base, while one's own is there |
| 5 | Combat Ball, or Battlesuit Rugby | `0x54`, `0x57` | cannot be played: see [What is not used](#what-is-not-used) |

**The waiting room** (`0x465E48`, `shelldb/netchat.txt`) has a page each for who is there, the armory, the teams, the mission, its rules, and what one may have on. Everybody presses Ready, the host too, and then Launch works (`0x460B7C`), however few they are. The host can remove any other. He allows 2 to 8 players, up to 120 minutes and up to 9,999 points in tens, and has four switches: whether the dead come back, whether pickups do, the radar, and the names. Picking a mission sets all of that from its file (`0x45C3F7` to `0x45C735`).

What one may have on is another word of bits (`0x71F24C`), and four levels of technology are ready-made choices of it (`0x45B6D4` to `0x45BB90`). Whoever has something else on gets the next thing that is allowed (`0x4601E0`, `0x460540`).

| Bits | |
| --- | --- |
| 0–3 | the suits |
| 4 | the key for the wings works (`0x456FF8`) |
| 5–8 | which level has been chosen |
| 9–16 | shoulders: rocket pod, frag grenade, guided missile, napalm grenade, ECM grenade, swarm missile, cluster grenade, anti-rocket missiles |
| 17–20 | rifle: auto-rifle, flame thrower, flechette cannon, plasma cannon |
| 21–23 | mines: timed, proximity, remote |

**The start.** At Launch the host tells everybody (event `0x2D`), and each loads the mission by himself. Whoever is through waits (`0x4DB4B4`): the guests say that they are there (event 0), and when all are the host says so and begins (event 1). The others begin when they hear it, so the host is ahead by as long as that takes. While they wait the game draws pictures, with the camera at (0, 0, 0), and they take random numbers.

## What goes over the wire

DirectPlay carries it. Every message goes from one machine to all others straight away, without the host in between. The first byte says what it is, the second one the sort of an event; the high half of the message's number and `timeGetTime` follow, then the low half.

There are two kinds. Both are sent without a guarantee (`0x4DC1B0`), but some of the events ask for an answer (`0x4DBFEC`; the answer is event `0xFE`) and go out again without one.

### A player's state (`0x22`)

`0x466D50` puts it together before anything else happens in an update, and `0x466E94` sends it when the last one was more than 250 ms ago (200 ms on IPX). `0x467504` reads it. The offsets are those of the record at `0x71F398`, one of `0x24C` bytes for each slot; on the wire 12 bytes come before it.

| Offset | |
| --- | --- |
| +0, +1 | hit points and armour |
| +2 | which motion he is in |
| +4 | his slot |
| +6 | how he is turned, of 4,096 |
| +8, +0xA, +0xC | how fast he goes: z, x, y. With his wings out the last two are his nose and his roll instead |
| +0xE, +0x10, +0x12 | how fast he turns: to the side, his nose, his roll |
| +0x14 | where he is, three dwords |
| +0x20 | where he aims, three dwords |
| +0x2C, +0x30 | how far that is from where he looks |
| +0x34 | six bytes: how many shots he has fired from each place for a weapon |
| +0x3A | six bytes: which weapon that was |
| +0x40, +0x42 | whom his missile is for: 1 for somebody, and his number among the actors |
| +0x44 | 30 flags, one bit each |
| +0x48 | what else has happened, see below |

The flags are bytes of his body (`0x4668E8`, `0x466AE0`): a woman, wings, lantern, in water, a new motion, he has touched something, crashed, jets, in the air, landed, motion stopped, wings turned over, upside down, roll held, stalled, walks, runs, goes back, left, right, turns left, right, turns round, rolls left, right, is dying, is dead, nose up, nose down, and the last one that nobody can see him.

**What has happened since the last state** goes along at the end (`0x466F28` to `0x4672F4`; read by the table at `0x4674B0`). Each piece begins with `0x2A` and its sort, and `0x7F` ends the list. There is room for `0x204` bytes.

| Sort | Bytes | |
| ---: | ---: | --- |
| 4 | 6 | somebody's shot has hurt him: who, and how much |
| `0xE` | 2 | a structure is destroyed |
| `0xF` | 4 | one of a squad is dead: its type, his number among the actors |
| `0x10`, `0x11` | 2 | a pickup is taken, or there again |

**Shots** are only counted. Each machine compares the count with what it has let fly so far (`0x4673E0`), and in every update one shot of each weapon leaves until the two are the same. Someone who is 32 or more behind is not made up for.

### An event (`0x11`)

An event has four dwords, and text or a table after them. `0x457DF0` reads it.

| Sort | From | Dwords | |
| ---: | --- | --- | --- |
| 5 | anybody | 1 for all, 2 for the team | what he has typed |
| 9 | whoever has died | who has killed him, points | see [Points](#points) |
| `0xA` | anybody | who, how many points, what for, his team | |
| `0xB` | a guest | whose | asks the host for a victim |
| `0xC` | the host | who, whom | whom an assassin is after |
| `0xD` | a guest | who, which flag | he has touched it |
| `0xE` | the host | who or -1, which flag | who has it now |
| `0xF` | anybody | which flag, who or `0x37` | it is home again, brought by him or by itself |
| `0x10` | whoever had it | which flag, and 2 more if he was in the air; the place | it falls |
| `0x12`, `0x13` | whoever has done it | who, his team | a blue player has brought the red flag to his base, or a red one the blue flag |
| `0x15` | a guest | who | he has touched the ball |
| `0x16` | the host | who has it, who has just got it | |
| `0x17` | anybody | who had it | the ball is home again |
| `0x18` | whoever had it | who, the place | it falls |
| `0x1D` | anybody | which one, 1 for a woman | a taunt |
| `0x22` | everybody, every 5 s | a number, 1 from the host, his clock in microseconds | then `0x48` bytes: the slot, his other points, what he has taken from each and how often each has killed him |
| `0x23` | whoever has got that | who, the number | from this comes how long a message takes |

The others are for the rooms before the game: `0x1E` and `0x1F` give out the slots, `0x29` and `0x2A` name the mission, `0x2B` to `0x2E` say who is ready and that it begins, 2 to 4 are for talking, and `0x1C` breaks off the mission.

## An update

The loop is in `mission_run` (`0x47916C`), the update in `mission_sim_tick` (`0x433F70`). What a network game adds is in *italics*:

1. *every 5 seconds the points (`0x4573A8`), from time to time [who leads](#what-one-hears-of-it), and the host looks after what lies about (`0x457090`, `0x4571A4`)*
2. pickups, shots and fires, doors, and the key for the wings
3. *his own state is put together (`0x466D50`), then all messages are read, in the order in which they came (`0x4DC56C`)*
4. *the others' shots leave (`0x4673E0`), and his state goes out if it is time (`0x466E94`)*
5. *flags and the ball fall (`0x42323C`), and somebody may have won (`0x434787` to `0x4353E7`)*
6. all players, slot 0 to slot 7 (`0x47117C`), the script, the squads, the towers

Whoever asks for "the player" gets the one in slot 0 in some places (`0x472714`): the squads look at him on every machine, whoever sits there.

**The names** of the others are over their heads if the rules allow it (`0x441E7B`): of those who are noticed as [on the radar](reverse-engineering.md#the-players-update), up to 1,000 units of 32 away and 80 degrees to the side, with nothing of the level between (`0x47247C`, `0x441340`). They are green for one's own side and red for others, and in the games with teams blue and red (`0x43F438`). The same rule lets one see at the feet of one's target who that is (`0x46FBBE`, `0x4373B0`). If somebody whom one could see like that has lost hit points when he is next heard of, his [health bar](renderer.md) shows for a moment (`0x4675E0`).

## The rules

### Where they begin

A network mission has 30 marks, units of the player's kind: ten each of the blue side, the red one and neither (`0x483EF6`). Without teams somebody begins at the mark of neither side that has his number, with teams at one of his team's (`0x472A78`). He has 50 hit points and by his suit 22, 28, 40, 35 or 22 armour, and after he has been dead 20, 25, 40, 35 or 20 (`0x47317A`, `0x47384C`).

**Sides** (+0x18 of a player). In a free for all one is on side 0 oneself and everybody else on side 1. An assassin has only his victim on the other side (`0x4745BB`). Whoever has the ball has everybody against him, and for the others he is the only enemy (`0x474460`). In the games with teams it is the team. The mission's squads are against all, but in the games with teams they have the side that the file gives them (`0x48419F`).

### Points

What somebody has got is worked out from three tables on every machine (`0x436BEC`): who has killed whom (`0x656B4C`), what whose shots have taken from whom (`0x656C4C`), and the rest (`0x656D6C`). The first two count against him for himself, and in the games with teams for his own team.

| Game | For a kill | For harm | Besides |
| --- | ---: | ---: | --- |
| Free For All, Team War | 25 | 1 for each point | 50 for the last one alive |
| Assassin | 1 | | 10 for the victim, 20 for the last one alive |
| Smear the Cyborg | 10 | 1 for each point | 100 for whoever kills the one with the ball |
| Capture the Flag | 10 | | 10 for taking the other flag, 10 for bringing one's own home, 15 for the capture |

A hit by one of a squad counts for nobody (`0x472728`). Whoever dies by himself, by a fall or outside of the world, has killed himself. A structure that goes up names the first of the actors for its blast, and without squads that is slot 0. So he gets the points for what it takes from somebody, whoever has shot it. But if somebody dies of it that is nobody's work (`0x4727A2`, `0x4727F1`).

### Assassin

At the start the host makes up a ring through all players: each is after the next one (`0x455A54`). If the dead come back, everybody just gets somebody at random after each kill (`0x455994`). If they do not, he takes over the victim of his victim (`0x455B64`), and when there is none a guest asks the host, who makes a new ring.

### The flags

Each lies in its base, a volume of the level (`0xC21` blue, `0xC22` red). Whoever touches one asks for it, and the host says who has got it (`0x455D80`, `0x455CB0`); he carries it on his back. Everything after that is up to him: in his own base he puts down his own flag for 10 points, and has captured the other one if his own is there (`0x456364`). Whoever dies lets go of it where he is (`0x45680C`), and whoever leaves the world has it sent home (`0x4569E4`). His own flag, when it lies about, he can pick up for nothing and carry home. The host sends one home that has lain for a minute (`0x457090`).

### The ball

The same without bases (`0x456C84`, `0x456DE8`, `0x4571A4`). While one plays for it, only whoever has it can use more than his first weapon (`0x47012C`), and it is a [waypoint](renderer.md) on everybody's radar (`0x47A30A`).

### Who dies, comes back

If the rules have it, a dead player waits: at least two seconds, and then until he presses a key (`0x471200`). He comes back at one of ten marks of his kind, by a draw, and further on by one for as long as somebody else is within 960 units (`0x46E5C8`). The new body begins the random numbers anew, with the time (`0x42EB0B`). In the update in which he comes back two things are still those of the dead one: what he touches meets him turned as he lay (his figure's +0xB4), and wings that were out still count on the scanners (`0x47120F`). If the rules do not have it, the mission is over for him ten ticks after his death, not 500 as in a mission for one.

### Who leaves

DirectPlay tells everybody who is still there (its message 5, `0x457B6C`). Each machine takes him off the screen, and his shadow with him (`0x482564`), says so in a line of text (0x758), and lets fall what he has carried, where that machine has him: a flag with event `0x10`, the ball with `0x18`. Only his place is free then (`0x4F583C`). His number and what he had on stay in the list, so an assassin can still get him as his victim (`0x455994`), and shots still end where he was (`0x477B17`).

If it was the host, DirectPlay makes somebody else the host (`0x457C56`, `0x4DB2F4`). From then on that machine decides about the flags, the ball and the pickups.

### Pickups

They come back if the rules have it (`0x46E01C`, by the byte at `0x7210D2`): every 20 seconds the host draws one of all that the mission has. If that one is there, he draws again after ten. In a mission for one they never do (`0x4357EC`).

### When it is over

- **Time** (`0x4347AC`). The limit is a second more than the minutes chosen (`0x486EFC`), and it is up when less than one is left (`0x486F34`), so all in all it is right.
- **Points** (`0x434BD9`), of one player or in the games with teams of a team.
- **The last one**, if the dead do not come back (`0x455454`, `0x4554BC`). That does not count with a flag or a ball, but in Capture the Flag the last team wins.
- **The mission's script**, but only in Team War (`0x4857F8`, `0x485973`): blue has won a mission that is complete, and red one that has failed. The winners get 50 points each. Two missions can end like that, `oasis1m` when one side has lost its three dropships and `rag3m` when it has lost its two tanks and its dropship. In the other games nothing comes of it.

Then 432 ticks go by, seven seconds, in which everything goes on (`0x47AC6C`), and the points are on the screen. After a script it takes 720.

A mission has a list of up to four ends that are to come (`0x954A00`), each with a time and a result, and before every update the loop looks which of them have come (`0x479D78`). If several have, the last one in the list counts. After a script's end neither a death nor the edge of the map ends anything any more (`0x4843C4`). That is the same in a mission for one.

## What one hears of it

An announcer has 38 lines (`voices/network/`, the slots `0x32` to `0x57`). He names the game when it begins (`0x4794AB`), and says what happens to the flags and the ball, that the time or the points are up, and who is left. Every two minutes one is told how one stands, or whom to go after, and with teams every minute which of them leads (`0x47A02C` to `0x47A5B2`). The lines of text that go with all this are in `owres.dll`, 0x712 to 0x75A.

**Taunts.** Alt and a digit is a taunt (`0x46D183`, `0x457488`), which all others hear, wherever they are. `voices/taunts/taunts.txt` says which of 47 clips a digit stands for, a man's and a woman's (`0x457750`).

**The table of points** (`0x43B944`, the key N) has a row for everybody: goals, kills, damage, score and latency, with the teams' sums above them. What it calls goals is all that somebody has got besides kills and harm. The latency is LOW up to 400 ms, MEDIUM up to 700 and then HIGH (`0x457478`). Whoever has left is grey, and an assassin sees the one whom he is after in red. In Capture the Flag a team's damage is always 0. The program works it out and then does not add it up (`0x437167`).

## What is not used

- **The sixth game.** Its rules are in the program, but its button is commented out in the file of the waiting room (`shelldb/netchat.txt`), and it needs goals (the volumes `0xC1E` and `0xC20`), which none of the eleven levels has.
- **Pieces of a state** that are read and never written: a kill (3), goals (5, 6 and 7 belong to the sixth game), shots by the piece (`0xB`, `0xC`), and a structure that falls (`0xD`).
- **One of the rules:** bit 29, which the Mission Builder calls *Open Game*, has a switch in the waiting room (`0x45C51A`), and no mission asks for it.

## What goes wrong in it

- **The key that turns aiming with the mouse on and off** does so in every update for as long as it is down. What remembers that it was down is there once for all players (`0x527B40`), and the tick of the next one clears it.
- **The nose of somebody else's glider** can jerk when he scrapes over the ground. `0x43134A` looks at what is in front of him even if there is nothing, and finds what a shot, another body or the player's own look for a target has left in that place of the stack. The next word of him puts it right.

Our engine does both. Without them the check below would fail.

## In OpenOutwars

`src/standalone/ow_peers.c` has the messages and the players, and `ow_peers_rules.c` what a game is about. An engine is one machine of such a game. What comes from the others goes in with `ow_peers_receive`, what it has to say comes out of `ow_peers_take`, and how it gets from one to the other is somebody else's business. The messages are the original's, without the head with the number and the time.

Whatever comes in may be wrong, by accident or on purpose. A message of the wrong size, a slot that nobody has and a place that no level reaches are left out, sums run over as in the original instead of being undefined, and no more than 2,048 messages wait for an update.

`ow_net_session.c` has the waiting room and what goes between the machines. Everybody is connected with the host only, and the host passes on what the others say to one another. `ow_game_net.c` finds and loads the mission, and `ow_room_menu.c` has the pages for it ([how to play](multiplayer.md#playing-it-in-openoutwars)). Until 29 December 2026 the port had rules of its own for all this. They are gone.

What is still missing is a transport that stock copies of the game understand.

## The check

`tools/emulate_network.py` runs the program several times, each in an emulator of its own, and is DirectPlay for all of them. It answers the question for a lobby's connection, so that they meet in the waiting room, launches the mission, and then only passes on what they send. Two of its players look for the others, or for a flag and the ball, by reading the program's memory.

```bash
python3 tools/emulate_network.py /path/to/outwars-gog /tmp/net rag2m --players 4 --mode flags \
    --keys goal,goal,hunt,goal --mouse --updates 500 --seed 22
python3 tools/emulate_game.py compare /path/to/outwars-gog /path/to/openoutwars /tmp/net/rag2m_*.owtr
```

`compare` gives the engine the messages that each machine has got and compares what it does with them, and what it sends. `tests/phase4/test_network_games.c` goes further. From the small recordings in `traces/emulated/network.txt` it plays whole games again, with as many engines as there were machines, and these get only what the other engines send. The random numbers are not corrected on the way. So one difference anywhere would spread to all. There are 32 games of two to eight players, on all eleven missions and of each kind that can be played, with 40,374 updates in all. In 10 of them somebody leaves, and in 3 of these it is the host. [What the file has in it](traces.md#network-games).

`tests/phase4/test_peers.c` needs no game files: small games on a flat field, and then players who are told whatever comes along.

**What this does not show.** Nobody has let two real machines play yet, over a real network with real delays. The emulated ones wait for each other, so what the original does when messages are late, lost or out of order is known only from its code.
