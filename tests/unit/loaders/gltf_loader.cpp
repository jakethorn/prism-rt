// The glTF loader's geometry and node handling (src/gltf/gltf_scene.h, src/gltf/gltf_loader.cpp,
// docs/gltf.md), checked on the hand-written fixtures of tests/gltf (written by
// tests/gltf/make_loader_fixtures.py) by casting rays at the committed scene:
//   prism_gltf_loader_test <tests/gltf directory> [section...]
// Sections: strips, scenes, flat_normals, node_transforms, tangents, instancing, malformed (default: all).
#include <prism/gltf.h>
#include <prism/renderer.h>
#include <prism/scene.h>

#include "renderer/renderer_context.h"
#include "scene/scene_manager.h"
#include "scene/scene_internal.h"
#include "../scoped_cache_dir.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

bool near(Float3 a, Float3 b, float tolerance = 1e-4f)
{
    return (a - b).length() <= tolerance;
}

std::string text(Float3 v)
{
    return "(" + std::to_string(v.x()) + ", " + std::to_string(v.y()) + ", " + std::to_string(v.z()) + ")";
}

// A glTF file loaded and committed into its own scene.
struct Loaded {
    prism::Scene scene;
    prism::gltf::LoadResult result;
    prism::CommitResult commit;

    Loaded(prism::Renderer const& renderer, std::string const& path) : scene(renderer.createScene())
    {
        result = prism::gltf::Load(scene, path);
        commit = scene.commit();
    }

    SceneManager& manager() { return prism::detail::SceneAccess::committed(scene); }

    // A ray from `origin` along `direction`.
    RayHit cast(Float3 origin, Float3 direction)
    {
        return manager().cast_ray(initialize_ray(origin, direction.normalize()));
    }

    // A ray down -Z at (x, y).
    RayHit down(float x, float y) { return cast(Float3(x, y, 5.0f), Float3(0.0f, 0.0f, -1.0f)); }
};

bool hits(RayHit const& hit)
{
    return hit.geomid != int(RTC_INVALID_GEOMETRY_ID);
}

prism::RendererOptions rendererOptions()
{
    prism::RendererOptions result = prism::RendererOptions::FromEnvironment();
    result.color = {};
    result.color.workingSpace = "lin_rec709";
    result.materials.materialxMdlPath = result.materials.materialxLibraries + "/mdl";
    return result;
}

// Strips and fans are triangle lists: a quad of four vertices is two triangles, with the
// strip's odd triangle flipped back to face the normal side.
void strips(prism::Renderer const& renderer, std::string const& directory)
{
    Loaded loaded(renderer, directory + "/loader_strips.gltf");
    check(loaded.result.triangles == 6, "a strip, a fan and an indexed strip of four vertices make 6 triangles, got " +
                                            std::to_string(loaded.result.triangles));
    const float points[][2] = {{1 / 3.0f, 1 / 3.0f}, {2 / 3.0f, 2 / 3.0f}, {3 + 2 / 3.0f, 1 / 3.0f},
                               {3 + 1 / 3.0f, 2 / 3.0f}, {6 + 1 / 3.0f, 1 / 3.0f}, {6 + 2 / 3.0f, 2 / 3.0f}};
    const char* names[] = {"strip 0", "strip 1", "fan 0", "fan 1", "indexed strip 0", "indexed strip 1"};
    for (int i = 0; i < 6; ++i) {
        const RayHit hit = loaded.down(points[i][0], points[i][1]);
        check(hits(hit), std::string(names[i]) + " triangle is hit");
        if (hits(hit)) check(hit.front_face && near(hit.n, Float3(0, 0, 1)), std::string(names[i]) + " faces +Z");
    }
}

// Only the nodes of the default scene are drawn (here scene 1; scene 0 and a node in no scene are not).
void scenes(prism::Renderer const& renderer, std::string const& directory)
{
    Loaded loaded(renderer, directory + "/loader_scenes.gltf");
    check(loaded.result.triangles == 2, "one quad of the default scene is loaded, got " +
                                            std::to_string(loaded.result.triangles) + " triangles");
    check(hits(loaded.down(5.5f, 0.5f)), "the node of the default scene is drawn");
    check(!hits(loaded.down(0.5f, 0.5f)), "a node in no scene is not drawn at the origin");
    check(!hits(loaded.down(10.5f, 0.5f)), "a node of another scene is not drawn");
}

