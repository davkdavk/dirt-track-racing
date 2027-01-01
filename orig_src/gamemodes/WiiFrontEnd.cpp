#if defined(WII_NATIVE_ASSET_PIPELINE)

#include "WiiFrontEnd.h"
#include "../gamelogic/Formation.h"
#include "../gamelogic/Damage.h"
#include "../gamelogic/DirtCareer.h"
#include <functional>
#include "../../wii_stubs/WiiFiles.h"
#include "../../wii_stubs/DirtData.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../WiiDebugLog.h"
#include "../loaders/DE2Loader.h"
#include "../loaders/PFLoader.h"
#include "../mesh/StaticMeshProcesser.h"
#include "../physics/PhysicsVehicle.h"
#include "../tools/Conversions.h"
#include "../tools/Tools.h"

#include "OGRE/WiiGXRenderer.h"
#include "WiiInput.h"
#include "WiiSound.h"
#include "WiiUI.h"
#if defined(POWERSLIDE_ONLINE)
#include "../gamelogic/RacingGridGeneration.h"
#include "../multiplayer/MultiplayerControllerMaster.h"
#include "../multiplayer/MultiplayerControllerSlave.h"
#endif
// Shown under the title, so that there is no doubt which one is running. Goes up with every one handed out.
#if defined(PC)
#define VERSION "PC TEST 7"
#elif defined(X360)
#define VERSION "TEST 11"
#else
#define VERSION "BUILD 10"
#endif
#if defined(X360)
#include "../../x360/xenos_video.h"
#endif
#if defined(PC)
#include "../../pc/pc.h"
#define PICK "ENTER: PICK"
#define GO_BACK "ESC: BACK"
#define TO_QUIT "PRESS ENTER TO QUIT"
#define WHERE_1 "Copy these from the PC game into the folder dtr1, beside this program:"
#define WHERE_2 "The game files are not complete."
#elif defined(X360)
#include <xsdk/xam.h>
#define PICK "A: PICK"
#define GO_BACK "B: BACK"
#define TO_QUIT "PRESS A TO QUIT"
#define WHERE_1 "Copy these from the PC game into a folder named dtr1, beside default.xex:"
#define WHERE_2 "The game files are not complete."
#else
#define PICK "A OR 2: PICK"
#define GO_BACK "B OR 1: BACK"
#define TO_QUIT "PRESS A, 2 OR HOME TO QUIT"
#define WHERE_1 "Copy these from the PC game to dirttrack/dtr1 on the SD card:"
#define WHERE_2 "The game files on the SD card are not complete."
#endif

namespace WiiFrontEnd
{
    namespace
    {
        using namespace WiiUI;

        std::string settingsFile() { return std::string("sd:/dirttrack/") + WiiFiles::prefix() + "wii_settings.txt"; }
        std::string progressFile() { return std::string("sd:/dirttrack/") + WiiFiles::prefix() + "wii_progress.txt"; }
        const char* const kPictures[WiiFiles::kGames] = {"misc/loading/background.tga", "misc/loading/load_screen_stock.tga",
            "misc/loading/background1.tga"};
        const char* const kGameTitles[WiiFiles::kGames] = {"DIRT TRACK RACING", "DIRT TRACK RACING 2", "LEADFOOT"};
        // A TV may hide the outer 5% of the picture.
        const float kLeft = 34.0f, kRight = 606.0f, kTop = 28.0f;

        void fitText(Font font, float x, float y, float size, float room, const std::string& value, u32 colour, Align align = Left)
        {
            const float wide = textWidth(font, value, size);
            float fitted = wide > room ? size * room / wide : size;
            while(fitted > 5.0f && textWidth(font, value, fitted) > room)
                fitted *= 0.96f;
            text(font, x, y + (size - fitted) / 2, fitted, value, colour, align);
        }

#include "WiiLook.inl"

        Action sAction = Nothing;

        // A race over the network: its menu does not stop it, and it is over when everybody has finished.
        struct OnlineState { bool menu, done, over; float time; int position, cars; };
        OnlineState sOnline = {};
        GameMode sMode = ModeRaceSingle;

        // Lets the game be driven by a script when testing: one letter per
        // press (u d l r a b p), '.' waits half a second.
        std::string sScript;
        size_t sScriptPos = 0;
        int sScriptWait = 0;

        // During a race the race code has already read the controllers.
        WiiInput::Controls readControls(bool scan = true)
        {
            if(scan)
                WiiInput::Update();
            WiiInput::Controls c = WiiInput::getControls();
            if(sScriptPos < sScript.size() && ++sScriptWait >= 30)
            {
                sScriptWait = 0;
                switch(sScript[sScriptPos++])
                {
                case 'u': c.up = true; break;
                case 'd': c.down = true; break;
                case 'l': c.left = true; break;
                case 'r': c.right = true; break;
                case 'a': c.accept = true; break;
                case 'b': c.back = true; break;
                case 'p': c.pause = true; break;
                }
            }
            return c;
        }

        void beginScreen()
        {
            WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
            gx.setSceneShift(0.0f);
            gx.setFramePresentEnabled(true);
            gx.beginFrame();
            WiiUI::begin();
            look(0);
        }

        void endScreen()
        {
            WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
            gx.endFrame();
            gx.setFramePresentEnabled(false);
        }

