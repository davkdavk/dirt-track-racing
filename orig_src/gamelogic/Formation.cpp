#include "Formation.h"
#include "DirtCareer.h"
#include "../GameState.h"
#include "../mesh/StaticMeshProcesser.h"
#include "../physics/PhysicsVehicle.h"
#include "../../wii_stubs/DirtData.h"
#include "../../wii_stubs/WiiFiles.h"
#include "../WiiDebugLog.h"

#include <algorithm>
#include <math.h>
#include <string>
#include <vector>

namespace Formation
{
    namespace
    {
        // The original counts 57 steps to the second.
        const float kSteps = 57.0f;

        // One way round the track, at a part of its width.
        struct Lane
        {
            std::vector<Ogre::Vector3> points;
            std::vector<float> from;
            float length;

            Ogre::Vector3 at(float distance) const
            {
                distance = fmodf(distance, length);
                if(distance < 0.0f)
                    distance += length;
                size_t i = std::upper_bound(from.begin(), from.end(), distance) - from.begin();
                i = i ? i - 1 : 0;
                const size_t next = (i + 1) % points.size();
                const float end = next ? from[next] : length;
                return points[i] + (points[next] - points[i]) * (end > from[i] ? (distance - from[i]) / (end - from[i]) : 0.0f);
            }

            float nearest(const Ogre::Vector3& to) const
            {
                float best = 1e18f, found = 0.0f;
                for(size_t i = 0; i < points.size(); ++i)
                {
                    const size_t next = (i + 1) % points.size();
                    const Ogre::Vector3 a = points[i], way(points[next].x - a.x, 0.0f, points[next].z - a.z);
                    const float whole = way.squaredLength();
                    const float part = whole > 0.0f ? std::min(std::max(((to.x - a.x) * way.x + (to.z - a.z) * way.z) / whole, 0.0f), 1.0f) : 0.0f;
                    const float x = a.x + way.x * part - to.x, z = a.z + way.z * part - to.z, far = x * x + z * z;
                    if(far < best)
                        best = far, found = from[i] + sqrtf(whole) * part;
                }
                return found;
            }
        };

        // Left hand, with the start at the first.
        struct Middle { Ogre::Vector3 at, left; };
        std::vector<Middle> sMiddle;

        struct Place { PhysicsVehicle* vehicle; size_t lane, row; float now, pace, behind; bool placed; Ogre::Vector3 to, facing, velocity; };

        std::vector<Lane> sLanes;
        Lane sSingle;
        std::vector<Place> sPlaces;
        bool sRolling = false, sYellow = false, sYellows = false;
        float sSpacing, sSpeed, sTime, sMoveAhead, sFaceAhead;
        float sYellowSpacing, sYellowSpeed, sYellowMove, sYellowFace, sYellowTime, sYellowWait, sHeight;
        int sSteps = 0, sWaiting = -1, sSinceYellow = 0;
        float sLeader = 0.0f;
        Flag sFlag = None;
        int sFlagSteps = 0;
        bool sLastLap = false;

        void show(Flag flag) { sFlag = flag; sFlagSteps = 0; }

        bool readMiddle(const std::string& track)
        {
            sMiddle.clear();
            std::vector<DirtData::MiddlePoint> in;
            if(!DirtData::middleOf(track, in) || in.size() < 3)
                return false;
            // The file has few points, so the way between them is rounded.
            const size_t n = in.size(), between = std::max<size_t>(1, 240 / n);
            for(size_t i = 0; i < n; ++i)
                for(size_t k = 0; k < between; ++k)
                {
                    const float t = static_cast<float>(k) / between, t2 = t * t, t3 = t2 * t;
                    float v[4], d[3];
                    for(int c = 0; c < 4; ++c)
                    {
                        const float a = in[(i + n - 1) % n].v[c], b = in[i].v[c], e = in[(i + 1) % n].v[c], f = in[(i + 2) % n].v[c];
                        v[c] = 0.5f * (2.0f * b + (e - a) * t + (2.0f * a - 5.0f * b + 4.0f * e - f) * t2 + (3.0f * b - a - 3.0f * e + f) * t3);
                        if(c < 3)
                            d[c] = 0.5f * (e - a + 2.0f * (2.0f * a - 5.0f * b + 4.0f * e - f) * t + 3.0f * (3.0f * b - a - 3.0f * e + f) * t2);
                    }
                    const float whole = std::max(sqrtf(d[0] * d[0] + d[2] * d[2]), 0.001f);
                    Middle m;
                    m.at = Ogre::Vector3(v[0], v[1], v[2]);
                    m.left = Ogre::Vector3(-d[2], 0.0f, d[0]) * (v[3] / whole);
                    sMiddle.push_back(m);
                }
            return true;
        }

