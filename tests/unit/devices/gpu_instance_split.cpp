// The top-level entries of GPU instances split by opacity and by back-face
// culling (src/device/gpu/instance_split.h). No GPU needed.

#include "device/gpu/instance_split.h"

#include <iostream>
#include <string>

using namespace prism::device::gpu;
using Culling = InstanceSplit::Culling;

namespace {

int failures = 0;

void check(bool condition, std::string const& what)
{
    if (condition) return;
    std::cerr << "FAILED: " << what << '\n';
    ++failures;
}

GpuMaterial Mdl(bool constantCutout, float opacity)
{
    GpuMaterial m{};
    m.info.x = kMaterialMdl;
    if (constantCutout) m.info.w |= kMaterialConstantCutout;
    m.params.w = opacity;
    return m;
}

GpuMaterial Fallback(float opacity, bool primvarOpacity)
{
    GpuMaterial m{};
    m.info.x = kMaterialFallback;
    m.params.x = opacity;
    if (primvarOpacity) m.info.w |= kMaterialPrimvarOpacity;
    return m;
}

const std::array<float, 12> kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

// An instance with a diagonal placement: transform diag(x, y, z), normal matrix its inverse transpose.
void Add(GpuSceneData& d, uint32_t prototype, uint32_t table, uint32_t flags = 0u,
         std::array<float, 3> const* scale = nullptr, bool flip = false, bool placementOnly = false)
{
    GpuInstance instance{};
    instance.info.x = prototype;
    instance.info.y = flags;
    instance.info.z = table;
    instance.links.x = ~0u;
    instance.links.y = ~0u;
    instance.emitters.x = kInstanceNoEmitters;
    std::array<float, 12> transform = kIdentity;
    if (scale) {
        auto const& s = *scale;
        if (!placementOnly) transform = {s[0], 0, 0, 0, 0, s[1], 0, 0, 0, 0, s[2], 0};
        instance.info.y |= kInstancePlacement | (flip ? kInstanceFlip : 0u);
        instance.normalColumns[0] = {1.0f / s[0], 0, 0, 0};
        instance.normalColumns[1] = {0, 1.0f / s[1], 0, 0};
        instance.normalColumns[2] = {0, 0, 1.0f / s[2], 0};
    }
    d.instances.push_back(instance);
    d.instanceTransforms.push_back(transform);
}

// Materials: 0 opaque (constant cutout 1), 1 cutout (texture), 2 opaque
// fallback, 3 fallback with displayOpacity, 4 diffuse, 5 constant cutout 0.5.
GpuSceneData Scene()
{
    GpuSceneData d;
    d.materials = {Mdl(true, 1.0f), Mdl(false, 1.0f), Fallback(1.0f, false), Fallback(1.0f, true), GpuMaterial{},
                   Mdl(true, 0.5f)};
    d.materials[4].info.x = kMaterialDiffuse;
    // Prototype 0: four triangles; prototype 1: spheres; prototype 2: two triangles.
    GpuPrototype mesh{};
    mesh.info = {kProtoTriangles, 0u, 0u, 4u};
    GpuPrototype spheres{};
    spheres.info = {kProtoSpheres, 0u, 0u, 2u};
    GpuPrototype small{};
    small.info = {kProtoTriangles, 6u, 4u, 2u};
    d.prototypes = {mesh, spheres, small};
    d.indices = {0, 1, 2, 2, 1, 3, 3, 4, 5, 5, 4, 0, // prototype 0
                 0, 1, 2, 2, 1, 3};               // prototype 2
    d.positions.assign(3 * 10, 0.0f);
    return d;
}

constexpr uint32_t kCull = kPrimitiveCullBackFace;

} // namespace

