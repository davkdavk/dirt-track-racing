// Goes through every track, car and paint job of a game that was unpacked to a folder: dirt_data_test <folder>
#include "../wii_stubs/DirtData.h"
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#include <algorithm>
struct Folder : DirtData::Source
{
    std::string root;
    bool find(const std::string& p, size_t& size) { struct stat s; if(stat((root + p).c_str(), &s) || !S_ISREG(s.st_mode)) return false; size = s.st_size; return true; }
    bool read(const std::string& p, void* to, size_t size) { FILE* f = fopen((root + p).c_str(), "rb"); if(!f) return false; const bool ok = fread(to, 1, size, f) == size; fclose(f); return ok; }
    void list(const std::string& at, std::vector<std::string>& out)
    {
        DIR* d = opendir((root + at).c_str());
        if(!d) return;
        std::vector<std::string> names;
        while(dirent* e = readdir(d)) if(e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d);
        std::sort(names.begin(), names.end());
        size_t size;
        for(size_t i = 0; i < names.size(); ++i)
            if(find(at + names[i], size)) out.push_back(at + names[i]); else list(at + names[i] + "/", out);
    }
};
int main(int argc, char** argv)
{
    Folder f; f.root = std::string(argv[1]) + "/";
    if(!DirtData::open(f)) { printf("not the game\n"); return 1; }
    const DirtData::Bytes* b; int bad = 0;
    #define NEED(path, least) do { const std::string p = path; if(!DirtData::make(p, b) || b->size() < (least)) { printf("FAIL %s\n", p.c_str()); ++bad; } } while(0)
    NEED("powerslide.str", 1000u);
    if(argc > 2) { for(size_t i = 0; i < b->size(); ++i) putchar((*b)[i] ^ 0xED); }
    const std::vector<DirtData::Track>& t = DirtData::tracks();
    for(size_t i = 0; i < t.size(); ++i)
    {
        const std::string d = "data/tracks/" + t[i].folder + "/";
        NEED(d + "exclude.txt", 1u); NEED(d + "graphst/terrain.txt", 100u); NEED(d + "graphst/laptrack.lpf", 100u); NEED(d + "ai/chareasy/rec0", 100u);
        if(argc > 2) printf("%s | %s | %s | %.2f\n", t[i].folder.c_str(), t[i].title.c_str(), t[i].model.c_str(), t[i].lapSeconds);
    }
    for(size_t i = 0; i < DirtData::cars().size(); ++i) { NEED("data/cars/" + DirtData::cars()[i].folder + "/data/default/params.str", 100u); if(argc > 2) printf("%s | %s | %s\n", DirtData::cars()[i].folder.c_str(), DirtData::cars()[i].title.c_str(), DirtData::cars()[i].kind.c_str()); }
    NEED("data/cars/global/data/default/params.str", 100u); NEED("data/cars/global/data/default/graphs.str", 100u);
    for(size_t i = 0; i < DirtData::skins().size(); ++i) NEED("data/cars/" + DirtData::skins()[i].car + "/textures/default/" + DirtData::skins()[i].folder + "/texture_m_1.tex", 32u + 128 * 128 * 2);
    printf("%u tracks, %u cars, %u paint jobs, %d bad\n", (unsigned)t.size(), (unsigned)DirtData::cars().size(), (unsigned)DirtData::skins().size(), bad);
    return bad != 0;
}
