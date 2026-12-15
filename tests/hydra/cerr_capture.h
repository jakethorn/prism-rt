// Captures what the renderer writes to std::cerr, for tests that check its
// messages.
//
// The delegate writes to std::cerr from its worker threads (device
// preparation, kernel compiles, denoiser set-up) while the test renders, and a
// worker can still be writing after a render returns. A std::ostringstream
// swapped into std::cerr is neither thread-safe nor guaranteed to outlive those
// writes: concurrent appends corrupt its string and late ones write freed
// memory. This buffer locks every write and is never destroyed, so it stays
// installed in std::cerr for the life of the process.
#pragma once

#include <iostream>
#include <mutex>
#include <streambuf>
#include <string>

namespace prism_test {

class CerrCapture final : public std::streambuf {
public:
    // Installs the buffer in std::cerr on first use; call it before any
    // thread that may write to std::cerr starts.
    static CerrCapture& Instance()
    {
        static CerrCapture* capture = new CerrCapture; // never destroyed: workers may write until exit
        return *capture;
    }

    // Starts collecting what std::cerr receives; it is not forwarded to stderr
    // until End.
    void Begin()
    {
        std::lock_guard lock(m_mutex);
        m_text.clear();
        m_capturing = true;
    }

    // Stops collecting and returns what std::cerr received since Begin.
    std::string End()
    {
        std::lock_guard lock(m_mutex);
        m_capturing = false;
        std::string text;
        text.swap(m_text);
        return text;
    }

protected:
    int_type overflow(int_type c) override
    {
        if (traits_type::eq_int_type(c, traits_type::eof())) return traits_type::not_eof(c);
        const char ch = traits_type::to_char_type(c);
        return xsputn(&ch, 1) == 1 ? c : traits_type::eof();
    }

    std::streamsize xsputn(char const* s, std::streamsize n) override
    {
        std::lock_guard lock(m_mutex);
        if (m_capturing) {
            m_text.append(s, size_t(n));
            return n;
        }
        return m_forward->sputn(s, n);
    }

    int sync() override
    {
        std::lock_guard lock(m_mutex);
        return m_capturing ? 0 : m_forward->pubsync();
    }

private:
    CerrCapture() : m_forward(std::cerr.rdbuf()) { std::cerr.rdbuf(this); }

    std::mutex m_mutex;
    std::streambuf* m_forward;
    std::string m_text;
    bool m_capturing = false;
};

// Collects std::cerr for the lifetime of the object.
class ScopedCerrCapture {
public:
    ScopedCerrCapture() { CerrCapture::Instance().Begin(); }
    ~ScopedCerrCapture()
    {
        if (!m_ended) CerrCapture::Instance().End();
    }
    ScopedCerrCapture(ScopedCerrCapture const&) = delete;
    ScopedCerrCapture& operator=(ScopedCerrCapture const&) = delete;

    std::string End()
    {
        m_ended = true;
        return CerrCapture::Instance().End();
    }

private:
    bool m_ended = false;
};

} // namespace prism_test
