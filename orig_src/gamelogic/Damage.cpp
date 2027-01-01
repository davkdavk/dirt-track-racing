#include "Damage.h"
#include "Formation.h"
#include "../GameState.h"
#include "../physics/PhysicsVehicle.h"
#include "../../wii_stubs/DirtData.h"
#include "../../wii_stubs/WiiFiles.h"
#include "../WiiDebugLog.h"

#include <algorithm>
#include <map>
#include <math.h>
#include <string>
#include <vector>

namespace Damage
{
    namespace
    {
        struct Car
        {
            float body[8], most;
            double engine, gearbox;
            bool broken, human, moved;
            int over;
            Ogre::Vector3 before;
        };
        std::map<const PhysicsVehicle*, Car> sCars;
        int sLevel = None, sBroken = 0;
        float sLength = 1.0f, sComputers = 1.0f;
        bool sToComputers = true;
        const GameState* sGame = NULL;

        // How each of the games counts a knock.
        struct Rules { float scale, from, power, engine, in, mostIn, toeFront, toeRear; };
        const Rules kRules[2] = {{3.0f, 0.8f, 1.5f, 0.8f, 0.8f, 0.6f, 0.5f, 0.2f}, {1.1f, 0.45f, 1.3f, 0.75f, 0.5f, 0.5f, 0.35f, 0.15f}};
        const Rules& rules() { return kRules[WiiFiles::game() == 1 ? 1 : 0]; }

        // Into the car's own right, up and ahead.
        Ogre::Vector3 own(const PhysicsVehicle& vehicle, const Ogre::Vector3& v)
        {
            Ogre::Matrix3 rot;
            vehicle.getVehicleSetup().mCarRot.ToRotationMatrix(rot);
            return Ogre::Vector3(Ogre::Vector3(rot[0][0], rot[1][0], -rot[2][0]).dotProduct(v), Ogre::Vector3(rot[0][1], rot[1][1], -rot[2][1]).dotProduct(v),
                Ogre::Vector3(-rot[0][2], -rot[1][2], rot[2][2]).dotProduct(v));
        }

        void breakDown(Car& c, const char* why)
        {
            if(c.broken)
                return;
            c.broken = true;
            ++sBroken;
            WiiDebugLog("[DAMAGE] %s is out: %s (engine %.2f gearbox %.2f)\n", c.human ? "the player" : "a car", why, static_cast<float>(c.engine), static_cast<float>(c.gearbox));
        }

        void knock(PhysicsVehicle& vehicle, Car& c, const Ogre::Vector3& where, float speed)
        {
            if(!c.human && !sToComputers)
                return;
            const Rules& r = rules();
            speed *= r.scale;
            if(speed <= r.from)
                return;
            float much = powf(speed - r.from, r.power);
            if(!c.human)
                much *= sComputers;
            float angle = atan2f(where.z, where.x);
            if(angle < 0.0f)
                angle += 2.0f * Ogre::Math::PI;
            // From the right, over the front, to the left and the back.
            const int part = std::min(std::max(static_cast<int>(angle / (Ogre::Math::PI * 0.25f)), 0), 7);
            c.body[part] += much;
            if(c.human)
                WiiDebugLog("[DAMAGE] part %d by %.2f to %.2f of %.0f\n", part, much, c.body[part], c.most);
            if(part == 1 || part == 2)
                c.engine = std::min(1.0, c.engine + much * r.engine / c.most);
            else
            {
                // RR, RL, FR, FL
                const int wheel = part == 0 ? 2 : part == 3 ? 3 : part == 4 ? 1 : 0;
                vehicle.bendWheel(wheel, much / c.most * r.in, r.mostIn, much / c.most * (wheel >= 2 ? r.toeFront : r.toeRear));
            }
            if(c.body[part] > c.most)
                breakDown(c, "the body");
        }
    }

    void begin(GameState& gs, int level, float length)
    {
        end();
        if(level <= None || WiiFiles::game() > 1)
            return;
        sLevel = level;
        sLength = std::max(length, 0.01f);
        sGame = &gs;
        DirtData::Settings all;
        DirtData::settings(WiiFiles::game() == 1 ? "data/dtr2.str" : "data/dtr.str", all);
        sToComputers = all.number("", "apply damage to ais", 1.0f) != 0.0f;
        sComputers = all.number("", "ai damage multip", 1.0f);
        for(size_t q = 0; q <= gs.getAICountInRace(); ++q)
        {
            const bool human = q == gs.getAICountInRace();
            const std::string skin = human ? gs.getPlayerCar().getCharacterName() : gs.getAICar(q).getCharacterName();
            const PhysicsVehicle* const vehicle = human ? gs.getPlayerCar().getPhysicsVehicle() : gs.getAICar(q).getPhysicsVehicle();
            if(!vehicle)
                continue;
            Car c;
            std::fill(c.body, c.body + 8, 0.0f);
            c.engine = c.gearbox = 0.0;
            c.broken = c.moved = false;
            c.human = human;
            c.over = 0;
            c.most = 10.0f;
            for(size_t s = 0; s < DirtData::skins().size(); ++s)
                if(DirtData::skins()[s].folder == skin)
                {
                    DirtData::Settings file;
                    if(DirtData::settings("data/cars/" + DirtData::skins()[s].car + "/car.str", file))
                    {
                        const std::vector<float> most = file.numbers("damage", "damage tol");
                        if(most.size() >= static_cast<size_t>(level))
                            c.most = most[level - 1];
                    }
                    break;
                }
            if(const DirtData::Parts* const parts = human ? DirtData::playerParts() : NULL)
            {
                c.engine = 1.0 - parts->engineCondition;
                c.gearbox = 1.0 - parts->gearboxCondition;
                for(int i = 0; i < 8; ++i)
                    c.body[i] = (1.0f - parts->body[i]) * c.most;
            }
            sCars[vehicle] = c;
        }
    }

