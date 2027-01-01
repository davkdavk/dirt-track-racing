#ifndef PHYSICSWHEELS_H
#define PHYSICSWHEELS_H

#include "../includes/OgreInclude.h"
#include "../includes/CommonIncludes.h"

#include "InitialVehicleSetup.h"

class Physics;
class StaticMeshProcesser;
class PhysicsVehicle;

/*all calculations in left hand - like original data*/
class PhysicsWheels
{
public:
    PhysicsWheels(const InitialVehicleSetup& initialVehicleSetup,
        Physics* physics,
        const StaticMeshProcesser* const meshProcesser);

    ~PhysicsWheels();

    void init(Ogre::SceneNode *wheelNodes[InitialVehicleSetup::mWheelsAmount]);
    void init(const InitialVehicleSetup& vehicleSetup);//to restore falloff

    void initStep();
    void calcImpulses(const Ogre::Vector3& impulseRot, const Ogre::Vector3& impulseRotPrev, const Ogre::Vector3& normalisedImpulseRot,
                        const Ogre::Vector3& impulseLinear,
                        Ogre::Real recipMomentProj);
    void process(PhysicsVehicle& vehicle, bool& processShift);
    void reposition();
    void rerotation();

    Ogre::Real calcVelocity(Ogre::Real vehicleVelocityMod, Ogre::Real throttle, Ogre::Real breaks, Ogre::Real handBreaks);
    void calcVelocityMore(Ogre::Real power, int gear, Ogre::Real driveInertia);
    
    bool getWheelCollision(size_t index) const;
    char getWheelTerainIndex(size_t index) const;
    Ogre::Real getWheelVelocity(size_t index) const;

    void calcPhysics(PhysicsVehicle& vehicle, Ogre::Real throttle, Ogre::Real breaks, Ogre::Real handBreaks, Ogre::Real tractionScale, Ogre::uint8& throttleAdjusterCounter, Ogre::Real throttleAdjuster, Ogre::Vector3& gravityVelocity);

    void setSteering(Ogre::Real value);

    void setBackVelocity(Ogre::Real velocity){mVelocity[0] = mVelocity[1] = velocity / 33.0f;}

    const Ogre::Vector3& getWorldNormalWeighted(size_t wheelIndex) const{return mWorldNormalWeighted[wheelIndex];}

    Ogre::Real getSuspensionHeight(size_t wheelIndex) const{return mSuspensionHeight[wheelIndex];}
    Ogre::Vector3 getSuspensionGlobal(size_t wheelIndex) const{return mWheelsSuspensionGlobal[wheelIndex];}

    // How hard the tyres of an axle are used: 1 is as much as they can hold.
    Ogre::Real getFrontSlip() const{return mFrontSlip;}
    Ogre::Real getRearSlip() const{return mRearSlip;}
    // 1 if steering more to the left makes the front tyres slide more, -1 to the right.
    Ogre::Real getSlipSide() const{return mSlipSide;}
    Ogre::Real getFrontGrip() const{return mFrontGrip;}

    // Out of its line after a knock: against the way it points now.
    void setToe(int wheel, Ogre::Real angle){mToe[wheel] = mSteering[wheel] > 0.0f ? -angle : angle;}
    void setSteerRange(Ogre::Real range){mSteerRange = range;}
    void setComputer(bool computer){mComputer = computer;}
    int getOnRoad() const{return mOnRoad;}
    // The part of the engine's power that easy handling leaves.
    Ogre::Real getPowerPart() const{return mPowerPart;}
    // 0 up to the usual handling, 1 for the hardest.
    Ogre::Real getHardness() const{return Ogre::Math::Clamp((mInitialVehicleSetup.mSimulation - 0.8f) * 5.0f, 0.0f, 1.0f);}

private:

    Ogre::Real mFrontSlip = 0.0f, mRearSlip = 0.0f, mSlipSide = 1.0f, mFrontGrip = 0.0f;
    Ogre::Real mSteerRange = 0.7f, mPowerPart = 1.0f, mFrontDrive = 0.05f, mAlignConst = 0.15f, mSlide = 0.85f, mSlope = 0.1f, mSlideSpeed = 0.0f;
    Ogre::Real mThrottleNow = 0.0f, mBrakeNow = 0.0f, mHandBrakeNow = 0.0f, mDriveInertia = 0.0f;

    bool mComputer = false;
    int mGearNow = 1, mOnRoad = 0;
    // The later games give their computer's cars all the same tyres.
    Ogre::Real tyreWidth(size_t wheel) const;

    // Easy handling at low speed goes over to the simulation at high speed.
    void blendHandling(Ogre::Real speed);

    Ogre::Real averageCollisionNormal(const Ogre::Vector3& matrixYColumn, size_t wheelIndex, Ogre::Vector3& averagedNormal) const;

    float calcSuspensionLength(const PhysicsVehicle& vehicle, float len, size_t wheelIndex);

    Physics* mPhysics;
    const StaticMeshProcesser* const mMeshProcesser;

    const InitialVehicleSetup& mInitialVehicleSetup;

    Ogre::SceneNode *mWheelNodes[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL

    Ogre::Vector3 mGlobalPos[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL

    Ogre::Vector3 mWheelsSuspensionPoint[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mWheelsSuspensionPointGlobalPrev[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mWheelsSuspensionPointGlobal[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mWheelsSuspensionPoint2Global[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL

    Ogre::Vector3 mWheelsSuspensionRot[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mWheelsSuspensionGlobal[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL

    Ogre::Real mSuspensionHeight[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;
    Ogre::Real mSuspensionHeightPrev[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;
    Ogre::Vector3 mWorldNormalWeighted[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;

    Ogre::Real mSpringVal[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;
    
    Ogre::Real mToe[InitialVehicleSetup::mWheelsAmount] = {0.0f, 0.0f, 0.0f, 0.0f};
    Ogre::Real mSteering[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;
    Ogre::Real mVelocity[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;
    Ogre::Real mWheelRotationalAngle[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;

    Ogre::Vector3 mWheelsImpulseLinear[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mWheelsImpulseTangent[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL
    Ogre::Vector3 mWheelsAveragedNormal[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL
    Ogre::Real mWheelsImpulseResulted[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL

    char mTerrainIndex[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;

    bool mIsCollided[InitialVehicleSetup::mWheelsAmount];//RR, RL, FR, FL;
};


#endif