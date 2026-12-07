#pragma once

namespace simulation::trace_session {
#if defined(WAYNE_SHOT_TRACE_ENABLED) && WAYNE_SHOT_TRACE_ENABLED
void initialize();
void shutdown() noexcept;
#else
inline void initialize() {}
inline void shutdown() noexcept {}
#endif
}
