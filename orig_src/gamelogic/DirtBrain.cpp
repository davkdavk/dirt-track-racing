#include "DirtBrain.h"

#include "../WiiDebugLog.h"
#include "../../wii_stubs/DirtData.h"
#include "../../wii_stubs/WiiFiles.h"

#include <algorithm>
#include <cmath>
#include <stdlib.h>
#include <string.h>

// pace: how fast to go there at most. 1 is as fast as it can.
struct DirtBrainPoint { Ogre::Vector3 position, tangent; float bend, pace; };
struct DirtBrainLine
{
    std::vector<DirtBrainPoint> points;
    float chance;// that a car picks it when it changes line
};

struct DirtBrainNet
{
    struct Node { unsigned short from[5], curve; float weight[5], first; };
    struct Curve { float scale, table[21]; };
    std::vector<Node> nodes;
    Curve curves[5];
};

struct DirtBrain::Track
{
    DirtBrainLine lines[4];
    std::vector<DirtBrainNet> nets;// one for each place on the grid
    float reach, reachSlow;// the two numbers after the list in select.txt
    float raceSkill, raceSkillLow, pureSkill, productionSkill;
    float arcade[3], arcadeMod[3];// for easy handling: stocks, the middle class, late models
    float edgeSide;// 1 if the inside edge, line 3, is on the left of who drives, -1 if on the right
};

namespace
{
    const size_t kGrid = 16;
    // Leadfoot's nets see a little less. The first nodes after the inputs are throttle, steering, and how far to look, near
    // and far; one more, then those in between.
    size_t inputs() { return WiiFiles::game() == 2 ? 18 : 20; }
    size_t nodes() { return inputs() + 13; }

    bool readFile(const std::string& path, std::vector<unsigned char>& out)
    {
        size_t size = 0;
        if(!WiiFiles::find(path, size) || size == 0)
            return false;
        out.resize(size);
        return WiiFiles::read(path, &out[0], size);
    }

    unsigned int word(const std::vector<unsigned char>& in, size_t at)
    {
        return at + 4 > in.size() ? 0u : in[at] | (in[at + 1] << 8) | (in[at + 2] << 16) | (static_cast<unsigned int>(in[at + 3]) << 24);
    }

    float real(const std::vector<unsigned char>& in, size_t at)
    {
        const unsigned int v = word(in, at);
        float f;
        memcpy(&f, &v, 4);
        return f;
    }

    // The original's memory as it was: a head, the nodes, five curves, some settings, and where each node's inputs come from.
    bool readNet(const std::string& path, DirtBrainNet& net)
    {
        std::vector<unsigned char> in;
        const size_t head = 0x7C, node = 0x74, curve = 0x7C, rest = 0x24, link = 24;
        if(!readFile(path, in) || word(in, 4) != inputs() || word(in, 8) != nodes() ||
           in.size() < head + nodes() * (node + link) + 5 * curve + rest)
            return false;
        const size_t curves = head + nodes() * node, links = curves + 5 * curve + rest;
        net.nodes.resize(nodes());
        for(size_t i = 0; i < nodes(); ++i)
        {
            DirtBrainNet::Node& n = net.nodes[i];
            n.first = real(in, head + i * node);
            for(size_t k = 0; k < 5; ++k)
            {
                n.weight[k] = real(in, head + i * node + 8 + k * 16);
                const unsigned int from = word(in, links + i * link + k * 4);
                if(from >= nodes())
                    return false;
                n.from[k] = static_cast<unsigned short>(from);
            }
            const unsigned int which = word(in, links + i * link + 20);
            if(which >= 5)
                return false;
            n.curve = static_cast<unsigned short>(which);
        }
        for(size_t c = 0; c < 5; ++c)
        {
            net.curves[c].scale = real(in, curves + c * curve);
            for(size_t k = 0; k < 21; ++k)
                net.curves[c].table[k] = real(in, curves + c * curve + 0x24 + k * 4);
        }
        return true;
    }

    // How Dirt Track Racing 2 makes a level into a pace.
    float eased(float d)
    {
        static const float kTable[11] = {0.0f, 0.025f, 0.058f, 0.096f, 0.146f, 0.204f, 0.276f, 0.364f, 0.484f, 0.662f, 1.0f};
        if(d >= 1.0f)
            return d;
        d = d < 0.0f ? 0.0f : d * 10.0f;
        const int i = std::min(static_cast<int>(d), 9);
        return kTable[i] + (kTable[i + 1] - kTable[i]) * (d - static_cast<float>(i));
    }

    float sStrongest = 0.0f;// of the drivers in this race

    float clamp(float v, float low, float high) { return v < low ? low : v > high ? high : v; }

