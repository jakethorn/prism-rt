// The interpretation of untagged colours (src/color/untagged_color.h) and what
// DocumentLoader does with them. The default policy reads untagged MaterialX
// colours and images as linear Rec.709, as MaterialX defines them, so load()
// tags them lin_rec709; the "working" policy reads them as working-space
// values, so load() leaves them untagged, the document as MaterialX's
// generator alone would see it. UsdLux colours and light textures are linear
// Rec.709 under both. TagUntaggedColors, with a space, tags exactly the
// inputs no colour space reaches. Uses MaterialX's own library definitions;
// skipped without them.

#include "color/untagged_color.h"
#include "material/materialx/loader.h"
#include <MaterialXCore/Node.h>
#include <MaterialXFormat/Util.h>
#include <MaterialXFormat/XmlIo.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

MaterialX::DocumentPtr gLibrary;

using prism::color::UntaggedColorInput;
using prism::color::UntaggedColorPolicy;
using prism::color::UntaggedColorSpace;

// The renderer's interpretation, input by input and policy by policy
// (compile-time as well: the table is constexpr).
constexpr auto kRec709 = UntaggedColorPolicy::LinearRec709;
constexpr auto kWorking = UntaggedColorPolicy::MaterialsInWorkingSpace;
static_assert(prism::color::kDefaultUntaggedColorPolicy == kRec709);
static_assert(UntaggedColorSpace(UntaggedColorInput::MaterialColor) == "lin_rec709");
static_assert(UntaggedColorSpace(UntaggedColorInput::MaterialImage, kRec709) == "lin_rec709");
static_assert(UntaggedColorSpace(UntaggedColorInput::DisplayColor, kRec709) == "lin_rec709");
static_assert(UntaggedColorSpace(UntaggedColorInput::PreviewTexture, kRec709) == prism::color::kAutoColorSpace);
static_assert(UntaggedColorSpace(UntaggedColorInput::MaterialColor, kWorking).empty());
static_assert(UntaggedColorSpace(UntaggedColorInput::MaterialImage, kWorking).empty());
static_assert(UntaggedColorSpace(UntaggedColorInput::DisplayColor, kWorking).empty());
static_assert(UntaggedColorSpace(UntaggedColorInput::PreviewTexture, kWorking).empty());
static_assert(UntaggedColorSpace(UntaggedColorInput::LightColor, kRec709) == "lin_rec709");
static_assert(UntaggedColorSpace(UntaggedColorInput::LightTexture, kRec709) == "lin_rec709");
static_assert(UntaggedColorSpace(UntaggedColorInput::LightColor, kWorking) == "lin_rec709");
static_assert(UntaggedColorSpace(UntaggedColorInput::LightTexture, kWorking) == "lin_rec709");
// The working policy keeps the cache keys from before the policy existed.
static_assert(prism::color::UntaggedColorPolicyKey(kWorking).empty());
static_assert(!prism::color::UntaggedColorPolicyKey(kRec709).empty());

void Policy()
{
    for (auto policy : {kRec709, kWorking}) {
        UntaggedColorPolicy parsed = policy == kRec709 ? kWorking : kRec709;
        require(prism::color::ParseUntaggedColorPolicy(prism::color::UntaggedColorPolicyName(policy), &parsed) &&
                    parsed == policy,
                "the policy names parse back");
    }
    UntaggedColorPolicy unchanged = kWorking;
    require(!prism::color::ParseUntaggedColorPolicy("srgb_texture", &unchanged) && unchanged == kWorking,
            "an unknown name does not parse");
    require(DocumentLoader(gLibrary, false, false).untaggedColorPolicy() == kRec709,
            "DocumentLoader reads untagged colours as linear Rec.709 by default");
    std::cout << "PASS: untagged colour policy\n";
}

