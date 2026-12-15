#pragma once

// STD Lib deps
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include "renderer/logger.h"
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>

// External Deps
#include <tiny_gltf.h>
#include <MaterialXFormat/XmlIo.h>

#include <prism/material.h>

// internal deps
#include "scene/geometry.h"
#include "core/math_types.h"
#include "core/transforms.h"
#include "material/builtin_materials.h"
#include "material/mdl/mdl_material.h"
#include "core/resource_limits.h"
#include "color/color_management.h"
#include "gltf/gltf_material.h"
#include "material/materialx/cached_document.h"
#include "material/materialx/material_resource.h"

// glTF 2.0 scenes (.gltf, .glb), read for prism::gltf::Load
// (src/gltf/gltf_loader.cpp): the merged world-space triangles and their
// materials as MaterialX gltf_pbr documents in the material cache
// (docs/gltf.md), which the scene compiles through MDL at commit. A material
// whose conversion fails renders with the magenta error material, after a
// one-line warning.
class glTFMesh : public Mesh {
    public:
        // The document of a glTF material (-1: the default material), or why it
        // has none.
        struct MaterialSource {
            std::optional<prism::MaterialDesc> desc;
            std::string failure;
        };

        // materialSettings: the renderer's colour management (vertex colours and
        // material colours convert into its working space) and cache directory.
        // Without MaterialX libraries every material is the error material.
        // variant: the KHR_materials_variants variant whose materials the primitives use (empty: each
        // primitive's default material); throws when the file has no variant of that name.
        glTFMesh(const std::filesystem::path &file_path, bool materialx,
                 prism::MaterialSettings materialSettings, const std::string &variant = {});

        // The geometry of the nodes of the default scene: the meshes used once (or mirrored) are
        // merged into this object's own arrays, in world space; a mesh used by two or more
        // non-mirrored nodes is a prototype in its own space with one placement per node.
        struct Placement {
            size_t prototype;
            TransformMatrix world;  // column-vector convention, as the node transforms
        };
        std::vector<std::shared_ptr<Mesh>> const& prototypes() const { return m_prototypes; }
        std::vector<Placement> const& placements() const { return m_placements; }

        // KHR_lights_punctual lights and cameras of the nodes of the default scene, with the node's
        // world transform (they look down -Z).
        struct LightNode {
            std::string name, type;  // "directional", "point" or "spot"
            std::array<float, 3> color{1.0f, 1.0f, 1.0f};
            float intensity = 1.0f;  // lux (directional) or candela
            float range = 0.0f;      // 0: infinite
            float innerConeAngle = 0.0f, outerConeAngle = 0.7853981634f;
            TransformMatrix world;
        };
        struct CameraNode {
            std::string name;
            int index = 0;  // in the file's cameras
            bool perspective = true;
            float yfov = 0.0f, aspectRatio = 0.0f;  // radians; aspectRatio 0: none
            float xmag = 0.0f, ymag = 0.0f;
            float znear = 0.0f, zfar = 0.0f;        // zfar 0: infinite
            TransformMatrix world;
        };
        std::vector<LightNode> const& lights() const { return m_lights; }
        std::vector<CameraNode> const& cameraNodes() const { return m_cameraNodes; }

        // Materials converted to MaterialX, and those rendered with the error
        // material.
        size_t materialxMaterialCount() const { return m_materialxCount; }
        size_t errorMaterialCount() const { return m_errorCount; }
        // By glTF material (-1: the default), the materials primitives use.
        std::map<int, MaterialSource> const& materialSources() const { return m_sources; }

