OpenOutwars hook DLL for Outwars (GOG version 1.00)
====================================================

What it is
  dinput.dll loads into the original outwars.exe and replaces much of the
  game's code with OpenOutwars' C reimplementation, while the original
  program still runs the game. It contains no game files.

Install
  1. Install Outwars from GOG.
  2. Copy dinput.dll into the game folder, next to outwars.exe.
  3. Start the game as usual.
  To remove it, delete dinput.dll from the game folder.

Other versions of the game
  The DLL checks that it is inside the GOG 1.00 outwars.exe. Next to any
  other version it passes DirectInput calls through and changes nothing.

The CD check
  GOG removed the game's search for the Outwars CD. The DLL puts the
  original search back. With no disc in a drive, that changes what the
  game's multiplayer spawn rule sees. To keep GOG's behaviour, set the
  environment variable OW_CD_FINDER=gog before starting the game.

Log
  The DLL writes owhook.log next to outwars.exe: which code it replaced and
  anything it declined to touch. Attach it to bug reports.

Antivirus warnings
  Some antivirus tools and chat services flag an unsigned dinput.dll that
  sits next to a game, because this is how DLL hooks load. Check the file
  against SHA256SUMS.txt on the release page instead of trusting a copy
  passed around elsewhere:
  https://github.com/CodaLilitari/OpenOutwars/releases

More: https://github.com/CodaLilitari/OpenOutwars (docs/replacements.md)
