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
#if defined(X360)
#define VERSION "TEST 1"
#else
#define VERSION "BUILD 1"
#endif
#if defined(X360)
#include <xsdk/xam.h>
#include "../../x360/xenos_video.h"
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

        void displayPart(float x, float y, float u, float v, float w, float h, float zoom = kZoom)
        {
            part(sDisplay, x, y, w * zoom, h * zoom, u / 256.0f, v / 256.0f, (u + w) / 256.0f, (v + h) / 256.0f);
        }

        const float kCellW = 17.0f, kCellH = 11.0f;

        // Every number from 00 to 99 is a piece of its own.
        void cell(float x, float y, unsigned int n)
        {
            n %= 100u;
            rect(x, y, kCellW * kZoom, kCellH * kZoom, 0x0C0D18FF);
            displayPart(x, y, 2.0f + (n % 10u) * 19.0f, 2.0f + (n / 10u) * 13.0f, kCellW, kCellH);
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

        void drawTime(float x, float y, float seconds)
        {
            const unsigned int hundredths = static_cast<unsigned int>(std::max(seconds, 0.0f) * 100.0f);
            const float step = kCellW * kZoom + 5.0f;
            cell(x, y, hundredths / 6000u);
            cell(x + step, y, hundredths / 100u % 60u);
            cell(x + step * 2.0f, y, hundredths % 100u);
            for(int i = 1; i < 3; ++i)
                text(Big, x + step * i - 2.5f, y - 1.0f, 15, ":", 0x0C0D18FF, Center);
        }

        // ---- the second game's ----

        float layout(const char* panel, const std::string& name) { return sLayout.number(panel, name, 0.0f); }

        // One of its panels at its own place, kept clear of the edges that a TV hides. Gives the corner.
        void panel(const char* name, int picture, float& x, float& y)
        {
            x = layout(name, "x");
            y = layout(name, "y");
            x = x < 0.0f ? x + 640.0f - 22.0f : x + 22.0f;
            y = y < 0.0f ? y + 480.0f - 14.0f : y + 6.0f;
            const float u = layout(name, "UnderlayU"), v = layout(name, "UnderlayV"), w = layout(name, "UnderlayW"), h = layout(name, "UnderlayH");
            part(sPanels[picture], x, y, w, h, u / 256.0f, v / 256.0f, (u + w) / 256.0f, (v + h) / 256.0f);
        }

        void panelTime(float x, float y, int row, float seconds, u32 colour)
        {
            const std::string at = "Time" + number(row) + "_";
            const unsigned int hundredths = static_cast<unsigned int>(std::max(seconds, 0.0f) * 100.0f);
            char value[24];
            snprintf(value, sizeof(value), "%02u:%02u.%02u", hundredths / 6000u, hundredths / 100u % 60u, hundredths % 100u);
            text(Big, x + layout("LapTimes", at + "1X") + 4, y + layout("LapTimes", at + "1Y") + 3, 15, value, colour);
        }

        void drawPanels(const GameState& gs, const PhysicsVehicle& vehicle, int position, int cars, bool trial)
        {
            const PSPlayerCar& player = gs.getPlayerCar();
            const LapUtils& lap = player.getLapUtils();
            const size_t laps = gs.getLapsCount(), onLap = std::max<size_t>(lap.getCurrentLap(), 1);
            float x, y;
            panel("Laps", 0, x, y);
            text(Big, x + 40, y + layout("Laps", "CurrentLapY") + 6, 21, number(trial ? onLap : std::min(onLap, laps)), kWhite, Center);
            if(!trial)
            {
                text(Big, x + 104, y + layout("Laps", "NumberLapsY") + 6, 21, number(laps), kWhite, Center);
                panel("Position", 0, x, y);
                text(Big, x + 50, y + layout("Position", "CurrentPositionY") + 4, 21, number(position), kWhite, Center);
                text(Big, x + 118, y + layout("Position", "NumberPositionsY") + 4, 21, number(cars), kWhite, Center);
            }
            panel("LapTimes", 2, x, y);
            const bool finished = gs.getRaceFinished();
            panelTime(x, y, 1, !gs.getRaceStarted() ? 0.0f : finished ? lap.getLastLapTime() : lap.getLapTime(), kWhite);
            const float last = lap.getCurrentLap() > 1 ? lap.getLastLapTime() : 0.0f;
            if(last > 0.0f)
            {
                panelTime(x, y, 2, last, kDim);
                panelTime(x, y, 3, lap.getBestLapTime(), kOrange);
            }

            panel("Tacho", 1, x, y);
            const PSCarEngine& engine = vehicle.getCarEngine();
            // It starts straight down and goes round to the right, a little past the top.
            const float turn = (180.0f + 250.0f * std::min(std::max(engine.getEngineRPM() / 8000.0f, 0.0f), 1.0f)) * 0.0174533f;
            const float dx = sinf(turn), dy = -cosf(turn), cx = x + 83.0f, cy = y + 81.0f;
            const float xy[8] = {cx + dx * 61 - dy * -2.5f, cy + dy * 61 + dx * -2.5f, cx + dx * 61 - dy * 2.5f, cy + dy * 61 + dx * 2.5f,
                cx - dy * 2.5f, cy + dx * 2.5f, cx - dy * -2.5f, cy + dx * -2.5f};
            const float a = 0.0f, b = 194.0f / 256.0f, c = 5.0f / 256.0f, d = 255.0f / 256.0f;
            const float uv[8] = {a, b, c, b, c, d, a, d};
            quad(sPanels[1], xy, uv);
            const int gear = engine.getCurrentGear();
            rect(x + 112, y + 104, 14, 16, 0x26306EFF);// the picture has a 1 there
            text(Big, x + 118, y + 105, 14, gear < 0 ? "R" : gear == 0 ? "N" : number(gear), kWhite, Center);

            float speed = fabsf(player.getAlignedVelocitySpeedometer());
            if(!gs.isKMPh())
                speed /= 1.8f;
            text(Big, x + 82, y + 126, 18, number(static_cast<size_t>(speed)), kWhite, Center);
            text(Small, x + 82, y + 146, 9, gs.isKMPh() ? "KM/H" : "MPH", kDim, Center);
        }

        void drawDash(const GameState& gs, int position, int cars)
        {
            const PSPlayerCar& player = gs.getPlayerCar();
            const PhysicsVehicle* vehicle = player.getPhysicsVehicle();
            if(!sDashReady || !vehicle)
                return;
            const bool trial = sMode == ModeRaceTimetrial, leadfoot = WiiFiles::game() == 2;
            if(WiiFiles::game() == 1)
            {
                drawPanels(gs, *vehicle, position, cars, trial);
                return;
            }
            const u32 yellow = leadfoot ? 0xA9B8D2FF : 0xFFB400FF;
            const LapUtils& lapTimes = player.getLapUtils();
            const size_t laps = gs.getLapsCount(), onLap = std::max<size_t>(lapTimes.getCurrentLap(), 1);

            // The place, large, as on the original's plates.
            if(!trial)
            {
                const int place = std::min(std::max(position, 1), 16) - 1;
                rect(kLeft - 2, kTop - 2, 128 + 4, 44 + 4, yellow);
                displayPart(kLeft, kTop, (place % 4) * 64.0f + 1.0f, 167.0f + (place / 4) * 22.0f + 1.0f, 62.0f, 20.0f, 128.0f / 62.0f);
                text(Small, kLeft + 126, kTop + 50, 12, "OF " + number(cars), kWhite, Right);
            }

            // Laps, this lap, the last lap and the gear.
            const float w = 156.0f, x = kRight - w, line = kCellH * kZoom + 5.0f;
            float y = kTop;
            rect(x - 5, y - 5, w + 10, line * 4 + 5, yellow);
            const float at = kRight - (kCellW * kZoom + 5.0f) * 3.0f + 5.0f;
            word(x, y + 3, leadfoot ? 232 : 231, leadfoot ? 101 : 105, leadfoot ? 5 : 7, 21);// LAPS
            cell(at, y, static_cast<unsigned int>(trial ? onLap : std::min(onLap, laps)));
            if(!trial)
            {
                text(Big, at + kCellW * kZoom + 15.0f, y - 1, 15, "/", 0x0C0D18FF, Center);
                cell(kRight - kCellW * kZoom, y, static_cast<unsigned int>(laps));
            }
            y += line;
            word(x, y + 3, 250, leadfoot ? 115 : 94, leadfoot ? 5 : 6, 20);// TIME
            const bool finished = gs.getRaceFinished();
            drawTime(at, y, !gs.getRaceStarted() ? 0.0f : finished ? lapTimes.getLastLapTime() : lapTimes.getLapTime());
            y += line;
            if(leadfoot)
                displayPart(x, y + 3, 162, 141, 36, 7);// LAST LAP
            else
                word(x, y + 3, 221, 125, 7, 38);
            drawTime(at, y, lapTimes.getCurrentLap() > 1 ? lapTimes.getLastLapTime() : 0.0f);
            y += line;
            word(x, y + 3, 250, 73, leadfoot ? 5 : 6, 17);// GEAR
            const int gear = std::min(std::max(vehicle->getCarEngine().getCurrentGear(), -1), 4);
            if(leadfoot)
            {
                // Its picture has no gears of their own.
                rect(at, y, kCellW * kZoom, kCellH * kZoom, 0x0C0D18FF);
                text(Big, at + kCellW * kZoom / 2, y + 2, 13, gear < 0 ? "R" : gear == 0 ? "N" : number(gear), kWhite, Center);
            }
            else
                displayPart(at, y, 231.0f, 2.0f + (gear + 2) * 13.0f, kCellW, kCellH);

            // Not in the original outside of the car: how fast, and how hard the engine works.
            float speed = fabsf(player.getAlignedVelocitySpeedometer());
            if(!gs.isKMPh())
                speed /= 1.8f;
            const float baseY = 452.0f;
            text(Big, kRight - 44, baseY - 32, 30, number(static_cast<size_t>(speed)), kWhite, Right);
            text(Small, kRight, baseY - 18, 13, gs.isKMPh() ? "KM/H" : "MPH", yellow, Right);
            const float rpm = std::min(std::max(vehicle->getCarEngine().getEngineRPM() / 8000.0f, 0.0f), 1.0f);
            rect(kRight - 122, baseY + 2, 122, 7, 0x0C0D18C0);
            rect(kRight - 121, baseY + 3, 120 * rpm, 5, rpm > 0.88f ? kRed : yellow);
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
            rect(0, 0, 640, 480, 0x00000080);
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

        void background()
        {
            // The loading picture, dark enough to read on.
            Image* back = load(kPictures[WiiFiles::game()]);
            image(back, 0, 0, 640, 480, 0x5A5A5AFF);
            rect(0, 0, 640, 480, 0x0C0D18A0);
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
            MainSingle, MainTrial, MainRecords, MainQuit, MainCount,
            // Not on the menu until they are this game's own: a career, and a server of its own.
            MainChampionship, MainOnline
        };

        // The original's icons in the black squares, at its positions. Each picture holds four 83 line
        // states: normal, pointed at, chosen, not available. The first shows the mode, as in the original.
        enum Icon { IconMode, IconTrack, IconDriver, IconOptions, IconRace, IconExit, IconCount };
        void iconBar(const char*, Icon, unsigned int) {}

        void hint(const std::string& value)
        {
            rect(0, 370, 640, 20, kDark);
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
            const char* const names[MainCount] = {"SINGLE RACE", "TIME TRIAL", "BEST LAPS", "QUIT"};
            const char* const symbols[MainCount] = {"single", "time", "single", "single"};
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
            rows.push_back(RowUnits);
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
            const char* const labels[] = {"", "TRACK", "LEVEL", "DRIVER", "OPPONENTS", "LAPS", "GEARS", "SPEED IN", "ANTIALIASING", "CAR SHADOWS", "", "EXIT"};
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
                    const float ph = 248.0f, pw = height(picture) ? ph * width(picture) / height(picture) : 0.0f;
                    const float fit = pw > 264.0f ? 264.0f / pw : 1.0f;
                    rect(kLeft, 70, 268, 252, kDark);
                    image(picture, kLeft + 2 + (264 - pw * fit) / 2, 72 + (248 - ph * fit) / 2, pw * fit, ph * fit, driverLocked ? 0x606060FF : kWhite);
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
        image(load(kPictures[WiiFiles::game()]), 0, 0, 640, 480);
        if(WiiFiles::game() > 0)
        {
            // Their pictures have the game's name in the middle, so all of it goes below.
            const float y = WiiFiles::game() == 1 ? 386.0f : 418.0f;
            rect(0, y - 8, 640, 50, 0x000000A0);
            fitText(Big, 320, y, 22, 560, trackTitle(gs, trackIndex(gs.getTrackName())), kWhite, Center);
            fitText(Small, 320, y + 26, 13, 560, driverTitle(gs.getPlayerCar().getCharacterName()) + "  -  " +
                carTitle(gs, gs.getPlayerCar().getCharacterName()), kDim, Center);
            rect(85, y - 18, 470, 10, 0x000000C0);
            rect(87, y - 16, 466 * std::min(std::max(done, 0.0f), 1.0f), 6, kOrange);
            endScreen();
            return;
        }
        text(Big, 320, 214, 34, trackTitle(gs, trackIndex(gs.getTrackName())), kWhite, Center);
        text(Small, 320, 262, 16, driverTitle(gs.getPlayerCar().getCharacterName()) + "  -  " + carTitle(gs, gs.getPlayerCar().getCharacterName()), kDim, Center);
        if(sMode == ModeRaceTimetrial)
            text(Small, 320, 290, 16, "TIME TRIAL", kDim, Center);
#if defined(POWERSLIDE_ONLINE)
        else if(sMode == ModeRaceMulti)
            text(Small, 320, 290, 16, number(sRoom.race.mPlayers.size()) + " PLAYERS    " +
                (sRoom.race.mAISkins.empty() ? "" : number(sRoom.race.mAISkins.size()) + " COMPUTER CARS    ") + number(gs.getLapsCount()) + " LAPS", kDim, Center);
#endif
        else if(gs.isAITrack())
            text(Small, 320, 290, 16, std::string(kLevels[std::min(static_cast<int>(gs.getAIStrength()), 3)]) + "    " + number(gs.getAICountInRace()) + " OPPONENTS    " + number(gs.getLapsCount()) + " LAPS", kDim, Center);
        if(sMode == ModeRaceChampionship)
            text(Small, 320, 180, 16, "CHAMPIONSHIP RACE " + number(gs.getChampionship().getCurrentTrack() + 1) + " OF " +
                number(Championship::getTracksCount(gs.getAIStrength())), kDim, Center);
        rect(85, 381, 470, 18, 0x000000C0);
        rect(87, 383, 466 * std::min(std::max(done, 0.0f), 1.0f), 14, kOrange);
        endScreen();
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
            if(sFinishFrames > 60)
                text(Big, 320, 250, 24, "TIME  " + clock(online ? sOnline.time : gs.getPlayerCar().getLapUtils().getTotalTime()), kWhite, Center);
        }
        drawDash(gs, position, cars);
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
            rect(0, top - 10, 640, rows.size() * 25.0f + 14, kDark);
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
