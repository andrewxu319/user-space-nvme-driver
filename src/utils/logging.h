#pragma once

#include <exception>
#include <format>
#include <print>
#include <source_location>

namespace nvme_driver::logging
{ 

#ifdef NDEBUG
    inline constexpr bool DebugBuild{ false };
# else
    inline constexpr bool DebugBuild{ true };
#endif

template <bool Debug = DebugBuild, typename... Args> requires (Debug)
inline void debugLog(std::format_string<Args...> fstring, Args&&... args) {
    std::println("{}", fstring.get());
}

template <bool Debug = DebugBuild> requires (Debug)
inline void checkCondition(bool condition, std::source_location src_loc = std::source_location::current()) {
    if (!condition) { // no branch hinting bc exceptions automatically make it unlikely
        throw std::runtime_error(std::format(
            "Error! Condition failed at {}:{}", src_loc.file_name(), src_loc.line()
        ));
    }
}

template <bool Debug = DebugBuild> requires (!Debug)
inline void checkCondition(bool condition) {
    if (!condition) {
        throw std::runtime_error(std::format(
            "Error: Condition failed!"
        ));
    }
}

template <bool Debug = DebugBuild> requires (Debug)
inline void checkStatus(int status, std::source_location src_loc = std::source_location::current()) {
    if (status != 0) {
        throw std::runtime_error(std::format(
            "Error {} at {}:{}", status, src_loc.file_name(), src_loc.line()
        ));
    }
}

template <bool Debug = DebugBuild> requires (!Debug)
inline void checkStatus(int status) {
    if (status != 0) {
        throw std::runtime_error(std::format(
            "Error {}!", status
        ));
    }
}

}
