#include <math.h>

#include "PhysicsWheels.h"

#include "Physics.h"
#include "PhysicsVehicle.h"
#include "../mesh/StaticMeshProcesser.h"
#include "../WiiProfile.h"
#include "../../wii_stubs/DirtData.h"

PhysicsWheels::PhysicsWheels(const InitialVehicleSetup& initialVehicleSetup, 
                        Physics* physics,
                        const StaticMeshProcesser* const meshProcesser)
    :   mInitialVehicleSetup(initialVehicleSetup),
        mPhysics(physics),
        mMeshProcesser(meshProcesser)
{}

PhysicsWheels::~PhysicsWheels()
{}

void PhysicsWheels::init(Ogre::SceneNode *wheelNodes[InitialVehicleSetup::mWheelsAmount])
{
    for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {
        mWheelNodes[q] = wheelNodes[q];
    }

    init(mInitialVehicleSetup);
}

void PhysicsWheels::init(const InitialVehicleSetup& vehicleSetup)
{
    Ogre::Vector3 carPos (vehicleSetup.mCarGlobalPos);
    carPos.z = -carPos.z;//original data is left hand

    for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {
        mWheelsSuspensionPointGlobal[q] = carPos;
        mSuspensionHeight[q] = vehicleSetup.mSuspensionDataWheel[q].x;
        mSuspensionHeightPrev[q] = mSuspensionHeight[q];
        mSpringVal[q] = 1.0f;
        mSteering[q] = vehicleSetup.mSuspensionDataWheel[q].y;
        mVelocity[q] = vehicleSetup.mSuspensionDataWheel[q].z;
        mToe[q] = 0.0f;
        mIsCollided[q] = false;
        mWheelRotationalAngle[q] = 0.0f;
        mTerrainIndex[q] = -1;
        mWorldNormalWeighted[q] = Ogre::Vector3::ZERO;
    }
}

void PhysicsWheels::initStep()
{
    Ogre::Vector3 carPos = mInitialVehicleSetup.mCarGlobalPos;
    carPos.z = -carPos.z;//original data is left hand

    Ogre::Matrix3 carRot;
    mInitialVehicleSetup.mCarRot.ToRotationMatrix(carRot);

    Ogre::Matrix3 carRotPS;
    Ogre::Vector3 carRotV[3];//original data is left hand
    carRotV[0] = Ogre::Vector3(carRot[0][0], carRot[1][0], -carRot[2][0]);
    carRotV[1] = Ogre::Vector3(carRot[0][1], carRot[1][1], -carRot[2][1]);
    carRotV[2] = Ogre::Vector3(-carRot[0][2], -carRot[1][2], carRot[2][2]);
    carRotPS.FromAxes(carRotV[0], carRotV[1], carRotV[2]);

    for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {
        Ogre::Vector3 suspLocal = mInitialVehicleSetup.mConnectionPointWheel[q];
        suspLocal.z = -suspLocal.z;//original data is left hand
        mGlobalPos[q] = carPos + carRotPS * suspLocal;

        Ogre::Real maxTravel = mInitialVehicleSetup.mMaxTravel * 0.5f;
        Ogre::Vector3 rotVal = maxTravel * carRotV[1];

        mWheelsSuspensionPointGlobalPrev[q] = mWheelsSuspensionPointGlobal[q];
        mWheelsSuspensionPointGlobal[q] = mGlobalPos[q] - rotVal;
        mWheelsSuspensionPoint2Global[q] = mWheelsSuspensionPointGlobal[q] - rotVal;
        mWheelsSuspensionPoint[q] = mWheelsSuspensionPoint2Global[q] - carPos;

        //mWheelsSuspensionGlobalPrev[q] = mWheelsSuspensionGlobal[q];
        mSuspensionHeightPrev[q] = mSuspensionHeight[q];

        mWheelsImpulseTangent[q] = Ogre::Vector3::ZERO;
        mWheelsAveragedNormal[q] = Ogre::Vector3::UNIT_Y;
        mWheelsImpulseResulted[q] = 0.0f;

        mTerrainIndex[q] = -1;
        mIsCollided[q] = false;
    }

}

void PhysicsWheels::reposition()
{
    WiiProfile::Scope profile(WiiProfile::Wheels);
    for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {
        Ogre::Vector3 connectionPoint = mInitialVehicleSetup.mConnectionPointWheel[q];
        connectionPoint.y -= mSuspensionHeight[q];
        //mWheelNodes[q]->setPosition(mWheelsSuspensionGlobal[q]);
        mWheelNodes[q]->setPosition(mInitialVehicleSetup.mCarGlobalPos + mInitialVehicleSetup.mCOGShift + mInitialVehicleSetup.mCarRot * connectionPoint);
    }
}

void PhysicsWheels::rerotation()
{
    WiiProfile::Scope profile(WiiProfile::Wheels);
    for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {

        Ogre::Quaternion finalRot = mInitialVehicleSetup.mCarRot;

        Ogre::Vector3 connectionPoint = mInitialVehicleSetup.mConnectionPointWheel[q];
        connectionPoint.y -= mSuspensionHeight[q];
        //mWheelNodes[q]->setPosition(mWheelsSuspensionGlobal[q]);
        mWheelNodes[q]->setPosition(mInitialVehicleSetup.mCarGlobalPos + mInitialVehicleSetup.mCOGShift + mInitialVehicleSetup.mCarRot * connectionPoint);

        mWheelRotationalAngle[q] += mVelocity[q] / mInitialVehicleSetup.mWheelRadius[q];
        if(mWheelRotationalAngle[q] <= -Ogre::Math::TWO_PI)
        {
            mWheelRotationalAngle[q] += Ogre::Math::TWO_PI;
        }
        else
        {
            mWheelRotationalAngle[q] -= Ogre::Math::TWO_PI;
        }

        Ogre::Quaternion rotDrive;
        rotDrive.FromAngleAxis(Ogre::Radian(-mWheelRotationalAngle[q]), Ogre::Vector3(1.0f, 0.0f, 0.0f));

        if(q >= 2)//front
        {
            Ogre::Quaternion turnWheel;
            turnWheel.FromAngleAxis(Ogre::Degree(mSteering[q] * 45.0f), Ogre::Vector3(0.0f, 1.0f, 0.0f));

            finalRot = finalRot * turnWheel * rotDrive;
        }
        else
        {
            finalRot = finalRot * rotDrive;
        }

        mWheelNodes[q]->setOrientation(finalRot);
    }

}