    // As the original does it: 0.1 / (0.1 + v), with v's sign.
    float nearness(float v) { return v < 0.0f ? 0.1f / (v - 0.1f) : 0.1f / (v + 0.1f); }
}

DirtBrain::TrackPtr DirtBrain::load(const std::string& name)
{
    sStrongest = 0.0f;
    const std::string folder = "data/tracks/" + name + "/";
    std::shared_ptr<Track> track = std::make_shared<Track>();
    std::vector<unsigned char> in;
    if(!readFile(folder + "ai/chareasy/rec", in))
        return TrackPtr();
    for(int line = 0; line < 4; ++line)
        track->lines[line].chance = line == 0 ? 0.25f : 0.0f;
    size_t at = 0;
    for(int line = 0; line < 4 && at + 4 <= in.size(); ++line)
    {
        // Dirt Track Racing 2 writes the count below zero, and one number more with each point.
        // Leadfoot has what kind it is, 2, before the number.
        const bool stadium = WiiFiles::game() == 2;
        if(stadium)
            at += 4;
        const int written = static_cast<int>(word(in, at));
        const size_t count = static_cast<size_t>(abs(written)), each = written < 0 || stadium ? 32 : 28;
        at += 4;
        if(count > 1000 || at + count * each > in.size())
            break;
        for(size_t i = 0; i < count; ++i, at += each)
        {
            DirtBrainPoint p;
            p.position = Ogre::Vector3(real(in, at), real(in, at + 4), real(in, at + 8));
            p.tangent = Ogre::Vector3(real(in, at + 12), real(in, at + 16), real(in, at + 20));
            p.bend = stadium ? 0.0f : real(in, at + 24);
            p.pace = stadium ? real(in, at + 24) : written < 0 ? real(in, at + 28) : 1.0f;
            track->lines[line].points.push_back(p);
        }
    }
    if(track->lines[0].points.size() < 3)
        return TrackPtr();
    // Some of Leadfoot's tracks have the edge on the right. The line that everybody drives is inside of it either way.
    track->edgeSide = 1.0f;
    const std::vector<DirtBrainPoint>& edge = track->lines[3].points;
    if(edge.size() > 3)
    {
        int over = 0;
        for(const DirtBrainPoint& p : track->lines[0].points)
        {
            const DirtBrainPoint* nearest = &edge[0];
            for(const DirtBrainPoint& e : edge)
                if(e.position.squaredDistance(p.position) < nearest->position.squaredDistance(p.position))
                    nearest = &e;
            const Ogre::Vector3 to = nearest->position - p.position;
            over += to.x * nearest->tangent.z - nearest->tangent.x * to.z > 0.0f ? 1 : -1;
        }
        if(over > 0)
            track->edgeSide = -1.0f;
    }

    std::vector<unsigned char> list;
    if(WiiFiles::game() == 2)
    {
        DirtData::Settings which;
        if(!DirtData::settings(folder + "ai/chareasy/select.str", which))
            DirtData::settings("data/ai/select.str", which);
        const std::string text = which.get("AI Params", "Slot Numbers", "{0}");
        list.assign(text.begin(), text.end());
    }
    else if(!readFile(folder + "ai/chareasy/select.txt", list) && !readFile("data/ai/select.txt", list))
        return TrackPtr();
    list.push_back(0);
    const char* text = reinterpret_cast<const char*>(&list[0]);
    std::vector<float> numbers;
    while(*text)
    {
        char* end;
        const float v = strtof(text, &end);
        if(end == text)
            ++text;
        else
            numbers.push_back(v), text = end;
    }
    track->nets.resize(kGrid);
    for(size_t i = 0; i < kGrid; ++i)
    {
        char path[32];
        snprintf(path, sizeof(path), "data/ai/slot%d", i < numbers.size() ? static_cast<int>(numbers[i]) : 0);
        if(!readNet(path, track->nets[i]))
        {
            WiiDebugLog("[AI] %s is not one of these drivers\n", path);
            return TrackPtr();
        }
    }
    track->reach = numbers.size() > kGrid ? numbers[kGrid] : 1.0f;
    track->reachSlow = numbers.size() > kGrid + 1 ? numbers[kGrid + 1] : 1.0f;

    DirtData::Settings own, all;
    DirtData::settings(folder + "track.str", own);
    DirtData::settings("data/ai/ai_difficulty.str", all);
    const char* const section = "AI lap times";
    track->raceSkill = own.number(section, "race difficulty", 1.0f);
    track->pureSkill = own.number(section, "pure difficulty", track->raceSkill * all.number(section, "pure difficulty", 1.0f));
    track->productionSkill = own.number(section, "prod difficulty", track->raceSkill * all.number(section, "prod difficulty", 1.0f));
    //451790: the second line has its own, and easy handling too.
    track->raceSkillLow = own.number(section, "race difficulty2", track->raceSkill);
    const float arcade = own.number(section, "arcade difficulty", all.number(section, "arcade difficulty", 0.7f)), mod = own.number(section, "arcade mod", all.number(section, "arcade mod", 0.65f));
    track->arcade[2] = arcade;
    track->arcadeMod[2] = mod;
    track->arcade[0] = own.number(section, "pure arcade difficulty", all.number(section, "pure arcade difficulty", arcade));
    track->arcadeMod[0] = own.number(section, "pure arcade mod", all.number(section, "pure arcade mod", mod));
    track->arcade[1] = own.number(section, "prod arcade difficulty", all.number(section, "prod arcade difficulty", arcade));
    track->arcadeMod[1] = own.number(section, "prod arcade mod", all.number(section, "prod arcade mod", mod));
    WiiDebugLog("[AI] original drivers: lines %u %u, skill %.2f %.2f %.2f\n", static_cast<unsigned int>(track->lines[0].points.size()),
        static_cast<unsigned int>(track->lines[1].points.size()), track->raceSkill, track->pureSkill, track->productionSkill);
    return track;
}

