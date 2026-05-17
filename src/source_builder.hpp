#pragma once

#include "fastfile.hpp"
#include "zone_csv.hpp"

#include <string>
#include <vector>

namespace iw3
{

struct SourceBuildResult
{
    std::vector<uint8_t> fastfile;
    uint32_t assetCount{};
    std::map<uint32_t, uint32_t> typeCounts;
    std::vector<std::string> warnings;
};

bool canBuildSimpleSourceZone(const ZoneGraph& graph, std::string* reason = nullptr);
SourceBuildResult buildSimpleSourceZone(const fs::path& root,
                                        const std::string& language,
                                        const std::string& zone,
                                        bool localizedAssets = true);
void writeSimpleSourceZone(const fs::path& root,
                           const std::string& language,
                           const std::string& zone,
                           const fs::path& out,
                           bool localizedAssets = true);

} // namespace iw3