Ogre::Real PhysicsWheels::tyreWidth(size_t wheel) const
{
    const InitialVehicleSetup& v = mInitialVehicleSetup;
    if(mComputer && v.mGame == 1 && wheel < 2)
        return 1.617726f;// 42D9B7
    if(mComputer && v.mGame == 2)
        return v.mWheelWidth[wheel] * 0.72f / v.mWheelWidth[2];
    return v.mWheelWidth[wheel];
}

void PhysicsWheels::blendHandling(Ogre::Real speed)
{
    //40BAB0
    const InitialVehicleSetup& v = mInitialVehicleSetup;
    const Ogre::Real most = std::min(v.mSimulation * 1.25f, 1.0f);
    const Ogre::Real fast = Ogre::Math::Clamp((speed - v.mSimStart) / (v.mSimEnd - v.mSimStart), 0.0f, 1.0f);
    mPowerPart = (v.mPowerSlow * (1.0f - fast) + v.mPowerFast * fast) * (1.0f - most) + most;
    const Ogre::Real sim = ((1.0f - fast) * v.mSimPart + fast) * most, arcade = 1.0f - sim;
    mAlignConst = v.mAlignArcade * arcade + v.mAlignSim * sim;
    mFrontDrive = v.mFrontDriveArcade * arcade + v.mFrontDriveSim * sim;
    mSlope = v.mSlopeArcade * arcade + v.mSlopeSim * sim;
    mSlide = v.mSlideArcade * arcade + v.mSlideSim * sim;
    mSlideSpeed = v.mSlideSpeed / powf(100.0f, 2.0f * powf(sim, 1.5f));
}

Ogre::Real PhysicsWheels::calcVelocity(Ogre::Real vehicleVelocityMod, Ogre::Real throttle, Ogre::Real breaks, Ogre::Real handBreaks)
{
    mThrottleNow = throttle;
    mBrakeNow = breaks;
    mHandBrakeNow = handBreaks;

    //differential
    const Ogre::Real averageVel = (mVelocity[0] + mVelocity[1]) * 0.5f, apart = mInitialVehicleSetup.mDiffSlip;
    mVelocity[0] = (1.0f - apart) * averageVel + apart * mVelocity[0];
    mVelocity[1] = (1.0f - apart) * averageVel + apart * mVelocity[1];
    return averageVel;
}

void PhysicsWheels::calcVelocityMore(Ogre::Real power, int gear, Ogre::Real driveInertia)
{
    //40C400
    const InitialVehicleSetup& v = mInitialVehicleSetup;
    mDriveInertia = driveInertia;
    mGearNow = gear;
    const Ogre::Real brake = mBrakeNow * v.mBrakeStrength * 0.197f, hand = mHandBrakeNow * 0.394f;
    // The engine itself holds the car back.
    const Ogre::Real idle = mThrottleNow > 0.1f ? 0.0004f : mThrottleNow <= 0.0f ? 0.002f :
        (1.0f - mThrottleNow * 10.0f) * 0.002f + mThrottleNow * 0.004f;
    for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {
        const bool front = q >= 2;
        Ogre::Real& speed = mVelocity[q];
        if(gear != 0)
        {
            const Ogre::Real part = front ? mFrontDrive : 1.0f - mFrontDrive, radius = v.mWheelRadius[q];
            const Ogre::Real push = part * radius * radius * power /
                ((Ogre::Math::Abs(speed) * 0.000142f + 0.00003f) * (driveInertia + v.mWheelInertia[q]) * 0.484957f);
            speed += gear > 0 ? push : -push;
        }
        if(mIsCollided[q])
            speed -= tyreWidth(q) * 0.000275f;
        const Ogre::Real hold = front ? brake * v.mBrakePart[q] * 1.6f + 0.0002f : (brake + hand) * v.mBrakePart[q] + idle;
        speed = speed > 0.0f ? std::max(speed - hold, 0.0f) : std::min(speed + hold, 0.0f);
        if(v.mGame == 1 && !front && speed < 0.0f && gear >= 0)
            speed = std::max(speed * 0.93f, -80.0f);
    }
}

bool PhysicsWheels::getWheelCollision(size_t index) const
{
    return mIsCollided[index];
}

char PhysicsWheels::getWheelTerainIndex(size_t index) const
{
    return mTerrainIndex[index];
}

Ogre::Real PhysicsWheels::getWheelVelocity(size_t index) const
{
    // In the measure of Powerslide, which the sounds, the dust and the skid marks go by.
    return mVelocity[index] * 33.0f;
}

void PhysicsWheels::calcImpulses(const Ogre::Vector3& impulseRot, const Ogre::Vector3& impulseRotPrev, const Ogre::Vector3& normalisedImpulseRot,
                    const Ogre::Vector3& impulseLinear,
                    Ogre::Real recipMomentProj)
{
    if(impulseRot.length() == 0.0f)
    {
        for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
        {
            mWheelsImpulseLinear[q] = impulseLinear;
        }
    }
    else
    {
        for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
        {
            Ogre::Vector3 tangent = PhysicsVehicle::findTangent(normalisedImpulseRot, mWheelsSuspensionPoint[q]);
            if(tangent.x != 0.0f || tangent.y != 0.0f || tangent.z != 0.0f)
            {
                Ogre::Real recipAccel = mInitialVehicleSetup.mChassisMass * recipMomentProj;
                mWheelsImpulseLinear[q] = tangent.crossProduct(impulseRotPrev) * recipAccel + impulseLinear;
            }
            else
            {
                mWheelsImpulseLinear[q] = impulseLinear;
            }
        }
    }
}

