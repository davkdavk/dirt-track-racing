# Dirt Track Racing

An open source engine for *Dirt Track Racing*, *Dirt Track Racing 2* and *Leadfoot* by Ratbag, for Windows, Linux, Wii and Xbox 360.
The handling and the computer drivers are worked out from each game's own program. In progress: single races, time trials and races over a network work, a career is not there yet.

`pc/` has what Windows and Linux need: `make -C pc` builds it for the machine it runs on, with SDL2. `x360/` is the Xbox 360's part, and the
Makefile here builds for the Wii.

`server/` has the dedicated server for the races over a network. See its README.txt.

**No game files are in here.** You need your own copy of the games.

It is built on [Powerslide Remake](https://github.com/dm999/powerslideremake) by Dmitry Polubotko (dm999), MIT licence,
and on its Wii and Xbox 360 port, [powerslide-wii](https://github.com/davkdavk/powerslide-wii). *Dirt Track Racing*
uses the same engine as *Powerslide*, so its files are nearly the same.

*Dirt Track Racing* belongs to its owners. This project is not connected with or endorsed by them.
