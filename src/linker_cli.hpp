#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace iw3
{
namespace fs = std::filesystem;

struct LinkerOptions
{
    std::string language = "english";
    fs::path rootOverride{};
    std::string mapEntsFileName{};

    bool compress = false;
    bool cleanup = false;
    bool verbose = false;
    bool summary = true;
    bool pause = true;
    bool auth = true;
    bool localizedAssets = true;
    bool filterColor = true;
    bool sndMemoryUsage = false;
    bool warnNullSounds = false;

    std::vector<std::string> zones;
};

LinkerOptions parseOriginalLinkerArgs(int argc, char** argv, int firstArg);
fs::path detectModRoot(const fs::path& rootOverride, const char* argv0);
void runOriginalLinkerMode(const LinkerOptions& options, const char* argv0);
void cleanupTemporaryZoneFiles(const fs::path& root);

} // namespace iw3