    private:
        std::filesystem::path m_path;
        prism::MaterialSettings m_materials;
        tinygltf::Model m_model;
        std::vector<TransformMatrix> nodeTransforms;
        // Nodes reachable from the default scene (the only ones drawn).
        std::vector<char> m_reachable;
        std::vector<std::shared_ptr<Mesh>> m_prototypes;
        std::vector<Placement> m_placements;
        std::vector<LightNode> m_lights;
        std::vector<CameraNode> m_cameraNodes;
        // Primitive modes that are skipped, with the number of primitives.
        std::map<int, size_t> m_skippedModes;
        std::map<int, MaterialSource> m_sources;
        int m_variant = -1;
        std::map<int, std::string> m_imageFiles;
        size_t m_materialxCount = 0, m_errorCount = 0;
        // Primvar layout (Mesh::primvars), -1: absent.
        // m_texcoordOffsets[k]: TEXCOORD_k (k >= 1).
        std::array<int, prism::gltf::kMaxTexcoordSets> m_texcoordOffsets = [] {
            std::array<int, prism::gltf::kMaxTexcoordSets> offsets;
            offsets.fill(-1);
            return offsets;
        }();
        int m_color0Offset = -1;

        // ---------------------------------------------------------------
        // Materials
        // ---------------------------------------------------------------

        void buildMaterials(bool materialx);

        // The index in the file's variants of the named one (-1: none selected); throws, listing the
        // file's variants, when there is no such variant.
        int findVariant(const std::string& name) const;

        // The glTF material a primitive draws with (-1: the default material): its mapping for the
        // selected variant, else its own material.
        int primitiveMaterial(const tinygltf::Model& model, const tinygltf::Primitive& primitive) const;

        // A material that cannot load renders magenta (as a failed USD
        // material does), with a one-line warning naming it and the reason.
        void useErrorMaterial(int m, const std::string& reason);

        void addPrimvar(const char* name, int components, int* offset);

        std::string materialLabel(int m) const;

        // The cached copy of an image's encoded bytes (file name beside the
        // cached documents), empty when it has none.
        std::string imageFile(int index, const std::filesystem::path& cache);

        // ---------------------------------------------------------------
        // Geometry
        // ---------------------------------------------------------------

        // The per-triangle single-sided flags as the mesh wants them (all or none collapse), and
        // its tangents.
        static void finishMesh(Mesh& g);

        // Prototypes for the meshes two or more nodes place without mirroring (a mirroring node
        // reverses winding and normals, which the merged world-space mesh handles per vertex);
        // everything else is merged in world space.
        void buildGeometry();

        void collectLightsAndCameras();

        static bool isTriangleMode(int mode);

        static const char* modeName(int mode);

        void processSceneNodes(const tinygltf::Model& model);

        void processNode(const tinygltf::Model& model, int nodeIndex, const TransformMatrix& parentTransform);

        void getNodeTransform(const tinygltf::Node& node, TransformMatrix& transform);

        void applyQuaternionRotation(TransformMatrix& transform, float x, float y, float z, float w);

        static bool isIndexComponentType(int type);

        static bool isAttributeComponentType(int type);

        // A buffer view whose buffer exists, or null.
        static const tinygltf::BufferView* bufferView(const tinygltf::Model& model, int index);

        // The first of `elements` elements of `elementSize` bytes, `stride` apart, from `byteOffset` in a
        // buffer view, or false when the view is missing or they do not all lie inside its buffer. The
        // offsets and counts come from the file, so the sums are checked without overflowing.
        static bool viewData(const tinygltf::Model& model, int view, size_t byteOffset, size_t stride,
                             size_t elements, size_t elementSize, const unsigned char** data);

        // An accessor as `components` floats per element: any component
        // type (normalized integers mapped as the spec says), byteStride and
        // sparse substitution honoured. Missing components are zero. False
        // (with a warning) when the accessor is unusable.
        static bool readAccessor(const tinygltf::Model& model, int index, int components, std::vector<float>* out);

        // One primitive's vertices (in the node's local space) and triangles.
        struct PrimitiveData {
            std::vector<Float3> positions, normals;
            std::vector<Float2> uvs;
            // [k], k >= 1: 2 per vertex (TEXCOORD_k, V flipped), when the model uses it
            std::array<std::vector<float>, prism::gltf::kMaxTexcoordSets> uvSets;
            std::vector<float> colors;  // 4 per vertex (COLOR_0 in the working space), when the model uses it
            std::vector<float> tangents;  // 4 per vertex (TANGENT: xyz, handedness w), when authored
            std::vector<uint32_t> triangles;  // 3 vertex indices per triangle
        };

