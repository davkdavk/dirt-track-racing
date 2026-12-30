

#include "LapUtils.h"

#include "../tools/OgreTools.h"

#include <algorithm>

LapUtils::LapUtils() : 
    mIsDebugLLT(false),
    mTotalTime(0.0f), mLastLapTime(0.0f), mLapTime(0.0f), mBestLapTime(0.0f),
    mIsLapPosInited(false),
    mLapPosition(0.0f),
    mCurrentLap(0),
    mIsLuge(false),
    mEvents(NULL)
{
}

void LapUtils::setData( const std::vector<Ogre::Vector3>& pos, 
                        const std::vector<Ogre::Vector3>& dirs, 
                        const std::vector<Ogre::Real>& weights, 
                        const std::vector<bool>& ischecks,
                        Ogre::SceneManager* sceneMgr,
                        bool isLuge,
                        bool isDebug)
{
    mIsDebugLLT = isDebug;

    mPositions = pos;
    mDirs = dirs;
    mWeights = weights;
    mIsCheckpoints = ischecks;
    mIsLuge = isLuge;

    mSpline.clear();

    mLLTDataSegments.clear();
    for(size_t q = 0; q < pos.size() - 1; ++q)
    {
        LLTDataSegment segment;
        segment.posA = pos[q + 0];
        segment.posB = pos[q + 1];
        segment.segmentLength = segment.posA.distance(segment.posB);
        mLLTDataSegments.push_back(segment);

        mSpline.addPoint(segment.posA);
    }
    {
        LLTDataSegment segment;
        segment.posA = pos[pos.size() - 1];
        segment.posB = pos[0];
        segment.segmentLength = segment.posA.distance(segment.posB);
        mLLTDataSegments.push_back(segment);

        mSpline.addPoint(segment.posA);
        mSpline.addPoint(segment.posB);
    }
    // How far round each point is. The files of these games do not say it the way Powerslide's do: whole stretches read as
    // "at the finish", and cars there could not be put in order. So it is measured along the line itself.
    {
        Ogre::Real whole = 0.0f, sofar = 0.0f;
        for(size_t q = 0; q < mLLTDataSegments.size(); ++q) whole += mLLTDataSegments[q].segmentLength;
        for(size_t q = 0; q < mLLTDataSegments.size() && q < mWeights.size() && whole > 0.0f; ++q)
        {
            mWeights[q] = sofar / whole;
            sofar += mLLTDataSegments[q].segmentLength;
        }
    }
    mPrevClosestSegmentInited = false;
    mPrevClosestSegmentIndex = 0;

    mIsPassed.resize(mIsCheckpoints.size());
    std::fill(mIsPassed.begin(), mIsPassed.end(), false);

    assert(mPositions.size() == mDirs.size());
    assert(mIsCheckpoints.size() == mDirs.size());
    assert(mWeights.size() == mDirs.size());
    assert(!mPositions.empty());

    mLapTimer.reset();
    mTotalTime = 0.0f;
    mLastLapTime = 0.0f;
    mLapTime = 0.0f;
    mBestLapTime = 0.0f;
    mLapPosition = 0.0f;
    mIsLapPosInited = false;
    mCurrentLap = 0;

    if(mIsDebugLLT)
    {
        Ogre::Real scale = 0.2f;
        Ogre::Entity * debugSphere = sceneMgr->createEntity(Ogre::SceneManager::PT_SPHERE);
        debugSphere->setMaterialName("BaseWhiteNoLighting");
        mDebugSphereNode = sceneMgr->getRootSceneNode()->createChildSceneNode();
        mDebugSphereNode->attachObject(debugSphere);
        mDebugSphereNode->setPosition(mPositions[0]);
        mDebugSphereNode->setScale(scale, scale, scale);
        debugSphere->setCastShadows(false);

        Ogre::Entity * debugSphereArrow = sceneMgr->createEntity(Ogre::SceneManager::PT_SPHERE);
        debugSphereArrow->setMaterialName("BaseWhiteNoLighting");
        mDebugSphereArrowNode = sceneMgr->getRootSceneNode()->createChildSceneNode();
        mDebugSphereArrowNode->attachObject(debugSphereArrow);
        mDebugSphereArrowNode->setPosition(mPositions[0]);
        mDebugSphereArrowNode->setScale(scale, scale, scale);
        debugSphereArrow->setCastShadows(false);
        
    }
}

