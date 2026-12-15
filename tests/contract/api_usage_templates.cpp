// The templates of the C++ API as client code uses them (api_usage.cpp, the
// generated file, covers everything else). Compiled only.
#include <prism/scene.h>
#include <prism/types.h>

#include <concepts>
#include <memory>
#include <type_traits>
#include <vector>

namespace {

template <class Id>
constexpr bool IsHandle = std::is_same_v<decltype(Id::v), uint64_t> && std::is_constructible_v<bool, Id> &&
                          !std::is_convertible_v<Id, bool> && std::totally_ordered<Id> && Id{}.v == 0;
static_assert(IsHandle<prism::MeshId> && IsHandle<prism::SpheresId> && IsHandle<prism::InstanceId> &&
              IsHandle<prism::MaterialId> && IsHandle<prism::LightId> && IsHandle<prism::EnvironmentId> &&
              IsHandle<prism::CameraId>);
static_assert(!std::is_same_v<prism::MeshId, prism::SpheresId>);

[[maybe_unused]] void UseTemplates()
{
    const std::vector<float> values(6);
    prism::BufferView view = prism::BufferView::Of(values, 3, prism::DataType::Float32);
    const auto shared = std::make_shared<const std::vector<float>>(values);
    view = prism::BufferView::Of(shared, 3, prism::DataType::Float32);

    const prism::TimeSample<prism::BufferView> sample{.time = 0.5, .value = view};
    prism::Sampled<prism::BufferView> sampled{sample};
    static_assert(std::is_same_v<prism::Sampled<float>, std::vector<prism::TimeSample<float>>>);
    sampled = prism::Constant(view);
    prism::Sampled<prism::Matrix4d> transform = prism::Constant(prism::Matrix4d(1.0));
    (void)transform;
}

} // namespace
