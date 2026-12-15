// Node names that repeat across the document's node graphs (and its top level).
#include "repairs.h"

#include <set>
#include <string>

namespace materialx_repairs {

// MaterialX's MDL generator keys the nodes it emits by name over the whole
// document, so two graphs that each hold a node of the same name (two "ramp4"
// nodes of a compound definition, say) make it emit one call that refers to
// the other graph's node and crash. Each later duplicate is renamed, with the
// connections inside its graph following; a graph's interface is untouched.
void MakeGraphNodeNamesUnique(const MaterialX::DocumentPtr& doc)
{
    std::set<std::string> used;
    for (auto const& node : doc->getNodes()) used.insert(node->getName());

    for (auto const& graph : doc->getNodeGraphs()) {
        if (!graph->getNodeDefString().empty()) continue;      // a definition's implementation has its own scope
        std::vector<std::pair<std::string, std::string>> renames;
        for (auto const& node : graph->getNodes()) {
            const std::string name = node->getName();
            if (!used.insert(name).second) {
                std::string unique = name + "__" + graph->getName();
                while (!used.insert(unique).second) unique += "_";
                renames.emplace_back(name, unique);
            }
        }
        for (auto const& [from, to] : renames) {
            graph->getNode(from)->setName(to);
            for (auto const& node : graph->getNodes())
                for (auto const& input : node->getInputs())
                    if (input->getNodeName() == from) input->setNodeName(to);
            for (auto const& output : graph->getOutputs())
                if (output->getNodeName() == from) output->setNodeName(to);
        }
    }
}

} // namespace materialx_repairs
