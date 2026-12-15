// Stands in for the MDL SDK library in a test's working directory: the loader
// must take the library under MDL_SDK_ROOT, not one found there.
#ifdef _WIN32
#define PLANTED_EXPORT extern "C" __declspec(dllexport)
#else
#define PLANTED_EXPORT extern "C" __attribute__((visibility("default")))
#endif

PLANTED_EXPORT void* mi_factory(const void*)
{
    return nullptr;
}
