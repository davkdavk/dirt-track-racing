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

        const int kDays = 210;// from the spring to the autumn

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

        // About the middle, mostly within one.
        float bell()
        {
            float sum = 0.0f;
            for(int i = 0; i < 6; ++i)
                sum += random(-1.0f, 1.0f);
            return sum / 1.414f;
        }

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
                    // The dates are not in the files, so the events are spread over the season.
                    e.day = (i * 2 + 1) * kDays / (count * 2) + static_cast<int>(sSeries.size()) % 5;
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
                    one.drivers[i].ability = best + (worst - best) * i / std::max<size_t>(one.drivers.size() - 1, 1);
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

        // The lap that a driver of this ability does here, out of the track's own times.
        struct Pace { float best, worst; };
        // How the computer's cars really do against those times here, measured with stock cars. Without it the times of the
        // races that are only worked out would not go with those that are driven.
        float measured(const std::string& track, int cls)
        {
            struct Known { const char* track; float ratio; };
            static const Known kFirst[] = {{"nocksville", 0.88f}, {"nyfig8", 1.01f}, {"oldero", 1.03f}, {"oval_standard_1", 0.91f}, {"pm01", 0.92f}, {"pm02", 0.89f}, {"pm07", 0.77f}};
            static const Known kSecond[] = {{"41street", 0.95f}, {"bloomington", 0.94f}, {"dtr2eagle", 1.36f}, {"dtr2husets", 1.38f}, {"dtr2terrehaute", 1.05f},
                {"harrison_county", 1.18f}, {"jefferson", 1.01f}, {"knoxville", 1.28f}, {"parkside", 1.01f}, {"rodeo_raceway", 1.2f}, {"southcentral", 0.98f},
                {"thunderbird", 1.14f}, {"weaver_park", 0.57f}, {"williamsgrove", 1.14f}};
            const std::string t = lower(track);
            if(WiiFiles::game() == 1)
            {
                const float kind = cls == Late ? 0.86f : cls == Production ? 1.13f : 1.0f;
                for(size_t i = 0; i < sizeof(kSecond) / sizeof(kSecond[0]); ++i)
                    if(t == kSecond[i].track)
                        return kSecond[i].ratio * kind;
                return 1.1f * kind;
            }
            for(size_t i = 0; i < sizeof(kFirst) / sizeof(kFirst[0]); ++i)
                if(t == kFirst[i].track)
                    return kFirst[i].ratio;
            return 0.96f;
        }

        Pace paceOf(const std::string& track, int cls)
        {
            DirtData::Settings s;
            Pace p = {20.0f, 25.0f};
            if(!DirtData::settings("data/tracks/" + track + "/track.str", s))
                return p;
            const std::string in = "AI lap times";
            const bool second = WiiFiles::game() == 1;
            p.best = s.number(in, second ? "best sim mean" : "best mean", 20.0f);
            p.worst = s.number(in, second ? "worst sim mean" : "worst mean", p.best * 1.15f);
            float slower;
            if(second)
                slower = s.number(in, "race difficulty", 1.0f) * (cls == PureStock ? s.number(in, "pure difficulty", 1.0f) : cls == Production ? s.number(in, "prod difficulty", 1.0f) : 1.0f);
            else
                slower = cls == PureStock ? 1.0f : cls == Production ? 0.925f : 0.868f;
            slower *= measured(track, cls);
            // Up to a twentieth slower when it is all dry or all wet.
            slower *= 1.0f + 0.05f * fabsf(DirtData::wetness() - 0.5f) * 2.0f;
            p.best *= slower;
            p.worst *= slower;
            return p;
        }

        // The three choices: how good the others are for what they could be.
        float strength() { return sState.difficulty == 0 ? 0.5f : sState.difficulty == 1 ? 0.75f : 1.0f; }

        float lapOf(const Pace& p, float ability)
        {
            ability *= strength();
            const float lap = p.best + (p.worst - p.best) * (1.0f - ability);
            return lap * (1.0f + 0.01f * bell());
        }

        float abilityOf(int driver) { return sSeries[sMeeting.series].drivers[driver].ability; }

        // A race without the player: the time of it for each, and somebody at the back has further to go.
        void runWithout(const std::vector<int>& grid, int laps, std::vector<int>& order)
        {
            const Series& s = sSeries[sMeeting.series];
            const Pace pace = paceOf(s.events[sMeeting.event].track, s.cls);
            std::vector<std::pair<float, int> > times;
            for(size_t i = 0; i < grid.size(); ++i)
            {
                float time = i * 0.35f;
                for(int lap = 0; lap < laps; ++lap)
                    time += lapOf(pace, grid[i] < 0 ? 0.5f : abilityOf(grid[i]));
                times.push_back(std::make_pair(time, grid[i]));
            }
            std::sort(times.begin(), times.end());
            order.clear();
            for(size_t i = 0; i < times.size(); ++i)
                order.push_back(times[i].second);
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

        std::vector<std::vector<int> > sHeatResults;

        // After the heats: by the place there, and for the same place by the time of qualifying. The first go to the A main.
        void makeMains()
        {
            for(size_t h = 0; h < sHeatResults.size(); ++h)
                for(size_t place = 0; place < sHeatResults[h].size(); ++place)
                    for(size_t i = 0; i < sMeeting.order.size(); ++i)
                        if(sMeeting.order[i].driver == sHeatResults[h][place])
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
            const Shape& form = shape();
            std::vector<std::pair<float, int> > order;
            for(int i = 0; i < form.drivers - 1 && i < static_cast<int>(s.drivers.size()); ++i)
                order.push_back(std::make_pair(-s.drivers[i].ability + 0.12f * bell(), i));
            std::sort(order.begin(), order.end());
            for(size_t i = 0; i < order.size(); ++i)
            {
                const int inHeat = static_cast<int>(i) / form.heats, driver = order[i].second;
                s.drivers[driver].points += std::max(s.heatMost - s.heatStep * inHeat, s.heatLeast);
                s.drivers[driver].points += static_cast<int>(i) < form.cars ? std::max(s.mainMost - s.mainStep * static_cast<int>(i), s.mainLeast) : s.mainLeast;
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
                    if(sscanf(rest.c_str(), "%d %d %d %d %d %d %d %d %d %d %d %d %f %f %f %n", &c.price, &p.engine, &p.performance, &p.exhaust, &p.carburetor, &p.gearbox,
                        &p.brakes, &p.suspension, &p.tyres, &p.weight, &p.compound, &p.pressure, &p.engineCondition, &p.gearboxCondition, &p.chassisCondition, &used) >= 15 && used > 0)
                    {
                        c.skin = rest.substr(used);
                        if(!carOf(c.skin).empty())
                            sState.cars.push_back(c);
                    }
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
        return !sSeries.empty();
    }

    void begin(const std::string& name, int opponents, int length, int difficulty)
    {
        forget();
        newSeason();
        sState.on = true;
        sState.name = name;
        sState.opponents = opponents;
        sState.length = length;
        sState.difficulty = difficulty;
        sState.money = 1000;
        sState.season = 1;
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
        fprintf(f, "high %d %d %d %d %d %d %d\nsponsor %d %f %s\ninuse %d\n", h.events, h.wins, h.heats, h.poles, h.series, h.earned, h.bestSeason,
            sState.sponsorEvents, sState.appeal, sState.sponsor.c_str(), sState.car);
        for(size_t i = 0; i < sState.cars.size(); ++i)
        {
            const OwnCar& c = sState.cars[i];
            const DirtData::Parts& p = c.parts;
            fprintf(f, "car %d %d %d %d %d %d %d %d %d %d %d %d %f %f %f %s\n", c.price, p.engine, p.performance, p.exhaust, p.carburetor, p.gearbox, p.brakes,
                p.suspension, p.tyres, p.weight, p.compound, p.pressure, p.engineCondition, p.gearboxCondition, p.chassisCondition, c.skin.c_str());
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

    int repairCost(const OwnCar& car, Wear what)
    {
        const DirtData::Settings& s = carFile(car.skin);
        const DirtData::Parts& p = car.parts;
        const float condition = what == EngineWear ? p.engineCondition : what == GearboxWear ? p.gearboxCondition : p.chassisCondition;
        if(condition >= 0.999f)
            return 0;
        const std::string key = what == EngineWear ? "engine repair" : what == GearboxWear ? "gearbox repair" : "chassis repair";
        const std::vector<float> all = s.numbers("repairs", key);
        const int level = what == EngineWear ? p.engine : what == GearboxWear ? p.gearbox : 0;
        const float whole = all.empty() ? s.number("repairs", key, 300.0f) : all[std::min<size_t>(level, all.size() - 1)];
        return std::max(1, static_cast<int>(whole * std::min(0.1f, 1.0f - condition) + 0.5f));
    }

    bool repair(OwnCar& car, Wear what)
    {
        const int cost = repairCost(car, what);
        if(cost <= 0 || cost > sState.money)
            return false;
        sState.money -= cost;
        DirtData::Parts& p = car.parts;
        float& condition = what == EngineWear ? p.engineCondition : what == GearboxWear ? p.gearboxCondition : p.chassisCondition;
        condition = std::min(1.0f, condition + 0.1f);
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

    bool hasNext(int which) { return sSeries[which].next < static_cast<int>(sSeries[which].events.size()); }

    std::string barred(int which)
    {
        if(sState.car < 0)
            return "You need a car in order to be able to enter an event";
        const OwnCar& car = sState.cars[sState.car];
        if(classOfCar(car) != sSeries[which].cls)
            return "Your current car is of the incorrect class for this event";
        if(std::min(std::min(car.parts.engineCondition, car.parts.gearboxCondition), car.parts.chassisCondition) < 0.2f)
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
        std::fill(sMeeting.repaired, sMeeting.repaired + 3, false);
        DirtData::setWetness(random(0.1f, 0.9f));
    }

    void skip(int which)
    {
        until(sSeries[which].events[sSeries[which].next].day, -1);
        save();
    }

    int lapsOf(int laps)
    {
        return std::max(1, static_cast<int>(ceilf(laps * (sState.length + 1) * 0.25f)));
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
            r.skill = abilityOf(in[i]) * strength();
            rivals.push_back(r);
        }
    }

    void qualified(float lap)
    {
        const Series& s = sSeries[sMeeting.series];
        const Event& e = s.events[sMeeting.event];
        const Pace pace = paceOf(e.track, s.cls);
        const Shape& form = shape();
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
            sHeatResults.assign(sMeeting.heats.size(), std::vector<int>());
            for(size_t h = 0; h < sMeeting.heats.size(); ++h)
            {
                if(static_cast<int>(h) == sMeeting.heat)
                    sHeatResults[h] = order;
                else
                    runWithout(sMeeting.heats[h], lapsOf(e.heatLaps), sHeatResults[h]);
                for(size_t i = 0; i < sHeatResults[h].size(); ++i)
                    score(sHeatResults[h][i], std::max(s.heatMost - s.heatStep * static_cast<int>(i), s.heatLeast));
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
            order.erase(std::find(order.begin(), order.end(), -1));
            order.push_back(-1);
            raced(order);
        }
    }

    void leave()
    {
        sMeeting.on = false;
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
        newSeason();
        save();
    }

    // How fast a car wears is not known from the original, so this is a guess: some tenths of a percent a lap, and more for
    // knocks. As there, nothing in the first of the three difficulties, and half in the second.
    void wear(int laps, float hits)
    {
        if(sState.car < 0 || sState.difficulty == 0)
            return;
        const float much = sState.difficulty == 1 ? 0.5f : 1.0f;
        DirtData::Parts& p = sState.cars[sState.car].parts;
        const DirtData::Settings& s = carFile(sState.cars[sState.car].skin);
        const std::vector<float> engine = s.numbers("upgrades", "engine damage resistances"), gearbox = s.numbers("upgrades", "gearbox damage resistances");
        const float strong = p.engine > 0 && !engine.empty() ? engine[std::min<size_t>(p.engine, engine.size()) - 1] : 1.0f;
        const float box = p.gearbox > 0 && !gearbox.empty() ? gearbox[std::min<size_t>(p.gearbox, gearbox.size()) - 1] : 1.0f;
        p.engineCondition = std::max(0.05f, p.engineCondition - much * laps * 0.004f / std::max(strong, 0.5f));
        p.gearboxCondition = std::max(0.05f, p.gearboxCondition - much * laps * 0.003f / std::max(box, 0.5f));
        p.chassisCondition = std::max(0.05f, p.chassisCondition - much * std::min(hits * 0.0004f, 0.3f));
    }
}