        std::string lower(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), ::tolower);
            return s;
        }

        // Smaller if it would be wider than the room there is.
        std::string upper(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), ::toupper);
            return s;
        }

        // The fonts have no more than ASCII.
        std::string plain(const std::string& s)
        {
            std::string out;
            for(size_t i = 0; i < s.size(); ++i)
            {
                const unsigned char c = s[i];
                if((c & 0xC0) != 0x80)// one sign for a letter of several bytes
                    out += c >= 32 && c < 127 ? static_cast<char>(c) : '?';
            }
            return out;
        }

        std::string number(size_t n) { return Conversions::DMToString(n); }

        // m:ss.hh
        std::string clock(float seconds)
        {
            if(seconds <= 0.0f)
                return "--";
            char text[32];
            const unsigned int hundredths = static_cast<unsigned int>(seconds * 100.0f);
            snprintf(text, sizeof(text), "%u:%02u.%02u", hundredths / 6000, hundredths / 100 % 60, hundredths % 100);
            return text;
        }

        size_t trackCount() { return DirtData::tracks().size(); }
        const std::string& trackName(int index) { return DirtData::tracks()[index].folder; }

        int trackIndex(const std::string& name)
        {
            for(size_t i = 0; i < trackCount(); ++i)
                if(DirtData::tracks()[i].folder == lower(name))
                    return static_cast<int>(i);
            return 0;
        }

        std::string trackTitle(const GameState&, int index) { return upper(DirtData::tracks()[index].title); }

        const DirtData::Skin* skinOf(const std::string& driver)
        {
            const std::vector<DirtData::Skin>& all = DirtData::skins();
            for(size_t i = 0; i < all.size(); ++i)
                if(all[i].folder == lower(driver))
                    return &all[i];
            return NULL;
        }

        const DirtData::Car* carOf(const std::string& driver)
        {
            const DirtData::Skin* skin = skinOf(driver);
            const std::vector<DirtData::Car>& all = DirtData::cars();
            for(size_t i = 0; skin && i < all.size(); ++i)
                if(all[i].folder == skin->car)
                    return &all[i];
            return NULL;
        }

        const char* const kLevels[] = {"NOVICE", "ADVANCED", "EXPERT", "INSANE"};

        std::string carTitle(const GameState&, const std::string& driver)
        {
            const DirtData::Car* car = carOf(driver);
            return car ? upper(car->title) : "";
        }

        std::string driverTitle(const std::string& driver)
        {
            const DirtData::Skin* skin = skinOf(driver);
            return upper(skin ? skin->title : driver);
        }

        // The championship level at which the original opens a driver, car or track.
        int levelNeeded(const GameState& gs, const std::string& name)
        {
            return gs.getSTRPowerslide().getIntValue(name + " parameters", "difficulty available", 0);
        }

        int driverLevel(const GameState& gs, const std::string& driver)
        {
            return std::max(levelNeeded(gs, driver), levelNeeded(gs, gs.getSTRPowerslide().getCarFromCharacter(driver)));
        }

        std::vector<std::string> championshipTracks(const GameState& gs, int level)
        {
            std::vector<std::string> tracks = gs.getSTRPowerslide().getArrayValue("", "available tracks");
            tracks.resize(std::min(tracks.size(), Championship::getTracksCount(static_cast<AIStrength>(level))));
            return tracks;
        }

        // Its paint, as the picture that is wrapped round the car.
        Image* driverPicture(const GameState&, const std::string& driver)
        {
            const DirtData::Skin* skin = skinOf(driver);
            return skin ? load("cars/" + skin->car + "/textures/default/" + skin->folder + "/texture_m_1.tex") : NULL;
        }

        // ---- the car on the menu ----

        // The model, with its corners one after the other. It is put on the screen here, with the far side drawn first.
        struct MenuCar
        {
            std::string name;
            std::vector<Ogre::Vector3> corners, normals, texels;
        };
        MenuCar sMenuCar;
        const float sMenuSide = 1.0f;// which side of a triangle is the outside

        void loadMenuCar(const GameState& gs, const std::string& car)
        {
            MenuCar& m = sMenuCar;
            m.name = car;
            m.corners.clear();
            m.normals.clear();
            m.texels.clear();
            Ogre::DataStreamPtr file = gs.getPFLoaderData().getFile("data/cars/" + car, "car.de2");
            std::vector<MSHData> parts;
            if(!file.get() || !file->isReadable() || !DE2Loader().load(parts, file, false) || parts.size() < 5)
                return;
            // The wheels are the four that are alike. The Firebird has a scrap of its body before them.
            size_t wheels = 0;
            if(parts.size() > 5 && parts[0].triCount != parts[1].triCount && parts[1].triCount == parts[2].triCount &&
               parts[2].triCount == parts[3].triCount && parts[3].triCount == parts[4].triCount)
                wheels = 1;
            // They are modelled round their own middles, and the original's select screen hangs them this far under the
            // places that the settings give.
            DirtData::Settings own, all, about;
            DirtData::settings("data/cars/" + car + "/data/default/params.str", own);
            DirtData::settings("data/global_cars/params.str", all);
            DirtData::settings("data/cars/" + car + "/car.str", about);
            const float under = 0.65f + about.number("", "visual height adjust", 0.0f);
            const bool clear = parts.size() > wheels + 5;
            for(size_t q = 0; q < parts.size(); ++q)
            {
                if(clear && q == wheels + 4)
                    continue;// clear plastic
                Ogre::Vector3 at = Ogre::Vector3::ZERO;
                if(q >= wheels && q < wheels + 4)
                {
                    const size_t wheel = q - wheels;
                    const char* const key = wheel < 2 ? "wheelbase front" : "wheelbase back";
                    std::vector<float> base = own.numbers("", key);
                    if(base.size() != 3)
                        base = all.numbers("", key);
                    if(base.size() == 3)
                        at = Ogre::Vector3(wheel % 2 ? base[0] : -base[0], base[1] - under, -base[2]);
                }
                for(size_t v = 0; v < parts[q].plainVertices.size(); ++v)
                {
                    m.corners.push_back(parts[q].plainVertices[v] + at);
                    m.normals.push_back(parts[q].plainNormals[v]);
                    m.texels.push_back(parts[q].plainTexCoords[v]);
                }
            }
        }

        void drawMenuCar(const GameState& gs, const std::string& driver, Image* paint, float x, float y, float w, float h)
        {
            const DirtData::Skin* skin = skinOf(driver);
            if(!skin || !paint)
                return;
            if(sMenuCar.name != skin->car)
                loadMenuCar(gs, skin->car);
            const MenuCar& m = sMenuCar;
            const size_t count = m.corners.size() / 3;
            static float sTurn = 0.6f;
            sTurn += 0.012f;
            const float s = sinf(sTurn), c = cosf(sTurn), tiltS = 0.27f, tiltC = 0.963f, away = 34.0f;
            const float zoom = std::min(w * 1.42f, h * 2.4f), nearest = 18.0f, furthest = 54.0f;
            std::vector<Ogre::Vector3> seen(count * 3);
            const auto turned = [&](const Ogre::Vector3& p)
            {
                const float px = p.x * c + p.z * s, pz = p.z * c - p.x * s;
                return Ogre::Vector3(px, p.y * tiltC + pz * tiltS, pz * tiltC - p.y * tiltS);
            };
            for(size_t i = 0; i < seen.size(); ++i)
                seen[i] = turned(m.corners[i]);
            static std::vector<float> sPoints;
            static std::vector<u32> sColours;
            sPoints.clear();
            sColours.clear();
            for(size_t t = 0; t < count; ++t)
            {
                const Ogre::Vector3 normal = turned(m.normals[t * 3]) * sMenuSide;
                const Ogre::Vector3 from(seen[t * 3].x, seen[t * 3].y, seen[t * 3].z + away);
                if(normal.dotProduct(from) >= 0.0f)
                    continue;
                const float lit = std::min(0.62f + 0.42f * std::max(normal.dotProduct(Ogre::Vector3(-0.4f, 0.75f, -0.53f)), 0.0f), 1.0f);
                const u32 grey = static_cast<u32>(lit * 255.0f), colour = (grey << 24) | (grey << 16) | (grey << 8) | 255u;
                for(size_t k = t * 3; k < t * 3 + 3; ++k)
                {
                    const float over = 1.0f / (seen[k].z + away), near = zoom * over;
                    const float depth = (over - 1.0f / furthest) / (1.0f / nearest - 1.0f / furthest);
                    sPoints.push_back(x + w * 0.5f + seen[k].x * near);
                    sPoints.push_back(y + h * 0.52f - seen[k].y * near);
                    sPoints.push_back(std::min(std::max(depth, 0.0f), 1.0f));
                    sPoints.push_back(m.texels[k].x);
                    sPoints.push_back(m.texels[k].y);
                    sColours.push_back(colour);
                }
            }
            if(!sColours.empty())
                solid(paint, &sPoints[0], &sColours[0], static_cast<int>(sColours.size()));
        }

        float recordTime(const GameState& gs, const std::string& track)
        {
            const std::vector<std::string> times = gs.getSTRHiscores().getArrayValue(track + " parameters", "lap times");
            return times.empty() ? 0.0f : static_cast<float>(atof(times[0].c_str()));
        }

        struct Choice
        {
            int track, driver, level, opponents, laps, gears, units;
            int champLevel, champDriver;
            int wet, flags, mirror, damage, handling;// wet from 0 to 10, and the last two from 0 to 2
        };
        // In tenths, and the words that the games have for it.
        std::string wetnessName(int wet) { return number(wet * 10) + "% " + (wet * 0.1f < 0.25f ? "VERY DRY" : wet * 0.1f < 0.5f ? "DRY" : wet * 0.1f < 0.75f ? "TACKY" : "WET"); }
        Choice sChoice;

        // The championship under way. Its races and points are in GameState's Championship.
        struct Running
        {
            bool on;
            int level, opponents;
            std::string driver;
        };
        Running sRunning = {false, 0, 0, ""};

        void saveChoice(const Choice& c, const std::vector<std::string>& drivers)
        {
            FILE* f = fopen(settingsFile().c_str(), "wb");
            if(!f)
                return;
            fprintf(f, "%s\n%s\n%d %d %d %d %d\n", trackName(c.track).c_str(), drivers[c.driver].c_str(), c.level, c.opponents, c.laps, c.gears, c.units);
            fprintf(f, "%d %s\n", c.champLevel, drivers[c.champDriver].c_str());
#if defined(X360)
            fprintf(f, "antialiasing %d\nshadows %d\n", XenosVideo::antialiasing(), XenosVideo::realShadows() ? 1 : 0);
#else
            fprintf(f, "antialiasing %d\n", WiiGX::Renderer::smooth() ? 1 : 0);
#endif
            fprintf(f, "wetness %d flags %d mirror %d\n", c.wet, c.flags, c.mirror);
            fprintf(f, "damage %d handling %d\n", c.damage, c.handling);
            fclose(f);
        }

        void loadChoice(Choice& c, const std::vector<std::string>& drivers)
        {
            FILE* f = fopen(settingsFile().c_str(), "rb");
            if(!f)
                return;
            char track[64] = "", driver[64] = "";
            int v[5];
            if(fgets(track, sizeof(track), f) && fgets(driver, sizeof(driver), f) &&
               fscanf(f, "%d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5)
            {
                track[strcspn(track, "\r\n")] = 0;
                driver[strcspn(driver, "\r\n")] = 0;
                c.track = trackIndex(track);
                for(size_t i = 0; i < drivers.size(); ++i)
                    if(lower(drivers[i]) == lower(driver))
                        c.driver = static_cast<int>(i);
                c.level = std::min(std::max(v[0], 0), 3);
                c.opponents = std::min(std::max(v[1], 3), 15);
                c.laps = std::min(std::max(v[2], 1), 50);
                c.gears = v[3] ? 1 : 0;
                c.units = v[4] ? 1 : 0;
                // Not in files from before there were championships.
                if(fscanf(f, "%d %63[^\r\n]", &v[0], driver) == 2)
                {
                    c.champLevel = std::min(std::max(v[0], 0), 3);
                    for(size_t i = 0; i < drivers.size(); ++i)
                        if(lower(drivers[i]) == lower(driver))
                            c.champDriver = static_cast<int>(i);
                }
#if defined(X360)
                if(fscanf(f, " antialiasing %d", &v[0]) == 1)
                    XenosVideo::setAntialiasing(v[0]);
                if(fscanf(f, " shadows %d", &v[0]) == 1)
                    XenosVideo::setRealShadows(v[0] != 0);
#else
                if(fscanf(f, " antialiasing %d", &v[0]) == 1)
                    WiiGX::Renderer::setSmooth(v[0] != 0);
#endif
                if(fscanf(f, " wetness %d flags %d mirror %d", &v[0], &v[1], &v[2]) == 3)
                {
                    c.wet = std::min(std::max(v[0], 0), 10);
                    c.flags = v[1] ? 1 : 0;
                    c.mirror = v[2] ? 1 : 0;
                }
                if(fscanf(f, " damage %d handling %d", &v[0], &v[1]) == 2)
                {
                    c.damage = std::min(std::max(v[0], 0), 2);
                    c.handling = std::min(std::max(v[1], 0), 2);
                }
            }
            fclose(f);
        }

        void loadProgress(GameState& gs)
        {
            FILE* f = fopen(progressFile().c_str(), "rb");
            if(!f)
                return;
            // Whatever was won with the PC game, as read from player.str, counts too.
            STRPlayerSettings::PlayerData& player = gs.getPlayerData();
            int level = 0, count = 0, on = 0;
            char driver[64] = "";
            bool ok = fscanf(f, " level %d fruit %d", &level, &count) == 2;
            if(ok && level > player.level)
                player.level = static_cast<AIStrength>(std::min(level, 3));
            for(int i = 0; ok && i < count; ++i)
            {
                int won = 0;
                ok = fscanf(f, "%d", &won) == 1;
                if(ok && won && i < static_cast<int>(player.fruit.size()))
                    player.fruit[i] = true;
            }
            Running r = sRunning;
            if(ok && fscanf(f, " championship %d %d %d %63s", &on, &r.level, &r.opponents, driver) == 4 && on)
            {
                r.on = gs.getChampionship().read(f) && r.level >= 0 && r.level <= 3 &&
                    gs.getChampionship().getCurrentTrack() < Championship::getTracksCount(static_cast<AIStrength>(r.level));
                r.opponents = std::min(std::max(r.opponents, 3), 15);
                r.driver = driver;
                sRunning = r;
            }
            fclose(f);
            WiiDebugLog("[PROGRESS] level=%d championship=%d race=%u\n", static_cast<int>(player.level), sRunning.on ? 1 : 0,
                static_cast<unsigned int>(sRunning.on ? gs.getChampionship().getCurrentTrack() + 1 : 0));
        }

        int cycle(int value, int by, int low, int high)
        {
            value += by;
            return value < low ? high : value > high ? low : value;
        }

        // ---- race display ----

        // The first game's race display: all of it is in one picture of 256 x 256.
        Image* sDisplay = NULL;
        // The second game has three, and a file that says where everything goes.
        Image* sPanels[3] = {NULL, NULL, NULL};
        DirtData::Settings sLayout;
        bool sDashReady = false;
        std::string sMessage;
        float sMessageLeft = 0.0f;
        int sPauseRow = 0;
        std::vector<std::string> sKnownDrivers;// as the settings know them
        int sLightStage = 0;
        bool sRolled = false;
        int sPosition = 1;
        int sFinishFrames = 0;
        Ogre::Vector3 sLastVelocity;
        int sHitWait = 0;

        void loadDash(const GameState&)
        {
            sDisplay = sPanels[0] = sPanels[1] = sPanels[2] = NULL;
            if(WiiFiles::game() == 1)
            {
                for(int i = 0; i < 3; ++i)
                    sPanels[i] = load("deii/hud" + number(i + 1) + "_english_m_1.tex");
                sLayout = DirtData::Settings();
                DirtData::settings("data/deii/hud_english.str", sLayout);
            }
            else
                sDisplay = load(WiiFiles::game() == 2 ? "deii/race_info_english_m_1.tex" : "deii/race_info_m_1.tex");
            sDashReady = true;
        }

        const float kZoom = 1.5f;// dots on the screen for one in the picture

        void displayPart(float x, float y, float u, float v, float w, float h, float zoom = kZoom, u32 colour = 0xFFFFFFFF)
        {
            part(sDisplay, x, y, w * zoom, h * zoom, u / 256.0f, v / 256.0f, (u + w) / 256.0f, (v + h) / 256.0f, colour);
        }

        const u32 kInk = 0x0C0D18FF;

        // Every number from 00 to 99 is a piece of its own, 17 x 11 with room round the figures.
        void cell(float x, float y, unsigned int n, u32 colour)
        {
            n %= 100u;
            displayPart(x, y, 2.0f + (n % 10u) * 19.0f, 4.0f + (n / 10u) * 13.0f, 17.0f, 8.0f, kZoom, colour);
        }

        // The words stand on their ends in the picture, and read upwards.
        void word(float x, float y, float u, float v, float w, float h)
        {
            const float right = x + h * kZoom, bottom = y + w * kZoom;
            const float xy[8] = {x, y, right, y, right, bottom, x, bottom};
            const float a = u / 256.0f, b = v / 256.0f, c = (u + w) / 256.0f, d = (v + h) / 256.0f;
            const float uv[8] = {a, d, a, b, c, b, c, d};
            quad(sDisplay, xy, uv);
        }

        void drawTime(float x, float y, float seconds, u32 colour)
        {
            const unsigned int hundredths = static_cast<unsigned int>(std::max(seconds, 0.0f) * 100.0f);
            const float step = 18.0f * kZoom;
            cell(x, y, hundredths / 6000u, colour);
            cell(x + step, y, hundredths / 100u % 60u, colour);
            cell(x + step * 2.0f, y, hundredths % 100u, colour);
            for(int i = 1; i < 3; ++i)
                for(int dot = 0; dot < 2; ++dot)
                    rect(x + step * i - 1.2f * kZoom, y + (2.0f + dot * 3.0f) * kZoom, 1.4f, 1.4f, colour);
        }

        // The laps that are done, for the list of times, and how the last one compares with the best before it.
        std::vector<float> sLapTimes;
        float sSplit = 0.0f;

        void watchLaps(const LapUtils& lap)
        {
            const size_t done = lap.getCurrentLap() > 1 ? lap.getCurrentLap() - 1 : 0;
            if(done <= sLapTimes.size() || lap.getLastLapTime() <= 0.0f)
                return;
            float best = 0.0f;
            for(size_t i = 0; i < sLapTimes.size(); ++i)
                if(sLapTimes[i] > 0.0f && (best <= 0.0f || sLapTimes[i] < best))
                    best = sLapTimes[i];
            sSplit = best > 0.0f ? lap.getLastLapTime() - best : 0.0f;
            sLapTimes.resize(done, 0.0f);
            sLapTimes.back() = lap.getLastLapTime();
        }

        // ---- the second game's ----

        float layout(const char* panel, const std::string& name) { return sLayout.number(panel, name, 0.0f); }

        // The file is for a screen of 1280 x 960. Half as large again as the original's at 640 x 480, to read on a TV.
        const float kPanel = 0.75f;

        // One of its panels at its own place, kept clear of the edges that a TV hides. Gives the corner.
        void panel(const char* name, int picture, float& x, float& y)
        {
            x = layout(name, "x") * kPanel;
            y = layout(name, "y") * kPanel;
            x = x < 0.0f ? x + 640.0f - 26.0f : x + 26.0f;
            y = y < 0.0f ? y + 480.0f - 20.0f : y + 12.0f;
            const float u = layout(name, "UnderlayU"), v = layout(name, "UnderlayV"), w = layout(name, "UnderlayW"), h = layout(name, "UnderlayH");
            part(sPanels[picture], x, y, w * kPanel, h * kPanel, u / 256.0f, v / 256.0f, (u + w) / 256.0f, (v + h) / 256.0f);
        }

        std::string panelClock(float seconds)
        {
            const unsigned int hundredths = static_cast<unsigned int>(std::max(seconds, 0.0f) * 100.0f);
            char value[24];
            snprintf(value, sizeof(value), "%02u:%02u:%02u", hundredths / 6000u, hundredths / 100u % 60u, hundredths % 100u);
            return value;
        }

        std::string twoFigures(size_t n) { return (n < 10 ? "0" : "") + number(n); }

        // The car from above, and what is broken of it in red.
        void drawDamagePanel(const PhysicsVehicle& vehicle)
        {
            Damage::Condition c;
            if(!Damage::condition(vehicle, c))
                return;
            float x, y;
            panel("Damage", 0, x, y);
            const struct { const char* name; float whole; } kParts[] = {{"FLWheel", c.body[3]}, {"FRWheel", c.body[0]}, {"BLWheel", c.body[4]},
                {"BRWheel", std::min(c.body[7], c.side[3])}, {"Engine", c.engine}, {"GearBox", c.gearbox}, {"FrontFL", c.body[2]}, {"Front", c.side[0]},
                {"FrontFR", c.body[1]}, {"Left", c.side[1]}, {"Right", c.side[2]}, {"Rear", c.side[3]}};
            for(size_t i = 0; i < sizeof(kParts) / sizeof(kParts[0]); ++i)
            {
                const std::string n = kParts[i].name;
                const u32 clear = static_cast<u32>((1.0f - kParts[i].whole) * 255.0f);
                const float u = layout("Damage", n + "U"), v = layout("Damage", n + "V"), w = layout("Damage", n + "W"), h = layout("Damage", n + "H");
                if(clear)
                    part(sPanels[1], x + layout("Damage", n + "X") * kPanel, y + layout("Damage", n + "Y") * kPanel, w * kPanel, h * kPanel,
                        u / 256.0f, v / 256.0f, (u + w) / 256.0f, (v + h) / 256.0f, 0xFFFFFF00 | clear);
            }
        }

        // In the first game it is four bars round two, from green to red.
        void drawDamageBars(const PhysicsVehicle& vehicle)
        {
            Damage::Condition c;
            if(!Damage::condition(vehicle, c))
                return;
            const auto bar = [](float x, float y, float w, float h, float whole)
            {
                const u32 good = static_cast<u32>(whole * 255.0f);
                rect(kRight + (x - 632.0f) * kZoom, 176.0f + (y - 118.0f) * kZoom, w * kZoom, h * kZoom, (255u - good) << 24 | good << 16 | 0xBF);
            };
            bar(610, 118, 20, 2, c.side[0]);
            bar(608, 120, 2, 40, c.side[1]);
            bar(630, 120, 2, 40, c.side[2]);
            bar(610, 160, 20, 2, c.side[3]);
            bar(616, 122, 8, 12, c.engine);
            bar(618, 136, 4, 6, c.gearbox);
        }

        void drawPanels(const GameState& gs, const PhysicsVehicle& vehicle, int position, int cars, bool trial)
        {
            const LapUtils& lap = gs.getPlayerCar().getLapUtils();
            const size_t laps = gs.getLapsCount(), onLap = std::max<size_t>(lap.getCurrentLap(), 1);
            const u32 live = 0xF7A21CFF;
            const float k = kPanel;
            float x, y;
            lean(0.2f);
            squeeze(640.0f);
            panel("Laps", 0, x, y);
            text(Big, x + 42.0f * k, y + 37.0f * k, 24.0f * k, twoFigures(trial ? onLap : std::min(onLap, laps)), live, Center);
            if(!trial)
            {
                text(Big, x + 104.0f * k, y + 37.0f * k, 24.0f * k, twoFigures(laps), kWhite, Center);
                panel("Position", 0, x, y);
                const int at = std::min(std::max(position, 1), 16);
                const std::string figure = number(at);
                const float size = 24.0f * k, wide = textWidth(Big, figure, size), left = x + (34.0f + (at < 10 ? 8.0f : 0.0f)) * k;
                text(Big, left, y + 36.0f * k, size, figure, live);
                text(Big, left + wide + 2.0f * k, y + 45.0f * k, 15.0f * k, at == 1 ? "ST" : at == 2 ? "ND" : at == 3 ? "RD" : "TH", live);
                text(Big, x + 124.0f * k, y + 36.0f * k, size, twoFigures(cars), kWhite, Center);
            }
            if(!trial)
                drawDamagePanel(vehicle);
            squeeze(0.0f);
            panel("LapTimes", 2, x, y);
            const size_t from = sLapTimes.size() > 3 ? sLapTimes.size() - 3 : 0;
            for(size_t row = 0; row < 3; ++row)
                text(Big, x + 9.0f * k, y + (29.0f + 23.0f * row) * k, 20.0f * k, panelClock(from + row < sLapTimes.size() ? sLapTimes[from + row] : 0.0f), kWhite);
            text(Big, x + 9.0f * k, y + 99.0f * k, 20.0f * k,
                panelClock(!gs.getRaceStarted() ? 0.0f : gs.getRaceFinished() ? lap.getLastLapTime() : lap.getLapTime()), live);
            panel("SplitTime", 0, x, y);
            text(Big, x + 9.0f * k, y + 29.0f * k, 20.0f * k, (sSplit < 0.0f ? "-" : sSplit > 0.0f ? "+" : "") + panelClock(fabsf(sSplit)), live);

            panel("Tacho", 1, x, y);
            const PSCarEngine& engine = vehicle.getCarEngine();
            // It starts straight down and goes round to the right, a little past the top.
            const float turn = (180.0f + 250.0f * std::min(std::max(engine.getEngineRPM() / 8000.0f, 0.0f), 1.0f)) * 0.0174533f;
            const float dx = sinf(turn), dy = -cosf(turn), cx = x + 83.0f * k, cy = y + 81.0f * k, tip = 61.0f * k, half = 2.5f * k;
            const float xy[8] = {cx + dx * tip + dy * half, cy + dy * tip - dx * half, cx + dx * tip - dy * half, cy + dy * tip + dx * half,
                cx - dy * half, cy + dx * half, cx + dy * half, cy - dx * half};
            const float a = 0.0f, b = 194.0f / 256.0f, c = 5.0f / 256.0f, d = 255.0f / 256.0f;
            const float uv[8] = {a, b, c, b, c, d, a, d};
            quad(sPanels[1], xy, uv);
            const int gear = engine.getCurrentGear();
            text(Big, x + 124.0f * k, y + 106.0f * k, 19.0f * k, gear < 0 ? "R" : gear == 0 ? "N" : number(gear), kWhite, Center);
            lean(0.0f);
            unsqueeze();
        }

        // LAPS and POS.: a name, the first number in a frame that stands out to the left, and the second in a box of colour.
        void numbersPanel(float y, u32 colour, bool place, int first, size_t second, bool leadfoot)
        {
            const float z = kZoom, x = kRight - 28.0f * z;
            rect(x, y, 28.0f * z, 20.5f * z, colour);
            if(place)
                word(x + 2.0f * z, y + 0.8f * z, leadfoot ? 241 : 240, leadfoot ? 102 : 107, leadfoot ? 5 : 7, leadfoot ? 17 : 20);
            else
                word(x + 2.0f * z, y + 0.8f * z, leadfoot ? 232 : 231, leadfoot ? 101 : 105, leadfoot ? 5 : 7, 21);
            rect(x + 1.0f * z, y + 7.0f * z, 26.0f * z, 12.5f * z, kInk);
            rect(x - 7.0f * z, y + 8.0f * z, 16.5f * z, 11.0f * z, colour);
            rect(x - 6.0f * z, y + 9.0f * z, 14.5f * z, 9.0f * z, kInk);
            rect(x + 11.5f * z, y + 9.0f * z, 15.0f * z, 9.0f * z, colour);
            const float line = y + 9.5f * z;
            if(place)
                displayPart(x - 7.5f * z, line, first <= 10 ? 192.0f : 211.0f, 4.0f + ((first - 1) % 10) * 13.0f, 17.0f, 8.0f, z, colour);
            else
                cell(x - 7.5f * z, line, static_cast<unsigned int>(first), colour);
            cell(x + 10.5f * z, line, static_cast<unsigned int>(second), kInk);
        }

        // Where everything is in the first game and in Leadfoot, half as large again so that it can be read on a TV.
        void drawDash(const GameState& gs, int position, int cars)
        {
            const PSPlayerCar& player = gs.getPlayerCar();
            const PhysicsVehicle* vehicle = player.getPhysicsVehicle();
            if(!sDashReady || !vehicle)
                return;
            const bool trial = sMode == ModeRaceTimetrial, leadfoot = WiiFiles::game() == 2;
            const LapUtils& lap = player.getLapUtils();
            watchLaps(lap);
            if(WiiFiles::game() == 1)
            {
                drawPanels(gs, *vehicle, position, cars, trial);
                return;
            }
            const u32 colour = leadfoot ? 0xB4C2DAFF : 0xFFC400FF, dark = 0x0C0D18E8;
            if(!trial)
                drawDamageBars(*vehicle);
            const float z = kZoom;

            // The last four laps, and this one in white.
            squeeze(0.0f);
            const float x = kLeft - 6.0f, wide = 55.0f * z;
            float y = kTop;
            rect(x, y, wide, 7.0f * z, colour);
            word(x + 33.0f * z, y + 0.6f * z, 250, leadfoot ? 115 : 94, leadfoot ? 5 : 6, 20);
            y += 7.0f * z;
            rect(x, y, wide, 52.0f * z, dark);
            for(size_t row = 0; row < 4; ++row)
            {
                const size_t from = sLapTimes.size() > 4 ? sLapTimes.size() - 4 : 0;
                drawTime(x + 1.0f * z, y + (2.5f + row * 9.6f) * z, from + row < sLapTimes.size() ? sLapTimes[from + row] : 0.0f, colour);
            }
            const bool finished = gs.getRaceFinished();
            drawTime(x + 1.0f * z, y + (2.5f + 4 * 9.6f) * z, !gs.getRaceStarted() ? 0.0f : finished ? lap.getLastLapTime() : lap.getLapTime(), kWhite);
            y += (52.0f + 7.0f) * z;
            rect(x, y, wide, 7.0f * z, colour);
            word(x + 9.0f * z, y + 0.6f * z, 250, leadfoot ? 10 : 3, leadfoot ? 5 : 6, leadfoot ? 45 : 44);
            y += 7.0f * z;
            rect(x, y, wide, 10.0f * z, dark);
            const u32 red = 0xE02418FF;
            if(sSplit != 0.0f)
            {
                rect(x + 1.0f * z, y + 4.6f * z, 3.0f * z, 0.9f * z, red);
                if(sSplit > 0.0f)
                    rect(x + 2.05f * z, y + 3.55f * z, 0.9f * z, 3.0f * z, red);
            }
            drawTime(x + 1.0f * z, y + 1.2f * z, fabsf(sSplit), red);

            squeeze(640.0f);
            const size_t laps = gs.getLapsCount(), onLap = std::max<size_t>(lap.getCurrentLap(), 1);
            numbersPanel(kTop, colour, false, static_cast<int>(trial ? onLap : std::min(onLap, laps)), trial ? onLap : laps, leadfoot);
            if(!trial)
                numbersPanel(kTop + 32.0f * z, colour, true, std::min(std::max(position, 1), 16), static_cast<size_t>(cars), leadfoot);

            // Seventeen marks round the dial, and the gear below. Marks that the needle has passed are darker.
            squeeze(0.0f);
            const float cx = kLeft + 30.0f * z, cy = 452.0f - 30.0f * z, reach = 27.0f * z;
            const float rpm = std::min(std::max(vehicle->getCarEngine().getEngineRPM() / 8000.0f, 0.0f), 1.0f);
            for(int i = 0; i <= 18; ++i)
            {
                // The nineteenth is the needle.
                const bool needle = i == 18;
                if(i == 17)
                    continue;
                const float part = needle ? rpm : i / 16.0f, turn = (-126.0f + 252.0f * part) * 0.0174533f;
                const float dx = sinf(turn), dy = -cosf(turn), from = needle ? 0.0f : reach - 1.6f * z, to = needle ? reach - 3.0f * z : reach + 1.6f * z;
                const float half = (needle ? 1.0f : 0.8f) * z;
                const float xy[8] = {cx + dx * to + dy * half, cy + dy * to - dx * half, cx + dx * to - dy * half, cy + dy * to + dx * half,
                    cx + dx * from - dy * half, cy + dy * from + dx * half, cx + dx * from + dy * half, cy + dy * from - dx * half};
                blot(xy, needle || part > rpm ? colour : leadfoot ? 0x5C6A84FF : 0x9A7A08FF);
            }
            const float gx = cx - 8.5f * z, gy = cy + 12.5f * z;
            rect(gx, gy, 17.0f * z, 17.5f * z, colour);
            word(gx + 0.5f * z, gy + 0.3f * z, 250, 73, leadfoot ? 5 : 6, 16);
            rect(gx + 1.0f * z, gy + 6.5f * z, 15.0f * z, 10.0f * z, kInk);
            const int gear = std::min(std::max(vehicle->getCarEngine().getCurrentGear(), -1), 4);
            if(leadfoot)// its picture has no gears
                text(Big, cx, gy + 8.0f * z, 6.5f * z, gear < 0 ? "R" : gear == 0 ? "N" : number(gear), colour, Center);
            else
                displayPart(gx, gy + 7.5f * z, 231.0f, 4.0f + (gear + 2) * 13.0f, 17.0f, 8.0f, z);

            // The large plates are for the end.
            unsqueeze();
            if(finished && !trial)
            {
                squeeze(320.0f);
                const int place = std::min(std::max(position, 1), 16) - 1;
                rect(320 - 98, 150 - 3, 196, 66 + 6, colour);
                displayPart(320 - 95, 150, (place % 4) * 64.0f + 1.0f, 167.0f + (place / 4) * 22.0f + 1.0f, 62.0f, 20.0f, 190.0f / 62.0f);
                unsqueeze();
            }
        }

        void drawTrialTimes(const GameState& gs)
        {
            rect(kLeft - 6, kTop - 6, 186, 52, 0x000000C8);//dark enough for snow
            text(Small, kLeft, kTop + 1, 14, "BEST LAP", kWhite);
            text(Big, kLeft + 174, kTop, 16, clock(gs.getPlayerCar().getLapUtils().getBestLapTime()), kOrange, Right);
            text(Small, kLeft, kTop + 25, 14, "RECORD", kWhite);
            text(Big, kLeft + 174, kTop + 24, 16, clock(recordTime(gs, gs.getTrackNameAsOriginal())), kWhite, Right);
        }

        // The flag of the moment, waving in the corner.
        void drawFlag(GameState& gs)
        {
            static const char* const kFiles[] = {"", "green", "yellow", "white", "check"};
            static int sSaid = 0, sHalf = 0;
            int steps;
            const Formation::Flag flag = Formation::flag(steps);
            if(Formation::rolling())
                sSaid = sHalf = 0;
            if(flag != sSaid && !gs.isGamePaused())
            {
                sSaid = flag;
                const int place = sPosition, cars = static_cast<int>(gs.getAICountInRace()) + 1;
                if(flag == Formation::Green) WiiSound::announce("green flag");
                if(flag == Formation::Yellow) WiiSound::announce("yellow flag");
                if(flag == Formation::White) WiiSound::announce("white flag");
                if(flag == Formation::Checkered) WiiSound::announce(place <= 3 ? "checkered flag" : place > cars / 2 ? "checkered flag bad" : "checkered flag close");
            }
            const int laps = static_cast<int>(gs.getLapsCount()), lap = static_cast<int>(gs.getPlayerCar().getLapUtils().getCurrentLap());
            if(!sHalf && laps >= 4 && lap == laps / 2 + 1 && gs.getRaceStarted() && flag == Formation::None)
            {
                sHalf = 1;
                WiiSound::announce("half way");
            }
            if(flag == Formation::None)
                return;
            const Image* const cloth = load("misc/flag_" + std::string(kFiles[flag]) + "_m_4.tex");
            if(!cloth)
                return;
            const float x = 462, y = 20, w = 70, h = 48;
            rect(x - 4, y - 4, 4, 92, 0xC8C8C8FF);
            const int kStrips = 14;
            for(int i = 0; i < kStrips; ++i)
            {
                // The far end moves the most.
                const float a = static_cast<float>(i) / kStrips, b = static_cast<float>(i + 1) / kStrips, t = steps * 0.16f;
                const float up = sinf(t - a * 6.0f) * 7.0f * a;
                const u32 light = static_cast<u32>(225.0f + 30.0f * cosf(t - a * 6.0f));
                part(cloth, x + w * a, y + up, w / kStrips + 0.6f, h, a * 0.84f, 0.02f, b * 0.84f, 0.98f, light << 24 | light << 16 | light << 8 | 0xFF);
            }
            if(flag == Formation::Yellow)
                text(Big, 320, 124, 20, "YELLOW FLAG", 0xFFD800FF, Center);
        }

        void drawStartLights(GameState& gs)
        {
            const float t = gs.getBeforeStartTimerTime() / 1000.0f;
            const int stage = t < 0.2f ? 0 : t < 2.2f ? 1 : t < 4.2f ? 2 : t < 6.2f ? 3 : t < 7.7f ? 4 : 5;
            if(stage != sLightStage && !gs.isGamePaused())
            {
                sLightStage = stage;
                if(stage >= 1 && stage <= 4)
                    WiiSound::play(static_cast<WiiSound::Effect>(WiiSound::Three + stage - 1));
            }
            if(stage < 1 || stage > 4)
                return;
            // Three, two, one and go, as the announcer counts.
            static const char* const kCounts[] = {"3", "2", "1", "GO"};
            const char* const count = kCounts[stage - 1];
            text(Big, 323, 113, 74, count, 0x000000A0, Center);
            text(Big, 320, 110, 74, count, stage == 4 ? 0x38D040FF : 0xFFB400FF, Center);
        }

        bool drawPause(GameState& gs, const WiiInput::Controls& c)
        {
            // A trial ends when the player says so. A championship race left early counts as last place.
            const char* const allRows[5][4] = {
                {"CARRY ON", "START AGAIN", "BACK TO MENU", "QUIT GAME"},
                {"CARRY ON", "START AGAIN", "END TRIAL", "QUIT GAME"},
                {"CARRY ON", "START AGAIN", "FORFEIT RACE", "GIVE UP"},
                {"CARRY ON", "LEAVE RACE", "MAIN MENU", "QUIT GAME"},
                {"CARRY ON", DirtCareer::race().practice || DirtCareer::race().rivals.empty() ? "BACK TO EVENT" : "GIVE UP RACE", "QUIT GAME", NULL}};
            const Action allActions[5][4] = {
                {Nothing, Restart, BackToMenu, QuitGame},
                {Nothing, Restart, BackToMenu, QuitGame},
                {Nothing, Restart, LeaveRace, GiveUp},
                {Nothing, LeaveRace, BackToMenu, QuitGame},
                {Nothing, BackToMenu, QuitGame, Nothing}};
            const int kind = DirtCareer::race().on ? 4 : sMode == ModeRaceTimetrial ? 1 : sMode == ModeRaceChampionship ? 2 : sMode == ModeRaceMulti ? 3 : 0;
            const char* rows[6];
            Action actions[6];
            int count = 0;
            for(int i = 0; i < 4 && allRows[kind][i]; ++i, ++count)
            {
                rows[count] = allRows[kind][i];
                actions[count] = allActions[kind][i];
            }
#if defined(X360)
            // The mirror goes on and off right here, before the last row.
            const int mirrorRow = count - 1;
            rows[count] = rows[mirrorRow];
            actions[count] = actions[mirrorRow];
            rows[mirrorRow] = sChoice.mirror ? "MIRROR: ON" : "MIRROR: OFF";
            actions[mirrorRow] = Nothing;
            ++count;
#else
            const int mirrorRow = -1;
#endif
            rect(-120, 0, 880, 480, 0x00000080);
            look(lookOfGame());
            if(style() == 0)
            {
                rect(213, 76, 214, 254, 0xFFB400FF);
                rect(216, 79, 208, 248, 0x15161FFF);
            }
            else
            {
                rect(190, 76, 260, 254, style() == 1 ? 0x05050CF0 : 0xF4F8FFF4);
                frame(190, 76, 260, 254, kLine);
            }
            text(Big, 320, 96, style() ? 21 : 26, kind == 3 ? "RACE ON" : "PAUSED", style() == 1 ? 0xFFFFFFFF : style() ? 0x000000FF : 0xFFB400FF, Center);
            for(int i = 0; i < count; ++i)
            {
                const float y = 146 + i * (count > 4 ? 35.0f : 42.0f);
                if(style() != 0)
                {
                    item(320, y, rows[i], i == sPauseRow, Center, true, 240);
                    continue;
                }
                if(i == sPauseRow)
                    rect(222, y - 6, 196, 31, 0xFFB400FF);
                text(Big, 320, y, 19, rows[i], i == sPauseRow ? 0x15161FFF : kWhite, Center);
            }
            if(c.up || c.down)
            {
                sPauseRow = cycle(sPauseRow, c.down ? 1 : -1, 0, count - 1);
                WiiSound::play(WiiSound::MenuMove);
            }
            if(sPauseRow == mirrorRow && (c.accept || c.left || c.right))
            {
                sChoice.mirror = !sChoice.mirror;
                WiiSound::play(WiiSound::MenuMove);
                if(!sKnownDrivers.empty())
                    saveChoice(sChoice, sKnownDrivers);
            }
            else if(c.accept)
            {
                WiiSound::play(WiiSound::MenuPick);
                sAction = actions[sPauseRow];
            }
            look(0);
            return c.pause || c.back || (c.accept && sPauseRow == 0);
        }

#if defined(POWERSLIDE_ONLINE)
        // Over the other players' cars.
        void drawNames(GameState& gs)
        {
            const std::vector<std::string> names = gs.getMultiplayerCarHumanNames();
            for(size_t i = 0; i < names.size(); ++i)
            {
                const Ogre::SceneNode* const node = gs.getMultiplayerCarHuman(names[i]).getModelNode();
                if(!node)
                    continue;
                const Ogre::Vector3 p = node->getPosition();
                const float over[3] = {p.x, p.y + 7.0f, p.z};
                float x, y, away;
                if(!WiiGX::Renderer::getInstance().whereOnScreen(over, x, y, away) || away > 260.0f || y > 330.0f)
                    continue;
                const float size = std::min(std::max(15.0f - away * 0.04f, 9.0f), 14.0f);
                const u32 fade = static_cast<u32>(std::min((260.0f - away) / 60.0f, 1.0f) * 255.0f);
                text(Small, x + 1, y + 1, size, plain(names[i]), fade * 3 / 4, Center);
                text(Small, x, y, size, plain(names[i]), 0xFFC060u << 8 | fade, Center);
            }
        }
#endif

        void raceSounds(GameState& gs, const StaticMeshProcesser& track)
        {
            const PSPlayerCar& player = gs.getPlayerCar();
            const PhysicsVehicle* vehicle = player.getPhysicsVehicle();
            if(!vehicle || !player.getModelNode())
                return;
            const Ogre::Vector3 at = player.getModelNode()->getPosition();
            Ogre::Vector3 right = player.getForwardAxis().crossProduct(player.getUpAxis());
            right.normalise();

            WiiSound::Player p;
            p.rpm = vehicle->getCarEngine().getEngineRPM();
            p.surface = -1;
            p.surfaceVolume = 0.0f;
            p.surfacePitch = 1.0f;
            const int terrain = static_cast<signed char>(vehicle->getWheelBackLTerrainIndex());
            int hitSample = 1;
            const float speed = fabsf(vehicle->getAlignedVelocitySpeedometer());
            if(terrain >= 0 && terrain < TerrainData::mTerrainsAmount)
            {
                const TerrainData& ground = track.getTerrainData(terrain);
                hitSample = static_cast<signed char>(ground.mSoundIndex2);
                if(vehicle->getFrontCollision() || vehicle->getBackCollision())
                {
                    const float slip = fabsf(fabsf(vehicle->getWheelBackLVelocity()) - speed);
                    const bool roll = static_cast<signed char>(ground.mSoundIndex3) == 0;
                    p.surface = roll ? 7 : std::min(static_cast<int>(static_cast<signed char>(ground.mSoundIndex)), 6);
                    // A quiet rumble with speed, louder as the tyres slide.
                    p.surfaceVolume = std::min(slip / 100.0f + std::min(speed / 250.0f, 1.0f) * 0.25f, 1.0f);
                    p.surfacePitch = roll ? std::max(speed / 200.0f, 0.2f) : 1.0f;
                }
            }

            std::vector<WiiSound::Car> others(gs.getRivalCount());
            float nearest = 1e9f;
            for(size_t q = 0; q < others.size(); ++q)
            {
                const PSControllableCar* const car = gs.getRival(q);
                others[q].distance = 1e6f;
                others[q].rpm = 3000.0f;
                others[q].pan = 0.0f;
                if(!car || !car->getModelNode() || !car->getPhysicsVehicle())
                    continue;
                const Ogre::Vector3 to = car->getModelNode()->getPosition() - at;
                others[q].distance = to.length();
                others[q].rpm = car->getPhysicsVehicle()->getCarEngine().getEngineRPM();
                others[q].pan = others[q].distance > 1.0f ? right.dotProduct(to) / others[q].distance : 0.0f;
                nearest = std::min(nearest, others[q].distance);
            }
            WiiSound::update(p, others);

            // A sudden change of speed is a hit; how hard sets the sound.
            const Ogre::Vector3 velocity = vehicle->getLinearImpulse() * vehicle->getVehicleSetup().mChassisInvMass * 60.0f;
            Ogre::Vector3 change = velocity - sLastVelocity;
            sLastVelocity = velocity;
            change.y *= 0.5f;//landing from a jump
            const float hit = change.length();
            static int sSinceHit = 1000;
            ++sSinceHit;
            if(sHitWait > 0)
                --sHitWait;
            else if(hit > 18.0f && gs.getRaceStarted())
            {
                sHitWait = 20;
                // Scraping along a wall is many hits in a row: only the first is at full volume.
                const float volume = std::min(0.35f + hit / 120.0f, 1.0f) * (sSinceHit < 60 ? 0.35f : 1.0f);
                sSinceHit = 0;
                if(hit > 60.0f)
                    WiiSound::play(WiiSound::BigCrash, volume);
                else if(nearest < 22.0f)
                    WiiSound::play(WiiSound::Crash, volume);
                else
                    WiiSound::playSurfaceHit(hitSample, volume);
            }
        }

        // True once one is picked.
        bool pick(const WiiInput::Controls& in, int& choice, size_t count)
        {
            if(count > 1 && (in.left || in.right || in.up || in.down))
            {
                choice = cycle(choice, in.right || in.down ? 1 : -1, 0, static_cast<int>(count) - 1);
                WiiSound::play(WiiSound::MenuMove);
            }
            if(in.accept || in.pause)
                WiiSound::play(WiiSound::MenuPick);
            return in.accept || in.pause;
        }

        std::vector<std::string> list(const char* a, const char* b = NULL, const char* c = NULL)
        {
            std::vector<std::string> all(1, a);
            if(b) all.push_back(b);
            if(c) all.push_back(c);
            return all;
        }

        void tableRow(float y, bool player, float high = 25.0f)
        {
            if(player)
                rect(kLeft - 4, y - high * 0.2f, kRight - kLeft + 8, high, kRowBack);
        }

        void smallCar(const GameState&, const std::string&, float, float) {}

        // The best lap table of a track. ownLap marks the row that was just driven.
        void drawRecords(const GameState& gs, const std::string& track, float ownLap)
        {
            const STRHiscores& scores = gs.getSTRHiscores();
            const std::string section = track + " parameters";
            const std::vector<std::string> names = scores.getArrayValue(section, "names"), times = scores.getArrayValue(section, "lap times"),
                drivers = scores.getArrayValue(section, "characters"), own = scores.getArrayValue(section, "4th dimension coefficient");
            const size_t count = std::min(std::min(names.size(), times.size()), std::min(drivers.size(), own.size()));
            rect(kLeft - 6, 62, kRight - kLeft + 12, 348, kDark);
            for(size_t i = 0; i < count && i < 12; ++i)
            {
                const float y = 70 + i * 26.0f, time = static_cast<float>(atof(times[i].c_str()));
                // Times that came with the game are under a driver's name, the others under the player's.
                const bool player = own[i] != "0", mark = player && ownLap > 0.0f && fabsf(time - ownLap) < 0.005f;
                const u32 colour = player ? kOrange : kWhite;
                tableRow(y, mark);
                text(Small, 62, y, 16, number(i + 1), colour, Right);
                fitText(Small, 76, y, 16, 230, player ? upper(names[i]) : driverTitle(names[i]), colour);
                smallCar(gs, drivers[i], 316, y);
                fitText(Small, style() ? 330 : 380, y, 16, style() ? 140 : 120, carTitle(gs, drivers[i]), colour);
                fitText(Small, kRight - 6, y, 16, 112, clock(time), colour, Right);
            }
            const float hot = gs.getSTRRacetimes().getFloatValue("emergent gun times", track);
            if(hot > 0.0f)
                text(Small, kRight, 390, 15, "RECORD  " + clock(hot), kDim, Right);
        }

        void recordsScreen(const GameState& gs)
        {
            // The open maps have no laps.
            static int track = 0;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                const int by = in.right || in.down ? 1 : in.left || in.up ? -1 : 0;
                if(by)
                {
                    track = cycle(track, by, 0, static_cast<int>(trackCount()) - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.back || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    break;
                }
                beginScreen();
                background("hs");
                title("HIGH SCORES", trackTitle(gs, track));
                drawRecords(gs, trackName(track), 0.0f);
                text(Small, kLeft, 390, 15, "LEFT/RIGHT: OTHER TRACKS", kDim);
                buttons(list("BACK"), 0);
                endScreen();
            }
            freeImages();
        }

        enum MainRow
        {
            MainSingle, MainOnline, MainTrial, MainOptions, MainRecords, MainQuit, MainCareer, MainCount,
            MainChampionship// not on the menu until there is a career
        };

        // The original's icons in the black squares, at its positions. Each picture holds four 83 line
        // states: normal, pointed at, chosen, not available. The first shows the mode, as in the original.
        enum Icon { IconMode, IconTrack, IconDriver, IconOptions, IconRace, IconExit, IconCount };
        void iconBar(const char*, Icon, unsigned int) {}

        // Another of the games, if its files are there too. False if there is none.
        bool otherGame(GameState& gs, int by)
        {
            for(int step = 1; step < WiiFiles::kGames; ++step)
            {
                const int game = (WiiFiles::game() + (by > 0 ? step : WiiFiles::kGames - step)) % WiiFiles::kGames;
                if(!WiiFiles::has(game))
                    continue;
                const int before = WiiFiles::game();
                freeImages();
                if(!WiiFiles::choose(game) && !WiiFiles::choose(before))
                    return false;
                gs.changeGame();
                WiiSound::forget();
                return WiiFiles::game() != before;
            }
            return false;
        }

        // A menu of the original's: its picture on one side, the choices on the other. The place of the last one, which is
        // the way out, is apart from the others. -1 if the player went back.
        std::string sMenuNote;// on the right of the next menus

        int choose(const std::string& name, const std::vector<std::string>& names, int row, bool back, int* side = NULL)
        {
            const int count = static_cast<int>(names.size());
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(side && (in.left || in.right))
                {
                    *side = in.right ? 1 : -1;
                    return row;
                }
                if(back && in.back)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    return -1;
                }
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, count - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    return row;
                }
                beginScreen();
                background();
                onTheWhite(false);
                if(style() == 1)
                {
                    title(name, sMenuNote);
                    squeeze(0.0f);
                    image(load("shell/textures/titlea_m_2.tex"), 0, 150, 128, 127);
                    image(load("shell/textures/titleb_m_2.tex"), 128, 150, 128, 127);
                    frame(0, 150, 257, 127, kLine);
                    upright(256);
                    for(int i = 0; i < count; ++i)
                        item(266, i == count - 1 ? 384.0f : 155.0f + i * 36.6f, names[i], i == row, Left);
                    squeeze(320.0f);
                }
                else if(style() == 2)
                {
                    title(name, sMenuNote);
                    onTheWhite(false);
                    upright(441);
                    for(int i = 0; i < count; ++i)
                        item(418, i == count - 1 ? 380.0f : 105.0f + i * 42.0f, names[i], i == row, Right, true, 380);
                }
                else
                {
                    fitText(Big, 320, 38, 40, 480, back ? name : kGameTitles[WiiFiles::game()], kWhite, Center);
                    const float step = std::min(250.0f / count, 52.0f);
                    for(int i = 0; i < count; ++i)
                    {
                        const float y = 108 + i * step;
                        rect(150, y, 340, step - 7, i == row ? kButton : kDark);
                        text(Big, 320, y + (step - 28) / 2, 21, names[i], i == row ? kWhite : kDim, Center);
                    }
                }
                if(!back && name == "MAIN MENU")
                {
                    onTheWhite(false);
                    if(style())
                        squeeze(0.0f);
                    if(style() == 2)
                        text(Small, 10, 415, 7.5f, std::string("Dirt Track Racing 2, ") + VERSION, 0x000000FF);
                    else
                        text(Small, style() ? 8 : 320, style() ? 402 : 84, style() ? 9 : 14, VERSION, kDim, style() ? Left : Center);
                    squeeze(320.0f);
                }
                hint(back ? "UP/DOWN: CHOOSE    " PICK "    " GO_BACK : "UP/DOWN: CHOOSE    " PICK);
                endScreen();
            }
        }

        const char* const kGameNames[WiiFiles::kGames] = {"DIRT TRACK RACING", "DIRT TRACK RACING 2", "LEADFOOT"};

        MainRow mainScreen(GameState& gs, bool& changed)
        {
            static int sRow = 0;
            for(;;)
            {
                int other = -1;
                for(int step = 1; step < WiiFiles::kGames && other < 0; ++step)
                    if(WiiFiles::has((WiiFiles::game() + step) % WiiFiles::kGames))
                        other = (WiiFiles::game() + step) % WiiFiles::kGames;
                std::vector<std::string> names;
                std::vector<MainRow> rows;
                names.push_back("GAME"); rows.push_back(MainSingle);
                names.push_back("MULTIPLAYER"); rows.push_back(MainOnline);
                names.push_back("OPTIONS"); rows.push_back(MainOptions);
                names.push_back("HIGH SCORES"); rows.push_back(MainRecords);
                if(other >= 0) { names.push_back(kGameNames[other]); rows.push_back(MainCount); }
                names.push_back("EXIT"); rows.push_back(MainQuit);
                int side = 0;
                sRow = choose("MAIN MENU", names, std::min<int>(sRow, static_cast<int>(names.size()) - 1), false, other >= 0 ? &side : NULL);
                MainRow picked = rows[sRow];
                if(side || picked == MainCount)
                {
                    if(otherGame(gs, side < 0 ? -1 : 1))
                        changed = true;
                    continue;
                }
                if(picked == MainSingle)
                {
                    static int sKind = 0;
                    std::vector<std::string> kinds = list("QUICK RACE", "TIME TRIAL", "BACK");
                    if(WiiFiles::game() < 2)
                        kinds.insert(kinds.begin(), "CAREER");
                    const int back = static_cast<int>(kinds.size()) - 1;
                    const int kind = choose("GAME MENU", kinds, std::min(sKind, back), true);
                    if(kind < 0 || kind == back)
                        continue;
                    sKind = kind;
                    if(kind == back - 1)
                        picked = MainTrial;
                    if(kind == back - 3)
                        picked = MainCareer;
                }
                freeImages();
                return picked;
            }
        }

        // The settings that hold for every race.
        void optionsScreen(Choice& c)
        {
            enum Option { Gears, Units, Smooth, Shadows, Flags, Hurt, Real, Mirror, Leave };
            std::vector<Option> rows;
            rows.push_back(Gears);
            rows.push_back(Units);
            rows.push_back(Smooth);
#if defined(X360)
            rows.push_back(Shadows);
#endif
            if(WiiFiles::game() < 2)
            {
                rows.push_back(Flags);
                rows.push_back(Hurt);
                rows.push_back(Real);
            }
#if defined(X360)
            rows.push_back(Mirror);
#endif
            rows.push_back(Leave);
            static const char* const kNames[] = {"TRANSMISSION", "SPEED IN", "ANTIALIASING", "CAR SHADOWS", "YELLOW FLAGS", "CAR DAMAGE", "HANDLING", "REAR VIEW MIRROR", "BACK"};
            const int last = static_cast<int>(rows.size()) - 1;
            int row = 0;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back || in.pause || (in.accept && row == last))
                    break;
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, last);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const int by = in.right || in.accept ? 1 : in.left ? -1 : 0;
                if(by && row != last)
                {
                    switch(rows[row])
                    {
                    case Gears: c.gears = !c.gears; break;
                    case Units: c.units = !c.units; break;
                    case Flags: c.flags = !c.flags; break;
                    case Hurt: c.damage = cycle(c.damage, by, 0, 2); break;
                    case Real: c.handling = cycle(c.handling, by, 0, 2); break;
                    case Mirror: c.mirror = !c.mirror; break;
#if defined(X360)
                    case Smooth: XenosVideo::setAntialiasing(cycle(XenosVideo::antialiasing(), by, 0, 2)); break;
                    case Shadows: XenosVideo::setRealShadows(!XenosVideo::realShadows()); break;
#else
                    case Smooth: WiiGX::Renderer::setSmooth(!WiiGX::Renderer::smooth()); break;
#endif
                    default: break;
                    }
                    WiiSound::play(WiiSound::MenuMove);
                }
                beginScreen();
                background("om");
                title("OPTIONS", "");
                onTheWhite(false);
                const float line = style() == 2 ? 441.0f : 297.0f, edge = line - (style() == 2 ? 23.0f : 14.0f), top = style() == 2 ? 124.0f : 110.0f;
                upright(line);
                for(int i = 0; i < last; ++i)
                {
                    std::string value;
                    switch(rows[i])
                    {
                    case Gears: value = c.gears ? "AUTOMATIC" : "MANUAL"; break;
                    case Units: value = c.units ? "KM/H" : "MPH"; break;
                    case Flags: value = c.flags ? "ON" : "OFF"; break;
                    case Hurt: value = c.damage == 0 ? "NONE" : c.damage == 1 ? "LIGHT" : "FULL"; break;
                    case Real: value = c.handling == 0 ? "NOVICE" : c.handling == 1 ? "AMATEUR" : "PROFESSIONAL"; break;
                    case Mirror: value = c.mirror ? "ON" : "OFF"; break;
#if defined(X360)
                    case Smooth: value = XenosVideo::antialiasing() == 0 ? "OFF" : XenosVideo::antialiasing() == 1 ? "2X" : "4X"; break;
                    case Shadows: value = XenosVideo::realShadows() ? "REAL" : "SIMPLE"; break;
#else
                    case Smooth: value = WiiGX::Renderer::smooth() ? "ON" : "OFF"; break;
#endif
                    default: break;
                    }
                    const float y = top + i * std::min(42.0f, (style() == 2 ? 248.0f : 262.0f) / last);
                    const bool lit = i == row;
                    text(Small, edge, y, 13.5f, kNames[rows[i]], lit ? kOrange : kWhite, Right);
                    arrow(line + 14, y - 2, -1, lit);
                    fitText(Small, line + 93, y, 13.5f, 106, value, lit ? kOrange : kWhite, Center);
                    arrow(line + 156, y - 2, 1, lit);
                }
                if(style() == 2)
                    item(edge, 380, "BACK", row == last, Right);
                else
                    item(line + 16, 384, "BACK", row == last, Left);
                hint("UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " GO_BACK);
                endScreen();
            }
            WiiSound::play(WiiSound::MenuPick);
            freeImages();
        }
    }

    // Only what is inside the program: the pictures of the menus are among the missing files.
    static void stopScreen(const std::string& title, const std::vector<std::string>& lines)
    {
        WiiDebugLog("[STOP] %s\n", title.c_str());
        WiiGX::Renderer::getInstance().setClearColor(20, 10, 4, 255);
        for(;;)
        {
            const WiiInput::Controls in = readControls();
            if(in.pause || in.accept)
                exit(0);
            beginScreen();
            rect(0, 0, 640, 96, 0x7A2C00FF);
            text(Big, 48, 40, 32, "DIRT TRACK RACING", kWhite);
            text(Big, 48, 128, 22, title, kOrange);
            for(size_t i = 0; i < lines.size(); ++i)
                text(Small, 48, 178 + i * 26.0f, 15, lines[i], kWhite);
            text(Small, 48, 420, 13, TO_QUIT, kDim);
            endScreen();
        }
    }

    void checkFiles(const GameState& gs)
    {
        std::vector<std::string> lines;
        const std::string missing = WiiFiles::missing();
        if(!missing.empty())
        {
            lines.push_back("This needs the files of the PC game Dirt Track Racing.");
            lines.push_back(WHERE_1);
            lines.push_back("");
            lines.push_back("    data.pf");
            lines.push_back("    min.pf");
            lines.push_back("    store.pf");
            stopScreen(upper(missing) + " NOT FOUND", lines);
        }
        const std::string track = gs.getTrackName();
        const std::string file = "data/tracks/" + gs.getSTRPowerslide().getBaseDir(track) + "/" +
            gs.getSTRPowerslide().getValue(track + " parameters", "de2 filename", "?");
        size_t size = 0;
        if(!WiiFiles::find(file, size))
        {
            lines.push_back(WHERE_2);
            lines.push_back("Copy them again. Looked for:");
            lines.push_back(file);
            stopScreen("TRACK FILES NOT FOUND", lines);
        }
    }

    void saveProgress(GameState& gs)
    {
        FILE* f = fopen(progressFile().c_str(), "wb");
        if(!f)
            return;
        const STRPlayerSettings::PlayerData& player = gs.getPlayerData();
        fprintf(f, "level %d\nfruit %u", static_cast<int>(player.level), static_cast<unsigned int>(player.fruit.size()));
        for(size_t i = 0; i < player.fruit.size(); ++i)
            fprintf(f, " %d", player.fruit[i] ? 1 : 0);
        fprintf(f, "\nchampionship %d %d %d %s\n", sRunning.on ? 1 : 0, sRunning.level, sRunning.opponents,
            sRunning.driver.empty() ? "-" : sRunning.driver.c_str());
        if(sRunning.on)
            gs.getChampionship().write(f);
        fclose(f);
    }

    void keepChampionship(GameState& gs, bool running)
    {
        sRunning.on = running;
        sRunning.level = gs.getAIStrength();
        sRunning.opponents = static_cast<int>(gs.getAICount());
        sRunning.driver = gs.getPlayerCar().getCharacterName();
        saveProgress(gs);
    }

    namespace
    {
        // What the games say about a car, for reading only. Empty where they say nothing.
        struct CarFacts { std::string kind, sprint, speed, engine, power, fuel; };
        CarFacts factsOf(const std::string& driver)
        {
            CarFacts f;
            const DirtData::Skin* const skin = skinOf(driver);
            const DirtData::Car* const car = carOf(driver);
            if(!skin || !car)
                return f;
            f.kind = upper(car->kind);
            DirtData::Settings own, shop;
            DirtData::settings("data/cars/" + skin->car + "/car.str", own);
            f.sprint = own.get("ui parameters", "zero to sixty");
            f.speed = own.get("ui parameters", "top speed");
            f.power = own.get("ui parameters", "max horse power");
            f.fuel = upper(own.get("", "english fuel system"));
            const std::vector<float> engines = own.numbers("upgrades", "engine capacities");
            if(!engines.empty())
                f.engine = number(static_cast<int>(engines[0]));
            if(f.power.empty() && DirtData::settings("data/shell/shell.str", shop))
            {
                // The first game keeps them with the cars in its shop.
                const std::string in = "shop car " + skin->folder + "\\\\0";
                f.sprint = shop.get(in, "secs 0-60");
                f.speed = shop.get(in, "max speed");
                f.power = shop.get(in, "horse power");
                f.sprint.erase(std::remove(f.sprint.begin(), f.sprint.end(), '"'), f.sprint.end());
            }
            return f;
        }

        void trackPicture(int track, float x, float y, float w, float h)
        {
            const std::string at = "tracks/" + trackName(track) + "/preview/preview";
            if(WiiFiles::game() == 2)// a whole one
                image(load(at + "a_m_1.tex"), x, y, w, h);
            else
            {
                // Two halves of one picture.
                image(load(at + "a_m_2.tex"), x, y, w / 2, h);
                image(load(at + "b_m_2.tex"), x + w / 2, y, w / 2, h);
            }
        }

        // The first screen of a race: the track, and how many and how good the others are. False to go back.
        bool trackScreen(GameState& gs, bool trial, int& row)
        {
            enum Row { Track, Laps, Opponents, Level, Wetness, Continue, Leave };
            std::vector<Row> rows;
            rows.push_back(Track);
            if(!trial)
            {
                rows.push_back(Laps);
                rows.push_back(Opponents);
                rows.push_back(Level);
                if(WiiFiles::game() < 2)
                    rows.push_back(Wetness);
            }
            rows.push_back(Continue);
            rows.push_back(Leave);
            const int last = static_cast<int>(rows.size()) - 1;
            row = std::min(row, last);
            Choice& c = sChoice;
            int seen = 0;
            DirtData::Settings about;
            int known = -1;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    return false;
                }
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, last);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const Row at = rows[row];
                const int by = in.right ? 1 : in.left ? -1 : 0;
                if(by && at < Continue)
                {
                    switch(at)
                    {
                    case Track: c.track = cycle(c.track, by, 0, static_cast<int>(trackCount()) - 1); ++seen; break;
                    case Laps: c.laps = cycle(c.laps, by, 1, 50); break;
                    case Opponents: c.opponents = cycle(c.opponents, by, 3, 15); break;
                    case Wetness: c.wet = cycle(c.wet, by, 0, 10); break;
                    default: c.level = cycle(c.level, by, 0, 3); break;
                    }
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    if(at == Leave && in.accept)
                        return false;
                    if(at == Continue || in.pause)
                        return true;
                    row = last - 1;
                }
                if(known != c.track)
                {
                    known = c.track;
                    about = DirtData::Settings();
                    DirtData::settings("data/tracks/" + trackName(c.track) + "/track.str", about);
                }
                const Row here = rows[row];
                const std::string name = trackTitle(gs, c.track), record = clock(recordTime(gs, trackName(c.track)));
                const std::string length = about.get("", "length").empty() ? "" : about.get("", "length") + " MILE";
                const std::string banking = about.get("", "banking").empty() ? "" : about.get("", "banking") + " DEGREES";
                beginScreen();
                background("qr");
                title(trial ? "TIME TRIAL" : "QUICK RACE", style() == 2 ? "SELECT TRACK" : "");
                onTheWhite(false);
                float x = 297.0f;
                if(style() == 2)
                {
                    // Facts on the left, choices in the middle, the picture on the right.
                    const float edge = 203.0f;
                    fact(edge, 152, "TRACK NAME", name, Right, here == Track);
                    fact(edge, 201, "TRACK LENGTH", length, Right);
                    fact(edge, 252, "TRACK BANKING", banking, Right);
                    fact(edge, 304, "TRACK RECORD", record, Right);
                    x = 225.0f;
                    rect(387, 119, 224, 160, kLine);
                    trackPicture(c.track, 389, 121, 220, 156);
                    arrow(389, 284, -1, here == Track);
                    arrow(593, 284, 1, here == Track);
                    fitText(Small, 499, 286, 11, 176, name, here == Track ? kOrange : kWhite, Center);
                    if(!trial)
                    {
                        setting(x, 152, 140, "NUM LAPS", number(c.laps), here == Laps);
                        setting(x, 201, 140, "OPPONENTS", number(c.opponents), here == Opponents);
                        setting(x, 252, 140, "AI DIFFICULTY", kLevels[c.level], here == Level);
                        setting(x, 304, 140, "TRACK WETNESS", wetnessName(c.wet), here == Wetness);
                    }
                    item(499, 336, "CONTINUE", here == Continue, Center);
                    item(499, 370, "BACK", here == Leave, Center);
                }
                else
                {
                    if(style() == 0)
                        rect(20, 64, 600, 304, kDark);
                    upright(x);
                    item(x - 6, 80, "SELECT TRACK", here == Track, Right, true, 250);
                    fact(x - 6, 112, "TRACK NAME:", name, Right, here == Track);
                    fact(x - 6, 143, "TRACK LENGTH:", length, Right);
                    fact(x - 6, 174, "TRACK BANKING:", banking, Right);
                    fact(x - 6, 205, "TRACK RECORD:", record, Right);
                    rect(x, 85, 257, 130, 0x000000FF);
                    trackPicture(c.track, x + 38, 86, 180, 128);
                    frame(x, 85, 257, 130, kLine);
                    arrow(x + 8, 92, -1, here == Track);
                    arrow(x + 233, 92, 1, here == Track);
                    if(!trial)
                    {
                        setting(x + 8, 222, 110, "NUM LAPS", number(c.laps), here == Laps);
                        setting(x + 137, 222, 120, "NUM OPPONENTS", number(c.opponents), here == Opponents);
                        if(WiiFiles::game() < 2)
                        {
                            setting(x + 8, 272, 110, "AI DIFFICULTY", kLevels[c.level], here == Level);
                            setting(x + 137, 272, 120, "TRACK WETNESS", wetnessName(c.wet), here == Wetness);
                        }
                        else
                            setting(x + 8, 272, 249, "AI DIFFICULTY", kLevels[c.level], here == Level);
                    }
                    item(x + 8, 345, "CONTINUE", here == Continue, Left);
                    item(x + 8, 381, "BACK", here == Leave, Left);
                }
                hint("UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " PICK "    " GO_BACK);
                endScreen();
                if(seen > 12)
                {
                    seen = 0;
                    freeImages();
                }
            }
        }

        // The second: the car and its paint. False to go back.
        bool carScreen(GameState& gs, bool trial, const std::vector<std::string>& drivers, int& chosen, int& row)
        {
            enum Row { Model, Paint, Race, Leave, Rows };
            int seen = 0;
            CarFacts facts;
            int known = -1;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    return false;
                }
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, Rows - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const int by = in.right ? 1 : in.left ? -1 : 0, count = static_cast<int>(drivers.size());
                if(by && row <= Paint)
                {
                    const auto carOfRow = [&](int i) { const DirtData::Skin* const s = skinOf(drivers[i]); return s ? s->car : std::string(); };
                    const std::string now = carOfRow(chosen);
                    int next = chosen;
                    if(row == Paint)
                    {
                        do next = cycle(next, by, 0, count - 1); while(next != chosen && carOfRow(next) != now);
                    }
                    else
                    {
                        // The next model that has not been passed, in the order of the cars.
                        const std::vector<DirtData::Car>& all = DirtData::cars();
                        int car = 0;
                        for(size_t i = 0; i < all.size(); ++i)
                            if(all[i].folder == now)
                                car = static_cast<int>(i);
                        for(size_t tries = 0; tries < all.size() && next == chosen; ++tries)
                        {
                            car = cycle(car, by, 0, static_cast<int>(all.size()) - 1);
                            for(int i = 0; i < count; ++i)
                                if(carOfRow(i) == all[car].folder)
                                {
                                    next = i;
                                    break;
                                }
                        }
                    }
                    if(next != chosen)
                        ++seen;
                    chosen = next;
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    if(row == Leave && in.accept)
                        return false;
                    if(row == Race || in.pause)
                        return true;
                    row = Race;
                }
                const std::string driver = drivers[chosen];
                if(known != chosen)
                {
                    known = chosen;
                    facts = factsOf(driver);
                }
                const std::string start = trial ? "START TRIAL" : "RACE", model = carTitle(gs, driver), paint = driverTitle(driver);
                beginScreen();
                background("qr");
                title(trial ? "TIME TRIAL" : "QUICK RACE", style() == 2 ? "SELECT CAR" : "");
                onTheWhite(false);
                Image* const picture = driverPicture(gs, driver);
                if(style() == 2)
                {
                    const float edge = 203.0f, x = 225.0f;
                    fact(edge, 150, "SECS 0-60", facts.sprint, Right);
                    fact(edge, 201, "MAX SPEED (MPH)", facts.speed, Right);
                    fact(edge, 252, "ENGINE CAPACITY", facts.engine, Right);
                    fact(edge, 304, "HORSEPOWER", facts.power, Right);
                    fact(x, 114, "VEHICLE CLASS", facts.kind, Left);
                    fact(x, 162, "MODEL", model, Left, row == Model);
                    arrow(x, 192, -1, row == Model);
                    arrow(x + 24, 192, 1, row == Model);
                    fact(x, 226, "CAR SKIN", paint, Left, row == Paint);
                    arrow(x, 256, -1, row == Paint);
                    arrow(x + 24, 256, 1, row == Paint);
                    drawMenuCar(gs, driver, picture, 370, 118, 250, 190);
                    item(499, 336, start, row == Race, Center);
                    item(499, 370, "BACK", row == Leave, Center);
                }
                else
                {
                    const float x = 297.0f, edge = x - 6.0f;
                    if(style() == 0)
                        rect(20, 64, 600, 304, kDark);
                    upright(x);
                    item(edge, 80, "SELECT CAR", row <= Paint, Right, true, 250);
                    const char* const names[8] = {"MODEL:", "CAR SKIN:", "VEHICLE CLASS:", "SECS 0-60:", "MAX SPEED:", "ENGINE CAPACITY:", "HORSE POWER(BHP):", "FUEL SYSTEM:"};
                    const std::string values[8] = {model, paint, facts.kind, facts.sprint, facts.speed, facts.engine, facts.power, facts.fuel};
                    float y = 112.0f;
                    for(int i = 0; i < 8; ++i)
                    {
                        fact(edge, y, names[i], values[i], Right, i <= Paint && row == i);
                        if(!values[i].empty())
                            y += 31.0f;
                    }
                    image(load("shell/textures/carbga_m_2.tex"), x, 110, 128, 128);
                    image(load("shell/textures/carbgb_m_2.tex"), x + 128, 110, 129, 128);
                    drawMenuCar(gs, driver, picture, x + 30, 104, 230, 140);
                    arrow(x + 8, 122, -1, row == Model);
                    arrow(x + 32, 122, 1, row == Model);
                    arrow(x + 8, 153, -1, row == Paint);
                    arrow(x + 32, 153, 1, row == Paint);
                    item(x + 16, 345, start, row == Race, Left);
                    item(x + 16, 381, "BACK", row == Leave, Left);
                }
                hint("UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " PICK "    " GO_BACK);
                endScreen();
                if(seen > 12)
                {
                    seen = 0;
                    freeImages();
                }
            }
        }

        // Both, one after the other. False to go back to the menu.
        bool setup(GameState& gs, GameMode mode, const std::vector<std::string>& drivers)
        {
            const bool trial = mode == ModeRaceTimetrial;
            Choice& c = sChoice;
            // Each comes back to the line it was left on.
            static int sTrackRow = 0, sCarRow = 0;
            for(;;)
            {
                const bool on = trackScreen(gs, trial, sTrackRow);
                freeImages();
                if(!on)
                    return false;
                const bool race = carScreen(gs, trial, drivers, c.driver, sCarRow);
                freeImages();
                if(race)
                    break;
            }
            gs.setTransmissionType(c.gears ? trAuto : trManual);
            gs.setKMPh(c.units != 0);
            gs.setAICount(c.opponents);
            gs.getPlayerCar().setCharacterName(drivers[c.driver]);
            // A trial always has the handling and the speedway of the first level, so that times compare.
            gs.setRaceParameters(trackName(c.track), static_cast<AIStrength>(trial ? 0 : c.level), c.laps);
            gs.setAICountInRace(trial ? 0 : c.opponents);
            DirtData::setWetness(trial ? 0.5f : c.wet * 0.1f);
            checkFiles(gs);
            saveChoice(c, drivers);
            return true;
        }
    }

