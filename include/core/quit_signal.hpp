#pragma once

#include <csignal>
#include <cstdlib>

namespace wowee {
namespace core {

/// Set when the process is asked to end from outside - a session logging out,
/// a service being stopped, Ctrl+C - so the main loop can leave the way it does
/// when the window is closed, which is what writes the addons' settings.
inline volatile std::sig_atomic_t gQuitSignalled = 0;

/// The second request does not wait: the loop may be what is stuck.
inline void onQuitSignal(int) {
    if (gQuitSignalled) std::_Exit(1);
    gQuitSignalled = 1;
}

} // namespace core
} // namespace wowee
