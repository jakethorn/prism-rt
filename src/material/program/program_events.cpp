#include "material/program/program_events.h"

#include <utility>

namespace prism::material {

namespace {

// Listeners of every renderer's events, and the producer's hook on them.
struct Activity {
    std::mutex mutex;
    size_t listeners = 0;
    std::function<void(bool)> hook;
};
Activity& ProcessActivity()
{
    static auto& activity = *new Activity();
    return activity;
}

void ListenerAdded()
{
    auto& activity = ProcessActivity();
    std::lock_guard lock(activity.mutex);
    if (++activity.listeners == 1 && activity.hook) activity.hook(true);
}

void ListenerRemoved()
{
    auto& activity = ProcessActivity();
    std::lock_guard lock(activity.mutex);
    if (activity.listeners > 0 && --activity.listeners == 0 && activity.hook) activity.hook(false);
}

} // namespace

ProgramEvents::~ProgramEvents()
{
    for (size_t i = 0; i < m_listeners.size(); ++i) ListenerRemoved();
}

int ProgramEvents::subscribe(Listener listener)
{
    auto shared = std::make_shared<const Listener>(std::move(listener));
    int token = 0;
    std::vector<std::shared_ptr<const MdlProgramCode>> kept;
    {
        // A program is either kept before this (replayed below) or announced
        // after it (heard directly): never both, never neither.
        std::lock_guard lock(m_mutex);
        token = m_nextToken++;
        m_listeners.emplace(token, shared);
        kept = m_kept;
    }
    ListenerAdded();
    if (shared->ready)
        for (auto const& program : kept) shared->ready(program);
    return token;
}

std::shared_ptr<void> ProgramEvents::Hold(std::shared_ptr<ProgramEvents> const& events)
{
    if (!events) return nullptr;
    {
        std::lock_guard lock(events->m_mutex);
        ++events->m_holds;
    }
    ListenerAdded();
    struct Held {
        std::shared_ptr<ProgramEvents> events;
        ~Held()
        {
            {
                std::lock_guard lock(events->m_mutex);
                if (--events->m_holds == 0) events->m_kept.clear();
            }
            ListenerRemoved();
        }
    };
    return std::shared_ptr<Held>(new Held{events});
}

void ProgramEvents::unsubscribe(int token)
{
    bool removed = false;
    {
        std::lock_guard lock(m_mutex);
        removed = m_listeners.erase(token) > 0;
    }
    if (removed) ListenerRemoved();
}

bool ProgramEvents::listening() const
{
    std::lock_guard lock(m_mutex);
    return !m_listeners.empty();
}

void ProgramEvents::ready(std::shared_ptr<const MdlProgramCode> const& program)
{
    std::vector<std::shared_ptr<const Listener>> listeners;
    {
        std::lock_guard lock(m_mutex);
        if (m_holds > 0) m_kept.push_back(program);
        for (auto const& [token, listener] : m_listeners) listeners.push_back(listener);
    }
    for (auto const& listener : listeners)
        if (listener->ready) listener->ready(program);
}

bool ProgramEvents::AnyListening()
{
    auto& activity = ProcessActivity();
    std::lock_guard lock(activity.mutex);
    return activity.listeners > 0;
}

void ProgramEvents::SetActivityHook(std::function<void(bool)> hook)
{
    auto& activity = ProcessActivity();
    std::lock_guard lock(activity.mutex);
    activity.hook = std::move(hook);
    if (activity.hook && activity.listeners > 0) activity.hook(true);
}

} // namespace prism::material