#if defined(POWERSLIDE_ONLINE)
#include "WiiOnline.inl"
#endif

#include "WiiCareer.inl"

    GameMode menu(GameState& gs)
    {
        WiiSound::init();
        checkFiles(gs);

        static bool loaded = false;
#if defined(POWERSLIDE_ONLINE)
        static std::vector<std::string> sAllDrivers;
#endif
        // The first time, and in another game, start from its settings file. After that, from the last race.
        if(!loaded)
            if(FILE* f = fopen("sd:/menu_test.txt", "rb"))
            {
                static char line[8192] = "";
                if(fgets(line, sizeof(line), f))
                    sScript = line;
                fclose(f);
            }
        std::vector<std::string> drivers;
        const auto start = [&]()
        {
            drivers = gs.getSTRPowerslide().getArrayValue("", "available characters");
            if(drivers.empty())
                drivers.push_back(DirtData::anySkin());
            Choice& c = sChoice;
            c.track = trackIndex(gs.getTrackName());
            c.driver = c.champDriver = 0;
            // As the games have them.
            c.wet = 5;
            c.flags = WiiFiles::game() == 1 ? 1 : 0;
            c.damage = WiiFiles::game() == 1 ? 1 : 0;
            c.handling = WiiFiles::game() == 1 ? 1 : 0;
#if defined(X360)
            c.mirror = 1;
#else
            c.mirror = 0;
#endif
            for(size_t i = 0; i < drivers.size(); ++i)
                if(lower(drivers[i]) == lower(gs.getPlayerCar().getCharacterName()))
                    c.driver = static_cast<int>(i);
        };
        start();
        if(!loaded)
        {
            loaded = true;
            Choice& c = sChoice;
            c.level = std::min(static_cast<int>(gs.getAIStrength()), 3);
            c.opponents = static_cast<int>(gs.getAICount());
            c.laps = std::min<int>(std::max<int>(gs.getLapsCount(), 1), 50);
            c.gears = gs.getTransmissionType() == trManual ? 0 : 1;
            c.units = gs.isKMPh() ? 1 : 0;
            c.champLevel = 0;
            loadChoice(c, drivers);
            sKnownDrivers = drivers;
            loadProgress(gs);
        }

        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        static bool sInCareer = false;
        for(;;)
        {
            if(sInCareer)
            {
                if(careerMenu(gs))
                {
                    freeImages();
                    return sMode = ModeRaceSingle;
                }
                sInCareer = false;
            }
            bool changed = false;
            const MainRow picked = mainScreen(gs, changed);
            if(changed)
            {
                start();
                loadChoice(sChoice, drivers);
                sKnownDrivers = drivers;
            }
            switch(picked)
            {
            case MainSingle: sMode = ModeRaceSingle; break;
            case MainChampionship: sMode = ModeRaceChampionship; break;
            case MainTrial: sMode = ModeRaceTimetrial; break;
            case MainRecords: recordsScreen(gs); continue;
            case MainCareer: sInCareer = true; continue;
            case MainOptions: optionsScreen(sChoice); saveChoice(sChoice, drivers); continue;
#if defined(POWERSLIDE_ONLINE)
            case MainOnline:
                sDrivers = &sAllDrivers;
                sAllDrivers = drivers;
                if(serverScreen(gs))
                    return ModeRaceMulti;
                continue;
#endif
            default: exit(0);
            }
            if(setup(gs, sMode, drivers))
                return sMode;
        }
    }

    void loading(GameState& gs, float done)
    {
#if defined(POWERSLIDE_ONLINE)
        if(sMode == ModeRaceMulti)
            keepInTouch();
#endif
        beginScreen();
        picture(0xFFFFFFFF);
        setStyle(lookOfGame());
        // The pictures have the game's name in the middle, so all of it goes below.
        {
            const float y = WiiFiles::game() == 0 ? (isWide() ? 400.0f : 424.0f) : WiiFiles::game() == 1 ? 386.0f : 418.0f;
            rect(-120, y - 8, 880, 50, 0x000000A0);
            fitText(Big, 320, y, 22, 560, trackTitle(gs, trackIndex(gs.getTrackName())), kWhite, Center);
            fitText(Small, 320, y + 26, 13, 560, driverTitle(gs.getPlayerCar().getCharacterName()) + "  -  " +
                carTitle(gs, gs.getPlayerCar().getCharacterName()), kDim, Center);
            rect(85, y - 18, 470, 10, 0x000000C0);
            rect(87, y - 16, 466 * std::min(std::max(done, 0.0f), 1.0f), 6, kOrange);
            endScreen();
        }
    }

    void message(const std::string& value)
    {
        sMessage = plain(value);
        sMessageLeft = 4.0f;
    }

    bool mirror() { return sChoice.mirror != 0; }
    // In a career all three come with its difficulty.
    bool yellowFlags() { return DirtCareer::race().on ? DirtCareer::state().difficulty == 2 : sChoice.flags != 0; }
    int carDamage() { return DirtCareer::race().on ? DirtCareer::state().difficulty : sChoice.damage; }
    float handling() { const int level = DirtCareer::race().on ? DirtCareer::state().difficulty : sChoice.handling; return level == 0 ? 0.0f : level == 1 ? 0.6f : 1.0f; }

    void raceStarting(const GameState& gs)
    {
        freeImages();
        loadDash(gs);
        sAction = Nothing;
        sMessage.clear();
        sPauseRow = 0;
        sLightStage = 0;
        sRolled = WiiFiles::game() < 2 && sMode != ModeRaceMulti && sMode != ModeRaceTimetrial;
        sFinishFrames = 0;
        sLapTimes.clear();
        sSplit = 0.0f;
        sHitWait = 0;
        sLastVelocity = Ogre::Vector3::ZERO;
        sOnline = OnlineState();

        const DirtData::Car* car = carOf(gs.getPlayerCar().getCharacterName());
        WiiSound::startRace(car ? lower(car->kind) : std::string(), gs.getRivalCount());
    }

    void raceEnded()
    {
        WiiSound::stopRace();
        freeImages();
        sDashReady = false;
    }

    bool raceMenuOpen() { return sOnline.menu; }

    void onlineFinish(float time)
    {
        sOnline.done = true;
        sOnline.time = time;
    }

    void onlineRaceOver(int position, int cars)
    {
        sOnline.over = true;
        sOnline.position = position;
        sOnline.cars = cars;
    }

    void onlineLost()
    {
        if(sAction == Nothing)
            sAction = LeaveRace;
    }

    void raceFrame(GameState& gs, int position, int cars, const StaticMeshProcesser& track)
    {
        const WiiInput::Controls in = readControls(false);
        const bool online = sMode == ModeRaceMulti;
        // Nothing is counted before the start, and the player starts from the back.
        if(position < 1)
            position = cars;
        WiiUI::begin();
        look(0);
#if defined(POWERSLIDE_ONLINE)
        if(online)
            drawNames(gs);
#endif
        if(online && sOnline.over)
        {
            position = sOnline.position;
            cars = sOnline.cars;
            sMessage.clear();
        }
#if defined(X360)
        if(mirror() && !gs.getRaceFinished())
        {
            rect(kMirrorX - 2, kMirrorY - 2, kMirrorWide + 4, 2, 0x101010FF);
            rect(kMirrorX - 2, kMirrorY + kMirrorHigh, kMirrorWide + 4, 2, 0x101010FF);
            rect(kMirrorX - 2, kMirrorY, 2, kMirrorHigh, 0x101010FF);
            rect(kMirrorX + kMirrorWide, kMirrorY, 2, kMirrorHigh, 0x101010FF);
        }
#endif
        if(gs.getRaceFinished())
        {
            ++sFinishFrames;
            const int sign = std::min(std::max(position, 1), 4);
            // Drops in from the top.
            const float y = std::min(-190.0f + sFinishFrames * 14.0f, 50.0f);
            image(load("misc/" + number(sign) + "_m_1.tex"), 230, y, 180, 180);
            squeeze(320.0f);
            if(sFinishFrames > 60)
                text(Big, 320, 250, 24, "TIME  " + clock(online ? sOnline.time : gs.getPlayerCar().getLapUtils().getTotalTime()), kWhite, Center);
        }
        drawDash(gs, position, cars);
        squeeze(320.0f);
        if(sMode == ModeRaceTimetrial)
            drawTrialTimes(gs);
        else
        {
            sPosition = position;
            if(!sRolled)
                drawStartLights(gs);
            if(WiiFiles::game() < 2 && !online)
                drawFlag(gs);
        }
        if(online && !gs.getRaceStarted() && gs.getBeforeStartTimerTime() < 200)
            text(Big, 320, 60, 20, "WAITING FOR THE START", kWhite, Center);
        if(online && sOnline.done && !gs.getRaceFinished())
        {
            rect(170, 30, 300, 62, 0x000000A0);
            text(Big, 320, 40, 19, "YOUR TIME  " + clock(sOnline.time), kOrange, Center);
            text(Small, 320, 68, 14, "WAITING FOR THE OTHERS TO FINISH", kWhite, Center);
        }
        if(sMessageLeft > 0.0f && !sMessage.empty())
        {
            const u32 fade = sMessageLeft < 1.0f ? static_cast<u32>(sMessageLeft * 255.0f) : 255u;
            text(Big, 322, 112, 20, sMessage, fade * 3 / 4, Center);
            text(Big, 320, 110, 20, sMessage, 0xFFFFFF00u | fade, Center);
            if(!gs.isGamePaused())
                sMessageLeft -= 1.0f / 60.0f;
        }

        if(sOnline.menu)
        {
            raceSounds(gs, track);
            if(drawPause(gs, in) || gs.getRaceFinished())
                sOnline.menu = false;
        }
        else if(gs.isGamePaused())
        {
            WiiSound::setPaused(true);
            if(drawPause(gs, in))
            {
                gs.resetGamePaused();
                WiiSound::setPaused(false);
            }
        }
        else
        {
            raceSounds(gs, track);
            if(gs.getRaceFinished())
            {
                if((in.accept && sFinishFrames > 120) || sFinishFrames > 480)
                    sAction = online ? LeaveRace : BackToMenu;
            }
            else if(in.pause)
            {
                if(online)
                    sOnline.menu = true;
                else
                    gs.setGamePaused();
                sPauseRow = 0;
            }
        }
    }

    Action takeAction()
    {
        const Action a = sAction;
        sAction = Nothing;
        return a;
    }

    bool results(const GameState& gs, const finishBoardVec& board, bool championship)
    {
        const std::vector<std::string> options = championship ? list("CONTINUE") : list("RACE AGAIN", "BACK TO MENU");
        // Sixteen cars are closer together than twelve.
        const float step = std::min(26.0f, 320.0f / std::max<size_t>(board.size(), 1)), size = std::min(16.0f, step - 4.0f);
        int choice = 0;
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            background();
            title("RESULTS", trackTitle(gs, trackIndex(gs.getTrackName())));
            rect(kLeft - 6, 60, kRight - kLeft + 12, 32.0f + board.size() * step, kDark);
            text(Small, 76, 66, 14, "DRIVER", kDim);
            text(Small, style() ? 258 : 290, 66, 14, "CAR", kDim);
            text(Small, style() ? 486 : 494, 66, 14, "TIME", kDim, Right);
            text(Small, kRight - 4, 66, style() ? 12 : 14, "BEST LAP", kDim, Right);
            for(size_t i = 0; i < board.size(); ++i)
            {
                const finishBoardElement& e = board[i];
                const float y = 91 + i * step;
                const u32 colour = e.mIsPlayer ? kOrange : kWhite;
                tableRow(y, e.mIsPlayer, step - 1.0f);
                text(Small, 62, y, size, number(i + 1), colour, Right);
                fitText(Small, 76, y, size, style() ? 174 : 206, driverTitle(e.mCharName), colour);
                fitText(Small, style() ? 258 : 290, y, size, style() ? 116 : 118, carTitle(gs, e.mCharName), colour);
                fitText(Small, style() ? 486 : 494, y, size, style() ? 98 : 104, e.mRaceTime > 0.0f ? clock(e.mRaceTime) : "DNF", colour, Right);
                fitText(Small, kRight - 4, y, size, style() ? 98 : 104, clock(e.mBestLapTime), colour, Right);
            }
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        return !championship && choice == 0;
    }

    bool standings(GameState& gs, const finishBoardVec& board)
    {
        const Championship& championship = gs.getChampionship();
        const bool over = championship.isFinished();
        const std::string level = kLevels[std::min(static_cast<int>(gs.getAIStrength()), 3)];
        const std::vector<std::string> tracks = championshipTracks(gs, gs.getAIStrength());
        const std::vector<std::string> options = over ? list("CONTINUE") : list("NEXT RACE", "SAVE AND LEAVE", "GIVE UP");
        int choice = 0;
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            background();
            title(over ? "FINAL STANDINGS" : "STANDINGS", level);
            rect(kLeft - 6, 60, kRight - kLeft + 12, 32.0f + board.size() * 26.0f, kDark);
            text(Small, 76, 66, 14, over ? "AFTER THE LAST RACE" :
                "AFTER RACE " + number(championship.getCurrentTrack()) + " OF " + number(tracks.size()), kDim);
            text(Small, kRight - 4, 66, 14, "POINTS", kDim, Right);
            for(size_t i = 0; i < board.size(); ++i)
            {
                const finishBoardElement& e = board[i];
                const float y = 91 + i * 26.0f;
                const u32 colour = e.mIsPlayer ? kOrange : kWhite;
                tableRow(y, e.mIsPlayer);
                text(Small, 62, y, 16, number(i + 1), colour, Right);
                fitText(Small, 76, y, 16, 230, driverTitle(e.mCharName), colour);
                smallCar(gs, e.mCharName, 316, y);
                fitText(Small, 380, y, 16, 130, carTitle(gs, e.mCharName), colour);
                text(Big, kRight - 4, y, 16, number(e.mPos), colour, Right);
            }
            if(!over)
                text(Small, 326, 66, 14, "NEXT: " + trackTitle(gs, trackIndex(tracks[championship.getCurrentTrack()])), kDim);
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        if(!over && choice == 2)
            keepChampionship(gs, false);
        return !over && choice == 0;
    }

    bool trialRecords(GameState& gs, float bestLap)
    {
        const std::string track = gs.getTrackNameAsOriginal();
        const bool supercar = gs.isSupercar();
        const std::string line = bestLap <= 0.0f ? "NO LAP FINISHED" : "YOUR BEST LAP  " + clock(bestLap);
        const std::vector<std::string> options = list("DRIVE AGAIN", "BACK TO MENU");
        int choice = 0;
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            background();
            title("TIME TRIAL", trackTitle(gs, trackIndex(track)));
            drawRecords(gs, track, supercar ? 0.0f : bestLap);
            text(Small, kLeft, 390, 15, line + (supercar ? "  (SUPERCAR: NOT KEPT)" : ""), kOrange);
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        return choice == 0;
    }

    bool awards(bool won, const std::vector<std::string>& lines, bool offerRetry)
    {
        // Broken into lines that fit.
        std::vector<std::string> rows;
        for(size_t i = 0; i < lines.size(); ++i)
        {
            std::string row;
            size_t at = 0;
            while(at < lines[i].size())
            {
                const size_t end = std::min(lines[i].find(' ', at), lines[i].size());
                const std::string word = lines[i].substr(at, end - at);
                if(!row.empty() && textWidth(Small, row + " " + word, 17) > 540.0f)
                {
                    rows.push_back(row);
                    row.clear();
                }
                row += (row.empty() ? "" : " ") + word;
                at = end + 1;
            }
            if(!row.empty())
                rows.push_back(row);
        }
        if(rows.empty())
            rows.push_back(won ? "You have won the championship again." : "You did not win the championship.");

        const std::vector<std::string> options = offerRetry ? list("TRY AGAIN", "BACK TO MENU") : list("CONTINUE");
        int choice = 0;
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            background();
            const float top = 404.0f - rows.size() * 25.0f;
            rect(-120, top - 10, 880, rows.size() * 25.0f + 14, kDark);
            for(size_t i = 0; i < rows.size(); ++i)
                text(Small, 320, top + i * 25.0f, 17, rows[i], kWhite, Center);
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        return offerRetry && choice == 0;
    }
}

#endif
