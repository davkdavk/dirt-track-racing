// The computer drivers of Dirt Track Racing and Dirt Track Racing 2, as the games have them: a small trained net for each,
// that sees the recorded line ahead of it, how the car moves and slides, and who is in front, and gives throttle and steering.
// The nets are in data/ai/slotN, the lines in data/tracks/*/ai/chareasy/rec, and which net drives where in select.txt.
#ifndef DIRTBRAIN_H
#define DIRTBRAIN_H

#include "../includes/OgreInclude.h"

#include <memory>
#include <string>
#include <vector>

struct DirtBrainLine;

// All of it is left hand, like the original's data. Steps are 1/60 s, impulses are as the physics has them.
class DirtBrain
{
public:
    struct Body
    {
        Ogre::Vector3 position, right, up, forward, impulse;
        float inverseMass;
    };
    struct Senses
    {
        Body car;
        const Body* others;
        size_t othersCount;
        float frontSlip, rearSlip;  // 1 when the tyres are at their limit
        float slipSide;             // 1 or -1
        float grip;                 // of the ground under the front wheels
        int onRoad;                 // wheels that touch the ground
        float power;                // the car's "acceleration factor"
        float wallDepth;            // how far a feeler to the front right is in the wall; used every eighth step
    };
    struct Controls { float throttle, brake, steering; Ogre::Vector3 push; };// steering: 1 is left

    // Data of a track. Empty if this game's drivers are of another kind.
    struct Track;
    typedef std::shared_ptr<const Track> TrackPtr;
    static TrackPtr load(const std::string& track);

    DirtBrain();
    // slot picks the net. skill is 1 for the best that the game has; kind is the class of the car.
    void start(const TrackPtr& track, size_t slot, float skill, const std::string& kind);
    // Once the car is known: its engine as the game's file has it, and how hard the handling is, 0 to 1.
    void settle(float engine, float hardness, float realism);
    // In each step of the second game: how hard it drives now. It goes along with the best at first, wanders a little, and
    // makes an effort behind a slower car.
    enum Before { Nobody, Computer, Player };
    void pace(Before before, float howHard);
    float howHard() const { return mNow; }
    float power() const { return mPower; }
    float reach() const { return mReach; }// also its grip
    float mostThrottle() const { return mMostThrottle; }
    bool ready() const { return mTrack.get() != NULL; }
    // The feeler that wallDepth is about, from the car's position plus its up axis.
    static Ogre::Vector3 feeler(const Body& car) { return car.forward * 15.0f + car.right * 20.0f; }
    bool wantsFeeler() const { return ((mSteps + mSlot) & 7u) == 0u; }
    Controls drive(const Senses& senses);
    // Where it was on the track, to be put back there.
    bool place(Ogre::Vector3& position, Ogre::Vector3& direction) const;
    void placed();

private:
    struct Ahead { Ogre::Vector3 position, tangent; };
    void findPlaces(const Ogre::Vector3& position);
    void followPlaces(const Ogre::Vector3& position);
    static void between(const DirtBrainLine& line, size_t place, const Ogre::Vector3& position, size_t& from, float& part);
    static Ahead at(const DirtBrainLine& line, size_t from, float part, float& bend, float& pace);
    static void walk(const DirtBrainLine& line, size_t& from, float& part, float distance);
    void think(size_t first, size_t last);
    void changeLine();
    float random(float low, float high);

    static const int kLines = 4;
    TrackPtr mTrack;
    size_t mNet;
    unsigned int mSlot, mSteps, mSeed;
    std::vector<float> mOut;
    size_t mPlace[kLines], mScan[kLines];
    int mLine, mNextLine;
    float mBlend;
    float mMostThrottle, mReach, mPower;
    float mLevel, mSense, mSteer;
    int mLineTime, mInAir;
    float mSpeed, mPowerSense;
    float mWall, mWallSteer;
    float mHoldBack, mAside;
    Ogre::Vector3 mLastRight;
    bool mPlaced;
    bool mSettled;
    float mBase, mNow, mWander, mMostPower;
    int mPureOrNot;
};

#endif
