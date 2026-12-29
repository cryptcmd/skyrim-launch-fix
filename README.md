<p align="center"><img src="assets/icon.png" alt="" width="160"></p>

# Skyrim Launch Fix

Does Skyrim close about a second after you start it on your jailbroken PS5? Run this once, then
start the game again.

It fixes this crash, which happens when Skyrim runs from a folder:

```
Error in game PPSA03746:
signal: 11
thread name: JobListManager
reason: page fault (user read data, page not present)
fault address: 0x0000000000000034
```

The fault address can also be `0x228`.

## How to use it

1. Close Skyrim.
2. Run **Skyrim Launch Fix** from RecompStore, or send `skyrim-launch-fix.elf` to your payload
   loader (port 9021).
3. A notification tells you how many names were changed. Start Skyrim.

You need your own copy of Skyrim for PS5, as a game folder. No game files are included here.

## What it changes

- **File names only.** It changes small letters to capitals where the game expects them, such as
  `skyrim - shaders.bsa` to `Skyrim - Shaders.bsa`. File contents stay the same.
- **One extra copy of the intro video** (14 MB), because the game looks for that file in a second
  place.

Running it again is safe: if the names are already right, it changes nothing. Every change is written
to `/data/skyrim-launch-fix.log`.

## Which copies it finds

The folder can have any name, including `PPSA03746` and `PPSA03746-app`: the tool recognizes Skyrim by
the files inside. It looks in `homebrew` and `etaHEN/games` on the internal drive, extended storage and
USB drives, and anywhere else ShadowMountPlus has registered the game.

All languages are covered. The PS4 version and other games are left alone.

## If it doesn't help

| Notification | What to do |
|---|---|
| Skyrim wasn't found | Put the game's folder in `/data/homebrew` and run it again. |
| This Skyrim copy is read-only | The game is in a disk image. Use a folder instead. |
| Names couldn't be changed | Look in `/data/skyrim-launch-fix.log` for the reason. |
| Names are already right | The crash has another cause. |

For anything else, open an issue and attach the log.

Tested on a base PS5 with firmware 14.42, with Skyrim PPSA03746 version 1.001.012 on the internal drive.

## Why it happens

A packaged PS5 game ignores the difference between capital and small letters in file names. The PS5's
own drive doesn't. From a folder, Skyrim asks for `Skyrim - Shaders.bsa`, finds only
`skyrim - shaders.bsa`, and carries on without its shaders, its settings and most of its data until it
crashes.

## Building

You need [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk). For firmware 14.23 and newer, use a
version from December 23, 2026 or later.

```
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make
```

## License

[GPL-3.0-or-later](LICENSE). Built with John Törnblom's ps5-payload-sdk.

Not affiliated with or endorsed by Bethesda, Sony or ZeniMax. All trademarks belong to their owners.
