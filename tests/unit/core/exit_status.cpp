// A process that exits while background work (guarded by exit_guard) still
// runs keeps its own exit status.
//
// usage: prism_exit_status_test host|program STATUS WORK_MS
//   host:    exits with STATUS, giving no status to the guard
//   program: the same, after exit_guard::SetExitStatus(STATUS)
#include "core/exit_guard.h"

#include <chrono>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <thread>

int main(int argc, char** argv)
{
    if (argc < 4) return 2;
    const bool program = std::string_view(argv[1]) == "program";
    const int status = std::atoi(argv[2]);
    const int workMs = std::atoi(argv[3]);
    prism::exit_guard::Arm();
    // Work that ignores the exit, like a call that cannot be interrupted.
    std::thread([work = std::make_shared<prism::exit_guard::Work>(), workMs] {
        std::this_thread::sleep_for(std::chrono::milliseconds(workMs));
    }).detach();
    if (program) prism::exit_guard::SetExitStatus(status);
    std::exit(status);
}