        Lane laneOf(float fraction)
        {
            Lane lane;
            lane.length = 0.0f;
            for(size_t i = 0; i < sMiddle.size(); ++i)
                lane.points.push_back(sMiddle[i].at + sMiddle[i].left * (0.5f - fraction));
            for(size_t i = 0; i < lane.points.size(); ++i)
            {
                lane.from.push_back(lane.length);
                Ogre::Vector3 step = lane.points[(i + 1) % lane.points.size()] - lane.points[i];
                step.y = 0.0f;
                lane.length += step.length();
            }
            return lane;
        }

        Ogre::Vector3 whereIs(const PhysicsVehicle& vehicle)
        {
            Ogre::Vector3 at = vehicle.getVehicleSetup().mCarGlobalPos;
            at.z = -at.z;
            return at;
        }

        Ogre::Vector3 flat(Ogre::Vector3 way)
        {
            way.y = 0.0f;
            const float whole = way.length();
            return whole > 0.001f ? way / whole : Ogre::Vector3(0.0f, 0.0f, 1.0f);
        }

        bool ground(const PhysicsVehicle& vehicle, const Ogre::Vector3& at, float& height)
        {
            Ogre::Vector3 hit;
            short part, triangle;
            if(!vehicle.getTrack().performPointCollisionDetection(Ogre::Ray(Ogre::Vector3(at.x, at.y + 100.0f, at.z), Ogre::Vector3(0.0f, -400.0f, 0.0f)), hit, part, triangle))
                return false;
            height = hit.y;
            return true;
        }

        void put(Place& p, const Ogre::Vector3& to, const Ogre::Vector3& facing, const Ogre::Vector3& velocity)
        {
            const Ogre::Vector3 across(facing.z, 0.0f, -facing.x);
            float here, front, side;
            if(!ground(*p.vehicle, to, here))
                return;
            if(!ground(*p.vehicle, to + facing * 5.0f, front))
                front = here;
            if(!ground(*p.vehicle, to + across * 4.0f, side))
                side = here;
            // Stood on the slope of the ground.
            Ogre::Vector3 up = Ogre::Vector3(facing.x * 5.0f, front - here, facing.z * 5.0f).crossProduct(Ogre::Vector3(across.x * 4.0f, side - here, across.z * 4.0f));
            up.normalise();
            if(up.y < 0.0f)
                up = -up;
            up.z = -up.z;
            Ogre::Quaternion spin, tilt;
            spin.FromAngleAxis(Ogre::Radian(atan2f(-facing.x, facing.z)), Ogre::Vector3::UNIT_Y);
            Ogre::Vector3 axis = Ogre::Vector3::UNIT_Y.crossProduct(up);
            const float sine = axis.length();
            tilt = Ogre::Quaternion::IDENTITY;
            if(sine > 0.001f && up.y > 0.5f)
                tilt.FromAngleAxis(Ogre::Radian(asinf(std::min(sine, 1.0f))), axis / sine);
            p.vehicle->repositionTo(Ogre::Vector3(to.x, here + sHeight, -to.z), tilt * spin);
            p.vehicle->setLinearImpulse(velocity * p.vehicle->getVehicleSetup().mChassisMass);
        }

