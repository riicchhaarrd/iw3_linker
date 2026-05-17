#include "zone_csv.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace iw3
{

std::string trim(std::string s)
{
    auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

std::vector<std::string> splitCsvLine(const std::string& line)
{
    std::vector<std::string> out;
    std::string cur;
    bool quote = false;

    for (size_t i = 0; i < line.size(); ++i)
    {
        const char c = line[i];
        if (c == '"')
        {
            if (quote && i + 1 < line.size() && line[i + 1] == '"')
            {
                cur.push_back('"');
                ++i;
            }
            else
            {
                quote = !quote;
            }
        }
        else if (c == ',' && !quote)
        {
            out.push_back(trim(cur));
            cur.clear();
        }
        else
        {
            cur.push_back(c);
        }
    }

    out.push_back(trim(cur));
    return out;
}

fs::path zoneCsvPath(const fs::path& root, const std::string& zone)
{
    return root / "zone_source" / (zone + ".csv");
}

static std::string lowerAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static bool isCommentOrBlank(const std::string& s)
{
    const std::string t = trim(s);
    return t.empty() || t[0] == '#' || (t.size() >= 2 && t[0] == '/' && t[1] == '/');
}

static bool isPcSkippedIncludeType(const std::string& type)
{
    const std::string t = lowerAscii(type);
    return t == "include_xenon" || t == "include_console" || t == "include_ps3";
}

bool isKnownZoneSourceAssetType(const std::string& type)
{
    static const std::set<std::string> known{
        "aitype", "ai_type",
        "character",
        "clipmap", "clippvs", "col_map_mp", "col_map_sp",
        "comworld",
        "font",
        "fx", "gfx_map", "gfximage", "gfxworld",
        "ignore", "ignore_full",
        "image", "impactfx",
        "light", "lightdef",
        "loaded_sound", "loadedsound",
        "localize",
        "map_ents", "mapents",
        "material",
        "menu", "menufile", "menulist",
        "mp_type", "mptype",
        "physpreset", "physic", "physicpreset",
        "rawfile",
        "snd_driver_globals", "sndcurve", "snddriverglobals",
        "sound", "soundcurve", "stringtable",
        "techniqueset", "techset",
        "ui_map", "uimap",
        "volume_falloff_curve",
        "weapon", "weapondef",
        "xanim", "xanimparts",
        "xmodel", "xmodel_alias", "xmodel_pieces", "xmodelalias", "xmodelpieces"
    };
    return known.count(lowerAscii(type)) != 0;
}

static ZoneIncludeEdge makeIncludeEdge(const std::string& type,
                                       const std::string& fromZone,
                                       const std::string& toZone,
                                       const fs::path& file,
                                       int line)
{
    ZoneIncludeEdge e;
    e.type = type;
    e.fromZone = fromZone;
    e.toZone = toZone;
    e.file = file;
    e.line = line;
    return e;
}

static void loadZoneGraphRecursive(const fs::path& root,
                                   const std::string& zone,
                                   bool localizedAssets,
                                   ZoneGraph& graph,
                                   std::set<std::string>& active,
                                   std::set<std::string>& visited)
{
    if (visited.count(zone))
        return;
    if (active.count(zone))
        throw std::runtime_error("recursive include in zone_source CSV: " + zone);

    active.insert(zone);
    const fs::path csv = zoneCsvPath(root, zone);
    std::ifstream f(csv);
    if (!f)
        throw std::runtime_error("failed to open zone source CSV: " + csv.string());

    std::string line;
    int lineNo = 0;
    while (std::getline(f, line))
    {
        ++lineNo;
        if (isCommentOrBlank(line))
            continue;

        auto cols = splitCsvLine(line);
        if (cols.empty() || cols[0].empty())
            continue;

        const std::string type = lowerAscii(cols[0]);
        if ((type == "include" || type == "include_pc") && cols.size() >= 2 && !cols[1].empty())
        {
            const ZoneIncludeEdge edge = makeIncludeEdge(type, zone, cols[1], csv, lineNo);
            graph.includes.push_back(cols[1]);
            graph.includeEdges.push_back(edge);
            if (type == "include_pc")
                graph.pcIncludeEdges.push_back(edge);

            const fs::path includePath = zoneCsvPath(root, cols[1]);
            if (type == "include_pc" && !fs::exists(includePath))
            {
                graph.missingOptionalIncludes.push_back(edge);
                continue;
            }
            loadZoneGraphRecursive(root, cols[1], localizedAssets, graph, active, visited);
            continue;
        }
        if (isPcSkippedIncludeType(type))
        {
            const std::string toZone = (cols.size() >= 2) ? cols[1] : std::string{};
            graph.skippedPlatformIncludes.push_back(makeIncludeEdge(type, zone, toZone, csv, lineNo));
            continue;
        }
        if (type == "ignore" || type == "ignore_full")
        {
            if (cols.size() >= 2)
                graph.ignores.push_back(cols[1]);
            continue;
        }
        if (type == "localize" && !localizedAssets)
            continue;

        ZoneRow row;
        row.zone = zone;
        row.file = csv;
        row.line = lineNo;
        row.columns = std::move(cols);
        ++graph.typeCounts[row.columns[0]];
        graph.rows.push_back(std::move(row));
    }

    active.erase(zone);
    visited.insert(zone);
}

ZoneGraph loadZoneGraph(const fs::path& root, const std::string& zone, bool localizedAssets)
{
    ZoneGraph graph;
    graph.rootZone = zone;
    std::set<std::string> active;
    std::set<std::string> visited;
    loadZoneGraphRecursive(root, zone, localizedAssets, graph, active, visited);
    return graph;
}

static void printIncludeList(const char* label, const std::vector<ZoneIncludeEdge>& edges)
{
    if (edges.empty())
        return;
    std::cout << "  " << label << ":";
    for (const auto& e : edges)
    {
        std::cout << ' ' << e.fromZone << "->";
        if (e.toZone.empty())
            std::cout << "<empty>";
        else
            std::cout << e.toZone;
        if (e.type != "include")
            std::cout << '(' << e.type << ')';
    }
    std::cout << "\n";
}

void printZoneGraphSummary(const ZoneGraph& graph)
{
    std::cout << "zone_source/" << graph.rootZone << ".csv\n";
    std::cout << "  source rows: " << graph.rows.size() << "\n";
    std::cout << "  include edge counts: all=" << graph.includeEdges.size()
              << " pc=" << graph.pcIncludeEdges.size()
              << " skipped_platform=" << graph.skippedPlatformIncludes.size()
              << " missing_optional_pc=" << graph.missingOptionalIncludes.size() << "\n";
    if (!graph.includes.empty())
    {
        std::cout << "  includes:";
        for (const auto& zone : graph.includes)
            std::cout << ' ' << zone;
        std::cout << "\n";
    }
    printIncludeList("pc includes", graph.pcIncludeEdges);
    printIncludeList("skipped platform includes", graph.skippedPlatformIncludes);
    if (!graph.missingOptionalIncludes.empty())
    {
        std::cout << "  missing optional pc includes:";
        for (const auto& e : graph.missingOptionalIncludes)
            std::cout << ' ' << (e.toZone.empty() ? std::string{"<empty>"} : e.toZone);
        std::cout << "\n";
    }
    printIncludeList("missing optional includes", graph.missingOptionalIncludes);
    if (!graph.ignores.empty())
    {
        std::cout << "  ignores:";
        for (const auto& zone : graph.ignores)
            std::cout << ' ' << zone;
        std::cout << "\n";
    }
    for (const auto& [type, count] : graph.typeCounts)
        std::cout << "    " << std::left << std::setw(24) << type << std::right << ' ' << count << "\n";
}

void validateZoneSources(const fs::path& root)
{
    const fs::path dir = root / "zone_source";
    if (!fs::is_directory(dir))
        throw std::runtime_error("zone_source directory not found: " + dir.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t totalRows = 0;
    uint64_t includeEdges = 0;
    uint64_t pcIncludeEdges = 0;
    uint64_t skippedPlatformIncludes = 0;
    uint64_t missingOptionalIncludes = 0;
    uint64_t unknownRows = 0;
    std::map<std::string, uint64_t> aggregateTypes;
    std::vector<std::string> failureSamples;
    std::vector<std::string> unknownSamples;

    std::vector<fs::path> files;
    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (ent.is_regular_file() && ent.path().extension() == ".csv")
            files.push_back(ent.path());
    }
    std::sort(files.begin(), files.end());

    for (const auto& file : files)
    {
        const std::string zone = file.stem().string();
        ++checked;
        try
        {
            const auto graph = loadZoneGraph(root, zone, true);
            totalRows += graph.rows.size();
            includeEdges += graph.includeEdges.size();
            pcIncludeEdges += graph.pcIncludeEdges.size();
            skippedPlatformIncludes += graph.skippedPlatformIncludes.size();
            missingOptionalIncludes += graph.missingOptionalIncludes.size();
            for (const auto& [type, count] : graph.typeCounts)
                aggregateTypes[type] += count;
            for (const auto& row : graph.rows)
            {
                if (!row.columns.empty() && !isKnownZoneSourceAssetType(row.columns[0]))
                {
                    ++unknownRows;
                    if (unknownSamples.size() < 12)
                    {
                        std::ostringstream ss;
                        ss << row.file.filename().string() << ':' << row.line << ": " << row.columns[0];
                        unknownSamples.push_back(ss.str());
                    }
                }
            }
        }
        catch (const std::exception& e)
        {
            ++failed;
            if (failureSamples.size() < 12)
            {
                std::ostringstream ss;
                ss << zone << ": " << e.what();
                failureSamples.push_back(ss.str());
            }
        }
    }

    std::cout << "zone_source checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "zone_source CSV graphs checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "source rows traversed: " << totalRows << "\n";
    std::cout << "include edges: " << includeEdges << "\n";
    std::cout << "PC include edges: " << pcIncludeEdges << "\n";
    std::cout << "skipped platform include edges: " << skippedPlatformIncludes << "\n";
    std::cout << "missing optional PC include edges: " << missingOptionalIncludes << "\n";
    std::cout << "unknown source rows: " << unknownRows << "\n";
    std::cout << "unique source asset types: " << aggregateTypes.size() << "\n";

    if (!aggregateTypes.empty())
    {
        std::cout << "asset type histogram:\n";
        for (const auto& [type, count] : aggregateTypes)
            std::cout << "  " << std::left << std::setw(24) << type << std::right << ' ' << count << "\n";
    }
    if (!failureSamples.empty())
    {
        std::cout << "failure samples:\n";
        for (const auto& s : failureSamples)
            std::cout << "  " << s << "\n";
    }
    if (!unknownSamples.empty())
    {
        std::cout << "unknown row samples:\n";
        for (const auto& s : unknownSamples)
            std::cout << "  " << s << "\n";
    }
}

} // namespace iw3
