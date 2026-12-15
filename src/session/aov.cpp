// The public AOVs and images: names, the internal AOV kinds they map to,
// and the Image and RenderResult accessors.

#include "session_impl.h"

namespace prism {
namespace {

struct AovEntry {
    Aov aov;
    output::AovKind kind;
};
constexpr std::array<AovEntry, 16> kAovs{{
    {Aov::Color, output::AovKind::Color},
    {Aov::Depth, output::AovKind::Depth},
    {Aov::CameraDepth, output::AovKind::CameraDepth},
    {Aov::Normal, output::AovKind::Normal},
    {Aov::Neye, output::AovKind::Neye},
    {Aov::Peye, output::AovKind::Peye},
    {Aov::Pworld, output::AovKind::Pworld},
    {Aov::St, output::AovKind::St},
    {Aov::PrimId, output::AovKind::PrimId},
    {Aov::ElementId, output::AovKind::ElementId},
    {Aov::InstanceId, output::AovKind::InstanceId},
    {Aov::Albedo, output::AovKind::Albedo},
    {Aov::Diffuse, output::AovKind::Diffuse},
    {Aov::Specular, output::AovKind::Specular},
    {Aov::Emission, output::AovKind::Emission},
    {Aov::Denoised, output::AovKind::Denoised},
}};

} // namespace

namespace session_detail {

output::AovKind KindOf(Aov aov)
{
    for (auto const& entry : kAovs)
        if (entry.aov == aov) return entry.kind;
    Throw(ErrorCode::InvalidArgument, "unknown AOV");
}

bool LightAov(Aov aov) { return aov == Aov::Albedo || aov == Aov::Diffuse || aov == Aov::Specular || aov == Aov::Emission; }

void WarnMaterialAovFailures(RendererContext& context, size_t failures)
{
    if (failures)
        context.logger().warning("material", std::to_string(failures) +
                                                 " material AOV values failed to evaluate; they are NaN");
}

} // namespace session_detail

using namespace session_detail;

std::string_view AovName(Aov aov) { return output::FindAov(KindOf(aov))->name; }

std::optional<Aov> AovFromName(std::string_view name)
{
    const output::AovKind kind = output::AovKindFromName(name);
    for (auto const& entry : kAovs)
        if (entry.kind == kind) return entry.aov;
    return std::nullopt;
}

// ── Image

Image::Image(unsigned width, unsigned height, unsigned channels, DataType type)
    : m_width(width), m_height(height), m_channels(channels), m_type(type)
{
    Check(type == DataType::Float32 || type == DataType::Int32, "an image holds Float32 or Int32 values");
    const size_t count = size_t(width) * height * channels;
    if (type == DataType::Float32) {
        auto values = std::make_shared<std::vector<float>>(count, 0.0f);
        m_data = std::shared_ptr<void>(values, values->data());
    } else {
        auto values = std::make_shared<std::vector<int32_t>>(count, 0);
        m_data = std::shared_ptr<void>(values, values->data());
    }
}

float const* Image::floats() const
{
    Check(m_type == DataType::Float32, "the image does not hold floats");
    return static_cast<float const*>(m_data.get());
}
float* Image::floats()
{
    Check(m_type == DataType::Float32, "the image does not hold floats");
    return static_cast<float*>(m_data.get());
}
int32_t const* Image::ints() const
{
    Check(m_type == DataType::Int32, "the image does not hold integers");
    return static_cast<int32_t const*>(m_data.get());
}

Image const& RenderResult::aov(Aov aov) const
{
    auto found = aovs.find(aov);
    if (found == aovs.end()) Throw(ErrorCode::NotFound, "the " + std::string(AovName(aov)) + " AOV was not rendered");
    return found->second;
}

Image const& RenderResult::materialAov(std::string const& name) const
{
    auto found = materialAovs.find(name);
    if (found == materialAovs.end()) Throw(ErrorCode::NotFound, "the material AOV '" + name + "' was not rendered");
    return found->second;
}

} // namespace prism