        PhysicsVehicle* vehicleOf(GameState& gs, size_t q)
        {
            return q < gs.getAICountInRace() ? gs.getAICar(q).getPhysicsVehicle() : gs.getPlayerCar().getPhysicsVehicle();
        }

        float progress(GameState& gs, size_t q)
        {
            const LapUtils& lap = q < gs.getAICountInRace() ? gs.getAICar(q).getLapUtils() : gs.getPlayerCar().getLapUtils();
            return static_cast<float>(lap.getCurrentLap()) + lap.getLapPosition();
        }

        void startYellow(GameState& gs)
        {
            const size_t count = gs.getAICountInRace() + 1;
            std::vector<std::pair<float, size_t> > order;
            for(size_t q = 0; q < count; ++q)
                if(vehicleOf(gs, q))
                    order.push_back(std::make_pair(-progress(gs, q), q));
            if(order.size() < 2)
                return;
            std::sort(order.begin(), order.end());
            sPlaces.clear();
            float before = 0.0f;
            for(size_t i = 0; i < order.size(); ++i)
            {
                Place p;
                p.vehicle = vehicleOf(gs, order[i].second);
                p.lane = 0;
                p.row = i;
                p.now = sSingle.nearest(whereIs(*p.vehicle));
                // Everybody behind the one before, however many rounds that is.
                if(i == 0)
                    sLeader = p.now;
                else
                    while(p.now > before)
                        p.now -= sSingle.length;
                before = p.now;
                Ogre::Vector3 velocity = p.vehicle->getLinearImpulse() * p.vehicle->getVehicleSetup().mChassisInvMass;
                p.pace = velocity.length() * 54.15f;
                p.behind = p.now;
                p.placed = true;
                sPlaces.push_back(p);
            }
            sYellow = true;
            sSteps = 0;
            sWaiting = -1;
            show(Yellow);
            WiiDebugLog("[FLAG] yellow\n");
        }
    }

