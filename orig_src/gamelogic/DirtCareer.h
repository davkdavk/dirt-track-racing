// The career of Dirt Track Racing and Dirt Track Racing 2: money, cars and what is fitted to them, sponsors, and seasons of
// series whose events are qualifying, heats and mains. The rules and the numbers are the games' own, out of their files and
// their programs; where they could not be found it says so.
#ifndef DIRTCAREER_H
#define DIRTCAREER_H

#include "../../wii_stubs/DirtData.h"

#include <string>
#include <vector>

namespace DirtCareer
{
    enum Class { PureStock, Production, Late };

    struct Event
    {
        std::string track;
        int day;// of the season
        int cost, practiseLaps, qualifyingMoney, heatLaps, heatMoney, mainLaps[8], mainMoney[8], appearance;
        float appeal;
    };

    struct Driver { std::string name, skin; float ability; int points; };

    struct Series
    {
        std::string folder, title, kind;
        int cls;
        int heatMost, heatStep, heatLeast, mainMost, mainStep, mainLeast;
        std::vector<int> awards;
        std::vector<Event> events;
        std::vector<Driver> drivers;// the player is not among them
        int next;                   // event
        int points, done;           // the player's
    };

    struct OwnCar { std::string skin; int price; DirtData::Parts parts; };

    struct Offer { std::string skin; int shop, price; };

    enum Part { Engine, Performance, Weight, Exhaust, Carburetor, Gearbox, Brakes, Tyres, Suspension, PartCount };

    struct Upgrade { Part part; std::string group, now, next; int cost; };// cost -1 if there is nothing better
    enum Wear { EngineWear, GearboxWear, ChassisWear };

    struct Sponsor { std::string folder, title; int money[3]; float threshold, commitment; };

    struct Highlights { int events, wins, heats, poles, series, earned, bestSeason; };

    struct State
    {
        bool on;
        std::string name;
        int opponents, length, difficulty;  // the choices of a new career
        int money, season, day, seasonStart;// and what there was at the start of the season
        std::vector<OwnCar> cars;
        int car;
        std::string sponsor;
        int sponsorEvents;
        float appeal;
        Highlights high;
    };

    // ---- the event that is on ----
    enum Stage { Qualifying, Heat, Main, Over };

    struct Entrant { int driver; float time; int place, points; };// driver -1 is the player

    struct Meeting
    {
        bool on;
        int series, event;
        Stage stage;
        std::vector<Entrant> order;     // after qualifying: the fastest first. After the heats: as they go to the mains
        std::vector<std::vector<int> > heats, mains;// drivers, first on the grid first
        int heat, main;                 // the player's
        std::vector<int> result;        // of the last race
        std::vector<int> finish;        // of the mains, best first
        int prize, points, place, placeMain;
        std::string said;
        bool repaired[3];
    };

    // Reads the series, the drivers and the sponsors, and the career in this file if there is one.
    bool open(const std::string& file);
    void begin(const std::string& name, int opponents, int length, int difficulty);
    void save();
    State& state();
    Meeting& meeting();
    std::vector<Series>& series();
    const std::vector<Sponsor>& sponsors();
    const Sponsor* sponsorNow();

    int classOf(const std::string& kind);
    int classOfCar(const OwnCar& car);// upgrades put a stock car into the next class
    const char* className(int cls);
    std::string money(int amount);

    // The shops. where is 'j' for the junkyard, 'c' for the car yard, 'r' for the dealer.
    void offers(char where, std::vector<Offer>& out);
    bool buy(const Offer& offer);
    int worth(const OwnCar& car);// half of what was paid for it and what is in it
    void sell(int car);
    void upgrades(const OwnCar& car, std::vector<Upgrade>& out);
    bool upgrade(OwnCar& car, const Upgrade& what);
    int repairCost(const OwnCar& car, Wear what);// for a tenth, or what is left of it
    bool repair(OwnCar& car, Wear what);

    void sponsorOffers(std::vector<int>& out);
    int sponsorLength(const Sponsor& s);
    void take(int sponsor);

    // The next event of a series, and whether the player can go there: empty if so, otherwise why not.
    bool hasNext(int series);
    std::string barred(int series);
    void enter(int series);
    void skip(int series);          // without going there
    int lapsOf(int laps);           // for the length of races that was chosen
    int qualifyingLaps();
    int raceLaps();                 // of what is next for the player

    // One race: who is in it, and where the player starts.
    struct Rival { std::string skin; int driver; float skill; };
    void grid(std::vector<Rival>& rivals, int& playersPlace);
    // What is being driven now, for the rest of the game.
    struct Race { bool on, practice; int laps, place; std::vector<Rival> rivals; float hits; };
    Race& race();
    std::string nameOf(int driver);
    std::string skinOf(int driver);
    // What came of it. lap is the best of the player's, 0 for none.
    void qualified(float lap);
    void raced(const std::vector<int>& order);// drivers, the winner first
    void skipRest();
    void leave();                   // the event is over
    bool seasonOver();
    struct Award { std::string series; int place, prize; };
    void endSeason(std::vector<Award>& awards);
    void standings(int series, std::vector<std::pair<int, int> >& out);// points and driver, the best first
    // How hard the player's car was driven. hits is the sum of the knocks it took.
    void wear(int laps, float hits);
}

#endif