void PhysicsWheels::process(PhysicsVehicle& vehicle, bool& processShift)
{
    WiiProfile::Scope profile(WiiProfile::Wheels);
    Ogre::Vector3 carPos = mInitialVehicleSetup.mCarGlobalPos;
    carPos.z = -carPos.z;//original data is left hand

    processShift = true;

    Ogre::Real shiftParam = 0.0f;

    Ogre::Matrix3 carRot;
    mInitialVehicleSetup.mCarRot.ToRotationMatrix(carRot);
    Ogre::Matrix3 carRotPS;
    Ogre::Vector3 carRotV[3];//original data is left hand
    carRotV[0] = Ogre::Vector3(carRot[0][0], carRot[1][0], -carRot[2][0]);
    carRotV[1] = Ogre::Vector3(carRot[0][1], carRot[1][1], -carRot[2][1]);
    carRotV[2] = Ogre::Vector3(-carRot[0][2], -carRot[1][2], carRot[2][2]);
    carRotPS.FromAxes(carRotV[0], carRotV[1], carRotV[2]);

    //for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    for(int q = InitialVehicleSetup::mWheelsAmount - 1; q >= 0; --q)
    {

        const Ogre::Real tol = 0.00001f;
        Ogre::Vector3 averagedSuspensionPos = mWheelsSuspensionPointGlobal[q] + mWheelsSuspensionPointGlobalPrev[q];
        averagedSuspensionPos *= 0.5f;

        Ogre::Vector3 diffPos = mWheelsSuspensionPointGlobal[q] - mWheelsSuspensionPointGlobalPrev[q];
        Ogre::Real averageLen = diffPos.length() * 0.5f - (mInitialVehicleSetup.mMaxTravel * -0.5f) + mInitialVehicleSetup.mWheelRadius[q];

        size_t foundIndex;
        Ogre::Real distance;
        bool isSphereCollided = mMeshProcesser->collideSphere(mWheelsSuspensionPoint2Global[q], mInitialVehicleSetup.mWheelRadius[q], tol,
                                        averagedSuspensionPos, averageLen,
                                        foundIndex, distance);

        if(isSphereCollided)
        {
            const FoundCollision& collision = mMeshProcesser->getCollision(foundIndex);
            Ogre::Vector3 pointOnStaticA, pointOnStaticB, pointOnStaticC;
            mMeshProcesser->getGeoverts(collision, pointOnStaticA, pointOnStaticC, pointOnStaticB);

            Ogre::Vector2 pointOnStaticTextureA, pointOnStaticTextureB, pointOnStaticTextureC;
            mMeshProcesser->getGeovertsTexture(collision, pointOnStaticTextureA, pointOnStaticTextureC, pointOnStaticTextureB);


            Ogre::Vector3 worldNormal = collision.mNormal;

            Ogre::Real projUp = carRotV[1].dotProduct(worldNormal);
            Ogre::Real suspHeight;
            if(projUp <= 0.0f)//rolled over
            {
                suspHeight = mSuspensionHeightPrev[q];
                shiftParam = 0.0f;
            }
            else
            {
                Ogre::Real dotPWheels = mGlobalPos[q].dotProduct(worldNormal);
                Ogre::Real dotPStatic = pointOnStaticA.dotProduct(worldNormal);
                suspHeight = (dotPWheels - (dotPStatic + mInitialVehicleSetup.mWheelRadius[q])) / projUp;

                if(suspHeight < 0.0f)
                    shiftParam = -(projUp * suspHeight) - 0.25f;
            }
            if(processShift)
            {
                if(shiftParam <= 0.0f)
                    processShift = false;
                else
                    mWorldNormalWeighted[q] = worldNormal * shiftParam;
            }

            suspHeight = calcSuspensionLength(vehicle, suspHeight, q);

            mSuspensionHeight[q] = suspHeight;

            Ogre::Vector3 suspLocal = mInitialVehicleSetup.mConnectionPointWheel[q];
            suspLocal.z = -suspLocal.z;//original data is left hand
            suspLocal.y -= suspHeight;
            mWheelsSuspensionRot[q] = carRotPS * suspLocal;
            mWheelsSuspensionGlobal[q] = carPos + mWheelsSuspensionRot[q];

            const Ogre::Image * terrainMap = mMeshProcesser->getTerrainMap(mMeshProcesser->getTerrainName(collision));
            Ogre::Vector2 texCoords = PhysicsVehicle::findTexCoordinates(worldNormal, 
                mWheelsSuspensionGlobal[q],
                pointOnStaticA, pointOnStaticB, pointOnStaticC,
                pointOnStaticTextureA, pointOnStaticTextureB, pointOnStaticTextureC
                );
            mTerrainIndex[q] = mMeshProcesser->getTerrainType(terrainMap, texCoords);

            Ogre::Vector3 averagedNormal;
            Ogre::Real finalDistance = averageCollisionNormal(carRotV[1], q, averagedNormal);

            mWheelsImpulseTangent[q] = PhysicsVehicle::findTangent(worldNormal, mWheelsImpulseLinear[q]);

            Ogre::Real suspWeight;
            if(q >= 2)//front wheels
            {
                suspWeight = mInitialVehicleSetup.mFrontSuspension;
            }
            else
            {
                suspWeight = 1.0f;
            }

            if(finalDistance < 0.0f)finalDistance = 0.0f;

            Ogre::Real risingDampWeight = 1.0f;
            Ogre::Real impulseProj = -mWheelsImpulseLinear[q].dotProduct(averagedNormal);
            if(impulseProj < 0.0f)
            {
                impulseProj = -impulseProj;
                risingDampWeight = -mInitialVehicleSetup.mRisingDamp;
            }

            Ogre::Real d_dv = mInitialVehicleSetup.mWheelUnderGroundDDV.getPoint(finalDistance);
            Ogre::Real v_dv = mInitialVehicleSetup.mWheelUnderGroundVDV.getPoint(impulseProj) * d_dv * risingDampWeight;
            Ogre::Real d_d = mInitialVehicleSetup.mWheelUnderGroundDD.getPoint(finalDistance) + v_dv;
            Ogre::Real resultedImpulse = (mInitialVehicleSetup.mWheelUnderGroundVV.getPoint(impulseProj) * risingDampWeight + d_d) * suspWeight;

            if(resultedImpulse < 0.0f) resultedImpulse = 0.0f;
            if(resultedImpulse > 100.0f) resultedImpulse = 100.0f;

            mWheelsAveragedNormal[q] = averagedNormal;
            mWheelsImpulseResulted[q] = resultedImpulse;

            Ogre::Vector3 impulseInc = averagedNormal * resultedImpulse;

            if(mInitialVehicleSetup.mGame == 1 && averagedNormal.y <= 0.6f && carRotV[1].y > 0.5f)
            {
                // Dirt Track Racing 2 does not let a wheel take a wall for the ground, or the car would drive up it. So a wall
                // pushes it aside, and does not turn it over.
                impulseInc.y = 0.0f;
                vehicle.adjustImpulseInc(mWheelsSuspensionRot[q] - carRotV[1] * carRotV[1].dotProduct(mWheelsSuspensionRot[q]), impulseInc);
            }
            else
                vehicle.adjustImpulseInc(mWheelsSuspensionRot[q], impulseInc);

            if(q >= 2)//front
            {
                Ogre::Real xAxisDot = carRotV[0].dotProduct(impulseInc);
                Ogre::Real zAxisDot = carRotV[2].dotProduct(impulseInc);

                if(q == 2)//right
                {
                    vehicle.mSteeringAdditionalParam -= (zAxisDot - xAxisDot) * 0.02f;
                }
                else//left
                {
                    vehicle.mSteeringAdditionalParam -= (zAxisDot + xAxisDot) * -0.02f;
                }
            }


            mIsCollided[q] = true;
        }
        else
        {
            mSuspensionHeight[q] = calcSuspensionLength(vehicle, mInitialVehicleSetup.mMaxTravel * 2.0f, q);
        }
    }
}

