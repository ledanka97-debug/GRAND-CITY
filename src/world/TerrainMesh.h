#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace grand::world {

struct TerrainVertex {
    float px, py, pz;
    float nx, ny, nz;
};

struct TerrainMeshData {
    std::vector<TerrainVertex> vertices;
    std::vector<std::uint32_t> indices;
};

// A real indexed height-field mesh. The urban starter district stays almost
// level so existing character collision remains consistent while the renderer
// moves away from a single ground cube. Larger regional height profiles will
// be selected by the world streamer in the next world-system stage.
inline TerrainMeshData BuildUrbanTerrain(float halfExtent = 110.0f,
                                         std::uint32_t cells = 96) {
    TerrainMeshData mesh;
    cells = std::max<std::uint32_t>(cells, 2);
    const std::uint32_t side = cells + 1;
    mesh.vertices.reserve(std::size_t(side) * side);
    mesh.indices.reserve(std::size_t(cells) * cells * 6);

    auto height = [](float x, float z) {
        // Very subtle ground variation: visually breaks the endless flat slab
        // without introducing a mismatch with the current ground-plane physics.
        return 0.025f * std::sin(x * 0.075f) * std::cos(z * 0.061f)
             + 0.012f * std::sin((x + z) * 0.13f);
    };

    const float step = (halfExtent * 2.0f) / float(cells);
    for (std::uint32_t z = 0; z <= cells; ++z) {
        for (std::uint32_t x = 0; x <= cells; ++x) {
            const float px = -halfExtent + float(x) * step;
            const float pz = -halfExtent + float(z) * step;
            const float h = height(px, pz);
            const float hx = (height(px + 0.1f, pz) - height(px - 0.1f, pz)) / 0.2f;
            const float hz = (height(px, pz + 0.1f) - height(px, pz - 0.1f)) / 0.2f;
            const float invLength = 1.0f / std::sqrt(hx * hx + 1.0f + hz * hz);
            mesh.vertices.push_back({px, h, pz, -hx * invLength,
                                     invLength, -hz * invLength});
        }
    }

    for (std::uint32_t z = 0; z < cells; ++z) {
        for (std::uint32_t x = 0; x < cells; ++x) {
            const std::uint32_t a = z * side + x;
            const std::uint32_t b = a + 1;
            const std::uint32_t c = a + side;
            const std::uint32_t d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
    return mesh;
}

} // namespace grand::world