    bool begin(GameState& gs, bool rolling, bool yellowFlags)
    {
        end();
        if(WiiFiles::game() > 1 || !readMiddle(gs.getTrackName()))
            return false;
        DirtData::Settings s, rules;
        if(!DirtData::settings("data/tracks/" + gs.getTrackName() + "/track.str", s))
            return false;
        DirtData::settings(WiiFiles::game() == 1 ? "data/dtr2.str" : "data/dtr.str", rules);
        std::string kind;
        for(size_t q = 0; q < DirtData::skins().size(); ++q)
            if(DirtData::skins()[q].folder == gs.getPlayerCar().getCharacterName())
                for(size_t c = 0; c < DirtData::cars().size(); ++c)
                    if(DirtData::cars()[c].folder == DirtData::skins()[q].car)
                        kind = DirtData::cars()[c].kind;
        for(size_t i = 0; i < kind.size(); ++i)
            kind[i] = static_cast<char>(tolower(kind[i]));
        const int which = kind.find("late") != std::string::npos ? 2 : kind.find("prod") != std::string::npos || kind.find("modified") != std::string::npos ? 1 : 0;
        // Slower cars go round slower.
        const float slower = which == 2 ? 1.0f : which == 1 ? 0.8f : 0.65f;
        sHeight = which == 2 ? 4.8f : which == 1 ? 2.9f : 4.3f;
        const std::string in = "rolling start", under = "yellow flag";
        float left = s.number(in, "left fraction", 0.6f), right = s.number(in, "right fraction", 0.7f);
        sSpacing = s.number(in, "forward spacing", 50.0f);
        sSpeed = s.number(in, "speed", 140.0f) * slower;
        sTime = s.number(in, "time", 6.0f);
        sMoveAhead = s.number(in, "movement lookahead", 160.0f);
        sFaceAhead = s.number(in, "facing lookahead", 220.0f);
        const int wide = std::min(std::max(static_cast<int>(s.number(in, "car width", 2.0f)), 1), 10);
        // On the narrow tracks the numbers put the cars into one another.
        float across = 0.0f;
        for(size_t i = 0; i < sMiddle.size(); ++i)
            across += sMiddle[i].left.length() / sMiddle.size();
        if(wide > 1 && across > 1.0f)
        {
            const float least = 12.0f * (wide - 1) / across, middle = (left + right) * 0.5f;
            if(right - left < least)
            {
                left = std::max(middle - least * 0.5f, 0.05f);
                right = std::min(left + least, 0.95f);
            }
        }
        sYellowSpacing = s.number(under, "spacing", 40.0f);
        sYellowSpeed = s.number(under, "speed", 120.0f) * slower;
        sYellowMove = s.number(under, "movement lookahead", 100.0f);
        sYellowFace = s.number(under, "facing lookahead", 260.0f);
        sYellowTime = rules.number("yellow flag info", "duration", 15.0f);
        sYellowWait = rules.number("yellow flag info", "delay", 3.0f);
        sSingle = laneOf(s.number(under, "fraction", 0.65f));
        sYellows = yellowFlags;
        sSinceYellow = 0;
        sLastLap = false;
        if(!rolling)
            return false;
        for(int i = 0; i < wide; ++i)
            sLanes.push_back(laneOf(left + (wide > 1 ? (right - left) * i / (wide - 1) : 0.0f)));
        const size_t count = gs.getAICountInRace() + 1;
        for(size_t q = 0; q < count; ++q)
        {
            Place p;
            p.vehicle = vehicleOf(gs, q);
            size_t slot = q;
            if(DirtCareer::race().on)
            {
                const size_t own = DirtCareer::race().place;
                slot = q == count - 1 ? own : q < own ? q : q + 1;
            }
            p.lane = slot % wide;
            p.row = slot / wide;
            p.pace = sSpeed;
            p.now = p.behind = 0.0f;
            p.placed = false;
            if(p.vehicle)
                sPlaces.push_back(p);
        }
        sRolling = true;
        sSteps = 0;
        // Where they start is known now, so that the first picture has them there.
        step(gs);
        for(size_t i = 0; i < sPlaces.size(); ++i)
        {
            put(sPlaces[i], sPlaces[i].to, sPlaces[i].facing, sPlaces[i].velocity);
            sPlaces[i].placed = true;
        }
        for(size_t q = 0; q < gs.getAICountInRace(); ++q)
            gs.getAICar(q).getLapUtils().startElsewhere();
        gs.getPlayerCar().getLapUtils().startElsewhere();
        WiiDebugLog("[FLAG] rolling start: %d wide, speed %.0f, %.0f s, lane %.0f long\n", wide, sSpeed, sTime, sLanes[0].length);
        return true;
    }

    void end()
    {
        sRolling = sYellow = sYellows = false;
        sPlaces.clear();
        sLanes.clear();
        sWaiting = -1;
        sFlag = None;
        sFlagSteps = 0;
    }

    bool rolling() { return sRolling; }
    bool yellow() { return sYellow; }
    bool leads() { return sRolling || sYellow; }
    bool ready() { return !sRolling || sSteps >= sTime * kSteps; }