DirtBrain::DirtBrain() : mNet(0), mSlot(0), mSteps(0), mSeed(1), mLine(0), mNextLine(0), mBlend(0.0f), mMostThrottle(1.0f), mReach(1.0f),
    mPower(1.0f), mLevel(1.0f), mSense(15.0f), mSteer(0.0f), mLineTime(0), mInAir(0), mSpeed(0.75f), mPowerSense(0.0985f), mWall(0.0f), mWallSteer(0.0f), mHoldBack(0.0f), mAside(0.0f),
    mLastRight(Ogre::Vector3::ZERO), mPlaced(false), mSettled(false), mBase(1.0f), mNow(1.0f), mWander(0.0f), mMostPower(1.0f), mPureOrNot(2)
{
    for(int i = 0; i < kLines; ++i)
        mPlace[i] = mScan[i] = 0;
}

void DirtBrain::start(const TrackPtr& track, size_t slot, float skill, const std::string& kind)
{
    *this = DirtBrain();
    mTrack = track;
    mSlot = static_cast<unsigned int>(slot);
    mNet = slot % kGrid;
    mSeed = 7919u * (mSlot + 1u) + 12345u;
    //434D30
    float d = skill;
    if(track.get())
        d *= kind.find("pure") != std::string::npos ? track->pureSkill : kind.find("production") != std::string::npos ? track->productionSkill : track->raceSkill;
    mReach = d > 1.0f ? 1.0f + (d - 1.0f) * 0.05f : 0.8f + 0.2f * d;
    mMostThrottle = d > 1.0f ? 1.0f : 0.55f + 0.45f * d;
    mPower = d > 1.0f ? 1.0f + (d - 1.0f) * 0.6f : 1.0f;
    mLevel = d;
    if(WiiFiles::game() == 1)
    {
        mLevel = skill;
        mLine = static_cast<int>(mSlot & 1u);
        mLineTime = static_cast<int>(random(0.0f, 1.0f) * 1500.0f);
        if(track.get() && track->lines[mLine].points.size() < 3)
            mLine = 0;
    }
    else if(WiiFiles::game() == 2 && d <= 1.0f)
    {
        mReach = 0.85f + 0.15f * d;
        mMostThrottle = 0.52f + 0.48f * d;
    }
    if(!track.get())
        return;
    const DirtBrainNet& net = track->nets[mNet];
    mOut.resize(net.nodes.size());
    for(size_t i = 0; i < mOut.size(); ++i)
        mOut[i] = net.nodes[i].first + random(-1.0f, 1.0f);
}

void DirtBrain::pace(Before before, float howHard)
{
    //451A60
    if(WiiFiles::game() != 1 || !mSettled || !mTrack.get())
        return;
    const float kind = mPureOrNot == 0 ? mTrack->pureSkill : mPureOrNot == 1 ? mTrack->productionSkill : mLine ? mTrack->raceSkillLow : mTrack->raceSkill;
    const float early = std::max((12.0f - mSteps / 57.0f) / 12.0f, 0.0f);
    float d = (mBase * (1.0f - early) + sStrongest * early) * kind + 0.05f * early;
    mWander = clamp(mWander + (random(0.0f, 1.0f) - 0.5f) * 0.002f, -0.02f, 0.04f);
    d = std::max(d - mWander, 0.0f);
    mNow = d;
    if(before == Computer && howHard < mNow)
        d += 0.085f;
    else if(before == Player)
        d += 0.003f;
    d = eased(d);
    mMostThrottle = std::min(0.15f + 0.85f * d, 1.0f);
    mReach = 0.8f + 0.2f * d;
    mPower = (d > 1.0f ? 1.0f + (d - 1.0f) * 0.6f : 1.0f) * mMostPower;
    mSense = d < 1.0f ? 15.0f * (2.0f - d) : 15.0f;
}

