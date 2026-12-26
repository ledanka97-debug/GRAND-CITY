#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace grand::world {

enum class RegionKind : std::uint8_t {
    Metropolitan,
    CoastalTown,
    Industrial,
    Wetlands,
    IslandChain,
    Mountain,
    RuralCoast
};

struct RegionDefinition {
    std::string_view id;
    std::string_view displayName;
    RegionKind kind;
    float centerX;
    float centerZ;
    float halfExtentX;
    float halfExtentZ;
    float streamRadius;
    std::uint32_t seed;
    float roadDensity;
    float urbanDensity;
    float vegetationDensity;
    std::array<std::uint8_t, 4> neighbours;
    std::uint8_t neighbourCount;
};

// These are original design-space coordinates for Grand City, not claimed
// Rockstar map coordinates. Region names are based on publicly named GTA VI
// locations; exact geography and scale remain subject to our own world design.
inline constexpr std::array<RegionDefinition, 7> LeonidaRegions{{
    {"vice-city", "Vice City", RegionKind::Metropolitan,
     0.0f, 0.0f, 900.0f, 760.0f, 520.0f, 0x51A7u,
     0.95f, 1.00f, 0.10f, {1, 3, 4}, 3},

    {"port-gellhorn", "Port Gellhorn", RegionKind::CoastalTown,
     -1420.0f, 220.0f, 520.0f, 440.0f, 340.0f, 0xA119u,
     0.68f, 0.54f, 0.28f, {0, 2, 6}, 3},

    {"ambrosia", "Ambrosia", RegionKind::Industrial,
     -1980.0f, 1120.0f, 460.0f, 390.0f, 320.0f, 0xB205u,
     0.62f, 0.50f, 0.24f, {1, 3, 6}, 3},

    {"grassrivers", "Grassrivers", RegionKind::Wetlands,
     -720.0f, 1680.0f, 760.0f, 620.0f, 420.0f, 0xC311u,
     0.24f, 0.08f, 0.96f, {0, 2, 5}, 3},

    {"leonida-keys", "Leonida Keys", RegionKind::IslandChain,
     1180.0f, -1240.0f, 1120.0f, 260.0f, 460.0f, 0xD407u,
     0.46f, 0.30f, 0.42f, {0, 5, 6}, 3},

    {"mount-kalaga", "Mount Kalaga National Park", RegionKind::Mountain,
     -1160.0f, 2820.0f, 920.0f, 780.0f, 480.0f, 0xE51Bu,
     0.18f, 0.04f, 0.88f, {3, 4, 6}, 3},

    {"suncoast", "Suncoast", RegionKind::RuralCoast,
     1180.0f, 1260.0f, 680.0f, 560.0f, 380.0f, 0xF623u,
     0.42f, 0.22f, 0.58f, {1, 2, 4, 5}, 4}
}};

inline constexpr std::size_t RegionCount = LeonidaRegions.size();

inline float DistanceSquared(float ax, float az, float bx, float bz) noexcept {
    const float dx = ax - bx;
    const float dz = az - bz;
    return dx * dx + dz * dz;
}

inline const RegionDefinition* FindRegion(std::string_view id) noexcept {
    for (const auto& region : LeonidaRegions) {
        if (region.id == id) return &region;
    }
    return nullptr;
}

inline const RegionDefinition* FindRegionAt(float x, float z) noexcept {
    for (const auto& region : LeonidaRegions) {
        if (std::abs(x - region.centerX) <= region.halfExtentX &&
            std::abs(z - region.centerZ) <= region.halfExtentZ) {
            return &region;
        }
    }
    return nullptr;
}

inline const RegionDefinition* FindNearestRegion(float x, float z) noexcept {
    const RegionDefinition* nearest = nullptr;
    float bestDistance = INFINITY;

    for (const auto& region : LeonidaRegions) {
        const float distance = DistanceSquared(
            x, z, region.centerX, region.centerZ);
        if (distance < bestDistance) {
            bestDistance = distance;
            nearest = &region;
        }
    }
    return nearest;
}

inline bool IsInsideRegion(const RegionDefinition& region,
                           float x, float z) noexcept {
    return std::abs(x - region.centerX) <= region.halfExtentX &&
           std::abs(z - region.centerZ) <= region.halfExtentZ;
}

inline bool ShouldStreamRegion(const RegionDefinition& region,
                               float cameraX, float cameraZ) noexcept {
    const float radiusSquared = region.streamRadius * region.streamRadius;
    return DistanceSquared(cameraX, cameraZ,
                           region.centerX, region.centerZ) <= radiusSquared;
}

} // namespace grand::world
