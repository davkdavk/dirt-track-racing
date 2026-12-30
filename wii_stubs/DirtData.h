// Makes the files of Dirt Track Racing and Dirt Track Racing 2 look like Powerslide's, which the rest of the game reads.
// Most of them are the same. The others are made here from what the games have, when they are asked for.
#ifndef DIRTDATA_H
#define DIRTDATA_H

#include <stddef.h>
#include <map>
#include <string>
#include <vector>

namespace DirtData
{
    typedef std::vector<unsigned char> Bytes;

    // Where the games' own files come from.
    struct Source
    {
        virtual ~Source() {}
        virtual bool find(const std::string& path, size_t& size) = 0;
        virtual bool read(const std::string& path, void* to, size_t size) = 0;
        // Every file whose path starts with this.
        virtual void list(const std::string& start, std::vector<std::string>& paths) = 0;
    };

    // A .str file: "key = value" lines under [section] headings.
    class Settings
    {
    public:
        void parse(const std::string& text);
        std::string get(const std::string& section, const std::string& key, const std::string& otherwise = "") const;
        float number(const std::string& section, const std::string& key, float otherwise) const;
        std::vector<float> numbers(const std::string& section, const std::string& key) const;// {a,b,c}
    private:
        std::map<std::string, std::map<std::string, std::string> > mSections;
    };

    struct Track { std::string folder, title, model; float lapSeconds; };
    struct Car { std::string folder, title, kind; };
    struct Skin { std::string folder, title, car; };

    // Reads what there is. False if these are not the games' files.
    bool open(Source& source);
    const std::vector<Track>& tracks();
    const std::vector<Car>& cars();
    const std::vector<Skin>& skins();
    // For when there is nothing better.
    std::string anyTrack();
    std::string anyCar();
    std::string anySkin();
    bool settings(const std::string& path, Settings& out);

    // Dirt Track Racing 2: how well the track holds, by how far round it and how far out a car is. 1 in the other games.
    void useTrack(const std::string& folder);
    float laneGrip(float x, float z);// left hand
    float turnBack();// how much harder a car can be turned back out of a slide

    // True if the path is one that is made here; the bytes stay until the next one is asked for.
    bool make(const std::string& path, const Bytes*& bytes);
}

#endif