    void end()
    {
        sCars.clear();
        sLevel = None;
        sBroken = 0;
        sGame = NULL;
    }

    bool on() { return sLevel != None; }

    void step(PhysicsVehicle& vehicle)
    {
        if(sLevel == None || !sGame->getRaceStarted())
            return;
        const std::map<const PhysicsVehicle*, Car>::iterator found = sCars.find(&vehicle);
        if(found == sCars.end())
            return;
        Car& c = found->second;
        const Ogre::Vector3 now = vehicle.getLinearImpulse();
        // While they are led along, they are pulled about more than any knock could.
        if(sGame->getRaceFinished() || Formation::leads())
        {
            c.moved = false;
            return;
        }
        if(c.human)
        {
            // Only the player's engine wears. Above 8000 turns it wears ten times as fast and more, and not for long if it is
            // allowed to go on.
            const float turns = vehicle.getCarEngine().getEngineRPM();
            c.over = turns > (WiiFiles::game() == 1 ? 8000.0f : 8700.0f) ? c.over + 1 : 0;
            if(sLevel == Full && c.over > 228)
            {
                c.engine = 1.0;
                breakDown(c, "too many turns");
            }
            if(turns > 8000.0f)
            {
                const double over = (turns - 8000.0f) / 1500.0;
                c.engine += ((1.0 - over) * 1e-7 + over * 1e-6) / sLength;
            }
            c.gearbox += 1e-7 / sLength;
            if(c.engine > 1.0)
            {
                c.engine = 1.0;
                breakDown(c, "the engine");
            }
            if(c.gearbox > 1.0)
            {
                c.gearbox = c.engine = 1.0;
                breakDown(c, "the gearbox");
            }
        }
        if(c.moved)
        {
            const Ogre::Vector3 lost = own(vehicle, c.before - now);
            if(vehicle.getContacts() > 2)
            {
                // On its roof.
                Ogre::Matrix3 rot;
                vehicle.getVehicleSetup().mCarRot.ToRotationMatrix(rot);
                if(sLevel == Full && rot[1][1] < 0.0f && !c.broken)
                    knock(vehicle, c, lost, c.most);
            }
            // What the wheels and the engine can do is no knock.
            else if(lost.x * lost.x + lost.z * lost.z > 100.0f || lost.y > 50.0f || lost.y < -30.0f)
                knock(vehicle, c, lost, 2.0f * lost.length() * vehicle.getVehicleSetup().mChassisInvMass);
        }
        c.before = now;
        c.moved = true;
    }

    void touched(PhysicsVehicle& vehicle, const Ogre::Vector3& where, const Ogre::Vector3& impulse)
    {
        if(sLevel == None || sGame->getRaceFinished() || Formation::leads())
            return;
        const std::map<const PhysicsVehicle*, Car>::iterator found = sCars.find(&vehicle);
        if(found == sCars.end() || impulse.dotProduct(where) >= 0.0f)
            return;
        knock(vehicle, found->second, own(vehicle, where), impulse.length() * vehicle.getVehicleSetup().mChassisInvMass);
    }

    float power(const PhysicsVehicle& vehicle)
    {
        const std::map<const PhysicsVehicle*, Car>::const_iterator found = sCars.find(&vehicle);
        if(found == sCars.end() || found->second.engine <= 0.5)
            return 1.0f;
        // The second half of the damage takes up to four fifths of it.
        return 1.0f - 0.8f * static_cast<float>((found->second.engine - 0.5) * 2.0);
    }

    bool broken(const PhysicsVehicle& vehicle)
    {
        const std::map<const PhysicsVehicle*, Car>::const_iterator found = sCars.find(&vehicle);
        return found != sCars.end() && found->second.broken;
    }

    int brokenCars() { return sBroken; }

    bool condition(const PhysicsVehicle& vehicle, Condition& out)
    {
        const std::map<const PhysicsVehicle*, Car>::const_iterator found = sCars.find(&vehicle);
        if(found == sCars.end())
            return false;
        const Car& c = found->second;
        for(int i = 0; i < 8; ++i)
            out.body[i] = std::min(std::max(1.0f - c.body[i] / c.most, 0.0f), 1.0f);
        out.side[0] = std::min(out.body[1], out.body[2]);
        out.side[1] = std::min(out.body[3], out.body[4]);
        out.side[2] = std::min(out.body[0], out.body[7]);
        out.side[3] = std::min(out.body[5], out.body[6]);
        out.engine = std::max(0.0f, static_cast<float>(1.0 - c.engine));
        out.gearbox = std::max(0.0f, static_cast<float>(1.0 - c.gearbox));
        return true;
    }
}
