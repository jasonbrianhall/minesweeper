Minesweeper (SDL version) for MS-DOS, FreeDOS and vmdos
=======================================================

The SDL3 version of Minesweeper (../minesweeper.cpp) as a 32-bit
protected-mode (DPMI) DOS program, built with DJGPP on SDL3's DOS port,
which provides the VESA screen, the keyboard and the mouse. The same source
builds for Linux and Windows (see ../Makefile). It plays like the GTK version:
Easy, Medium, Hard and Custom boards, a first click that never hits a mine,
game numbers and the high scores.


Running it
----------

    C:\MINES> MINES.EXE

The DPMI host (CWSDPMI) is built into the EXE; under Windows 9x or with
HDPMI32 loaded, that one is used instead.

Requirements:

  * A 486 or better (a Pentium is comfortable). In DOSBox, `cycles=max`.
    Under vmdos the CPU runs natively.
  * 8 MB of RAM or more.
  * A VESA BIOS (or UniVBE) with a hicolor (15/16/24/32-bit) mode of 640x480
    or more. vmdos provides VESA 3.0.
  * A mouse driver (CTMOUSE; vmdos has one built in). It can also be played
    with the keyboard alone.


Display
-------

800x600 is used when the card has it (16-bit preferred), else 1024x768, else
the smallest mode of at least 640x480. Options > Display Mode lists the
others; or set MINES_VIDEO before starting:

    SET MINES_VIDEO=640x480x16
    SET MINES_VIDEO=1024x768x32

The squares are sized to fit the screen. Settings go in MINES.INI and the
high scores (the top 10 times of Easy, Medium and Hard) in SCORES.TXT, both
next to the EXE.


Playing
-------

Left-click a square to open it, right-click to flag it. Click a number (or
middle-click it) when all its mines are flagged to open the squares around
it. Click the face to start again.

    Arrow keys        move the square cursor
    Space / Enter     open the square (around a number: open its neighbours)
    F, Insert, 0      flag
    N or F5           new game
    F1 / F2 / F3      Easy / Medium / Hard          F4   custom board
    Ctrl+R            the same mines again          Ctrl+S   game number
    Ctrl+H            high scores
    F10 / Alt         menus                         Ctrl+Q   quit


Building
--------

Like WarpNES, this builds in Docker: with Docker installed (and no DJGPP
on the PATH) `make` pulls the djfdyuruiry/djgpp image and compiles
everything in one container.

    cd sdl/msdos
    make            build/minesweeper.exe with CWSDPMI inside
    make dist       build/dist/MINES: MINES.EXE, README.TXT, LICENSE.TXT
    make run        play it in DOSBox-X (or DOSBox)
    make clean

`make DOCKER=1` uses Docker even when there is a local DJGPP;
`make DOCKER=0` uses a local DJGPP cross compiler (i586-pc-msdosdjgpp-g++;
prebuilt ones: https://github.com/andrewwutw/build-djgpp/releases).

SDL3 (with its DOS port and WarpNES's fixes to it for vmdos and real
hardware), its generated config headers and CWSDPMI aren't copied here:
they're used from WarpNES's msdos folder
(https://github.com/jasonbrianhall/warpnes). A warpnes checkout next to this
repository (../../../warpnes/msdos from here) is found by itself; otherwise
`make fetch` clones a shallow copy into sdl/msdos/warpnes, or:

    make WARPNES_MSDOS=/path/to/warpnes/msdos

The SDL front end in ../ (appbase, gfx, ui, video, font_data) is the same in
the Minesweeper and Sudoku repositories and comes from the Solitaire
collection's SDL version.


Testing without a keyboard
--------------------------

SDL_GAME_SCRIPT names a file of commands run as if typed and clicked
(wait, move, click, dclick, key, shot FILE.BMP, dump FILE, quit; see the end
of ../appbase.cpp), and SDL_GAME_TRACE a file the startup steps and those
commands are logged to. Use 8.3 file names on plain DOS.
