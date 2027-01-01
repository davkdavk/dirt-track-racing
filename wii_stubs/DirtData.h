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

    // What is fitted to a car: the steps of its upgrades, as the shops of the games have them, and how worn it is.
    struct Parts
    {
        int engine, performance, exhaust, carburetor, gearbox, brakes, suspension, tyres, weight;
        int compound;// of the tyres, from 0, soft, to 4, hard
        int pressure;// in them, from 4 to 20
        float engineCondition, gearboxCondition, body[8];// the body goes round from the right, over the front
        Parts() : engine(0), performance(0), exhaust(0), carburetor(0), gearbox(0), brakes(0), suspension(0), tyres(0), weight(0),
            compound(2), pressure(12), engineCondition(1.0f), gearboxCondition(1.0f) { setBody(1.0f); }
        void setBody(float condition) { for(int i = 0; i < 8; ++i) body[i] = condition; }
        float chassis() const { float all = 0.0f; for(int i = 0; i < 8; ++i) all += body[i]; return all * 0.125f; }
    };
    // What it comes with. shop 0 is the one for a quick race.
    Parts shopParts(const std::string& skin, int shop);
    // What that does to the car, as parts of what is in its own file.
    struct Effect { float power, width, brakes, grip; };
    Effect effectOf(const std::string& car, const Parts& parts);
    // The player's own, instead of the shop's. NULL for the shop's.
    void setPlayerParts(const Parts* parts);
    const Parts* playerParts();
    // How wet the track is, from 0 to 1. Set it before the cars are made: how well their tyres hold goes by it.
    // Over the net all the cars have to drive alike.
    void setOnline(bool online);
    bool online();
    void setWetness(float wetness);
    float wetness();

    // Dirt Track Racing 2: how well the track holds, by how far round it and how far out a car is. 1 in the other games.
    void useTrack(const std::string& folder);
    float laneGrip(float x, float z);// left hand
    // The middle of a track from its start, left hand: x, height, z and how wide. False if the game does not say.
    struct MiddlePoint { float v[4]; };
    bool middleOf(const std::string& folder, std::vector<MiddlePoint>& out);
    // The files whose paths start with this.
    void filesIn(const std::string& start, std::vector<std::string>& paths);
    float turnBack();// how much harder a car can be turned back out of a slide

    // True if the path is one that is made here; the bytes stay until the next one is asked for.
    bool make(const std::string& path, const Bytes*& bytes);
}

#endif
