#pragma once

// Included before nlohmann/json.hpp wherever the amp captures' library (NAM) is
// compiled. That library reads entries of the capture file without looking whether
// they exist, which the JSON library only guards with assert: a message box in Debug
// builds, a crash in Release builds. Here a missing entry is an exception, which
// Capture::load turns into a message for the user.

#include <stdexcept>

namespace Devices
{
    [[noreturn]] inline void captureEntryMissing()   { throw std::runtime_error ("an entry is missing"); }
}

#define JSON_ASSERT(condition) ((condition) ? (void) 0 : ::Devices::captureEntryMissing())
