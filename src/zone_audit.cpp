#include "zone_audit.hpp"

#include "fastfile.hpp"
#include "source_inspect.hpp"
#include "zone_csv.hpp"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace iw3
{
namespace
{
constexpr uint32_t kAssetXAnimParts = 2;
constexpr uint32_t kAssetXModel = 3;
constexpr uint32_t kAssetMaterial = 4;
constexpr uint32_t kAssetTechset = 5;
constexpr uint32_t kAssetImage = 6;
constexpr uint32_t kAssetSound = 7;
constexpr uint32_t kAssetLoadedSound = 9;
constexpr uint32_t kAssetClipMap = 10;
constexpr uint32_t kAssetClipPvs = 11;
constexpr uint32_t kAssetComWorld = 12;
constexpr uint32_t kAssetGameWorldSp = 13;
constexpr uint32_t kAssetGameWorldMp = 14;
constexpr uint32_t kAssetGfxWorld = 16;
constexpr uint32_t kAssetMenuList = 20;
constexpr uint32_t kAssetMenu = 21;
constexpr uint32_t kAssetLocalize = 22;
constexpr uint32_t kAssetWeapon = 23;
constexpr uint32_t kAssetFx = 25;
constexpr uint32_t kAssetImpactFx = 26;
constexpr uint32_t kAssetMpType = 28;
constexpr uint32_t kAssetRawFile = 31;
constexpr uint32_t kAssetStringTable = 32;

struct ZoneAudit
{
    std::map<std::string, uint32_t> sourceRows;
    std::map<uint32_t, std::set<std::string>> discovered;
    std::map<std::string, std::set<std::string>> notes;
    std::vector<std::string> missingSources;
};

void addDiscovered(ZoneAudit& audit, uint32_t type, const std::string& name)
{
    if (!name.empty())
        audit.discovered[type].insert(name);
}

void addNote(ZoneAudit& audit, const std::string& key, const std::string& value)
{
    if (!value.empty())
        audit.notes[key].insert(value);
}


std::string lowerAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool startsWithDollar(const std::string& s)
{
    return !s.empty() && s.front() == '$';
}

bool materialExists(const fs::path& root, const std::string& material)
{
    return fs::exists(root / "raw" / "materials" / material);
}

std::string stripExtension(std::string path)
{
    const auto slash = path.find_last_of("/\\");
    const auto dot = path.find_last_of('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
        path.erase(dot);
    return path;
}

void auditBspRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.size() < 2 || row.columns[1].empty())
        return;

    const std::string& type = row.columns[0];
    const std::string& bspPath = row.columns[1];
    const auto info = readBspInfo(root, bspPath);
    const std::string baseName = stripExtension(bspPath);

    if (type == "col_map_sp")
    {
        addDiscovered(audit, kAssetClipMap, baseName);
        addDiscovered(audit, kAssetGameWorldSp, baseName);
    }
    else if (type == "col_map_mp")
    {
        addDiscovered(audit, kAssetClipPvs, baseName);
        addDiscovered(audit, kAssetGameWorldMp, baseName);
    }
    addDiscovered(audit, kAssetComWorld, baseName);
    addDiscovered(audit, kAssetGfxWorld, baseName);

    for (const auto& material : info.materialNames)
    {
        if (!material.empty() && !startsWithDollar(material))
            addDiscovered(audit, kAssetMaterial, material);
    }
    addNote(audit, "bsp material names", std::to_string(info.materialNames.size()));
}

void auditXModelRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.size() < 2 || row.columns[1].empty())
        return;
    const std::string& name = row.columns[1];
    addDiscovered(audit, kAssetXModel, name);

    try
    {
        const auto info = readXModelSourceInfo(root, name);
        if (!info.partsFilePresent)
            audit.missingSources.push_back("raw/xmodelparts/" + (info.lods.empty() ? name : info.lods.front().file));
        for (const auto& lod : info.lods)
        {
            if (lod.file.empty())
                continue;
            if (!lod.surfacesFilePresent)
                audit.missingSources.push_back("raw/xmodelsurfs/" + lod.file);
            for (const auto& material : lod.materialNames)
                if (!startsWithDollar(material))
                    addDiscovered(audit, kAssetMaterial, material);
        }
    }
    catch (const std::exception& e)
    {
        audit.missingSources.push_back(std::string("raw/xmodel/") + name + " (" + e.what() + ")");
    }
}

