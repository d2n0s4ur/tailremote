#pragma once
#include "Json.h"
#include <optional>
#include <string>
#include <vector>

namespace tv::cli {
int fail(const std::string& msg);
std::optional<JsonDoc> fetchStatus();
int emitStatus(const JsonDoc& statusDoc, bool includePeers);
int runStatus();
int runStart();
int runStop();
int runPassword(const std::vector<std::string>& args);
} // namespace tv::cli
