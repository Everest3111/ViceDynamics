# Third-party material

| What | Where | Licence |
| --- | --- | --- |
| Kerosene addon API header, by NaVAWU, Kyuhl and the Kerosene contributors ([ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene)), two comments reworded | `src/kerosene_addon.h` | MIT, `licenses/Kerosene-LICENSE.txt` |
| ViceHook SDK by Ethan Aldrich ([0x000NULL/vicehook](https://github.com/0x000NULL/vicehook)), needed to build, not included here | your own copy | MIT, `licenses/ViceHook-LICENSE.txt` |

ViceHook's `natives.h` is adapted from the NativeDB of ScriptHook VI, licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

The importer is a download of its own and carries its own notices: `resources\app\THIRD-PARTY-NOTICES.md` in its folder. It is built on
[VicePeds](https://github.com/FrosttysBots/VicePeds) by FrosttysBots (MIT). The two dummies are made for this project from plain shapes.

ViceDynamics contains no game files, no game code and no characters from the game. `src/main.cpp` holds short byte patterns that it
compares with the running game, to make sure it is the right version before it changes anything.

Not affiliated with Rockstar Games, Take-Two Interactive, or any of the projects above.
