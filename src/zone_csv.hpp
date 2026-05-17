#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace iw3
{
namespace fs = std::filesystem;

struct ZoneRow
{
    std::string zone;
    fs::path file;
    int line{};
    std::vector<std::string> columns;
};

struct ZoneIncludeEdge
{
    std::string type;
    std::string fromZone;
    std::string toZone;
    fs::path file;
    int line{};
};

struct ZoneGraph
{
    std::string rootZone;
    std::vector<ZoneRow> rows;
    std::map<std::string, uint32_t> typeCounts;
    std::vector<std::string> includes;
    std::vector<std::string> ignores;
    std::vector<ZoneIncludeEdge> includeEdges;
    std::vector<ZoneIncludeEdge> pcIncludeEdges;
    std::vector<ZoneIncludeEdge> skippedPlatformIncludes;
    std::vector<ZoneIncludeEdge> missingOptionalIncludes;
};

std::string trim(std::string s);
std::vector<std::string> splitCsvLine(const std::string& line);
fs::path zoneCsvPath(const fs::path& root, const std::string& zone);
bool isKnownZoneSourceAssetType(const std::string& type);
ZoneGraph loadZoneGraph(const fs::path& root, const std::string& zone, bool localizedAssets = true);
void printZoneGraphSummary(const ZoneGraph& graph);
void validateZoneSources(const fs::path& root);

} // namespace iw3
