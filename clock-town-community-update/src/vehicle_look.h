#ifndef VEHICLE_LOOK_H
#define VEHICLE_LOOK_H

// Looking around with the right stick while driving. Angles are in binary degrees (0x10000 is a full turn).
typedef struct {
    float yaw;   // Away from the normal view behind the vehicle
    float pitch; // Same, upwards
    int idle;    // Updates since the stick was last used
} VehicleLook;

void VehicleLook_Reset(VehicleLook* look);
void VehicleLook_Update(VehicleLook* look, float x, float y, float basePitch, float speed);

#endif