void LapUtils::checkCheckPoints(const Ogre::Vector3& carPos, bool isSpeedCheatsUsed)
{
    if(mLLTDataSegments.empty() || mWeights.empty())
        return;
    //size_t minIndex = findLapPosition(carPos);
    Ogre::Vector3 pointInLine;
    size_t segment = getClosestSegment(carPos, pointInLine);

    Ogre::Real distToStartPointInSegment = pointInLine.distance(mLLTDataSegments[segment].posA);
    Ogre::Real frac = mLLTDataSegments[segment].segmentLength > 0.0f ? distToStartPointInSegment / mLLTDataSegments[segment].segmentLength : 0.0f;
    if(frac > 1.0f) frac = 1.0f;

    size_t nextSegment = segment + 1;
    size_t nextnextSegment = segment + 4;

    if(nextSegment >= mWeights.size())
    {
        nextSegment = 0;
    }
    if(nextnextSegment >= mWeights.size())
    {
        nextnextSegment = nextnextSegment - mWeights.size();
    }
    
    if(segment != 0)
    {
        Ogre::Real nextLapPos = mWeights[segment] + ((nextSegment ? mWeights[nextSegment] : 1.0f) - mWeights[segment]) * frac;
        if(Ogre::Math::Abs(nextLapPos - mLapPosition) < 0.5f || nextLapPos < 0.2f || !mIsLapPosInited)
        {
            mLapPosition = nextLapPos;
            mIsLapPosInited = true;
        }
    }
    else
    {
        Ogre::Real nextLapPos = mWeights[nextSegment] * frac;
        if(Ogre::Math::Abs(nextLapPos - mLapPosition) < 0.5f || nextLapPos < 0.2f || !mIsLapPosInited)
        {
            mLapPosition = nextLapPos;
            mIsLapPosInited = true;
        }
    }

    mAheadPointForArrow = mSpline.interpolate(nextnextSegment, frac);

    calcLapTime(segment, isSpeedCheatsUsed);

    if(mIsDebugLLT)
    {
        //mDebugSphereNode->setPosition(mPositions[minIndex]);
        mDebugSphereNode->setPosition(pointInLine);
        mDebugSphereArrowNode->setPosition(mAheadPointForArrow);
    }
}

#if 0
size_t LapUtils::findLapPosition(const Ogre::Vector3& carPos)
{
    Ogre::Real minDist = 100000.0f;
    size_t minIndex = 0;

    Ogre::Real minDist2 = 100000.0f;
    size_t minIndex2 = 0;

    for(size_t q = 0; q < mPositions.size(); ++q)
    {
        Ogre::Real dist = carPos.distance(mPositions[q]);
        if(dist < minDist)
        {
            minDist2 = minDist;
            minDist = dist;
            minIndex2 = minIndex;
            minIndex = q;
        }
    }

    Ogre::Real frac = minDist / minDist2;

    mLapPosition = mWeights[minIndex] + (mWeights[minIndex2] - mWeights[minIndex]) * frac;

    if(mLapPosition > 0.9999f)
        mLapPosition = 0.9999f;

    return minIndex;
}
#endif

void LapUtils::calcLapTime(size_t minIndex, bool isSpeedCheatsUsed)
{
    size_t referenceIndex = 0;
    size_t referenceIndexNewLap = 0;

    if (mIsLuge)
    {
        referenceIndex = 133;
        referenceIndexNewLap = 1;
    }

    mLapTime = mLapTimer.getMilliseconds() / 1000.0f;

    // A checkpoint stands for all of the track up to the next one, as a car can be nearest to one stretch and then to the
    // next but one. They count in turn only, so nobody gains by turning round or cutting across.
    size_t sector = minIndex;
    while(sector > 0 && !mIsCheckpoints[sector])
        --sector;
    bool previousPassed = true;
    for(size_t q = 0; q < sector; ++q)
        if(mIsCheckpoints[q] && !mIsPassed[q])
            previousPassed = false;
    // The first is passed by crossing the line, which ends the lap before.
    const bool isFirst = sector == 0;
    if(isFirst && mCurrentLap == 0)
        ++mCurrentLap;
    if(isFirst || previousPassed)
        mIsPassed[sector] = true;

    bool isAllPassed = true;

    for(size_t q = 0; q < mIsPassed.size(); ++q)
    {
        if(mIsCheckpoints[q])
        {
            if(!mIsPassed[q])
            {
                isAllPassed = false;
                break;
            }
        }
    }

    if(isAllPassed && (mIsLuge ? minIndex == referenceIndex : isFirst))
    {
        std::fill(mIsPassed.begin(), mIsPassed.end(), false);
        mIsPassed[sector] = true;

        mLapTimer.reset();
        mAfterFinishLinePassTimer.reset();

        mLastLapTime = mLapTime;
        mTotalTime += mLastLapTime;

        if(!isSpeedCheatsUsed)
        {
            if(mBestLapTime == 0.0f || mBestLapTime > mLastLapTime)
                mBestLapTime = mLastLapTime;
        }

        ++mCurrentLap;

        if(mEvents)
        {
            mEvents->onLapFinished();
        }
    }

    if(mCurrentLap == 0 && minIndex == referenceIndexNewLap)
    {
        ++mCurrentLap;
    }
}

