#pragma once

// MTL files and their maps, shared by the OBJ loader (src/obj/obj_scene.h)
// and the material preview (prism::obj::LoadMtlMaterial).

#include "obj/obj_material.h"

#include <prism/material.h>

#include <tiny_obj_loader.h>

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace prism::obj {

// tinyobjloader's file reader for mtllib, which also keeps each MTL file's
// statements (tinyobjloader cannot tell its defaults from authored values)
// and the directory its maps resolve against.
class MaterialFiles : public tinyobj::MaterialReader {
public:
    explicit MaterialFiles(std::filesystem::path base) : m_base(std::move(base)) {}

    bool operator()(const std::string& name, std::vector<tinyobj::material_t>* materials,
                    std::map<std::string, int>* matMap, std::string* warn, std::string* err) override;

    // Of a material; empty when it has none.
    std::set<std::string> const& statementsOf(std::string const& material) const;

    MtlStatements statements;
    // By material index: the directory of its MTL file.
    std::vector<std::filesystem::path> directories;

private:
    std::filesystem::path m_base;
};

// The file an MTL map names (backslashes allowed): absolute, or the first that
// exists in `directories`; empty when there is none.
std::filesystem::path LocateMap(std::string const& map, std::vector<std::filesystem::path> const& directories);

// Converts MTL materials to MaterialX and publishes documents and maps in the
// material cache. A map or header is read once per converter.
class MtlConverter {
public:
    // `cache`: the materials directory of the renderer's cache.
    explicit MtlConverter(std::filesystem::path cache) : m_cache(std::move(cache)) {}

    // The material, its maps published beside the cached documents.
    // `directories`: where its maps are looked for, in this order.
    MaterialConversion convert(tinyobj::material_t const& material, std::set<std::string> const& statements,
                               std::vector<std::filesystem::path> const& directories);
    // The file a converted document's map was published from; empty: unknown.
    std::filesystem::path sourceOf(std::string const& published) const;
    // The published document as a material named after the MTL's.
    MaterialDesc publish(MaterialConversion const& conversion, std::string const& name) const;

private:
    struct ImageHeader {
        bool alpha = false;
        std::array<int, 2> size{0, 0};
    };
    std::string publishMap(std::filesystem::path const& path);
    ImageHeader header(std::filesystem::path const& path);

    std::filesystem::path m_cache;
    std::map<std::string, std::string> m_published;  // map path -> cached file name
    std::map<std::string, std::filesystem::path> m_sources;  // cached file name -> map path
    std::map<std::string, ImageHeader> m_headers;
};

} // namespace prism::obj
