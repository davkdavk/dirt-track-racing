#if defined(WII_NATIVE_ASSET_PIPELINE)

#include "WiiFrontEnd.h"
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
#define VERSION "PC TEST 2"
#elif defined(X360)
#define VERSION "TEST 6"
#else
#define VERSION "BUILD 5"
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
        const u32 kWhite = 0xFFFFFFFF, kDim = 0xB9A58CFF, kOrange = 0xFF9A1EFF, kDark = 0x000000B0;
        const u32 kRowBack = 0xFF8A0038, kButton = 0xC24A00E0, kRed = 0xFF5030FF;
        // A TV may hide the outer 5% of the picture.
        const float kLeft = 34.0f, kRight = 606.0f, kTop = 28.0f;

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
        void fitText(Font font, float x, float y, float size, float room, const std::string& value, u32 colour, Align align = Left)
        {
            const float wide = textWidth(font, value, size);
            const float fitted = wide > room ? size * room / wide : size;
            text(font, x, y + (size - fitted) / 2, fitted, value, colour, align);
        }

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
            // The wheels are modelled round their own middles.
            DirtData::Settings own, all;
            DirtData::settings("data/cars/" + car + "/data/default/params.str", own);
            DirtData::settings("data/global_cars/params.str", all);
            for(size_t q = 0; q < parts.size(); ++q)
            {
                if(q == 4 && parts.size() > 5)
                    continue;// clear plastic
                Ogre::Vector3 at = Ogre::Vector3::ZERO;
                if(q < 4)
                {
                    const char* const key = q < 2 ? "wheelbase front" : "wheelbase back";
                    std::vector<float> base = own.numbers("", key);
                    if(base.size() != 3)
                        base = all.numbers("", key);
                    if(base.size() == 3)
                        at = Ogre::Vector3(q % 2 ? base[0] : -base[0], -1.25f, base[2]);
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
            const float s = sinf(sTurn), c = cosf(sTurn), tiltS = 0.27f, tiltC = 0.963f, away = 34.0f, zoom = w * 1.42f;
            std::vector<Ogre::Vector3> seen(count * 3);
            const auto turned = [&](const Ogre::Vector3& p)
            {
                const float px = p.x * c + p.z * s, pz = p.z * c - p.x * s;
                return Ogre::Vector3(px, p.y * tiltC + pz * tiltS, pz * tiltC - p.y * tiltS);
            };
            for(size_t i = 0; i < seen.size(); ++i)
                seen[i] = turned(m.corners[i]);
            std::vector<std::pair<float, size_t> > order;
            order.reserve(count);
            for(size_t t = 0; t < count; ++t)
            {
                const Ogre::Vector3 normal = turned(m.normals[t * 3]);
                const Ogre::Vector3 from(seen[t * 3].x, seen[t * 3].y, seen[t * 3].z + away);
                if(normal.dotProduct(from) * sMenuSide < 0.0f)
                    order.push_back(std::make_pair(-(seen[t * 3].z + seen[t * 3 + 1].z + seen[t * 3 + 2].z), t));
            }
            std::sort(order.begin(), order.end());
            static std::vector<float> sPoints;
            static std::vector<u32> sColours;
            sPoints.clear();
            sColours.clear();
            for(size_t i = 0; i < order.size(); ++i)
            {
                const size_t t = order[i].second;
                const Ogre::Vector3 normal = turned(m.normals[t * 3]) * sMenuSide;
                const float lit = std::min(0.62f + 0.42f * std::max(normal.dotProduct(Ogre::Vector3(-0.4f, 0.75f, -0.53f)), 0.0f), 1.0f);
                const u32 grey = static_cast<u32>(lit * 255.0f), colour = (grey << 24) | (grey << 16) | (grey << 8) | 255u;
                for(size_t k = t * 3; k < t * 3 + 3; ++k)
                {
                    const float near = zoom / (seen[k].z + away);
                    sPoints.push_back(x + w * 0.5f + seen[k].x * near);
                    sPoints.push_back(y + h * 0.52f - seen[k].y * near);
                    sPoints.push_back(m.texels[k].x);
                    sPoints.push_back(m.texels[k].y);
                    sColours.push_back(colour);
                }
            }
            if(!sColours.empty())
                triangles(paint, &sPoints[0], &sColours[0], static_cast<int>(sColours.size()));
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
        };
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
                if(fscanf(f, "%d %63s", &v[0], driver) == 2)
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
        int sLightStage = 0;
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
            const char* const allRows[4][4] = {
                {"CARRY ON", "START AGAIN", "BACK TO MENU", "QUIT GAME"},
                {"CARRY ON", "START AGAIN", "END TRIAL", "QUIT GAME"},
                {"CARRY ON", "START AGAIN", "FORFEIT RACE", "GIVE UP"},
                {"CARRY ON", "LEAVE RACE", "MAIN MENU", "QUIT GAME"}};
            const Action allActions[4][4] = {
                {Nothing, Restart, BackToMenu, QuitGame},
                {Nothing, Restart, BackToMenu, QuitGame},
                {Nothing, Restart, LeaveRace, GiveUp},
                {Nothing, LeaveRace, BackToMenu, QuitGame}};
            const int kind = sMode == ModeRaceTimetrial ? 1 : sMode == ModeRaceChampionship ? 2 : sMode == ModeRaceMulti ? 3 : 0;
            const char* const* rows = allRows[kind];
            rect(-120, 0, 880, 480, 0x00000080);
            rect(213, 76, 214, 254, 0xFFB400FF);
            rect(216, 79, 208, 248, 0x15161FFF);
            text(Big, 320, 96, 26, kind == 3 ? "RACE ON" : "PAUSED", 0xFFB400FF, Center);
            for(int i = 0; i < 4; ++i)
            {
                const float y = 146 + i * 42.0f;
                if(i == sPauseRow)
                    rect(222, y - 8, 196, 36, 0xFFB400FF);
                text(Big, 320, y, 19, rows[i], i == sPauseRow ? 0x15161FFF : kWhite, Center);
            }
            if(c.up || c.down)
            {
                sPauseRow = cycle(sPauseRow, c.down ? 1 : -1, 0, 3);
                WiiSound::play(WiiSound::MenuMove);
            }
            if(c.accept)
            {
                WiiSound::play(WiiSound::MenuPick);
                sAction = allActions[kind][sPauseRow];
            }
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

        // The loading picture in its own shape. A wide screen gets the middle of it, and Leadfoot's, which is a badge on
        // black, all of it. What is drawn after this keeps its shape as well.
        void picture(u32 colour)
        {
            rect(0, 0, 640, 480, 0x000000FF);
            squeeze(320.0f);
            Image* const back = load(kPictures[WiiFiles::game()]);
            if(isWide() && WiiFiles::game() != 2)
                image(back, 320.0f - 427.0f, -80.0f, 854.0f, 640.0f, colour);
            else
                image(back, 0, 0, 640, 480, colour);
        }

        void background()
        {
            // The loading picture, dark enough to read on.
            unsqueeze();
            picture(0x5A5A5AFF);
            rect(-120, 0, 880, 480, 0x0C0D18A0);
        }

        // ---- menus ----

        void title(const std::string& name, const std::string& right)
        {
            text(Big, kLeft, kTop, 26, name, kWhite);
            fitText(Big, kRight, kTop + 3, 20, kRight - kLeft - textWidth(Big, name, 26) - 20, right, kOrange, Right);
        }

        // A row of buttons along the bottom.
        void buttons(const std::vector<std::string>& options, int choice)
        {
            const float gap = 12.0f, w = std::min((kRight - kLeft + gap) / options.size() - gap, 240.0f);
            float x = 320.0f - (options.size() * (w + gap) - gap) / 2;
            for(size_t i = 0; i < options.size(); ++i, x += w + gap)
            {
                rect(x, 418, w, 34, static_cast<int>(i) == choice ? kButton : kDark);
                fitText(Big, x + w / 2, 426, 18, w - 16, options[i], kWhite, Center);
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
                fitText(Small, 380, y, 16, 120, carTitle(gs, drivers[i]), colour);
                text(Small, kRight - 6, y, 16, clock(time), colour, Right);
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
                background();
                title("BEST LAPS", trackTitle(gs, track));
                drawRecords(gs, trackName(track), 0.0f);
                text(Small, kLeft, 390, 15, "LEFT/RIGHT: OTHER TRACKS", kDim);
                buttons(list("BACK"), 0);
                endScreen();
            }
            freeImages();
        }

        enum MainRow
        {
            MainSingle, MainOnline, MainTrial, MainRecords, MainQuit, MainCount,
            MainChampionship// not on the menu until there is a career
        };

        // The original's icons in the black squares, at its positions. Each picture holds four 83 line
        // states: normal, pointed at, chosen, not available. The first shows the mode, as in the original.
        enum Icon { IconMode, IconTrack, IconDriver, IconOptions, IconRace, IconExit, IconCount };
        void iconBar(const char*, Icon, unsigned int) {}

        void hint(const std::string& value)
        {
            rect(-120, 370, 880, 20, kDark);
            text(Small, 320, 374, 12, value, kDim, Center);
        }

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

        MainRow mainScreen(GameState& gs, bool& changed)
        {
            static int row = 0;
            const char* const names[MainCount] = {"SINGLE RACE", "MULTIPLAYER", "TIME TRIAL", "BEST LAPS", "QUIT"};
            const char* const symbols[MainCount] = {"single", "single", "time", "single", "single"};
            const float step = std::min(250.0f / MainCount, 52.0f);
            int games = 0;
            for(int i = 0; i < WiiFiles::kGames; ++i)
                games += WiiFiles::has(i) ? 1 : 0;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if((in.left || in.right) && games > 1 && otherGame(gs, in.right ? 1 : -1))
                {
                    changed = true;
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, MainCount - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    break;
                }
                beginScreen();
                background();
                fitText(Big, 320, 38, 40, 480, kGameTitles[WiiFiles::game()], kWhite, Center);
                if(games > 1)
                {
                    text(Big, kLeft + 10, 42, 32, "<", kOrange, Left);
                    text(Big, kRight - 10, 42, 32, ">", kOrange, Right);
                }
                text(Small, 320, 84, 14, VERSION, kDim, Center);
                for(int i = 0; i < MainCount; ++i)
                {
                    const float y = 108 + i * step;
                    rect(150, y, 340, step - 7, i == row ? kButton : kDark);
                    text(Big, 320, y + (step - 28) / 2, 21, names[i], i == row ? kWhite : kDim, Center);
                }
                hint(games > 1 ? "LEFT/RIGHT: OTHER GAME    UP/DOWN: CHOOSE    " PICK : "UP/DOWN: CHOOSE    " PICK);
                // The best laps are among the options in the original.
                iconBar(symbols[row], row == MainRecords ? IconOptions : row == MainQuit ? IconExit : IconMode,
                    (1u << IconTrack) | (1u << IconDriver) | (1u << IconRace));
                endScreen();
            }
            freeImages();
            return static_cast<MainRow>(row);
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
        enum Row { RowContinue, RowTrack, RowLevel, RowDriver, RowOpponents, RowLaps, RowGears, RowUnits, RowSmooth, RowShadows, RowStart, RowExit };

        // The race setup. The three modes share it, each with its own rows. False to go back.
        bool setup(GameState& gs, GameMode mode, const std::vector<std::string>& drivers)
        {
            Choice& c = sChoice;
            const bool champion = mode == ModeRaceChampionship, trial = mode == ModeRaceTimetrial;
            const int reached = std::min(static_cast<int>(gs.getPlayerData().level), 3);

            std::vector<Row> rows;
            if(champion && sRunning.on)
                rows.push_back(RowContinue);
            rows.push_back(champion ? RowLevel : RowTrack);
            rows.push_back(RowDriver);
            if(mode == ModeRaceSingle)
                rows.push_back(RowLevel);
            if(!trial)
                rows.push_back(RowOpponents);
            if(mode == ModeRaceSingle)
                rows.push_back(RowLaps);
            rows.push_back(RowGears);
#if defined(X360)
            rows.push_back(RowSmooth);
            rows.push_back(RowShadows);
#else
            rows.push_back(RowSmooth);
#endif
            const int startRow = static_cast<int>(rows.size());
            rows.push_back(RowStart);
            rows.push_back(RowExit);
            const int last = startRow + 1;
            const char* const labels[] = {"", "TRACK", "LEVEL", "CAR", "OPPONENTS", "LAPS", "GEARS", "SPEED IN", "ANTIALIASING", "CAR SHADOWS", "", "EXIT"};
            const char* const name = champion ? "CHAMPIONSHIP" : trial ? "TIME TRIAL" : "SINGLE RACE";
            const char* const start = champion ? sRunning.on ? "START A NEW ONE" : "START" : trial ? "START TRIAL" : "START RACE";

            // Each mode comes back to the row it was left on.
            static int sRows[3] = {0, 0, 0};
            int& row = sRows[champion ? 1 : trial ? 2 : 0];
            row = champion && sRunning.on ? 0 : std::min(row, last);
            int& driverChoice = champion ? c.champDriver : c.driver;
            int& levelChoice = champion ? c.champLevel : c.level;

            // Big pictures of drivers are dropped as others are looked at, to bound memory.
            int picturesShown = 0;
            Image* lastPicture = NULL;

            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    freeImages();
                    return false;
                }
                if(in.pause)
                {
                    // HOME or + on the menu: nothing to pause, so it moves to START.
                    row = startRow;
                }
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, last);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const int by = in.right ? 1 : in.left ? -1 : 0;
                const Row at = rows[row];
                if(by && at < RowStart && at != RowContinue)
                {
                    switch(at)
                    {
                    case RowTrack: c.track = cycle(c.track, by, 0, static_cast<int>(trackCount()) - 1); break;
                    case RowDriver: driverChoice = cycle(driverChoice, by, 0, static_cast<int>(drivers.size()) - 1); break;
                    case RowLevel: levelChoice = cycle(levelChoice, by, 0, 3); break;
                    case RowOpponents: c.opponents = cycle(c.opponents, by, 3, 15); break;
                    case RowLaps: c.laps = cycle(c.laps, by, 1, 50); break;
                    case RowGears: c.gears = !c.gears; break;
                    case RowUnits: c.units = !c.units; break;
#if defined(X360)
                    case RowSmooth: XenosVideo::setAntialiasing(cycle(XenosVideo::antialiasing(), by, 0, 2)); break;
                    case RowShadows: XenosVideo::setRealShadows(!XenosVideo::realShadows()); break;
#else
                    case RowSmooth: WiiGX::Renderer::setSmooth(!WiiGX::Renderer::smooth()); break;
#endif
                    default: break;
                    }
                    WiiSound::play(WiiSound::MenuMove);
                }

                const std::string driver = drivers[driverChoice];
                // The original locks these in every mode. Here only the championship does, as single races
                // on the Wii have always had everything open.
                const int driverNeeds = champion ? driverLevel(gs, driver) : 0;
                const bool levelLocked = champion && levelChoice > reached, driverLocked = driverNeeds > reached;
                if(in.accept)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    if(at == RowExit)
                        exit(0);
                    if(at == RowContinue || (at == RowStart && !levelLocked && !driverLocked))
                        break;
                    row = at == RowStart ? levelLocked ? 0 : 1 : startRow;
                    if(champion && sRunning.on && at == RowStart)
                        ++row;
                }

                const Row here = rows[row];
                const bool race = true;
                beginScreen();
                background();
                title(kGameTitles[WiiFiles::game()], name);

                Image* picture = NULL;
                if(here == RowDriver)
                {
                    picture = driverPicture(gs, driver);
                    rect(kLeft, 70, 268, 252, kDark);
                    drawMenuCar(gs, driver, picture, kLeft + 2, 72, 264, 248);
                    if(driverLocked)
                        text(Big, kLeft + 134, 190, 30, "LOCKED", kRed, Center);
                    fitText(Big, kLeft, 328, 19, 268, driverTitle(driver), kWhite);
                    text(Small, kLeft, 352, 14, carTitle(gs, driver), kDim);
                }
                else if(champion)
                {
                    const int level = here == RowContinue ? sRunning.level : levelChoice;
                    const std::vector<std::string> tracks = championshipTracks(gs, level);
                    rect(kLeft, 70, 268, 252, kDark);
                    image(load("shell/textures/cup_m_1.tex"), kLeft + 2, 72, 264, 248, level > reached ? 0x606060FF : 0xE0E0E0FF);
                    text(Big, kLeft + 14, 86, 20, kLevels[level], kWhite);
                    if(level > reached)
                        text(Big, kLeft + 254, 86, 20, "LOCKED", kRed, Right);
                    else if(gs.getPlayerData().fruit[level])
                        text(Big, kLeft + 254, 86, 20, "WON", kOrange, Right);
                    for(size_t i = 0; i < tracks.size(); ++i)
                    {
                        const bool done = here == RowContinue && i < gs.getChampionship().getCurrentTrack();
                        const bool next = here == RowContinue && i == gs.getChampionship().getCurrentTrack();
                        const u32 colour = done || level > reached ? kDim : next ? kOrange : kWhite;
                        text(Small, kLeft + 30, 122 + i * 26.0f, 16, number(i + 1), colour, Right);
                        text(Small, kLeft + 42, 122 + i * 26.0f, 16, trackTitle(gs, trackIndex(tracks[i])), colour);
                        if(done)
                            text(Small, kLeft + 254, 122 + i * 26.0f, 16, "DONE", colour, Right);
                    }
                    fitText(Small, kLeft, 332, 15, 268, driverTitle(here == RowContinue ? sRunning.driver : driver) + "  -  " +
                        carTitle(gs, here == RowContinue ? sRunning.driver : driver), kDim);
                }
                else
                {
                    rect(kLeft, 70, 268, 192, kDark);
                    {
                        // Two halves of one picture.
                        const std::string at = "tracks/" + trackName(c.track) + "/preview/preview";
                        if(WiiFiles::game() == 2)// a whole one
                            image(load(at + "a_m_1.tex"), kLeft + 2, 72, 264, 188);
                        else
                        {
                            image(load(at + "a_m_2.tex"), kLeft + 2, 72, 132, 188);
                            image(load(at + "b_m_2.tex"), kLeft + 134, 72, 132, 188);
                        }
                    }
                    text(Big, kLeft, 276, 22, trackTitle(gs, c.track), kWhite);
                    if(true)
                        text(Small, kLeft, 304, 15, "BEST LAP  " + clock(recordTime(gs, trackName(c.track))), kDim);
                    if(!race && !trial)
                        text(Small, kLeft, 350, 15, "FREE DRIVING, NO OPPONENTS", kDim);
                    fitText(Small, kLeft, 327, 15, 268, driverTitle(driver) + "  -  " + carTitle(gs, driver), kDim);
                }
                if(picture && picture != lastPicture)
                {
                    lastPicture = picture;
                    ++picturesShown;
                }

                for(int i = 0; i <= last; ++i)
                {
                    const float y = 80 + i * (last > 10 ? 24.5f : last > 9 ? 26.5f : last > 8 ? 29.0f : 32.0f) + (i >= startRow ? 5.0f : 0.0f);
                    const bool lit = i == row, button = rows[i] >= RowStart || rows[i] == RowContinue;
                    if(lit)
                        rect(318, y - 8, 290, last > 9 ? 27 : 31, button ? kButton : kRowBack);
                    if(button)
                    {
                        const std::string value = rows[i] == RowExit ? labels[RowExit] : rows[i] == RowStart ? start :
                            "CONTINUE: RACE " + number(gs.getChampionship().getCurrentTrack() + 1);
                        fitText(Big, 463, y - 2, 21, 274, value, rows[i] == RowStart && (levelLocked || driverLocked) ? kDim : kWhite, Center);
                        continue;
                    }
                    const bool used = champion || trial || race || (rows[i] != RowLevel && rows[i] != RowOpponents && rows[i] != RowLaps);
                    const bool locked = (rows[i] == RowLevel && levelLocked) || (rows[i] == RowDriver && driverLocked);
                    text(Small, 326, y, 15, labels[rows[i]], lit ? kWhite : kDim);
                    std::string value;
                    switch(rows[i])
                    {
                    case RowTrack: value = trackTitle(gs, c.track); break;
                    case RowDriver: value = driverTitle(driver); break;
                    case RowLevel: value = kLevels[levelChoice]; break;
                    case RowOpponents: value = number(c.opponents); break;
                    case RowLaps: value = number(c.laps); break;
                    case RowGears: value = c.gears ? "AUTOMATIC" : "MANUAL"; break;
                    case RowUnits: value = c.units ? "KM/H" : "MPH"; break;
#if defined(X360)
                    case RowSmooth: value = XenosVideo::antialiasing() == 0 ? "OFF" : XenosVideo::antialiasing() == 1 ? "2X" : "4X"; break;
                    case RowShadows: value = XenosVideo::realShadows() ? "REAL" : "SIMPLE"; break;
#else
                    case RowSmooth: value = WiiGX::Renderer::smooth() ? "ON" : "OFF"; break;
#endif
                    default: break;
                    }
                    if(!used)
                        value = "-";
                    fitText(Big, 514, y - 1, 17, 148, value, locked ? kRed : lit ? kOrange : kWhite, Center);
                    if(lit && used)
                    {
                        text(Big, 430, y - 1, 17, "<", kOrange, Center);
                        text(Big, 598, y - 1, 17, ">", kOrange, Center);
                    }
                }
                const int needs = levelLocked ? levelChoice : driverLocked ? driverNeeds : 0;
                if(needs > 3)
                    text(Small, 326, 338, 14, "LOCKED", kRed);
                else if(needs > 0)
                {
                    text(Small, 326, 336, 14, std::string(levelLocked ? "THIS LEVEL" : "THIS DRIVER") + " IS LOCKED.", kRed);
                    text(Small, 326, 353, 14, std::string("WIN THE ") + kLevels[needs - 1] + " LEVEL FIRST.", kRed);
                }
                hint("UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " PICK "    " GO_BACK);
                iconBar(champion ? "champ" : trial ? "time" : "single",
                    here == RowTrack ? IconTrack : here == RowDriver ? IconDriver : here == RowGears || here == RowUnits || here == RowSmooth || here == RowShadows ? IconOptions :
                    here == RowStart || here == RowContinue ? IconRace : here == RowExit ? IconExit : IconMode,
                    champion ? 1u << IconTrack : 0u);
                endScreen();

                if(picturesShown > 12)
                {
                    picturesShown = 0;
                    lastPicture = NULL;
                    freeImages();
                }
            }

            const bool resume = rows[row] == RowContinue, race = true;
            gs.setTransmissionType(c.gears ? trAuto : trManual);
            gs.setKMPh(c.units != 0);
            gs.setAICount(resume ? sRunning.opponents : c.opponents);
            gs.getPlayerCar().setCharacterName(resume ? sRunning.driver : drivers[driverChoice]);
            if(champion)
            {
                // The switcher picks the track, from the number of races done.
                gs.setRaceParameters(trackName(c.track), static_cast<AIStrength>(resume ? sRunning.level : c.champLevel));
                if(!resume)
                {
                    gs.getChampionship().init();
                    keepChampionship(gs, true);
                }
            }
            else
            {
                // A trial always has the handling and the speedway of the first level, so that times compare.
                gs.setRaceParameters(trackName(c.track), static_cast<AIStrength>(race && !trial ? c.level : 0), c.laps);
                gs.setAICountInRace(race && !trial ? c.opponents : 0);
                checkFiles(gs);
            }
            saveChoice(c, drivers);
            freeImages();
            return true;
        }
    }

