# Working on OpenOutwars

These rules apply to human contributors and AI agents alike.

Where the work stands and what to pick up next: [docs/handoff.md](docs/handoff.md).

## Never commit game files

No executables or DLLs from the game, no data files, music, movies, voices, help files, extracted assets or screenshots of game art. Code, documentation, hashes, addresses and short identifying strings are fine. `.gitignore` blocks the common extensions, but check what you stage anyway.

## Addresses

- Plain addresses are virtual addresses in the GOG 1.0 `outwars.exe` (SHA-256 `484c7dc1…f6a4c3`, image base `0x400000`).
- Prefix trial addresses with `trial:` (`owtrial.exe`, SHA-256 `d41c6d18…b497c`).
- Prefix Mission Builder addresses with `builder:` (`Builder.exe`, SHA-256 `d057557c…86dc0e`, image base `0x400000`).
- Give file offsets only when they are needed, and label them as file offsets.

## Symbols

`symbols/outwars_gog_1.00.csv` is the shared record of names and findings; the format is in [docs/reverse-engineering.md](docs/reverse-engineering.md). Mark each row's confidence honestly (`confirmed`, `likely`, `guess`), and update the CSV in the same commit as the docs that explain it.

## Evidence

Every claim in `docs/` should point at something checkable: an address, a string, a hash, a file, or a source link. Mark guesses as guesses. When something turns out wrong, correct the doc rather than adding a contradicting note.

## Code

- The game uses Watcom's `__watcall` convention: first four integer arguments in `EAX`, `EDX`, `EBX`, `ECX`, the rest on the stack. Hooks need assembly thunks.
- Python tools target Python 3 and prefer the standard library; name any extra dependency at the top of the script.
- Tools that read game files must be read-only.

## Credits

Add yourself to the Credits section of `README.md` when you contribute. AI collaborators also go in `NOTICE`, whose credits the license addendum protects (`LICENSE-ADDENDUM.md`).
