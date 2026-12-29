# Multiplayer

How the original's network games work, down to what goes over the wire, is in [network-games.md](network-games.md). This page is about playing: what is in the GOG release, what one can try today, and what OpenOutwars does and plans.

## Playing it in OpenOutwars

This is new since 29 December 2026, and nobody has played it over a real network yet. Two programs on one computer do, with and without a lobby, and so do a program and a page in Chrome.

**From the menus.** The network games are behind **Group Maneuvers**. The page has one's callsign, a password, a lobby's address, and the rooms that there are in this network and in the lobby.

- **Open a room** makes a waiting room for others to come to. The host chooses the mission, the kind of game, how many can come, the time, the points and what one may have on, as in the original's [waiting room](network-games.md#how-they-meet). When everybody is ready he launches.
- **Join by address** goes to somebody whose room is not in a list. His address is enough, for example `192.168.1.5`.
- **T** writes to the others. In the game **Y** writes to one's team, and in the waiting room a switch beside the line says who reads it.
- In the game **N** shows the points, and Alt with a digit is a [taunt](network-games.md#what-one-hears-of-it).
- After a game one is back in the room, and the next one can begin.

**Alone.** The network missions are also under **Single Mission**. That opens a room that nobody else can come to, with the same choices, and nothing goes over the network. That game waits while the menu is open. One with others goes on.

**From the command line.**

```bash
openoutwars --game-dir DIR --host --mission rag2m --mp-mode ctf --callsign Red
openoutwars --game-dir DIR --join 192.168.1.5 --callsign Vespera
openoutwars --game-dir DIR --host --lobby http://LOBBY:27920
```

`--launch N` is for programs without a window: ready at once, and the host launches when N are there.

**What others need to reach.** Without a lobby the host listens on port 27916, and on 27915 for whoever looks for rooms in the same network. If these are taken he uses another port, which the waiting room shows him. Then his room is in no list, and others have to write the port behind his address. With a [lobby](lobby.md) nobody has to reach the host by himself. There is no public one, so the address in the menu is empty until somebody writes one into it.

**In a browser** one can only join through a lobby. The host's own port does not answer pages from elsewhere (CORS). **On Android** one can only play alone so far, because that program is built without WebRTC.

**Missions of others.** Whoever does not have the room's mission gets it from the lobby or from the host, and it is checked by its SHA-256. It goes to `missions` in the folder of `config.ini`, or to `--missions-dir`. That is also where one's own fan-made missions have to be for others to get them. Never one of the game's own files goes over the wire.

What the menus remember is in `config.ini`: `callsign`, and in `[network]` the `lobby_url` and the last `address`.

All machines need the same version of our protocol, which is 4 now (`ow_net_proto.h`). Copies of the original cannot take part yet.

## Verdict: intact in the GOG release

The GOG store page lists only single-player, but nothing was removed:

- `outwars.exe` imports `DPLAYX.dll` ordinals 1, 2, 4 (`DirectPlayCreate`, `DirectPlayEnumerateA`, `DirectPlayLobbyCreateA`), plus WinSock for host-address lookup.
- `shelldb/MAIN.SPT` still defines the **Group Maneuvers** button, and the network shell screens are all present and byte-identical to the trial's (`shelldb/netaddr`, `netchat`, `nethost`, `netjoin`, `netmain`, `netscore`).
- All 11 network missions ship in `netmisn/`, listed in `outwars.mml`: `anub1m`, `anub2m`, `anub3m`, `dead1m`, `dead2m`, `mikhal1m`, `oasis1m`, `oasis6m`, `rag2m`, `rag3m`, `rag4m`.
- `owres.dll` keeps the network error strings ("Outwars could not find any network providers on your system", "Could not open a DirectPlay game session", and others).
- GOG even ships `directplay.cmd`, which turns on the Windows DirectPlay feature through DISM.

`tools/ow_inspect.py` checks all of this for any install.

## How it worked in 1998

From the game's readme and Microsoft's support articles ([Q184602](https://www.infania.net/misc/kbarchive/kb/184/Q184602/index.html), [Q184359](https://jeffpar.github.io/kbarchive/kb/184/Q184359)):

- It needs DirectPlay 5.0a or later.
- From the main menu: **Group Maneuvers** → communications mode (**IPX**, **Internet TCP/IP**, **Modem** or **Serial**) → call sign → **Host Mission** or **Join Mission**. TCP/IP joiners type the host's name or IP address.
- Microsoft recommended at most four players for internet games.
- Every player had to run the same version, and at least one player in three needed an Outwars CD in the drive; the rest could use a "Spawn" install.
- The Internet Gaming Zone was supported through DirectPlay lobbies (the readme requires Internet Explorer 4.01 for Zone play). The Zone is long gone.
- Modes named in the game's text and voice files include Free For All, Assassin, Smear the Cyborg, Team War and Capture the Flag. The readme advertises 11 worlds with 5 game varieties each.

## Local match settings

The mode reader at `0x4556F8` reads the dword at offset +0x54
of the object pointed to by `0x71EAA8`. The same object stores
the following fields in the dword at +0x68. The
[C replacements](../src/hook/mission.c) use the shifts defined
in [owhook.h](../src/hook/owhook.h) and [thunks.asm](../src/hook/thunks.asm).

| Bits | Reader | Writer | Evidence |
| --- | --- | --- | --- |
| 0–7 | `0x45576C` | `0x45580C` | The number that the mission's panorama file begins with (`0xA036D8`, at `0x45C3F7`) |
| 8–15 | `0x45577C` | `0x455838` | Minutes, used at `0x435698` with EDX set to 1 before the second read |
| 16–26 | `0x455790` | `0x455864` | Score in tens, compared with the value returned by `0x436BEC` at `0x434BD9` |
| 27 | `0x4557B0` | `0x4558A4` | [Whoever dies comes back](network-games.md#who-dies-comes-back) (`0x470920`) |
| 28 | `0x4557C4` | `0x4558D4` | Pickups come back (`0x4356B4`) |
| 29 | `0x4557D8` | `0x455904` | Open Game. Only the waiting room asks for it (`0x45C51A`) |
| 30 | `0x4557EC` | `0x455934` | The radar is there (`0x442595`) |
| 31 | `0x4557FC` | `0x455964` | Names over the others (`0x441E7B`, `0x442529`), and at whoever is one's target (`0x46FBBE`) |

The five bits are the [game options](data-files.md) of a mission's file, which the Mission Builder calls Open Game, Player Regeneration, Pickup Regeneration, Allow Radar and Allow Target IDs. The waiting room takes them from there when the host picks a mission (`0x45C465` to `0x45C5D2`). In all eleven network missions all are on but the first, which only `rag3m` has.

Writers preserve the other bits and return the settings pointer.
The score writer uses signed division by ten at `0x45587F` before
masking the low eleven bits. A negative input of -19 therefore
reads back as 20,470. Each one-bit writer takes the low bit of
the input. The four-byte routines `0x4F70C4`, `0x4F7140` and
`0x4F713C` remain available to original callers.

The slot check at `0x455730` uses a different object at
`[0x71EAFC]`. It returns zero for ids outside 0 through 7 or
missing from the list. It uses the first matching id at slot +0x0C.
A zero dword at +0x10 returns 2 and a nonzero dword returns 1.
See the [local comparisons](phase2-batch-log.md#original-comparisons-for-batch-169)
for the limits of this coverage.

## Offline session test

`pair_cases` in [test_mission.c](../src/hook/test_mission.c)
runs a host and guest through an in-memory DirectPlay provider.
It covers creation, failed and successful joins, separate player
IDs, session updates, leaving, rejoining and cleanup. The two host
paths (`0x4DAA60`, `0x4DACEC`) request capabilities after opening.
Join (`0x4DAF7C`) reads back the session description. The player
reset at `0x4F581C` clears eight claims, including the last at +0x44.
The paired test passed in the native Watcom build on 12 December.
It uses no sockets. Provider discovery, real packet delivery and
the CD/Spawn rule still need two live installations.

## Playing it today (launch-checked 9 December 2026, session test still open)

The extracted GOG game starts and reaches its shell window, and a second copy cannot run alongside it on the same Windows session — the second `outwars.exe` exits at once with code 0 while the first is up — so the two-install test needs two machines, or a VM plus the host, not two processes on one desktop. The interactive part (hosting and joining over TCP/IP) still has to be clicked through by a person; the steps below are the ones to run, and the two open questions under them are the ones to answer.

1. Enable DirectPlay: run `directplay.cmd` as administrator, or Windows Features → Legacy Components → DirectPlay.
2. In game: Group Maneuvers → Internet TCP/IP. IPX hasn't existed in Windows since Vista.
3. Over the internet, either forward DirectPlay's ports to the host (TCP 47624 and TCP/UDP 2300–2400) or have everyone join a virtual LAN (ZeroTier, Radmin VPN and the like) and connect by its addresses.
4. [GameRanger](https://www.gameranger.com/games/) lists Outwars as supported; whether it detects the GOG install is untested.

Things to confirm in a live test:

- **The CD/Spawn rule.** GOG's patched CD finder always reports a disc (see [binary-notes.md](binary-notes.md)), so every GOG install should count as a CD holder. Unverified.
- **Lobby launch.** Both builds take a lobby's connection settings (see below), so a lobby can still bring players together. Nobody has tried it with one that exists today.

### Sessions and lobbies

Both builds give their sessions the application GUID `{AC660000-8AF9-11D0-A8BC-00A0C9008A48}` (retail `0x526734`, trial `0x5274C0`):

- At start-up the game hands that GUID to its network library (`0x455260` calls `net_init`, `0x4D9CB0`), which keeps a pointer to it at `+0x2BC8` of its network object.
- Before hosting, the library copies it into the `guidApplication` field of a `DPSESSIONDESC2` and calls `Open` with `DPOPEN_CREATE` (`0x4DAA9F`).
- Before joining, it copies it again, with the session's instance GUID, and calls `Open` with `DPOPEN_JOIN | DPOPEN_RETURNSTATUS` (`0x4DAFCD`).

DirectPlay lists only sessions whose application GUID matches, so the trial and retail should see each other's games; whether they can play together is untested. An earlier survey missed the GUID because it sits right after two Direct3D interface IDs (`0x526714`, `0x526724`).

Lobbies work differently. Lobby-based launchers find a DirectPlay game through `HKLM\Software\Microsoft\DirectPlay\Applications\<name>`. The trial writes that key itself, as `Outwars Trial 1.0.0` with a different GUID, `{B413D940-C963-11D1-BA1D-00104B2C6C78}`. The retail exe has no such code, and GOG's installer writes no DirectPlay keys.

Started by a lobby, both builds join its game by themselves ([How they meet](network-games.md#how-they-meet)): the first thing that the network part does is to ask a lobby object for its connection (`0x4DA52C`, `trial:0x4D98CC`), and with an answer the waiting room is the first screen. That is how `tools/emulate_network.py` lets copies of the program meet. An earlier version of this page said that neither ever calls `GetConnectionSettings`, which was wrong: it had looked only at the other lobby object, which builds modem and TCP/IP addresses with `CreateCompoundAddress` (`0x4D9F24`, `trial:0x4D92C4`). We ship no `.reg` file for the retail exe. With one, a DirectPlay lobby should be able to start it and have its players in one game.

## Modernisation plan

The reimplementation will put networking behind a transport interface with two backends, selectable by the player:

| Backend | Purpose |
| --- | --- |
| **DirectPlay-compatible** | Speaks the original protocol, so OpenOutwars can play against stock GOG and retail copies. Default for mixed lobbies. |
| **Modern UDP** (opt-in) | No DirectPlay dependency, IPv6, no port forwarding (see below), an optional dedicated or headless host, and room for fixes the old protocol can't carry. Works only between OpenOutwars clients, in a desktop app or a browser. |

The game-side message layer stays the same in both, so modes, missions and rules don't fork. That layer is [the original's own rules and messages](network-games.md#in-openoutwars), and the menus and the lobby use it since 29 December 2026. The DirectPlay-compatible transport does not exist yet.

### No port forwarding

DirectPlay makes whoever hosts open ports on their router (see above). The modern transport must not need that.

- **Lobby and signalling.** A small open-source service, which anyone can host, lists games and passes connection details between players. It replaces DirectPlay's session list and lobby.
- **NAT traversal.** ICE: STUN finds each player's public address, then UDP hole punching gets through most home routers.
- **Relay fallback.** A TURN relay carries traffic for networks where hole punching fails, such as carrier-grade NAT and strict firewalls. Outwars sends little data, so relaying is cheap.
- **One connection per player.** Traffic goes through the host in a star, though in the original [every machine sends to all others](network-games.md#what-goes-over-the-wire). Each player then needs one traversed connection instead of one per peer, and the host passes on what the others say to one another.
- **Direct IP and LAN, with no server.** The host runs its own small signalling endpoint. Players can then join it by address, or find it on the LAN, without the lobby or the internet.
- **Also:** encryption, and reliable and unreliable messages.

Browser play is on the roadmap, and that settles part of the choice. Browsers cannot open UDP sockets; WebRTC data channels are their only way to talk peer to peer. For browser and desktop players to share games, the modern transport should be WebRTC. The DirectPlay-compatible transport cannot exist in a browser at all.

| Option | What it gives | Trade-offs |
| --- | --- | --- |
| libdatachannel (MPL-2.0) | WebRTC data channels in desktop code: ICE, STUN and TURN, DTLS encryption, reliable or unreliable channels; a C API | carries WebRTC's weight. It interoperates with browser WebRTC, so the browser build can join desktop games |
| GameNetworkingSockets (Valve, BSD-3) | game-oriented messages, encryption, peer to peer over ICE with STUN and TURN; a flat C API | C++, with protobuf and crypto dependencies; does not run in browsers |
| ENet with our own hole punching | a small C library; reliability only | NAT traversal, relaying and encryption are ours to write |

**Decided on 9 December 2026: libdatachannel**, because browser play needs WebRTC. GameNetworkingSockets stays the fallback if browser play is ever dropped. Steam's and Epic's networking SDKs are ruled out as the base, because they are proprietary and tied to accounts.

### Downloads

When a player joins a game on a fan-made mission they don't have, the game downloads it from the host or the lobby. Missions are small: the shipped ones are 2–10 KB. The lobby's game list arrives the same way. Desktop builds use an HTTP library (OpenJKDF2 uses libcurl), and the browser build uses the browser's own `fetch`. Downloads only ever cover fan-made content, never the original game's data.

### Compared with OpenJKDF2

As of December 2026, OpenJKDF2 reimplements the original game's network layer (`stdComm`) and plugs a transport in underneath it:

- Valve's GameNetworkingSockets, on desktop builds. Players join by IP address; the code sets port 27020.
- A minimal TCP backend, switched off in every build config.
- A `none` stub.

It also downloads over HTTP through libcurl. Its WebAssembly build turns none of these on, so as far as its build files show, its browser play has no multiplayer.

What we take:

- the layered design;
- a `none` backend, for offline builds and tests;
- HTTP downloads.

What we skip:

- GameNetworkingSockets, because libdatachannel covers the same ground and also reaches browsers;
- the plain TCP backend, which upstream doesn't use.

### A Zone-style lobby, later

The lobby and signalling service above is also the seed of something larger, down the road: a lobby with the look and feel of the Zone, which Outwars was part of, like jediknight.zone does for Jedi Knight. See the [roadmap](roadmap.md).
