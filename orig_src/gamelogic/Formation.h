// The rolling start of Dirt Track Racing and Dirt Track Racing 2, and the cars behind one another under a yellow flag. The
// cars are led along the track in rows, as fast and as far apart as the track's own file says, and then let go.
#ifndef FORMATION_H
#define FORMATION_H

#include "../includes/OgreInclude.h"

class GameState;
class PhysicsVehicle;

namespace Formation
{
    // After the cars are made and before the first step. False if this race starts from standing.
    bool begin(GameState& gs, bool rolling, bool yellowFlags);
    void end();
    bool rolling();     // before the start
    bool yellow();      // under a yellow flag
    bool leads();       // either
    bool ready();       // the rolling start is over, and the race may start
    // Once for each step of the physics, before the cars.
    void step(GameState& gs);
    // Instead of the car's own steering, after its step.
    void lead(PhysicsVehicle& vehicle);
    // A car is out of the race for now: a yellow flag comes after a while, if there are any.
    void stopped(const GameState& gs);
    // For the picture and the voice: which flag is out, and for how many steps it has been.
    enum Flag { None, Green, Yellow, White, Checkered };
    Flag flag(int& steps);
}

#endif