// A primitive without NORMAL is flat shaded: the two folded triangles keep their face normals.
void flatNormals(prism::Renderer const& renderer, std::string const& directory)
{
    Loaded loaded(renderer, directory + "/loader_flat_normals.gltf");
    const RayHit top = loaded.down(1 / 3.0f, 1 / 3.0f);
    check(hits(top) && near(top.n, Float3(0, 0, 1)), "the +Z triangle has its face normal, got " + text(top.n));
    const RayHit side = loaded.cast(Float3(-5, 1 / 3.0f, -1 / 3.0f), Float3(1, 0, 0));
    check(hits(side) && near(side.n, Float3(-1, 0, 0)), "the -X triangle has its face normal, got " + text(side.n));
}

// Normals take the inverse transpose of the node's matrix; a mirroring node keeps the normal side in front.
void nodeTransforms(prism::Renderer const& renderer, std::string const& directory)
{
    Loaded loaded(renderer, directory + "/loader_node_transforms.gltf");
    const Float3 normal = Float3(1, 2, 0).normalize();
    const Float3 centre(2 / 3.0f, -1 / 3.0f, 1 / 3.0f);
    const RayHit scaled = loaded.cast(centre + 3.0f * normal, -normal);
    check(hits(scaled) && near(scaled.n, normal), "a non-uniformly scaled normal is (1, 2, 0)/sqrt 5, got " +
                                                      text(scaled.n));
    const RayHit mirrored = loaded.down(4.5f, 3.5f);
    check(hits(mirrored) && mirrored.front_face && near(mirrored.n, Float3(0, 0, 1)),
          "a mirrored quad keeps its +Z side in front, got " + text(mirrored.n) +
              (mirrored.front_face ? "" : " (back face)"));
}

// TANGENT (xyz, handedness w) is used as authored, through node transforms; without it the tangents
// come from the UVs.
void tangents(prism::Renderer const& renderer, std::string const& directory)
{
    Loaded loaded(renderer, directory + "/loader_tangents.gltf");
    struct Case {
        const char* name;
        float x, y;
        Float3 tangent;
        float sign;
    };
    const Case cases[] = {
        {"A authored", 0.5f, 0.5f, Float3(0, 1, 0), 1},
        {"B authored, w -1", 3.5f, 0.5f, Float3(0, 1, 0), -1},
        {"C authored, shared mesh, rotated", -0.5f, 3.5f, Float3(-1, 0, 0), 1},
        {"D authored, rotated", 3.5f, 3.5f, Float3(-1, 0, 0), 1},
        {"E derived", 6.5f, 0.5f, Float3(1, 0, 0), 1},
        {"F authored, mirrored", 6.5f, 3.5f, Float3(-1, 0, 0), -1},
    };
    for (Case const& c : cases) {
        const RayHit hit = loaded.down(c.x, c.y);
        check(hits(hit), std::string(c.name) + ": hit");
        if (!hits(hit)) continue;
        check(near(hit.tangent, c.tangent, 1e-3f), std::string(c.name) + ": tangent " + text(c.tangent) + ", got " +
                                                       text(hit.tangent));
        check(hit.bitangent_sign == c.sign, std::string(c.name) + ": handedness " + std::to_string(c.sign) + ", got " +
                                                std::to_string(hit.bitangent_sign));
    }
}

// A mesh used by several nodes is one prototype with an instance per node; the same geometry as copies
// is merged. Both are hit where the nodes put them.
void instancing(prism::Renderer const& renderer, std::string const& directory)
{
    for (const char* file : {"loader_instanced.gltf", "loader_duplicated.gltf"}) {
        const bool shared = std::string(file) == "loader_instanced.gltf";
        Loaded loaded(renderer, directory + "/" + file);
        check(loaded.commit.meshes == 1, std::string(file) + ": one mesh, got " + std::to_string(loaded.commit.meshes));
        check(loaded.commit.instances == (shared ? 3u : 1u),
              std::string(file) + ": " + (shared ? "three placements of the shared mesh" : "one merged placement") +
                  ", got " + std::to_string(loaded.commit.instances));
        for (float x : {0.0f, 3.0f, 6.0f}) {
            // The quad's centre (0.5, 0.5) scaled (1, 1.5, 1), rotated 0.2 x about Z, moved to (x, x / 4).
            const float angle = 0.2f * x, c = std::cos(angle), s = std::sin(angle);
            const float px = 0.5f, py = 0.75f;
            const RayHit hit = loaded.down(x + c * px - s * py, 0.25f * x + s * px + c * py);
            check(hits(hit) && std::abs(hit.p.z()) < 1e-4f, std::string(file) + ": the quad at x = " + std::to_string(x) +
                                                              " is hit");
        }
    }
}

