// Plays the game's own samples through libasnd.
#ifndef WIISOUND_H
#define WIISOUND_H

#include <string>
#include <vector>

namespace WiiSound
{
    enum Effect { Three, Two, One, Go, Crash, BigCrash, MenuMove, MenuPick, EffectCount };

    // One car, as heard from the player's seat.
    struct Car
    {
        float rpm;
        float distance;
        float pan;      // -1 left, 1 right
    };

    struct Player
    {
        float rpm;
        int surface;    // sample 0..6, 7 for rolling, -1 for none
        float surfaceVolume, surfacePitch;
    };

    void init();
    void play(Effect effect, float volume = 1.0f);
    // The announcer says one of the things that the game has for this. Nothing if it has none.
    void announce(const std::string& about);
    void playSurfaceHit(int sample, float volume);

    // kind is the class of the cars, such as "late model". Every class has four recordings of its engine.
    void startRace(const std::string& kind, size_t otherCars);
    void update(const Player& player, const std::vector<Car>& others);
    void setPaused(bool paused);
    void stopRace();
    // Another game has been chosen: its sounds have the same names.
    void forget();
}

#endif
