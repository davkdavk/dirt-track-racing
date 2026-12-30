// The games' data files, as they are on the CD or the hard disk of a PC:
//   sd:/dirttrack/dtr1/data.pf, min.pf, store.pf and patch.pf    Dirt Track Racing
//   sd:/dirttrack/dtr2/data.pf, min.pf, store.pf                 Dirt Track Racing 2
// One game is open at a time. DirtData makes the files that the engine wants and the games do not have.
#ifndef WIIFILES_H
#define WIIFILES_H

#include <stddef.h>
#include <string>

namespace WiiFiles
{
    // path is inside the game's data, such as "data/tracks/dam/dam.de2". Upper and lower case are the same.
    bool find(const std::string& path, size_t& size);
    // size as given by find().
    bool read(const std::string& path, void* to, size_t size);
    // 0 is Dirt Track Racing, 1 is Dirt Track Racing 2.
    bool has(int game);
    int game();
    bool choose(int game);
    // The first file that is missing for the game to start, or empty if all are there.
    std::string missing();
}

#endif