void DirtBrain::settle(float engine, float hardness, float realism)
{
    if(mSettled)
        return;
    mSettled = true;
    if(WiiFiles::game() == 1)
    {
        //451A60, 451D20. All computer cars have the strongest class's engine, and the level takes the difference off.
        const float more = 710.0f / engine;
        const int kind = engine < 500.0f ? 0 : engine < 660.0f ? 1 : 2;
        mPureOrNot = kind;
        float d = 1.0f;
        if(mTrack.get())
        {
            const float easy = ((1.0f - more) * 0.32857f + 1.0f) * mTrack->arcade[kind], real = (1.0f - mTrack->arcadeMod[kind]) * hardness + mTrack->arcadeMod[kind] * realism;
            d = easy + real * (1.0f - easy);
        }
        mBase = mLevel * (d + (more - 1.0f) * -0.2236f);
        mMostPower = (1.0f + hardness * 0.3f) * more;
        sStrongest = std::max(sStrongest, mBase);
        pace(Nobody, 0.0f);
        return;
    }
    if(WiiFiles::game() == 2)
    {
        mPower *= 172.0f / engine;
        return;
    }
    mPower *= 1.0f + hardness * 0.3f;
    const float much = (engine * 0.00056338f * mMostThrottle * mPower - 0.186f) * 5.37634f;
    if(much > 0.0f)
    {
        mPower /= 1.0f + much * 0.3f;
        mReach *= 1.0f + much * 0.2f;
    }
}

float DirtBrain::random(float low, float high)
{
    mSeed = mSeed * 1103515245u + 12345u;
    return low + (high - low) * static_cast<float>((mSeed >> 16) & 0x7FFFu) / 32767.0f;
}

void DirtBrain::findPlaces(const Ogre::Vector3& position)
{
    for(int i = 0; i < kLines; ++i)
    {
        const std::vector<DirtBrainPoint>& p = mTrack->lines[i].points;
        float best = 1e30f;
        for(size_t q = 0; q < p.size(); ++q)
        {
            const float d = p[q].position.squaredDistance(position);
            if(d < best)
                best = d, mPlace[i] = q;
        }
        mScan[i] = mPlace[i];
    }
    mPlaced = true;
}

// From where it was, on or back while that is nearer. One far point is looked at in each step as well, in case it is lost.
void DirtBrain::followPlaces(const Ogre::Vector3& position)
{
    for(int i = 0; i < kLines; ++i)
    {
        const std::vector<DirtBrainPoint>& p = mTrack->lines[i].points;
        if(p.empty())
            continue;
        size_t& at = mPlace[i];
        float now = p[at].position.squaredDistance(position);
        for(int way = 0; way < 2; ++way)
        {
            bool moved = false;
            for(size_t guard = 0; guard < p.size(); ++guard)
            {
                const size_t next = way == 0 ? (at + 1) % p.size() : (at + p.size() - 1) % p.size();
                const float d = p[next].position.squaredDistance(position);
                if(d >= now)
                    break;
                now = d;
                at = next;
                moved = true;
            }
            if(moved)
                break;
        }
        mScan[i] = mScan[i] + 10 < p.size() ? mScan[i] + 10 : (mScan[i] % 10 + 3) % 10 % p.size();
        if(p[mScan[i]].position.squaredDistance(position) + 100000.0f < now)
            at = mScan[i];
    }
}

void DirtBrain::between(const DirtBrainLine& line, size_t place, const Ogre::Vector3& position, size_t& from, float& part)
{
    const std::vector<DirtBrainPoint>& p = line.points;
    const size_t next = (place + 1) % p.size(), last = (place + p.size() - 1) % p.size();
    const float here = (position - p[place].position).dotProduct(p[place].tangent);
    part = 0.0f;
    if(here > 0.0f)
    {
        const float there = (position - p[next].position).dotProduct(p[next].tangent);
        from = there > 0.0f ? next : place;
        if(there <= 0.0f)
            part = here / (here - there);
    }
    else
    {
        const float there = (position - p[last].position).dotProduct(p[last].tangent);
        from = last;
        if(there >= 0.0f && there - here > 0.0f)
            part = there / (there - here);
    }
}

