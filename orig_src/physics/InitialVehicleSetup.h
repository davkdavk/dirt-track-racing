#ifndef INITIALVEHICLESETUP_H
#define INITIALVEHICLESETUP_H

#include "../tools/PSSpline.h"
#include "TerrainData.h"
#include "../includes/OgreInclude.h"

/*most data assumed to be in right hand - like Ogre*/
struct InitialVehicleSetup
{
    Ogre::Matrix4 mTrackPosition;
    Ogre::Vector3 mInitialImpulseLinear;//left hand
    Ogre::Vector3 mInitialImpulseLinearInc;//left hand
    Ogre::Vector3 mInitialImpulseRot;//left hand
    Ogre::Vector3 mInitialImpulseRotInc;//left hand

    Ogre::Vector3 mCarGlobalPos;
    Ogre::Quaternion mCarRot;

    static const int mWheelsAmount = 4;
    Ogre::Real mWheelRadius[mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mConnectionPointWheel[mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mSuspensionDataWheel[mWheelsAmount];//RR, RL, FR, FL; x - susp height, y - steering, z - velocity

    static const int mRoofsAmount = 4;
    float mRoofRadius[mRoofsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mRoofPos[mRoofsAmount];//RR, RL, FR, FL //left hand

    Ogre::Real mMissileAngle;

    Ogre::Real mCollisionRadius;

    Ogre::Vector3 mCOG;
    Ogre::Vector3 mCOGShift;
    Ogre::Vector3 mCOGGlobal;
    Ogre::Vector3 mCoreBase;
    Ogre::Vector3 mCockpit;

    float mBodyRadius;
    Ogre::Vector3 mBodyBasePos;//left hand

    Ogre::Real mAirDensityTranslation;
    Ogre::Real mAirDensityRot;

    Ogre::Real mChassisMass;
    Ogre::Real mChassisInvMass;

    Ogre::Vector3 mMomentOfInertia;

    Ogre::Real mGravityVelocity;

    PSSpline mWheelUnderGroundDD;
    PSSpline mWheelUnderGroundVV;
    PSSpline mWheelUnderGroundDDV;
    PSSpline mWheelUnderGroundVDV;

    static const int mVelocitySplinesAmoint = TerrainData::mTerrainsAmount;
    PSSpline mVelocitySpline[mVelocitySplinesAmoint];

    static const int mGearCount = 4;
    Ogre::Real mEngineIdleRevsStart;
    Ogre::Real mEngineIdleRevsEnd;
    Ogre::Real mGearRatioMain;
    Ogre::Real mGearRatio[mGearCount];
    Ogre::Real mChangeUp[mGearCount];
    Ogre::Real mChangeDown[mGearCount];

    Ogre::Real mMaxTravel;
    Ogre::Real mFrontSuspension;
    Ogre::Real mRisingDamp;

    Ogre::Real mFrontBreak;
    Ogre::Real mBackBreak;

    Ogre::Real mTransmissionDrag;

    Ogre::Real mDiffSlip;

    Ogre::Real mFrontWheelDrive;

    Ogre::Real mAccelerationFactor, mAccelerationBase;//the second is without what is fitted
    Ogre::Real mTyreGrip;

    Ogre::Real mVelocityScale;

    PSSpline mPower;

    PSSpline mSteering;
    Ogre::Real mTurnFinish;

    Ogre::Real mHighFrontTraction;
    Ogre::Real mLowFrontTraction;
    Ogre::Real mHighRearTraction;
    Ogre::Real mLowRearTraction;

    Ogre::Real mWheelVelocitySub;

    Ogre::Real mOversteer;

    PSSpline mSuspensionTraction;

    // What the car model of Dirt Track Racing has and Powerslide's has not. The gears are as the files have them:
    // turns of the engine for one of the next shaft.
    int mGame;// 0 is Dirt Track Racing, 1 is Dirt Track Racing 2, 2 is Leadfoot: each has its own changes to the car model.
    Ogre::Real mFinalRatio, mEngineInertia;
    Ogre::Real mAirDensityTurn, mWeightMore;// Dirt Track Racing 2 only
    Ogre::Real mWingTop, mWingTopAngle, mWingSide, mWingSideAngle;
    Ogre::Vector3 mWing;//left hand
    Ogre::Real mWheelWidth[mWheelsAmount], mWheelInertia[mWheelsAmount];//RR, RL, FR, FL
    Ogre::Real mForwardResist, mSideResist;
    Ogre::Real mBrakePart[mWheelsAmount];//RR, RL, FR, FL
    Ogre::Real mBrakeStrength, mSteerFar;
    Ogre::Real mAlignFront, mAlignRear, mAlignSlope, mWheelAlign, mWheelAlignSlope, mTowardsSense, mTowardsMost;
    // From easy handling to a simulation, and what changes with it.
    Ogre::Real mSimulation, mSimStart, mSimEnd, mSimPart;
    Ogre::Real mRealism;// what the player has chosen. The computer's cars of the second game drive with all of it.
    Ogre::Real mSlopeSim, mSlopeArcade;
    Ogre::Real mAlignSim, mAlignArcade, mFrontDriveSim, mFrontDriveArcade, mSlideSim, mSlideArcade, mSlideSpeed;
    Ogre::Real mPowerSlow, mPowerFast;
};


#endif
