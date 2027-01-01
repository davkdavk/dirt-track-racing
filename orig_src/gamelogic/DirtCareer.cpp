#include "DirtCareer.h"
#include "../../wii_stubs/WiiFiles.h"
#include "../WiiDebugLog.h"
#include "../tools/Randomizer.h"

#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace DirtCareer
{
    namespace
    {
        State sState;
        Meeting sMeeting;
        std::vector<Series> sSeries;
        std::vector<Sponsor> sSponsors;
        std::string sFile;
        int sGame = -1;

        // ---- the calendar, from 2000 on (4C39F0, 4C3B70 and 4C3C10 of Dirt Track Racing) ----
        bool leap(int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }
        int daysOf(int year) { return leap(year) ? 366 : 365; }
        // 0 is a monday.
        int weekday(int year, int day)
        {
            for(int y = 2000; y < year; ++y)
                day += daysOf(y);
            return (day + 5) % 7;
        }
        int clockYear()
        {
            const time_t now = time(NULL);
            const tm* const t = localtime(&now);
            return std::max(t ? t->tm_year + 1900 : 2000, 1999);
        }
        int saturday(int year, int day)
        {
            while(weekday(year, day) != 5)
                --day;
            return day;
        }

        // The last event of a series is on the third saturday of october, and the others are on saturdays from the end of
        // january on, as evenly as that goes.
        void setDates()
        {
            for(size_t i = 0; i < sSeries.size(); ++i)
            {
                std::vector<Event>& events = sSeries[i].events;
                const int count = static_cast<int>(events.size());
                events[count - 1].day = saturday(sState.year, 290);
                float at = static_cast<float>(events[count - 1].day);
                const float step = count > 1 ? (at - 20.0f) / (count - 1) : 0.0f;
                for(int e = count - 2; e >= 0; --e)
                {
                    at -= step;
                    int day = saturday(sState.year, static_cast<int>(at));
                    while(day >= events[e + 1].day)
                        day -= 7;
                    events[e].day = day;
                }
            }
        }

        // For the three choices of how many opponents: drivers, heats, how many go straight to each main, how many come up
        // from the one below, and how many cars there are on the track.
        struct Shape { int drivers, heats, mains, straight, up, cars; };
        const Shape kShapes[3] = {{56, 7, 8, 7, 1, 8}, {60, 5, 6, 10, 2, 12}, {48, 3, 4, 12, 4, 16}};
        const Shape& shape() { return kShapes[std::min(std::max(sState.opponents, 0), 2)]; }

        std::string lower(std::string s)
        {
            for(size_t i = 0; i < s.size(); ++i)
                s[i] = static_cast<char>(tolower(static_cast<unsigned char>(s[i])));
            return s;
        }

        std::string printed(const char* format, int value)
        {
            char out[64];
            snprintf(out, sizeof(out), format, value);
            return out;
        }

        float random(float from, float to) { return Randomizer::GetInstance().GetRandomFloat(from, to); }

        // {a,"b c",d}
        std::vector<std::string> strings(const DirtData::Settings& s, const std::string& section, const std::string& key)
        {
            std::vector<std::string> out;
            const std::string all = s.get(section, key);
            std::string one;
            bool quoted = false;
            for(size_t i = 0; i < all.size(); ++i)
            {
                const char c = all[i];
                if(c == '"') quoted = !quoted;
                else if(quoted || (c != '{' && c != '}' && c != ',')) one += c;
                else if(c != '{')
                {
                    while(!one.empty() && one[0] == ' ') one.erase(0, 1);
                    if(!one.empty() || c == ',')
                        out.push_back(one);
                    one.clear();
                }
            }
            return out;
        }

        bool byDay(const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first < b.first; }

        std::string carOf(const std::string& skin)
        {
            for(size_t i = 0; i < DirtData::skins().size(); ++i)
                if(lower(DirtData::skins()[i].folder) == lower(skin))
                    return DirtData::skins()[i].car;
            return "";
        }

        const DirtData::Settings& carFile(const std::string& skin)
        {
            static DirtData::Settings sSettings;
            static std::string sWhich;
            const std::string car = carOf(skin), which = car + printed("/%d", WiiFiles::game());
            if(which != sWhich)
            {
                sSettings = DirtData::Settings();
                DirtData::settings("data/cars/" + car + "/car.str", sSettings);
                sWhich = which;
            }
            return sSettings;
        }

        int* levelOf(DirtData::Parts& p, Part part)
        {
            switch(part)
            {
            case Engine: return &p.engine;
            case Performance: return &p.performance;
            case Weight: return &p.weight;
            case Exhaust: return &p.exhaust;
            case Carburetor: return &p.carburetor;
            case Gearbox: return &p.gearbox;
            case Brakes: return &p.brakes;
            case Tyres: return &p.tyres;
            default: return &p.suspension;
            }
        }

        // What the car's file calls them, and what they are called on the screen.
        std::string fileName(const DirtData::Settings& s, Part part, int engine)
        {
            switch(part)
            {
            case Engine: return "engine";
            case Performance: return (s.get("upgrades", printed("cylinder heads %d costs", engine)).empty() ? "performance " : "cylinder heads ") + printed("%d", engine);
            case Weight: return "weight reduction " + printed("%d", engine);
            case Exhaust: return "exhaust";
            case Carburetor: return "carburetor";
            case Gearbox: return "gearbox";
            case Brakes: return "brakes";
            case Tyres: return "tire width";
            default: return "suspension";
            }
        }
        const char* groupName(Part part)
        {
            static const char* const kNames[2][PartCount] = {
                {"ENGINE", "ENGINE PARTS", "WEIGHT", "EXHAUST", "CARBURETOR", "GEARBOX", "BRAKES", "TYRES", "SUSPENSION"},
                {"ENGINE", "CYLINDER HEADS", "WEIGHT", "EXHAUST", "FUEL", "GEARBOX", "BRAKES", "SUSPENSION", "SHOCKS"}};
            return kNames[WiiFiles::game() == 1 ? 1 : 0][part];
        }

        void readSeries()
        {
            sSeries.clear();
            std::vector<std::string> files;
            DirtData::filesIn("data/series/", files);
            std::sort(files.begin(), files.end());
            for(size_t f = 0; f < files.size(); ++f)
            {
                const std::string& path = files[f];
                if(path.size() < 11 || path.substr(path.size() - 11) != "/series.str")
                    continue;
                DirtData::Settings s;
                if(!DirtData::settings(path, s))
                    continue;
                Series one;
                one.folder = path.substr(12, path.size() - 11 - 12);
                one.title = s.get("display names", "english", one.folder);
                one.kind = s.get("", "class");
                one.cls = classOf(one.kind);
                one.heatMost = static_cast<int>(s.number("awards", "heat points maximum", 0.0f));
                one.heatStep = static_cast<int>(s.number("awards", "heat points difference", 0.0f));
                one.heatLeast = static_cast<int>(s.number("awards", "heat points minimum", 0.0f));
                one.mainMost = static_cast<int>(s.number("awards", "mains points maximum", 0.0f));
                one.mainStep = static_cast<int>(s.number("awards", "mains points difference", 0.0f));
                one.mainLeast = static_cast<int>(s.number("awards", "mains points minimum", 0.0f));
                for(int i = 0; i < 20; ++i)
                {
                    const int prize = static_cast<int>(s.number("awards", printed("position %d money", i), 0.0f));
                    if(prize <= 0)
                        break;
                    one.awards.push_back(prize);
                }
                const int count = static_cast<int>(s.number("", "num events", 0.0f));
                for(int i = 0; i < count; ++i)
                {
                    const std::string in = printed("event %d", i);
                    Event e;
                    const std::string track = lower(s.get(in, "track"));
                    for(size_t t = 0; t < DirtData::tracks().size(); ++t)
                        if(lower(DirtData::tracks()[t].folder) == track)
                            e.track = DirtData::tracks()[t].folder;
                    if(e.track.empty())
                        continue;
                    e.day = 0;
                    e.cost = static_cast<int>(s.number(in, "cost", 0.0f));
                    e.practiseLaps = static_cast<int>(s.number(in, "practise laps", 10.0f));
                    e.qualifyingMoney = static_cast<int>(s.number(in, "qualifying prize money", 0.0f));
                    e.heatLaps = static_cast<int>(s.number(in, "heat laps", 10.0f));
                    e.heatMoney = static_cast<int>(s.number(in, "heat money maximum", 0.0f));
                    for(int m = 0; m < 8; ++m)
                    {
                        const std::string letter(1, static_cast<char>('A' + m));
                        e.mainLaps[m] = static_cast<int>(s.number(in, letter + " main laps", 10.0f));
                        e.mainMoney[m] = static_cast<int>(s.number(in, letter + " main money maximum", 0.0f));
                    }
                    e.appearance = static_cast<int>(s.number(in, "appearance money", 0.0f));
                    e.appeal = s.number(in, "sponsor appeal", 0.0f);
                    one.events.push_back(e);
                }
                const float best = s.number("drivers", "best ability", 0.9f), worst = s.number("drivers", "worst ability", 0.3f);
                for(int i = 0; i < 64; ++i)
                {
                    const std::string in = printed("driver %d", i);
                    Driver d;
                    d.name = s.get(in, "name");
                    if(d.name.empty())
                        break;
                    d.skin = s.get(in, "car");
                    // "skin\\0": the number is the shop's.
                    if(d.skin.find('\\') != std::string::npos)
                        d.skin.erase(d.skin.find('\\'));
                    bool known = false;
                    for(size_t k = 0; k < DirtData::skins().size() && !known; ++k)
                        if(lower(DirtData::skins()[k].folder) == lower(d.skin))
                        {
                            d.skin = DirtData::skins()[k].folder;
                            known = true;
                        }
                    if(!known)
                        d.skin = DirtData::skins()[i % DirtData::skins().size()].folder;
                    d.points = 0;
                    one.drivers.push_back(d);
                }
                for(size_t i = 0; i < one.drivers.size(); ++i)
                    one.drivers[i].ability = 0.0f;
                one.best = best;
                one.worst = worst;
                one.spread = s.number("drivers", "spread modifier", 1.0f);
                one.next = one.points = one.done = 0;
                if(!one.events.empty() && one.drivers.size() >= 40)
                    sSeries.push_back(one);
            }
        }

        void readSponsors()
        {
            sSponsors.clear();
            std::vector<std::string> files;
            DirtData::filesIn("data/sponsors/", files);
            std::sort(files.begin(), files.end());
            for(size_t f = 0; f < files.size(); ++f)
            {
                const std::string& path = files[f];
                if(path.size() < 12 || path.substr(path.size() - 12) != "/sponsor.str")
                    continue;
                DirtData::Settings s;
                if(!DirtData::settings(path, s))
                    continue;
                Sponsor one;
                one.folder = path.substr(14, path.size() - 12 - 14);
                one.title = s.get("display names", "english", one.folder);
                static const char* const kKeys[2][3] = {{"pure stock money", "production stock money", "late model money"},
                    {"pro stock series money", "concept modified series money", "late model series money"}};
                for(int k = 0; k < 3; ++k)
                {
                    one.money[k] = static_cast<int>(s.number("", kKeys[WiiFiles::game() == 1 ? 1 : 0][k], 0.0f));
                }
                one.threshold = s.number("", "threshold", 10.0f);
                one.commitment = s.number("", "commitment", 0.5f);
                sSponsors.push_back(one);
            }
        }

        // About the middle, this far away from it.
        float gauss(float middle, float away)
        {
            float a, b, size;
            do
            {
                a = random(-1.0f, 1.0f);
                b = random(-1.0f, 1.0f);
                size = a * a + b * b;
            }while(size >= 1.0f || size <= 0.0f);
            return middle + away * a * sqrtf(-2.0f * logf(size) / size);
        }

        // ---- the track dries (4C0990, 4C0B90 and 4C0C70) ----
        float sWind = 0.5f, sDryOut = 1.0f, sWater = 0.95f;
        bool sTruck = false;

        void water()
        {
            sWater = std::min(std::max(gauss(0.95f, 0.02f), 0.0f), 1.0f);
            DirtData::setWetness(sWater);
        }

        void dry(int laps, int cars)
        {
            sWater = std::max(0.0f, sWater - laps * cars * (1.0f + sWind) * (1.0f + sDryOut) * 1e-4f);
            DirtData::setWetness(sWater);
        }

        // ---- the races that are only worked out (4BB2D0, and 4BD8A0 and 49E800 of the second game) ----
        struct Pace
        {
            float best, worst, middle, bestAway, worstAway, race, kind, slower;
            float best01, spread;   // of the drivers
        };

        Pace paceOf(const std::string& track, int cls)
        {
            Pace p = {20.0f, 25.0f, 20.0f, 0.1f, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
            DirtData::Settings s;
            if(!DirtData::settings("data/tracks/" + track + "/track.str", s))
                return p;
            const std::string in = "AI lap times";
            const bool second = WiiFiles::game() == 1;
            const float real = sState.difficulty == 0 ? 0.0f : sState.difficulty == 1 ? 0.6f : 1.0f;
            p.best = s.number(in, second ? "best sim mean" : "best mean", 20.0f);
            p.worst = s.number(in, second ? "worst sim mean" : "worst mean", p.best * 1.15f);
            p.middle = s.number(in, "normal sim mean", p.best);
            p.bestAway = s.number(in, "best std dev", 0.05f);
            p.worstAway = s.number(in, "worst std dev", 0.5f);
            p.slower = 1.1125f - real * 0.125f;
            if(!second)
            {
                p.slower *= cls == PureStock ? 1.0f : cls == Production ? 0.925f : 0.868f;
                return p;
            }
            // What the drivers make of the class, as on the track itself.
            static const float kMore[3] = {1.91892f, 1.0f, 1.14516f};
            static const char* const kNames[3] = {"pure ", "", "prod "};
            DirtData::Settings all;
            DirtData::settings("data/ai/ai_difficulty.str", all);
            const float more = kMore[cls], most = std::min(real * 1.25f, 1.0f), hard = std::min(std::max((real - 0.8f) * 5.0f, 0.0f), 1.0f);
            const float arcade = s.number(in, std::string(kNames[cls]) + "arcade difficulty", s.number(in, "arcade difficulty", 0.7f));
            const float mod = s.number(in, std::string(kNames[cls]) + "arcade mod", s.number(in, "arcade mod", 0.65f));
            p.race = s.number(in, "race difficulty", 1.0f);
            const float own = cls == Production ? p.race : s.number(in, std::string(kNames[cls]) + "difficulty", p.race);
            const float easy = ((1.0f - more) * 0.32857f + 1.0f) * arcade, part = (1.0f - mod) * hard + mod * most;
            p.kind = (easy + part * (1.0f - easy) + (more - 1.0f) * -0.2236f) * own;
            return p;
        }

        float lapOf(const Pace& p, float ability)
        {
            float a, mean;
            if(WiiFiles::game() == 1)
            {
                const float good = ability * p.kind;
                a = good / p.race;
                mean = p.race <= 1.0f ? p.worst + (p.best - p.worst) * a : good <= 1.0f ? p.worst + (p.middle - p.worst) * good :
                    p.middle + (p.best - p.middle) * (good - 1.0f) / (p.race - 1.0f);
            }
            else
            {
                a = powf(std::max(ability / p.best01, 0.0f), p.spread) * p.best01;
                mean = p.worst + (p.best - p.worst) * a;
            }
            const float away = std::max(p.worstAway + (p.bestAway - p.worstAway) * a, 0.0f);
            // Slower when it is all dry or all wet.
            return gauss(mean, away) * p.slower * (1.0f + 0.05f * 2.0f * fabsf(DirtData::wetness() - 0.5f));
        }

        float abilityOf(int driver) { return sSeries[sMeeting.series].drivers[driver].ability; }

        void spreadOf(Pace& p, const Series& s, const std::vector<int>& grid)
        {
            p.spread = s.spread;
            p.best01 = 0.001f;
            for(size_t i = 0; i < grid.size(); ++i)
                if(grid[i] >= 0)
                    p.best01 = std::max(p.best01, s.drivers[grid[i]].ability);
        }

        // A race without the player: whoever has the least time drives the next lap, until somebody has done them all, and the
        // others finish theirs.
        void runWithout(const Series& s, const std::string& track, const std::vector<int>& grid, int laps, std::vector<int>& order)
        {
            Pace pace = paceOf(track, s.cls);
            spreadOf(pace, s, grid);
            struct Run { int driver, laps; float time; };
            std::vector<Run> cars;
            for(size_t i = 0; i < grid.size(); ++i)
            {
                const Run one = {grid[i], 0, 0.0f};
                if(grid[i] >= 0)
                    cars.push_back(one);
            }
            size_t first = 0;
            while(!cars.empty())
            {
                first = 0;
                for(size_t i = 1; i < cars.size(); ++i)
                    if(cars[i].time < cars[first].time)
                        first = i;
                cars[first].time += lapOf(pace, s.drivers[cars[first].driver].ability);
                if(++cars[first].laps >= laps)
                    break;
            }
            for(size_t i = 0; i < cars.size(); ++i)
                if(i != first)
                {
                    cars[i].time += lapOf(pace, s.drivers[cars[i].driver].ability);
                    ++cars[i].laps;
                }
            std::sort(cars.begin(), cars.end(), [](const Run& a, const Run& b) { return a.laps != b.laps ? a.laps > b.laps : a.time < b.time; });
            order.clear();
            for(size_t i = 0; i < cars.size(); ++i)
                order.push_back(cars[i].driver);
            // The player is not there, so is the last.
            if(std::find(grid.begin(), grid.end(), -1) != grid.end())
                order.push_back(-1);
            dry(laps, static_cast<int>(grid.size()));
        }

        void runWithout(const std::vector<int>& grid, int laps, std::vector<int>& order)
        {
            const Series& s = sSeries[sMeeting.series];
            runWithout(s, s.events[sMeeting.event].track, grid, laps, order);
        }

        int raceOf(int driver, const std::vector<std::vector<int> >& races)
        {
            for(size_t r = 0; r < races.size(); ++r)
                if(std::find(races[r].begin(), races[r].end(), driver) != races[r].end())
                    return static_cast<int>(r);
            return -1;
        }

        void earn(int amount)
        {
            sState.money += amount;
            sState.high.earned += amount;
            sMeeting.prize += amount;
        }

        void score(int driver, int points)
        {
            Series& s = sSeries[sMeeting.series];
            if(driver < 0)
            {
                s.points += points;
                sMeeting.points += points;
            }
            else
                s.drivers[driver].points += points;
        }

        bool heatOrder(const Entrant& a, const Entrant& b) { return a.place != b.place ? a.place < b.place : a.time < b.time; }

        std::vector<std::vector<int> > sWindResults;

        // After the heats: by the place there, and for the same place by the time of qualifying. The first go to the A main.
        void makeMains()
        {
            for(size_t h = 0; h < sWindResults.size(); ++h)
                for(size_t place = 0; place < sWindResults[h].size(); ++place)
                    for(size_t i = 0; i < sMeeting.order.size(); ++i)
                        if(sMeeting.order[i].driver == sWindResults[h][place])
                            sMeeting.order[i].place = static_cast<int>(place);
            std::sort(sMeeting.order.begin(), sMeeting.order.end(), heatOrder);
            const Shape& form = shape();
            sMeeting.mains.assign(form.mains, std::vector<int>());
            for(size_t i = 0; i < sMeeting.order.size(); ++i)
                sMeeting.mains[std::min<size_t>(i / form.straight, form.mains - 1)].push_back(sMeeting.order[i].driver);
            sMeeting.main = raceOf(-1, sMeeting.mains);
        }

        std::vector<std::vector<int> > sMainResults;

        // The first of a main go to the back of the one above.
        void promote(int main, const std::vector<int>& order)
        {
            sMainResults[main] = order;
            if(main == 0)
                return;
            const int up = std::min<int>(shape().up, static_cast<int>(order.size()));
            for(int i = 0; i < up; ++i)
                sMeeting.mains[main - 1].push_back(order[i]);
            sMainResults[main].erase(sMainResults[main].begin(), sMainResults[main].begin() + up);
        }

        // The mains go from the last to the A. All that come before the player's.
        void mainsBefore()
        {
            const Event& e = sSeries[sMeeting.series].events[sMeeting.event];
            for(int m = shape().mains - 1; m > sMeeting.main; --m)
                if(sMainResults[m].empty())
                {
                    std::vector<int> order;
                    runWithout(sMeeting.mains[m], lapsOf(e.mainLaps[m]), order);
                    promote(m, order);
                }
        }

        void finishEvent()
        {
            Series& s = sSeries[sMeeting.series];
            const Event& e = s.events[sMeeting.event];
            sMeeting.finish.clear();
            for(size_t m = 0; m < sMainResults.size(); ++m)
                for(size_t i = 0; i < sMainResults[m].size(); ++i)
                {
                    const int driver = sMainResults[m][i];
                    sMeeting.finish.push_back(driver);
                    score(driver, m == 0 ? std::max(s.mainMost - s.mainStep * static_cast<int>(i), s.mainLeast) : s.mainLeast);
                }
            const int count = static_cast<int>(sMeeting.finish.size());
            const int rank = static_cast<int>(std::find(sMeeting.finish.begin(), sMeeting.finish.end(), -1) - sMeeting.finish.begin());
            sMeeting.placeMain = raceOf(-1, sMainResults);
            sMeeting.place = 0;
            if(sMeeting.placeMain >= 0)
                sMeeting.place = static_cast<int>(std::find(sMainResults[sMeeting.placeMain].begin(), sMainResults[sMeeting.placeMain].end(), -1) - sMainResults[sMeeting.placeMain].begin());
            // All of it for the winner of the A main, and less and less behind.
            const float most = static_cast<float>(e.mainMoney[0]);
            const float part = rank == 0 ? 1.0f : rank == 1 ? 0.85f : 0.8f * powf(std::max(static_cast<float>(count - rank - 1) / (count - 1), 0.0f), 2.5f);
            const int prize = static_cast<int>(most * part);
            if(prize >= 5)
                earn(prize);
            earn(e.appearance);
            if(const Sponsor* sponsor = sponsorNow())
            {
                earn(sponsor->money[s.cls]);
                if(--sState.sponsorEvents <= 0)
                {
                    sState.sponsor.clear();
                    sMeeting.said = "YOUR SPONSORSHIP HAS ENDED";
                }
            }
            // Only the A and the B main are looked at by the sponsors.
            const Shape& form = shape();
            if(sMeeting.placeMain == 0 || (sMeeting.placeMain == 1 && sMeeting.place >= 0))
            {
                const int behind = sMeeting.placeMain == 0 ? sMeeting.place : form.straight + sMeeting.place + form.up;
                sState.appeal += std::max(0.0f, e.appeal * (1.0f - 0.75f * behind / (2 * form.cars - form.up - 1)));
            }
            ++sState.high.events;
            if(rank == 0)
                ++sState.high.wins;
            ++s.done;
        WiiDebugLog("[CAREER] event %s over: main %c place %d of all %d/%d, prize %d points %d, money %d, appeal %.2f\n", e.track.c_str(), 'A' + std::max(sMeeting.placeMain, 0), sMeeting.place + 1,
            rank + 1, count, sMeeting.prize, sMeeting.points, sState.money, sState.appeal);
            s.next = sMeeting.event + 1;
            sMeeting.stage = Over;
            save();
        }

        // Everybody else's day at an event that the player is not at.
        void withoutPlayer(int which)
        {
            Series& s = sSeries[which];
            const Event& e = s.events[s.next];
            const Shape& form = shape();
            water();
            Pace pace = paceOf(e.track, s.cls);
            pace.spread = s.spread;
            pace.best01 = std::max(s.drivers[0].ability, 0.001f);
            std::vector<std::pair<float, int> > order;
            for(int i = 0; i < form.drivers && i < static_cast<int>(s.drivers.size()); ++i)
                order.push_back(std::make_pair(std::min(lapOf(pace, s.drivers[i].ability), lapOf(pace, s.drivers[i].ability)), i));
            std::sort(order.begin(), order.end());
            std::vector<std::vector<int> > heats(form.heats), mains(form.mains);
            for(size_t i = 0; i < order.size(); ++i)
                heats[i % form.heats].push_back(order[i].second);
            for(size_t h = 0; h < heats.size(); ++h)
            {
                std::vector<int> came;
                runWithout(s, e.track, heats[h], lapsOf(e.heatLaps), came);
                for(size_t place = 0; place < came.size(); ++place)
                {
                    s.drivers[came[place]].points += std::max(s.heatMost - s.heatStep * static_cast<int>(place), s.heatLeast);
                    for(size_t i = 0; i < order.size(); ++i)
                        if(order[i].second == came[place])
                            order[i].first += place * 1000.0f;
                }
            }
            std::sort(order.begin(), order.end());
            for(size_t i = 0; i < order.size(); ++i)
                mains[std::min<size_t>(i / form.straight, form.mains - 1)].push_back(order[i].second);
            for(int m = form.mains - 1; m >= 0; --m)
            {
                std::vector<int> came;
                runWithout(s, e.track, mains[m], lapsOf(e.mainLaps[m]), came);
                for(size_t place = 0; place < came.size(); ++place)
                    if(m > 0 && place < static_cast<size_t>(form.up))
                        mains[m - 1].push_back(came[place]);
                    else
                        s.drivers[came[place]].points += m == 0 ? std::max(s.mainMost - s.mainStep * static_cast<int>(place), s.mainLeast) : s.mainLeast;
            }
            ++s.next;
        }

        // The days until this one, and what is missed on the way.
        void until(int day, int except)
        {
            // The sponsors forget.
            sState.appeal = std::max(0.0f, sState.appeal - 0.005f * std::max(0, day - sState.day));
            for(size_t i = 0; i < sSeries.size(); ++i)
                while(static_cast<int>(i) != except && hasNext(static_cast<int>(i)) && sSeries[i].events[sSeries[i].next].day <= day)
                    withoutPlayer(static_cast<int>(i));
            sState.day = std::max(sState.day, day);
        }

        // How good the drivers are, from the best to the worst, by the three choices (4B8862, and 4C0EBA of the second game).
        void setAbilities()
        {
            static const float kParts[2][3] = {{0.5f, 0.75f, 1.0f}, {0.65f, 0.86f, 1.0f}};
            const float part = kParts[WiiFiles::game() == 1 ? 1 : 0][std::min(std::max(sState.difficulty, 0), 2)];
            for(size_t i = 0; i < sSeries.size(); ++i)
                for(size_t d = 0; d < sSeries[i].drivers.size(); ++d)
                    sSeries[i].drivers[d].ability = (sSeries[i].best + (sSeries[i].worst * part - sSeries[i].best) * d / 58.0f) * part;
        }

        void newSeason()
        {
            for(size_t i = 0; i < sSeries.size(); ++i)
            {
                Series& s = sSeries[i];
                s.next = s.points = s.done = 0;
                for(size_t d = 0; d < s.drivers.size(); ++d)
                    s.drivers[d].points = 0;
            }
            sState.day = 0;
            setDates();
            sState.seasonStart = sState.high.earned;
        }

        void forget()
        {
            sState = State();
            sState.on = false;
            sState.opponents = 1;
            sState.length = 1;
            sState.difficulty = 0;
            sState.car = -1;
            sState.money = sState.season = sState.day = sState.seasonStart = sState.sponsorEvents = 0;
            sState.appeal = 0.0f;
            memset(&sState.high, 0, sizeof(sState.high));
            sMeeting = Meeting();
            sMeeting.on = false;
        }

        void load()
        {
            forget();
            FILE* const f = fopen(sFile.c_str(), "rb");
            if(!f)
                return;
            char line[512];
            int series = -1;
            bool right = false;
            while(fgets(line, sizeof(line), f))
            {
                std::string l = line;
                while(!l.empty() && (l[l.size() - 1] == '\n' || l[l.size() - 1] == '\r'))
                    l.erase(l.size() - 1);
                const size_t cut = l.find(' ');
                const std::string key = l.substr(0, cut), rest = cut == std::string::npos ? "" : l.substr(cut + 1);
                if(key == "career1") right = true;
                if(!right) break;
                Highlights& h = sState.high;
                if(key == "name") sState.name = rest;
                else if(key == "choices") sscanf(rest.c_str(), "%d %d %d", &sState.opponents, &sState.length, &sState.difficulty);
                else if(key == "money") sscanf(rest.c_str(), "%d %d %d %d", &sState.money, &sState.season, &sState.day, &sState.seasonStart);
                else if(key == "year") sState.year = atoi(rest.c_str());
                else if(key == "high") sscanf(rest.c_str(), "%d %d %d %d %d %d %d", &h.events, &h.wins, &h.heats, &h.poles, &h.series, &h.earned, &h.bestSeason);
                else if(key == "sponsor")
                {
                    int used = 0;
                    if(sscanf(rest.c_str(), "%d %f %n", &sState.sponsorEvents, &sState.appeal, &used) >= 2 && used > 0)
                        sState.sponsor = rest.substr(used);
                }
                else if(key == "inuse") sState.car = atoi(rest.c_str());
                else if(key == "car")
                {
                    OwnCar c;
                    DirtData::Parts& p = c.parts;
                    int used = 0;
                    float all = 1.0f;
                    if(sscanf(rest.c_str(), "%d %d %d %d %d %d %d %d %d %d %d %d %f %f %f %n", &c.price, &p.engine, &p.performance, &p.exhaust, &p.carburetor, &p.gearbox,
                        &p.brakes, &p.suspension, &p.tyres, &p.weight, &p.compound, &p.pressure, &p.engineCondition, &p.gearboxCondition, &all, &used) >= 15 && used > 0)
                    {
                        p.setBody(all);
                        c.skin = rest.substr(used);
                        if(!carOf(c.skin).empty())
                            sState.cars.push_back(c);
                    }
                }
                else if(key == "body" && !sState.cars.empty())
                {
                    float* const b = sState.cars.back().parts.body;
                    sscanf(rest.c_str(), "%f %f %f %f %f %f %f %f", b, b + 1, b + 2, b + 3, b + 4, b + 5, b + 6, b + 7);
                }
                else if(key == "series")
                {
                    series = -1;
                    int next, points, done, used = 0;
                    if(sscanf(rest.c_str(), "%d %d %d %n", &next, &points, &done, &used) >= 3 && used > 0)
                        for(size_t i = 0; i < sSeries.size(); ++i)
                            if(sSeries[i].folder == rest.substr(used))
                            {
                                series = static_cast<int>(i);
                                sSeries[i].next = next;
                                sSeries[i].points = points;
                                sSeries[i].done = done;
                            }
                }
                else if(key == "points" && series >= 0)
                {
                    const char* at = rest.c_str();
                    for(size_t d = 0; d < sSeries[series].drivers.size() && *at; ++d)
                    {
                        char* end;
                        sSeries[series].drivers[d].points = static_cast<int>(strtol(at, &end, 10));
                        if(end == at)
                            break;
                        at = end;
                    }
                }
            }
            fclose(f);
            sState.on = right && !sState.name.empty();
            sState.opponents = std::min(std::max(sState.opponents, 0), 2);
            sState.length = std::min(std::max(sState.length, 0), 3);
            sState.difficulty = std::min(std::max(sState.difficulty, 0), 2);
            if(sState.car >= static_cast<int>(sState.cars.size()))
                sState.car = static_cast<int>(sState.cars.size()) - 1;
        }
    }

    int classOf(const std::string& kind)
    {
        const std::string k = lower(kind);
        return k.find("late") != std::string::npos ? Late : k.find("prod") != std::string::npos || k.find("modified") != std::string::npos ? Production : PureStock;
    }

    int classOfCar(const OwnCar& car)
    {
        const int cls = classOf(carFile(car.skin).get("", "class"));
        const DirtData::Parts& p = car.parts;
        // "Upgrading your stock car will put it into the pro stock class."
        if(WiiFiles::game() == 0 && cls == PureStock && p.engine + p.performance + p.exhaust + p.carburetor + p.gearbox + p.brakes + p.suspension + p.tyres + p.weight > 0)
            return Production;
        return cls;
    }

    const char* className(int cls)
    {
        static const char* const kNames[2][3] = {{"STOCK", "PRO STOCK", "LATE MODEL"}, {"PRO STOCK", "MODIFIED", "LATE MODEL"}};
        return kNames[WiiFiles::game() == 1 ? 1 : 0][std::min(std::max(cls, 0), 2)];
    }

    std::string money(int amount)
    {
        std::string digits = printed("%d", abs(amount));
        for(int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3)
            digits.insert(i, ",");
        return (amount < 0 ? "-$" : "$") + digits;
    }

    bool open(const std::string& file)
    {
        if(sGame == WiiFiles::game() && !sSeries.empty())
            return true;
        sGame = WiiFiles::game();
        sFile = file;
        readSeries();
        readSponsors();
        WiiDebugLog("[CAREER] %u series, %u sponsors\n", static_cast<unsigned>(sSeries.size()), static_cast<unsigned>(sSponsors.size()));
        load();
        // Not in files from before the games' own calendar was known.
        const bool old = sState.year < 2000;
        if(old)
            sState.year = clockYear() + 1;
        setDates();
        setAbilities();
        if(old)
        {
            sState.day = 0;
            for(size_t i = 0; i < sSeries.size(); ++i)
                if(sSeries[i].next > 0)
                    sState.day = std::max(sState.day, sSeries[i].events[sSeries[i].next - 1].day);
        }
        return !sSeries.empty();
    }

    void begin(const std::string& name, int opponents, int length, int difficulty)
    {
        forget();
        sState.on = true;
        sState.year = clockYear() + 1;
        sState.name = name;
        sState.opponents = opponents;
        sState.length = length;
        sState.difficulty = difficulty;
        sState.money = 1000;
        sState.season = 1;
        setAbilities();
        newSeason();
        save();
    }

    void save()
    {
        FILE* const f = fopen(sFile.c_str(), "wb");
        if(!f)
            return;
        const Highlights& h = sState.high;
        fprintf(f, "career1\nname %s\nchoices %d %d %d\nmoney %d %d %d %d\n", sState.name.c_str(), sState.opponents, sState.length, sState.difficulty,
            sState.money, sState.season, sState.day, sState.seasonStart);
        fprintf(f, "year %d\n", sState.year);
        fprintf(f, "high %d %d %d %d %d %d %d\nsponsor %d %f %s\ninuse %d\n", h.events, h.wins, h.heats, h.poles, h.series, h.earned, h.bestSeason,
            sState.sponsorEvents, sState.appeal, sState.sponsor.c_str(), sState.car);
        for(size_t i = 0; i < sState.cars.size(); ++i)
        {
            const OwnCar& c = sState.cars[i];
            const DirtData::Parts& p = c.parts;
            fprintf(f, "car %d %d %d %d %d %d %d %d %d %d %d %d %f %f %f %s\n", c.price, p.engine, p.performance, p.exhaust, p.carburetor, p.gearbox, p.brakes,
                p.suspension, p.tyres, p.weight, p.compound, p.pressure, p.engineCondition, p.gearboxCondition, p.chassis(), c.skin.c_str());
            fprintf(f, "body %f %f %f %f %f %f %f %f\n", p.body[0], p.body[1], p.body[2], p.body[3], p.body[4], p.body[5], p.body[6], p.body[7]);
        }
        for(size_t i = 0; i < sSeries.size(); ++i)
        {
            const Series& s = sSeries[i];
            fprintf(f, "series %d %d %d %s\npoints", s.next, s.points, s.done, s.folder.c_str());
            for(size_t d = 0; d < s.drivers.size(); ++d)
                fprintf(f, " %d", s.drivers[d].points);
            fprintf(f, "\n");
        }
        fclose(f);
    }

    State& state() { return sState; }
    Meeting& meeting() { return sMeeting; }
    std::vector<Series>& series() { return sSeries; }
    const std::vector<Sponsor>& sponsors() { return sSponsors; }

    const Sponsor* sponsorNow()
    {
        for(size_t i = 0; i < sSponsors.size(); ++i)
            if(!sState.sponsor.empty() && sSponsors[i].folder == sState.sponsor)
                return &sSponsors[i];
        return NULL;
    }

    // ---- shops ----

    void offers(char where, std::vector<Offer>& out)
    {
        out.clear();
        for(size_t i = 0; i < DirtData::skins().size(); ++i)
        {
            DirtData::Settings s;
            if(!DirtData::settings("data/skins/" + DirtData::skins()[i].folder + "/skin.str", s))
                continue;
            for(int shop = 0; shop < 4; ++shop)
            {
                const std::string in = printed("shop car %d", shop);
                if(s.get(in, "avail").find(where) == std::string::npos)
                    continue;
                Offer o;
                o.skin = DirtData::skins()[i].folder;
                o.shop = shop;
                o.price = static_cast<int>(s.number(in, "cost", 0.0f));
                out.push_back(o);
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const Offer& a, const Offer& b) { return a.price < b.price; });
    }

    bool buy(const Offer& offer)
    {
        if(offer.price > sState.money || sState.cars.size() >= 8)
            return false;
        sState.money -= offer.price;
        OwnCar c;
        c.skin = offer.skin;
        c.price = offer.price;
        c.parts = DirtData::shopParts(offer.skin, offer.shop);
        sState.cars.push_back(c);
        sState.car = static_cast<int>(sState.cars.size()) - 1;
        save();
        return true;
    }

    namespace
    {
        int spentOn(const OwnCar& car)
        {
            const DirtData::Settings& s = carFile(car.skin);
            DirtData::Parts p = car.parts;
            int sum = 0;
            for(int part = 0; part < PartCount; ++part)
            {
                const std::vector<float> costs = s.numbers("upgrades", fileName(s, static_cast<Part>(part), p.engine) + " costs");
                const int level = *levelOf(p, static_cast<Part>(part));
                if(level > 0 && !costs.empty())
                    sum += static_cast<int>(costs[std::min<size_t>(level, costs.size()) - 1]);
            }
            return sum;
        }
    }

    int worth(const OwnCar& car) { return (car.price + spentOn(car)) / 2; }

    void sell(int car)
    {
        sState.money += worth(sState.cars[car]);
        sState.cars.erase(sState.cars.begin() + car);
        if(sState.car >= car)
            --sState.car;
        if(sState.car < 0 && !sState.cars.empty())
            sState.car = 0;
        save();
    }

    void upgrades(const OwnCar& car, std::vector<Upgrade>& out)
    {
        out.clear();
        const DirtData::Settings& s = carFile(car.skin);
        DirtData::Parts p = car.parts;
        for(int part = 0; part < PartCount; ++part)
        {
            const std::string name = fileName(s, static_cast<Part>(part), p.engine);
            const std::vector<float> costs = s.numbers("upgrades", name + " costs");
            const std::vector<std::string> what = strings(s, "upgrades", "english " + name + " strings");
            const int level = *levelOf(p, static_cast<Part>(part));
            if(costs.empty() && level == 0)
                continue;
            Upgrade u;
            u.part = static_cast<Part>(part);
            u.group = groupName(u.part);
            u.now = level < static_cast<int>(what.size()) ? what[level] : "";
            u.next = level + 1 < static_cast<int>(what.size()) ? what[level + 1] : "";
            u.cost = level < static_cast<int>(costs.size()) ? static_cast<int>(costs[level]) : -1;
            out.push_back(u);
        }
    }

    bool upgrade(OwnCar& car, const Upgrade& what)
    {
        if(what.cost < 0 || what.cost > sState.money)
            return false;
        sState.money -= what.cost;
        ++*levelOf(car.parts, what.part);
        if(what.part == Engine)
        {
            // A new engine comes with parts of its own.
            car.parts.performance = 0;
            car.parts.engineCondition = 1.0f;
        }
        if(what.part == Gearbox)
            car.parts.gearboxCondition = 1.0f;
        save();
        return true;
    }

    float conditionOf(const OwnCar& car, Wear what)
    {
        return what == EngineWear ? car.parts.engineCondition : what == GearboxWear ? car.parts.gearboxCondition : car.parts.chassis();
    }

    // By the tenths that are begun (4B6BA0).
    int repairCost(const OwnCar& car, Wear what)
    {
        const float missing = car.most[what] - conditionOf(car, what);
        if(missing < 0.001f)
            return 0;
        const DirtData::Settings& s = carFile(car.skin);
        const std::string key = what == EngineWear ? "engine repair" : what == GearboxWear ? "gearbox repair" : "chassis repair";
        const std::vector<float> all = s.numbers("repairs", key);
        const int level = what == EngineWear ? car.parts.engine : what == GearboxWear ? car.parts.gearbox : 0;
        const float whole = all.empty() ? s.number("repairs", key, 300.0f) : all[std::min<size_t>(level, all.size() - 1)];
        return static_cast<int>(whole * ceilf(missing * 10.0f - 0.001f) * 0.1f + 0.001f);
    }

    bool repair(OwnCar& car, Wear what)
    {
        const int cost = repairCost(car, what);
        if(car.most[what] - conditionOf(car, what) < 0.001f || cost > sState.money)
            return false;
        sState.money -= cost;
        DirtData::Parts& p = car.parts;
        if(what == EngineWear)
            p.engineCondition = car.most[what];
        else if(what == GearboxWear)
            p.gearboxCondition = car.most[what];
        else
            // The worst part first, a little at a time.
            for(int i = 0; i < 900 && p.chassis() < car.most[what]; ++i)
            {
                float& worst = *std::min_element(p.body, p.body + 8);
                worst = std::min(1.0f, worst + 0.01f);
            }
        if(!sMeeting.on)
            save();
        return true;
    }

    // ---- sponsors ----

    void sponsorOffers(std::vector<int>& out)
    {
        out.clear();
        for(size_t i = 0; i < sSponsors.size(); ++i)
            if(sState.appeal >= sSponsors[i].threshold && sSponsors[i].folder != sState.sponsor)
                out.push_back(static_cast<int>(i));
    }

    int sponsorLength(const Sponsor& s)
    {
        return std::min(std::max(static_cast<int>((sState.appeal - s.threshold + 1.0f) * s.commitment + 0.5f), 1), 20);
    }

    void take(int sponsor)
    {
        sState.sponsor = sSponsors[sponsor].folder;
        sState.sponsorEvents = sponsorLength(sSponsors[sponsor]);
        save();
    }

    // ---- events ----

    namespace
    {
        void setMost()
        {
            OwnCar& car = sState.cars[sState.car];
            for(int i = 0; i < 3; ++i)
                car.most[i] = std::min(1.0f, conditionOf(car, static_cast<Wear>(i)) + 0.1f);
        }
    }

    bool hasNext(int which) { return sSeries[which].next < static_cast<int>(sSeries[which].events.size()); }

    float wind() { return sWind; }

    bool tooWorn(const OwnCar& car)
    {
        return car.parts.engineCondition < 0.1f || car.parts.gearboxCondition < 0.1f || *std::min_element(car.parts.body, car.parts.body + 8) < 0.1f;
    }

    std::string barred(int which)
    {
        if(sState.car < 0)
            return "You need a car in order to be able to enter an event";
        const OwnCar& car = sState.cars[sState.car];
        if(classOfCar(car) != sSeries[which].cls)
            return "Your current car is of the incorrect class for this event";
        if(tooWorn(car))
            return "Your current car is too damaged. Go to the garage to repair it.";
        if(hasNext(which) && sSeries[which].events[sSeries[which].next].cost > sState.money)
            return "You don't have enough money to enter this event";
        return "";
    }

    void enter(int which)
    {
        Series& s = sSeries[which];
        const Event& e = s.events[s.next];
        until(e.day, which);
        // Saved as if it were not entered, so that switching off in the middle only costs the day.
        save();
        sState.money -= e.cost;
        sMeeting = Meeting();
        sMeeting.on = true;
        sMeeting.series = which;
        sMeeting.event = s.next;
        sMeeting.stage = Qualifying;
        sMeeting.heat = sMeeting.main = -1;
        sMeeting.prize = sMeeting.points = 0;
        sMeeting.place = 0;
        sMeeting.placeMain = -1;
        setMost();
        // Watered for the event, and the others have had their practice.
        DirtData::Settings t;
        DirtData::settings("data/tracks/" + e.track + "/track.str", t);
        sWind = std::min(std::max(gauss(0.5f, 0.2f), 0.0f), 1.0f);
        sDryOut = std::max(t.number("", "dry out factor", 1.0f), 0.0f);
        sTruck = t.number("", "show watertruck", 0.0f) != 0.0f;
        water();
        dry(e.practiseLaps * shape().heats, shape().cars);
    }

    void skip(int which)
    {
        until(sSeries[which].events[sSeries[which].next].day, -1);
        save();
    }

    int lapsOf(int laps)
    {
        // A third, a half, three quarters or all of them (4B9C18).
        return std::max(1, sState.length == 0 ? (laps + 2) / 3 : sState.length == 1 ? laps / 2 : sState.length == 2 ? laps * 3 / 4 : laps);
    }

    int qualifyingLaps() { return 3; }// one to warm up and two timed

    Race& race()
    {
        static Race sRace;
        return sRace;
    }

    int raceLaps()
    {
        const Event& e = sSeries[sMeeting.series].events[sMeeting.event];
        return sMeeting.stage == Heat ? lapsOf(e.heatLaps) : sMeeting.stage == Main ? lapsOf(e.mainLaps[std::max(sMeeting.main, 0)]) : qualifyingLaps();
    }

    std::string nameOf(int driver) { return driver < 0 ? sState.name : sSeries[sMeeting.series].drivers[driver].name; }

    std::string skinOf(int driver)
    {
        return driver >= 0 ? sSeries[sMeeting.series].drivers[driver].skin : sState.car >= 0 ? sState.cars[sState.car].skin : "";
    }

    void grid(std::vector<Rival>& rivals, int& playersPlace)
    {
        rivals.clear();
        playersPlace = 0;
        if(sMeeting.stage != Heat && sMeeting.stage != Main)
            return;
        const std::vector<int>& in = sMeeting.stage == Heat ? sMeeting.heats[sMeeting.heat] : sMeeting.mains[sMeeting.main];
        for(size_t i = 0; i < in.size() && i < 16; ++i)
        {
            if(in[i] < 0)
            {
                playersPlace = static_cast<int>(i);
                continue;
            }
            Rival r;
            r.driver = in[i];
            r.skin = skinOf(in[i]);
            r.skill = abilityOf(in[i]);
            rivals.push_back(r);
        }
    }

    void qualified(float lap)
    {
        const Series& s = sSeries[sMeeting.series];
        const Event& e = s.events[sMeeting.event];
        Pace pace = paceOf(e.track, s.cls);
        pace.spread = s.spread;
        pace.best01 = std::max(s.drivers[0].ability, 0.001f);
        const Shape& form = shape();
        dry(3, form.drivers);
        sMeeting.order.clear();
        // As many as there are places, from the best to the worst alike.
        const int count = std::min(form.drivers - 1, static_cast<int>(s.drivers.size()));
        for(int i = 0; i < count; ++i)
        {
            Entrant one = {static_cast<int>(static_cast<long>(i) * s.drivers.size() / count), 0.0f, 0, 0};
            one.time = std::min(lapOf(pace, s.drivers[one.driver].ability), lapOf(pace, s.drivers[one.driver].ability));
            sMeeting.order.push_back(one);
        }
        const Entrant own = {-1, lap > 0.0f ? lap : 999.0f, 0, 0};
        sMeeting.order.push_back(own);
        std::sort(sMeeting.order.begin(), sMeeting.order.end(), [](const Entrant& a, const Entrant& b) { return a.time < b.time; });
        sMeeting.prize = 0;
        if(sMeeting.order[0].driver < 0)
        {
            earn(e.qualifyingMoney);
            ++sState.high.poles;
        }
        // One after the other to the heats, and there the faster ones start further back.
        sMeeting.heats.assign(form.heats, std::vector<int>());
        for(size_t i = 0; i < sMeeting.order.size(); ++i)
        {
            std::vector<int>& heat = sMeeting.heats[i % form.heats];
            heat.insert(heat.begin(), sMeeting.order[i].driver);
        }
        sMeeting.heat = raceOf(-1, sMeeting.heats);
        for(size_t i = 0; i < sMeeting.order.size(); ++i)
            if(sMeeting.order[i].driver < 0)
                WiiDebugLog("[CAREER] qualified %u of %u with %.2f (best %.2f, last %.2f)\n", static_cast<unsigned>(i + 1), static_cast<unsigned>(sMeeting.order.size()), lap,
                    sMeeting.order[0].time, sMeeting.order[sMeeting.order.size() - 1].time);
        sMeeting.stage = Heat;
    }

    void raced(const std::vector<int>& order)
    {
        const Series& s = sSeries[sMeeting.series];
        const Event& e = s.events[sMeeting.event];
        sMeeting.result = order;
        sMeeting.prize = sMeeting.points = 0;
        sMeeting.said.clear();
        const int place = static_cast<int>(std::find(order.begin(), order.end(), -1) - order.begin());
        WiiDebugLog("[CAREER] %s %d: place %d of %u\n", sMeeting.stage == Heat ? "heat" : "main", sMeeting.stage == Heat ? sMeeting.heat : sMeeting.main, place + 1, static_cast<unsigned>(order.size()));
        if(sMeeting.stage == Heat)
        {
            sWindResults.assign(sMeeting.heats.size(), std::vector<int>());
            for(size_t h = 0; h < sMeeting.heats.size(); ++h)
            {
                if(static_cast<int>(h) == sMeeting.heat)
                    sWindResults[h] = order;
                else
                    runWithout(sMeeting.heats[h], lapsOf(e.heatLaps), sWindResults[h]);
                for(size_t i = 0; i < sWindResults[h].size(); ++i)
                    score(sWindResults[h][i], std::max(s.heatMost - s.heatStep * static_cast<int>(i), s.heatLeast));
            }
            // All, a half and a quarter of it for the first three, and down from there to nothing.
            const int cars = static_cast<int>(order.size());
            const int quarter = e.heatMoney / 4;
            const int prize = place == 0 ? e.heatMoney : place == 1 ? e.heatMoney / 2 : place == 2 ? quarter : quarter + (place - 2) * quarter / std::min(3 - cars, -1);
            if(prize > 0)
                earn(prize);
            if(place == 0)
                ++sState.high.heats;
            makeMains();
            if(sTruck)
                water();
            sMainResults.assign(shape().mains, std::vector<int>());
            sMeeting.stage = Main;
            mainsBefore();
            sMeeting.place = place;
            return;
        }
        const int main = sMeeting.main;
        sMeeting.place = place;
        promote(main, order);
        if(main > 0 && place < shape().up)
        {
            sMeeting.main = main - 1;
            sMeeting.said = std::string("YOU ARE IN THE ") + static_cast<char>('A' + main - 1) + " MAIN";
            return;
        }
        // The rest without the player.
        for(int m = main - 1; m >= 0; --m)
        {
            std::vector<int> rest;
            runWithout(sMeeting.mains[m], lapsOf(e.mainLaps[m]), rest);
            promote(m, rest);
        }
        finishEvent();
        sMeeting.place = place;
    }

    void skipRest()
    {
        while(sMeeting.on && sMeeting.stage != Over)
        {
            if(sMeeting.stage == Qualifying)
                qualified(0.0f);
            // The player is not there, so is the last.
            std::vector<int> order;
            runWithout(sMeeting.stage == Heat ? sMeeting.heats[sMeeting.heat] : sMeeting.mains[sMeeting.main], 1, order);
            raced(order);
        }
    }

    void leave()
    {
        sMeeting.on = false;
        for(size_t i = 0; i < sState.cars.size(); ++i)
            std::fill(sState.cars[i].most, sState.cars[i].most + 3, 1.0f);
        save();
    }

    bool seasonOver()
    {
        for(size_t i = 0; i < sSeries.size(); ++i)
            if(hasNext(static_cast<int>(i)))
                return false;
        return true;
    }

    void standings(int which, std::vector<std::pair<int, int> >& out)
    {
        const Series& s = sSeries[which];
        out.clear();
        out.push_back(std::make_pair(s.points, -1));
        for(size_t i = 0; i < s.drivers.size(); ++i)
            out.push_back(std::make_pair(s.drivers[i].points, static_cast<int>(i)));
        std::stable_sort(out.begin(), out.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first > b.first; });
    }

    void endSeason(std::vector<Award>& awards)
    {
        awards.clear();
        for(size_t i = 0; i < sSeries.size(); ++i)
        {
            if(!sSeries[i].done)
                continue;
            std::vector<std::pair<int, int> > order;
            standings(static_cast<int>(i), order);
            Award a;
            a.series = sSeries[i].title;
            a.place = 0;
            while(order[a.place].second >= 0)
                ++a.place;
            a.prize = a.place < static_cast<int>(sSeries[i].awards.size()) ? sSeries[i].awards[a.place] : 0;
            sState.money += a.prize;
            sState.high.earned += a.prize;
            if(a.place == 0)
                ++sState.high.series;
            awards.push_back(a);
        }
        sState.high.bestSeason = std::max(sState.high.bestSeason, sState.high.earned - sState.seasonStart);
        ++sState.season;
        ++sState.year;
        newSeason();
        save();
    }

    void worn(const DirtData::Parts& after)
    {
        if(sState.car < 0)
            return;
        sState.cars[sState.car].parts = after;
        if(sMeeting.on)
            setMost();
    }

    float raceLength() { return sState.length == 0 ? 1.0f / 3.0f : sState.length == 1 ? 0.5f : sState.length == 2 ? 0.75f : 1.0f; }

    int year() { return sState.year; }

    std::string dateOf(int day)
    {
        static const char* const kMonths[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
        const int lengths[] = {31, leap(sState.year) ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int month = 0;
        while(month < 11 && day >= lengths[month])
            day -= lengths[month++];
        return printed("%d ", day + 1) + kMonths[month];
    }
}
