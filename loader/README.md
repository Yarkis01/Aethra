# Forwarder loader

Program run by the forwarders Aethra installs on the HOME menu. It loads the NRO named in its romfs, so that a forwarder opens its homebrew directly.

## Origin

Copy of [nx-hbloader](https://github.com/switchbrew/nx-hbloader) 2.4.5, commit `82b95122c5ae8dc059bf23893ba7623c72c86773`, under the ISC license (see [LICENSE.md](LICENSE.md)).

## Changes

Every change in `source/main.c` is marked with an `Aethra:` comment:

- At startup, the loader reads `romfs:/nextNroPath` and `romfs:/nextArgv`. That NRO becomes the default one, instead of `sdmc:/hbmenu.nro`, so homebrews launched from it come back to it.
- When the default NRO quits without asking for another one, the loader exits instead of loading it again, which brings the user back to the HOME menu. As an application, it exits through the applet service (libnx exit), as ending the process directly makes the system report an error.
- The newlib heap grows from 16 KiB to 64 KiB, for the romfs.
- Before loading the NRO, the loader says to the system that the application runs and waits 1.5 s: the startup logo fades out on a black screen instead of over the first frames of the homebrew.
- `hbl.json` declares an application (`application_type` 1) instead of an applet (2). Upstream runs in place of an applet or of a game whose type Atmosphère keeps, while a forwarder is an application of its own: declared as an applet, the homebrew it opens cannot reach the applet service (error 2345-0031).

To take an upstream fix, compare `source/main.c` with the same file at the commit above, then apply the upstream changes by hand.
