#include "linker_cli.hpp"

#include "fastfile.hpp"
#include "zone_csv.hpp"
#include "source_builder.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace iw3
{
namespace
{

bool isOptionWithValue(const std::string& arg)
{
    return arg == "-language" || arg == "-mapEntsFileName" || arg == "--root";
}

bool isFlagOption(const std::string& arg)
{
    return arg == "-compress" || arg == "-cleanup" || arg == "-verbose" || arg == "-summary" ||
           arg == "-nosummary" || arg == "-nopause" || arg == "-noauth" || arg == "-auth" ||
           arg == "-nolocalizedassets" || arg == "-nofiltercolor" || arg == "-sndmemoryusage" ||
           arg == "-warnNullSounds";
}

void applyFlag(LinkerOptions& opt, const std::string& arg)
{
    if (arg == "-compress")
        opt.compress = true;
    else if (arg == "-cleanup")
        opt.cleanup = true;
    else if (arg == "-verbose")
        opt.verbose = true;
    else if (arg == "-summary")
        opt.summary = true;
    else if (arg == "-nosummary")
        opt.summary = false;
    else if (arg == "-nopause")
        opt.pause = false;
    else if (arg == "-noauth")
        opt.auth = false;
    else if (arg == "-auth")
        opt.auth = true;
    else if (arg == "-nolocalizedassets")
        opt.localizedAssets = false;
    else if (arg == "-nofiltercolor")
        opt.filterColor = false;
    else if (arg == "-sndmemoryusage")
        opt.sndMemoryUsage = true;
    else if (arg == "-warnNullSounds")
        opt.warnNullSounds = true;
}

bool looksLikeRoot(const fs::path& p)
{
    return fs::exists(p / "zone_source") && fs::exists(p / "zone");
}

void appendCandidate(std::vector<fs::path>& candidates, const fs::path& p)
{
    if (p.empty())
        return;
    const fs::path norm = fs::weakly_canonical(p);
    if (std::find(candidates.begin(), candidates.end(), norm) == candidates.end())
        candidates.push_back(norm);
}

fs::path targetFastFilePath(const fs::path& root, const std::string& language, const std::string& zone)
{
    return root / "zone" / language / (zone + ".ff");
}

std::vector<fs::path> sourceFastFileCandidates(const fs::path& root, const std::string& language, const std::string& zone)
{
    std::vector<fs::path> out;
    out.push_back(targetFastFilePath(root, language, zone));
    if (language != "english")
        out.push_back(targetFastFilePath(root, "english", zone));
    out.push_back(root / "zone" / (zone + ".ff"));
    out.push_back(root / "ff_fixtures" / (zone + ".ff"));
    return out;
}

fs::path findExistingSourceFastFile(const fs::path& root, const std::string& language, const std::string& zone)
{
    for (const auto& candidate : sourceFastFileCandidates(root, language, zone))
    {
        if (fs::exists(candidate))
            return candidate;
    }
    return {};
}

void emitZone(const fs::path& root, const LinkerOptions& options, const std::string& zone)
{
    const fs::path target = targetFastFilePath(root, options.language, zone);
    const fs::path source = findExistingSourceFastFile(root, options.language, zone);

    if (!source.empty())
    {
        const auto original = readFile(source);
        const auto decompressed = inflateZlibPayload(original);
        const auto encoded = encodeUnsignedFastFile(decompressed);
        if (encoded != original)
            throw std::runtime_error("fixture fastfile does not round-trip byte-identically: " + source.string());

        writeFile(target, encoded);

        if (options.summary || options.verbose)
        {
            const auto info = parseInfo(encoded);
            std::cout << "Wrote " << target.string() << "\n";
            std::cout << "  assets: " << info.assetList.assetCount << ", script strings: "
                      << info.assetList.scriptStringCount << ", compressed bytes: " << encoded.size() << "\n";
            if (options.verbose)
            {
                for (const auto& [type, count] : info.assetTypeCounts)
                    std::cout << "    " << assetTypeName(type) << ": " << count << "\n";
            }
        }
        return;
    }

    const auto built = buildSimpleSourceZone(root, options.language, zone, options.localizedAssets);
    writeFile(target, built.fastfile);

    if (options.summary || options.verbose)
    {
        std::cout << "Wrote " << target.string() << "\n";
        std::cout << "  assets: " << built.assetCount << ", compressed bytes: " << built.fastfile.size() << "\n";
        if (options.verbose)
        {
            for (const auto& [type, count] : built.typeCounts)
                std::cout << "    " << assetTypeName(type) << ": " << count << "\n";
        }
    }
}

} // namespace

LinkerOptions parseOriginalLinkerArgs(int argc, char** argv, int firstArg)
{
    LinkerOptions opt;

    for (int i = firstArg; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (isOptionWithValue(arg))
        {
            if (i + 1 >= argc)
                throw std::runtime_error("missing value for option: " + arg);
            const std::string value = argv[++i];
            if (arg == "-language")
                opt.language = value;
            else if (arg == "-mapEntsFileName")
                opt.mapEntsFileName = value;
            else if (arg == "--root")
                opt.rootOverride = value;
            continue;
        }
        if (isFlagOption(arg))
        {
            applyFlag(opt, arg);
            continue;
        }
        if (!arg.empty() && arg[0] == '-')
            throw std::runtime_error("unknown option: " + arg);
        opt.zones.push_back(arg);
    }

    if (opt.zones.empty())
        throw std::runtime_error("No arguments were passed to linker.");

    return opt;
}

fs::path detectModRoot(const fs::path& rootOverride, const char* argv0)
{
    if (!rootOverride.empty())
    {
        const fs::path root = fs::weakly_canonical(rootOverride);
        if (!looksLikeRoot(root))
            throw std::runtime_error("--root does not contain zone_source and zone directories: " + root.string());
        return root;
    }

    std::vector<fs::path> candidates;
    const fs::path cwd = fs::current_path();
    appendCandidate(candidates, cwd);
    appendCandidate(candidates, cwd.parent_path());
    appendCandidate(candidates, cwd / "..");
    appendCandidate(candidates, cwd / ".." / "..");

    const fs::path exe = fs::path(argv0);
    if (!exe.empty())
    {
        const fs::path absExe = fs::absolute(exe);
        appendCandidate(candidates, absExe.parent_path());
        appendCandidate(candidates, absExe.parent_path().parent_path());
        appendCandidate(candidates, absExe.parent_path() / "..");
    }

    for (const auto& c : candidates)
    {
        if (looksLikeRoot(c))
            return c;
    }

    throw std::runtime_error("could not locate mod-tools root; run from the root/bin directory or pass --root <path>");
}

void cleanupTemporaryZoneFiles(const fs::path& root)
{
    const fs::path zoneSource = root / "zone_source";
    if (!fs::exists(zoneSource))
        return;

    for (const auto& ent : fs::directory_iterator(zoneSource))
    {
        const auto name = ent.path().filename().string();
        if (ent.is_regular_file() && name.rfind("_internal", 0) == 0 && ent.path().extension() == ".csv")
            fs::remove(ent.path());
    }
}

void runOriginalLinkerMode(const LinkerOptions& options, const char* argv0)
{
    const fs::path root = detectModRoot(options.rootOverride, argv0);

    if (options.verbose)
    {
        std::cout << "Arguments passed to linker:\n";
        std::cout << "  root: " << root.string() << "\n";
        std::cout << "  language: " << options.language << "\n";
    }

    for (const auto& zone : options.zones)
    {
        const auto graph = loadZoneGraph(root, zone, options.localizedAssets);
        if (options.verbose)
            printZoneGraphSummary(graph);
        emitZone(root, options, zone);
    }

    if (options.cleanup)
        cleanupTemporaryZoneFiles(root);

    if (options.summary)
        std::cout << "There were no errors or warnings.\n";
}

} // namespace iw3