// A document with every kind of colour input: untagged constants on a
// surface and on a node, an untagged colour image, an untagged data image,
// a tagged constant and image, a graph interface value, a connected input
// and a vector3 value.
const char* kBody =
    "  <nodegraph name=\"NG\">\n"
    "    <input name=\"tint\" type=\"color3\" value=\"0.5, 0.2, 0.1\" />\n"
    "    <image name=\"albedo\" type=\"color3\">\n"
    "      <input name=\"file\" type=\"filename\" value=\"albedo.png\" />\n"
    "    </image>\n"
    "    <image name=\"tagged_image\" type=\"color3\">\n"
    "      <input name=\"file\" type=\"filename\" value=\"tagged.png\" colorspace=\"srgb_texture\" />\n"
    "    </image>\n"
    "    <image name=\"rough\" type=\"float\">\n"
    "      <input name=\"file\" type=\"filename\" value=\"rough.png\" />\n"
    "    </image>\n"
    "    <multiply name=\"tinted\" type=\"color3\">\n"
    "      <input name=\"in1\" type=\"color3\" nodename=\"albedo\" />\n"
    "      <input name=\"in2\" type=\"color3\" interfacename=\"tint\" />\n"
    "    </multiply>\n"
    "    <multiply name=\"scaled\" type=\"color3\">\n"
    "      <input name=\"in1\" type=\"color3\" nodename=\"tagged_image\" />\n"
    "      <input name=\"in2\" type=\"color3\" value=\"0.9, 0.8, 0.7\" />\n"
    "    </multiply>\n"
    "    <output name=\"base\" type=\"color3\" nodename=\"tinted\" />\n"
    "    <output name=\"coat\" type=\"color3\" nodename=\"scaled\" />\n"
    "    <output name=\"roughness\" type=\"float\" nodename=\"rough\" />\n"
    "  </nodegraph>\n"
    "  <open_pbr_surface name=\"S\" type=\"surfaceshader\">\n"
    "    <input name=\"base_color\" type=\"color3\" nodegraph=\"NG\" output=\"base\" />\n"
    "    <input name=\"coat_color\" type=\"color3\" nodegraph=\"NG\" output=\"coat\" />\n"
    "    <input name=\"specular_roughness\" type=\"float\" nodegraph=\"NG\" output=\"roughness\" />\n"
    "    <input name=\"specular_color\" type=\"color3\" value=\"0.9, 0.9, 0.9\" />\n"
    "    <input name=\"emission_color\" type=\"color3\" value=\"0.5, 0.2, 0.1\" colorspace=\"lin_rec709\" />\n"
    "    <input name=\"geometry_coat_normal\" type=\"vector3\" value=\"0, 0, 1\" />\n"
    "  </open_pbr_surface>\n"
    "  <surfacematerial name=\"M\" type=\"material\">\n"
    "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"S\" />\n"
    "  </surfacematerial>\n";

std::string Xml(const std::string& rootAttributes = "")
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\"" + rootAttributes + ">\n" + std::string(kBody) +
           "</materialx>\n";
}

MaterialX::DocumentPtr Load(const std::string& name, const std::string& xml,
                            UntaggedColorPolicy policy = prism::color::kDefaultUntaggedColorPolicy)
{
    const auto path = std::filesystem::current_path() / ("untagged_" + name + ".mtlx");
    { std::ofstream out(path); out << xml; }
    DocumentLoader loader(gLibrary, false, false);
    loader.setUntaggedColorPolicy(policy);
    auto doc = loader.load(path.string());
    std::filesystem::remove(path);
    require(bool(doc), name + ": load failed");
    return doc;
}

MaterialX::DocumentPtr Parse(const std::string& xml)
{
    auto doc = MaterialX::createDocument();
    MaterialX::readFromXmlString(doc, xml);
    return doc;
}

MaterialX::InputPtr Input(const MaterialX::DocumentPtr& doc, const std::string& path)
{
    auto element = doc->getDescendant(path);
    auto input = element ? element->asA<MaterialX::Input>() : nullptr;
    require(bool(input), "no input " + path);
    return input;
}

// The inputs whose interpretation the policy decides.
const char* kUntaggedColors[] = {"NG/tint", "NG/scaled/in2", "S/specular_color"};
const char* kUntaggedColorImages[] = {"NG/albedo/file"};
// Inputs no untagged policy changes: tagged, connected, data or vector.
const char* kOthers[] = {"NG/rough/file", "NG/tinted/in1", "NG/tinted/in2", "S/base_color",
                         "S/geometry_coat_normal"};

// By default load() tags untagged colours and colour images lin_rec709 (the
// generator converts them into the working space) and nothing else.
void LoadTagsUntagged()
{
    auto doc = Load("untagged_load_rec709", Xml());
    for (const char* path : kUntaggedColors)
        require(Input(doc, path)->getColorSpace() == "lin_rec709", std::string(path) + " not tagged lin_rec709");
    for (const char* path : kUntaggedColorImages)
        require(Input(doc, path)->getColorSpace() == "lin_rec709", std::string(path) + " not tagged lin_rec709");
    for (const char* path : kOthers)
        require(!Input(doc, path)->hasColorSpace(), std::string(path) + " was tagged");
    require(Input(doc, "NG/tagged_image/file")->getActiveColorSpace() == "srgb_texture", "tagged image lost its tag");
    require(!doc->hasColorSpace(), "the document got a colour space");
    std::cout << "PASS: load() tags untagged colours lin_rec709\n";
}