void auditMaterialDependencies(const fs::path& root, ZoneAudit& audit)
{
    const auto materials = audit.discovered[kAssetMaterial];
    for (const auto& material : materials)
    {
        if (!materialExists(root, material))
        {
            audit.missingSources.push_back("raw/materials/" + material);
            continue;
        }
        try
        {
            const auto info = readMaterialSourceInfo(root, material);
            addDiscovered(audit, kAssetTechset, info.techSetName);
            for (const auto& tex : info.textures)
                addDiscovered(audit, kAssetImage, tex.imageName);
        }
        catch (const std::exception& e)
        {
            audit.missingSources.push_back(std::string("raw/materials/") + material + " (" + e.what() + ")");
        }
    }
}


void auditSoundRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.size() < 2 || row.columns[1].empty())
    {
        addNote(audit, "sound rows", "sound");
        return;
    }

    const std::string& aliasFile = row.columns[1];
    try
    {
        const auto info = readSoundAliasFileInfo(root, aliasFile);
        uint32_t loadedSoundRefs = 0;
        for (const auto& e : info.entries)
        {
            addDiscovered(audit, kAssetSound, e.name);
            if (lowerAscii(e.type) != "streamed" && !e.nullFile && e.soundFilePresent)
            {
                addDiscovered(audit, kAssetLoadedSound, stripExtension(e.file));
                ++loadedSoundRefs;
            }
        }
        std::ostringstream ss;
        ss << aliasFile << ": entries=" << info.entries.size()
           << " unique=" << info.uniqueAliasCount
           << " loadedSoundFiles=" << loadedSoundRefs
           << " missingFiles=" << info.missingSoundFileCount;
        if (row.columns.size() >= 3 && !row.columns[2].empty())
            ss << " zone=" << row.columns[2];
        for (size_t i = 3; i < row.columns.size(); ++i)
            if (!row.columns[i].empty())
                ss << " " << row.columns[i];
        addNote(audit, "sound alias sources", ss.str());
    }
    catch (const std::exception& e)
    {
        audit.missingSources.push_back(std::string("raw/soundaliases/") + aliasFile + ".csv (" + e.what() + ")");
    }
}



void auditMenuFileRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.size() < 2 || row.columns[1].empty())
        return;
    const std::string& name = row.columns[1];
    const fs::path p(name);
    const std::string ext = p.extension().generic_string();
    if (ext == ".txt")
        addDiscovered(audit, kAssetMenuList, name);
    else
        addDiscovered(audit, kAssetMenu, name);

    try
    {
        const auto info = readMenuFileInfo(root, name);
        for (const auto& menuName : info.menuNames)
            addDiscovered(audit, kAssetMenu, menuName);
        for (const auto& loadMenu : info.loadMenuRefs)
            addDiscovered(audit, kAssetMenu, loadMenu);
        for (const auto& material : info.materialRefs)
            if (!startsWithDollar(material))
                addDiscovered(audit, kAssetMaterial, material);
        std::ostringstream ss;
        ss << info.sourceName << ": menus=" << info.menuDefCount
           << " items=" << info.itemDefCount
           << " loadMenus=" << info.loadMenuCount
           << " missingRefs=" << info.missingRefs.size();
        addNote(audit, "menufile sources", ss.str());
        for (const auto& missing : info.missingRefs)
            audit.missingSources.push_back("raw/" + missing);
    }
    catch (const std::exception& e)
    {
        audit.missingSources.push_back(std::string("raw/") + name + " (" + e.what() + ")");
    }
}

void auditFxRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.size() < 2 || row.columns[1].empty())
        return;
    const std::string& name = row.columns[1];
    addDiscovered(audit, kAssetFx, name);
    try
    {
        const auto info = readFxSourceInfo(root, name);
        for (const auto& m : info.materialRefs)
            if (!startsWithDollar(m))
                addDiscovered(audit, kAssetMaterial, m);
        for (const auto& model : info.modelRefs)
            addDiscovered(audit, kAssetXModel, model);
        for (const auto& runner : info.runnerRefs)
            addDiscovered(audit, kAssetFx, runner);
        if (!info.soundRefs.empty())
        {
            std::ostringstream ss;
            ss << name << ": sounds=" << info.soundRefs.size();
            addNote(audit, "fx sound refs", ss.str());
        }
    }
    catch (const std::exception& e)
    {
        audit.missingSources.push_back(std::string("raw/fx/") + name + ".efx (" + e.what() + ")");
    }
}

void auditImpactFxRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.size() < 2 || row.columns[1].empty())
        return;
    const std::string& name = row.columns[1];
    addDiscovered(audit, kAssetImpactFx, name);
    try
    {
        const auto info = readImpactFxTableInfo(root, name);
        std::ostringstream ss;
        ss << info.sourceName << ": entries=" << info.entryRows
           << " fxRefs=" << info.uniqueFxRefs;
        addNote(audit, "impactfx sources", ss.str());
        for (const auto& fx : info.fxRefs)
            addDiscovered(audit, kAssetFx, fx);
    }
    catch (const std::exception& e)
    {
        audit.missingSources.push_back(std::string("raw/fx/") + name + " impact table (" + e.what() + ")");
    }
}


void auditWeaponRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.size() < 2 || row.columns[1].empty())
        return;
    const std::string& name = row.columns[1];
    addDiscovered(audit, kAssetWeapon, name);
    try
    {
        const auto info = readWeaponSourceInfo(root, name);
        for (const auto& model : info.modelRefs)
            addDiscovered(audit, kAssetXModel, model);
        for (const auto& anim : info.animRefs)
            addDiscovered(audit, kAssetXAnimParts, anim);
        for (const auto& sound : info.soundRefs)
            addDiscovered(audit, kAssetSound, sound);
        for (const auto& fx : info.fxRefs)
            addDiscovered(audit, kAssetFx, fx);
        for (const auto& material : info.materialRefs)
            if (!startsWithDollar(material))
                addDiscovered(audit, kAssetMaterial, material);
        for (const auto& missing : info.missingModelRefs)
            audit.missingSources.push_back("raw/xmodel/" + missing + " (weapon " + name + ")");
        for (const auto& missing : info.missingAnimRefs)
            audit.missingSources.push_back("raw/xanim/" + missing + " (weapon " + name + ")");
        for (const auto& missing : info.missingFxRefs)
            audit.missingSources.push_back("raw/fx/" + missing + ".efx (weapon " + name + ")");
        std::ostringstream ss;
        ss << name << ": models=" << info.modelRefCount
           << " anims=" << info.animRefCount
           << " sounds=" << info.soundRefCount
           << " fx=" << info.fxRefCount
           << " materials=" << info.materialRefCount;
        addNote(audit, "weapon sources", ss.str());
    }
    catch (const std::exception& e)
    {
        audit.missingSources.push_back(std::string("source_data weapon ") + name + " (" + e.what() + ")");
    }
}

void auditRow(const fs::path& root, const ZoneRow& row, ZoneAudit& audit)
{
    if (row.columns.empty())
        return;
    const std::string& type = row.columns[0];
    ++audit.sourceRows[type];

    if (type == "rawfile" && row.columns.size() >= 2)
        addDiscovered(audit, kAssetRawFile, row.columns[1]);
    else if (type == "xanim" && row.columns.size() >= 2)
        addDiscovered(audit, kAssetXAnimParts, row.columns[1]);
    else if (type == "stringtable" && row.columns.size() >= 2)
        addDiscovered(audit, kAssetStringTable, row.columns[1]);
    else if (type == "localize" && row.columns.size() >= 2)
        addDiscovered(audit, kAssetLocalize, row.columns[1]);
    else if (type == "material" && row.columns.size() >= 2)
        addDiscovered(audit, kAssetMaterial, row.columns[1]);
    else if (type == "xmodel")
        auditXModelRow(root, row, audit);
    else if (type == "col_map_sp" || type == "col_map_mp")
        auditBspRow(root, row, audit);
    else if (type == "impactfx")
        auditImpactFxRow(root, row, audit);
    else if (type == "fx")
        auditFxRow(root, row, audit);
    else if (type == "menufile")
        auditMenuFileRow(root, row, audit);
    else if (type == "weapon")
        auditWeaponRow(root, row, audit);
    else if (type == "mptype" && row.columns.size() >= 2)
        addDiscovered(audit, kAssetMpType, row.columns[1]);
    else if (type == "sound")
        auditSoundRow(root, row, audit);
    else if (type == "ui_map" && row.columns.size() >= 2)
        addNote(audit, "ui_map source", row.columns[1]);
}