DirtBrain::Ahead DirtBrain::at(const DirtBrainLine& line, size_t from, float t, float& bend, float& pace)
{
    const std::vector<DirtBrainPoint>& p = line.points;
    const size_t n = p.size();
    const float t2 = t * t, t3 = t2 * t;
    const float w[4] = {-0.5f * t3 + t2 - 0.5f * t, 1.5f * t3 - 2.5f * t2 + 1.0f, -1.5f * t3 + 2.0f * t2 + 0.5f * t, 0.5f * t3 - 0.5f * t2};
    Ahead a = {Ogre::Vector3::ZERO, Ogre::Vector3::ZERO};
    bend = pace = 0.0f;
    for(size_t k = 0; k < 4; ++k)
    {
        const DirtBrainPoint& q = p[(from + n - 1 + k) % n];
        a.position += q.position * w[k];
        a.tangent += q.tangent * w[k];
        bend += q.bend * w[k];
        pace += q.pace * w[k];
    }
    return a;
}

void DirtBrain::walk(const DirtBrainLine& line, size_t& from, float& part, float distance)
{
    const std::vector<DirtBrainPoint>& p = line.points;
    const size_t n = p.size();
    float length = std::max(p[from].position.distance(p[(from + 1) % n].position), 0.001f);
    distance += part * length;
    for(size_t guard = 0; guard < n * 3 && distance >= length; ++guard)
    {
        distance -= length;
        from = (from + 1) % n;
        length = std::max(p[from].position.distance(p[(from + 1) % n].position), 0.001f);
    }
    part = clamp(distance / length, 0.0f, 1.0f);
}

void DirtBrain::think(size_t first, size_t last)
{
    const DirtBrainNet& net = mTrack->nets[mNet];
    for(size_t i = first; i <= last; ++i)
    {
        const DirtBrainNet::Node& n = net.nodes[i];
        const DirtBrainNet::Curve& c = net.curves[n.curve];
        float sum = 0.0f;
        for(int k = 0; k < 5; ++k)
            sum += mOut[n.from[k]] * n.weight[k];
        sum *= c.scale;
        const float sign = sum < 0.0f ? -1.0f : 1.0f;
        sum = fabsf(sum);
        if(!(sum < 20.0f))
        {
            mOut[i] = sign * c.table[20];
            continue;
        }
        const size_t whole = static_cast<size_t>(sum);
        const float part = sum - static_cast<float>(whole);
        mOut[i] = sign * (c.table[whole] * (1.0f - part) + c.table[std::min<size_t>(whole + 1, 20)] * part);
    }
}

