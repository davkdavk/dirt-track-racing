#include <math.h>
#include <algorithm>

#include "PSCarEngine.h"

PSCarEngine::PSCarEngine(const InitialVehicleSetup& setup) :
    mInitialVehicleSetup(setup),
    mCurrentGear(0),
    mEngineRPM(0.0f),
    mTransmissionType(trManual)
{
    initDefaultGearBox();
}

void PSCarEngine::initDefaultGearBox()
{
    mGearCount = mInitialVehicleSetup.mGearCount;
    
    mChangeDown.resize(mGearCount);
    mChangeUp.resize(mGearCount);
    mGearRatio.resize(mGearCount);

    for(size_t q = 0; q < static_cast<size_t>(mGearCount); ++q)
    {
        mChangeDown[q] = mInitialVehicleSetup.mChangeDown[q];
        mChangeUp[q] = mInitialVehicleSetup.mChangeUp[q];
        mGearRatio[q] = mInitialVehicleSetup.mGearRatio[q];
    }
}

void PSCarEngine::initAdvancedAutoGearBox()
{
    mGearCount = 9;

    mChangeDown.resize(mGearCount);
    mChangeUp.resize(mGearCount);
    mGearRatio.resize(mGearCount);

    mChangeDown[0] = 0.0f;
    mChangeUp[mGearCount - 1] = 1000000.00f;
    mGearRatio[mGearCount - 1] = 1.0f;

    // keep revs near 7k (max power)
    for(size_t q = 0; q < static_cast<size_t>(mGearCount - 1); ++q)
    {
        mChangeDown[q + 1] = 6500.0f;
        mChangeUp[q] = 7500.0f;
        mGearRatio[q] = 1.0f / (0.3f + 0.7f * static_cast<float>(q) / static_cast<float>(mGearCount - 1));
    }
}

void PSCarEngine::process(Ogre::Real wheelsAverageVel, Ogre::Real throttle, bool isNitro, Ogre::Real speed)
{
    const Ogre::Real last = mEngineRPM;
    if(mCurrentGear <= 0)
    {
        if(mCurrentGear == 0)//N
        {
            mEngineRPM = mEngineRPM * 0.975f - (mInitialVehicleSetup.mEngineIdleRevsStart - throttle * -11000.0f) * -0.02f;
        }
        else//R
        {
            Ogre::Real absVel = Ogre::Math::Abs(wheelsAverageVel);
            Ogre::Real velocityIdle = speedPerRev(0) * mInitialVehicleSetup.mEngineIdleRevsEnd;

            if(absVel > velocityIdle)
            {
                mEngineRPM = absVel / (speedPerRev(0));
            }
            else
            {
                mEngineRPM = absVel / velocityIdle * (mInitialVehicleSetup.mEngineIdleRevsEnd - mInitialVehicleSetup.mEngineIdleRevsStart) + mInitialVehicleSetup.mEngineIdleRevsStart;
            }
        }
    }
    else//1, 2, 3, 4
    {
        Ogre::Real absVel = Ogre::Math::Abs(wheelsAverageVel);
        Ogre::Real velocityIdle = speedPerRev(0) * mInitialVehicleSetup.mEngineIdleRevsEnd;

        if(absVel >= velocityIdle)
        {
            mEngineRPM = absVel / (speedPerRev(mCurrentGear - 1));
        }
        else
        {
            mEngineRPM = absVel / velocityIdle * (mInitialVehicleSetup.mEngineIdleRevsEnd - mInitialVehicleSetup.mEngineIdleRevsStart) + mInitialVehicleSetup.mEngineIdleRevsStart;
        }
    }

    if(mInitialVehicleSetup.mGame == 1 && speed < 2.5f)
    {
        // The clutch slips.
        const Ogre::Real part = speed < 1.25f ? speed : (2.5f - speed) * 0.4f;
        mEngineRPM = std::max(mEngineRPM, (1.0f - part) * mEngineRPM + part * throttle * 8000.0f);
    }
    if(mInitialVehicleSetup.mGame == 2 && mCurrentGear > 0 && mInitialVehicleSetup.mGearRatio[0] > 2.0f && mEngineRPM < 4000.0f)
    {
        // The trucks have a torque converter.
        mEngineRPM = std::min(last * 0.95f + (throttle * 11000.0f + mInitialVehicleSetup.mEngineIdleRevsStart) * 0.05f, 4000.0f);
    }

    //if(isNitro)
        //mEngineRPM *= 1.5f;

    if(mTransmissionType == trAuto || mTransmissionType == trAutoAdvanced)
    {
        if(mCurrentGear > 0)
        {
            if(mEngineRPM < mChangeDown[mCurrentGear - 1])
            {
                --mCurrentGear;
            }
            if(mEngineRPM > mChangeUp[mCurrentGear - 1])
            {
                ++mCurrentGear;
            }
            
            mCurrentGear = Ogre::Math::Clamp(mCurrentGear, 1, mGearCount);
        }
    }
}