ZoneAudit buildAudit(const fs::path& root, const ZoneGraph& graph)
{
    ZoneAudit audit;
    for (const auto& row : graph.rows)
        auditRow(root, row, audit);
    auditMaterialDependencies(root, audit);
    std::sort(audit.missingSources.begin(), audit.missingSources.end());
    audit.missingSources.erase(std::unique(audit.missingSources.begin(), audit.missingSources.end()), audit.missingSources.end());
    return audit;
}

std::map<uint32_t, uint32_t> loadFixtureCounts(const fs::path& root, const std::string& language, const std::string& zone)
{
    const fs::path fixture = root / "zone" / language / (zone + ".ff");
    if (!fs::exists(fixture))
        return {};
    return parseInfo(readFile(fixture)).assetTypeCounts;
}

void printSourceRows(const ZoneAudit& audit)
{
    std::cout << "  source rows:\n";
    for (const auto& [type, count] : audit.sourceRows)
        std::cout << "    " << std::left << std::setw(24) << type << std::right << ' ' << count << "\n";
}

void printDiscoveredCounts(const ZoneAudit& audit, const std::map<uint32_t, uint32_t>& fixtureCounts)
{
    std::set<uint32_t> types;
    for (const auto& [type, names] : audit.discovered)
        types.insert(type);
    for (const auto& [type, count] : fixtureCounts)
        types.insert(type);

    std::cout << "  discovered source dependencies vs fixture assets:\n";
    std::cout << "    " << std::left << std::setw(4) << "id" << std::setw(18) << "type"
              << std::right << std::setw(12) << "source" << std::setw(12) << "fixture" << "\n";
    for (uint32_t type : types)
    {
        const auto sIt = audit.discovered.find(type);
        const uint32_t sourceCount = sIt == audit.discovered.end() ? 0u : static_cast<uint32_t>(sIt->second.size());
        const auto fIt = fixtureCounts.find(type);
        const uint32_t fixtureCount = fIt == fixtureCounts.end() ? 0u : fIt->second;
        std::cout << "    " << std::left << std::setw(4) << type << std::setw(18) << assetTypeName(type)
                  << std::right << std::setw(12) << sourceCount << std::setw(12) << fixtureCount << "\n";
    }
}

void printSamples(const ZoneAudit& audit)
{
    for (const auto& [type, names] : audit.discovered)
    {
        if (names.empty())
            continue;
        std::cout << "  sample " << assetTypeName(type) << ':';
        uint32_t printed = 0;
        for (const auto& name : names)
        {
            if (printed++ >= 8)
                break;
            std::cout << " [" << name << "]";
        }
        std::cout << "\n";
    }
    for (const auto& [key, values] : audit.notes)
    {
        std::cout << "  " << key << ':';
        uint32_t printed = 0;
        for (const auto& value : values)
        {
            if (printed++ >= 8)
                break;
            std::cout << " [" << value << "]";
        }
        std::cout << "\n";
    }
    if (!audit.missingSources.empty())
    {
        std::cout << "  missing source samples:";
        for (size_t i = 0; i < std::min<size_t>(audit.missingSources.size(), 12); ++i)
            std::cout << " [" << audit.missingSources[i] << "]";
        if (audit.missingSources.size() > 12)
            std::cout << " ... total=" << audit.missingSources.size();
        std::cout << "\n";
    }
}

} // namespace

void printZoneAssetAudit(const fs::path& root, const std::string& zone, const std::string& language)
{
    const auto graph = loadZoneGraph(root, zone);
    const auto audit = buildAudit(root, graph);
    const auto fixtureCounts = loadFixtureCounts(root, language, zone);

    std::cout << "zone asset audit: " << zone << "\n";
    std::cout << "  language: " << language << "\n";
    std::cout << "  rows after includes: " << graph.rows.size() << "\n";
    printSourceRows(audit);
    if (fixtureCounts.empty())
        std::cout << "  fixture: not present\n";
    printDiscoveredCounts(audit, fixtureCounts);
    printSamples(audit);
}

} // namespace iw3
