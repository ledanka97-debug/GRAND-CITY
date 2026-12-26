#pragma once
#include "game/Components.h"
#include <algorithm>

namespace grand::physics {
class CollisionWorld {
public:
    static bool CircleIntersectsBox(float x,float z,float radius,const Box& box) noexcept {
        const float closestX=std::clamp(x,box.minX,box.maxX);
        const float closestZ=std::clamp(z,box.minZ,box.maxZ);
        const float dx=x-closestX,dz=z-closestZ;
        return dx*dx+dz*dz<=radius*radius;
    }
};
} // namespace grand::physics