Ogre::Real PhysicsWheels::averageCollisionNormal(const Ogre::Vector3& matrixYColumn, size_t wheelIndex, Ogre::Vector3& averagedNormal) const
{
    const Ogre::Real wheelRad = mInitialVehicleSetup.mWheelRadius[wheelIndex] * 4.0f;
    const Ogre::Real wheelRadSqr = wheelRad * wheelRad;
    const Ogre::Real wheelRadSqrMul = mInitialVehicleSetup.mWheelRadius[wheelIndex] * mInitialVehicleSetup.mWheelRadius[wheelIndex] * 15.8f;

    Ogre::Real finalDistance = 0.0f;

    averagedNormal = Ogre::Vector3::ZERO;

    const std::vector<size_t>& arrayOfCollisions = mMeshProcesser->getArrayOfCollisions();
    const size_t amountCollisions = arrayOfCollisions.size();
    for(size_t q = 0; q < amountCollisions; ++q)
    {
        const FoundCollision& collision = mMeshProcesser->getCollision(arrayOfCollisions[q]);

        Ogre::Real distance = -collision.mDistance;

        Ogre::Vector3 worldNormal = collision.mNormal;

        Ogre::Real projUp = matrixYColumn.dotProduct(worldNormal);
        if(projUp < 0.0f) projUp = 0.0f;

        Ogre::Real distWeight = (1.0f - projUp) * mInitialVehicleSetup.mMaxTravel;
        distance -= (distWeight * -0.7f);

        if(distance > finalDistance) finalDistance = distance;

        Ogre::Vector3 pointOnStaticA, pointOnStaticB, pointOnStaticC;
        mMeshProcesser->getGeoverts(collision, pointOnStaticA, pointOnStaticC, pointOnStaticB);

        Ogre::Vector3 A_sub_C = pointOnStaticA - pointOnStaticC;
        Ogre::Vector3 B_sub_A = pointOnStaticB - pointOnStaticA;
        Ogre::Vector3 C_sub_B = pointOnStaticC - pointOnStaticB;

        Ogre::Real diff1 = A_sub_C.dotProduct(B_sub_A);
        Ogre::Real diff2 = C_sub_B.dotProduct(B_sub_A);
        Ogre::Real diff3 = A_sub_C.dotProduct(C_sub_B);

        Ogre::Real diff1m = -diff1;
        Ogre::Real diff2m = -diff2;
        Ogre::Real diff3m = -diff3;

        Ogre::Real dot;
        Ogre::Real valA;
        Ogre::Vector3 valB;

        if(diff1m < diff2m)
        {
            if(diff1m <= diff3m)//diff1m is minimum
            {
                dot = C_sub_B.squaredLength();
                valA = diff2 * diff2 / dot;
                valB = B_sub_A;
            }
            else//diff3m is minimum
            {
                dot = B_sub_A.squaredLength();
                valA = diff1 * diff1 / dot;
                valB = A_sub_C;
            }
        }
        else
        {
            if(diff3m <= diff2m)//diff3m is minimum
            {
                dot = B_sub_A.squaredLength();
                valA = diff1 * diff1 / dot;
                valB = A_sub_C;
            }
            else//diff2m is minimum
            {
                dot = A_sub_C.squaredLength();
                valA = diff3 * diff3 / dot;
                valB = C_sub_B;
            }
        }

        Ogre::Real len = Ogre::Math::Sqrt(valB.squaredLength() - valA);

        Ogre::Real valWheel;

        if(dot < wheelRadSqr) valWheel = Ogre::Math::Sqrt(dot);
        else valWheel = wheelRad;

        if(len > wheelRad) len = wheelRad;

        Ogre::Real lenValWheel = len * valWheel;

        Ogre::Real impulseProj = -mWheelsImpulseLinear[wheelIndex].dotProduct(worldNormal);
        if(impulseProj < 0.0f) impulseProj = 0.0f;

        Ogre::Real impulseProjMul = 8.0f - impulseProj * -0.2f;

        if(lenValWheel < wheelRadSqrMul) impulseProjMul = 8.0f;

        Ogre::Real weight = lenValWheel * impulseProjMul;

        averagedNormal += worldNormal * weight;
    }

    Ogre::Real averageLenSqr = averagedNormal.squaredLength();
    if(averageLenSqr <= 0.0f) averagedNormal = Ogre::Vector3::UNIT_Y;
    else
    {
        averagedNormal.normalise();
    }

    return finalDistance;
}

