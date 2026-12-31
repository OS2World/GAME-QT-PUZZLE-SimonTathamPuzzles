# Puzzles for ArcaOS and OS/2 (Qt 6)

Simon Tatham's Portable Puzzle Collection, about 40 puzzle games in one program.
Every puzzle keeps its own saved game and preferences.

* Original: https://www.chiark.greenend.org.uk/~sgtatham/puzzles/ (git.tartarus.org/simon/puzzles.git).
* Licence: MIT (file LICENCE).
* The Qt 6 front end (`os2/qtfront.cpp`) was written for this port.
* **Alt+Enter** switches between full screen and window, **Ctrl+X** quits.
* F1 how to play, F2 new game, F3 restart, F5 solve, Ctrl+Z undo, Ctrl+Y redo.
* Needs the `qt6-qtbase`, `qt6-qtbase-gui` and `libcx` packages.
* Build on ArcaOS with `compile.cmd` (needs `gcc`, `gcc-c++`, `make`, `qt6-qtbase-devel`).
* Tried only in an ArcaOS virtual machine.
