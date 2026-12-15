#include "native_tasks.h"
#include "native_tasks_impl.h"
#include "scene_bridge.h"
#include "render_buffer.h"
#include "selection_settings.h"
#include <pxr/imaging/hd/camera.h>
#include <pxr/imaging/hd/renderIndex.h>
#include <pxr/imaging/hd/selection.h>
#include <pxr/imaging/hd/selectionsSchema.h>
#include <pxr/imaging/hd/selectionSchema.h>
#include <pxr/imaging/hd/instanceIndicesSchema.h>
#include <pxr/imaging/hd/instancedBySchema.h>
#include <pxr/imaging/hd/instancerTopologySchema.h>
#include <pxr/imaging/hd/tokens.h>
#include <pxr/imaging/hdx/colorizeSelectionTask.h>
#include <pxr/imaging/hdx/aovInputTask.h>
#include <pxr/imaging/hdx/pickFromRenderBufferTask.h>
#include <pxr/imaging/hdx/selectionTracker.h>
#include <pxr/imaging/hdx/tokens.h>
#include <pxr/imaging/hdx/effectsShader.h>
#include <pxr/imaging/hdx/hgiConversions.h>
#include <pxr/imaging/cameraUtil/conformWindow.h>
#include <pxr/imaging/hgi/hgi.h>
#include <pxr/imaging/hgi/blitCmds.h>
#include <pxr/imaging/hgi/blitCmdsOps.h>
#include <pxr/imaging/hgi/shaderFunction.h>
#include <pxr/imaging/hgi/shaderProgram.h>
#include <pxr/imaging/hgi/sampler.h>
#include <cstring>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <set>
#include <tuple>
#include <map>
#include <mutex>

PXR_NAMESPACE_OPEN_SCOPE
namespace {

class Factory final : public HdLegacyTaskFactory {
public:
    Factory(HdLegacyTaskFactorySharedPtr original,HdSceneIndexBaseRefPtr scene,
            std::shared_ptr<prism::hydra::TaskContext> context)
        : original(std::move(original)),scene(std::move(scene)),context(std::move(context)) {}
    HdTaskSharedPtr Create(HdSceneDelegate* delegate,SdfPath const& id) override {
        auto task=original->Create(delegate,id);
        if(dynamic_cast<HdxAovInputTask*>(task.get())) return MakePresentationInputTask(delegate,id,context);
        if(dynamic_cast<HdxPickFromRenderBufferTask*>(task.get())) return MakeNativePickTask(delegate,id,context);
        if(dynamic_cast<HdxColorizeSelectionTask*>(task.get())) return MakeNativeSelectionTask(delegate,id,scene,context);
        return task;
    }
private:
    HdLegacyTaskFactorySharedPtr original;
    HdSceneIndexBaseRefPtr scene;
    std::shared_ptr<prism::hydra::TaskContext> context;
};
}
HdLegacyTaskFactorySharedPtr PrismWrapTaskFactory(HdLegacyTaskFactorySharedPtr const& original,
    HdSceneIndexBaseRefPtr const& scene,
    std::shared_ptr<prism::hydra::TaskContext> const& context) {
    return std::make_shared<Factory>(original,scene,context);
}
PXR_NAMESPACE_CLOSE_SCOPE