// Under the "working" policy load() leaves untagged colours and colour images
// untagged: no transform is generated for them, they are working-space values.
void LoadKeepsUntagged()
{
    auto doc = Load("untagged_load", Xml(), kWorking);
    for (const char* path : kUntaggedColors)
        require(Input(doc, path)->getActiveColorSpace().empty(), std::string(path) + " was tagged");
    for (const char* path : kUntaggedColorImages)
        require(Input(doc, path)->getActiveColorSpace().empty(), std::string(path) + " was tagged");
    require(Input(doc, "NG/tagged_image/file")->getActiveColorSpace() == "srgb_texture", "tagged image lost its tag");
    require(Input(doc, "S/emission_color")->getActiveColorSpace() == "lin_rec709", "tagged constant lost its tag");
    require(!doc->hasColorSpace(), "the document got a colour space");
    std::cout << "PASS: load() keeps untagged colours untagged under the working policy\n";
}

// A document colour space reaches the untagged inputs (MaterialX's
// inheritance), and nothing else tags them: it wins over the policy.
void DocumentDefault()
{
    auto doc = Load("untagged_document", Xml(" colorspace=\"acescg\""));
    for (const char* path : kUntaggedColors)
        require(Input(doc, path)->getActiveColorSpace() == "acescg", std::string(path) + " lost the document space");
    for (const char* path : kUntaggedColors)
        require(!Input(doc, path)->hasColorSpace(), std::string(path) + " got its own colour space");
    std::cout << "PASS: the document colour space applies to untagged inputs\n";
}

// Without a space TagUntaggedColors changes nothing; with spaces it tags the
// untagged colours and colour images only, and the document's own colour
// space keeps the inputs it reaches.
void Tagging()
{
    auto doc = Parse(Xml());
    const std::string before = MaterialX::writeToXmlString(doc);
    require(DocumentLoader::TagUntaggedColors(doc, "", "") == 0, "tagged without a space");
    require(MaterialX::writeToXmlString(doc) == before, "the document changed without a space");

    require(DocumentLoader::TagUntaggedColors(doc, "lin_rec709", "srgb_texture") == 4, "tagged count");
    for (const char* path : kUntaggedColors)
        require(Input(doc, path)->getColorSpace() == "lin_rec709", std::string(path) + " not tagged lin_rec709");
    for (const char* path : kUntaggedColorImages)
        require(Input(doc, path)->getColorSpace() == "srgb_texture", std::string(path) + " not tagged srgb_texture");
    for (const char* path : kOthers)
        require(!Input(doc, path)->hasColorSpace(), std::string(path) + " was tagged");
    require(Input(doc, "NG/tagged_image/file")->getColorSpace() == "srgb_texture", "tagged image retagged");
    require(Input(doc, "S/emission_color")->getColorSpace() == "lin_rec709", "tagged constant retagged");

    auto inherited = Parse(Xml(" colorspace=\"acescg\""));
    require(DocumentLoader::TagUntaggedColors(inherited, "lin_rec709", "srgb_texture") == 0,
            "inputs the document's colour space reaches were tagged");
    std::cout << "PASS: TagUntaggedColors tags exactly the untagged colour inputs\n";
}
} // namespace

int main()
{
#ifndef PRISM_TEST_MATERIALX_ROOT
    std::cout << "no MaterialX libraries\n";
    return 77;
#else
    try {
        const std::filesystem::path root = PRISM_TEST_MATERIALX_ROOT;
        if (!std::filesystem::exists(root / "libraries" / "bxdf" / "open_pbr_surface.mtlx")) {
            std::cout << "no MaterialX libraries at " << root.string() << "\n";
            return 77;
        }
        gLibrary = MaterialX::createDocument();
        MaterialX::loadLibraries({"libraries"}, MaterialX::FileSearchPath(root.string()), gLibrary);
        Policy();
        LoadTagsUntagged();
        LoadKeepsUntagged();
        DocumentDefault();
        Tagging();
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << "\n";
        return 1;
    }
    return 0;
#endif
}
