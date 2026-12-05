# Forwarder loader

Program run by the forwarders Aethra installs on the HOME menu. It loads the NRO named in its romfs, so that a forwarder opens its homebrew directly.

## Origin

Copy of [nx-hbloader](https://github.com/switchbrew/nx-hbloader) 2.4.5, commit `82b95122c5ae8dc059bf23893ba7623c72c86773`, under the ISC license (see [LICENSE.md](LICENSE.md)).

## Changes

Every change in `source/main.c` is marked with an `Aethra:` comment:

- At startup, the loader reads `romfs:/nextNroPath` and `romfs:/nextArgv`. That NRO becomes the default one, instead of `sdmc:/hbmenu.nro`, so homebrews launched from it come back to it.
- When the default NRO quits without asking for another one, the loader exits instead of loading it again, which brings the user back to the HOME menu.
- The newlib heap grows from 16 KiB to 64 KiB, for the romfs.

To take an upstream fix, compare `source/main.c` with the same file at the commit above, then apply the upstream changes by hand.
