#pragma once

// The scene's registered images (Scene::setImage) as the material compile
// needs them. This is the only place that knows how a pixel array reaches
// MDL: today the pixels are published as an EXR file the compile finds
// through the MDL search paths (image_source.cpp). Callers see names,
// references, and bind(); a different backing (a texture argument built from
// memory) replaces this class without touching them.

#include <prism/material.h>

#include "renderer/material_settings.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace mdl { class Context; }

namespace prism::detail {

class ImageSource {
public:
    // `cacheDirectory`: the renderer's cache root (what the backing may use
    // for its working files; nothing of it outlives the scene).
    explicit ImageSource(std::filesystem::path cacheDirectory);
    ~ImageSource();
    ImageSource(ImageSource const&) = delete;
    ImageSource& operator=(ImageSource const&) = delete;

    // Registers or replaces `name`. Returns whether its content changed
    // (false: the same pixels again, nothing to recompile). Throws
    // Error(InvalidArgument) for an invalid description.
    bool set(std::string const& name, ImageDesc const& image);
    // Unregisters `name`; returns whether it was registered.
    bool release(std::string const& name);
    // Frees what replaced and released images held; called once nothing
    // compiles against them any more (the end of a commit).
    void collect();
    bool empty() const { return m_images.empty(); }

    // Gives a material compile what it needs to resolve the registered
    // images: fills settings.images and prepares the MDL context. Call on the
    // committing thread, before the compile starts.
    void bind(MaterialSettings& settings, mdl::Context& context) const;

private:
    struct Entry {
        std::string content;  // the content key
        std::string colorSpace;
    };
    std::filesystem::path m_cacheDirectory;
    std::map<std::string, Entry> m_images;
    std::vector<std::string> m_retired;  // content keys to give back at collect()
};

} // namespace prism::detail