size_t LapUtils::getClosestSegment(const Ogre::Vector3& carPos, Ogre::Vector3& pointInLineRes)
{
    size_t res = 0;

    Ogre::Real minDist = 10000.0f;

    if(mLLTDataSegments.empty())
    {
        pointInLineRes = carPos;
        return res;
    }

    if(!mPrevClosestSegmentInited)
    {
        for(size_t q = 0; q < mLLTDataSegments.size(); ++q)
        {
            Ogre::Vector3 pointInLine = ProjectPointOnLine(carPos, mLLTDataSegments[q].posA, mLLTDataSegments[q].posB);
            Ogre::Real dist = pointInLine.distance(carPos);

            if(dist < minDist)
            {
                pointInLineRes = pointInLine;
                minDist = dist;
                res = q;
            }
        }

        mPrevClosestSegmentInited = true;
    }
    else
    {
        res = getRelativeClosestSegment(carPos);
        pointInLineRes = ProjectPointOnLine(carPos, mLLTDataSegments[res].posA, mLLTDataSegments[res].posB);
        minDist = pointInLineRes.distance(carPos);


        //if we are too far away from prev point run global search
        if(minDist > 200.0f)
        {
            mPrevClosestSegmentInited = false;
        }
    }

    mPrevClosestSegmentIndex = res;

    return res;
}

size_t LapUtils::getRelativeClosestSegment(const Ogre::Vector3& carPos)
{
    if(mLLTDataSegments.empty())
        return 0;

    // Two either way: with the nearest neighbour only, a car that cuts a sharp bend stays behind on its way in.
    const size_t count = mLLTDataSegments.size(), reach = std::min<size_t>(2, (count - 1) / 2);
    size_t ret = mPrevClosestSegmentIndex;
    float best = carPos.squaredDistance(ProjectPointOnLine(carPos, mLLTDataSegments[ret].posA, mLLTDataSegments[ret].posB));
    for(size_t step = 1; step <= reach; ++step)
    {
        const size_t both[2] = {(mPrevClosestSegmentIndex + step) % count, (mPrevClosestSegmentIndex + count - step) % count};
        for(size_t q = 0; q < 2; ++q)
        {
            const float dist = carPos.squaredDistance(ProjectPointOnLine(carPos, mLLTDataSegments[both[q]].posA, mLLTDataSegments[both[q]].posB));
            if(dist < best)
            {
                best = dist;
                ret = both[q];
            }
        }
    }

    return ret;
}

/**
 * should be called after checkCheckPoints
 */
Ogre::Quaternion LapUtils::getArrowOrientation(const Ogre::Vector3& carPos, Ogre::Vector3 carDir)const
{
    Ogre::Quaternion res;

    Ogre::Vector3 dirToPoint = mAheadPointForArrow - carPos;
    dirToPoint.normalise();
    dirToPoint.y = 0.0f;

    carDir.y = 0.0f;

    Ogre::Real rotAngle = GetSignedAngle(carDir, dirToPoint);

    res.FromAngleAxis(Ogre::Degree(-rotAngle), Ogre::Vector3::UNIT_Y);

    return res;
}

Ogre::Real LapUtils::getAfterFinishLinePassTime()
{
    return mAfterFinishLinePassTimer.getMilliseconds() / 1000.0f;
}