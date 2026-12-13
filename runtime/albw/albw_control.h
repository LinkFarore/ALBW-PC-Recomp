#pragma once

#include "albw_session.h"

#include <functional>
#include <istream>
#include <string>

namespace albw {

// Extra commands a frontend adds: returns false for commands it doesn't know.
// It prints its own "ok"/"err" reply.
using ControlExtension = std::function<bool(const std::string& command, std::istream& args)>;

// Runs the control protocol until "quit" or end of input.  Returns 0.
// `onFrame` (optional) runs before every frame the "frames" command runs.
// The rest of a command line as a file name (spaces allowed).
std::string ReadPath(std::istream& in);

int RunControlLoop(Session& session, const ControlExtension& extension = {},
                   const std::function<void()>& onFrame = {});

}  // namespace albw
