#include "standard_color_spaces.h"

#include <MaterialXCore/Definition.h>
#include <MaterialXCore/Node.h>

#include <string>

namespace prism::materialx {
namespace {

using M3 = std::array<double, 9>;
using V3 = std::array<double, 3>;

struct Primaries {
    double rx, ry, gx, gy, bx, by, wx, wy;
};

// Chromaticities from ITU-R BT.709, ITU-R BT.2020 and SMPTE ST 2065-1 (AP0).
constexpr Primaries kRec709{0.64, 0.33, 0.30, 0.60, 0.15, 0.06, 0.3127, 0.3290};
constexpr Primaries kRec2020{0.708, 0.292, 0.170, 0.797, 0.131, 0.046, 0.3127, 0.3290};
constexpr Primaries kAp0{0.7347, 0.2653, 0.0, 1.0, 0.0001, -0.0770, 0.32168, 0.33767};

M3 Mul(M3 const& a, M3 const& b) {
    M3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j];
    return r;
}

M3 Inv(M3 const& m) {
    const double c00 = m[4] * m[8] - m[5] * m[7], c01 = m[5] * m[6] - m[3] * m[8], c02 = m[3] * m[7] - m[4] * m[6];
    const double s = 1.0 / (m[0] * c00 + m[1] * c01 + m[2] * c02);
    return {c00 * s, (m[2] * m[7] - m[1] * m[8]) * s, (m[1] * m[5] - m[2] * m[4]) * s,
            c01 * s, (m[0] * m[8] - m[2] * m[6]) * s, (m[2] * m[3] - m[0] * m[5]) * s,
            c02 * s, (m[1] * m[6] - m[0] * m[7]) * s, (m[0] * m[4] - m[1] * m[3]) * s};
}

V3 Mul(M3 const& m, V3 const& v) {
    return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2],
            m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
}

V3 Xyz(double x, double y) { return {x / y, 1.0, (1.0 - x - y) / y}; }

M3 RgbToXyz(Primaries const& p) {
    const V3 r = Xyz(p.rx, p.ry), g = Xyz(p.gx, p.gy), b = Xyz(p.bx, p.by);
    const M3 columns{r[0], g[0], b[0], r[1], g[1], b[1], r[2], g[2], b[2]};
    const V3 s = Mul(Inv(columns), Xyz(p.wx, p.wy));
    return {r[0] * s[0], g[0] * s[1], b[0] * s[2], r[1] * s[0], g[1] * s[1], b[1] * s[2],
            r[2] * s[0], g[2] * s[1], b[2] * s[2]};
}

M3 Bradford(V3 const& from, V3 const& to) {
    const M3 cone{0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296};
    const V3 a = Mul(cone, from), b = Mul(cone, to);
    const M3 scale{b[0] / a[0], 0, 0, 0, b[1] / a[1], 0, 0, 0, b[2] / a[2]};
    return Mul(Inv(cone), Mul(scale, cone));
}

M3 ToRec709(Primaries const& p) {
    const M3 adapt = Bradford(Xyz(p.wx, p.wy), Xyz(kRec709.wx, kRec709.wy));
    return Mul(Inv(RgbToXyz(kRec709)), Mul(adapt, RgbToXyz(p)));
}

void AddGraph(MaterialX::DocumentPtr const& library, std::string const& source, M3 const& m) {
    const std::string node = source + "_to_lin_rec709";
    for (const std::string type : {"color3", "color4"}) {
        const std::string defName = "ND_" + node + "_" + type;
        if (library->getNodeDef(defName)) continue;
        auto def = library->addNodeDef(defName, type, node);
        def->setNodeGroup("colortransform");
        def->addInput("in", type)->setValueString(type == "color3" ? "0, 0, 0" : "0, 0, 0, 1");
        auto graph = library->addNodeGraph("NG_" + node + "_" + type);
        graph->setNodeDefString(defName);
        if (type == "color3") {
            // transformmatrix multiplies a row vector: the stored matrix is the
            // transpose of the column-vector one (as in cmlib).
            auto constant = graph->addNode("constant", "mat", "matrix33");
            constant->setInputValue("value", MaterialX::Matrix33(float(m[0]), float(m[3]), float(m[6]), float(m[1]),
                                                                 float(m[4]), float(m[7]), float(m[2]), float(m[5]),
                                                                 float(m[8])));
            auto vector = graph->addNode("convert", "asVec", "vector3");
            vector->addInput("in", "color3")->setInterfaceName("in");
            auto transform = graph->addNode("transformmatrix", "transform", "vector3");
            transform->addInput("in", "vector3")->setConnectedNode(vector);
            transform->addInput("mat", "matrix33")->setConnectedNode(constant);
            auto color = graph->addNode("convert", "asColor", "color3");
            color->addInput("in", "vector3")->setConnectedNode(transform);
            graph->addOutput("out", "color3")->setConnectedNode(color);
        } else {
            auto rgb = graph->addNode("convert", "asColor3", "color3");
            rgb->addInput("in", "color4")->setInterfaceName("in");
            auto transform = graph->addNode(node, "transform", "color3");
            transform->addInput("in", "color3")->setConnectedNode(rgb);
            auto alpha = graph->addNode("extract", "alpha", "float");
            alpha->addInput("in", "color4")->setInterfaceName("in");
            alpha->setInputValue("index", 3);
            auto rgba = graph->addNode("combine2", "asColor4", "color4");
            rgba->addInput("in1", "color3")->setConnectedNode(transform);
            rgba->addInput("in2", "float")->setConnectedNode(alpha);
            graph->addOutput("out", "color4")->setConnectedNode(rgba);
        }
    }
}

} // namespace

bool StandardColorSpaceToRec709(std::string const& space, std::array<double, 9>& matrix) {
    if (space == "lin_rec2020") matrix = ToRec709(kRec2020);
    else if (space == "lin_ap0") matrix = ToRec709(kAp0);
    else return false;
    return true;
}

void AddStandardColorSpaces(MaterialX::DocumentPtr const& library) {
    for (const char* space : {"lin_rec2020", "lin_ap0"}) {
        M3 m{};
        if (StandardColorSpaceToRec709(space, m)) AddGraph(library, space, m);
    }
}

} // namespace prism::materialx
