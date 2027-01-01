// What happens to a car that is driven hard, as the two games do it (Dirt Track Racing 406970, 407150 and 413F30, Dirt Track
// Racing 2 406060, 406750 and 415CF0): eight parts of the body around it, the engine and the gearbox.
#ifndef DAMAGE_H
#define DAMAGE_H

#include "../includes/OgreInclude.h"

class GameState;
class PhysicsVehicle;

namespace Damage
{
    enum Level { None, Light, Full };
    // After the cars are made. length is how much of a whole race this is: in a short one everything wears faster.
    void begin(GameState& gs, int level, float length);
    void end();
    bool on();
    // After the car's own step.
    void step(PhysicsVehicle& vehicle);
    // Another car touches it. where is towards that one, and speed is how fast they close, in a step.
    void touched(PhysicsVehicle& vehicle, const Ogre::Vector3& where, const Ogre::Vector3& impulse);
    float power(const PhysicsVehicle& vehicle);// what the engine still gives
    bool broken(const PhysicsVehicle& vehicle);// and out of the race
    int brokenCars();
    // From 1, whole, to 0. The sides are front, left, right and back.
    struct Condition { float side[4], engine, gearbox, body[8]; };
    bool condition(const PhysicsVehicle& vehicle, Condition& out);
}

#endif