void PSCarEngine::gearUp()
{
    if(mTransmissionType == trAuto || mTransmissionType == trAutoAdvanced)
    {
        if(mCurrentGear <= 0 && mCurrentGear < mInitialVehicleSetup.mGearCount) ++mCurrentGear;
    }
    else
        if(mCurrentGear < mInitialVehicleSetup.mGearCount) ++mCurrentGear;
}

void PSCarEngine::gearDown()
{
    if(mTransmissionType == trAuto || mTransmissionType == trAutoAdvanced)
    {
        if(mCurrentGear > 1)
        {
            mCurrentGear = 0;
        }
        else
        {
            if(mCurrentGear > -1) --mCurrentGear;
        }
    }
    else
        if(mCurrentGear > -1) --mCurrentGear;
}

void PSCarEngine::setTransmissionType(TransmissionType type)
{
    mTransmissionType = type;

    if(mTransmissionType != trAutoAdvanced) initDefaultGearBox();
    else initAdvancedAutoGearBox();
}

// How fast the driven wheels go at one turn a minute of the engine.
Ogre::Real PSCarEngine::speedPerRev(int gear) const
{
    Ogre::Real gearing = 1.0f;
    // Leadfoot's computer trucks have longer gears.
    if(mComputer && mInitialVehicleSetup.mGame == 2 && mInitialVehicleSetup.mGearRatio[0] > 2.0f)
        gearing = 2.5f;
    return gearing * 0.00183719f * mInitialVehicleSetup.mWheelRadius[0] / (mGearRatio[gear] * mInitialVehicleSetup.mFinalRatio);
}

Ogre::Real PSCarEngine::getInertia() const
{
    if(mCurrentGear == 0)
        return 0.0f;
    const Ogre::Real ratio = mGearRatio[mCurrentGear > 0 ? mCurrentGear - 1 : 0], last = mInitialVehicleSetup.mFinalRatio;
    return ((0.4f * powf(ratio, 0.8f) + mInitialVehicleSetup.mEngineInertia) * ratio * ratio + 0.4f * powf(last, 0.8f)) * last * last * 0.1f;
}

// Not a force but the work done: the slower the wheels turn, the more of a push it is.
Ogre::Real PSCarEngine::getPower(Ogre::Real throttle, Ogre::Real impulseLinearMod) const
{
    if(mCurrentGear == 0)
        return 0.0f;
    Ogre::Real power = mInitialVehicleSetup.mPower.getPoint(mEngineRPM - mInitialVehicleSetup.mEngineIdleRevsStart) *
        mInitialVehicleSetup.mAccelerationFactor * 0.00056338f * throttle * 0.000918274f;
    if(mCurrentGear > 0 && mCurrentGear < mGearCount && mEngineRPM > 7500.0f)
        power *= std::max((10000.0f - mEngineRPM) * 0.0004f, 0.0f);
    if(impulseLinearMod < 40.0f)
        power *= 1.0f + (40.0f - impulseLinearMod) * 0.0125f;
    return mCurrentGear > 0 ? power : std::max(power, 0.0f);
}
