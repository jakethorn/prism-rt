#pragma once

// A renderer's announcements of the GPU programs its materials will use, for
// its devices' early decisions (callable speculation, raygen prediction):
// ready: a program exists (an MDL class translated early).
// Each renderer context owns one; producers announce on the one in the
// MaterialSettings they compile with. Listeners run on the announcing thread.

#include "core/internal_export.h"
#include "material/program/gpu_program_code.h"
#include "material/program/material_program.h"

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace prism::material {

class PRISM_INTERNAL_API ProgramEvents {
public:
    ProgramEvents() = default;
    ~ProgramEvents();
    ProgramEvents(ProgramEvents const&) = delete;
    ProgramEvents& operator=(ProgramEvents const&) = delete;

    struct Listener {
        std::function<void(std::shared_ptr<const MdlProgramCode> const&)> ready;
    };

    // A new listener first hears the programs kept by a hold (Hold), on the
    // subscribing thread; then those announced after it subscribed.
    int subscribe(Listener listener);
    void unsubscribe(int token);
    bool listening() const;

    // Programs are buffered only while a hold exists (Hold).
    void ready(std::shared_ptr<const MdlProgramCode> const& program);

    // A listener on its way: a GPU device that is still being created
    // subscribes only at the end of its creation, which takes seconds, while
    // the scene's materials compile meanwhile. Without a listener the MDL
    // producer translates no class early, and a class compiled before the
    // subscription is never announced to it. A hold, taken by the front end
    // before it starts the device's creation, counts as a listener (early
    // translation starts at once) and keeps the programs announced while it
    // lasts for the next subscriber. The device subscribes before the hold
    // goes; the kept programs are dropped with the last hold.
    static std::shared_ptr<void> Hold(std::shared_ptr<ProgramEvents> const& events);

    // Whether some renderer's events have a listener: producers do early work
    // (MDL translation) only then.
    static bool AnyListening();
    // Called with true when the first listener of the process subscribes and
    // with false when the last one leaves, under the process's listener lock
    // (the MDL producer turns its class observer on and off).
    static void SetActivityHook(std::function<void(bool)> hook);

private:
    mutable std::mutex m_mutex;
    std::map<int, std::shared_ptr<const Listener>> m_listeners;
    int m_nextToken = 1;
    size_t m_holds = 0;
    std::vector<std::shared_ptr<const MdlProgramCode>> m_kept; // announced while held
};

} // namespace prism::material
