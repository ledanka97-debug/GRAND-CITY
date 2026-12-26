#pragma once
#include "game/Components.h"
#include <algorithm>
#include <cmath>

namespace grand::vehicle {
struct VehicleMotion {
    float nextX=0.0f;
    float nextZ=0.0f;
};

class VehicleSystem {
public:
    static VehicleMotion Step(Car& car,float throttle,float steering,float dt) noexcept {
        car.speed+=throttle*12.0f*dt;
        car.speed*=std::pow(0.985f,dt*60.0f);
        car.speed=std::clamp(car.speed,-8.0f,22.0f);
        car.yaw+=steering*dt*(0.75f+std::abs(car.speed)*0.055f)*
                 (car.speed>=0.0f?1.0f:-1.0f);
        return {
            car.position.x+std::sin(car.yaw)*car.speed*dt,
            car.position.z+std::cos(car.yaw)*car.speed*dt
        };
    }
};
} // namespace grand::vehicle
