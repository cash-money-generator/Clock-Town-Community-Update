#include "vehicle_look.h"

// The same speeds and upper limit as the normal right stick camera
#define YAW_SPEED 1500.0f
#define PITCH_SPEED 500.0f
#define PITCH_MAX 14000.0f
#define PITCH_MIN -3000.0f
#define DEAD_ZONE 0.1f
#define RETURN_DELAY 40 // Two seconds

void VehicleLook_Reset(VehicleLook* look) {
    look->yaw = 0.0f;
    look->pitch = 0.0f;
    look->idle = RETURN_DELAY;
}

void VehicleLook_Update(VehicleLook* look, float x, float y, float basePitch, float speed) {
    if ((x >= DEAD_ZONE) || (x <= -DEAD_ZONE) || (y >= DEAD_ZONE) || (y <= -DEAD_ZONE)) {
        look->idle = 0;
        look->yaw -= x * YAW_SPEED;
        look->pitch += y * PITCH_SPEED;
        if (look->yaw > 32768.0f) {
            look->yaw -= 65536.0f;
        } else if (look->yaw < -32768.0f) {
            look->yaw += 65536.0f;
        }
    } else if (look->idle < RETURN_DELAY) {
        look->idle++;
    } else if (speed > 3.0f) {
        // Turn back behind the vehicle, but only while driving
        look->yaw *= 0.88f;
        look->pitch *= 0.88f;
    }

    if ((basePitch + look->pitch) > PITCH_MAX) {
        look->pitch = PITCH_MAX - basePitch;
    } else if ((basePitch + look->pitch) < PITCH_MIN) {
        look->pitch = PITCH_MIN - basePitch;
    }
}
