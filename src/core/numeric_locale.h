#pragma once

// The C numeric locale for the calling thread, for the length of a scope.
//
// Hosts may set a locale whose decimal separator is a comma for the whole
// process (Qt applications call setlocale(LC_ALL, "")). The C library's
// number conversions follow it: strtod("0.65") stops at the '.', printf("%g")
// writes "0,65". The MDL SDK reads and writes the float literals of the MDL
// it compiles that way, and so do a few of our parsers, so their results (a
// material's colours, generated GPU code, cache keys) would depend on the
// host. The guard changes only the calling thread's numeric locale (the MDL
// SDK parses and generates on the calling thread), never the host's, and does
// nothing when the decimal separator already is '.'. Guards nest.

#include <clocale>
#include <cstring>

#if defined(_WIN32)
#include <locale.h>
#include <string>
#else
#include <locale.h>
#endif

namespace prism {

class ScopedCNumericLocale {
public:
    ScopedCNumericLocale()
    {
        const lconv* conventions = std::localeconv();
        if (conventions && std::strcmp(conventions->decimal_point, ".") == 0 &&
            (!conventions->thousands_sep || !*conventions->thousands_sep))
            return;
#if defined(_WIN32)
        m_mode = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        if (const char* current = std::setlocale(LC_NUMERIC, nullptr)) m_numeric = current;
        m_active = std::setlocale(LC_NUMERIC, "C") != nullptr;
        if (!m_active) _configthreadlocale(m_mode);
#else
        locale_t base = duplocale(uselocale(locale_t(0)));
        if (!base) return;
        m_c = newlocale(LC_NUMERIC_MASK, "C", base);
        if (!m_c) {
            freelocale(base);
            return;
        }
        m_previous = uselocale(m_c);
#endif
    }

    ~ScopedCNumericLocale()
    {
#if defined(_WIN32)
        if (!m_active) return;
        std::setlocale(LC_NUMERIC, m_numeric.c_str());
        _configthreadlocale(m_mode);
#else
        if (!m_c) return;
        uselocale(m_previous);
        freelocale(m_c);
#endif
    }

    ScopedCNumericLocale(ScopedCNumericLocale const&) = delete;
    ScopedCNumericLocale& operator=(ScopedCNumericLocale const&) = delete;

private:
#if defined(_WIN32)
    bool m_active = false;
    int m_mode = 0;
    std::string m_numeric;
#else
    locale_t m_c = locale_t(0);
    locale_t m_previous = locale_t(0);
#endif
};

} // namespace prism