        // Without NORMAL the spec asks for flat shading: every triangle gets its own vertices and
        // its face normal.
        static void makeFlat(PrimitiveData& primitive);

        // A primitive's vertices, attributes and triangles, or false when it has none.
        bool readPrimitive(const tinygltf::Model& model, const tinygltf::Primitive& primitive, int mode,
                           PrimitiveData* out);

        // With authored tangents on some vertices, the others (primitives without TANGENT, zero
        // tangents) get the tangents derived from the UVs, so every vertex has one; with none the
        // renderer derives them all.
        static void finishTangents(Mesh& g);

        // How a node's matrix carries directions: its linear part M. Normals take the inverse
        // transpose (the cofactor matrix over the determinant, which is M itself up to a scale for
        // a rotation with uniform scale), and the winding of a mirroring node (negative
        // determinant) reverses, as the glTF specification says, so the normal's side stays the
        // front.
        struct NodeFrame {
            float m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};      // row-major M
            float cofactor[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            bool conformal = true;  // rotation, uniform scale and mirroring: M n has the normal's direction
            bool mirrored = false;
            float sign = 1.0f;

            explicit NodeFrame(const TransformMatrix& transform)
            {
                const float* t = transform.getMatrix();
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 3; ++c) m[r * 3 + c] = t[r * 4 + c];
                auto at = [&](int r, int c) { return double(m[r * 3 + c]); };
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 3; ++c) {
                        const int r1 = (r + 1) % 3, r2 = (r + 2) % 3, c1 = (c + 1) % 3, c2 = (c + 2) % 3;
                        cofactor[r * 3 + c] = float(at(r1, c1) * at(r2, c2) - at(r1, c2) * at(r2, c1));
                    }
                const double det = at(0, 0) * cofactor[0] + at(0, 1) * cofactor[1] + at(0, 2) * cofactor[2];
                mirrored = det < 0.0;
                sign = mirrored ? -1.0f : 1.0f;
                double length[3];
                for (int c = 0; c < 3; ++c)
                    length[c] = std::sqrt(at(0, c) * at(0, c) + at(1, c) * at(1, c) + at(2, c) * at(2, c));
                const double scale = std::max({length[0], length[1], length[2]});
                for (int a = 0; a < 3; ++a) {
                    if (std::abs(length[a] - scale) > 1e-4 * scale) conformal = false;
                    const int b = (a + 1) % 3;
                    const double dot = at(0, a) * at(0, b) + at(1, a) * at(1, b) + at(2, a) * at(2, b);
                    if (std::abs(dot) > 1e-4 * scale * scale) conformal = false;
                }
            }

            // M v.
            Float3 direction(const Float3& v) const
            {
                return Float3(m[0] * v.x() + m[1] * v.y() + m[2] * v.z(), m[3] * v.x() + m[4] * v.y() + m[5] * v.z(),
                              m[6] * v.x() + m[7] * v.y() + m[8] * v.z());
            }

            // The unit normal of n (the inverse transpose, facing as the transformed n does).
            Float3 normal(const Float3& n) const
            {
                if (conformal) return direction(n).normalize();
                const Float3 c(cofactor[0] * n.x() + cofactor[1] * n.y() + cofactor[2] * n.z(),
                               cofactor[3] * n.x() + cofactor[4] * n.y() + cofactor[5] * n.z(),
                               cofactor[6] * n.x() + cofactor[7] * n.y() + cofactor[8] * n.z());
                return (sign * c).normalize();
            }
        };

        void processMeshPrimitives(const tinygltf::Model& model, const tinygltf::Mesh& mesh,
                                   TransformMatrix& nodeTransform, Mesh& g);
};
