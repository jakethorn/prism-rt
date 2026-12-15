#include "core/sized_thread.h"

#include <memory>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

namespace prism {
namespace {

#ifdef _WIN32
DWORD WINAPI Run(LPVOID parameter)
#else
void* Run(void* parameter)
#endif
{
    std::unique_ptr<std::function<void()>> work(static_cast<std::function<void()>*>(parameter));
    (*work)();
#ifdef _WIN32
    return 0;
#else
    return nullptr;
#endif
}

} // namespace

SizedThread::SizedThread(std::function<void()> work, size_t stackBytes)
{
    auto* boxed = new std::function<void()>(std::move(work));
#ifdef _WIN32
    m_handle = CreateThread(nullptr, stackBytes, Run, boxed, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!m_handle) {
        delete boxed;
        throw std::system_error(int(GetLastError()), std::system_category(), "CreateThread");
    }
#else
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stackBytes);
    auto* thread = new pthread_t;
    const int error = pthread_create(thread, &attr, Run, boxed);
    pthread_attr_destroy(&attr);
    if (error) {
        delete boxed;
        delete thread;
        throw std::system_error(error, std::generic_category(), "pthread_create");
    }
    m_handle = thread;
#endif
}

SizedThread::SizedThread(SizedThread&& other) noexcept : m_handle(other.m_handle)
{
    other.m_handle = nullptr;
}

void SizedThread::join()
{
    if (!m_handle) return;
#ifdef _WIN32
    WaitForSingleObject(m_handle, INFINITE);
    CloseHandle(m_handle);
#else
    auto* thread = static_cast<pthread_t*>(m_handle);
    pthread_join(*thread, nullptr);
    delete thread;
#endif
    m_handle = nullptr;
}

SizedThread::~SizedThread()
{
    join();
}

} // namespace prism