DirtBrain::Controls DirtBrain::drive(const Senses& s)
{
    Controls controls = {0.0f, 0.0f, 0.0f, Ogre::Vector3::ZERO};
    if(!mTrack.get())
        return controls;
    const Body& car = s.car;
    const bool second = WiiFiles::game() == 1, stadium = WiiFiles::game() == 2;
    const size_t first = inputs();
    if(!mPlaced)
        findPlaces(car.position);
    followPlaces(car.position);

    // How far ahead it looks is up to the net, from the last step.
    const float impulse = car.impulse.length(), speed = std::max(impulse * car.inverseMass, 0.0001f);
    const float power = s.power * 0.00056338f;
    float nearLook = mOut[first + 2] + 0.25f, farLook = mOut[first + 3] + 1.0f, scale = 1.0f;
    if(second)
    {
        // The second game does without the net: it looks by its speed, and steers by a sum of what it sees.
        nearLook = sqrtf(speed) * 0.2f + 0.25f;
        farLook = sqrtf(speed) * 0.175f + 1.0f;
        scale = (speed * 0.37f + 0.03f) * 0.7f;
    }
    else if(stadium)
        scale = 0.812f * (speed * 0.37f + 0.03f);
    else if(mReach < 1.0f)
        scale *= (1.0f - mReach) * 0.25f + 1.0f;
    mSpeed = speed < mSpeed ? speed : mSpeed * 0.998f + speed * 0.002f;
    mPowerSense = mPowerSense * 0.998f + mPower * power * 0.002f;
    if(second || stadium)
        ;
    else if(mSpeed < 1.5f)
        scale *= mSpeed * 0.666667f * 0.7f + 0.3f;
    if(second || stadium)
        ;
    else if(mTrack->reachSlow * 0.197f > mPowerSense)
    {
        const float part = mPowerSense * 5.07614f * 0.6f;
        scale *= mPower * power < 0.1859f ? 1.0f - mTrack->reach * 0.6f + part * mTrack->reach : part + 0.4f;
    }
    else
        scale *= mTrack->reachSlow;
    const float looks[2] = {fabsf(nearLook * scale) * 185.0f, fabsf(farLook * scale) * 185.0f};

    // Now and then it changes to another of the recorded lines.
    if(mBlend > 0.0f)
    {
        mBlend += second ? 0.007f : stadium ? 0.01f : 0.005f;
        if(mBlend >= 1.0f)
        {
            mBlend = 0.0f;
            mLine = mNextLine;
        }
    }
    else if(second)
    {
        // Two lines, low and high: it stays on either for a while.
        if(--mLineTime < 0)
        {
            mNextLine = mLine == 0 ? 1 : 0;
            mLineTime = static_cast<int>(random(0.0f, 1.0f) * (mNextLine == 1 ? 1500.0f : 3500.0f));
            if(mTrack->lines[mNextLine].points.size() > 2)
                mBlend = 0.007f;
        }
    }
    else if(random(0.0f, 1.0f) < 0.017f)
    {
        const int begin = static_cast<int>(random(0.0f, 1.0f) * 3.996f);
        mNextLine = mLine;
        for(int k = 0; k < kLines && mNextLine == mLine; ++k)
        {
            const int i = (begin + k) % kLines;
            if(mTrack->lines[i].points.size() > 1 && random(0.0f, 1.0f) < mTrack->lines[i].chance)
                mNextLine = i;
        }
        if(mNextLine != mLine)
            mBlend = 0.005f;
    }

    Ahead ahead[2] = {{Ogre::Vector3::ZERO, Ogre::Vector3::ZERO}, {Ogre::Vector3::ZERO, Ogre::Vector3::ZERO}};
    float turn = 0.0f, pace = 0.0f, wide = 0.0f, back = 0.0f;
    for(int which = 0; which < (mBlend > 0.0f ? 2 : 1); ++which)
    {
        const int lineIndex = which ? mNextLine : mLine;
        const DirtBrainLine& line = mTrack->lines[lineIndex];
        const float weight = which ? mBlend : 1.0f - mBlend;
        size_t from;
        float part, bend, fast, unused;
        between(line, mPlace[lineIndex], car.position, from, part);
        const Ahead here = at(line, from, part, bend, fast);
        turn += powf(2.0f, bend) * weight;
        pace += fast * weight;
        if(second || stadium)
        {
            // Out of the bend and not going round it: it steers back in.
            const Ogre::Vector3 to = here.position - car.position;
            wide += (to.z * here.tangent.x - here.tangent.z * to.x) * weight;
            const Ogre::Vector3 &t = line.points[from].tangent, &n = line.points[(from + 1) % line.points.size()].tangent;
            if(car.impulse.dotProduct(to) >= 0.0f && impulse > 0.001f)
            {
                const float side = wide > 0.0f ? -1.0f : 1.0f, bends = (t.x * n.z - n.x * t.z) * side;
                if(bends > 0.0f)
                    back -= side * clamp((1.0f - car.impulse.dotProduct(here.tangent) / impulse) * bends * bends * 50.0f, 0.0f, 0.8f);
            }
        }
        for(int k = 0; k < 2; ++k)
        {
            size_t there = from;
            float into = part;
            walk(line, there, into, looks[k]);
            const Ahead a = at(line, there, into, unused, unused);
            ahead[k].position += (a.position - car.position) * weight;
            ahead[k].tangent += a.tangent * weight;
        }
    }
    if(!second && !stadium && mPowerSense < 0.197f && turn > 1.0f)
        turn = (turn - 1.0f) * (mPowerSense * 5.07614f * 0.6f + 0.4f) + 1.0f;

    Ogre::Vector3 going = Ogre::Vector3::ZERO, side = Ogre::Vector3::ZERO;
    if(impulse > 0.0f)
    {
        going = car.impulse / impulse;
        side = going.crossProduct(car.up);
    }
    const auto from = [&](const Ogre::Vector3& v) { return atan2f(v.dotProduct(side), v.dotProduct(going)); };
    const auto fromNose = [&](const Ogre::Vector3& v) { return atan2f(v.dotProduct(car.right), v.dotProduct(car.forward)); };
    std::vector<float>& in = mOut;
    in[0] = fromNose(ahead[0].position) * turn;
    in[1] = fromNose(ahead[1].position) * turn;
    in[2] = impulse * car.inverseMass * 0.333f;
    in[3] = s.grip;
    const float flat = sqrtf(car.forward.z * car.forward.z + car.forward.x * car.forward.x), over = flat > 0.0001f ? 1.0f / flat : 0.0f;
    in[4] = car.up.x * car.forward.z * over - car.up.z * car.forward.x * over;
    in[5] = car.forward.y;
    in[6] = car.up.y;
    in[7] = mLastRight.dotProduct(car.forward) * mSense;
    in[8] = from(car.forward);
    in[9] = from(ahead[0].tangent) * turn;
    in[10] = from(ahead[1].tangent) * turn;
    in[11] = 1.0f;
    in[12] = random(-1.0f, 1.0f);
    // Leadfoot's have nothing about who is beside them, so the rest moves up by two.
    const size_t last = first - 4;
    in[last] = from(ahead[0].position) * turn;
    in[last + 1] = from(ahead[1].position) * turn;
    in[last + 2] = s.slipSide * s.frontSlip;
    in[last + 3] = std::min(s.rearSlip, 4.0f);
    if(stadium)
        in[3] *= 0.934f;
    mLastRight = car.right;

    // Who is in front: held back by anyone it is about to hit, and the nearest is seen by the net.
    const Body* nearest = NULL;
    float least = 1e30f;
    for(size_t i = 0; i < s.othersCount; ++i)
    {
        const Body& other = s.others[i];
        Ogre::Vector3 to = other.position - car.position;
        if(to.dotProduct(car.forward) <= 0.0f)
            continue;
        const float squared = to.squaredLength();
        if(squared < 40000.0f)
        {
            const float distance = std::max(sqrtf(squared), 0.0001f);
            to /= distance;
            const float closing = (car.impulse - other.impulse).dotProduct(to), straight = car.forward.dotProduct(to);
            const float danger = straight * 6.0f / distance + closing / distance;
            const float along = car.impulse.x * car.impulse.x + car.impulse.z * car.impulse.z;
            const float careful = second ? 0.5f : 0.3f;
            if(danger > careful && along > 0.0f && (!second || speed > 0.1f))
            {
                const float miss = ((car.position.z - other.position.z) * car.impulse.x - (car.position.x - other.position.x) * car.impulse.z) *
                    distance / along;
                if(fabsf(miss) < 9.0f)
                    mHoldBack = std::max(mHoldBack, (danger - careful) * (closing + 30.0f) * 0.04f * (straight * 0.9f + 0.1f) * (stadium ? 0.3f : 1.0f) +
                        (second && straight > 0.6f ? std::max((straight - 0.4f) * 70.0f / distance - 1.0f, 0.0f) : 0.0f));
            }
        }
        if(squared > 0.0f && squared < least)
            least = squared, nearest = &other;
    }
    in[13] = 0.0f;
    if(!stadium)
        in[14] = in[15] = 0.0f;
    mAside = 0.0f;
    if(nearest)
    {
        Ogre::Vector3 to = nearest->position - car.position;
        float distance = std::max(to.length(), 0.0001f);
        to /= distance;
        distance = std::max(distance, 1.0f);
        Ogre::Vector3 relative = nearest->impulse - car.impulse;
        float press = (10.0f - 1.5f * relative.dotProduct(to)) * 2.0f / powf(distance, 1.2f), across = 0.0f, crossing = 0.0f;
        if(press > 0.0f)
        {
            press = std::min(press, 2.0f);
            across = nearness(car.right.dotProduct(to));
            if(relative.squaredLength() > 0.0f)
                relative.normalise();
            crossing = nearness(relative.dotProduct(to.crossProduct(car.up))) * press;
        }
        if(stadium)
            in[13] = press;
        else
        {
            in[13] = across * press * -1.5f;
            in[14] = press;
            in[15] = crossing * 2.0f;
        }
        mAside = (car.right.dotProduct(to) < 0.0f ? -1.0f : 1.0f) * (250.0f / (distance * distance + 100.0f) + std::max(press, 0.0f)) * 0.225f;
        if(second)
            mAside = distance > 100.0f ? 0.0f : (50.0f - distance) * 0.00225f;
    }

    mInAir = s.onRoad > (stadium ? 0 : 2) ? 0 : mInAir + 1;
    float throttle, brake = 0.0f, steering;
    if(second)
    {
        //4525D0
        const float a = (in[19] * 0.255872f + in[17] * 0.484733f + in[1] * 1.13597f + in[16] * 0.911958f) * 7.519f, much = fabsf(a);
        steering = ((much * much - much - 1.0f) / (much * much + much + 1.0f) + 1.0f) * (a < 0.0f ? -1.0f : 1.0f) * 0.76f +
            in[7] * 0.755872f - in[18] * 0.1f - in[8] * 2.6f + in[10] * 4.35f + in[9] * 0.25f - in[0] * 2.3f - in[6] * 0.765992f - in[16] * 0.515992f;
        throttle = mInAir < 20 ? 1.0f : 0.0f;
    }
    else
    {
        think(first + 5, nodes() - 1);
        think(first, first + 4);
        throttle = std::min(mOut[first], 1.0f);
        steering = mOut[first + 1];
    }
    if(throttle < 0.0f)
    {
        brake = clamp(-0.5f - throttle, 0.0f, 1.0f);
        throttle = 0.0f;
    }
    if((second || stadium) && pace < 1.0f)
    {
        if(second && mReach < 1.0f)
            pace *= 1.0f - (1.0f - mReach) * 0.7035f;
        const float most = pace * (second ? 6.0f : 4.5f);
        if(speed > most)
            throttle = 0.0f;
        if(speed > most * (second ? 1.03f : 1.1f))
            brake = 1.0f;
    }
    if(wantsFeeler())
    {
        const float closer = std::max((s.wallDepth - mWall) * 3.125f, 0.0f), calm = std::min(mMostThrottle, 1.0f);
        mWall = s.wallDepth;
        mWallSteer = clamp(((0.5f + 1.0f - calm + 0.3f) * s.wallDepth + closer) * 0.025f, -0.5f, 0.5f);
    }
    // The later games have the inside edge of the track as well. Whoever is over it is steered and pushed back.
    float inside = 0.0f;
    const DirtBrainLine& edge = mTrack->lines[3];
    if((second || stadium) && edge.points.size() > 3)
    {
        size_t from;
        float part, unused, unusedToo;
        between(edge, mPlace[3], car.position, from, part);
        const Ahead here = at(edge, from, part, unused, unusedToo);
        const Ogre::Vector3 to = here.position - car.position;
        const float hand = mTrack->edgeSide, deep = (to.x * here.tangent.z - here.tangent.x * to.z) * hand;
        if(deep > 0.0f && (second || to.squaredLength() < 3600.0f))
        {
            inside = std::min((std::max((here.tangent.x * car.impulse.z - here.tangent.z * car.impulse.x) * hand, 0.0f) * 0.015f + 0.01f) * deep, 0.75f);
            controls.push = Ogre::Vector3(here.tangent.z, 0.0f, -here.tangent.x) * (inside * 2.0f * hand);
            mHoldBack = std::max(mHoldBack, inside);
        }
    }
    steering += mWallSteer + back + (inside > 0.0f ? -inside * mTrack->edgeSide : mAside);
    throttle -= mHoldBack;
    mHoldBack = 0.0f;
    if(second)
    {
        throttle = std::max(throttle, 0.2f - speed);
        if(throttle < 0.0f)
            brake = std::min(brake - throttle, 1.0f);
    }
    throttle = std::max(throttle, 0.0f);
    // No use in turning wheels further that slide already.
    if(s.slipSide * steering > 0.0f)
        steering /= 1.0f + std::max(std::min(s.frontSlip, 6.5f) - 1.5f, 0.0f);
    const float straight = impulse > 0.0f ? fabsf(car.forward.dotProduct(going)) : 1.0f;
    const float square = second ? 0.75f : stadium ? 0.85f : 0.9f;
    if(straight < square)
        throttle = std::max(throttle - (square - straight) * (second ? 1.05f : stadium ? 1.0f : 1.65f) * (speed > 4.0f ? 1.0f : speed * 0.25f), 0.0f);
    throttle = std::min(throttle, mMostThrottle);

#ifdef BRAIN_LOG
    if(mSlot == 0 && mSteps % 15 == 0)
        WiiDebugLog("[BRAIN] v=%.2f pace=%.2f line=%d wide=%.0f str=%.2f thr=%.2f brk=%.2f st=%.2f raw=%.2f back=%.2f in=%.2f wall=%.2f fs=%.1f rs=%.1f i0=%.2f i1=%.2f i8=%.2f i10=%.2f i16=%.2f i17=%.2f upy=%.2f\n", speed, pace, mLine, wide, straight, throttle, brake,
            clamp(steering, -0.9f, 0.9f), mOut[0], back, inside, mWallSteer, s.frontSlip, s.rearSlip, in[0], in[1], in[8], in[10], in[16], in[17], car.up.y);
#endif
    ++mSteps;
    controls.throttle = throttle;
    controls.brake = brake;
    steering = clamp(steering, -0.9f, 0.9f);
    if(stadium && mInAir > 19)
        steering *= 0.25f;
    if(second || stadium)
        steering = clamp(steering, mSteer - 0.3f, mSteer + 0.3f);
    if(!(fabsf(steering) < 2.0f))
        steering = 0.0f;
    mSteer = steering;
    controls.steering = steering;
    if(!(controls.steering > -1.0f) || !(controls.throttle > -1.0f))// not a number
        controls.steering = controls.throttle = 0.0f;
    return controls;
}

bool DirtBrain::place(Ogre::Vector3& position, Ogre::Vector3& direction) const
{
    if(!mTrack.get() || !mPlaced)
        return false;
    const DirtBrainPoint& p = mTrack->lines[mLine].points[mPlace[mLine]];
    position = p.position;
    direction = p.tangent;
    return true;
}

void DirtBrain::placed()
{
    mPlaced = false;
    mHoldBack = 0.0f;
}
