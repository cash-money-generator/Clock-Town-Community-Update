# Clock Town Community Update

Mods for [Zelda 64: Recompiled](https://github.com/Zelda64Recomp/Zelda64Recomp) (Majora's Mask), version 1.2.2 or newer:

- **Clock Town Community Update** 2.35.0 changes what you can do with the townspeople.
- **Multiplayer** 0.13.1 lets you play with a friend over the network, or with up to three. It works with or without the first one.
- **Keys and Mouse** 2.3.1 is optional. It moves the camera with the mouse and gives everything a key of your own.

## Install

1. Download `Clock-Town-Community-Update.zip` from [Releases](https://github.com/cash-money-generator/Clock-Town-Community-Update/releases/latest). It has everything, also Multiplayer.
2. Close the game. If you have an older version of these mods, delete its files from the `mods` folder first, because the file names have changed. Your settings stay.
3. Unpack the zip and copy the `.nrm` files into the game's `mods` folder (in the game: Mods, then Open Mods Folder), together with the `.dll` files on Windows, the `.so` files on Linux and the Steam Deck, or the `.dylib` files on a Mac.
4. Start the game and turn the mods on in the Mods menu. The controls are in their descriptions there.

You need your own copy of the game. Nothing of it is included here. The Mac files have not been tried on a real Mac yet.

## Playing together

Hold L and press R for the menu. The host chooses Host and sends the code to the others, who paste it and choose Join. No port has to be opened. The other ways to connect are in [the Multiplayer README](multiplayer/README.txt). Everyone needs the same versions of the mods.

## What's here

- `release`: the finished mods, ready to use
- `clock-town-community-update`: the source code, and the scripts that made the models, icons and sounds (`tools`)
- `multiplayer`: the source code, with the network part in `native` and the optional server in `server`
- `keys-and-mouse`: the source code

## Build

Put `clock-town-community-update` in the [recompiled mod template](https://github.com/Zelda64Recomp/MMRecompModTemplate), with its `mm-decomp` and headers, and follow the steps there. Add `-fno-jump-tables` to the compiler flags, because the game does not recognize every jump table and then stops. The other two mods are built the same way. Their `native` folders are C libraries without dependencies, built with clang.
