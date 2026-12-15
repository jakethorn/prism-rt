// A minimal SdfFileFormat for the extension ".prismtest", used to check that the
// standalone CLI offers scene files with plugin-provided formats to the USD loader.
// The file's contents are ignored: every file reads as the same one-quad stage with a camera.
#include <pxr/pxr.h>
#include <pxr/base/tf/registryManager.h>
#include <pxr/base/tf/type.h>
#include <pxr/usd/sdf/fileFormat.h>
#include <pxr/usd/sdf/layer.h>
#include <string>

PXR_NAMESPACE_OPEN_SCOPE

class PrismTestFileFormat : public SdfFileFormat {
public:
    bool CanRead(const std::string&) const override { return true; }

    bool Read(SdfLayer* layer, const std::string&, bool) const override {
        static const char* kStage = R"(#usda 1.0
(
    upAxis = "Y"
)
def Xform "World"
{
    def Camera "Camera"
    {
        float3 xformOp:translate = (0, 0, 4)
        uniform token[] xformOpOrder = ["xformOp:translate"]
    }
    def Mesh "Quad"
    {
        int[] faceVertexCounts = [4]
        int[] faceVertexIndices = [0, 1, 2, 3]
        point3f[] points = [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)]
        color3f[] primvars:displayColor = [(0.8, 0.3, 0.2)]
    }
}
)";
        SdfLayerRefPtr source = SdfLayer::CreateAnonymous(".usda");
        if (!source->ImportFromString(kStage)) return false;
        layer->TransferContent(source);
        return true;
    }

protected:
    SDF_FILE_FORMAT_FACTORY_ACCESS;
    ~PrismTestFileFormat() override = default;
    PrismTestFileFormat()
        : SdfFileFormat(TfToken("prismtest"), TfToken("1.0"), TfToken("usd"), "prismtest") {}
};

TF_REGISTRY_FUNCTION(TfType) {
    SDF_DEFINE_FILE_FORMAT(PrismTestFileFormat, SdfFileFormat);
}

PXR_NAMESPACE_CLOSE_SCOPE
