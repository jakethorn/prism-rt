#pragma once

// A reference image rendered by a separate process: the edited stage is
// exported to a file and the test's own executable renders it again with
// `--reference`, with caches of its own (PRISM_CACHE_DIR). Its materials are
// compiled anew, as a fresh session's, rather than found in the compiled
// materials the edited session left in this process: a comparison with it
// can fail. The reference processes share their cache directory, so only the
// first compiles everything.

#include <pxr/usd/usd/stage.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace prism_test {

// How two images differ: values not bit-equal, the largest absolute
// difference and the root mean square of the differences relative to that of
// the reference.
struct ImageDifference {
    size_t differing = 0;
    double maxAbs = 0;
    double relativeRms = 0;
};

inline ImageDifference Difference(std::vector<float> const& image, std::vector<float> const& reference)
{
    ImageDifference d;
    if (image.size() != reference.size()) {
        d.differing = std::max(image.size(), reference.size());
        d.maxAbs = d.relativeRms = 1e9;
        return d;
    }
    double squared = 0, referenceSquared = 0;
    for (size_t i = 0; i < image.size(); ++i) {
        const double e = double(image[i]) - double(reference[i]);
        d.differing += image[i] != reference[i];
        d.maxAbs = std::max(d.maxAbs, e < 0 ? -e : e);
        squared += e * e;
        referenceSquared += double(reference[i]) * double(reference[i]);
    }
    d.relativeRms = std::sqrt(squared / std::max(referenceSquared, 1e-30));
    return d;
}

inline std::string Quoted(std::string const& text) { return "\"" + text + "\""; }

// Runs `<executable> <arguments...> <image file>` with PRISM_CACHE_DIR=
// `cacheDirectory` and returns the RGBA floats the child wrote to the image file.
inline std::vector<float> RunChild(std::string const& executable, std::vector<std::string> const& arguments,
                                   std::filesystem::path const& imageFile,
                                   std::filesystem::path const& cacheDirectory)
{
    std::filesystem::remove(imageFile);
    std::string command = Quoted(executable);
    for (auto const& argument : arguments) command += " " + Quoted(argument);
    command += " " + Quoted(imageFile.string());
    const char* previous = std::getenv("PRISM_CACHE_DIR");
    const std::string kept = previous ? previous : "";
#ifdef _WIN32
    _putenv_s("PRISM_CACHE_DIR", cacheDirectory.string().c_str());
    // cmd /c takes the whole command line in one more pair of quotes.
    const int result = std::system(("\"" + command + "\"").c_str());
    _putenv_s("PRISM_CACHE_DIR", kept.c_str());
#else
    setenv("PRISM_CACHE_DIR", cacheDirectory.string().c_str(), 1);
    const int result = std::system(command.c_str());
    if (previous) setenv("PRISM_CACHE_DIR", kept.c_str(), 1);
    else unsetenv("PRISM_CACHE_DIR");
#endif
    if (result != 0) throw std::runtime_error("the reference process failed (" + std::to_string(result) + "): " + command);
    std::ifstream in(imageFile, std::ios::binary);
    std::vector<float> rgba;
    float value;
    while (in.read(reinterpret_cast<char*>(&value), sizeof(value))) rgba.push_back(value);
    if (rgba.empty()) throw std::runtime_error("the reference process wrote no image: " + imageFile.string());
    return rgba;
}

// Renders `stage` in a child process: `<executable> --reference <arguments...>
// <stage file> <image file>`, with PRISM_CACHE_DIR=`cacheDirectory`.
inline std::vector<float> RenderInChild(std::string const& executable, std::vector<std::string> const& arguments,
                                        pxr::UsdStageRefPtr const& stage, std::filesystem::path const& directory,
                                        std::filesystem::path const& cacheDirectory)
{
    std::filesystem::create_directories(directory);
    const auto stageFile = directory / "reference.usda";
    if (!stage->Export(stageFile.string())) throw std::runtime_error("cannot export the stage to " + stageFile.string());
    std::vector<std::string> command{"--reference"};
    command.insert(command.end(), arguments.begin(), arguments.end());
    command.push_back(stageFile.string());
    return RunChild(executable, command, directory / "reference.rgba", cacheDirectory);
}

inline void WriteImage(std::filesystem::path const& file, std::vector<float> const& rgba)
{
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(rgba.data()), std::streamsize(rgba.size() * sizeof(float)));
}

} // namespace prism_test