int main()
{
    // Blocking predicate (the one that marks whole instances kInstanceOpaque).
    check(AlwaysBlocksShadows(Mdl(true, 1.0f)), "constant cutout 1 blocks");
    check(!AlwaysBlocksShadows(Mdl(true, 0.5f)), "constant cutout 0.5 does not block");
    check(!AlwaysBlocksShadows(Mdl(false, 1.0f)), "varying cutout does not block");
    check(AlwaysBlocksShadows(Fallback(1.0f, false)), "opaque fallback blocks");
    check(!AlwaysBlocksShadows(Fallback(1.0f, true)), "displayOpacity fallback does not block");
    check(!AlwaysBlocksShadows(Fallback(0.5f, false)), "translucent fallback does not block");

    SplitOptions opacity;
    opacity.opacity = true;
    {
        // Opacity only. Material tables: 0..3 mixed (opaque, cutout, diffuse,
        // cutout); 4..7 all cutouts; 8..9 the spheres; 10..11 mixed for prototype 2.
        GpuSceneData d = Scene();
        d.primitiveMaterials = {0u | kCull, 1u, 4u, 3u, 1u, 1u, 5u, 3u, 1u, 1u, 2u, 5u};
        Add(d, 0, 0, kInstanceCullBackFaces); // 0: mixed: split (the shader culls both parts)
        Add(d, 0, 4);                         // 1: all cutouts: whole
        Add(d, 0, 0, kInstanceOpaque);        // 2: opaque: whole (the flag decides)
        Add(d, 1, 8);                         // 3: spheres: whole
        Add(d, 0, 0, kInstanceCullBackFaces); // 4: as 0: shares its parts
        Add(d, 2, 10);                        // 5: mixed, other prototype
        const InstanceSplit split = PlanInstanceSplit(d, opacity);
        check(split.entries.size() == 9 && split.splitRecords() == 3, "three records split in two");
        check(split.parts.size() == 4, "two parts per distinct prototype and table (got " +
                                           std::to_string(split.parts.size()) + ")");
        auto const& e = split.entries;
        check(e[0].part != InstanceSplit::kNone && e[0].opaque && e[0].culling == Culling::Shader,
              "a split record's own entry is its blocking part, culled in the shader");
        check(split.extraFirst[0] == 6 && split.extraCount[0] == 1 && split.extraFirst[4] == 7 &&
                  split.extraFirst[5] == 8 && split.extraCount[1] == 0,
              "extra entries follow the records");
        check(e[6].record == 0 && !e[6].opaque && e[6].culling == Culling::Shader, "the cutout part");
        check(e[0].part == e[4].part && e[6].part == e[7].part, "equal instances share their parts");
        check(e[1].part == InstanceSplit::kNone && !e[1].opaque && e[2].opaque && e[3].part == InstanceSplit::kNone,
              "whole instances");
        check(split.parts[e[0].part].active == std::vector<uint8_t>({1, 0, 1, 0}), "blocking part: triangles 0, 2");
        check(split.parts[e[6].part].active == std::vector<uint8_t>({0, 1, 0, 1}), "cutout part: triangles 1, 3");
        check(split.parts[e[5].part].prototype == 2 &&
                  split.parts[e[5].part].active == std::vector<uint8_t>({1, 0}),
              "prototype 2 blocking part");

        std::vector<uint32_t> indices;
        AppendPartIndices(d, split.parts[e[0].part], 99u, indices);
        check(indices == std::vector<uint32_t>({0, 1, 2, 99, 99, 99, 3, 4, 5, 99, 99, 99}), "blocking part indices");
        indices.clear();
        AppendPartIndices(d, split.parts[e[8].part], 7u, indices);
        check(indices == std::vector<uint32_t>({7, 7, 7, 2, 1, 3}), "prototype 2 cutout part indices");

        d.instances[5].info.w = 42u;
        const std::vector<GpuInstance> traced = TracedInstances(d.instances, split);
        check(traced.size() == 9 && traced[8].info.w == 42u && traced[8].info.z == 10u,
              "every entry traces a copy of its record");
        check((traced[6].info.y & kInstanceCullBackFaces) != 0u, "entries culled in the shader keep the flag");

        SplitOptions refitted = opacity;
        refitted.wholePrototypes = {0u};
        check(PlanInstanceSplit(d, refitted).splitRecords() == 1, "a refitted prototype stays whole");
        check(PlanInstanceSplit(d, SplitOptions{}).entries.size() == 6, "no options: one entry per record");
    }
    {
        // Shadow links keep an instance out of the opaque query: not split by opacity.
        GpuSceneData d = Scene();
        d.primitiveMaterials = {0u, 1u, 0u, 1u};
        Add(d, 0, 0);
        Add(d, 0, 0);
        d.shadowLinks = true;
        d.instances[1].links.y = 1u;
        const InstanceSplit split = PlanInstanceSplit(d, opacity);
        check(split.splitRecords() == 1 && split.extraCount[0] == 1, "a shadow-linked instance stays whole");
    }

    {
        // Records of one prototype and table classify once per set of tests
        // that split them. Record 0 is opaque (split by culling alone), record
        // 1 is not (split by both), record 2 as record 1; record 3 has another
        // table of the same classes.
        GpuSceneData d = Scene();
        d.primitiveMaterials = {0u | kCull, 1u, 0u | kCull, 1u, 0u | kCull, 1u, 0u | kCull, 1u};
        Add(d, 0, 0, kInstanceOpaque | kInstanceCullBackFaces);
        Add(d, 0, 0, kInstanceCullBackFaces);
        Add(d, 0, 0, kInstanceCullBackFaces);
        Add(d, 0, 4, kInstanceCullBackFaces);
        SplitOptions both;
        both.opacity = both.culling = true;
        const InstanceSplit split = PlanInstanceSplit(d, both);
        auto const& e = split.entries;
        check(split.splitRecords() == 4 && split.parts.size() == 2, "four split records over two parts");
        check(e[0].opaque && e[0].culling == Culling::None && e[4].record == 0 && e[4].opaque &&
                  e[4].culling == Culling::Hardware,
              "the opaque record: both entries opaque, its culled triangles culled in hardware");
        bool same = true;
        for (uint32_t r : {1u, 2u, 3u}) {
            InstanceSplit::Entry const& extra = e[split.extraFirst[r]];
            same = same && !e[r].opaque && e[r].culling == Culling::None && e[r].part == e[0].part &&
                extra.record == r && extra.opaque && extra.culling == Culling::Hardware && extra.part == e[4].part;
        }
        check(same, "records split by opacity too: a cutout part and an opaque culled part, shared");
    }

    SplitOptions culling;
    culling.culling = true;
    {
        // The facing test: the shader's against the hardware's object-space one.
        GpuSceneData d = Scene();
        d.primitiveMaterials = {0u | kCull, 0u | kCull, 0u | kCull, 0u | kCull};
        const std::array<float, 3> mirror{-1, 1, 1}, uniform{2, 2, 2}, stretch{2, 1, 1};
        Add(d, 0, 0, kInstanceCullBackFaces);                         // 0: identity
        Add(d, 0, 0, kInstanceCullBackFaces, &mirror, true);          // 1: mirrored triangles flip: reversed
        Add(d, 0, 0, kInstanceCullBackFaces, &uniform);               // 2: uniform scale
        Add(d, 0, 0, kInstanceCullBackFaces, &stretch);               // 3: non-uniform scale (inverse transpose)
        Add(d, 0, 0, kInstanceCullBackFaces, &mirror, false);         // 4: mirrored, no flip
        Add(d, 0, 0, kInstanceCullBackFaces, &stretch, false, true);  // 5: normal matrix of a baked transform
        check(ShaderFacingReversed(d, 0) == std::optional<bool>(false), "identity: same facing");
        check(ShaderFacingReversed(d, 1) == std::optional<bool>(true),
              "mirrored triangles: the orientation flip reverses the facing");
        check(ShaderFacingReversed(d, 2) == std::optional<bool>(false), "uniform scale: same facing");
        check(ShaderFacingReversed(d, 3) == std::optional<bool>(false), "non-uniform scale: same facing");
        check(ShaderFacingReversed(d, 4) == std::optional<bool>(false),
              "mirror without flip: the inverse transpose keeps the facing");
        check(!ShaderFacingReversed(d, 5).has_value(), "a normal matrix that is not the transform's: no equivalent");
        const InstanceSplit split = PlanInstanceSplit(d, culling);
        check(split.entries.size() == 6 && split.parts.empty(), "uniformly culled instances stay whole");
        check(split.entries[0].culling == Culling::Hardware && !split.entries[0].reversed, "identity: hardware");
        check(split.entries[1].culling == Culling::Hardware && split.entries[1].reversed, "reversed: hardware");
        check(split.entries[5].culling == Culling::Shader, "no equivalent: the shader culls");
        const std::vector<GpuInstance> traced = TracedInstances(d.instances, split);
        check((traced[0].info.y & kInstanceCullBackFaces) == 0u && (traced[5].info.y & kInstanceCullBackFaces) != 0u,
              "the shader's flag only where it culls");
    }
    {
        // Both: four classes in one instance, blocking ones first.
        GpuSceneData d = Scene();
        d.primitiveMaterials = {0u | kCull, 1u, 4u, 1u | kCull, 0u, 0u, 0u, 0u};
        Add(d, 0, 0, kInstanceCullBackFaces); // classes 3, 0, 1, 2
        Add(d, 0, 4);                         // no culled triangle, all blocking: whole, not culled
        d.instances[1].info.y |= kInstanceOpaque;
        SplitOptions both;
        both.opacity = both.culling = true;
        const InstanceSplit split = PlanInstanceSplit(d, both);
        check(split.entries.size() == 5 && split.extraCount[0] == 3, "four parts");
        auto const& e = split.entries;
        auto active = [&](size_t i) { return split.parts[e[i].part].active; };
        check(e[0].opaque && e[0].culling == Culling::None && active(0) == std::vector<uint8_t>({0, 0, 1, 0}),
              "blocking, not culled");
        check(!e[2].opaque && e[2].culling == Culling::None && active(2) == std::vector<uint8_t>({0, 1, 0, 0}),
              "cutout, not culled");
        check(e[3].opaque && e[3].culling == Culling::Hardware && active(3) == std::vector<uint8_t>({1, 0, 0, 0}),
              "blocking, culled");
        check(!e[4].opaque && e[4].culling == Culling::Hardware && active(4) == std::vector<uint8_t>({0, 0, 0, 1}),
              "cutout, culled");
        check(e[1].part == InstanceSplit::kNone && e[1].opaque && e[1].culling == Culling::None, "whole opaque");
        const std::vector<GpuInstance> traced = TracedInstances(d.instances, split);
        bool cleared = true;
        for (auto const& record : traced) cleared = cleared && (record.info.y & kInstanceCullBackFaces) == 0u;
        check(cleared, "no entry leaves culling to the shader");
    }

    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "instance split: all checks passed\n";
    return 0;
}
