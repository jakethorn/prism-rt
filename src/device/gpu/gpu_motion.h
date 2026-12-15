#pragma once

// A blurring render on a GPU device (docs/motion_blur.md). The device traces each pass at one time; before it the
// host places the scene there: the instances' transforms and normal and
// tangent matrices, deformed prototypes' vertices (interpolated between the
// motion layer's steps), and the light records of moving lights, with the
// emitter densities their hits read. API-neutral: the device writes the
// entries and refits its acceleration structures (Vulkan and Metal).
//
// The overlay's light data comes from the blurring render's light table
// (moving lights kept, selected by their power over the shutter), so a
// blurring render binds it in place of the static scene's (lights, alias
// table, materials, instances, primitive material tables), and the static
// scene's again when motion blur is off.

#include "gpu_scene.h"

#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace prism::motion {
struct Layer;
}

namespace prism::device::gpu {

// The entries one instant changes.
struct GpuInstant {
    struct Instance {
        uint32_t index = 0;
        GpuInstance record;
        std::array<float, 12> transform{};  // row-major 3x4 object to world
    };
    std::vector<Instance> instances;
    std::vector<std::pair<uint32_t, LightRecord>> lights;
    std::vector<std::pair<uint32_t, float4>> lightAlias;
    // A run of primitive material table entries from `first`.
    struct Run {
        uint32_t first = 0;
        std::vector<uint32_t> values;
    };
    std::vector<Run> densities;
    // A deformed prototype's vertices from its first (normals and tangents
    // empty: they do not move).
    struct Vertices {
        uint32_t prototype = 0, first = 0;
        std::vector<float> positions, normals, tangents;
    };
    std::vector<Vertices> vertices;
    struct Spheres {
        uint32_t prototype = 0, first = 0;
        std::vector<float4> spheres;
    };
    std::vector<Spheres> spheres;
};

class GpuMotion {
public:
    GpuMotion(SceneManager& scene, GpuSceneData const& data, std::shared_ptr<const prism::motion::Layer> layer);
    ~GpuMotion();
    GpuMotion(GpuMotion const&) = delete;
    GpuMotion& operator=(GpuMotion const&) = delete;

    std::shared_ptr<const prism::motion::Layer> const& layer() const { return m_layer; }
    // What a blurring render binds in place of the static scene's.
    std::vector<LightRecord> lights;
    std::vector<float4> lightAlias;
    std::vector<GpuMaterial> materials;
    std::vector<GpuInstance> instances;
    std::vector<uint32_t> primitiveMaterials;
    // Prototypes whose geometry changes (their structures refit per pass).
    std::vector<uint32_t> deformingPrototypes;
    // Whether instance transforms change (the top level refits per pass).
    bool movingInstances() const { return !m_instances.empty(); }
    // The entries at `time` (time codes from the frame time).
    void at(double time, GpuInstant& out) const;

private:
    SceneManager* m_scene = nullptr;
    std::shared_ptr<const prism::motion::Layer> m_layer;
    std::shared_ptr<const LightTable> m_table;
    struct MovingInstance {
        uint32_t index = 0;
        int placement = 0;
        bool triangles = true;
    };
    std::vector<MovingInstance> m_instances;
    struct DeformingPrototype {
        uint32_t prototype = 0;
        int placement = 0;
        uint32_t first = 0;
        bool spheres = false;
    };
    std::vector<DeformingPrototype> m_deforming;
    struct EmitterTable {
        uint32_t first = 0;
        int placement = 0;
    };
    std::vector<EmitterTable> m_emitters;
    uint32_t m_shapingBase = 0;
};

} // namespace prism::device::gpu