float PhysicsWheels::calcSuspensionLength(const PhysicsVehicle& vehicle, float len, size_t wheelIndex)
{
    float res = 0.0f;

    if(len > 0.0f)
    {
        if(len < mInitialVehicleSetup.mMaxTravel)
        {
            res = len;
            mSpringVal[wheelIndex] *= 0.95f;
            if(mSpringVal[wheelIndex] < 1.0f)
                mSpringVal[wheelIndex] = 1.0f;
        }
        else
        {
            res = mInitialVehicleSetup.mMaxTravel;
            mSpringVal[wheelIndex] = 1.0f;
        }
    }
    else
    {
        res = 0.0f;
        mSpringVal[wheelIndex] *= 1.015f;
            if(mSpringVal[wheelIndex] > 2.0f)
                mSpringVal[wheelIndex] = 2.0f;
    }

    if(vehicle.isHover()) res = 0.0f;

    return res;
}

void PhysicsWheels::calcPhysics(PhysicsVehicle& vehicle, Ogre::Real throttle, Ogre::Real breaks, Ogre::Real handBreaks, Ogre::Real tractionScale, Ogre::uint8& throttleAdjusterCounter, Ogre::Real throttleAdjuster, Ogre::Vector3& gravityVelocity)
{
    WiiProfile::Scope profile(WiiProfile::Wheels);
    Ogre::Matrix3 carRot;
    mInitialVehicleSetup.mCarRot.ToRotationMatrix(carRot);
    Ogre::Vector3 carRotV[3];//original data is left hand
    carRotV[0] = Ogre::Vector3(carRot[0][0], carRot[1][0], -carRot[2][0]);
    carRotV[1] = Ogre::Vector3(carRot[0][1], carRot[1][1], -carRot[2][1]);
    carRotV[2] = Ogre::Vector3(-carRot[0][2], -carRot[1][2], carRot[2][2]);

    Ogre::Real breaksOrig = breaks;

    Ogre::Vector3 maxWheelNormal = Ogre::Vector3::ZERO;
    maxWheelNormal.y = -2.0f;

    //40A310
    const InitialVehicleSetup& v = mInitialVehicleSetup;
    const Ogre::Vector3 &right = carRotV[0], &up = carRotV[1], &ahead = carRotV[2];
    const Ogre::Real invMass = v.mChassisInvMass, speed = vehicle.mVehicleVelocityMod, hardness = getHardness();
    const bool computer = mComputer, second = v.mGame == 1, stadium = v.mGame == 2;
    blendHandling(speed);

    const Ogre::Real steer = (mSteering[3] - mToe[3]) / mSteerRange;
    const Ogre::Real turned = std::min(Ogre::Math::Abs(steer) / v.mTurnFinish, 1.0f);
    const Ogre::Real shift = (1.0f - v.mOversteer) * v.mLowFrontTraction * -0.11f, pressed = std::max(handBreaks, breaks) * (second ? 0.06f : 0.17f);
    const Ogre::Real rearTraction = v.mLowRearTraction - shift + (v.mHighRearTraction - v.mLowRearTraction) * turned - pressed;
    const Ogre::Real frontTraction = v.mLowFrontTraction + shift + (v.mHighFrontTraction - v.mLowFrontTraction) * turned + pressed;

    const Ogre::Real wholeImpulse = vehicle.mImpulseLinear.length();
    const Ogre::Real straight = wholeImpulse > 0.0001f ? ahead.dotProduct(vehicle.mImpulseLinear) / wholeImpulse : 0.0f;
    // Dirt Track Racing 2: the track is not the same in all of its width, and a car that goes sideways has less grip.
    Ogre::Real groundFront = v.mTyreGrip, groundRear = v.mTyreGrip;
    const Ogre::Real aside = wholeImpulse > 0.0001f ? right.dotProduct(vehicle.mImpulseLinear) / wholeImpulse * std::min(speed, 1.0f) : 0.0f;
    if(second)
    {
        const Ogre::Real part = std::max(Ogre::Math::Abs(straight), 0.55f);
        const Ogre::Real lost = part < 0.78f && wholeImpulse > 0.0001f ? (0.78f - part) * 0.35f * std::min(speed * 0.25f, 1.0f) : 0.0f;
        groundFront = groundRear = DirtData::laneGrip(v.mCarGlobalPos.x, -v.mCarGlobalPos.z) * (1.0f - 2.0f * lost);
        if(groundRear > 1.0f)
            groundRear = (groundRear + 1.0f) * 0.5f;
        groundFront *= v.mTyreGrip;
        groundRear *= v.mTyreGrip;
    }
    const Ogre::Real sideways = Ogre::Math::Abs(straight) < 0.75f ? 1.0f - (0.75f - Ogre::Math::Abs(straight)) * hardness * 0.05f : 1.0f;
    const Ogre::Real slower = speed < 1.75f ? 1.1f : speed < 5.0f ? 1.1f - (speed - 1.75f) * 0.08f : 0.84f;
    const Ogre::Real spinning = up.dotProduct(vehicle.mImpulseRot);

    size_t wheelsOnRoad = 0;
    Ogre::Real held = 0.0f;
    mFrontSlip = mRearSlip = mFrontGrip = 0.0f;

    for(int q = InitialVehicleSetup::mWheelsAmount - 1; q >= 0; --q)
    {
        if(!mIsCollided[q])
        {
            if(second)
                mVelocity[q] *= 0.992f;
            continue;
        }
        ++wheelsOnRoad;
        const bool front = q >= 2;
        const TerrainData& terrain = mMeshProcesser->getTerrainData(mTerrainIndex[q]);
        const Ogre::Real along = std::max(terrain.mLatitudinalGripMultiplier, 0.01f), across = terrain.mLongtitudinalGripMultiplier, over = terrain.mCombinedMultiplier;
        const Ogre::Vector3& normal = mWheelsAveragedNormal[q];
        const Ogre::Vector3& moving = mWheelsImpulseTangent[q];
        if(normal.y > maxWheelNormal.y) maxWheelNormal = normal;

        const Ogre::Real width = tyreWidth(q);
        Ogre::Real load = v.mSuspensionTraction.getPoint(mWheelsImpulseResulted[q] * 4.0f / (v.mChassisMass * v.mGravityVelocity) *
            (stadium ? invMass * 45.0f : 1.0f));
        if(stadium)
            load *= v.mChassisMass * 0.0222222f;
        Ogre::Real turning = mVelocity[q], weight = load;
        const bool wall = (up.dotProduct(normal) <= 0.6f || (second && normal.y <= 0.15f)) && normal.y <= 0.6f;
        if(wall && second)
        {
            if(!computer)
                turning = 0.0f;
            if(mOnRoad > 0)
            {
                // It slides along and is turned away.
                weight *= 0.001f;
                if(!computer)
                    vehicle.mImpulseLinear *= 0.991f;
                vehicle.mImpulseRotInc += up * (std::max(16.0f - speed * 16.0f, 4.0f) * (q % 2 == 0 ? 1.0f : -1.0f));
            }
        }
        else if(wall)
        {
            if(!computer)
                turning *= 0.05f;
            weight *= 0.15f;
        }

        // The way the wheel points.
        Ogre::Vector3 heading = PhysicsVehicle::findTangent(normal, ahead);
        heading.normalise();
        heading = Ogre::Math::Sin(mSteering[q]) * heading.crossProduct(normal) + Ogre::Math::Cos(mSteering[q]) * heading;

        const Ogre::Vector3 sliding = (heading * turning - moving * invMass) * 33.0f;
        const Ogre::Vector3 slidingAcross = sliding - heading * heading.dotProduct(sliding);
        weight *= (front ? frontTraction : rearTraction) * tractionScale;
        if(v.mGame == 0)
            weight *= (front ? 1.1f - throttle * 0.08f : 1.05f - throttle * 0.03f) * slower * sideways;
        else
            weight *= front ? groundFront : groundRear;

        const Ogre::Real forward = heading.dotProduct(moving), sign = forward < 0.0f ? -1.0f : 1.0f;
        const Ogre::Real whole = moving.length() + 0.001f, cosine = Ogre::Math::Clamp(forward / whole, -1.0f, 1.0f);

        const Ogre::Vector3 rolling = moving * (-invMass * ((1.0f - Ogre::Math::Abs(cosine)) * v.mSideResist +
            Ogre::Math::Abs(cosine) * v.mForwardResist * width) * terrain.mRollResistance * weight / Ogre::Math::Sqrt(whole * invMass));

        // Sideways, by the angle between where the wheel points and where it goes.
        Ogre::Real angled = acosf(cosine) * across * (second && front ? 1.07f : 1.04f) + 0.001f;
        const Ogre::Real mostAcross = across * 0.85f;
        if(angled < mostAcross)
            angled = powf(angled / mostAcross, 0.85f) * mostAcross;

        // Along it, by how much faster or slower the wheel turns than it rolls.
        const Ogre::Real mostAlong = along * 0.85f;
        const auto turns = [&](Ogre::Real rolls)
        {
            const Ogre::Real s = (turning / (rolls * invMass + 0.0015f) - 1.0f) * along * width * 1.1f;
            Ogre::Real a = Ogre::Math::Abs(s);
            if(a < mostAlong)
                a = powf(a / mostAlong, 0.8f) * mostAlong;
            return s < 0.0f ? -a : a;
        };
        Ogre::Real driven = turns(forward);
        const Ogre::Real used = Ogre::Math::Sqrt(driven * driven / (width * width * 1.21f) + angled * angled / (over * over));

        const Ogre::Vector3 side = heading.crossProduct(up);
        const bool one = moving.dotProduct(side) > 0.0f;
        if(front)
            mSlipSide = one ? -1.0f : 1.0f;

        // The tyres turn the car towards where it goes.
        Ogre::Real leaning = steer * (one ? 0.6f : -0.6f);
        if(leaning > 1.0f)
            leaning *= 0.5f;
        const Ogre::Real alignRear = v.mAlignRear + (second ? (1.0f - throttle) * 0.6f : 0.0f);
        Ogre::Vector3 align = up * ((1.0f + leaning) * (front ? v.mAlignFront : alignRear) * angled * (one ? 1.0f : -1.0f));
        if(align.y * vehicle.mImpulseRot.y > 0.0f)
            align /= 1.0f + Ogre::Math::Abs(invMass * vehicle.mImpulseRot.y) * 5.0f;

        const Ogre::Vector3 slip = slidingAcross * (angled / (slidingAcross.length() + 0.0001f));
        Ogre::Vector3 force;
        Ogre::Real loose = 0.0f;
        if(used > along * 0.2f)
        {
            Ogre::Vector3 slide = sliding * ((1.0f / (sliding.length() + 0.0001f) + mSlideSpeed) * along * mSlide * weight * (second ? front ? 1.09f : 1.03f : 1.0f));
            const Ogre::Vector3 slideAlong = heading * heading.dotProduct(slide);
            slide = slideAlong * width + (slide - slideAlong) * over;
            loose = (used - along * 0.2f) / (along * 0.65f);
            if(used < mostAlong)
            {
                const Ogre::Real firm = 1.0f - loose;
                driven = turns(whole * firm * sign + loose * forward);
                vehicle.mImpulseRotInc += align * (powf(firm, v.mAlignSlope) + mAlignConst);
                force = (slip + heading * driven) * (firm * weight) + slide * loose;
            }
            else
            {
                vehicle.mImpulseRotInc += align * mAlignConst;
                force = slide;
            }
        }
        else
        {
            driven = turns(whole * sign);
            vehicle.mImpulseRotInc += align * (1.0f + mAlignConst);
            force = (slip + heading * driven) * weight;
        }

        if(second && groundRear > 0.67f)
            force += heading * (heading.dotProduct(sliding) * weight * 0.0003f * (groundRear - 0.67f) * (1.0f - Ogre::Math::Abs(aside) * 0.5f));

        (front ? mFrontSlip : mRearSlip) += loose * 0.5f;
        if(front)
            mFrontGrip += 0.99f * along;
        held += along * weight;

        const Ogre::Real pull = heading.dotProduct(force), mixed = std::min(loose, 1.0f);
        const Ogre::Real back = (1.0f - mixed) * force.length() * (pull < 0.0f ? -1.0f : 1.0f) + mixed * pull;
        if(front)
            vehicle.mSteeringAdditionalParam -= up.crossProduct(heading).dotProduct(force) * -0.02f;

        // The later games let tyres that do not slide hold more.
        const Ogre::Real firmer = second ? 1.4f - 0.4f * mixed : stadium ? 1.2f - 0.2f * mixed : 1.0f;
        vehicle.adjustImpulseInc(mWheelsSuspensionRot[q], (force + rolling) * firmer);

        if(!wall || computer)
        {
            const Ogre::Real warm = std::min(loose, 1.5f) * width * (second ? 0.04f : 0.02f), radius = v.mWheelRadius[q];
            const Ogre::Real inertia = (front ? mFrontDrive : 1.0f - mFrontDrive) * mDriveInertia + v.mWheelInertia[q];
            mVelocity[q] -= back * radius * radius * (back * mVelocity[q] > 0.0f ? 1.0f + warm : 1.0f - warm) / (inertia * 0.484957f);
            if(second && !front)// a wheel that goes sideways slows down
                mVelocity[q] *= 0.999f + 0.001f * Ogre::Math::Clamp((Ogre::Math::Abs(cosine) + 0.25f) * 3.0f - 2.0f, 0.0f, 1.0f);
            // Pulling lifts the nose, braking drops it.
            if(second)
                vehicle.mImpulseRotInc += right * (back * 2.22f * (back > 0.0f ? throttle : 1.0f));
            else if(stadium)
                vehicle.mImpulseRotInc += right * (back * 1.4f * (back > 0.0f ? throttle : 1.0f));
        }
    }

    mOnRoad = static_cast<int>(wheelsOnRoad);
    // The car as a whole turns as the wheel is turned.
    if(second)
    {
        const Ogre::Real spin = spinning * 0.013f, wants = vehicle.mSteeringOriginal - spin;
        Ogre::Real turn = wants * mSlope + Ogre::Math::Clamp(wants * 50.0f, -1.0f, 1.0f) * v.mWheelAlign * (wants < 0.0f ? DirtData::turnBack() : 1.0f);
        if(mGearNow < 0)
            turn *= -1.0f - 2.0f * Ogre::Math::Sqrt(speed);
        if(right.dotProduct(vehicle.mImpulseLinear) * spin < 0.0f)
            turn -= spin * 4.0f;
        vehicle.mImpulseRotInc += up * (held * turn - (aside < 0.0f ? -1.0f : 1.0f) * std::min(aside * aside, 0.25f) * 0.925f);
    }
    else
    {
        const Ogre::Real wants = vehicle.mSteeringOriginal - spinning * 0.013f;
        vehicle.mImpulseRotInc += up * (held * (wants * v.mWheelAlignSlope + Ogre::Math::Clamp(wants * 50.0f, -1.0f, 1.0f) * v.mWheelAlign));
    }
    // And what it does is drawn a little towards where it points.
    if(straight > 0.0f && wholeImpulse > 0.0001f)
    {
        vehicle.mImpulseLinear += ahead * (powf(straight, v.mTowardsSense) * v.mTowardsMost * held);
        vehicle.mImpulseLinear *= wholeImpulse / vehicle.mImpulseLinear.length();
    }

    if(/*check noRoll*/ false && maxWheelNormal.y > -1.0f)//no roll for easy mode only
    {
        vehicle.adjustRot(maxWheelNormal, carRotV[1], 4.0f);
    }

    if(vehicle.isSpider())
    {
        Ogre::Vector3 normal(Ogre::Vector3::ZERO);
        float amount = 0.0f;

        for(int q = InitialVehicleSetup::mWheelsAmount - 1; q >= 0; --q)
        {
            if(mIsCollided[q])
            {
                normal += mWheelsAveragedNormal[q];
                ++amount;
            }
        }

        if(amount > 0.0f) gravityVelocity = (-mInitialVehicleSetup.mGravityVelocity / amount) * normal;
    }

    if(vehicle.isICBM())
    {
        vehicle.mImpulseLinearInc -= carRotV[2] * -3.0f;
    }

    if(vehicle.isApollo())
    {
        Ogre::Real amount = static_cast<float>(vehicle.mApolloAmount) * 0.03f;

        if(vehicle.mApolloAmount < 60) ++vehicle.mApolloAmount;

        vehicle.mImpulseLinearInc += carRotV[1] * amount - vehicle.mSteeringOriginal * 0.1f * carRotV[0] + (throttle - breaksOrig) * 0.12f * carRotV[2];

        {
            Ogre::Vector3 diffRot = carRotV[1] - vehicle.mSteeringOriginal * 0.1f * carRotV[0] + (throttle - breaksOrig) * 0.12f * carRotV[2];

            vehicle.adjustRot(diffRot, carRotV[1], vehicle.mVehicleVelocityMod * 40.0f);
        }

        {
            Ogre::Vector3 diffRot(carRotV[0].x, 0.0f, carRotV[0].z);
            diffRot.normalise();

            vehicle.adjustRot(diffRot, carRotV[0], 2.0f);
        }

        vehicle.mImpulseRot.y += vehicle.mSteeringOriginal;
        vehicle.mImpulseRot *= mInitialVehicleSetup.mAirDensityRot * mInitialVehicleSetup.mAirDensityRot * mInitialVehicleSetup.mAirDensityRot;
    }

    if(vehicle.isLunar())
    {
        gravityVelocity *= 0.33f;
    }

    if(vehicle.isJump() && wheelsOnRoad)
    {
        vehicle.mImpulseLinearInc -= carRotV[1] * -20.0f;
    }
    if(vehicle.isJump() && !wheelsOnRoad)
    {
        vehicle.disableJump();
        vehicle.mDisableJump();
    }

    if(vehicle.isHover())
    {
        Ogre::Vector3 maxNormal(0.0f, -1.0f, 0.0f);

        for(int q = InitialVehicleSetup::mWheelsAmount - 1; q >= 0; --q)
        {
            if(mIsCollided[q])
            {
                if(mWheelsAveragedNormal[q].y > maxNormal.y)
                {
                    maxNormal = mWheelsAveragedNormal[q];
                }
            }
        }

        if(wheelsOnRoad)
        {
            Ogre::Vector3 adjRot = maxNormal - vehicle.mSteeringOriginal * 0.9f * carRotV[0] + (throttle - breaksOrig) * 0.3f * carRotV[2];
            vehicle.adjustRot2(adjRot, carRotV[1], 2.5f);
        }

        vehicle.mImpulseLinearInc += (throttle * 0.8f - breaksOrig * 0.4f) * carRotV[2] - carRotV[1] * -0.5f;

        vehicle.mImpulseRot *= mInitialVehicleSetup.mAirDensityRot * mInitialVehicleSetup.mAirDensityRot * mInitialVehicleSetup.mAirDensityRot;

        Ogre::Vector3 adjRotMore = vehicle.mSteeringOriginal * -2.0f * carRotV[0];
        vehicle.mImpulseRotInc += adjRotMore.crossProduct(carRotV[2]);
    }

    if(vehicle.isGlider() && (!wheelsOnRoad || breaksOrig > 0.0f))
    {
        Ogre::Vector3 averagedRot = carRotV[1] * 0.95f - carRotV[2] * 0.05f;
        averagedRot.normalise();

        Ogre::Vector3 scaledImpulse = vehicle.mImpulseLinear / (mInitialVehicleSetup.mChassisMass * vehicle.mVehicleVelocityMod);
        
        Ogre::Real scaledLen = scaledImpulse.dotProduct(averagedRot);
        Ogre::Real scaledLenOrig = scaledLen;

        scaledLen = Ogre::Math::Abs(scaledLen);
        if(scaledLen > 0.3f) scaledLen = 0.3f - scaledLen * 0.25f;

        Ogre::Real scaler = scaledLen * scaledLenOrig * vehicle.mVehicleVelocityMod * -22.0f;
        vehicle.mImpulseLinearInc += scaler * averagedRot - carRotV[2] * -0.3f;

        Ogre::Vector3 rotVec = carRotV[1] - vehicle.mSteeringOriginal * 0.12f * carRotV[0] + (throttle - breaksOrig) * 0.12f * carRotV[2];
        vehicle.adjustRot(rotVec, carRotV[1], vehicle.mVehicleVelocityMod * 50.0f);

        Ogre::Vector3 rotVec2 = carRotV[2] * 0.01f - Ogre::Vector3::UNIT_Y * -0.99f;
        rotVec2.normalise();
        vehicle.adjustRot(rotVec2, carRotV[1], vehicle.mVehicleVelocityMod * 0.48f);

        vehicle.adjustRot(scaledImpulse, carRotV[2], vehicle.mVehicleVelocityMod * 15.0f);

        vehicle.mImpulseRot.y -= carRotV[0].y * -2.0f;

        vehicle.mImpulseRot *= mInitialVehicleSetup.mAirDensityRot * mInitialVehicleSetup.mAirDensityRot;
    }

    if(throttleAdjusterCounter > 0)
        --throttleAdjusterCounter;

}

void PhysicsWheels::setSteering(Ogre::Real value)
{
    for(int q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
        if(q >= 2 || mToe[q] != 0.0f)
            mSteering[q] = (q >= 2 ? value : 0.0f) + mToe[q];
}