// Accessors, buffer views and indices pointing outside the file's data, and accessor counts no data
// backs, are skipped, and deep hierarchies load (never read or written out of bounds); the valid quad at the origin of each fixture still loads, and a file with nothing valid fails.
void malformed(prism::Renderer const& renderer, std::string const& directory)
{
    const std::pair<const char*, size_t> files[] = {{"loader_malformed_index_range.gltf", 3},
                                                    {"loader_malformed_truncated.gltf", 2},
                                                    {"loader_malformed_accessor.gltf", 2},
                                                    {"loader_malformed_count.gltf", 2}};
    for (auto const& [file, triangles] : files) {
        Loaded loaded(renderer, directory + "/" + file);
        check(loaded.result.triangles == triangles, std::string(file) + ": " + std::to_string(triangles) +
                                                        " triangles, got " + std::to_string(loaded.result.triangles));
        check(hits(loaded.down(0.5f, 0.5f)), std::string(file) + ": the valid quad is hit");
    }
    Loaded range(renderer, directory + "/loader_malformed_index_range.gltf");
    check(hits(range.down(3 + 2 / 3.0f, 1 / 3.0f)), "the triangle with valid indices is hit");
    check(!hits(range.down(3 + 1 / 3.0f, 2 / 3.0f)), "the triangle indexing a missing vertex is skipped");

    // A hierarchy as deep as it has nodes (a chain of 200000, written here: the file is
    // megabytes) loads without exhausting the stack; the triangle at the end of the chain is
    // moved by every node's translation.
    {
        const ScopedCacheDir scratch("gltf-deep", /*setEnvironment*/ false);
        const std::filesystem::path& folder = scratch.path();
        const float positions[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        std::ofstream(folder / "deep.bin", std::ios::binary)
            .write(reinterpret_cast<const char*>(positions), sizeof(positions));
        const int depth = 200000;
        std::ofstream file(folder / "deep.gltf", std::ios::binary);
        file << R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"buffers":[{"uri":"deep.bin","byteLength":36}],)"
             << R"("bufferViews":[{"buffer":0,"byteLength":36}],)"
             << R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],)"
             << R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],"nodes":[)";
        for (int i = 0; i < depth; ++i)
            file << (i ? "," : "") << "{\"translation\":[0.00001,0,0],"
                 << (i + 1 < depth ? "\"children\":[" + std::to_string(i + 1) + "]}" : std::string("\"mesh\":0}"));
        file << "]}";
        file.close();
        Loaded deep(renderer, (folder / "deep.gltf").string());
        check(deep.result.triangles == 1, "the chain's triangle loads, got " + std::to_string(deep.result.triangles));
        check(hits(deep.down(2.2f, 0.1f)) && !hits(deep.down(0.1f, 0.1f)),
              "the chain's triangle is moved by every node (by 2 along x)");
    }

    bool failed = false;
    try {
        prism::Scene scene = renderer.createScene();
        prism::gltf::Load(scene, directory + "/loader_malformed_all.gltf");
    } catch (prism::Error const& error) {
        failed = std::string(error.what()).find("no renderable geometry") != std::string::npos;
        if (!failed) std::cerr << "unexpected error: " << error.what() << '\n';
    }
    check(failed, "a file of only invalid primitives fails to load with no renderable geometry");
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: prism_gltf_loader_test <tests/gltf directory> [section...]\n";
        return 2;
    }
    const std::string directory = argv[1];
    std::set<std::string> sections(argv + 2, argv + argc);
    try {
        const prism::Renderer renderer(rendererOptions());
        auto run = [&](const char* name, auto&& section) {
            if (!sections.empty() && !sections.count(name)) return;
            const int before = failures;
            try {
                section(renderer, directory);
            } catch (std::exception const& error) {
                check(false, std::string(name) + " threw: " + error.what());
            }
            std::cout << name << ": " << (failures == before ? "ok" : "FAILED") << std::endl;
        };
        run("strips", strips);
        run("scenes", scenes);
        run("flat_normals", flatNormals);
        run("node_transforms", nodeTransforms);
        run("tangents", tangents);
        run("instancing", instancing);
        run("malformed", malformed);
    } catch (std::exception const& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return failures ? 1 : 0;
}