    void step(GameState& gs)
    {
        ++sFlagSteps;
        if(sRolling && gs.getRaceStarted())
        {
            sRolling = false;
            sPlaces.clear();
            show(Green);
        }
        if(sRolling)
        {
            const float left = sTime - sSteps / kSteps;
            for(size_t i = 0; i < sPlaces.size(); ++i)
            {
                Place& p = sPlaces[i];
                const Lane& lane = sLanes[p.lane];
                p.now = lane.length - left * sSpeed - p.row * sSpacing;
                p.to = lane.at(p.now);
                const Ogre::Vector3 at = p.placed ? whereIs(*p.vehicle) : p.to;
                p.velocity = flat(lane.at(p.now + sMoveAhead) - at) * (sSpeed / kSteps);
                p.facing = flat(lane.at(p.now + sFaceAhead) - at);
            }
            ++sSteps;
            return;
        }
        if(sYellow)
        {
            const float gone = sSteps / kSteps;
            for(size_t i = 0; i < sPlaces.size(); ++i)
            {
                Place& p = sPlaces[i];
                const Ogre::Vector3 at = whereIs(*p.vehicle);
                float now = sSingle.nearest(at);
                // On the same round as before.
                while(now - p.now > sSingle.length * 0.5f) now -= sSingle.length;
                while(p.now - now > sSingle.length * 0.5f) now += sSingle.length;
                p.now = now;
                p.pace = p.pace * 0.99f + sYellowSpeed * 0.01f;
                const float target = sLeader + gone * sYellowSpeed - i * sYellowSpacing;
                float speed = p.pace * (1.0f + 10.0f * (target - now) / sSingle.length);
                speed = std::max(std::min(speed, std::max(100.0f, p.pace + 20.0f)), 1.0f);
                p.velocity = flat(sSingle.at(now + sYellowMove) - at) * (speed / kSteps);
                p.facing = flat(sSingle.at(now + sYellowFace) - at);
            }
            if(++sSteps >= sYellowTime * kSteps)
            {
                sYellow = false;
                sPlaces.clear();
                sSinceYellow = 0;
                show(Green);
                WiiDebugLog("[FLAG] green again\n");
            }
            return;
        }
        if(!gs.getRaceStarted())
            return;
        ++sSinceYellow;
        if(DirtCareer::race().on)
            if(const PhysicsVehicle* const own = gs.getPlayerCar().getPhysicsVehicle())
            {
                // A knock changes the speed far quicker than the engine or the brakes can.
                static Ogre::Vector3 sBefore = Ogre::Vector3::ZERO;
                Ogre::Vector3 now = own->getLinearImpulse() * own->getVehicleSetup().mChassisInvMass;
                now.y = 0.0f;
                const float jump = (now - sBefore).length();
                if(sSinceYellow > 1 && jump > 0.25f)
                    DirtCareer::race().hits += (jump - 0.25f) * kSteps;
                sBefore = now;
            }
        if(sWaiting > 0 && --sWaiting == 0 && !gs.getRaceFinished())
            startYellow(gs);
        // White for the last round of the first car, and checkered at the end of the player's.
        const float last = static_cast<float>(gs.getLapsCount());
        if(!sLastLap && last > 1.0f)
            for(size_t q = 0; q <= gs.getAICountInRace(); ++q)
                if(vehicleOf(gs, q) && progress(gs, q) >= last)
                {
                    sLastLap = true;
                    show(White);
                    break;
                }
        if(gs.getRaceFinished() && sFlag != Checkered)
            show(Checkered);
        if(sFlag != None && sFlag != Checkered && sFlagSteps > 5 * kSteps)
            sFlag = None;
    }

    void lead(PhysicsVehicle& vehicle)
    {
        for(size_t i = 0; i < sPlaces.size(); ++i)
        {
            Place& p = sPlaces[i];
            if(p.vehicle != &vehicle)
                continue;
            const InitialVehicleSetup& setup = vehicle.getVehicleSetup();
            const Ogre::Vector3 has = vehicle.getLinearImpulse();
            Ogre::Vector3 add = (p.velocity - has * setup.mChassisInvMass) * 0.48f;
            if(sRolling)
                add += (p.to - whereIs(vehicle)) * 0.0576f;
            add.y = 0.0f;
            vehicle.setLinearImpulse(has + add * setup.mChassisMass);
            vehicle.turnTowards(atan2f(-p.facing.x, p.facing.z), 0.12f);
            return;
        }
    }

    void stopped(const GameState& gs)
    {
        if(!sYellows || sYellow || sWaiting > 0 || sLastLap || !gs.getRaceStarted() || gs.getRaceFinished())
            return;
        if(sSinceYellow < 20 * static_cast<int>(kSteps))
            return;
        sWaiting = std::max(1, static_cast<int>(sYellowWait * kSteps));
    }

    Flag flag(int& steps)
    {
        steps = sFlagSteps;
        return sRolling ? None : sFlag;
    }
}
