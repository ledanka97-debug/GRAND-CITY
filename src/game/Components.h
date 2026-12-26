#pragma once
#include "core/Math.h"

namespace grand {
struct Color{float r,g,b;};
struct Object{Mat4 transform;Color color;};
struct Box{float minX,maxX,minZ,maxZ;};
struct Player{Vec3 position{0,0,8};float yaw=PI;float verticalVelocity=0;float walkTime=0;bool grounded=true;};
struct Car{Vec3 position;float yaw=0;float speed=0;Color color;bool occupied=false;bool traffic=false;};
} // namespace grand
