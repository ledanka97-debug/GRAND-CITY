#pragma once

#include "LeonidaWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace grand::world {

constexpr float WorldChunkSize = 128.0f;
constexpr int WorldStreamRadiusChunks = 2;

enum class ChunkState : std::uint8_t {
    Requested,
    Generating,
    Ready,
    Unloading
};

struct WorldChunk {
    int x = 0;
    int z = 0;
    std::uint32_t seed = 0;
    std::uint8_t regionIndex = 0;
    float distanceSquared = 0.0f;
    ChunkState state = ChunkState::Requested;
};

class WorldStreamer {
public:
    void Update(float worldX, float worldZ) {
        const int centerX = static_cast<int>(std::floor(worldX / WorldChunkSize));
        const int centerZ = static_cast<int>(std::floor(worldZ / WorldChunkSize));
        if (centerX == centerChunkX_ && centerZ == centerChunkZ_ && initialized_) {
            return;
        }

        centerChunkX_ = centerX;
        centerChunkZ_ = centerZ;
        initialized_ = true;

        std::vector<WorldChunk> next;
        next.reserve((WorldStreamRadiusChunks * 2 + 1) *
                     (WorldStreamRadiusChunks * 2 + 1));

        for (int dz = -WorldStreamRadiusChunks; dz <= WorldStreamRadiusChunks; ++dz) {
            for (int dx = -WorldStreamRadiusChunks; dx <= WorldStreamRadiusChunks; ++dx) {
                const int cx = centerX + dx;
                const int cz = centerZ + dz;
                const float chunkCenterX = (float(cx) + 0.5f) * WorldChunkSize;
                const float chunkCenterZ = (float(cz) + 0.5f) * WorldChunkSize;

                const RegionDefinition* region = FindRegionAt(chunkCenterX, chunkCenterZ);
                if (!region) region = FindNearestRegion(chunkCenterX, chunkCenterZ);
                const auto regionIndex = static_cast<std::uint8_t>(
                    region ? (region - LeonidaRegions.data()) : 0);

                WorldChunk chunk;
                chunk.x = cx;
                chunk.z = cz;
                chunk.regionIndex = regionIndex;
                chunk.seed = HashChunk(cx, cz, region ? region->seed : 0x51A7u);
                chunk.distanceSquared = DistanceSquared(
                    worldX, worldZ, chunkCenterX, chunkCenterZ);
                chunk.state = ChunkState::Requested;
                next.push_back(chunk);
            }
        }

        std::sort(next.begin(), next.end(),
            [](const WorldChunk& a, const WorldChunk& b) {
                return a.distanceSquared < b.distanceSquared;
            });

        // Preserve completed chunk state when a player crosses a chunk border.
        for (auto& candidate : next) {
            for (const auto& previous : active_) {
                if (candidate.x == previous.x && candidate.z == previous.z) {
                    candidate.state = previous.state;
                    break;
                }
            }
        }
        active_.swap(next);
    }

    const std::vector<WorldChunk>& ActiveChunks() const noexcept {
        return active_;
    }

    const RegionDefinition& CurrentRegion(float x, float z) const noexcept {
        const RegionDefinition* region = FindRegionAt(x, z);
        if (!region) region = FindNearestRegion(x, z);
        return *region;
    }

    void MarkChunkReady(int chunkX, int chunkZ) noexcept {
        for (auto& chunk : active_) {
            if (chunk.x == chunkX && chunk.z == chunkZ) {
                chunk.state = ChunkState::Ready;
                return;
            }
        }
    }

private:
    int centerChunkX_ = 0;
    int centerChunkZ_ = 0;
    bool initialized_ = false;
    std::vector<WorldChunk> active_;

    static std::uint32_t HashChunk(int x, int z, std::uint32_t seed) noexcept {
        std::uint32_t h = seed;
        h ^= static_cast<std::uint32_t>(x) * 0x9E3779B9u;
        h = (h ^ (h >> 16)) * 0x85EBCA6Bu;
        h ^= static_cast<std::uint32_t>(z) * 0xC2B2AE35u;
        h = (h ^ (h >> 13)) * 0x27D4EB2Fu;
        return h ^ (h >> 15);
    }
};

} // namespace grand::world
