#include "spirv_shader_clock.h"

#include "integrator/cpp/hlsl_math.h"
#include "shared/cost_profile.h"

#include <cstring>

namespace prism::device::gpu {

namespace {

// SPIR-V opcodes and operands used here.
constexpr uint32_t kOpExtension = 10;
constexpr uint32_t kOpCapability = 17;
constexpr uint32_t kOpTypeInt = 21;
constexpr uint32_t kOpTypeVector = 23;
constexpr uint32_t kOpConstant = 43;
constexpr uint32_t kOpFunction = 54;
constexpr uint32_t kOpCompositeExtract = 81;
constexpr uint32_t kOpAtomicIAdd = 234;
constexpr uint32_t kOpReadClockKHR = 5056;
constexpr uint32_t kCapabilityShaderClockKHR = 5055;
// Device scope: one clock for the whole GPU. A subgroup clock is per
// multiprocessor, and shader execution reordering moves threads between them.
constexpr uint32_t kScopeDevice = 1;
constexpr char kExtensionName[] = "SPV_KHR_shader_clock";

uint32_t Word(uint32_t count, uint32_t opcode) { return count << 16 | opcode; }

} // namespace

bool PatchShaderClock(std::vector<char>& spirv, std::string* error)
{
    auto fail = [&](const char* reason) {
        if (error) *error = std::string("shader clock: ") + reason;
        return false;
    };
    if (spirv.size() < 20 || spirv.size() % 4 != 0) return fail("not a SPIR-V module");
    std::vector<uint32_t> words(spirv.size() / 4);
    std::memcpy(words.data(), spirv.data(), spirv.size());
    if (words[0] != 0x07230203u) return fail("not a SPIR-V module");
    // The types, constants and placeholder adds.
    uint32_t uintType = 0, vectorType = 0, tokenId = 0, scopeId = 0;
    bool capability = false, extension = false;
    struct Constant {
        uint32_t type, id, value;
    };
    std::vector<Constant> constants;
    std::vector<std::pair<uint32_t, uint32_t>> vectors; // (component type, id) of two-component vectors
    size_t sites = 0;
    for (size_t i = 5; i < words.size();) {
        const uint32_t count = words[i] >> 16, opcode = words[i] & 0xffffu;
        if (count == 0 || i + count > words.size()) return fail("truncated instruction");
        if (opcode == kOpCapability && count == 2 && words[i + 1] == kCapabilityShaderClockKHR) capability = true;
        if (opcode == kOpExtension && std::strcmp(reinterpret_cast<const char*>(&words[i + 1]), kExtensionName) == 0)
            extension = true;
        if (opcode == kOpTypeInt && count == 4 && words[i + 2] == 32 && words[i + 3] == 0) uintType = words[i + 1];
        if (opcode == kOpTypeVector && count == 4 && words[i + 3] == 2) vectors.push_back({words[i + 2], words[i + 1]});
        if (opcode == kOpConstant && count == 4) constants.push_back({words[i + 1], words[i + 2], words[i + 3]});
        i += count;
    }
    if (!uintType) return true; // no 32-bit integers: no placeholder
    for (auto const& c : constants) {
        if (c.type != uintType) continue;
        if (c.value == PRISM_COST_CLOCK_TOKEN) tokenId = c.id;
        if (c.value == kScopeDevice) scopeId = c.id;
    }
    if (!tokenId) return true; // no placeholder
    for (auto const& [component, id] : vectors)
        if (component == uintType) vectorType = id;
    uint32_t bound = words[3];
    const uint32_t newVector = vectorType ? 0 : bound++;
    const uint32_t newScope = scopeId ? 0 : bound++;
    if (!vectorType) vectorType = newVector;
    if (!scopeId) scopeId = newScope;

    std::vector<uint32_t> out(words.begin(), words.begin() + 5);
    out.reserve(words.size() + 64);
    bool capabilityDone = false, extensionDone = false, globalsDone = false;
    for (size_t i = 5; i < words.size();) {
        const uint32_t count = words[i] >> 16, opcode = words[i] & 0xffffu;
        // The capability after the module's capabilities, the extension
        // after its extensions (the layout SPIR-V prescribes).
        if (!capabilityDone && opcode != kOpCapability) {
            capabilityDone = true;
            if (!capability) out.insert(out.end(), {Word(2, kOpCapability), kCapabilityShaderClockKHR});
        }
        if (!extensionDone && opcode != kOpCapability && opcode != kOpExtension) {
            extensionDone = true;
            if (!extension) {
                uint32_t name[6] = {};
                std::memcpy(name, kExtensionName, sizeof(kExtensionName));
                out.push_back(Word(7, kOpExtension));
                out.insert(out.end(), std::begin(name), std::end(name));
            }
        }
        // Missing type and scope constant, at the end of the global section.
        if (!globalsDone && opcode == kOpFunction) {
            globalsDone = true;
            if (newVector) out.insert(out.end(), {Word(4, kOpTypeVector), newVector, uintType, 2u});
            if (newScope) out.insert(out.end(), {Word(4, kOpConstant), uintType, newScope, kScopeDevice});
        }
        if (opcode == kOpAtomicIAdd && count == 7 && words[i + 6] == tokenId && words[i + 1] == uintType) {
            const uint32_t clock = bound++;
            out.insert(out.end(), {Word(4, kOpReadClockKHR), vectorType, clock, scopeId});
            out.insert(out.end(), {Word(5, kOpCompositeExtract), uintType, words[i + 2], clock, 0u});
            ++sites;
        } else {
            out.insert(out.end(), words.begin() + ptrdiff_t(i), words.begin() + ptrdiff_t(i + count));
        }
        i += count;
    }
    if (!sites) return fail("placeholder constant without placeholder adds");
    out[3] = bound;
    spirv.resize(out.size() * 4);
    std::memcpy(spirv.data(), out.data(), spirv.size());
    return true;
}

} // namespace prism::device::gpu