#if defined(POWERSLIDE_ONLINE)
#include "WiiOnline.inl"
#endif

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
                char line[1024] = "";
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
            loadProgress(gs);
        }

        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        for(;;)
        {
            bool changed = false;
            const MainRow picked = mainScreen(gs, changed);
            if(changed)
            {
                start();
                loadChoice(sChoice, drivers);
            }
            switch(picked)
            {
            case MainSingle: sMode = ModeRaceSingle; break;
            case MainChampionship: sMode = ModeRaceChampionship; break;
            case MainTrial: sMode = ModeRaceTimetrial; break;
            case MainRecords: recordsScreen(gs); continue;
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

    void raceStarting(const GameState& gs)
    {
        freeImages();
        loadDash(gs);
        sAction = Nothing;
        sMessage.clear();
        sPauseRow = 0;
        sLightStage = 0;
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
            drawStartLights(gs);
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
            text(Small, 290, 66, 14, "CAR", kDim);
            text(Small, 494, 66, 14, "TIME", kDim, Right);
            text(Small, kRight - 4, 66, 14, "BEST LAP", kDim, Right);
            for(size_t i = 0; i < board.size(); ++i)
            {
                const finishBoardElement& e = board[i];
                const float y = 91 + i * step;
                const u32 colour = e.mIsPlayer ? kOrange : kWhite;
                tableRow(y, e.mIsPlayer, step - 1.0f);
                text(Small, 62, y, size, number(i + 1), colour, Right);
                fitText(Small, 76, y, size, 206, driverTitle(e.mCharName), colour);
                fitText(Small, 290, y, size, 118, carTitle(gs, e.mCharName), colour);
                text(Small, 494, y, size, e.mRaceTime > 0.0f ? clock(e.mRaceTime) : "DNF", colour, Right);
                text(Small, kRight - 4, y, size, clock(e.mBestLapTime), colour, Right);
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
