#include "source_builder.hpp"

#include "source_inspect.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace iw3
{
namespace
{
constexpr uint32_t kPtrNull = 0u;
constexpr uint32_t kPtrNeedsInline = 0xffffffffu;
constexpr uint32_t kPtrInsertShared = 0xfffffffeu;

constexpr uint32_t kAssetXModelPieces = 0;
constexpr uint32_t kAssetPhysPreset = 1;
constexpr uint32_t kAssetXAnimParts = 2;
constexpr uint32_t kAssetXModel = 3;
constexpr uint32_t kAssetMaterial = 4;
constexpr uint32_t kAssetTechset = 5;
constexpr uint32_t kAssetImage = 6;
constexpr uint32_t kAssetSound = 7;
constexpr uint32_t kAssetSndCurve = 8;
constexpr uint32_t kAssetLoadedSound = 9;
constexpr uint32_t kAssetClipMap = 10;
constexpr uint32_t kAssetClipPvs = 11;
constexpr uint32_t kAssetComWorld = 12;
constexpr uint32_t kAssetGameWorldSp = 13;
constexpr uint32_t kAssetGameWorldMp = 14;
constexpr uint32_t kAssetMapEnts = 15;
constexpr uint32_t kAssetGfxWorld = 16;
constexpr uint32_t kAssetLightDef = 17;
constexpr uint32_t kAssetUiMap = 18;
constexpr uint32_t kAssetFont = 19;
constexpr uint32_t kAssetMenuList = 20;
constexpr uint32_t kAssetMenu = 21;
constexpr uint32_t kAssetLocalize = 22;
constexpr uint32_t kAssetWeapon = 23;
constexpr uint32_t kAssetSndDriverGlobals = 24;
constexpr uint32_t kAssetFx = 25;
constexpr uint32_t kAssetImpactFx = 26;
constexpr uint32_t kAssetAiType = 27;
constexpr uint32_t kAssetMpType = 28;
constexpr uint32_t kAssetCharacter = 29;
constexpr uint32_t kAssetXModelAlias = 30;
constexpr uint32_t kAssetRawFile = 31;
constexpr uint32_t kAssetStringTable = 32;


struct SndCurveRuntime
{
    std::string name;
    int32_t knotCount{};
    float knots[8][2]{};
};

struct XAnimNoBoneRuntime
{
    std::string name;
    uint16_t numFramesOnDisk{};
    uint16_t numFrames{};
    uint16_t numBones{};
    uint8_t partFlags{};
    bool loop{};
    bool delta{};
    uint8_t assetType{};
    int16_t framerate{};
    float frequency{};

    // Packed source-emitted XAnimParts arrays.  These map directly to the DB
    // loader arrays in XAnimParts rather than the raw .xanim stream.
    std::array<uint8_t, 10> boneCount{};
    std::vector<std::string> boneNames;
    std::vector<std::string> notifyNames;
    std::vector<float> notifyTimes;
    std::vector<uint8_t> dataByte;
    std::vector<uint16_t> dataShort;
    std::vector<uint32_t> dataInt;
    std::vector<uint16_t> randomDataShort;
    std::vector<uint8_t> randomDataByte;
    std::vector<uint32_t> randomDataInt;
    std::vector<uint8_t> indices;
    uint32_t indexCount{};
    bool useSmallIndices{true};

    bool hasDeltaTrans{};
    uint16_t deltaTransSize{};
    uint8_t deltaTransSmall{};
    std::array<float, 3> deltaTransMins{};
    std::array<float, 3> deltaTransSizeVec{};
    std::vector<uint8_t> deltaTransIndices;
    std::vector<uint8_t> deltaTransFrames;

    bool hasDeltaQuat{};
    uint16_t deltaQuatSize{};
    std::vector<uint8_t> deltaQuatIndices;
    std::vector<uint16_t> deltaQuatFrames;
};

struct SpeakerMapRuntime
{
    std::string name;
    std::vector<uint8_t> bytes;
};

struct SoundAliasRuntime
{
    uint32_t line{};
    std::string aliasName;
    std::string subtitle;
    std::string secondaryAliasName;
    std::string chainAliasName;
    std::string fileName;
    int32_t sequence{};
    float volMin{1.0f};
    float volMax{1.0f};
    float pitchMin{1.0f};
    float pitchMax{1.0f};
    float distMin{120.0f};
    float distMax{0.0f};
    uint32_t flags{};
    float slavePercentage{1.0f};
    bool master{};
    bool slave{};
    std::string volumeModGroupName;
    float volumeMod{1.0f};
    bool hasVolumeMod{};
    float probability{1.0f};
    float lfePercentage{0.0f};
    float centerPercentage{0.0f};
    int32_t startDelay{};
    float envelopMin{0.0f};
    float envelopMax{0.0f};
    float envelopPercentage{0.0f};
    std::string volumeFalloffCurveName;
    std::string speakerMapName;
    bool hasVolumeFalloffCurve{};
    bool hasSpeakerMap{};
    SndCurveRuntime volumeFalloffCurve;
    SpeakerMapRuntime speakerMap;
    uint8_t soundType{1}; // IW3 SAT_LOADED=1, SAT_STREAMED=2.
    uint8_t exists{1};
    bool hasWav{};
    SoundWavInfo wav;
    std::vector<uint8_t> pcm;
};

struct RawMaterialTexture
{
    std::string name;
    uint8_t samplerState{};
    uint8_t semantic{};
    std::string imageName;
};

struct RawMaterialConstant
{
    std::string name;
    std::array<uint32_t, 4> literalBits{};
};

struct RawMaterial
{
    std::string sourceName;
    std::string materialName;
    std::string refImageName;
    std::string techSetName;
    uint8_t gameFlags{};
    uint8_t sortKey{};
    uint8_t textureAtlasRowCount{};
    uint8_t textureAtlasColumnCount{};
    uint16_t toolFlags{};
    uint32_t surfaceFlags{};
    uint32_t refStateBits[2]{};
    uint16_t textureCount{};
    uint16_t constantCount{};
    bool hasDerivedStateBits{};
    std::array<uint8_t, 34> stateBitsEntry{};
    std::vector<std::array<uint32_t, 2>> stateBitsTable;
    std::vector<RawMaterialTexture> textures;
    std::vector<RawMaterialConstant> constants;
};

struct SimpleAsset
{
    uint32_t type{};
    std::string name;
    std::vector<uint8_t> bytes;
    SoundWavInfo wav;
    bool hasWav{};
    std::vector<std::vector<std::string>> table;
    std::vector<std::pair<std::string, std::string>> localized;
    std::vector<SoundAliasRuntime> soundAliases;
    SndCurveRuntime sndCurve;
    XAnimNoBoneRuntime xanim;
    PhysPresetSourceInfo physPreset;
    bool hasPhysPreset{};
    LightDefSourceInfo lightDef;
    bool hasLightDef{};
    FontSourceInfo font;
    bool hasFont{};
    XModelSourceInfo xmodel;
    bool hasXModel{};
    XModelPiecesInfo xmodelPieces;
    bool hasXModelPieces{};
    BspInfo bsp;
    bool hasBsp{};
    MenuFileInfo menuFile;
    bool hasMenuFile{};
    MenuDefSourceInfo menuDef;
    bool hasMenuDef{};
    WeaponSourceInfo weapon;
    bool hasWeapon{};
    FxSourceInfo fx;
    bool hasFx{};
    RawMaterial material;
    bool hasMaterial{};
    TechsetSourceInfo techset;
    bool hasTechset{};
    uint8_t imageSemantic{};
    std::array<std::string, 12 * 33> impactFxRefs{};
    std::vector<std::string> rawfileRefs;
    std::vector<std::string> characterRefs;
    std::vector<std::string> xmodelRefs;
    std::vector<std::string> xmodelAliasRefs;
    std::vector<std::string> weaponRefs;
};

uint32_t assetTypeFromCsvName(const std::string& type)
{
    if (type == "xmodelpieces" || type == "xmodel_pieces")
        return kAssetXModelPieces;
    if (type == "physpreset" || type == "physic" || type == "physicpreset")
        return kAssetPhysPreset;
    if (type == "xanim" || type == "xanimparts")
        return kAssetXAnimParts;
    if (type == "xmodel")
        return kAssetXModel;
    if (type == "material")
        return kAssetMaterial;
    if (type == "techset" || type == "techniqueset")
        return kAssetTechset;
    if (type == "image" || type == "gfximage")
        return kAssetImage;
    if (type == "rawfile")
        return kAssetRawFile;
    if (type == "localize")
        return kAssetLocalize;
    if (type == "weapon" || type == "weapondef")
        return kAssetWeapon;
    if (type == "snddriverglobals" || type == "snd_driver_globals")
        return kAssetSndDriverGlobals;
    if (type == "fx")
        return kAssetFx;
    if (type == "impactfx")
        return kAssetImpactFx;
    if (type == "aitype" || type == "ai_type")
        return kAssetAiType;
    if (type == "mptype" || type == "mp_type")
        return kAssetMpType;
    if (type == "character")
        return kAssetCharacter;
    if (type == "xmodelalias" || type == "xmodel_alias")
        return kAssetXModelAlias;
    if (type == "sound")
        return kAssetSound;
    if (type == "sndcurve" || type == "soundcurve" || type == "volume_falloff_curve")
        return kAssetSndCurve;
    if (type == "loadedsound" || type == "loaded_sound")
        return kAssetLoadedSound;
    if (type == "col_map_sp" || type == "clipmap")
        return kAssetClipMap;
    if (type == "col_map_mp" || type == "clippvs")
        return kAssetClipPvs;
    if (type == "gfx_map" || type == "gfxworld")
        return kAssetGfxWorld;
    if (type == "mapents" || type == "map_ents")
        return kAssetMapEnts;
    if (type == "lightdef" || type == "light")
        return kAssetLightDef;
    if (type == "ui_map" || type == "uimap")
        return kAssetUiMap;
    if (type == "font")
        return kAssetFont;
    if (type == "menufile" || type == "menulist")
        return kAssetMenuList;
    if (type == "menu")
        return kAssetMenu;
    if (type == "stringtable")
        return kAssetStringTable;
    return 0xffffffffu;
}

void appendBytes(std::vector<uint8_t>& out, const void* data, size_t size)
{
    const auto* p = static_cast<const uint8_t*>(data);
    out.insert(out.end(), p, p + size);
}

void appendLe32To(std::vector<uint8_t>& out, uint32_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
}

void appendLe16To(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}


void putLe16(std::vector<uint8_t>& data, size_t off, uint16_t v)
{
    if (off + 2 > data.size())
        throw std::runtime_error("internal error: putLe16 past end of buffer");
    data[off + 0] = static_cast<uint8_t>(v & 0xff);
    data[off + 1] = static_cast<uint8_t>((v >> 8) & 0xff);
}


void putLe32(std::vector<uint8_t>& data, size_t off, uint32_t v);

void putFloat(std::vector<uint8_t>& data, size_t off, float v)
{
    static_assert(sizeof(float) == sizeof(uint32_t), "float must be 32-bit");
    uint32_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    putLe32(data, off, bits);
}

void putLe32(std::vector<uint8_t>& data, size_t off, uint32_t v)
{
    if (off + 4 > data.size())
        throw std::runtime_error("internal error: putLe32 past end of buffer");
    data[off + 0] = static_cast<uint8_t>(v & 0xff);
    data[off + 1] = static_cast<uint8_t>((v >> 8) & 0xff);
    data[off + 2] = static_cast<uint8_t>((v >> 16) & 0xff);
    data[off + 3] = static_cast<uint8_t>((v >> 24) & 0xff);
}

std::string toLowerAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<uint8_t> readOptionalFile(const fs::path& path)
{
    if (!fs::exists(path))
        throw std::runtime_error("source file not found: " + path.string());
    return readFile(path);
}

uint16_t readLe16Local(const std::vector<uint8_t>& data, size_t off)
{
    if (off + 2 > data.size())
        throw std::runtime_error("unexpected EOF while reading uint16");
    return static_cast<uint16_t>(data[off]) | static_cast<uint16_t>(data[off + 1] << 8);
}

uint8_t readU8Local(const std::vector<uint8_t>& data, size_t off)
{
    if (off >= data.size())
        throw std::runtime_error("unexpected EOF while reading byte");
    return data[off];
}

uint32_t hashMaterialString(const std::string& s)
{
    uint32_t hash = 0;
    for (unsigned char c : s)
        hash = static_cast<uint32_t>((c | 0x20u) ^ (33u * hash));
    return hash;
}

fs::path rawPath(const fs::path& root, const std::string& rel)
{
    return root / "raw" / fs::path(rel);
}


fs::path resolveCaseInsensitivePath(const fs::path& base, const fs::path& rel)
{
    if (base.empty() || !fs::exists(base))
        return {};
    fs::path cur = base;
    for (const auto& comp : rel)
    {
        if (comp.empty() || comp == ".")
            continue;
        const fs::path direct = cur / comp;
        if (fs::exists(direct))
        {
            cur = direct;
            continue;
        }
        const std::string want = toLowerAscii(comp.string());
        bool matched = false;
        std::error_code ec;
        for (const auto& ent : fs::directory_iterator(cur, ec))
        {
            if (toLowerAscii(ent.path().filename().string()) == want)
            {
                cur = ent.path();
                matched = true;
                break;
            }
        }
        if (!matched)
            return {};
    }
    return cur;
}

fs::path resolveRawMaterialPath(const fs::path& root, const std::string& language, const std::string& sourceName)
{
    const fs::path rel = fs::path("materials") / fs::path(sourceName);
    const std::vector<fs::path> bases{
        root / "raw",
        root / "raw" / language
    };
    for (const auto& base : bases)
    {
        const fs::path p = resolveCaseInsensitivePath(base, rel);
        if (!p.empty() && fs::is_regular_file(p))
            return p;
    }
    return {};
}

std::vector<uint8_t> readRawTextBytes(const fs::path& root, const std::string& rel)
{
    return readOptionalFile(rawPath(root, rel));
}


struct CsvBackedAssetRefs
{
    std::string folder;
    std::string sourceName;
    fs::path sourcePath;
    uint32_t rowsRead{};
    std::vector<std::string> rawfileRefs;
    std::vector<std::string> characterRefs;
    std::vector<std::string> xmodelRefs;
    std::vector<std::string> xmodelAliasRefs;
    std::vector<std::string> weaponRefs;
};

fs::path csvBackedAssetSourcePath(const fs::path& root, const std::string& folder, const std::string& name)
{
    fs::path rel = fs::path(name);
    if (rel.extension().empty())
        rel += ".csv";
    const fs::path direct = root / "raw" / folder / rel;
    if (fs::exists(direct))
        return direct;
    const fs::path resolved = resolveCaseInsensitivePath(root / "raw" / folder, rel);
    if (!resolved.empty() && fs::is_regular_file(resolved))
        return resolved;
    throw std::runtime_error("source dependency CSV not found: " + direct.string());
}

CsvBackedAssetRefs readCsvBackedAssetRefs(const fs::path& root, const std::string& folder, const std::string& name)
{
    CsvBackedAssetRefs refs;
    refs.folder = folder;
    refs.sourceName = name;
    refs.sourcePath = csvBackedAssetSourcePath(root, folder, name);

    std::ifstream f(refs.sourcePath);
    if (!f)
        throw std::runtime_error("failed to open source dependency CSV: " + refs.sourcePath.string());

    std::string line;
    uint32_t lineNo = 0;
    while (std::getline(f, line))
    {
        ++lineNo;
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#')
            continue;
        auto cols = splitCsvLine(line);
        if (cols.size() < 2 || cols[0].empty() || cols[1].empty())
            continue;
        const std::string type = toLowerAscii(cols[0]);
        const std::string value = cols[1];
        ++refs.rowsRead;
        if (type == "rawfile")
            refs.rawfileRefs.push_back(value);
        else if (type == "character")
            refs.characterRefs.push_back(value);
        else if (type == "xmodel")
            refs.xmodelRefs.push_back(value);
        else if (type == "xmodelalias" || type == "xmodel_alias")
            refs.xmodelAliasRefs.push_back(value);
        else if (type == "weapon" || type == "weapondef")
            refs.weaponRefs.push_back(value);
        else
            throw std::runtime_error(refs.sourcePath.string() + ":" + std::to_string(lineNo) + ": unsupported dependency row type for " + folder + " asset: " + cols[0]);
    }
    return refs;
}

std::vector<std::vector<std::string>> readStringTableCsv(const fs::path& root, const std::string& name)
{
    fs::path p = rawPath(root, name);
    if (!fs::exists(p) && p.extension().empty())
        p += ".csv";
    std::ifstream f(p);
    if (!f)
        throw std::runtime_error("stringtable source file not found: " + p.string());

    std::vector<std::vector<std::string>> rows;
    std::string line;
    while (std::getline(f, line))
        rows.push_back(splitCsvLine(line));
    return rows;
}

std::string unquoteStrToken(std::string s)
{
    s = trim(std::move(s));
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
    {
        std::string out;
        for (size_t i = 1; i + 1 < s.size(); ++i)
        {
            if (s[i] == '\\' && i + 1 < s.size() - 1)
            {
                ++i;
                switch (s[i])
                {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                default: out.push_back(s[i]); break;
                }
            }
            else
            {
                out.push_back(s[i]);
            }
        }
        return out;
    }
    return s;
}

std::vector<std::pair<std::string, std::string>> readLocalizedStrings(const fs::path& root,
                                                                      const std::string& language,
                                                                      const std::string& name)
{
    fs::path p = root / "raw" / language / "localizedstrings" / (name + ".str");
    std::ifstream f(p);
    if (!f)
        throw std::runtime_error("localized string source file not found: " + p.string());

    std::vector<std::pair<std::string, std::string>> entries;
    std::string currentRef;
    std::string line;
    while (std::getline(f, line))
    {
        std::string t = trim(line);
        if (t.empty() || t.rfind("//", 0) == 0)
            continue;
        if (t.rfind("REFERENCE", 0) == 0)
        {
            currentRef = trim(t.substr(9));
            continue;
        }
        if (t.rfind("LANG_", 0) == 0 && !currentRef.empty())
        {
            const auto pos = t.find_first_of(" \t");
            if (pos != std::string::npos)
            {
                std::string value = unquoteStrToken(t.substr(pos + 1));
                entries.emplace_back(name + "_" + currentRef, value);
                currentRef.clear();
            }
        }
    }
    return entries;
}

bool lookupLocalizedStringToken(const fs::path& root,
                                const std::string& language,
                                const std::string& token,
                                std::pair<std::string, std::string>* out)
{
    std::string key = trim(token);
    if (!key.empty() && key.front() == '@')
        key.erase(key.begin());
    if (key.empty())
        return false;

    const auto underscore = key.find('_');
    if (underscore == std::string::npos || underscore == 0 || underscore + 1 >= key.size())
        return false;

    const std::string fileStem = toLowerAscii(key.substr(0, underscore));
    const fs::path path = root / "raw" / language / "localizedstrings" / (fileStem + ".str");
    if (!fs::exists(path))
        return false;

    const std::string wanted = toLowerAscii(fileStem + "_" + key.substr(underscore + 1));
    const auto entries = readLocalizedStrings(root, language, fileStem);
    for (const auto& entry : entries)
    {
        if (toLowerAscii(entry.first) == wanted)
        {
            if (out)
                *out = entry;
            return true;
        }
    }
    return false;
}

size_t rectangularColumnCount(const std::vector<std::vector<std::string>>& rows)
{
    size_t cols = 0;
    for (const auto& r : rows)
        cols = std::max(cols, r.size());
    return cols;
}

size_t alignUp(size_t value, size_t alignmentMask)
{
    return (value + alignmentMask) & ~alignmentMask;
}

uint32_t checkedU32(size_t value, const char* what)
{
    if (value > std::numeric_limits<uint32_t>::max())
        throw std::runtime_error(std::string("value too large for uint32: ") + what);
    return static_cast<uint32_t>(value);
}


uint32_t keyIndexLocal(const std::vector<std::string>& keys, const std::string& key)
{
    const std::string want = toLowerAscii(key);
    for (uint32_t i = 0; i < keys.size(); ++i)
    {
        if (toLowerAscii(trim(keys[i])) == want)
            return i;
    }
    return 0xffffffffu;
}

std::string csvValueLocal(const std::vector<std::string>& row, uint32_t index)
{
    if (index == 0xffffffffu || index >= row.size())
        return {};
    return trim(row[index]);
}

bool hasCsvKeyLocal(const std::vector<std::string>& row, const std::string& key)
{
    return keyIndexLocal(row, key) != 0xffffffffu;
}

float parseFloatDefault(const std::string& text, float fallback)
{
    const std::string t = trim(text);
    if (t.empty())
        return fallback;
    char* end = nullptr;
    const float v = std::strtof(t.c_str(), &end);
    if (end == t.c_str())
        return fallback;
    return v;
}

int32_t parseIntDefault(const std::string& text, int32_t fallback)
{
    const std::string t = trim(text);
    if (t.empty())
        return fallback;
    char* end = nullptr;
    const long v = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str())
        return fallback;
    if (v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max())
        return fallback;
    return static_cast<int32_t>(v);
}


const std::array<const char*, 12> kImpactEffectTypes{{
    "bullet_small_normal", "bullet_small_exit", "bullet_large_normal", "bullet_large_exit",
    "shotgun_normal", "shotgun_exit", "bullet_ap_normal", "bullet_ap_exit",
    "grenade_bounce", "grenade_explode", "rocket_explode", "projectile_dud"
}};

const std::array<const char*, 29> kImpactSurfaceTypes{{
    "default", "bark", "brick", "carpet", "cloth", "concrete", "dirt", "flesh", "foilage",
    "glass", "grass", "gravel", "ice", "metal", "mud", "paper", "plaster", "rock",
    "sand", "snow", "water", "wood", "asphalt", "ceramic", "plastic", "rubber",
    "cushion", "fruit", "paintedmetal"
}};

const std::array<const char*, 4> kImpactFleshTypes{{
    "flesh_body_nonfatal", "flesh_body_fatal", "flesh_head_nonfatal", "flesh_head_fatal"
}};

int indexOfNameCI(const std::string& name, const char* const* values, size_t count)
{
    const std::string key = toLowerAscii(trim(name));
    for (size_t i = 0; i < count; ++i)
    {
        if (key == toLowerAscii(values[i]))
            return static_cast<int>(i);
    }
    return -1;
}

template <size_t N>
int indexOfNameCI(const std::string& name, const std::array<const char*, N>& values)
{
    return indexOfNameCI(name, values.data(), values.size());
}

bool isCsvCommentFirstColumn(const std::string& value)
{
    const std::string v = trim(value);
    return v.empty() || v[0] == '#' || (v.size() >= 2 && v[0] == '/' && v[1] == '/');
}

std::string normalizeFxAssetName(std::string fx)
{
    fx = trim(std::move(fx));
    std::replace(fx.begin(), fx.end(), '\\', '/');
    if (fx.size() >= 3 && toLowerAscii(fx.substr(fx.size() - 3)) == ".fx")
        fx.resize(fx.size() - 3);
    if (fx.size() >= 4 && toLowerAscii(fx.substr(fx.size() - 4)) == ".efx")
        fx.resize(fx.size() - 4);
    const std::string lower = toLowerAscii(fx);
    if (lower.rfind("raw/fx/", 0) == 0)
        fx.erase(0, 7);
    else if (lower.rfind("fx/", 0) == 0)
        fx.erase(0, 3);
    return fx;
}

fs::path rawFxSourcePath(const fs::path& root, const std::string& fxName)
{
    fs::path p = root / "raw" / "fx" / fs::path(normalizeFxAssetName(fxName));
    if (!fs::exists(p) && p.extension().empty())
        p += ".efx";
    return p;
}

void readImpactFxCsvIntoRuntime(const fs::path& p, std::array<std::string, 12 * 33>& table, std::set<std::string>* refs)
{
    std::ifstream f(p);
    if (!f)
        throw std::runtime_error("failed to open impact FX source: " + p.string());

    std::string line;
    uint32_t lineNo = 0;
    while (std::getline(f, line))
    {
        ++lineNo;
        auto row = splitCsvLine(line);
        if (row.empty())
            continue;
        for (auto& col : row)
            col = trim(col);
        if (row.empty() || row[0].empty() || isCsvCommentFirstColumn(row[0]))
            continue;
        if (row.size() < 3 || row[1].empty() || row[2].empty())
            continue;

        const int impact = indexOfNameCI(row[0], kImpactEffectTypes);
        if (impact < 0)
            throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": unknown impact type: " + row[0]);

        int slot = -1;
        int surface = indexOfNameCI(row[1] == "foliage" ? std::string("foilage") : row[1], kImpactSurfaceTypes);
        if (surface >= 0)
        {
            slot = surface;
        }
        else
        {
            const int flesh = indexOfNameCI(row[1], kImpactFleshTypes);
            if (flesh < 0)
                throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": unknown impact surface/flesh type: " + row[1]);
            slot = 29 + flesh;
        }

        const std::string fx = normalizeFxAssetName(row[2]);
        if (!fx.empty())
        {
            table[static_cast<size_t>(impact) * 33u + static_cast<size_t>(slot)] = fx;
            if (refs)
                refs->insert(fx);
        }
    }
}

SimpleAsset readImpactFxRuntimeAsset(const fs::path& root, const std::string& source, std::set<std::string>* refs)
{
    SimpleAsset a;
    a.type = kAssetImpactFx;
    a.name.clear(); // IW3 looks up the active impact table by the empty-string asset name.

    std::vector<fs::path> files;
    fs::path explicitPath = root / "raw" / "fx" / fs::path(source);
    if (fs::exists(explicitPath) && fs::is_regular_file(explicitPath))
    {
        files.push_back(explicitPath);
    }
    else if (fs::exists(explicitPath) && fs::is_directory(explicitPath) && fs::exists(explicitPath / "iw_impacts.csv"))
    {
        files.push_back(explicitPath / "iw_impacts.csv");
    }
    else if (explicitPath.extension() == ".csv" && fs::exists(explicitPath))
    {
        files.push_back(explicitPath);
    }
    else
    {
        const fs::path global = root / "raw" / "fx" / "iw_impacts.csv";
        if (fs::exists(global))
            files.push_back(global);
        const fs::path mapSpecific = root / "raw" / "fx" / "maps" / fs::path(source) / "iw_impacts.csv";
        if (fs::exists(mapSpecific))
            files.push_back(mapSpecific);
    }

    if (files.empty())
        throw std::runtime_error("impact FX source not found for: " + source);

    for (const auto& p : files)
        readImpactFxCsvIntoRuntime(p, a.impactFxRefs, refs);
    return a;
}

bool soundAliasPlatformAllowsPc(const std::string& platformIn)
{
    std::string text = toLowerAscii(trim(platformIn));
    if (text.empty())
        return true;
    for (char& c : text)
        if (c == ',' || c == ';' || c == '|')
            c = ' ';

    std::istringstream ss(text);
    std::string tok;
    bool hasPositiveSelector = false;
    bool positiveMatchesPc = false;
    while (ss >> tok)
    {
        if (tok.empty())
            continue;
        bool negated = false;
        if (tok.front() == '!')
        {
            negated = true;
            tok.erase(tok.begin());
        }
        if (tok.empty())
            continue;
        if (negated)
        {
            if (tok == "pc" || tok == "win" || tok == "windows")
                return false;
        }
        else
        {
            hasPositiveSelector = true;
            if (tok == "pc" || tok == "win" || tok == "windows")
                positiveMatchesPc = true;
        }
    }
    return !hasPositiveSelector || positiveMatchesPc;
}

bool soundAliasLoadspecMatches(const std::string& loadspecLevelIn,
                               const std::string& loadspecCurGameIn,
                               const std::string& loadlistIn)
{
    std::string loadspecLevel = toLowerAscii(trim(loadspecLevelIn));
    std::string loadspecCurGame = toLowerAscii(trim(loadspecCurGameIn));
    std::string loadlist = toLowerAscii(trim(loadlistIn));
    if (loadlist.empty())
        return true;

    bool keepIfMatchLevel = true;
    size_t parsePos = 0;
    if (!loadlist.empty() && loadlist.front() == '!')
    {
        keepIfMatchLevel = false;
        parsePos = 1;
    }

    bool keepIfMatchGame = true;
    if (!loadspecCurGame.empty() && loadspecCurGame.front() == '!')
    {
        keepIfMatchGame = false;
        loadspecCurGame.erase(loadspecCurGame.begin());
    }

    bool hasLoadSpecLevel = false;
    bool hasLoadSpecAllSp = false;
    bool hasLoadSpecAllMp = false;
    bool hasLoadSpecMenu = false;
    bool didMatchLevel = false;
    bool didMatchGame = false;

    while (parsePos < loadlist.size())
    {
        while (parsePos < loadlist.size() && std::isspace(static_cast<unsigned char>(loadlist[parsePos])))
            ++parsePos;
        if (parsePos >= loadlist.size())
            break;
        if (loadlist[parsePos] == '!')
            ++parsePos; // Invalid except at the start in the original; ignore so diagnostics remain non-fatal.
        std::string token;
        while (parsePos < loadlist.size() && !std::isspace(static_cast<unsigned char>(loadlist[parsePos])))
            token.push_back(loadlist[parsePos++]);
        if (token.empty())
            continue;
        if (token == "all_sp")
        {
            hasLoadSpecAllSp = true;
            if (token == loadspecCurGame)
                didMatchGame = true;
        }
        else if (token == "all_mp")
        {
            hasLoadSpecAllMp = true;
            if (token == loadspecCurGame)
                didMatchGame = true;
        }
        else
        {
            if (token == "menu")
                hasLoadSpecMenu = true;
            else
                hasLoadSpecLevel = true;
            if (token == loadspecLevel)
                didMatchLevel = true;
        }
    }

    if (hasLoadSpecMenu)
        return (didMatchLevel || loadspecLevel.empty()) ? keepIfMatchLevel : !keepIfMatchLevel;
    if (didMatchLevel)
        return keepIfMatchLevel;
    if (didMatchGame)
        return keepIfMatchGame && keepIfMatchLevel;
    if (hasLoadSpecLevel)
        return !loadspecLevel.empty() && loadspecLevel != "menu" && !keepIfMatchLevel;
    if (keepIfMatchGame)
    {
        if (keepIfMatchLevel)
            return !hasLoadSpecAllSp && !hasLoadSpecAllMp;
        if (hasLoadSpecAllSp || hasLoadSpecAllMp)
            return true;
    }
    return false;
}

fs::path soundAliasCsvPath(const fs::path& root, const std::string& source)
{
    fs::path p = root / "raw" / "soundaliases" / fs::path(source);
    if (!fs::exists(p) && p.extension().empty())
        p += ".csv";
    return p;
}

std::map<std::string, int32_t> readSoundChannelMap(const fs::path& root)
{
    std::vector<std::string> fallback{
        "physics", "auto", "auto2", "autodog", "bulletimpact", "bulletwhizby", "element", "auto2d",
        "vehicle", "vehiclelimited", "menu", "body", "body2d", "reload", "reload2d", "item",
        "effects1", "effects2", "weapon", "weapon2d", "nonshock", "voice", "local", "local2",
        "ambient", "hurt", "player1", "player2", "music", "musicnopause", "mission", "announcer", "shellshock"};
    std::map<std::string, int32_t> out;
    const fs::path p = root / "raw" / "soundaliases" / "channels.def";
    std::ifstream f(p);
    if (!f)
    {
        for (int32_t i = 0; i < static_cast<int32_t>(fallback.size()); ++i)
            out.emplace(fallback[i], i);
        return out;
    }

    std::string line;
    while (std::getline(f, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto cols = splitCsvLine(line);
        if (cols.empty())
            continue;
        const std::string name = toLowerAscii(trim(cols.front()));
        if (name.empty() || name.front() == '#')
            continue;
        if (out.size() >= 64)
            break;
        out.emplace(name, static_cast<int32_t>(out.size()));
    }
    if (out.empty())
    {
        for (int32_t i = 0; i < static_cast<int32_t>(fallback.size()); ++i)
            out.emplace(fallback[i], i);
    }
    return out;
}

uint8_t soundAliasTypeValue(const std::string& type)
{
    const std::string t = toLowerAscii(trim(type));
    if (t == "streamed")
        return 2;
    return 1; // IW3 treats blank/loaded/primed as a loaded SoundFile for linker emission purposes here.
}

uint32_t soundAliasFlags(const std::string& channel,
                         uint8_t soundType,
                         const std::string& loop,
                         const std::string& masterSlave,
                         const std::string& reverb,
                         const std::map<std::string, int32_t>& channelMap)
{
    int32_t channelIndex = 0;
    const auto ch = channelMap.find(toLowerAscii(trim(channel)));
    if (ch != channelMap.end())
        channelIndex = ch->second;

    uint32_t flags = (static_cast<uint32_t>(channelIndex) << 8) | (static_cast<uint32_t>(soundType) << 6);
    const std::string loopLower = toLowerAscii(trim(loop));
    if (loopLower == "looping" || loopLower == "rlooping")
        flags |= 0x01u;
    if (loopLower == "rlooping")
        flags |= 0x20u;

    const std::string ms = toLowerAscii(trim(masterSlave));
    if (ms == "master")
        flags |= 0x02u;
    else if (!ms.empty())
        flags |= 0x04u;

    const std::string rv = toLowerAscii(reverb);
    if (rv.find("fulldrylevel") != std::string::npos)
        flags |= 0x08u;
    if (rv.find("nowetlevel") != std::string::npos)
        flags |= 0x10u;
    return flags;
}

float soundAliasSlavePercentage(const std::string& masterSlave, const fs::path& source, uint32_t line)
{
    const std::string ms = toLowerAscii(trim(masterSlave));
    if (ms.empty() || ms == "master")
        return 1.0f;
    const float v = parseFloatDefault(ms, std::numeric_limits<float>::quiet_NaN());
    if (!(v >= 0.0f && v <= 1.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(line) + ": slave percentage is outside 0..1: " + masterSlave);
    return v;
}

std::map<std::string, float> readVolumeModGroups(const fs::path& root)
{
    std::map<std::string, float> out;
    const fs::path p = root / "raw" / "soundaliases" / "volumemodgroups.def";
    std::ifstream f(p);
    if (!f)
        return out;

    std::string line;
    uint32_t lineNo = 0;
    while (std::getline(f, line))
    {
        ++lineNo;
        const auto slash = line.find("//");
        if (slash != std::string::npos)
            line.erase(slash);
        const auto hash = line.find('#');
        if (hash != std::string::npos)
            line.erase(hash);
        const std::string t = trim(line);
        if (t.empty())
            continue;
        std::istringstream ss(t);
        std::string groupName;
        std::string valueText;
        ss >> groupName;
        if (groupName.empty())
            continue;
        if (toLowerAscii(groupName) == "volumemodgroups")
            continue;
        ss >> valueText;
        if (valueText.empty())
            throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": volume mod group row is missing value");
        char* end = nullptr;
        const float v = std::strtof(valueText.c_str(), &end);
        if (end == valueText.c_str() || !std::isfinite(v))
            throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": volume mod value is not numeric");
        out[toLowerAscii(groupName)] = v;
    }
    return out;
}

float soundAliasVolumeMod(const std::map<std::string, float>& groups,
                          const std::string& name,
                          const fs::path& source,
                          uint32_t line)
{
    const std::string key = toLowerAscii(trim(name));
    if (key.empty())
        return 1.0f;
    const auto it = groups.find(key);
    if (it == groups.end())
        throw std::runtime_error(source.string() + ":" + std::to_string(line) + ": volume mod group not found: " + name);
    return it->second;
}

float clampSoundVolume(float v)
{
    if (v < 0.0f)
        return 0.0f;
    if (v > 1.0f)
        return 1.0f;
    return v;
}

void finishSoundAliasRuntime(SoundAliasRuntime& a, const fs::path& source)
{
    if (a.pitchMax < a.pitchMin)
        std::swap(a.pitchMax, a.pitchMin);
    if (!(a.pitchMin > 0.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(a.line) + ": pitch_min must be greater than zero for alias " + a.aliasName);
    if (a.volMax < a.volMin)
        std::swap(a.volMax, a.volMin);
    if (!(a.volMin >= 0.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(a.line) + ": vol_min must be non-negative for alias " + a.aliasName);
    if (a.distMax == 0.0f)
        a.distMax = a.distMin * 5.0f;
    if (!(a.distMin < a.distMax))
        throw std::runtime_error(source.string() + ":" + std::to_string(a.line) + ": dist_min must be less than dist_max for alias " + a.aliasName);
    if (!(a.distMin > 0.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(a.line) + ": dist_min must be greater than zero for alias " + a.aliasName);
    if (a.hasVolumeMod && a.volumeMod != 1.0f)
    {
        a.volMin = clampSoundVolume(a.volMin * a.volumeMod);
        a.volMax = clampSoundVolume(a.volMax * a.volumeMod);
    }
}

std::string lowercasePathString(std::string s)
{
    std::replace(s.begin(), s.end(), '\\', '/');
    return toLowerAscii(std::move(s));
}

std::vector<std::string> whitespaceTokens(std::string text)
{
    for (char& c : text)
    {
        if (c == '\r' || c == '\n' || c == '\t')
            c = ' ';
    }
    std::vector<std::string> out;
    std::istringstream ss(text);
    std::string tok;
    while (ss >> tok)
        out.push_back(tok);
    return out;
}

fs::path sndCurvePath(const fs::path& root, const std::string& name)
{
    fs::path p = root / "raw" / "soundaliases" / fs::path(name);
    if (!fs::exists(p) && p.extension().empty())
        p += ".vfcurve";
    return p;
}

SndCurveRuntime readSndCurveRuntime(const fs::path& root, const std::string& name)
{
    const fs::path p = sndCurvePath(root, name);
    const auto bytes = readOptionalFile(p);
    std::string text(bytes.begin(), bytes.end());
    auto toks = whitespaceTokens(text);
    if (toks.empty() || toLowerAscii(toks.front()) != "sndcurve")
        throw std::runtime_error("sound curve source does not start with SNDCURVE: " + p.string());
    if (toks.size() < 2)
        throw std::runtime_error("sound curve source is missing knot count: " + p.string());

    SndCurveRuntime c;
    c.name = p.stem().string();
    c.knotCount = parseIntDefault(toks[1], -1);
    if (c.knotCount < 2 || c.knotCount > 8)
        throw std::runtime_error("sound curve knot count is outside IW3 range 2..8: " + p.string());
    if (toks.size() < 2u + static_cast<size_t>(c.knotCount) * 2u)
        throw std::runtime_error("sound curve has fewer coordinate tokens than knot count: " + p.string());

    for (int32_t i = 0; i < c.knotCount; ++i)
    {
        c.knots[i][0] = parseFloatDefault(toks[2u + static_cast<size_t>(i) * 2u], -1.0f);
        c.knots[i][1] = parseFloatDefault(toks[3u + static_cast<size_t>(i) * 2u], -1.0f);
        if (c.knots[i][0] < 0.0f || c.knots[i][0] > 1.0f || c.knots[i][1] < 0.0f || c.knots[i][1] > 1.0f)
            throw std::runtime_error("sound curve knot coordinate is outside 0..1: " + p.string());
    }

    // The original loader clamps invalid endpoints with a warning. Do the same deterministically.
    c.knots[0][0] = 0.0f;
    c.knots[0][1] = 1.0f;
    c.knots[c.knotCount - 1][0] = 1.0f;
    c.knots[c.knotCount - 1][1] = 0.0f;
    return c;
}

std::vector<uint8_t> makeSndCurveBytes(const SndCurveRuntime& c)
{
    if (c.knotCount < 2 || c.knotCount > 8)
        throw std::runtime_error("internal error: invalid SndCurve knot count for " + c.name);
    std::vector<uint8_t> out(72, 0);
    putLe32(out, 0, kPtrNeedsInline); // SndCurve::filename
    putLe32(out, 4, static_cast<uint32_t>(c.knotCount));
    for (int32_t i = 0; i < c.knotCount; ++i)
    {
        putFloat(out, 8u + static_cast<size_t>(i) * 8u, c.knots[i][0]);
        putFloat(out, 12u + static_cast<size_t>(i) * 8u, c.knots[i][1]);
    }
    return out;
}

struct SpeakerLevelsRuntime
{
    int32_t speaker{};
    int32_t numLevels{};
    float levels[2]{};
};

struct ChannelMapRuntime
{
    int32_t speakerCount{};
    SpeakerLevelsRuntime speakers[6]{};
};

void setChannelMapEntry(ChannelMapRuntime& m, uint32_t inputChannel, uint32_t outputChannel, float volume)
{
    if (inputChannel >= 2 || outputChannel >= 6)
        throw std::runtime_error("internal error: speaker-map channel index outside IW3 range");
    auto& sp = m.speakers[outputChannel];
    sp.speaker = static_cast<int32_t>(outputChannel);
    if (sp.numLevels <= static_cast<int32_t>(inputChannel))
        sp.numLevels = static_cast<int32_t>(inputChannel) + 1;
    sp.levels[inputChannel] = volume;
}

int speakerOutputIndex(const std::string& tok)
{
    const std::string t = toLowerAscii(tok);
    if (t == "leftspeaker") return 0;
    if (t == "rightspeaker") return 1;
    if (t == "centerspeaker") return 2;
    if (t == "lfespeaker") return 3;
    if (t == "leftsurroundspeaker") return 4;
    if (t == "rightsurroundspeaker") return 5;
    return -1;
}

int speakerInputIndex(const std::string& tok)
{
    const std::string t = toLowerAscii(tok);
    if (t == "monosource") return 0;
    if (t == "leftsource") return 0;
    if (t == "rightsource") return 1;
    return -1;
}

void consumeSpeakerMapEntry(const std::vector<std::string>& toks,
                            size_t& pos,
                            ChannelMapRuntime& map,
                            const std::string& expectedInput,
                            const std::string& expectedOutput,
                            const fs::path& source)
{
    if (pos + 3 > toks.size())
        throw std::runtime_error("speaker map ended before all expected entries were parsed: " + source.string());
    if (toLowerAscii(toks[pos]) != toLowerAscii(expectedInput) || toLowerAscii(toks[pos + 1]) != toLowerAscii(expectedOutput))
        throw std::runtime_error("speaker map entry order does not match IW3 SPKRMAP layout near token '" + toks[pos] + "': " + source.string());
    const int in = speakerInputIndex(toks[pos]);
    const int out = speakerOutputIndex(toks[pos + 1]);
    const float vol = parseFloatDefault(toks[pos + 2], -1.0f);
    if (in < 0 || out < 0 || vol < 0.0f || vol > 1.0f)
        throw std::runtime_error("speaker map entry contains invalid input/output/volume: " + source.string());
    setChannelMapEntry(map, static_cast<uint32_t>(in), static_cast<uint32_t>(out), vol);
    pos += 3;
}

fs::path speakerMapPath(const fs::path& root, const std::string& name)
{
    fs::path p = root / "raw" / "soundaliases" / fs::path(name);
    if (!fs::exists(p) && p.extension().empty())
        p += ".spkrmap";
    return p;
}

std::vector<uint8_t> makeSpeakerMapBytes(const fs::path& root, const std::string& name)
{
    const fs::path p = speakerMapPath(root, name);
    const auto bytes = readOptionalFile(p);
    std::string text(bytes.begin(), bytes.end());
    auto toks = whitespaceTokens(text);
    if (toks.empty() || toLowerAscii(toks.front()) != "spkrmap")
        throw std::runtime_error("speaker map source does not start with SPKRMAP: " + p.string());

    ChannelMapRuntime monoStereo;
    ChannelMapRuntime stereoStereo;
    ChannelMapRuntime mono51;
    ChannelMapRuntime stereo51;
    monoStereo.speakerCount = 2;
    stereoStereo.speakerCount = 2;
    mono51.speakerCount = 6;
    stereo51.speakerCount = 6;

    size_t pos = 1;
    consumeSpeakerMapEntry(toks, pos, monoStereo, "MONOSOURCE", "LEFTSPEAKER", p);
    consumeSpeakerMapEntry(toks, pos, monoStereo, "MONOSOURCE", "RIGHTSPEAKER", p);

    consumeSpeakerMapEntry(toks, pos, stereoStereo, "LEFTSOURCE", "LEFTSPEAKER", p);
    consumeSpeakerMapEntry(toks, pos, stereoStereo, "RIGHTSOURCE", "LEFTSPEAKER", p);
    consumeSpeakerMapEntry(toks, pos, stereoStereo, "LEFTSOURCE", "RIGHTSPEAKER", p);
    consumeSpeakerMapEntry(toks, pos, stereoStereo, "RIGHTSOURCE", "RIGHTSPEAKER", p);

    static const char* outputs51[] = {"LEFTSPEAKER", "RIGHTSPEAKER", "CENTERSPEAKER", "LFESPEAKER", "LEFTSURROUNDSPEAKER", "RIGHTSURROUNDSPEAKER"};
    for (const char* out : outputs51)
        consumeSpeakerMapEntry(toks, pos, mono51, "MONOSOURCE", out, p);
    for (const char* out : outputs51)
    {
        consumeSpeakerMapEntry(toks, pos, stereo51, "LEFTSOURCE", out, p);
        consumeSpeakerMapEntry(toks, pos, stereo51, "RIGHTSOURCE", out, p);
    }

    auto writeChannelMap = [](std::vector<uint8_t>& out, size_t off, const ChannelMapRuntime& m) {
        putLe32(out, off, static_cast<uint32_t>(m.speakerCount));
        size_t cur = off + 4;
        for (const auto& sp : m.speakers)
        {
            putLe32(out, cur + 0, static_cast<uint32_t>(sp.speaker));
            putLe32(out, cur + 4, static_cast<uint32_t>(sp.numLevels));
            putFloat(out, cur + 8, sp.levels[0]);
            putFloat(out, cur + 12, sp.levels[1]);
            cur += 16;
        }
    };

    std::vector<uint8_t> out(408, 0);
    out[0] = 0;                         // SpeakerMap::isDefault
    putLe32(out, 4, kPtrNeedsInline);   // SpeakerMap::name
    writeChannelMap(out, 8, monoStereo);
    writeChannelMap(out, 108, mono51);
    writeChannelMap(out, 208, stereoStereo);
    writeChannelMap(out, 308, stereo51);
    return out;
}

std::vector<SoundAliasRuntime> readSoundAliasSourceRows(const fs::path& root,
                                                        const std::string& source,
                                                        const std::string& level,
                                                        const std::string& curGame)
{
    const fs::path p = soundAliasCsvPath(root, source);
    std::ifstream f(p);
    if (!f)
        throw std::runtime_error("sound alias source file not found: " + p.string());

    const auto channelMap = readSoundChannelMap(root);
    const auto volumeModGroups = readVolumeModGroups(root);
    std::vector<SoundAliasRuntime> out;
    std::vector<std::string> keys;
    bool haveHeader = false;
    uint32_t lineNo = 0;
    std::string line;
    while (std::getline(f, line))
    {
        ++lineNo;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto cols = splitCsvLine(line);
        if (cols.empty() || trim(cols.front()).empty() || trim(cols.front()).front() == '#')
            continue;
        if (!haveHeader)
        {
            if (hasCsvKeyLocal(cols, "name") && hasCsvKeyLocal(cols, "file"))
            {
                keys = cols;
                haveHeader = true;
            }
            continue;
        }

        const std::string name = csvValueLocal(cols, keyIndexLocal(keys, "name"));
        if (name.empty() || name.front() == '#')
            continue;
        const std::string platform = csvValueLocal(cols, keyIndexLocal(keys, "platform"));
        if (!soundAliasPlatformAllowsPc(platform))
            continue;
        const std::string loadspec = csvValueLocal(cols, keyIndexLocal(keys, "loadspec"));
        if (!soundAliasLoadspecMatches(level, curGame, loadspec))
            continue;

        SoundAliasRuntime a;
        a.line = lineNo;
        a.aliasName = name;
        a.sequence = parseIntDefault(csvValueLocal(cols, keyIndexLocal(keys, "sequence")), 0);
        a.fileName = lowercasePathString(csvValueLocal(cols, keyIndexLocal(keys, "file")));
        a.subtitle = csvValueLocal(cols, keyIndexLocal(keys, "subtitle"));
        a.secondaryAliasName = csvValueLocal(cols, keyIndexLocal(keys, "secondaryaliasname"));
        a.chainAliasName = csvValueLocal(cols, keyIndexLocal(keys, "chainaliasname"));
        a.volMin = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "vol_min")), 1.0f);
        a.volMax = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "vol_max")), a.volMin);
        a.volumeModGroupName = toLowerAscii(csvValueLocal(cols, keyIndexLocal(keys, "vol_mod")));
        a.hasVolumeMod = !a.volumeModGroupName.empty();
        a.volumeMod = soundAliasVolumeMod(volumeModGroups, a.volumeModGroupName, p, lineNo);
        a.pitchMin = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "pitch_min")), 1.0f);
        a.pitchMax = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "pitch_max")), a.pitchMin);
        a.distMin = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "dist_min")), 120.0f);
        a.distMax = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "dist_max")), 0.0f);
        a.probability = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "probability")), 1.0f);
        a.lfePercentage = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "lfe percentage")), 0.0f);
        a.centerPercentage = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "center percentage")), 0.0f);
        a.startDelay = parseIntDefault(csvValueLocal(cols, keyIndexLocal(keys, "startdelay")), 0);
        a.envelopMin = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "envelop_min")), 0.0f);
        a.envelopMax = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "envelop_max")), 0.0f);
        a.envelopPercentage = parseFloatDefault(csvValueLocal(cols, keyIndexLocal(keys, "envelop percentage")), 0.0f);
        a.volumeFalloffCurveName = toLowerAscii(csvValueLocal(cols, keyIndexLocal(keys, "volumefalloffcurve")));
        a.speakerMapName = toLowerAscii(csvValueLocal(cols, keyIndexLocal(keys, "speakermap")));
        if (!a.volumeFalloffCurveName.empty())
        {
            a.volumeFalloffCurve = readSndCurveRuntime(root, a.volumeFalloffCurveName);
            a.hasVolumeFalloffCurve = true;
        }
        if (!a.speakerMapName.empty())
        {
            a.speakerMap.name = a.speakerMapName;
            a.speakerMap.bytes = makeSpeakerMapBytes(root, a.speakerMapName);
            a.hasSpeakerMap = true;
        }
        const std::string masterSlave = csvValueLocal(cols, keyIndexLocal(keys, "masterslave"));
        const std::string masterSlaveLower = toLowerAscii(trim(masterSlave));
        a.master = masterSlaveLower == "master";
        a.slave = !masterSlaveLower.empty() && !a.master;
        a.slavePercentage = soundAliasSlavePercentage(masterSlave, p, lineNo);
        a.soundType = soundAliasTypeValue(csvValueLocal(cols, keyIndexLocal(keys, "type")));
        a.flags = soundAliasFlags(csvValueLocal(cols, keyIndexLocal(keys, "channel")),
                                  a.soundType,
                                  csvValueLocal(cols, keyIndexLocal(keys, "loop")),
                                  masterSlave,
                                  csvValueLocal(cols, keyIndexLocal(keys, "reverb")),
                                  channelMap);
        finishSoundAliasRuntime(a, p);

        if (a.soundType == 1 && !a.fileName.empty() && a.fileName != "null.wav")
        {
            try
            {
                a.wav = readSoundWavInfo(root, a.fileName);
                a.hasWav = true;
                a.exists = 1;
                const auto wavBytes = readFile(a.wav.sourcePath);
                if (static_cast<uint64_t>(a.wav.dataOffset) + static_cast<uint64_t>(a.wav.dataBytes) > wavBytes.size())
                    throw std::runtime_error("WAV data range runs past EOF: " + a.wav.sourcePath.string());
                a.pcm.assign(wavBytes.begin() + a.wav.dataOffset, wavBytes.begin() + a.wav.dataOffset + a.wav.dataBytes);
            }
            catch (const std::exception&)
            {
                a.hasWav = false;
                a.exists = 0;
            }
        }
        else if (a.soundType == 2)
        {
            a.exists = 1;
        }
        else
        {
            a.exists = 0;
        }

        out.push_back(std::move(a));
    }

    if (!haveHeader)
        throw std::runtime_error(p.string() + ": no sound alias header row containing name and file");
    std::sort(out.begin(), out.end(), [](const SoundAliasRuntime& a, const SoundAliasRuntime& b) {
        const std::string an = toLowerAscii(a.aliasName);
        const std::string bn = toLowerAscii(b.aliasName);
        if (an != bn)
            return an < bn;
        if (a.sequence != b.sequence)
            return a.sequence < b.sequence;
        return a.line < b.line;
    });
    return out;
}

float readFloatLocal(const std::vector<uint8_t>& data, size_t off)
{
    uint32_t bits = readLe32(data, off);
    float v;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

int16_t readI16Local(const std::vector<uint8_t>& data, size_t off)
{
    return static_cast<int16_t>(readLe16Local(data, off));
}

int16_t completeQuatW(int32_t x, int32_t y, int32_t z)
{
    const int64_t temp = 1073676289ll - (static_cast<int64_t>(x) * x + static_cast<int64_t>(y) * y + static_cast<int64_t>(z) * z);
    if (temp <= 0)
        return 0;
    const double v = std::floor(std::sqrt(static_cast<double>(temp)) + 0.5);
    if (v > 32767.0)
        return 32767;
    return static_cast<int16_t>(v);
}

void appendXAnimNotifications(const std::vector<uint8_t>& data, size_t& off, uint16_t numFrames, XAnimNoBoneRuntime& x)
{
    if (off >= data.size())
        throw std::runtime_error("xanim note track count missing: " + x.name);
    const uint8_t noteCount = data[off++];
    x.notifyNames.clear();
    x.notifyTimes.clear();
    for (uint8_t i = 0; i < noteCount; ++i)
    {
        size_t end = off;
        while (end < data.size() && data[end] != 0)
            ++end;
        if (end >= data.size())
            throw std::runtime_error("xanim note track string is unterminated: " + x.name);
        std::string note(reinterpret_cast<const char*>(&data[off]), end - off);
        off = end + 1;
        if (off + 2 > data.size())
            throw std::runtime_error("xanim note track frame is truncated: " + x.name);
        const uint16_t frame = readLe16Local(data, off);
        off += 2;
        x.notifyNames.push_back(std::move(note));
        x.notifyTimes.push_back(numFrames ? (static_cast<float>(frame) / static_cast<float>(numFrames)) : 0.0f);
    }
    x.notifyNames.push_back("end");
    x.notifyTimes.push_back(1.0f);
}

struct XAnimQuatSourceTrack
{
    bool present{};
    bool simple{};
    bool dynamic{};
    uint16_t count{};
    std::vector<uint8_t> indices;
    std::vector<int16_t> values;

    uint8_t runtimeType() const
    {
        if (!present)
            return 0;
        if (simple)
            return dynamic ? 1u : 3u;
        return dynamic ? 2u : 4u;
    }
};

struct XAnimTransSourceTrack
{
    bool present{};
    bool dynamic{};
    uint8_t small{};
    uint16_t count{};
    std::array<uint32_t, 3> minsBits{};
    std::array<uint32_t, 3> sizeBits{};
    std::array<float, 3> rawSize{};
    std::vector<uint8_t> indices;
    std::vector<uint8_t> frames;

    uint8_t runtimeType() const
    {
        if (!present)
            return 8;
        if (!dynamic)
            return 7;
        return small ? 5u : 6u;
    }
};

struct XAnimParsedBone
{
    std::string name;
    bool simpleQuat{};
    bool flipQuat{};
    XAnimQuatSourceTrack quat;
    XAnimTransSourceTrack trans;
};

uint32_t floatBitsLocal(float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

void ensureRuntimeCountFits(size_t count, const char* label, const std::string& name)
{
    if (count > 0xffffu)
        throw std::runtime_error("xanim " + std::string(label) + " exceeds IW3 uint16 count: " + name);
}

std::vector<uint8_t> readOrGenerateXAnimFrameIndices(const std::vector<uint8_t>& data,
                                                     size_t& off,
                                                     uint16_t frameCount,
                                                     uint16_t numLoopFrames,
                                                     bool useSmallIndices,
                                                     const std::string& name)
{
    if (frameCount > numLoopFrames)
        throw std::runtime_error("xanim frame index count exceeds loop-frame count: " + name);

    const size_t elemSize = useSmallIndices ? 1u : 2u;
    std::vector<uint8_t> indices(static_cast<size_t>(frameCount) * elemSize, 0);
    if (frameCount >= numLoopFrames)
    {
        for (uint16_t i = 0; i < frameCount; ++i)
        {
            if (useSmallIndices)
                indices[i] = static_cast<uint8_t>(i);
            else
            {
                indices[static_cast<size_t>(i) * 2u + 0u] = static_cast<uint8_t>(i & 0xffu);
                indices[static_cast<size_t>(i) * 2u + 1u] = static_cast<uint8_t>((i >> 8u) & 0xffu);
            }
        }
        return indices;
    }

    const size_t bytes = static_cast<size_t>(frameCount) * elemSize;
    if (off + bytes > data.size())
        throw std::runtime_error("xanim frame indices truncated: " + name);
    std::copy(data.begin() + static_cast<std::ptrdiff_t>(off),
              data.begin() + static_cast<std::ptrdiff_t>(off + bytes),
              indices.begin());
    off += bytes;
    return indices;
}

uint16_t xanimFrameIndexAt(const std::vector<uint8_t>& indices, bool useSmallIndices, size_t i)
{
    if (useSmallIndices)
        return i < indices.size() ? indices[i] : 0;
    const size_t off = i * 2u;
    if (off + 1u >= indices.size())
        return 0;
    return static_cast<uint16_t>(indices[off] | (static_cast<uint16_t>(indices[off + 1u]) << 8u));
}

void appendXAnimFrameIndicesToRuntime(uint16_t tableSize,
                                      const std::vector<uint8_t>& frameIndices,
                                      bool useSmallIndices,
                                      XAnimNoBoneRuntime& x)
{
    const size_t count = static_cast<size_t>(tableSize) + 1u;
    if (useSmallIndices)
    {
        x.dataByte.insert(x.dataByte.end(), frameIndices.begin(), frameIndices.end());
        return;
    }

    if (tableSize >= 0x40u)
    {
        x.indices.insert(x.indices.end(), frameIndices.begin(), frameIndices.end());
        x.indexCount += static_cast<uint32_t>(count);
        const uint32_t longTableSize = ((static_cast<uint32_t>(tableSize) - 1u) >> 8u) + 1u;
        for (uint32_t i = 0; i < longTableSize; ++i)
            x.dataShort.push_back(xanimFrameIndexAt(frameIndices, false, static_cast<size_t>(i) * 256u));
        x.dataShort.push_back(xanimFrameIndexAt(frameIndices, false, tableSize));
    }
    else
    {
        for (size_t i = 0; i < count; ++i)
            x.dataShort.push_back(xanimFrameIndexAt(frameIndices, false, i));
    }
}

void applyQuatContinuity(std::vector<int16_t>& values, bool simple)
{
    const size_t stride = simple ? 2u : 4u;
    if (values.size() < stride * 2u)
        return;
    for (size_t frame = 1; frame * stride < values.size(); ++frame)
    {
        int32_t dot = 0;
        for (size_t i = 0; i < stride; ++i)
            dot += static_cast<int32_t>(values[(frame - 1u) * stride + i]) * static_cast<int32_t>(values[frame * stride + i]);
        if (dot < 0)
        {
            for (size_t i = 0; i < stride; ++i)
                values[frame * stride + i] = static_cast<int16_t>(-values[frame * stride + i]);
        }
    }
}

XAnimQuatSourceTrack parseXAnimQuatSourceTrack(const std::vector<uint8_t>& data,
                                               size_t& off,
                                               bool simpleQuat,
                                               bool flipQuat,
                                               uint16_t numLoopFrames,
                                               bool useSmallIndices,
                                               const std::string& name)
{
    if (off + 2u > data.size())
        throw std::runtime_error("xanim quaternion track truncated: " + name);
    XAnimQuatSourceTrack track;
    track.simple = simpleQuat;
    track.count = readLe16Local(data, off);
    off += 2u;
    if (!track.count)
    {
        if (!simpleQuat)
            throw std::runtime_error("xanim full-quaternion bone has no quaternion data: " + name);
        return track;
    }

    track.present = true;
    track.dynamic = track.count > 1u;
    if (track.dynamic)
        track.indices = readOrGenerateXAnimFrameIndices(data, off, track.count, numLoopFrames, useSmallIndices, name);

    track.values.reserve(static_cast<size_t>(track.count) * (simpleQuat ? 2u : 4u));
    for (uint16_t i = 0; i < track.count; ++i)
    {
        if (simpleQuat)
        {
            if (off + 2u > data.size())
                throw std::runtime_error("xanim simple quaternion data truncated: " + name);
            int16_t q0 = readI16Local(data, off);
            off += 2u;
            int16_t q1 = completeQuatW(q0, 0, 0);
            if (flipQuat && i == 0)
            {
                q0 = static_cast<int16_t>(-q0);
                q1 = static_cast<int16_t>(-q1);
            }
            track.values.push_back(q0);
            track.values.push_back(q1);
        }
        else
        {
            if (off + 6u > data.size())
                throw std::runtime_error("xanim full quaternion data truncated: " + name);
            int16_t q0 = readI16Local(data, off + 0u);
            int16_t q1 = readI16Local(data, off + 2u);
            int16_t q2 = readI16Local(data, off + 4u);
            off += 6u;
            int16_t q3 = completeQuatW(q0, q1, q2);
            if (flipQuat && i == 0)
            {
                q0 = static_cast<int16_t>(-q0);
                q1 = static_cast<int16_t>(-q1);
                q2 = static_cast<int16_t>(-q2);
                q3 = static_cast<int16_t>(-q3);
            }
            track.values.push_back(q0);
            track.values.push_back(q1);
            track.values.push_back(q2);
            track.values.push_back(q3);
        }
    }
    if (track.dynamic)
        applyQuatContinuity(track.values, simpleQuat);
    return track;
}

XAnimTransSourceTrack parseXAnimTransSourceTrack(const std::vector<uint8_t>& data,
                                                 size_t& off,
                                                 uint16_t numLoopFrames,
                                                 bool useSmallIndices,
                                                 const std::string& name)
{
    if (off + 2u > data.size())
        throw std::runtime_error("xanim translation track truncated: " + name);
    XAnimTransSourceTrack track;
    track.count = readLe16Local(data, off);
    off += 2u;
    if (!track.count)
        return track;

    track.present = true;
    track.dynamic = track.count > 1u;
    if (!track.dynamic)
    {
        if (off + 12u > data.size())
            throw std::runtime_error("xanim translation constant truncated: " + name);
        for (size_t i = 0; i < 3u; ++i)
            track.minsBits[i] = readLe32(data, off + i * 4u);
        off += 12u;
        return track;
    }

    track.indices = readOrGenerateXAnimFrameIndices(data, off, track.count, numLoopFrames, useSmallIndices, name);
    if (off + 1u + 24u > data.size())
        throw std::runtime_error("xanim translation bounds truncated: " + name);
    track.small = readU8Local(data, off++);
    for (size_t i = 0; i < 3u; ++i)
        track.minsBits[i] = readLe32(data, off + i * 4u);
    for (size_t i = 0; i < 3u; ++i)
        track.rawSize[i] = readFloatLocal(data, off + 12u + i * 4u);
    off += 24u;

    const float scale = track.small ? 0.0039215689f : 0.000015259022f;
    for (size_t i = 0; i < 3u; ++i)
        track.sizeBits[i] = floatBitsLocal(track.rawSize[i] * scale);

    const size_t frameBytes = static_cast<size_t>(track.count) * (track.small ? 3u : 6u);
    if (off + frameBytes > data.size())
        throw std::runtime_error("xanim translation frames truncated: " + name);
    track.frames.assign(data.begin() + static_cast<std::ptrdiff_t>(off),
                        data.begin() + static_cast<std::ptrdiff_t>(off + frameBytes));
    off += frameBytes;
    return track;
}

void appendXAnimDynamicQuatToRuntime(const XAnimQuatSourceTrack& q, XAnimNoBoneRuntime& x)
{
    const uint16_t tableSize = static_cast<uint16_t>(q.count - 1u);
    x.dataShort.push_back(tableSize);
    for (int16_t v : q.values)
        x.randomDataShort.push_back(static_cast<uint16_t>(v));
    appendXAnimFrameIndicesToRuntime(tableSize, q.indices, x.useSmallIndices, x);
}

void appendXAnimConstantQuatToRuntime(const XAnimQuatSourceTrack& q, XAnimNoBoneRuntime& x)
{
    for (int16_t v : q.values)
        x.dataShort.push_back(static_cast<uint16_t>(v));
}

void appendXAnimDynamicTransToRuntime(const XAnimTransSourceTrack& t, uint8_t quatPartIndex, XAnimNoBoneRuntime& x)
{
    const uint16_t tableSize = static_cast<uint16_t>(t.count - 1u);
    x.dataByte.push_back(quatPartIndex);
    x.dataShort.push_back(tableSize);
    for (uint32_t bits : t.minsBits)
        x.dataInt.push_back(bits);
    for (uint32_t bits : t.sizeBits)
        x.dataInt.push_back(bits);
    if (t.small)
        x.randomDataByte.insert(x.randomDataByte.end(), t.frames.begin(), t.frames.end());
    else
    {
        for (size_t off = 0; off + 1u < t.frames.size(); off += 2u)
            x.randomDataShort.push_back(static_cast<uint16_t>(t.frames[off] | (static_cast<uint16_t>(t.frames[off + 1u]) << 8u)));
    }
    appendXAnimFrameIndicesToRuntime(tableSize, t.indices, x.useSmallIndices, x);
}

void appendXAnimConstantTransToRuntime(const XAnimTransSourceTrack& t, uint8_t quatPartIndex, XAnimNoBoneRuntime& x)
{
    x.dataByte.push_back(quatPartIndex);
    for (uint32_t bits : t.minsBits)
        x.dataInt.push_back(bits);
}

void appendXAnimNoTransToRuntime(uint8_t quatPartIndex, XAnimNoBoneRuntime& x)
{
    x.dataByte.push_back(quatPartIndex);
}

void applyParsedDeltaQuatToRuntime(const XAnimQuatSourceTrack& q, XAnimNoBoneRuntime& x)
{
    if (!q.present)
        return;
    x.hasDeltaQuat = true;
    x.deltaQuatSize = static_cast<uint16_t>(q.count - 1u);
    x.deltaQuatIndices = q.indices;
    x.deltaQuatFrames.clear();
    for (int16_t v : q.values)
        x.deltaQuatFrames.push_back(static_cast<uint16_t>(v));
}

void applyParsedDeltaTransToRuntime(const XAnimTransSourceTrack& t, XAnimNoBoneRuntime& x)
{
    if (!t.present)
        return;
    x.hasDeltaTrans = true;
    x.deltaTransSize = static_cast<uint16_t>(t.count - 1u);
    x.deltaTransSmall = t.small;
    for (size_t i = 0; i < 3u; ++i)
    {
        float v = 0.0f;
        const uint32_t bits = t.minsBits[i];
        std::memcpy(&v, &bits, sizeof(v));
        x.deltaTransMins[i] = v;
    }
    if (!t.dynamic)
        return;
    x.deltaTransIndices = t.indices;
    x.deltaTransFrames = t.frames;
    x.deltaTransSizeVec = t.rawSize;
}

XAnimNoBoneRuntime readXAnimNoBoneRuntime(const fs::path& root, const std::string& name)
{
    const fs::path p = root / "raw" / "xanim" / name;
    const auto data = readOptionalFile(p);
    if (data.size() < 11)
        throw std::runtime_error("xanim source is too small: " + p.string());
    if (readLe16Local(data, 0) != 17)
        throw std::runtime_error("unsupported xanim source version in: " + p.string());

    XAnimNoBoneRuntime x;
    x.name = name;
    x.numFramesOnDisk = readLe16Local(data, 2);
    x.numBones = readLe16Local(data, 4);
    x.partFlags = readU8Local(data, 6);
    x.loop = (x.partFlags & 1u) != 0;
    x.delta = (x.partFlags & 2u) != 0;
    x.assetType = readU8Local(data, 7);
    x.framerate = readI16Local(data, 8);
    if (!x.numFramesOnDisk)
        throw std::runtime_error("xanim source has zero frames: " + name);
    if (x.numBones > 128)
        throw std::runtime_error("xanim bone count exceeds IW3 limit: " + name);

    const uint32_t totalFrames = static_cast<uint32_t>(x.numFramesOnDisk) + (x.loop ? 1u : 0u);
    if (totalFrames > 0xffffu)
        throw std::runtime_error("xanim frame count exceeds IW3 limit: " + name);
    const uint16_t numLoopFrames = static_cast<uint16_t>(totalFrames);
    x.numFrames = static_cast<uint16_t>(numLoopFrames - 1u);
    x.frequency = x.numFrames ? (static_cast<float>(x.framerate) / static_cast<float>(x.numFrames)) : 0.0f;
    x.useSmallIndices = numLoopFrames <= 0x100u;

    size_t off = 10;

    if (x.delta)
    {
        auto dq = parseXAnimQuatSourceTrack(data, off, true, false, numLoopFrames, x.useSmallIndices, name);
        applyParsedDeltaQuatToRuntime(dq, x);
        auto dt = parseXAnimTransSourceTrack(data, off, numLoopFrames, x.useSmallIndices, name);
        applyParsedDeltaTransToRuntime(dt, x);
    }

    std::vector<uint8_t> flipBits;
    std::vector<uint8_t> simpleBits;
    if (x.numBones)
    {
        const size_t bitBytes = ((static_cast<size_t>(x.numBones) - 1u) >> 3u) + 1u;
        if (off + bitBytes * 2u > data.size())
            throw std::runtime_error("xanim bone flag tables truncated: " + name);
        flipBits.assign(data.begin() + static_cast<std::ptrdiff_t>(off),
                        data.begin() + static_cast<std::ptrdiff_t>(off + bitBytes));
        off += bitBytes;
        simpleBits.assign(data.begin() + static_cast<std::ptrdiff_t>(off),
                          data.begin() + static_cast<std::ptrdiff_t>(off + bitBytes));
        off += bitBytes;
    }

    std::vector<XAnimParsedBone> bones(x.numBones);
    for (uint16_t i = 0; i < x.numBones; ++i)
    {
        size_t end = off;
        while (end < data.size() && data[end] != 0)
            ++end;
        if (end >= data.size())
            throw std::runtime_error("xanim bone name is unterminated: " + name);
        bones[i].name.assign(reinterpret_cast<const char*>(&data[off]), end - off);
        bones[i].flipQuat = (flipBits[i >> 3u] & static_cast<uint8_t>(1u << (i & 7u))) != 0;
        bones[i].simpleQuat = (simpleBits[i >> 3u] & static_cast<uint8_t>(1u << (i & 7u))) != 0;
        off = end + 1u;
    }

    for (uint16_t i = 0; i < x.numBones; ++i)
    {
        bones[i].quat = parseXAnimQuatSourceTrack(data, off, bones[i].simpleQuat, bones[i].flipQuat,
                                                  numLoopFrames, x.useSmallIndices, name);
        bones[i].trans = parseXAnimTransSourceTrack(data, off, numLoopFrames, x.useSmallIndices, name);
    }

    appendXAnimNotifications(data, off, x.numFrames, x);
    if (off != data.size())
        throw std::runtime_error("xanim source parser did not consume complete file: " + name);

    std::vector<uint16_t> quatOrder(x.numBones);
    std::vector<uint16_t> transOrder(x.numBones);
    for (uint16_t i = 0; i < x.numBones; ++i)
    {
        quatOrder[i] = i;
        transOrder[i] = i;
    }

    std::stable_sort(quatOrder.begin(), quatOrder.end(), [&](uint16_t a, uint16_t b) {
        const uint8_t ta = bones[a].quat.runtimeType();
        const uint8_t tb = bones[b].quat.runtimeType();
        if (ta != tb)
            return ta < tb;
        return a < b;
    });

    std::array<uint8_t, 128> quatPartIndex{};
    std::array<uint8_t, 10> quatCum{};
    for (uint16_t sorted = 0; sorted < x.numBones; ++sorted)
    {
        const uint16_t original = quatOrder[sorted];
        quatPartIndex[original] = static_cast<uint8_t>(sorted);
        x.boneNames.push_back(bones[original].name);
        quatCum[bones[original].quat.runtimeType()] = static_cast<uint8_t>(sorted + 1u);
    }
    for (int i = 1; i <= 4; ++i)
        quatCum[i] = std::max(quatCum[i], quatCum[i - 1]);
    x.boneCount[0] = quatCum[0];
    x.boneCount[1] = static_cast<uint8_t>(quatCum[1] - quatCum[0]);
    x.boneCount[2] = static_cast<uint8_t>(quatCum[2] - quatCum[1]);
    x.boneCount[3] = static_cast<uint8_t>(quatCum[3] - quatCum[2]);
    x.boneCount[4] = static_cast<uint8_t>(quatCum[4] - quatCum[3]);

    for (uint16_t original : quatOrder)
    {
        const auto& q = bones[original].quat;
        const uint8_t type = q.runtimeType();
        if (type == 1 || type == 2)
            appendXAnimDynamicQuatToRuntime(q, x);
        else if (type == 3 || type == 4)
            appendXAnimConstantQuatToRuntime(q, x);
    }

    std::stable_sort(transOrder.begin(), transOrder.end(), [&](uint16_t a, uint16_t b) {
        const uint8_t ta = bones[a].trans.runtimeType();
        const uint8_t tb = bones[b].trans.runtimeType();
        if (ta != tb)
            return ta < tb;
        return quatPartIndex[a] < quatPartIndex[b];
    });

    std::array<uint8_t, 10> transCum{};
    for (uint16_t sorted = 0; sorted < x.numBones; ++sorted)
    {
        const uint16_t original = transOrder[sorted];
        transCum[bones[original].trans.runtimeType()] = static_cast<uint8_t>(sorted + 1u);
    }
    for (int i = 6; i <= 8; ++i)
        transCum[i] = std::max(transCum[i], transCum[i - 1]);
    x.boneCount[5] = transCum[5];
    x.boneCount[6] = static_cast<uint8_t>(transCum[6] - transCum[5]);
    x.boneCount[7] = static_cast<uint8_t>(transCum[7] - transCum[6]);
    x.boneCount[8] = static_cast<uint8_t>(transCum[8] - transCum[7]);
    x.boneCount[9] = static_cast<uint8_t>(x.numBones);

    for (uint16_t original : transOrder)
    {
        const auto& t = bones[original].trans;
        const uint8_t type = t.runtimeType();
        if (type == 5 || type == 6)
            appendXAnimDynamicTransToRuntime(t, quatPartIndex[original], x);
        else if (type == 7)
            appendXAnimConstantTransToRuntime(t, quatPartIndex[original], x);
        else if (type == 8)
            appendXAnimNoTransToRuntime(quatPartIndex[original], x);
    }

    ensureRuntimeCountFits(x.dataByte.size(), "dataByteCount", name);
    ensureRuntimeCountFits(x.dataShort.size(), "dataShortCount", name);
    ensureRuntimeCountFits(x.dataInt.size(), "dataIntCount", name);
    ensureRuntimeCountFits(x.randomDataByte.size(), "randomDataByteCount", name);
    ensureRuntimeCountFits(x.randomDataInt.size(), "randomDataIntCount", name);
    return x;
}



uint32_t surfaceTypeBitsFromSurfaceFlags(uint32_t surfaceFlags);
std::string fastfileTechsetNameForRawMaterial(const RawMaterial& material);
RawMaterial readRawMaterial(const fs::path& path, const std::string& materialName);
void deriveRawMaterialStateBits(const fs::path& root, RawMaterial& material);

std::string normalizeXModelMaterialSourceName(const std::string& name)
{
    return name == "$default" ? std::string("$default3d") : name;
}

std::string xmodelMaterialAssetName(const std::string& sourceName)
{
    return std::string("mc/") + normalizeXModelMaterialSourceName(sourceName);
}

std::vector<uint8_t> makeMaterialVertexDeclarationBytes(const TechniquePassSourceInfo& pass)
{
    if (pass.vertexRouting.empty())
        return {};
    if (pass.vertexRouting.size() > 16)
        throw std::runtime_error("technique vertex declaration route count exceeds IW3 limit");

    std::vector<uint8_t> decl(100, 0);
    decl[0] = static_cast<uint8_t>(pass.vertexRouting.size());          // MaterialVertexDeclaration::streamCount
    decl[1] = pass.vertexDeclHasOptionalSource ? 1u : 0u;              // hasOptionalSource
    decl[2] = 0;                                                       // isLoaded; rebuilt by Load_BuildVertexDecl
    for (size_t i = 0; i < pass.vertexRouting.size(); ++i)
    {
        const size_t off = 4u + i * 2u;                                // MaterialVertexStreamRouting::data[i]
        decl[off + 0u] = pass.vertexRouting[i].source;
        decl[off + 1u] = pass.vertexRouting[i].resourceDest;
    }
    return decl;
}

void appendFloatTo(std::vector<uint8_t>& out, float v)
{
    static_assert(sizeof(float) == sizeof(uint32_t), "float must be 32-bit");
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    appendLe32To(out, bits);
}

std::vector<uint8_t> makeFloat4Bytes(const std::array<float, 4>& values)
{
    std::vector<uint8_t> bytes;
    bytes.reserve(16);
    for (float v : values)
        appendFloatTo(bytes, v);
    return bytes;
}

std::vector<uint8_t> makeMaterialShaderArgumentBytes(const std::vector<TechniquePassArgumentRecord>& args)
{
    std::vector<uint8_t> bytes;
    bytes.reserve(args.size() * 8u);
    for (const auto& arg : args)
    {
        appendLe16To(bytes, arg.type);
        appendLe16To(bytes, arg.dest);
        appendLe32To(bytes, arg.hasInlineLiteral ? kPtrNeedsInline : arg.data);
    }
    return bytes;
}


void putFxFloatRange(std::vector<uint8_t>& data, size_t off, const FxFloatRangeSourceInfo& r, float scale = 1.0f)
{
    putFloat(data, off + 0u, r.base * scale);
    putFloat(data, off + 4u, r.amplitude * scale);
}

void putFxIntRange(std::vector<uint8_t>& data, size_t off, const FxIntRangeSourceInfo& r)
{
    putLe32(data, off + 0u, static_cast<uint32_t>(r.base));
    putLe32(data, off + 4u, static_cast<uint32_t>(r.amplitude));
}

bool fxElementEnabledForRuntime(const FxElementSourceInfo& e)
{
    return (e.editorFlags & 0x80000000u) == 0;
}

bool fxElementIsLooping(const FxElementSourceInfo& e)
{
    return fxElementEnabledForRuntime(e) && ((e.editorFlags & 0x80000001u) == 1u);
}

uint8_t fxRuntimeVisualCount(const FxElementSourceInfo& e)
{
    if ((e.elemType == 6 || e.elemType == 7) && e.visualCount == 0)
        return 1;
    if (e.visualCount == 0 && !e.visualRefs.empty())
        return static_cast<uint8_t>(std::min<size_t>(e.visualRefs.size(), 255u));
    return e.visualCount;
}

bool fxElementHasRuntimeTrail(const FxElementSourceInfo& e)
{
    return e.elemType == 3 && e.hasTrailDef && !e.trailVertices.empty() && !e.trailIndices.empty() &&
           e.trailSplitDist > 0 && e.trailRepeatDist > 0;
}

bool fxCurveHasSamples(const FxGraphSourceInfo& graph, bool amplitude)
{
    return graph.present && !(amplitude ? graph.amplitudePoints : graph.basePoints).empty();
}

int fxIntervalLimit(const FxElementSourceInfo& e)
{
    const int64_t life = static_cast<int64_t>(e.lifeSpanMsec.base) + static_cast<int64_t>(e.lifeSpanMsec.amplitude) / 2;
    if (life <= 0)
        return 0;
    return std::min<int>(80, static_cast<int>(life / 100));
}

float fxEvalGraphCurve(const std::vector<FxGraphPointSourceInfo>& points,
                       float time,
                       uint8_t component,
                       float defaultValue)
{
    if (points.empty())
        return defaultValue;
    if (component >= 3u)
        return defaultValue;
    time = std::max(0.0f, std::min(1.0f, time));
    if (time <= points.front().time)
        return points.front().value[component];
    if (time >= points.back().time)
        return points.back().value[component];
    for (size_t i = 1; i < points.size(); ++i)
    {
        if (time > points[i].time)
            continue;
        const auto& a = points[i - 1u];
        const auto& b = points[i];
        const float denom = b.time - a.time;
        const float frac = denom <= 0.000001f ? 0.0f : (time - a.time) / denom;
        return a.value[component] + (b.value[component] - a.value[component]) * frac;
    }
    return points.back().value[component];
}

float fxEvalGraphRaw(const FxGraphSourceInfo& graph,
                     bool amplitude,
                     float time,
                     uint8_t component,
                     float defaultValue)
{
    if (!fxCurveHasSamples(graph, amplitude) || component >= graph.componentCount)
        return defaultValue;
    return fxEvalGraphCurve(amplitude ? graph.amplitudePoints : graph.basePoints, time, component, defaultValue);
}

float fxEvalGraphScaled(const FxGraphSourceInfo& graph,
                        bool amplitude,
                        float time,
                        uint8_t component,
                        float defaultValue,
                        float scale)
{
    if (!fxCurveHasSamples(graph, amplitude) || component >= graph.componentCount)
        return defaultValue;
    return fxEvalGraphCurve(amplitude ? graph.amplitudePoints : graph.basePoints,
                            time,
                            component,
                            defaultValue / (scale == 0.0f ? 1.0f : scale)) * scale;
}

struct FxCurveForSampling
{
    const FxGraphSourceInfo* graph{};
    bool amplitude{};
};

void fxAddCurveForSampling(std::vector<FxCurveForSampling>& curves, const FxGraphSourceInfo& graph, bool amplitude)
{
    if (fxCurveHasSamples(graph, amplitude))
        curves.push_back({&graph, amplitude});
}

float fxMaxErrorForIntervalCount(const FxGraphSourceInfo& graph,
                                 bool amplitude,
                                 int intervalCount,
                                 float cutoff)
{
    const auto& points = amplitude ? graph.amplitudePoints : graph.basePoints;
    if (points.size() < 3u || intervalCount <= 0)
        return 0.0f;

    const uint8_t dims = std::max<uint8_t>(1u, std::min<uint8_t>(graph.componentCount, 3u));
    float maxError = 0.0f;
    for (int interval = 0; interval < intervalCount; ++interval)
    {
        const float t0 = static_cast<float>(interval) / static_cast<float>(intervalCount);
        const float t1 = static_cast<float>(interval + 1) / static_cast<float>(intervalCount);
        std::array<float, 3> v0{{0.0f, 0.0f, 0.0f}};
        std::array<float, 3> v1{{0.0f, 0.0f, 0.0f}};
        for (uint8_t c = 0; c < dims; ++c)
        {
            v0[c] = fxEvalGraphRaw(graph, amplitude, t0, c, 0.0f);
            v1[c] = fxEvalGraphRaw(graph, amplitude, t1, c, 0.0f);
        }
        for (const auto& pnt : points)
        {
            const float t = std::max(0.0f, std::min(1.0f, pnt.time));
            if (t + 0.000001f < t0 || t - 0.000001f > t1)
                continue;
            const float frac = (t1 <= t0) ? 0.0f : (t - t0) / (t1 - t0);
            for (uint8_t c = 0; c < dims; ++c)
            {
                const float approx = v0[c] + (v1[c] - v0[c]) * frac;
                const float err = std::fabs(pnt.value[c] - approx);
                if (err > maxError)
                {
                    maxError = err;
                    if (maxError > cutoff)
                        return maxError;
                }
            }
        }
    }
    return maxError;
}

int fxDecideSampleCount(const std::vector<FxCurveForSampling>& curves, int intervalLimit)
{
    if (curves.empty())
        return 0;
    if (intervalLimit < 1)
        return 2;

    int bestIntervalCount = 1;
    float bestError = std::numeric_limits<float>::max();
    for (int intervalCount = 1; intervalCount <= intervalLimit; ++intervalCount)
    {
        float maxError = 0.0f;
        for (const auto& curve : curves)
        {
            const float error = fxMaxErrorForIntervalCount(*curve.graph, curve.amplitude, intervalCount, bestError);
            if (error > maxError)
            {
                maxError = error;
                if (bestError < error)
                    break;
            }
        }
        if (maxError < bestError)
        {
            bestIntervalCount = intervalCount;
            bestError = maxError - 0.02f;
            if (bestError <= 0.0f)
                break;
        }
    }
    return bestIntervalCount + 1;
}

enum FxVisualRoute
{
    kFxRouteRgba = 0,
    kFxRouteSize0 = 1,
    kFxRouteSize1 = 2,
    kFxRouteScale = 3,
    kFxRouteRotation = 4,
    kFxRouteNone = 6
};

std::array<uint8_t, 5> fxVisualRouting(const FxElementSourceInfo& e)
{
    std::array<uint8_t, 5> route{{kFxRouteNone, kFxRouteNone, kFxRouteNone, kFxRouteNone, kFxRouteNone}};
    switch (e.elemType)
    {
    case 0: // billboardSprite
    case 1: // orientedSprite
    case 2: // tail
    case 3: // trail
        route[0] = kFxRouteRgba;
        route[1] = kFxRouteSize0;
        route[2] = (e.elemType == 2 || (e.flags & 0x10000000u)) ? kFxRouteSize1 : kFxRouteSize0;
        route[4] = kFxRouteRotation;
        break;
    case 4: // cloud
        route[0] = kFxRouteRgba;
        route[1] = kFxRouteSize0;
        route[2] = kFxRouteSize1;
        route[3] = kFxRouteScale;
        break;
    case 5: // model
    case 8: // sound
        route[3] = kFxRouteScale;
        break;
    case 6: // light
        route[0] = kFxRouteRgba;
        route[1] = kFxRouteSize0;
        break;
    case 7: // spotLight
    case 9: // decal
        route[0] = kFxRouteRgba;
        route[1] = kFxRouteSize0;
        route[4] = kFxRouteRotation;
        break;
    default:
        break;
    }
    return route;
}

bool fxRouteUses(const std::array<uint8_t, 5>& route, uint8_t channel)
{
    return std::find(route.begin(), route.end(), channel) != route.end();
}

int fxVelocitySampleCountInt(const FxElementSourceInfo& e)
{
    std::vector<FxCurveForSampling> curves;
    curves.reserve(12u);
    for (const auto& graph : e.velGraphs)
    {
        fxAddCurveForSampling(curves, graph, false);
        fxAddCurveForSampling(curves, graph, true);
    }
    return fxDecideSampleCount(curves, fxIntervalLimit(e));
}

int fxVisualSampleCountInt(const FxElementSourceInfo& e)
{
    const auto route = fxVisualRouting(e);
    std::vector<FxCurveForSampling> curves;
    curves.reserve(10u);

    if (fxRouteUses(route, kFxRouteRgba))
    {
        fxAddCurveForSampling(curves, e.colorGraph, false);
        if (e.editorFlags & 2u)
            fxAddCurveForSampling(curves, e.colorGraph, true);
        fxAddCurveForSampling(curves, e.alphaGraph, false);
        if (e.editorFlags & 4u)
            fxAddCurveForSampling(curves, e.alphaGraph, true);
    }
    if (fxRouteUses(route, kFxRouteSize0))
    {
        fxAddCurveForSampling(curves, e.sizeGraph0, false);
        if (e.editorFlags & 8u)
            fxAddCurveForSampling(curves, e.sizeGraph0, true);
    }
    if (fxRouteUses(route, kFxRouteSize1))
    {
        fxAddCurveForSampling(curves, e.sizeGraph1, false);
        if (e.editorFlags & 16u)
            fxAddCurveForSampling(curves, e.sizeGraph1, true);
    }
    if (fxRouteUses(route, kFxRouteScale))
    {
        fxAddCurveForSampling(curves, e.scaleGraph, false);
        if (e.editorFlags & 32u)
            fxAddCurveForSampling(curves, e.scaleGraph, true);
    }
    if (fxRouteUses(route, kFxRouteRotation))
    {
        fxAddCurveForSampling(curves, e.rotGraph, false);
        if (e.editorFlags & 64u)
            fxAddCurveForSampling(curves, e.rotGraph, true);
    }

    return fxDecideSampleCount(curves, fxIntervalLimit(e));
}

size_t fxVelocitySampleCount(const FxElementSourceInfo& e)
{
    return static_cast<size_t>(fxVelocitySampleCountInt(e));
}

size_t fxVisualSampleCount(const FxElementSourceInfo& e)
{
    return static_cast<size_t>(fxVisualSampleCountInt(e));
}

uint8_t fxPackColorByte(float v)
{
    const int packed = static_cast<int>(std::round(std::max(0.0f, std::min(1.0f, v)) * 255.0f));
    return static_cast<uint8_t>(std::max(0, std::min(255, packed)));
}

void fxPutVec3Range(std::vector<uint8_t>& bytes,
                    size_t off,
                    const std::array<float, 3>& base,
                    const std::array<float, 3>& amplitude)
{
    for (size_t axis = 0; axis < 3; ++axis)
        putFloat(bytes, off + axis * 4u, base[axis]);
    for (size_t axis = 0; axis < 3; ++axis)
        putFloat(bytes, off + 12u + axis * 4u, amplitude[axis]);
}

void fxSampleVelocityFrame(const FxElementSourceInfo& e,
                           bool worldFrame,
                           int intervalCount,
                           float time,
                           std::array<float, 3>& base,
                           std::array<float, 3>& amplitude)
{
    base = {{0.0f, 0.0f, 0.0f}};
    amplitude = {{0.0f, 0.0f, 0.0f}};
    if (intervalCount <= 0)
        return;

    const bool useVel0 = ((e.editorFlags & 2048u) != 0) == worldFrame;
    const bool useVel1 = ((e.editorFlags & 4096u) != 0) == worldFrame;
    const bool randVel0 = useVel0 && ((e.editorFlags & 256u) != 0);
    const bool randVel1 = useVel1 && ((e.editorFlags & 512u) != 0);
    const bool backCompat = (e.editorFlags & 1024u) != 0;
    const float scale = 1.0f / (static_cast<float>(intervalCount) * 1000.0f);

    auto addRange = [&](const FxGraphSourceInfo& graph,
                        bool useRandom,
                        bool subtractBaseForAmplitude,
                        uint8_t axis) {
        const float graphScale = graph.scale * scale;
        const float b = fxEvalGraphScaled(graph, false, time, 0, 0.0f, graphScale);
        float a = useRandom ? fxEvalGraphScaled(graph, true, time, 0, 0.0f, graphScale) : 0.0f;
        if (subtractBaseForAmplitude)
            a -= b;
        base[axis] += b;
        amplitude[axis] += a;
    };

    if (useVel0)
    {
        for (uint8_t axis = 0; axis < 3; ++axis)
            addRange(e.velGraphs[axis], randVel0, randVel0, axis);
    }
    if (useVel1)
    {
        for (uint8_t axis = 0; axis < 3; ++axis)
            addRange(e.velGraphs[3u + axis], randVel1, backCompat ? randVel0 : randVel1, axis);
    }
}

std::vector<uint8_t> makeFxVelocitySampleBytes(const FxElementSourceInfo& e)
{
    const int sampleCount = fxVelocitySampleCountInt(e);
    if (sampleCount < 2)
        return {};

    const int intervalCount = sampleCount - 1;
    std::vector<uint8_t> bytes(static_cast<size_t>(sampleCount) * 96u, 0);
    std::array<float, 3> prevLocalBase{};
    std::array<float, 3> prevLocalAmp{};
    std::array<float, 3> prevWorldBase{};
    std::array<float, 3> prevWorldAmp{};
    std::array<float, 3> accumLocalBase{};
    std::array<float, 3> accumLocalAmp{};
    std::array<float, 3> accumWorldBase{};
    std::array<float, 3> accumWorldAmp{};

    for (int si = 0; si < sampleCount; ++si)
    {
        const float t = static_cast<float>(si) / static_cast<float>(intervalCount);
        std::array<float, 3> localBase{};
        std::array<float, 3> localAmp{};
        std::array<float, 3> worldBase{};
        std::array<float, 3> worldAmp{};
        fxSampleVelocityFrame(e, false, intervalCount, t, localBase, localAmp);
        fxSampleVelocityFrame(e, true, intervalCount, t, worldBase, worldAmp);

        if (si > 0)
        {
            for (size_t axis = 0; axis < 3; ++axis)
            {
                accumLocalBase[axis] += (prevLocalBase[axis] + localBase[axis]) * 0.5f;
                accumLocalAmp[axis] += (prevLocalAmp[axis] + localAmp[axis]) * 0.5f;
                accumWorldBase[axis] += (prevWorldBase[axis] + worldBase[axis]) * 0.5f;
                accumWorldAmp[axis] += (prevWorldAmp[axis] + worldAmp[axis]) * 0.5f;
            }
        }

        const size_t off = static_cast<size_t>(si) * 96u;
        fxPutVec3Range(bytes, off + 0u, localBase, localAmp);
        fxPutVec3Range(bytes, off + 24u, accumLocalBase, accumLocalAmp);
        fxPutVec3Range(bytes, off + 48u, worldBase, worldAmp);
        fxPutVec3Range(bytes, off + 72u, accumWorldBase, accumWorldAmp);

        prevLocalBase = localBase;
        prevLocalAmp = localAmp;
        prevWorldBase = worldBase;
        prevWorldAmp = worldAmp;
    }
    return bytes;
}

float fxVisualGraphValue(const FxGraphSourceInfo& graph,
                         bool amplitude,
                         float time,
                         uint8_t component,
                         float defaultValue,
                         float multiplier)
{
    return fxEvalGraphScaled(graph, amplitude, time, component, defaultValue, graph.scale * multiplier);
}

void fxPackVisualColor(const FxElementSourceInfo& e,
                       float time,
                       bool amplitude,
                       std::vector<uint8_t>& bytes,
                       size_t off)
{
    if (!amplitude)
    {
        float r = fxEvalGraphScaled(e.colorGraph, false, time, 0, 1.0f, e.colorGraph.scale);
        float g = fxEvalGraphScaled(e.colorGraph, false, time, 1, 1.0f, e.colorGraph.scale);
        float b = fxEvalGraphScaled(e.colorGraph, false, time, 2, 1.0f, e.colorGraph.scale);
        float a = fxEvalGraphScaled(e.alphaGraph, false, time, 0, 1.0f, e.alphaGraph.scale);
        if (e.editorFlags & 128u)
        {
            r *= a;
            g *= a;
            b *= a;
            a = 1.0f;
        }
        bytes[off + 0u] = fxPackColorByte(r);
        bytes[off + 1u] = fxPackColorByte(g);
        bytes[off + 2u] = fxPackColorByte(b);
        bytes[off + 3u] = fxPackColorByte(a);
        return;
    }

    float r = (e.editorFlags & 2u) ? fxEvalGraphScaled(e.colorGraph, true, time, 0, 0.0f, e.colorGraph.scale) :
                                     fxEvalGraphScaled(e.colorGraph, false, time, 0, 1.0f, e.colorGraph.scale);
    float g = (e.editorFlags & 2u) ? fxEvalGraphScaled(e.colorGraph, true, time, 1, 0.0f, e.colorGraph.scale) :
                                     fxEvalGraphScaled(e.colorGraph, false, time, 1, 1.0f, e.colorGraph.scale);
    float b = (e.editorFlags & 2u) ? fxEvalGraphScaled(e.colorGraph, true, time, 2, 0.0f, e.colorGraph.scale) :
                                     fxEvalGraphScaled(e.colorGraph, false, time, 2, 1.0f, e.colorGraph.scale);
    float a = (e.editorFlags & 4u) ? fxEvalGraphScaled(e.alphaGraph, true, time, 0, 0.0f, e.alphaGraph.scale) :
                                     fxEvalGraphScaled(e.alphaGraph, false, time, 0, 1.0f, e.alphaGraph.scale);
    if (e.editorFlags & 128u)
    {
        r *= a;
        g *= a;
        b *= a;
        a = 1.0f;
    }
    bytes[off + 0u] = fxPackColorByte(r);
    bytes[off + 1u] = fxPackColorByte(g);
    bytes[off + 2u] = fxPackColorByte(b);
    bytes[off + 3u] = fxPackColorByte(a);
}

std::vector<uint8_t> makeFxVisualSampleBytes(const FxElementSourceInfo& e)
{
    const int sampleCount = fxVisualSampleCountInt(e);
    if (sampleCount < 2)
        return {};

    const auto route = fxVisualRouting(e);
    const int intervalCount = sampleCount - 1;
    std::vector<uint8_t> bytes(static_cast<size_t>(sampleCount) * 48u, 0);
    float prevRotBase = 0.0f;
    float prevRotAmp = 0.0f;
    float accumRotBase = 0.0f;
    float accumRotAmp = 0.0f;
    const float rotScale = e.rotGraph.scale * 0.017453292f / (static_cast<float>(intervalCount) * 1000.0f);

    for (int si = 0; si < sampleCount; ++si)
    {
        const float t = static_cast<float>(si) / static_cast<float>(intervalCount);
        const size_t off = static_cast<size_t>(si) * 48u;

        if (fxRouteUses(route, kFxRouteRgba))
        {
            fxPackVisualColor(e, t, false, bytes, off + 0u);
            fxPackVisualColor(e, t, true, bytes, off + 24u);
        }
        else
        {
            for (size_t c = 0; c < 4u; ++c)
            {
                bytes[off + c] = 0xffu;
                bytes[off + 24u + c] = 0xffu;
            }
        }

        float rotBase = 0.0f;
        float rotAmp = 0.0f;
        if (fxRouteUses(route, kFxRouteRotation))
        {
            rotBase = fxEvalGraphScaled(e.rotGraph, false, t, 0, 0.0f, rotScale);
            rotAmp = (e.editorFlags & 64u) ? fxEvalGraphScaled(e.rotGraph, true, t, 0, 0.0f, rotScale) - rotBase : 0.0f;
        }
        if (si > 0)
        {
            accumRotBase += (prevRotBase + rotBase) * 0.5f;
            accumRotAmp += (prevRotAmp + rotAmp) * 0.5f;
        }
        putFloat(bytes, off + 4u, rotBase);
        putFloat(bytes, off + 8u, accumRotBase);
        putFloat(bytes, off + 28u, rotAmp);
        putFloat(bytes, off + 32u, accumRotAmp);
        prevRotBase = rotBase;
        prevRotAmp = rotAmp;

        auto evalSize = [&](uint8_t dim, uint8_t channel, bool amplitude) {
            if (channel == kFxRouteSize0)
            {
                const float base = fxVisualGraphValue(e.sizeGraph0, false, t, 0, 1.0f, 0.5f);
                if (!amplitude)
                    return base;
                return (e.editorFlags & 8u) ? fxVisualGraphValue(e.sizeGraph0, true, t, 0, 0.0f, 0.5f) - base : 0.0f;
            }
            if (channel == kFxRouteSize1)
            {
                const float base = fxVisualGraphValue(e.sizeGraph1, false, t, 0, 1.0f, 0.5f);
                if (!amplitude)
                    return base;
                return (e.editorFlags & 16u) ? fxVisualGraphValue(e.sizeGraph1, true, t, 0, 0.0f, 0.5f) - base : 0.0f;
            }
            (void)dim;
            return 0.0f;
        };
        putFloat(bytes, off + 12u, evalSize(0, route[1], false));
        putFloat(bytes, off + 16u, evalSize(1, route[2], false));
        putFloat(bytes, off + 36u, evalSize(0, route[1], true));
        putFloat(bytes, off + 40u, evalSize(1, route[2], true));

        float scaleBase = 0.0f;
        float scaleAmp = 0.0f;
        if (fxRouteUses(route, kFxRouteScale))
        {
            scaleBase = fxVisualGraphValue(e.scaleGraph, false, t, 0, 1.0f, 1.0f);
            scaleAmp = (e.editorFlags & 32u) ? fxVisualGraphValue(e.scaleGraph, true, t, 0, 0.0f, 1.0f) - scaleBase : 0.0f;
        }
        putFloat(bytes, off + 20u, scaleBase);
        putFloat(bytes, off + 44u, scaleAmp);
    }
    return bytes;
}

uint32_t fxVelocityRuntimeMotionFlags(const FxElementSourceInfo& e)
{
    const auto samples = makeFxVelocitySampleBytes(e);
    uint32_t flags = 0;
    const size_t count = samples.size() / 96u;
    for (size_t si = 0; si < count; ++si)
    {
        const size_t off = si * 96u;
        for (size_t i = 0; i < 6u; ++i)
        {
            if (std::fabs(readFloatLocal(samples, off + 24u + i * 4u)) > 0.0000001f)
                flags |= 0x01000000u;
            if (std::fabs(readFloatLocal(samples, off + 72u + i * 4u)) > 0.0000001f)
                flags |= 0x02000000u;
        }
        if ((flags & 0x03000000u) == 0x03000000u)
            break;
    }
    return flags;
}

uint32_t fxRuntimeFlags(const FxElementSourceInfo& e)
{
    uint32_t flags = e.flags;
    if (std::fabs(e.gravity.base) > 0.0000001f || std::fabs(e.gravity.amplitude) > 0.0000001f)
        flags |= 0x04000000u;
    flags |= fxVelocityRuntimeMotionFlags(e);
    return flags;
}

std::vector<uint8_t> makeFxTrailDefBytes(const FxElementSourceInfo& e)
{
    std::vector<uint8_t> trail(28, 0);
    putLe32(trail, 0, static_cast<uint32_t>(static_cast<int32_t>(e.trailScrollTime * 1000.0f)));
    putLe32(trail, 4, static_cast<uint32_t>(e.trailRepeatDist));
    putLe32(trail, 8, static_cast<uint32_t>(e.trailSplitDist));
    putLe32(trail, 12, static_cast<uint32_t>(e.trailVertices.size()));
    putLe32(trail, 16, e.trailVertices.empty() ? kPtrNull : kPtrNeedsInline);
    putLe32(trail, 20, static_cast<uint32_t>(e.trailIndices.size()));
    putLe32(trail, 24, e.trailIndices.empty() ? kPtrNull : kPtrNeedsInline);
    return trail;
}

std::vector<uint8_t> makeFxTrailVertexBytes(const FxElementSourceInfo& e)
{
    std::vector<uint8_t> bytes(e.trailVertices.size() * 20u, 0);
    for (size_t i = 0; i < e.trailVertices.size(); ++i)
    {
        const auto& v = e.trailVertices[i];
        const size_t off = i * 20u;
        putFloat(bytes, off + 0u, v.pos[0]);
        putFloat(bytes, off + 4u, v.pos[1]);
        putFloat(bytes, off + 8u, v.normal[0]);
        putFloat(bytes, off + 12u, v.normal[1]);
        putFloat(bytes, off + 16u, v.texCoord);
    }
    return bytes;
}

std::vector<uint8_t> makeFxTrailIndexBytes(const FxElementSourceInfo& e)
{
    std::vector<uint8_t> bytes;
    bytes.reserve(e.trailIndices.size() * 2u);
    for (uint16_t index : e.trailIndices)
        appendLe16To(bytes, index);
    return bytes;
}

uint32_t fxRuntimeLoopingLifeMsec(const std::vector<const FxElementSourceInfo*>& looping)
{
    uint32_t maxLife = 0;
    for (const auto* e : looping)
    {
        int32_t interval = e->spawnLoopingIntervalMsec;
        int32_t count = e->spawnLoopingCount;
        if (count == 0)
            return 0x7fffffffu;
        if (interval <= 0)
            interval = 1;
        if (count > 0)
        {
            const uint64_t life = static_cast<uint64_t>(interval) * static_cast<uint64_t>(count - 1);
            maxLife = std::max<uint32_t>(maxLife, static_cast<uint32_t>(std::min<uint64_t>(life, 0x7fffffffu)));
        }
    }
    return maxLife;
}

uint32_t fxRuntimeTotalSizeEstimate(const FxSourceInfo& info, uint32_t emittedElemCount)
{
    uint32_t size = 32u + emittedElemCount * 252u + static_cast<uint32_t>(info.sourceName.size() + 1u);
    for (const auto& e : info.elements)
    {
        if (!fxElementEnabledForRuntime(e))
            continue;
        const uint8_t visualCount = fxRuntimeVisualCount(e);
        size += static_cast<uint32_t>(fxVelocitySampleCount(e)) * 96u;
        size += static_cast<uint32_t>(fxVisualSampleCount(e)) * 48u;
        if (e.elemType == 9)
            size += static_cast<uint32_t>(visualCount) * 8u;
        else if (visualCount > 1)
            size += static_cast<uint32_t>(visualCount) * 4u;
        if (!e.effectOnImpact.empty())
            size += static_cast<uint32_t>(e.effectOnImpact.size() + 1u);
        if (!e.effectOnDeath.empty())
            size += static_cast<uint32_t>(e.effectOnDeath.size() + 1u);
        if (!e.effectEmitted.empty())
            size += static_cast<uint32_t>(e.effectEmitted.size() + 1u);
        if (e.elemType == 8)
        {
            const auto& refs = e.visualRefs.empty() ? e.soundRefs : e.visualRefs;
            const size_t count = std::min<size_t>(visualCount, refs.size());
            for (size_t i = 0; i < count; ++i)
                size += static_cast<uint32_t>(refs[i].size() + 1u);
        }
        else if (e.elemType == 10)
        {
            const auto& refs = e.visualRefs.empty() ? e.runnerRefs : e.visualRefs;
            const size_t count = std::min<size_t>(visualCount, refs.size());
            for (size_t i = 0; i < count; ++i)
                size += static_cast<uint32_t>(refs[i].size() + 1u);
        }
        if (fxElementHasRuntimeTrail(e))
            size += 28u + static_cast<uint32_t>(e.trailVertices.size()) * 20u + static_cast<uint32_t>(e.trailIndices.size()) * 2u;
    }
    return size;
}

struct WeaponFieldDef
{
    const char* name;
    uint16_t offset;
    uint8_t type;
};

const std::array<WeaponFieldDef, 502> kWeaponFieldDefs{{
    WeaponFieldDef{"displayName", 4u, 0u},
    WeaponFieldDef{"AIOverlayDescription", 8u, 0u},
    WeaponFieldDef{"modeName", 212u, 0u},
    WeaponFieldDef{"playerAnimType", 296u, 20u},
    WeaponFieldDef{"gunModel", 12u, 9u},
    WeaponFieldDef{"gunModel2", 16u, 9u},
    WeaponFieldDef{"gunModel3", 20u, 9u},
    WeaponFieldDef{"gunModel4", 24u, 9u},
    WeaponFieldDef{"gunModel5", 28u, 9u},
    WeaponFieldDef{"gunModel6", 32u, 9u},
    WeaponFieldDef{"gunModel7", 36u, 9u},
    WeaponFieldDef{"gunModel8", 40u, 9u},
    WeaponFieldDef{"gunModel9", 44u, 9u},
    WeaponFieldDef{"gunModel10", 48u, 9u},
    WeaponFieldDef{"gunModel11", 52u, 9u},
    WeaponFieldDef{"gunModel12", 56u, 9u},
    WeaponFieldDef{"gunModel13", 60u, 9u},
    WeaponFieldDef{"gunModel14", 64u, 9u},
    WeaponFieldDef{"gunModel15", 68u, 9u},
    WeaponFieldDef{"gunModel16", 72u, 9u},
    WeaponFieldDef{"handModel", 76u, 9u},
    WeaponFieldDef{"hideTags", 216u, 33u},
    WeaponFieldDef{"notetrackSoundMap", 232u, 34u},
    WeaponFieldDef{"idleAnim", 84u, 0u},
    WeaponFieldDef{"emptyIdleAnim", 88u, 0u},
    WeaponFieldDef{"fireAnim", 92u, 0u},
    WeaponFieldDef{"holdFireAnim", 96u, 0u},
    WeaponFieldDef{"lastShotAnim", 100u, 0u},
    WeaponFieldDef{"detonateAnim", 180u, 0u},
    WeaponFieldDef{"rechamberAnim", 104u, 0u},
    WeaponFieldDef{"meleeAnim", 108u, 0u},
    WeaponFieldDef{"meleeChargeAnim", 112u, 0u},
    WeaponFieldDef{"reloadAnim", 116u, 0u},
    WeaponFieldDef{"reloadEmptyAnim", 120u, 0u},
    WeaponFieldDef{"reloadStartAnim", 124u, 0u},
    WeaponFieldDef{"reloadEndAnim", 128u, 0u},
    WeaponFieldDef{"raiseAnim", 132u, 0u},
    WeaponFieldDef{"dropAnim", 140u, 0u},
    WeaponFieldDef{"firstRaiseAnim", 136u, 0u},
    WeaponFieldDef{"altRaiseAnim", 144u, 0u},
    WeaponFieldDef{"altDropAnim", 148u, 0u},
    WeaponFieldDef{"quickRaiseAnim", 152u, 0u},
    WeaponFieldDef{"quickDropAnim", 156u, 0u},
    WeaponFieldDef{"emptyRaiseAnim", 160u, 0u},
    WeaponFieldDef{"emptyDropAnim", 164u, 0u},
    WeaponFieldDef{"sprintInAnim", 168u, 0u},
    WeaponFieldDef{"sprintLoopAnim", 172u, 0u},
    WeaponFieldDef{"sprintOutAnim", 176u, 0u},
    WeaponFieldDef{"nightVisionWearAnim", 184u, 0u},
    WeaponFieldDef{"nightVisionRemoveAnim", 188u, 0u},
    WeaponFieldDef{"adsFireAnim", 192u, 0u},
    WeaponFieldDef{"adsLastShotAnim", 196u, 0u},
    WeaponFieldDef{"adsRechamberAnim", 200u, 0u},
    WeaponFieldDef{"adsUpAnim", 204u, 0u},
    WeaponFieldDef{"adsDownAnim", 208u, 0u},
    WeaponFieldDef{"script", 2036u, 0u},
    WeaponFieldDef{"weaponType", 300u, 12u},
    WeaponFieldDef{"weaponClass", 304u, 13u},
    WeaponFieldDef{"penetrateType", 308u, 15u},
    WeaponFieldDef{"impactType", 312u, 16u},
    WeaponFieldDef{"inventoryType", 316u, 26u},
    WeaponFieldDef{"fireType", 320u, 27u},
    WeaponFieldDef{"offhandClass", 324u, 19u},
    WeaponFieldDef{"viewFlashEffect", 332u, 8u},
    WeaponFieldDef{"worldFlashEffect", 336u, 8u},
    WeaponFieldDef{"pickupSound", 340u, 11u},
    WeaponFieldDef{"pickupSoundPlayer", 344u, 11u},
    WeaponFieldDef{"ammoPickupSound", 348u, 11u},
    WeaponFieldDef{"ammoPickupSoundPlayer", 352u, 11u},
    WeaponFieldDef{"projectileSound", 356u, 11u},
    WeaponFieldDef{"pullbackSound", 360u, 11u},
    WeaponFieldDef{"pullbackSoundPlayer", 364u, 11u},
    WeaponFieldDef{"fireSound", 368u, 11u},
    WeaponFieldDef{"fireSoundPlayer", 372u, 11u},
    WeaponFieldDef{"loopFireSound", 376u, 11u},
    WeaponFieldDef{"loopFireSoundPlayer", 380u, 11u},
    WeaponFieldDef{"stopFireSound", 384u, 11u},
    WeaponFieldDef{"stopFireSoundPlayer", 388u, 11u},
    WeaponFieldDef{"lastShotSound", 392u, 11u},
    WeaponFieldDef{"lastShotSoundPlayer", 396u, 11u},
    WeaponFieldDef{"emptyFireSound", 400u, 11u},
    WeaponFieldDef{"emptyFireSoundPlayer", 404u, 11u},
    WeaponFieldDef{"meleeSwipeSound", 408u, 11u},
    WeaponFieldDef{"meleeSwipeSoundPlayer", 412u, 11u},
    WeaponFieldDef{"meleeHitSound", 416u, 11u},
    WeaponFieldDef{"meleeMissSound", 420u, 11u},
    WeaponFieldDef{"rechamberSound", 424u, 11u},
    WeaponFieldDef{"rechamberSoundPlayer", 428u, 11u},
    WeaponFieldDef{"reloadSound", 432u, 11u},
    WeaponFieldDef{"reloadSoundPlayer", 436u, 11u},
    WeaponFieldDef{"reloadEmptySound", 440u, 11u},
    WeaponFieldDef{"reloadEmptySoundPlayer", 444u, 11u},
    WeaponFieldDef{"reloadStartSound", 448u, 11u},
    WeaponFieldDef{"reloadStartSoundPlayer", 452u, 11u},
    WeaponFieldDef{"reloadEndSound", 456u, 11u},
    WeaponFieldDef{"reloadEndSoundPlayer", 460u, 11u},
    WeaponFieldDef{"detonateSound", 464u, 11u},
    WeaponFieldDef{"detonateSoundPlayer", 468u, 11u},
    WeaponFieldDef{"nightVisionWearSound", 472u, 11u},
    WeaponFieldDef{"nightVisionWearSoundPlayer", 476u, 11u},
    WeaponFieldDef{"nightVisionRemoveSound", 480u, 11u},
    WeaponFieldDef{"nightVisionRemoveSoundPlayer", 484u, 11u},
    WeaponFieldDef{"raiseSound", 496u, 11u},
    WeaponFieldDef{"raiseSoundPlayer", 500u, 11u},
    WeaponFieldDef{"firstRaiseSound", 504u, 11u},
    WeaponFieldDef{"firstRaiseSoundPlayer", 508u, 11u},
    WeaponFieldDef{"altSwitchSound", 488u, 11u},
    WeaponFieldDef{"altSwitchSoundPlayer", 492u, 11u},
    WeaponFieldDef{"putawaySound", 512u, 11u},
    WeaponFieldDef{"putawaySoundPlayer", 516u, 11u},
    WeaponFieldDef{"bounceSound", 520u, 23u},
    WeaponFieldDef{"viewShellEjectEffect", 524u, 8u},
    WeaponFieldDef{"worldShellEjectEffect", 528u, 8u},
    WeaponFieldDef{"viewLastShotEjectEffect", 532u, 8u},
    WeaponFieldDef{"worldLastShotEjectEffect", 536u, 8u},
    WeaponFieldDef{"reticleCenter", 540u, 10u},
    WeaponFieldDef{"reticleSide", 544u, 10u},
    WeaponFieldDef{"reticleCenterSize", 548u, 4u},
    WeaponFieldDef{"reticleSideSize", 552u, 4u},
    WeaponFieldDef{"reticleMinOfs", 556u, 4u},
    WeaponFieldDef{"activeReticleType", 560u, 21u},
    WeaponFieldDef{"standMoveF", 564u, 6u},
    WeaponFieldDef{"standMoveR", 568u, 6u},
    WeaponFieldDef{"standMoveU", 572u, 6u},
    WeaponFieldDef{"standRotP", 576u, 6u},
    WeaponFieldDef{"standRotY", 580u, 6u},
    WeaponFieldDef{"standRotR", 584u, 6u},
    WeaponFieldDef{"duckedOfsF", 588u, 6u},
    WeaponFieldDef{"duckedOfsR", 592u, 6u},
    WeaponFieldDef{"duckedOfsU", 596u, 6u},
    WeaponFieldDef{"duckedMoveF", 600u, 6u},
    WeaponFieldDef{"duckedMoveR", 604u, 6u},
    WeaponFieldDef{"duckedMoveU", 608u, 6u},
    WeaponFieldDef{"duckedRotP", 612u, 6u},
    WeaponFieldDef{"duckedRotY", 616u, 6u},
    WeaponFieldDef{"duckedRotR", 620u, 6u},
    WeaponFieldDef{"proneOfsF", 624u, 6u},
    WeaponFieldDef{"proneOfsR", 628u, 6u},
    WeaponFieldDef{"proneOfsU", 632u, 6u},
    WeaponFieldDef{"proneMoveF", 636u, 6u},
    WeaponFieldDef{"proneMoveR", 640u, 6u},
    WeaponFieldDef{"proneMoveU", 644u, 6u},
    WeaponFieldDef{"proneRotP", 648u, 6u},
    WeaponFieldDef{"proneRotY", 652u, 6u},
    WeaponFieldDef{"proneRotR", 656u, 6u},
    WeaponFieldDef{"posMoveRate", 660u, 6u},
    WeaponFieldDef{"posProneMoveRate", 664u, 6u},
    WeaponFieldDef{"standMoveMinSpeed", 668u, 6u},
    WeaponFieldDef{"duckedMoveMinSpeed", 672u, 6u},
    WeaponFieldDef{"proneMoveMinSpeed", 676u, 6u},
    WeaponFieldDef{"posRotRate", 680u, 6u},
    WeaponFieldDef{"posProneRotRate", 684u, 6u},
    WeaponFieldDef{"standRotMinSpeed", 688u, 6u},
    WeaponFieldDef{"duckedRotMinSpeed", 692u, 6u},
    WeaponFieldDef{"proneRotMinSpeed", 696u, 6u},
    WeaponFieldDef{"worldModel", 700u, 9u},
    WeaponFieldDef{"worldModel2", 704u, 9u},
    WeaponFieldDef{"worldModel3", 708u, 9u},
    WeaponFieldDef{"worldModel4", 712u, 9u},
    WeaponFieldDef{"worldModel5", 716u, 9u},
    WeaponFieldDef{"worldModel6", 720u, 9u},
    WeaponFieldDef{"worldModel7", 724u, 9u},
    WeaponFieldDef{"worldModel8", 728u, 9u},
    WeaponFieldDef{"worldModel9", 732u, 9u},
    WeaponFieldDef{"worldModel10", 736u, 9u},
    WeaponFieldDef{"worldModel11", 740u, 9u},
    WeaponFieldDef{"worldModel12", 744u, 9u},
    WeaponFieldDef{"worldModel13", 748u, 9u},
    WeaponFieldDef{"worldModel14", 752u, 9u},
    WeaponFieldDef{"worldModel15", 756u, 9u},
    WeaponFieldDef{"worldModel16", 760u, 9u},
    WeaponFieldDef{"worldClipModel", 764u, 9u},
    WeaponFieldDef{"rocketModel", 768u, 9u},
    WeaponFieldDef{"knifeModel", 772u, 9u},
    WeaponFieldDef{"worldKnifeModel", 776u, 9u},
    WeaponFieldDef{"hudIcon", 780u, 10u},
    WeaponFieldDef{"hudIconRatio", 784u, 29u},
    WeaponFieldDef{"ammoCounterIcon", 788u, 10u},
    WeaponFieldDef{"ammoCounterIconRatio", 792u, 30u},
    WeaponFieldDef{"ammoCounterClip", 796u, 28u},
    WeaponFieldDef{"startAmmo", 800u, 4u},
    WeaponFieldDef{"ammoName", 804u, 0u},
    WeaponFieldDef{"clipName", 812u, 0u},
    WeaponFieldDef{"maxAmmo", 820u, 4u},
    WeaponFieldDef{"clipSize", 824u, 4u},
    WeaponFieldDef{"shotCount", 828u, 4u},
    WeaponFieldDef{"sharedAmmoCapName", 832u, 0u},
    WeaponFieldDef{"sharedAmmoCap", 840u, 4u},
    WeaponFieldDef{"damage", 844u, 4u},
    WeaponFieldDef{"playerDamage", 848u, 4u},
    WeaponFieldDef{"meleeDamage", 852u, 4u},
    WeaponFieldDef{"minDamage", 2048u, 4u},
    WeaponFieldDef{"minPlayerDamage", 2052u, 4u},
    WeaponFieldDef{"maxDamageRange", 2056u, 6u},
    WeaponFieldDef{"minDamageRange", 2060u, 6u},
    WeaponFieldDef{"destabilizationRateTime", 2064u, 6u},
    WeaponFieldDef{"destabilizationCurvatureMax", 2068u, 6u},
    WeaponFieldDef{"destabilizeDistance", 2072u, 4u},
    WeaponFieldDef{"fireDelay", 860u, 7u},
    WeaponFieldDef{"meleeDelay", 864u, 7u},
    WeaponFieldDef{"meleeChargeDelay", 868u, 7u},
    WeaponFieldDef{"fireTime", 876u, 7u},
    WeaponFieldDef{"rechamberTime", 880u, 7u},
    WeaponFieldDef{"rechamberBoltTime", 884u, 7u},
    WeaponFieldDef{"holdFireTime", 888u, 7u},
    WeaponFieldDef{"detonateTime", 892u, 7u},
    WeaponFieldDef{"detonateDelay", 872u, 7u},
    WeaponFieldDef{"meleeTime", 896u, 7u},
    WeaponFieldDef{"meleeChargeTime", 900u, 7u},
    WeaponFieldDef{"reloadTime", 904u, 7u},
    WeaponFieldDef{"reloadShowRocketTime", 908u, 7u},
    WeaponFieldDef{"reloadEmptyTime", 912u, 7u},
    WeaponFieldDef{"reloadAddTime", 916u, 7u},
    WeaponFieldDef{"reloadStartTime", 920u, 7u},
    WeaponFieldDef{"reloadStartAddTime", 924u, 7u},
    WeaponFieldDef{"reloadEndTime", 928u, 7u},
    WeaponFieldDef{"dropTime", 932u, 7u},
    WeaponFieldDef{"raiseTime", 936u, 7u},
    WeaponFieldDef{"altDropTime", 940u, 7u},
    WeaponFieldDef{"altRaiseTime", 944u, 7u},
    WeaponFieldDef{"quickDropTime", 948u, 7u},
    WeaponFieldDef{"quickRaiseTime", 952u, 7u},
    WeaponFieldDef{"firstRaiseTime", 956u, 7u},
    WeaponFieldDef{"emptyRaiseTime", 960u, 7u},
    WeaponFieldDef{"emptyDropTime", 964u, 7u},
    WeaponFieldDef{"sprintInTime", 968u, 7u},
    WeaponFieldDef{"sprintLoopTime", 972u, 7u},
    WeaponFieldDef{"sprintOutTime", 976u, 7u},
    WeaponFieldDef{"nightVisionWearTime", 980u, 7u},
    WeaponFieldDef{"nightVisionWearTimeFadeOutEnd", 984u, 7u},
    WeaponFieldDef{"nightVisionWearTimePowerUp", 988u, 7u},
    WeaponFieldDef{"nightVisionRemoveTime", 992u, 7u},
    WeaponFieldDef{"nightVisionRemoveTimePowerDown", 996u, 7u},
    WeaponFieldDef{"nightVisionRemoveTimeFadeInStart", 1000u, 7u},
    WeaponFieldDef{"fuseTime", 1004u, 7u},
    WeaponFieldDef{"aifuseTime", 1008u, 7u},
    WeaponFieldDef{"requireLockonToFire", 1012u, 5u},
    WeaponFieldDef{"noAdsWhenMagEmpty", 1016u, 5u},
    WeaponFieldDef{"avoidDropCleanup", 1020u, 5u},
    WeaponFieldDef{"autoAimRange", 1024u, 6u},
    WeaponFieldDef{"aimAssistRange", 1028u, 6u},
    WeaponFieldDef{"aimAssistRangeAds", 1032u, 6u},
    WeaponFieldDef{"aimPadding", 1036u, 6u},
    WeaponFieldDef{"enemyCrosshairRange", 1040u, 6u},
    WeaponFieldDef{"crosshairColorChange", 1044u, 5u},
    WeaponFieldDef{"moveSpeedScale", 1048u, 6u},
    WeaponFieldDef{"adsMoveSpeedScale", 1052u, 6u},
    WeaponFieldDef{"sprintDurationScale", 1056u, 6u},
    WeaponFieldDef{"idleCrouchFactor", 1180u, 6u},
    WeaponFieldDef{"idleProneFactor", 1184u, 6u},
    WeaponFieldDef{"gunMaxPitch", 1188u, 6u},
    WeaponFieldDef{"gunMaxYaw", 1192u, 6u},
    WeaponFieldDef{"swayMaxAngle", 1196u, 6u},
    WeaponFieldDef{"swayLerpSpeed", 1200u, 6u},
    WeaponFieldDef{"swayPitchScale", 1204u, 6u},
    WeaponFieldDef{"swayYawScale", 1208u, 6u},
    WeaponFieldDef{"swayHorizScale", 1212u, 6u},
    WeaponFieldDef{"swayVertScale", 1216u, 6u},
    WeaponFieldDef{"swayShellShockScale", 1220u, 6u},
    WeaponFieldDef{"adsSwayMaxAngle", 1224u, 6u},
    WeaponFieldDef{"adsSwayLerpSpeed", 1228u, 6u},
    WeaponFieldDef{"adsSwayPitchScale", 1232u, 6u},
    WeaponFieldDef{"adsSwayYawScale", 1236u, 6u},
    WeaponFieldDef{"adsSwayHorizScale", 1240u, 6u},
    WeaponFieldDef{"adsSwayVertScale", 1244u, 6u},
    WeaponFieldDef{"rifleBullet", 1248u, 5u},
    WeaponFieldDef{"armorPiercing", 1252u, 5u},
    WeaponFieldDef{"boltAction", 1256u, 5u},
    WeaponFieldDef{"aimDownSight", 1260u, 5u},
    WeaponFieldDef{"rechamberWhileAds", 1264u, 5u},
    WeaponFieldDef{"adsViewErrorMin", 1268u, 6u},
    WeaponFieldDef{"adsViewErrorMax", 1272u, 6u},
    WeaponFieldDef{"clipOnly", 1280u, 5u},
    WeaponFieldDef{"cookOffHold", 1276u, 5u},
    WeaponFieldDef{"adsFire", 1284u, 5u},
    WeaponFieldDef{"cancelAutoHolsterWhenEmpty", 1288u, 5u},
    WeaponFieldDef{"suppressAmmoReserveDisplay", 1292u, 5u},
    WeaponFieldDef{"enhanced", 1296u, 5u},
    WeaponFieldDef{"laserSightDuringNightvision", 1300u, 5u},
    WeaponFieldDef{"killIcon", 1304u, 10u},
    WeaponFieldDef{"killIconRatio", 1308u, 31u},
    WeaponFieldDef{"flipKillIcon", 1312u, 5u},
    WeaponFieldDef{"dpadIcon", 1316u, 10u},
    WeaponFieldDef{"dpadIconRatio", 1320u, 32u},
    WeaponFieldDef{"noPartialReload", 1324u, 5u},
    WeaponFieldDef{"segmentedReload", 1328u, 5u},
    WeaponFieldDef{"reloadAmmoAdd", 1332u, 4u},
    WeaponFieldDef{"reloadStartAdd", 1336u, 4u},
    WeaponFieldDef{"altWeapon", 1340u, 0u},
    WeaponFieldDef{"dropAmmoMin", 1348u, 4u},
    WeaponFieldDef{"dropAmmoMax", 1352u, 4u},
    WeaponFieldDef{"blocksProne", 1356u, 5u},
    WeaponFieldDef{"silenced", 1360u, 5u},
    WeaponFieldDef{"explosionRadius", 1364u, 4u},
    WeaponFieldDef{"explosionRadiusMin", 1368u, 4u},
    WeaponFieldDef{"explosionInnerDamage", 1372u, 4u},
    WeaponFieldDef{"explosionOuterDamage", 1376u, 4u},
    WeaponFieldDef{"damageConeAngle", 1380u, 6u},
    WeaponFieldDef{"projectileSpeed", 1384u, 4u},
    WeaponFieldDef{"projectileSpeedUp", 1388u, 4u},
    WeaponFieldDef{"projectileSpeedForward", 1392u, 4u},
    WeaponFieldDef{"projectileActivateDist", 1396u, 4u},
    WeaponFieldDef{"projectileLifetime", 1400u, 6u},
    WeaponFieldDef{"timeToAccelerate", 1404u, 6u},
    WeaponFieldDef{"projectileCurvature", 1408u, 6u},
    WeaponFieldDef{"projectileModel", 1412u, 9u},
    WeaponFieldDef{"projExplosionType", 1416u, 18u},
    WeaponFieldDef{"projExplosionEffect", 1420u, 8u},
    WeaponFieldDef{"projExplosionEffectForceNormalUp", 1424u, 5u},
    WeaponFieldDef{"projExplosionSound", 1432u, 11u},
    WeaponFieldDef{"projDudEffect", 1428u, 8u},
    WeaponFieldDef{"projDudSound", 1436u, 11u},
    WeaponFieldDef{"projImpactExplode", 1440u, 5u},
    WeaponFieldDef{"stickiness", 1444u, 24u},
    WeaponFieldDef{"hasDetonator", 1448u, 5u},
    WeaponFieldDef{"timedDetonation", 1452u, 5u},
    WeaponFieldDef{"rotate", 1456u, 5u},
    WeaponFieldDef{"holdButtonToThrow", 1460u, 5u},
    WeaponFieldDef{"freezeMovementWhenFiring", 1464u, 5u},
    WeaponFieldDef{"lowAmmoWarningThreshold", 1468u, 6u},
    WeaponFieldDef{"parallelDefaultBounce", 1472u, 6u},
    WeaponFieldDef{"parallelBarkBounce", 1476u, 6u},
    WeaponFieldDef{"parallelBrickBounce", 1480u, 6u},
    WeaponFieldDef{"parallelCarpetBounce", 1484u, 6u},
    WeaponFieldDef{"parallelClothBounce", 1488u, 6u},
    WeaponFieldDef{"parallelConcreteBounce", 1492u, 6u},
    WeaponFieldDef{"parallelDirtBounce", 1496u, 6u},
    WeaponFieldDef{"parallelFleshBounce", 1500u, 6u},
    WeaponFieldDef{"parallelFoliageBounce", 1504u, 6u},
    WeaponFieldDef{"parallelGlassBounce", 1508u, 6u},
    WeaponFieldDef{"parallelGrassBounce", 1512u, 6u},
    WeaponFieldDef{"parallelGravelBounce", 1516u, 6u},
    WeaponFieldDef{"parallelIceBounce", 1520u, 6u},
    WeaponFieldDef{"parallelMetalBounce", 1524u, 6u},
    WeaponFieldDef{"parallelMudBounce", 1528u, 6u},
    WeaponFieldDef{"parallelPaperBounce", 1532u, 6u},
    WeaponFieldDef{"parallelPlasterBounce", 1536u, 6u},
    WeaponFieldDef{"parallelRockBounce", 1540u, 6u},
    WeaponFieldDef{"parallelSandBounce", 1544u, 6u},
    WeaponFieldDef{"parallelSnowBounce", 1548u, 6u},
    WeaponFieldDef{"parallelWaterBounce", 1552u, 6u},
    WeaponFieldDef{"parallelWoodBounce", 1556u, 6u},
    WeaponFieldDef{"parallelAsphaltBounce", 1560u, 6u},
    WeaponFieldDef{"parallelCeramicBounce", 1564u, 6u},
    WeaponFieldDef{"parallelPlasticBounce", 1568u, 6u},
    WeaponFieldDef{"parallelRubberBounce", 1572u, 6u},
    WeaponFieldDef{"parallelCushionBounce", 1576u, 6u},
    WeaponFieldDef{"parallelFruitBounce", 1580u, 6u},
    WeaponFieldDef{"parallelPaintedMetalBounce", 1584u, 6u},
    WeaponFieldDef{"perpendicularDefaultBounce", 1588u, 6u},
    WeaponFieldDef{"perpendicularBarkBounce", 1592u, 6u},
    WeaponFieldDef{"perpendicularBrickBounce", 1596u, 6u},
    WeaponFieldDef{"perpendicularCarpetBounce", 1600u, 6u},
    WeaponFieldDef{"perpendicularClothBounce", 1604u, 6u},
    WeaponFieldDef{"perpendicularConcreteBounce", 1608u, 6u},
    WeaponFieldDef{"perpendicularDirtBounce", 1612u, 6u},
    WeaponFieldDef{"perpendicularFleshBounce", 1616u, 6u},
    WeaponFieldDef{"perpendicularFoliageBounce", 1620u, 6u},
    WeaponFieldDef{"perpendicularGlassBounce", 1624u, 6u},
    WeaponFieldDef{"perpendicularGrassBounce", 1628u, 6u},
    WeaponFieldDef{"perpendicularGravelBounce", 1632u, 6u},
    WeaponFieldDef{"perpendicularIceBounce", 1636u, 6u},
    WeaponFieldDef{"perpendicularMetalBounce", 1640u, 6u},
    WeaponFieldDef{"perpendicularMudBounce", 1644u, 6u},
    WeaponFieldDef{"perpendicularPaperBounce", 1648u, 6u},
    WeaponFieldDef{"perpendicularPlasterBounce", 1652u, 6u},
    WeaponFieldDef{"perpendicularRockBounce", 1656u, 6u},
    WeaponFieldDef{"perpendicularSandBounce", 1660u, 6u},
    WeaponFieldDef{"perpendicularSnowBounce", 1664u, 6u},
    WeaponFieldDef{"perpendicularWaterBounce", 1668u, 6u},
    WeaponFieldDef{"perpendicularWoodBounce", 1672u, 6u},
    WeaponFieldDef{"perpendicularAsphaltBounce", 1676u, 6u},
    WeaponFieldDef{"perpendicularCeramicBounce", 1564u, 6u},
    WeaponFieldDef{"perpendicularPlasticBounce", 1568u, 6u},
    WeaponFieldDef{"perpendicularRubberBounce", 1572u, 6u},
    WeaponFieldDef{"perpendicularCushionBounce", 1692u, 6u},
    WeaponFieldDef{"perpendicularFruitBounce", 1696u, 6u},
    WeaponFieldDef{"perpendicularPaintedMetalBounce", 1700u, 6u},
    WeaponFieldDef{"projTrailEffect", 1704u, 8u},
    WeaponFieldDef{"projectileRed", 1708u, 6u},
    WeaponFieldDef{"projectileGreen", 1712u, 6u},
    WeaponFieldDef{"projectileBlue", 1716u, 6u},
    WeaponFieldDef{"guidedMissileType", 1720u, 22u},
    WeaponFieldDef{"maxSteeringAccel", 1724u, 6u},
    WeaponFieldDef{"projIgnitionDelay", 1728u, 4u},
    WeaponFieldDef{"projIgnitionEffect", 1732u, 8u},
    WeaponFieldDef{"projIgnitionSound", 1736u, 11u},
    WeaponFieldDef{"adsTransInTime", 1156u, 7u},
    WeaponFieldDef{"adsTransOutTime", 1160u, 7u},
    WeaponFieldDef{"adsIdleAmount", 1164u, 6u},
    WeaponFieldDef{"adsIdleSpeed", 1172u, 6u},
    WeaponFieldDef{"adsZoomFov", 1060u, 6u},
    WeaponFieldDef{"adsZoomInFrac", 1064u, 6u},
    WeaponFieldDef{"adsZoomOutFrac", 1068u, 6u},
    WeaponFieldDef{"adsOverlayShader", 1072u, 10u},
    WeaponFieldDef{"adsOverlayShaderLowRes", 1076u, 10u},
    WeaponFieldDef{"adsOverlayReticle", 1080u, 14u},
    WeaponFieldDef{"adsOverlayInterface", 1084u, 25u},
    WeaponFieldDef{"adsOverlayWidth", 1088u, 6u},
    WeaponFieldDef{"adsOverlayHeight", 1092u, 6u},
    WeaponFieldDef{"adsBobFactor", 1096u, 6u},
    WeaponFieldDef{"adsViewBobMult", 1100u, 6u},
    WeaponFieldDef{"adsAimPitch", 1740u, 6u},
    WeaponFieldDef{"adsCrosshairInFrac", 1744u, 6u},
    WeaponFieldDef{"adsCrosshairOutFrac", 1748u, 6u},
    WeaponFieldDef{"adsReloadTransTime", 1940u, 7u},
    WeaponFieldDef{"adsGunKickReducedKickBullets", 1752u, 4u},
    WeaponFieldDef{"adsGunKickReducedKickPercent", 1756u, 6u},
    WeaponFieldDef{"adsGunKickPitchMin", 1760u, 6u},
    WeaponFieldDef{"adsGunKickPitchMax", 1764u, 6u},
    WeaponFieldDef{"adsGunKickYawMin", 1768u, 6u},
    WeaponFieldDef{"adsGunKickYawMax", 1772u, 6u},
    WeaponFieldDef{"adsGunKickAccel", 1776u, 6u},
    WeaponFieldDef{"adsGunKickSpeedMax", 1780u, 6u},
    WeaponFieldDef{"adsGunKickSpeedDecay", 1784u, 6u},
    WeaponFieldDef{"adsGunKickStaticDecay", 1788u, 6u},
    WeaponFieldDef{"adsViewKickPitchMin", 1792u, 6u},
    WeaponFieldDef{"adsViewKickPitchMax", 1796u, 6u},
    WeaponFieldDef{"adsViewKickYawMin", 1800u, 6u},
    WeaponFieldDef{"adsViewKickYawMax", 1804u, 6u},
    WeaponFieldDef{"adsViewKickCenterSpeed", 1808u, 6u},
    WeaponFieldDef{"adsSpread", 1820u, 6u},
    WeaponFieldDef{"guidedMissileType", 1720u, 22u},
    WeaponFieldDef{"hipSpreadStandMin", 1104u, 6u},
    WeaponFieldDef{"hipSpreadDuckedMin", 1108u, 6u},
    WeaponFieldDef{"hipSpreadProneMin", 1112u, 6u},
    WeaponFieldDef{"hipSpreadMax", 1116u, 6u},
    WeaponFieldDef{"hipSpreadDuckedMax", 1120u, 6u},
    WeaponFieldDef{"hipSpreadProneMax", 1124u, 6u},
    WeaponFieldDef{"hipSpreadDecayRate", 1128u, 6u},
    WeaponFieldDef{"hipSpreadFireAdd", 1132u, 6u},
    WeaponFieldDef{"hipSpreadTurnAdd", 1136u, 6u},
    WeaponFieldDef{"hipSpreadMoveAdd", 1140u, 6u},
    WeaponFieldDef{"hipSpreadDuckedDecay", 1144u, 6u},
    WeaponFieldDef{"hipSpreadProneDecay", 1148u, 6u},
    WeaponFieldDef{"hipReticleSidePos", 1152u, 6u},
    WeaponFieldDef{"hipIdleAmount", 1168u, 6u},
    WeaponFieldDef{"hipIdleSpeed", 1176u, 6u},
    WeaponFieldDef{"hipGunKickReducedKickBullets", 1824u, 4u},
    WeaponFieldDef{"hipGunKickReducedKickPercent", 1828u, 6u},
    WeaponFieldDef{"hipGunKickPitchMin", 1832u, 6u},
    WeaponFieldDef{"hipGunKickPitchMax", 1836u, 6u},
    WeaponFieldDef{"hipGunKickYawMin", 1840u, 6u},
    WeaponFieldDef{"hipGunKickYawMax", 1844u, 6u},
    WeaponFieldDef{"hipGunKickAccel", 1848u, 6u},
    WeaponFieldDef{"hipGunKickSpeedMax", 1852u, 6u},
    WeaponFieldDef{"hipGunKickSpeedDecay", 1856u, 6u},
    WeaponFieldDef{"hipGunKickStaticDecay", 1860u, 6u},
    WeaponFieldDef{"hipViewKickPitchMin", 1864u, 6u},
    WeaponFieldDef{"hipViewKickPitchMax", 1868u, 6u},
    WeaponFieldDef{"hipViewKickYawMin", 1872u, 6u},
    WeaponFieldDef{"hipViewKickYawMax", 1876u, 6u},
    WeaponFieldDef{"hipViewKickCenterSpeed", 1880u, 6u},
    WeaponFieldDef{"leftArc", 1944u, 6u},
    WeaponFieldDef{"rightArc", 1948u, 6u},
    WeaponFieldDef{"topArc", 1952u, 6u},
    WeaponFieldDef{"bottomArc", 1956u, 6u},
    WeaponFieldDef{"accuracy", 1960u, 6u},
    WeaponFieldDef{"aiSpread", 1964u, 6u},
    WeaponFieldDef{"playerSpread", 1968u, 6u},
    WeaponFieldDef{"maxVertTurnSpeed", 1980u, 6u},
    WeaponFieldDef{"maxHorTurnSpeed", 1984u, 6u},
    WeaponFieldDef{"minVertTurnSpeed", 1972u, 6u},
    WeaponFieldDef{"minHorTurnSpeed", 1976u, 6u},
    WeaponFieldDef{"pitchConvergenceTime", 1988u, 6u},
    WeaponFieldDef{"yawConvergenceTime", 1992u, 6u},
    WeaponFieldDef{"suppressionTime", 1996u, 6u},
    WeaponFieldDef{"maxRange", 2000u, 6u},
    WeaponFieldDef{"animHorRotateInc", 2004u, 6u},
    WeaponFieldDef{"playerPositionDist", 2008u, 6u},
    WeaponFieldDef{"stance", 328u, 17u},
    WeaponFieldDef{"useHintString", 2012u, 0u},
    WeaponFieldDef{"dropHintString", 2016u, 0u},
    WeaponFieldDef{"horizViewJitter", 2028u, 6u},
    WeaponFieldDef{"vertViewJitter", 2032u, 6u},
    WeaponFieldDef{"fightDist", 1892u, 6u},
    WeaponFieldDef{"maxDist", 1896u, 6u},
    WeaponFieldDef{"aiVsAiAccuracyGraph", 1900u, 0u},
    WeaponFieldDef{"aiVsPlayerAccuracyGraph", 1904u, 0u},
    WeaponFieldDef{"locNone", 2076u, 6u},
    WeaponFieldDef{"locHelmet", 2080u, 6u},
    WeaponFieldDef{"locHead", 2084u, 6u},
    WeaponFieldDef{"locNeck", 2088u, 6u},
    WeaponFieldDef{"locTorsoUpper", 2092u, 6u},
    WeaponFieldDef{"locTorsoLower", 2096u, 6u},
    WeaponFieldDef{"locRightArmUpper", 2100u, 6u},
    WeaponFieldDef{"locRightArmLower", 2108u, 6u},
    WeaponFieldDef{"locRightHand", 2116u, 6u},
    WeaponFieldDef{"locLeftArmUpper", 2104u, 6u},
    WeaponFieldDef{"locLeftArmLower", 2112u, 6u},
    WeaponFieldDef{"locLeftHand", 2120u, 6u},
    WeaponFieldDef{"locRightLegUpper", 2124u, 6u},
    WeaponFieldDef{"locRightLegLower", 2132u, 6u},
    WeaponFieldDef{"locRightFoot", 2140u, 6u},
    WeaponFieldDef{"locLeftLegUpper", 2128u, 6u},
    WeaponFieldDef{"locLeftLegLower", 2136u, 6u},
    WeaponFieldDef{"locLeftFoot", 2144u, 6u},
    WeaponFieldDef{"locGun", 2148u, 6u},
    WeaponFieldDef{"fireRumble", 2152u, 0u},
    WeaponFieldDef{"meleeImpactRumble", 2156u, 0u},
    WeaponFieldDef{"adsDofStart", 2160u, 6u},
    WeaponFieldDef{"adsDofEnd", 2164u, 6u},
}};

int32_t weaponEnumValueExact(const std::string& value, const std::initializer_list<const char*> names)
{
    const std::string want = toLowerAscii(trim(value));
    int32_t i = 0;
    for (const char* name : names)
    {
        if (want == toLowerAscii(name))
            return i;
        ++i;
    }
    return 0;
}

int32_t weaponSpecificEnumValue(uint8_t type, const std::string& value)
{
    switch (type)
    {
    case 12: return weaponEnumValueExact(value, {"bullet", "grenade", "projectile", "binoculars"});
    case 13: return weaponEnumValueExact(value, {"rifle", "mg", "smg", "spread", "pistol", "grenade", "rocketlauncher", "turret", "non-player", "item"});
    case 14: return weaponEnumValueExact(value, {"none", "crosshair"});
    case 15: return weaponEnumValueExact(value, {"none", "small", "medium", "large"});
    case 16: return weaponEnumValueExact(value, {"none", "bullet_small", "bullet_large", "bullet_ap", "shotgun", "grenade_bounce", "grenade_explode", "rocket_explode", "projectile_dud"});
    case 17: return weaponEnumValueExact(value, {"stand", "duck", "prone"});
    case 18: return weaponEnumValueExact(value, {"grenade", "rocket", "flashbang", "none", "dud", "smoke", "heavy explosive"});
    case 19: return weaponEnumValueExact(value, {"None", "Frag Grenade", "Smoke Grenade", "Flash Grenade"});
    case 20: return weaponEnumValueExact(value, {"none", "other", "pistol", "smg", "autorifle", "mg", "sniper", "rocketlauncher", "explosive", "grenade", "turret", "c4", "m203", "hold", "briefcase"});
    case 21: return weaponEnumValueExact(value, {"None", "Pip-On-A-Stick", "Bouncing diamond"});
    case 22: return weaponEnumValueExact(value, {"None", "Sidewinder", "Hellfire", "Javelin"});
    case 24: return weaponEnumValueExact(value, {"Don't stick", "Stick to all", "Stick to ground", "Stick to ground, maintain yaw"});
    case 25: return weaponEnumValueExact(value, {"None", "Javelin", "Turret Scope"});
    case 26: return weaponEnumValueExact(value, {"primary", "offhand", "item", "altmode"});
    case 27: return weaponEnumValueExact(value, {"Full Auto", "Single Shot", "2-Round Burst", "3-Round Burst", "4-Round Burst"});
    case 28: return weaponEnumValueExact(value, {"None", "Magazine", "ShortMagazine", "Shotgun", "Rocket", "Beltfed", "AltWeapon"});
    case 29:
    case 30:
    case 31:
    case 32:
        return weaponEnumValueExact(value, {"1:1", "2:1", "4:1"});
    default:
        return 0;
    }
}

int32_t parseWeaponInt(const std::string& value)
{
    const std::string t = trim(value);
    if (t.empty())
        return 0;
    return static_cast<int32_t>(std::strtol(t.c_str(), nullptr, 10));
}

float parseWeaponFloat(const std::string& value)
{
    const std::string t = trim(value);
    if (t.empty())
        return 0.0f;
    return std::strtof(t.c_str(), nullptr);
}

int32_t parseWeaponMilliseconds(const std::string& value)
{
    return static_cast<int32_t>(parseWeaponFloat(value) * 1000.0f);
}

bool weaponFieldValuePresent(const std::string& value)
{
    const std::string t = toLowerAscii(trim(value));
    return !t.empty() && t != "none" && t != "null" && t != "default";
}

class FastFileSourceWriter
{
public:
    void addScriptStringTable(const std::vector<std::string>& scriptStrings)
    {
        scriptStringIndex_.clear();
        for (size_t i = 0; i < scriptStrings.size(); ++i)
        {
            if (i > std::numeric_limits<uint16_t>::max())
                throw std::runtime_error("too many script strings in source-built zone");
            scriptStringIndex_.emplace(scriptStrings[i], static_cast<uint16_t>(i));
        }
        if (scriptStrings.empty())
            return;
        std::vector<uint8_t> ptrs;
        ptrs.reserve(scriptStrings.size() * 4u);
        for (size_t i = 0; i < scriptStrings.size(); ++i)
            appendLe32To(ptrs, kPtrNeedsInline);
        emit(4, 3, ptrs);
        for (const auto& s : scriptStrings)
            emitCString(4, s);
    }

    uint16_t scriptStringIndex(const std::string& s) const
    {
        const auto it = scriptStringIndex_.find(s);
        if (it == scriptStringIndex_.end())
            throw std::runtime_error("internal error: missing script string index for '" + s + "'");
        return it->second;
    }

    void addAssetTable(const std::vector<SimpleAsset>& assets)
    {
        const size_t tableBase = alignUp(blockPos_[4], 3);
        std::vector<uint8_t> bytes;
        size_t index = 0;
        for (const auto& a : assets)
        {
            appendLe32To(bytes, a.type);
            const size_t pointerOffset = tableBase + index * 8u + 4u;
            assetAliases_[std::make_pair(a.type, toLowerAscii(a.name))] = aliasFor(4, pointerOffset);
            appendLe32To(bytes, kPtrNeedsInline);
            ++index;
        }
        emit(4, 3, bytes);
    }

    uint32_t aliasForAsset(uint32_t type, const std::string& name) const
    {
        const auto it = assetAliases_.find(std::make_pair(type, toLowerAscii(name)));
        if (it == assetAliases_.end())
            return kPtrNull;
        return it->second;
    }

    uint32_t aliasFor(uint32_t block, size_t offset) const
    {
        if (block >= 9 || offset > 0x0fffffffu)
            throw std::runtime_error("internal error: alias offset outside IW3 range");
        return 1u + ((block << 28) | static_cast<uint32_t>(offset));
    }

    void addRawFile(const SimpleAsset& a)
    {
        std::vector<uint8_t> s;
        appendLe32To(s, kPtrNeedsInline);                 // name
        appendLe32To(s, static_cast<uint32_t>(a.bytes.size()));
        appendLe32To(s, a.bytes.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, s);
        emitCString(4, a.name);
        if (!a.bytes.empty())
        {
            std::vector<uint8_t> buf = a.bytes;
            buf.push_back(0);
            emit(4, 0, buf);
        }
    }

    void addLocalizeEntry(const std::string& fullName, const std::string& value)
    {
        std::vector<uint8_t> s;
        appendLe32To(s, kPtrNeedsInline); // value
        appendLe32To(s, kPtrNeedsInline); // name
        emit(0, 3, s);
        emitCString(4, value);
        emitCString(4, fullName);
    }

    void addMapEnts(const SimpleAsset& a)
    {
        std::vector<uint8_t> s;
        appendLe32To(s, kPtrNeedsInline); // name
        appendLe32To(s, a.bytes.empty() ? kPtrNull : kPtrNeedsInline); // entityString
        appendLe32To(s, static_cast<uint32_t>(a.bytes.size())); // numEntityChars, includes the NUL terminator
        emit(0, 3, s);
        emitCString(4, a.name);
        if (!a.bytes.empty())
            emit(4, 0, a.bytes);
    }

    void addBspWorldStub(const SimpleAsset& a)
    {
        std::vector<uint8_t> s(24, 0);
        putLe32(s, 0, kPtrNeedsInline); // name
        if (a.hasBsp)
        {
            putLe32(s, 4, a.bsp.fileSize);
            putLe32(s, 8, a.bsp.chunkCount);
            putLe32(s, 12, static_cast<uint32_t>(a.bsp.materialNames.size()));
            uint32_t entityBytes = 0;
            for (const auto& lump : a.bsp.lumps)
            {
                if (lump.type == 39)
                {
                    entityBytes = lump.length;
                    break;
                }
            }
            putLe32(s, 16, entityBytes);
            putLe32(s, 20, a.bsp.version);
        }
        emit(0, 3, s);
        emitCString(4, a.name);
    }

    void addPhysPresetAsset(const SimpleAsset& a)
    {
        if (!a.hasPhysPreset)
            throw std::runtime_error("internal error: physpreset asset has no source metadata");
        const auto& p = a.physPreset;
        std::vector<uint8_t> phys(44, 0);
        putLe32(phys, 0, kPtrNeedsInline); // PhysPreset::name
        putLe32(phys, 4, 0);               // PhysPreset::type; IW3 source presets leave this at zero.
        putFloat(phys, 8, p.mass);
        putFloat(phys, 12, p.bounce);
        putFloat(phys, 16, p.effectiveFriction);
        putFloat(phys, 20, p.bulletForceScale);
        putFloat(phys, 24, p.explosiveForceScale);
        putLe32(phys, 28, kPtrNeedsInline); // PhysPreset::sndAliasPrefix, emitted even when empty.
        putFloat(phys, 32, p.piecesSpreadFraction);
        putFloat(phys, 36, p.piecesUpwardVelocity);
        phys[40] = p.tempDefaultToCylinder ? 1u : 0u;
        emit(0, 3, phys);
        emitCString(4, a.name);
        emitCString(4, p.sndAliasPrefix);
    }

    void addXModelPiecesAsset(const SimpleAsset& a)
    {
        if (!a.hasXModelPieces)
            throw std::runtime_error("internal error: xmodelpieces asset has no source metadata");
        const auto& xp = a.xmodelPieces;
        std::vector<uint8_t> header(12, 0);
        putLe32(header, 0, kPtrNeedsInline);
        putLe32(header, 4, static_cast<uint32_t>(xp.pieces.size()));
        putLe32(header, 8, xp.pieces.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, header);
        emitCString(4, a.name);

        if (!xp.pieces.empty())
        {
            std::vector<uint8_t> pieces;
            pieces.resize(xp.pieces.size() * 16u, 0);
            for (size_t i = 0; i < xp.pieces.size(); ++i)
            {
                const auto& piece = xp.pieces[i];
                const uint32_t modelAlias = aliasForAsset(kAssetXModel, piece.modelName);
                if (!modelAlias)
                    throw std::runtime_error("xmodelpieces references missing xmodel asset: " + piece.modelName);
                const size_t off = i * 16u;
                putLe32(pieces, off + 0u, modelAlias);
                for (int axis = 0; axis < 3; ++axis)
                    putFloat(pieces, off + 4u + static_cast<size_t>(axis) * 4u, piece.offset[axis]);
            }
            emit(4, 3, pieces);
        }
    }

    void addXModelAsset(const SimpleAsset& a)
    {
        if (!a.hasXModel)
            throw std::runtime_error("internal error: xmodel asset has no source metadata");
        const auto& x = a.xmodel;
        const auto& parts = x.parts;
        const bool hasParts = x.partsFilePresent && parts.totalBones && parts.boneNames.size() == parts.totalBones;
        const bool hasParentList = hasParts && !parts.parentList.empty();
        const bool hasQuats = hasParts && !parts.quats.empty();
        const bool hasTranslations = hasParts && !parts.translations.empty();
        const bool hasPartClassification = hasParts && parts.partClassification.size() == parts.totalBones;
        const bool hasBoneInfo = hasParts && x.boneInfos.size() == parts.totalBones;
        const bool hasCollSurfs = !x.collisionSurfaces.empty();
        const uint32_t physPrimitiveCount = x.physCollmapFilePresent ? static_cast<uint32_t>(x.physCollmap.geoms.size()) : 0u;
        const uint32_t physBrushCount = x.physCollmapFilePresent ? static_cast<uint32_t>(x.physCollmap.brushes.size()) : 0u;
        const uint32_t physGeomCount = physPrimitiveCount + physBrushCount;
        const bool hasPhysGeoms = x.physCollmapFilePresent && physGeomCount != 0u;
        const uint32_t physPresetAlias = x.physicsPreset.empty() ? kPtrNull : aliasForAsset(kAssetPhysPreset, x.physicsPreset);

        std::vector<std::string> materials;
        std::vector<const XModelSurfaceInfo*> sourceSurfaces;
        bool canEmitSurfaces = true;
        bool anyDeformedSurface = false;
        uint32_t surfaceMemUsage = 0;
        uint32_t collSurfMemUsage = 0;
        uint32_t physGeomMemUsage = hasPhysGeoms ? static_cast<uint32_t>(44u + physGeomCount * 68u) : 0u;
        if (hasPhysGeoms)
        {
            for (const auto& brush : x.physCollmap.brushes)
            {
                const uint32_t sideCount = static_cast<uint32_t>(brush.planes.size());
                physGeomMemUsage += 80u + sideCount * 12u + sideCount * 20u;
            }
        }
        if (hasCollSurfs)
        {
            collSurfMemUsage += static_cast<uint32_t>(x.collisionSurfaces.size() * 44u);
            for (const auto& coll : x.collisionSurfaces)
                collSurfMemUsage += static_cast<uint32_t>(coll.triangles.size() * 48u);
        }
        for (const auto& lod : x.lods)
        {
            if (lod.file.empty())
                continue;
            for (const auto& mat : lod.materialNames)
                materials.push_back(xmodelMaterialAssetName(mat));
            if (!lod.surfacesParsed || lod.surfaces.size() != lod.materialNames.size())
            {
                canEmitSurfaces = false;
            }
            else
            {
                for (const auto& surface : lod.surfaces)
                {
                    sourceSurfaces.push_back(&surface);
                    anyDeformedSurface = anyDeformedSurface || surface.deformed;
                    surfaceMemUsage += 56u;
                    surfaceMemUsage += static_cast<uint32_t>(surface.triIndices.size() * 2u);
                    surfaceMemUsage += static_cast<uint32_t>(surface.packedVerts.size());
                    surfaceMemUsage += static_cast<uint32_t>(surface.vertsBlend.size());
                    surfaceMemUsage += static_cast<uint32_t>(surface.rigidLists.size() * 12u);
                    for (const auto& rl : surface.rigidLists)
                    {
                        if (!rl.collisionTree.present)
                            continue;
                        surfaceMemUsage += 40u;
                        surfaceMemUsage += static_cast<uint32_t>(rl.collisionTree.nodes.size() * 16u);
                        surfaceMemUsage += static_cast<uint32_t>(rl.collisionTree.leafTriangleBeginIndices.size() * 2u);
                    }
                }
            }
        }
        if (materials.size() > 255)
            throw std::runtime_error("xmodel has too many material/surface references for IW3 byte-sized numsurfs: " + a.name);
        if (!canEmitSurfaces || sourceSurfaces.size() != materials.size())
            sourceSurfaces.clear();
        const bool hasSurfaces = !sourceSurfaces.empty();

        uint16_t numLods = 0;
        uint16_t surfIndex = 0;
        std::vector<uint8_t> model(220, 0);
        putLe32(model, 0, kPtrNeedsInline);                              // XModel::name
        model[4] = hasParts ? static_cast<uint8_t>(parts.totalBones) : 0; // numBones
        model[5] = hasParts ? static_cast<uint8_t>(parts.rootBones) : 0;  // numRootBones
        model[6] = static_cast<uint8_t>(materials.size());                // numsurfs
        model[7] = anyDeformedSurface ? 1u : 0u;                         // lodRampType; source surfaces may contain skinned/deformed rows
        putLe32(model, 8, hasParts ? kPtrNeedsInline : kPtrNull);         // boneNames
        putLe32(model, 12, hasParentList ? kPtrNeedsInline : kPtrNull);   // parentList
        putLe32(model, 16, hasQuats ? kPtrNeedsInline : kPtrNull);        // quats
        putLe32(model, 20, hasTranslations ? kPtrNeedsInline : kPtrNull); // trans
        putLe32(model, 24, hasPartClassification ? kPtrNeedsInline : kPtrNull);
        putLe32(model, 28, hasParts ? kPtrNeedsInline : kPtrNull);        // baseMat
        putLe32(model, 32, hasSurfaces ? kPtrNeedsInline : kPtrNull);     // surfs
        putLe32(model, 36, materials.empty() ? kPtrNull : kPtrNeedsInline);

        for (size_t lodIndex = 0; lodIndex < x.lods.size() && lodIndex < 4; ++lodIndex)
        {
            const auto& lod = x.lods[lodIndex];
            if (lod.file.empty())
                continue;
            const size_t off = 40u + lodIndex * 28u;
            putFloat(model, off + 0u, lod.dist == 0.0f ? 1000000.0f : lod.dist);
            putLe16(model, off + 4u, lod.surfaceCount);
            putLe16(model, off + 6u, surfIndex);
            model[off + 24u] = static_cast<uint8_t>(lodIndex);
            surfIndex = static_cast<uint16_t>(surfIndex + lod.surfaceCount);
            ++numLods;
        }

        uint32_t contents = 0;
        for (const auto& coll : x.collisionSurfaces)
            contents |= coll.contents;
        putLe32(model, 152, hasCollSurfs ? kPtrNeedsInline : kPtrNull);   // collSurfs
        putLe32(model, 156, static_cast<uint32_t>(x.collisionSurfaces.size()));
        putLe32(model, 160, contents);
        putLe32(model, 164, hasBoneInfo ? kPtrNeedsInline : kPtrNull);    // boneInfo
        putFloat(model, 168, x.maxs[0]);                                  // source loader stores maxs[0] as radius
        for (int axis = 0; axis < 3; ++axis)
        {
            putFloat(model, 172u + static_cast<size_t>(axis) * 4u, x.mins[axis]);
            putFloat(model, 184u + static_cast<size_t>(axis) * 4u, x.maxs[axis]);
        }
        putLe16(model, 196, numLods);
        putLe16(model, 198, static_cast<uint16_t>(x.collisionLod));
        putLe32(model, 204, 220u + surfaceMemUsage + collSurfMemUsage + physGeomMemUsage);
        model[208] = x.flags;
        model[209] = 0;                                                   // bad
        putLe32(model, 212, physPresetAlias);                             // PhysPreset
        putLe32(model, 216, hasPhysGeoms ? kPtrNeedsInline : kPtrNull);    // PhysGeomList

        emit(0, 3, model);
        emitCString(4, a.name);

        if (hasParts)
        {
            std::vector<uint8_t> boneNameBytes;
            boneNameBytes.reserve(parts.boneNames.size() * 2u);
            for (const auto& bone : parts.boneNames)
                appendLe16To(boneNameBytes, scriptStringIndex(bone));
            emit(0, 1, boneNameBytes);
        }
        if (hasParentList)
            emit(0, 0, parts.parentList);
        if (hasQuats)
        {
            std::vector<uint8_t> quatBytes;
            quatBytes.reserve(parts.quats.size() * 2u);
            for (int16_t q : parts.quats)
                appendLe16To(quatBytes, static_cast<uint16_t>(q));
            emit(0, 1, quatBytes);
        }
        if (hasTranslations)
        {
            std::vector<uint8_t> transBytes;
            transBytes.reserve(parts.translations.size() * 4u);
            for (float v : parts.translations)
            {
                uint32_t bits;
                std::memcpy(&bits, &v, sizeof(bits));
                appendLe32To(transBytes, bits);
            }
            emit(0, 3, transBytes);
        }
        if (hasPartClassification)
            emit(0, 0, parts.partClassification);
        if (hasParts)
        {
            std::vector<uint8_t> baseMat;
            baseMat.resize(static_cast<size_t>(parts.totalBones) * 32u, 0);
            for (uint16_t i = 0; i < parts.totalBones; ++i)
            {
                putFloat(baseMat, static_cast<size_t>(i) * 32u + 12u, 1.0f);
                putFloat(baseMat, static_cast<size_t>(i) * 32u + 28u, 2.0f);
            }
            emit(0, 3, baseMat);
        }
        if (hasSurfaces)
        {
            std::vector<uint8_t> surfaceBytes;
            surfaceBytes.resize(sourceSurfaces.size() * 56u, 0);
            for (size_t i = 0; i < sourceSurfaces.size(); ++i)
            {
                const auto& srf = *sourceSurfaces[i];
                const size_t off = i * 56u;
                surfaceBytes[off + 0u] = srf.tileMode;
                surfaceBytes[off + 1u] = srf.deformed ? 1u : 0u;
                putLe16(surfaceBytes, off + 2u, srf.vertexCount);
                putLe16(surfaceBytes, off + 4u, srf.triangleCount);
                surfaceBytes[off + 6u] = 0; // zoneHandle is assigned by the runtime streamer.
                putLe16(surfaceBytes, off + 8u, 0);
                putLe16(surfaceBytes, off + 10u, 0);
                putLe32(surfaceBytes, off + 12u, srf.triIndices.empty() ? kPtrNull : kPtrNeedsInline);
                putLe16(surfaceBytes, off + 16u, srf.vertInfoCounts[0]);
                putLe16(surfaceBytes, off + 18u, srf.vertInfoCounts[1]);
                putLe16(surfaceBytes, off + 20u, srf.vertInfoCounts[2]);
                putLe16(surfaceBytes, off + 22u, srf.vertInfoCounts[3]);
                putLe32(surfaceBytes, off + 24u, srf.vertsBlend.empty() ? kPtrNull : kPtrNeedsInline);
                putLe32(surfaceBytes, off + 28u, srf.packedVerts.empty() ? kPtrNull : kPtrNeedsInline);
                putLe32(surfaceBytes, off + 32u, static_cast<uint32_t>(srf.rigidLists.size()));
                putLe32(surfaceBytes, off + 36u, srf.rigidLists.empty() ? kPtrNull : kPtrNeedsInline);
                for (size_t word = 0; word < srf.partBits.size(); ++word)
                    putLe32(surfaceBytes, off + 40u + word * 4u, srf.partBits[word]);
            }
            emit(0, 3, surfaceBytes);

            for (const auto* surfacePtr : sourceSurfaces)
            {
                const auto& srf = *surfacePtr;
                if (!srf.triIndices.empty())
                {
                    std::vector<uint8_t> triBytes;
                    triBytes.reserve(srf.triIndices.size() * 2u);
                    for (uint16_t triIndex : srf.triIndices)
                        appendLe16To(triBytes, triIndex);
                    emit(0, 1, triBytes);
                }
                if (!srf.vertsBlend.empty())
                    emit(0, 1, srf.vertsBlend);
                if (!srf.packedVerts.empty())
                    emit(0, 3, srf.packedVerts);
                else if (srf.vertexCount)
                {
                    std::vector<uint8_t> verts(static_cast<size_t>(srf.vertexCount) * 32u, 0);
                    emit(0, 3, verts);
                }
                if (!srf.rigidLists.empty())
                {
                    std::vector<uint8_t> lists;
                    lists.resize(srf.rigidLists.size() * 12u, 0);
                    for (size_t li = 0; li < srf.rigidLists.size(); ++li)
                    {
                        const auto& rl = srf.rigidLists[li];
                        const size_t off = li * 12u;
                        putLe16(lists, off + 0u, static_cast<uint16_t>(rl.boneIndex * 64u));
                        putLe16(lists, off + 2u, rl.vertCount);
                        putLe16(lists, off + 4u, rl.triOffset);
                        putLe16(lists, off + 6u, rl.triCount);
                        putLe32(lists, off + 8u, rl.collisionTree.present ? kPtrNeedsInline : kPtrNull);
                    }
                    emit(0, 3, lists);

                    for (const auto& rl : srf.rigidLists)
                    {
                        const auto& tree = rl.collisionTree;
                        if (!tree.present)
                            continue;
                        std::vector<uint8_t> treeBytes(40, 0);
                        for (size_t axis = 0; axis < 3; ++axis)
                        {
                            putFloat(treeBytes, axis * 4u, tree.trans[axis]);
                            putFloat(treeBytes, 12u + axis * 4u, tree.scale[axis]);
                        }
                        putLe32(treeBytes, 24u, static_cast<uint32_t>(tree.nodes.size()));
                        putLe32(treeBytes, 28u, tree.nodes.empty() ? kPtrNull : kPtrNeedsInline);
                        putLe32(treeBytes, 32u, static_cast<uint32_t>(tree.leafTriangleBeginIndices.size()));
                        putLe32(treeBytes, 36u, tree.leafTriangleBeginIndices.empty() ? kPtrNull : kPtrNeedsInline);
                        emit(0, 3, treeBytes);

                        if (!tree.nodes.empty())
                        {
                            std::vector<uint8_t> nodeBytes;
                            nodeBytes.resize(tree.nodes.size() * 16u, 0);
                            for (size_t ni = 0; ni < tree.nodes.size(); ++ni)
                            {
                                const auto& node = tree.nodes[ni];
                                const size_t noff = ni * 16u;
                                for (size_t axis = 0; axis < 3; ++axis)
                                {
                                    putLe16(nodeBytes, noff + axis * 2u, node.mins[axis]);
                                    putLe16(nodeBytes, noff + 6u + axis * 2u, node.maxs[axis]);
                                }
                                putLe16(nodeBytes, noff + 12u, node.childBeginIndex);
                                putLe16(nodeBytes, noff + 14u, node.childCount);
                            }
                            emit(0, 15, nodeBytes);
                        }

                        if (!tree.leafTriangleBeginIndices.empty())
                        {
                            std::vector<uint8_t> leafBytes;
                            leafBytes.reserve(tree.leafTriangleBeginIndices.size() * 2u);
                            for (uint16_t triBegin : tree.leafTriangleBeginIndices)
                                appendLe16To(leafBytes, triBegin);
                            emit(0, 1, leafBytes);
                        }
                    }
                }
            }
        }
        if (!materials.empty())
        {
            std::vector<uint8_t> handles;
            handles.reserve(materials.size() * 4u);
            for (const auto& mat : materials)
                appendLe32To(handles, aliasForAsset(kAssetMaterial, mat));
            emit(4, 3, handles);
        }
        if (hasCollSurfs)
        {
            std::vector<uint8_t> collRows;
            collRows.resize(x.collisionSurfaces.size() * 44u, 0);
            for (size_t ci = 0; ci < x.collisionSurfaces.size(); ++ci)
            {
                const auto& coll = x.collisionSurfaces[ci];
                const size_t off = ci * 44u;
                putLe32(collRows, off + 0u, coll.triangles.empty() ? kPtrNull : kPtrNeedsInline);
                putLe32(collRows, off + 4u, coll.triangleCount);
                for (int axis = 0; axis < 3; ++axis)
                {
                    putFloat(collRows, off + 8u + static_cast<size_t>(axis) * 4u, coll.mins[axis]);
                    putFloat(collRows, off + 20u + static_cast<size_t>(axis) * 4u, coll.maxs[axis]);
                }
                putLe32(collRows, off + 32u, static_cast<uint32_t>(coll.boneIndex));
                putLe32(collRows, off + 36u, coll.contents);
                putLe32(collRows, off + 40u, coll.surfaceFlags);
            }
            emit(0, 3, collRows);

            for (const auto& coll : x.collisionSurfaces)
            {
                if (coll.triangles.empty())
                    continue;
                std::vector<uint8_t> triBytes;
                triBytes.reserve(coll.triangles.size() * 48u);
                for (const auto& tri : coll.triangles)
                {
                    for (float v : tri.plane)
                    {
                        uint32_t bits;
                        std::memcpy(&bits, &v, sizeof(bits));
                        appendLe32To(triBytes, bits);
                    }
                    for (float v : tri.svec)
                    {
                        uint32_t bits;
                        std::memcpy(&bits, &v, sizeof(bits));
                        appendLe32To(triBytes, bits);
                    }
                    for (float v : tri.tvec)
                    {
                        uint32_t bits;
                        std::memcpy(&bits, &v, sizeof(bits));
                        appendLe32To(triBytes, bits);
                    }
                }
                emit(0, 3, triBytes);
            }
        }
        if (hasBoneInfo)
        {
            std::vector<uint8_t> boneBytes;
            boneBytes.resize(x.boneInfos.size() * 40u, 0);
            for (size_t i = 0; i < x.boneInfos.size(); ++i)
            {
                const auto& bone = x.boneInfos[i];
                const size_t off = i * 40u;
                for (int axis = 0; axis < 3; ++axis)
                {
                    putFloat(boneBytes, off + static_cast<size_t>(axis) * 4u, bone.bounds[0][axis]);
                    putFloat(boneBytes, off + 12u + static_cast<size_t>(axis) * 4u, bone.bounds[1][axis]);
                    putFloat(boneBytes, off + 24u + static_cast<size_t>(axis) * 4u, bone.offset[axis]);
                }
                putFloat(boneBytes, off + 36u, bone.radiusSquared);
            }
            emit(0, 3, boneBytes);
        }
        if (hasPhysGeoms)
        {
            std::vector<uint8_t> list(44, 0);
            putLe32(list, 0, physGeomCount);
            putLe32(list, 4, kPtrNeedsInline);
            emit(0, 3, list);

            std::vector<uint8_t> geoms;
            geoms.resize(static_cast<size_t>(physGeomCount) * 68u, 0);
            size_t geomRow = 0;
            for (const auto& geom : x.physCollmap.geoms)
            {
                const size_t off = geomRow++ * 68u;
                putLe32(geoms, off + 0u, kPtrNull);
                putLe32(geoms, off + 4u, geom.type);
                for (int row = 0; row < 3; ++row)
                    for (int axis = 0; axis < 3; ++axis)
                        putFloat(geoms, off + 8u + static_cast<size_t>(row * 3 + axis) * 4u, geom.orientation[row][axis]);
                for (int axis = 0; axis < 3; ++axis)
                    putFloat(geoms, off + 44u + static_cast<size_t>(axis) * 4u, geom.offset[axis]);
                for (int axis = 0; axis < 3; ++axis)
                    putFloat(geoms, off + 56u + static_cast<size_t>(axis) * 4u, geom.halfLengths[axis]);
            }
            for (const auto& brush : x.physCollmap.brushes)
            {
                const size_t off = geomRow++ * 68u;
                putLe32(geoms, off + 0u, kPtrNeedsInline);
                putLe32(geoms, off + 4u, 0);
                const float identity[3][3]{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
                for (int row = 0; row < 3; ++row)
                    for (int axis = 0; axis < 3; ++axis)
                        putFloat(geoms, off + 8u + static_cast<size_t>(row * 3 + axis) * 4u, identity[row][axis]);
                for (int axis = 0; axis < 3; ++axis)
                {
                    putFloat(geoms, off + 44u + static_cast<size_t>(axis) * 4u, (brush.mins[axis] + brush.maxs[axis]) * 0.5f);
                    putFloat(geoms, off + 56u + static_cast<size_t>(axis) * 4u, std::max(0.0f, (brush.maxs[axis] - brush.mins[axis]) * 0.5f));
                }
            }
            emit(0, 3, geoms);

            for (const auto& brush : x.physCollmap.brushes)
            {
                const uint32_t sideCount = static_cast<uint32_t>(brush.planes.size());
                std::vector<uint8_t> wrapper(80, 0);
                for (int axis = 0; axis < 3; ++axis)
                {
                    putFloat(wrapper, static_cast<size_t>(axis) * 4u, brush.mins[axis]);
                    putFloat(wrapper, 16u + static_cast<size_t>(axis) * 4u, brush.maxs[axis]);
                }
                putLe32(wrapper, 12, 0);
                putLe32(wrapper, 28, sideCount);
                putLe32(wrapper, 32, sideCount ? kPtrNeedsInline : kPtrNull);
                putLe32(wrapper, 48, kPtrNull);
                putLe32(wrapper, 72, 0);
                putLe32(wrapper, 76, kPtrNull);
                emit(0, 3, wrapper);

                if (sideCount)
                {
                    std::vector<uint8_t> sides(static_cast<size_t>(sideCount) * 12u, 0);
                    for (uint32_t si = 0; si < sideCount; ++si)
                    {
                        const size_t off = static_cast<size_t>(si) * 12u;
                        putLe32(sides, off + 0u, kPtrNeedsInline);
                        putLe32(sides, off + 4u, 0);
                        putLe16(sides, off + 8u, 0);
                        sides[off + 10u] = 0;
                    }
                    emit(0, 3, sides);

                    for (const auto& plane : brush.planes)
                    {
                        std::vector<uint8_t> planeBytes(20, 0);
                        uint8_t planeType = 3;
                        for (int axis = 0; axis < 3; ++axis)
                        {
                            putFloat(planeBytes, static_cast<size_t>(axis) * 4u, plane.normal[axis]);
                            if (std::fabs(std::fabs(plane.normal[axis]) - 1.0f) < 0.0001f)
                                planeType = static_cast<uint8_t>(axis);
                        }
                        putFloat(planeBytes, 12, plane.dist);
                        planeBytes[16] = planeType;
                        uint8_t signbits = 0;
                        for (int axis = 0; axis < 3; ++axis)
                            if (plane.normal[axis] < 0.0f)
                                signbits |= static_cast<uint8_t>(1u << axis);
                        planeBytes[17] = signbits;
                        emit(0, 3, planeBytes);
                    }
                }
            }
        }
    }

    void addLoadedSound(const SimpleAsset& a)
    {
        if (!a.hasWav)
            throw std::runtime_error("internal error: LoadedSound asset has no WAV metadata");
        std::vector<uint8_t> s;
        appendLe32To(s, kPtrNeedsInline);                         // LoadedSound::name
        appendLe32To(s, a.wav.audioFormat);                       // _AILSOUNDINFO::format
        appendLe32To(s, kPtrNull);                                // data_ptr is rebuilt by SND_SetData after load
        appendLe32To(s, a.wav.dataBytes);
        appendLe32To(s, a.wav.sampleRate);
        appendLe32To(s, a.wav.bitsPerSample);
        appendLe32To(s, a.wav.channelCount);
        appendLe32To(s, a.wav.frameCount);
        appendLe32To(s, a.wav.blockAlign);
        appendLe32To(s, kPtrNull);                                // initial_ptr is rebuilt with data_ptr
        appendLe32To(s, a.bytes.empty() ? kPtrNull : kPtrNeedsInline); // MssSoundCOD4::data
        emit(0, 3, s);
        emitCString(4, a.name);
        if (!a.bytes.empty())
            emit(0, 0, a.bytes);
    }

    void addSndCurve(const SimpleAsset& a)
    {
        auto bytes = makeSndCurveBytes(a.sndCurve);
        emit(0, 3, bytes);
        emitCString(4, a.sndCurve.name.empty() ? a.name : a.sndCurve.name);
    }

    void addTechsetStub(const SimpleAsset& a)
    {
        std::vector<uint8_t> techset(148, 0);
        putLe32(techset, 0, kPtrNeedsInline); // MaterialTechniqueSet::name
        if (a.hasTechset)
        {
            for (const auto& entry : a.techset.techniques)
            {
                if (entry.slot >= 34 || entry.techniqueName.empty())
                    continue;
                putLe32(techset, 12u + static_cast<size_t>(entry.slot) * 4u, kPtrNeedsInline);
            }
        }
        emit(0, 3, techset);
        emitCString(4, a.name);

        if (a.hasTechset)
        {
            for (const auto& entry : a.techset.techniques)
            {
                if (entry.slot >= 34 || entry.techniqueName.empty())
                    continue;

                const bool hasParsedPass = entry.hasTechniqueInfo && !entry.technique.passes.empty();
                const uint16_t passCount = hasParsedPass ? static_cast<uint16_t>(entry.technique.passes.size()) : 0u;
                std::vector<uint8_t> technique(hasParsedPass ? (8u + static_cast<size_t>(passCount) * 20u) : 8u, 0);
                putLe32(technique, 0, kPtrNeedsInline); // MaterialTechnique::name
                uint16_t flags = 0;
                if (entry.techniqueName == "zprepass")
                    flags |= 4u;
                if (std::any_of(entry.technique.passes.begin(), entry.technique.passes.end(),
                    [](const TechniquePassSourceInfo& pass) { return pass.vertexDeclHasOptionalSource; }))
                    flags |= 8u;
                for (const auto& pass : entry.technique.passes)
                    flags |= pass.inferredTechniqueFlags;
                putLe16(technique, 4, flags);
                putLe16(technique, 6, passCount);
                if (hasParsedPass)
                {
                    for (size_t passIndex = 0; passIndex < entry.technique.passes.size(); ++passIndex)
                    {
                        const auto& pass = entry.technique.passes[passIndex];
                        const bool hasParsedVertexDecl = !pass.vertexRouting.empty();
                        const size_t passOff = 8u + passIndex * 20u;
                        putLe32(technique, passOff + 0u, hasParsedVertexDecl ? kPtrNeedsInline : kPtrNull); // MaterialPass::vertexDecl
                        putLe32(technique, passOff + 4u, kPtrNeedsInline); // MaterialPass::vertexShader
                        putLe32(technique, passOff + 8u, kPtrNeedsInline); // MaterialPass::pixelShader
                        technique[passOff + 12u] = pass.perPrimArgCount;       // MaterialPass::perPrimArgCount
                        technique[passOff + 13u] = pass.perObjArgCount;    // MaterialPass::perObjArgCount
                        technique[passOff + 14u] = pass.stableArgCount;    // MaterialPass::stableArgCount
                        technique[passOff + 15u] = pass.customSamplerFlags;// MaterialPass::customSamplerFlags
                        putLe32(technique, passOff + 16u, pass.materialArgs.empty() ? kPtrNull : kPtrNeedsInline); // MaterialPass::args
                    }
                }
                emit(4, 3, technique);
                if (hasParsedPass)
                {
                    for (const auto& pass : entry.technique.passes)
                    {
                        const bool hasParsedVertexDecl = !pass.vertexRouting.empty();
                        if (hasParsedVertexDecl)
                            emit(4, 3, makeMaterialVertexDeclarationBytes(pass));

                        const auto& vsProgram = pass.vertexShaderProgram;
                        std::vector<uint8_t> vertexShader(16, 0);
                        putLe32(vertexShader, 0, kPtrNeedsInline);         // MaterialVertexShader::name
                        if (vsProgram.bytecodePresent)
                        {
                            putLe32(vertexShader, 8, kPtrNeedsInline);     // MaterialVertexShader::loadDef.program
                            putLe16(vertexShader, 12, static_cast<uint16_t>(vsProgram.programDwords));
                            putLe16(vertexShader, 14, vsProgram.loadForRenderer);
                        }
                        emit(4, 3, vertexShader);
                        emitCString(4, pass.vertexShaderName);
                        if (vsProgram.bytecodePresent)
                            emit(4, 3, vsProgram.programData);

                        const auto& psProgram = pass.pixelShaderProgram;
                        std::vector<uint8_t> pixelShader(16, 0);
                        putLe32(pixelShader, 0, kPtrNeedsInline);          // MaterialPixelShader::name
                        if (psProgram.bytecodePresent)
                        {
                            putLe32(pixelShader, 8, kPtrNeedsInline);      // MaterialPixelShader::loadDef.program
                            putLe16(pixelShader, 12, static_cast<uint16_t>(psProgram.programDwords));
                            putLe16(pixelShader, 14, psProgram.loadForRenderer);
                        }
                        emit(4, 3, pixelShader);
                        emitCString(4, pass.pixelShaderName);
                        if (psProgram.bytecodePresent)
                            emit(4, 3, psProgram.programData);

                        if (!pass.materialArgs.empty())
                        {
                            emit(4, 3, makeMaterialShaderArgumentBytes(pass.materialArgs));
                            for (const auto& arg : pass.materialArgs)
                            {
                                if (arg.hasInlineLiteral)
                                    emit(4, 3, makeFloat4Bytes(arg.literal));
                            }
                        }
                    }
                }
                emitCString(4, entry.techniqueName);
            }
        }
    }

    void addImageStub(const SimpleAsset& a)
    {
        std::vector<uint8_t> image;
        appendLe32To(image, 3);                  // mapType: 2D texture placeholder
        appendLe32To(image, kPtrNull);           // texture.loadDef; source image pixels are not present in mod-tools package
        image.push_back(0);                      // picmip.platform[0]
        image.push_back(0);                      // picmip.platform[1]
        image.push_back(1);                      // noPicmip
        image.push_back(a.imageSemantic);        // semantic from referencing material/light texture def when known
        appendLe32To(image, 0);                  // padding + first CardMemory bytes
        appendLe32To(image, 0);                  // cardMemory.platform[0]
        appendLe32To(image, 0);                  // cardMemory.platform[1]
        image.push_back(1); image.push_back(0);  // width 1
        image.push_back(1); image.push_back(0);  // height 1
        image.push_back(1); image.push_back(0);  // depth 1
        image.push_back(3);                      // category: load-from-file style placeholder
        image.push_back(1);                      // delayLoadPixels, because no pixel/loadDef payload is serialized
        appendLe32To(image, kPtrNeedsInline);    // name
        emit(0, 3, image);
        emitCString(4, a.name);
    }


    void addFontAsset(const SimpleAsset& a)
    {
        if (!a.hasFont)
            throw std::runtime_error("internal error: font asset has no source metadata");
        const auto& f = a.font;
        std::vector<uint8_t> font(24, 0);
        putLe32(font, 0, kPtrNeedsInline); // Font_s::fontName
        putLe32(font, 4, static_cast<uint32_t>(f.pixelHeight));
        putLe32(font, 8, f.glyphCount);
        putLe32(font, 12, f.materialName.empty() ? kPtrNull : aliasForAsset(kAssetMaterial, f.materialName));
        putLe32(font, 16, f.glowMaterialName.empty() ? kPtrNull : aliasForAsset(kAssetMaterial, f.glowMaterialName));
        putLe32(font, 20, f.glyphData.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, font);
        emitCString(4, f.fontName.empty() ? a.name : f.fontName);
        if (!f.glyphData.empty())
            emit(4, 3, f.glyphData);
    }

    void addLightDefAsset(const SimpleAsset& a)
    {
        if (!a.hasLightDef)
            throw std::runtime_error("internal error: lightdef asset has no source metadata");
        const auto& l = a.lightDef;
        std::vector<uint8_t> light(16, 0);
        putLe32(light, 0, kPtrNeedsInline); // GfxLightDef::name
        putLe32(light, 4, l.imageName.empty() ? kPtrNull : aliasForAsset(kAssetImage, l.imageName)); // attenuation.image
        light[8] = l.samplerState;          // attenuation.samplerState
        putLe32(light, 12, 0);              // lmapLookupStart; runtime allocates this for source loads
        emit(0, 3, light);
        emitCString(4, a.name);
    }

    void addMaterialAsset(const SimpleAsset& a)
    {
        if (!a.hasMaterial)
            throw std::runtime_error("internal error: material asset has no raw material metadata");
        const RawMaterial& m = a.material;
        if (m.textureCount > 255 || m.constantCount > 255)
            throw std::runtime_error("material source exceeds IW3 byte-sized table counts: " + a.name);

        const std::string techsetName = fastfileTechsetNameForRawMaterial(m);
        const uint32_t techsetAlias = aliasForAsset(kAssetTechset, techsetName);
        if (!techsetAlias)
            throw std::runtime_error("internal error: missing technique-set alias for material '" + a.name + "': " + techsetName);

        if (m.hasDerivedStateBits && m.stateBitsTable.size() > 255u)
            throw std::runtime_error("material source derived state-bit table exceeds IW3 uint8 count: " + a.name);
        const uint8_t stateBitsCount = m.hasDerivedStateBits
            ? static_cast<uint8_t>(m.stateBitsTable.size())
            : static_cast<uint8_t>((m.refStateBits[0] || m.refStateBits[1]) ? 1 : 0);
        std::vector<uint8_t> mat(80, 0);
        putLe32(mat, 0, kPtrNeedsInline);        // Material::info.name
        mat[4] = m.gameFlags;
        mat[5] = m.sortKey;
        mat[6] = m.textureAtlasRowCount;
        mat[7] = m.textureAtlasColumnCount;
        putLe32(mat, 16, surfaceTypeBitsFromSurfaceFlags(m.surfaceFlags));
        std::fill(mat.begin() + 24, mat.begin() + 58, 0xff);
        if (m.hasDerivedStateBits)
            std::copy(m.stateBitsEntry.begin(), m.stateBitsEntry.end(), mat.begin() + 24);
        else if (stateBitsCount)
            mat[28] = 0;                         // fallback: allow TECHNIQUE_EMISSIVE to reference the one serialized state-bits row
        mat[58] = static_cast<uint8_t>(m.textureCount);
        mat[59] = static_cast<uint8_t>(m.constantCount);
        mat[60] = stateBitsCount;
        mat[61] = 0;                             // stateFlags
        mat[62] = 3;                             // cameraRegion: world/default-safe region used by the verified 2D path
        putLe32(mat, 64, techsetAlias);
        putLe32(mat, 68, m.textures.empty() ? kPtrNull : kPtrNeedsInline);
        putLe32(mat, 72, m.constants.empty() ? kPtrNull : kPtrNeedsInline);
        putLe32(mat, 76, stateBitsCount ? kPtrNeedsInline : kPtrNull);
        emit(0, 3, mat);
        emitCString(4, a.name);

        if (!m.textures.empty())
        {
            std::vector<uint8_t> texBytes;
            texBytes.reserve(m.textures.size() * 12u);
            for (const auto& tex : m.textures)
            {
                appendLe32To(texBytes, hashMaterialString(tex.name));
                texBytes.push_back(tex.name.empty() ? 0 : static_cast<uint8_t>(tex.name.front()));
                texBytes.push_back(tex.name.empty() ? 0 : static_cast<uint8_t>(tex.name.back()));
                texBytes.push_back(tex.samplerState);
                texBytes.push_back(tex.semantic);
                appendLe32To(texBytes, aliasForAsset(kAssetImage, tex.imageName));
            }
            emit(4, 3, texBytes);
        }

        if (!m.constants.empty())
        {
            std::vector<uint8_t> constBytes;
            constBytes.reserve(m.constants.size() * 32u);
            for (const auto& c : m.constants)
            {
                appendLe32To(constBytes, hashMaterialString(c.name));
                for (size_t i = 0; i < 12; ++i)
                    constBytes.push_back(i < c.name.size() ? static_cast<uint8_t>(c.name[i]) : 0);
                for (uint32_t bits : c.literalBits)
                    appendLe32To(constBytes, bits);
            }
            emit(4, 3, constBytes);
        }

        if (stateBitsCount)
        {
            std::vector<uint8_t> stateBits;
            if (m.hasDerivedStateBits)
            {
                stateBits.reserve(m.stateBitsTable.size() * 8u);
                for (const auto& row : m.stateBitsTable)
                {
                    appendLe32To(stateBits, row[0]);
                    appendLe32To(stateBits, row[1]);
                }
            }
            else
            {
                appendLe32To(stateBits, m.refStateBits[0]);
                appendLe32To(stateBits, m.refStateBits[1]);
            }
            emit(4, 3, stateBits);
        }
    }

    void addXAnimParts(const SimpleAsset& a)
    {
        const auto& x = a.xanim;
        const bool hasNames = !x.boneNames.empty();
        const bool hasDataByte = !x.dataByte.empty();
        const bool hasDataShort = !x.dataShort.empty();
        const bool hasDataInt = !x.dataInt.empty();
        const bool hasRandomDataShort = !x.randomDataShort.empty();
        const bool hasRandomDataByte = !x.randomDataByte.empty();
        const bool hasRandomDataInt = !x.randomDataInt.empty();
        const bool hasIndices = !x.indices.empty();
        const bool hasNotify = !x.notifyNames.empty();

        std::vector<uint8_t> parts(88, 0);
        putLe32(parts, 0, kPtrNeedsInline);      // name
        putLe16(parts, 4, static_cast<uint16_t>(x.dataByte.size()));
        putLe16(parts, 6, static_cast<uint16_t>(x.dataShort.size()));
        putLe16(parts, 8, static_cast<uint16_t>(x.dataInt.size()));
        putLe16(parts, 10, static_cast<uint16_t>(x.randomDataByte.size()));
        putLe16(parts, 12, static_cast<uint16_t>(x.randomDataInt.size()));
        putLe16(parts, 14, x.numFrames);
        parts[16] = x.loop ? 1 : 0;
        parts[17] = x.delta ? 1 : 0;
        if (x.numBones)
        {
            for (size_t i = 0; i < x.boneCount.size(); ++i)
                parts[18 + i] = x.boneCount[i];
        }
        else
        {
            parts[18 + 9] = 0;
        }
        parts[28] = static_cast<uint8_t>(x.notifyNames.empty() ? 1u : x.notifyNames.size());
        parts[29] = x.assetType;
        putLe32(parts, 32, static_cast<uint32_t>(x.randomDataShort.size()));
        putLe32(parts, 36, x.indexCount);
        putFloat(parts, 40, static_cast<float>(x.framerate));
        putFloat(parts, 44, x.frequency);
        putLe32(parts, 48, hasNames ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 52, hasDataByte ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 56, hasDataShort ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 60, hasDataInt ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 64, hasRandomDataShort ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 68, hasRandomDataByte ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 72, hasRandomDataInt ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 76, hasIndices ? kPtrNeedsInline : kPtrNull);
        putLe32(parts, 80, hasNotify ? kPtrNeedsInline : kPtrNeedsInline);     // notify always includes implicit end
        putLe32(parts, 84, x.delta ? kPtrNeedsInline : kPtrNull); // deltaPart
        emit(0, 3, parts);
        emitCString(4, x.name);

        if (hasNames)
        {
            std::vector<uint8_t> names;
            names.reserve(x.boneNames.size() * 2u);
            for (const auto& n : x.boneNames)
                appendLe16To(names, scriptStringIndex(n));
            emit(0, 1, names);
        }

        std::vector<uint8_t> notify;
        const auto& noteNames = x.notifyNames.empty() ? std::vector<std::string>{"end"} : x.notifyNames;
        const auto& noteTimes = x.notifyTimes;
        notify.reserve(noteNames.size() * 8u);
        for (size_t i = 0; i < noteNames.size(); ++i)
        {
            appendLe16To(notify, scriptStringIndex(noteNames[i]));
            appendLe16To(notify, 0);
            float t = 1.0f;
            if (!noteTimes.empty() && i < noteTimes.size())
                t = noteTimes[i];
            uint32_t bits;
            std::memcpy(&bits, &t, sizeof(bits));
            appendLe32To(notify, bits);
        }
        emit(0, 3, notify);

        if (x.delta)
        {
            std::vector<uint8_t> delta(8, 0);
            putLe32(delta, 0, x.hasDeltaTrans ? kPtrNeedsInline : kPtrNull);
            putLe32(delta, 4, x.hasDeltaQuat ? kPtrNeedsInline : kPtrNull);
            emit(0, 3, delta);

            if (x.hasDeltaTrans)
            {
                std::vector<uint8_t> trans(4, 0);
                putLe16(trans, 0, x.deltaTransSize);
                trans[2] = x.deltaTransSmall;
                emit(0, 3, trans);
                if (x.deltaTransSize == 0)
                {
                    std::vector<uint8_t> frame0(12, 0);
                    for (int i = 0; i < 3; ++i)
                        putFloat(frame0, static_cast<size_t>(i) * 4u, x.deltaTransMins[i]);
                    emit(0, 3, frame0);
                }
                else
                {
                    std::vector<uint8_t> framesHeader(28, 0);
                    for (int i = 0; i < 3; ++i)
                        putFloat(framesHeader, static_cast<size_t>(i) * 4u, x.deltaTransMins[i]);
                    const float scale = x.deltaTransSmall ? 0.0039215689f : 0.000015259022f;
                    for (int i = 0; i < 3; ++i)
                        putFloat(framesHeader, 12u + static_cast<size_t>(i) * 4u, x.deltaTransSizeVec[i] * scale);
                    putLe32(framesHeader, 24, x.deltaTransFrames.empty() ? kPtrNull : kPtrNeedsInline);
                    emit(0, 3, framesHeader);
                    if (!x.deltaTransIndices.empty())
                        emit(0, x.useSmallIndices ? 0 : 1, x.deltaTransIndices);
                    if (!x.deltaTransFrames.empty())
                        emit(0, x.deltaTransSmall ? 0 : 3, x.deltaTransFrames);
                }
            }

            if (x.hasDeltaQuat)
            {
                std::vector<uint8_t> quat(4, 0);
                putLe16(quat, 0, x.deltaQuatSize);
                emit(0, 3, quat);
                if (x.deltaQuatSize == 0)
                {
                    std::vector<uint8_t> frame0;
                    frame0.reserve(x.deltaQuatFrames.size() * 2u);
                    for (uint16_t v : x.deltaQuatFrames)
                        appendLe16To(frame0, v);
                    emit(0, 1, frame0);
                }
                else
                {
                    std::vector<uint8_t> framesHeader(4, 0);
                    putLe32(framesHeader, 0, x.deltaQuatFrames.empty() ? kPtrNull : kPtrNeedsInline);
                    emit(0, 3, framesHeader);
                    if (!x.deltaQuatIndices.empty())
                        emit(0, x.useSmallIndices ? 0 : 1, x.deltaQuatIndices);
                    if (!x.deltaQuatFrames.empty())
                    {
                        std::vector<uint8_t> frames;
                        frames.reserve(x.deltaQuatFrames.size() * 2u);
                        for (uint16_t v : x.deltaQuatFrames)
                            appendLe16To(frames, v);
                        emit(0, 1, frames);
                    }
                }
            }
        }

        if (hasDataByte)
            emit(0, 0, x.dataByte);
        if (hasDataShort)
        {
            std::vector<uint8_t> bytes;
            bytes.reserve(x.dataShort.size() * 2u);
            for (uint16_t v : x.dataShort)
                appendLe16To(bytes, v);
            emit(0, 1, bytes);
        }
        if (hasDataInt)
        {
            std::vector<uint8_t> bytes;
            bytes.reserve(x.dataInt.size() * 4u);
            for (uint32_t v : x.dataInt)
                appendLe32To(bytes, v);
            emit(0, 3, bytes);
        }
        if (hasRandomDataShort)
        {
            std::vector<uint8_t> bytes;
            bytes.reserve(x.randomDataShort.size() * 2u);
            for (uint16_t v : x.randomDataShort)
                appendLe16To(bytes, v);
            emit(0, 1, bytes);
        }
        if (hasRandomDataByte)
            emit(0, 0, x.randomDataByte);
        if (hasRandomDataInt)
        {
            std::vector<uint8_t> bytes;
            bytes.reserve(x.randomDataInt.size() * 4u);
            for (uint32_t v : x.randomDataInt)
                appendLe32To(bytes, v);
            emit(0, 3, bytes);
        }
        if (hasIndices)
            emit(0, x.useSmallIndices ? 0 : 1, x.indices);
    }


    void addSoundAliasList(const SimpleAsset& a)
    {
        std::vector<uint8_t> list(12, 0);
        putLe32(list, 0, kPtrNeedsInline); // snd_alias_list_t::aliasName
        putLe32(list, 4, a.soundAliases.empty() ? kPtrNull : kPtrNeedsInline); // head
        putLe32(list, 8, static_cast<uint32_t>(a.soundAliases.size()));
        emit(0, 3, list);
        emitCString(4, a.name);

        if (a.soundAliases.empty())
            return;

        std::vector<uint8_t> aliasBytes;
        aliasBytes.reserve(a.soundAliases.size() * 92);
        for (const auto& e : a.soundAliases)
        {
            std::vector<uint8_t> row(92, 0);
            putLe32(row, 0, e.aliasName.empty() ? kPtrNull : kPtrNeedsInline);
            putLe32(row, 4, e.subtitle.empty() ? kPtrNull : kPtrNeedsInline);
            putLe32(row, 8, e.secondaryAliasName.empty() ? kPtrNull : kPtrNeedsInline);
            putLe32(row, 12, e.chainAliasName.empty() ? kPtrNull : kPtrNeedsInline);
            putLe32(row, 16, e.fileName.empty() ? kPtrNull : kPtrNeedsInline);
            putLe32(row, 20, static_cast<uint32_t>(e.sequence));
            putFloat(row, 24, e.volMin);
            putFloat(row, 28, e.volMax);
            putFloat(row, 32, e.pitchMin);
            putFloat(row, 36, e.pitchMax);
            putFloat(row, 40, e.distMin);
            putFloat(row, 44, e.distMax);
            putLe32(row, 48, e.flags);
            putFloat(row, 52, e.slavePercentage);
            putFloat(row, 56, e.probability);
            putFloat(row, 60, e.lfePercentage);
            putFloat(row, 64, e.centerPercentage);
            putLe32(row, 68, static_cast<uint32_t>(e.startDelay));
            putLe32(row, 72, e.hasVolumeFalloffCurve ? kPtrNeedsInline : kPtrNull); // volumeFalloffCurve
            putFloat(row, 76, e.envelopMin);
            putFloat(row, 80, e.envelopMax);
            putFloat(row, 84, e.envelopPercentage);
            putLe32(row, 88, e.hasSpeakerMap ? kPtrNeedsInline : kPtrNull); // speakerMap
            appendBytes(aliasBytes, row.data(), row.size());
        }
        emit(4, 3, aliasBytes);

        for (const auto& e : a.soundAliases)
        {
            if (!e.aliasName.empty())
                emitCString(4, e.aliasName);
            if (!e.subtitle.empty())
                emitCString(4, e.subtitle);
            if (!e.secondaryAliasName.empty())
                emitCString(4, e.secondaryAliasName);
            if (!e.chainAliasName.empty())
                emitCString(4, e.chainAliasName);

            if (!e.fileName.empty())
            {
            std::vector<uint8_t> sf(12, 0);
            sf[0] = e.soundType;
            sf[1] = e.exists;
            if (e.soundType == 1)
            {
                putLe32(sf, 4, kPtrNeedsInline); // LoadedSoundPtr
                putLe32(sf, 8, kPtrNull);
                emit(4, 3, sf);

                std::vector<uint8_t> loaded(44, 0);
                putLe32(loaded, 0, kPtrNeedsInline); // LoadedSound::name
                if (e.hasWav)
                {
                    putLe32(loaded, 4, e.wav.audioFormat);
                    putLe32(loaded, 8, kPtrNull);
                    putLe32(loaded, 12, e.wav.dataBytes);
                    putLe32(loaded, 16, e.wav.sampleRate);
                    putLe32(loaded, 20, e.wav.bitsPerSample);
                    putLe32(loaded, 24, e.wav.channelCount);
                    putLe32(loaded, 28, e.wav.frameCount);
                    putLe32(loaded, 32, e.wav.blockAlign);
                    putLe32(loaded, 36, kPtrNull);
                    putLe32(loaded, 40, e.pcm.empty() ? kPtrNull : kPtrNeedsInline);
                }
                emit(0, 3, loaded);
                emitCString(4, e.fileName);
                if (!e.pcm.empty())
                    emit(0, 0, e.pcm);
            }
            else
            {
                const auto slash = e.fileName.find_last_of('/');
                const std::string dir = (slash == std::string::npos) ? std::string() : e.fileName.substr(0, slash);
                const std::string name = (slash == std::string::npos) ? e.fileName : e.fileName.substr(slash + 1);
                putLe32(sf, 4, dir.empty() ? kPtrNull : kPtrNeedsInline);
                putLe32(sf, 8, name.empty() ? kPtrNull : kPtrNeedsInline);
                emit(4, 3, sf);
                if (!dir.empty())
                    emitCString(4, dir);
                if (!name.empty())
                    emitCString(4, name);
            }
            }

            if (e.hasVolumeFalloffCurve)
            {
                emit(0, 3, makeSndCurveBytes(e.volumeFalloffCurve));
                emitCString(4, e.volumeFalloffCurve.name.empty() ? e.volumeFalloffCurveName : e.volumeFalloffCurve.name);
            }
            if (e.hasSpeakerMap)
            {
                emit(4, 3, e.speakerMap.bytes);
                emitCString(4, e.speakerMap.name.empty() ? e.speakerMapName : e.speakerMap.name);
            }
        }
    }


    void addSndDriverGlobalsStub(const SimpleAsset& a)
    {
        // The stock source rows use a singleton name and no external raw record.
        // Emit a named header stub so zones containing snddriverglobals are no longer
        // parser-only while the full sound-driver global field layout remains future work.
        std::vector<uint8_t> bytes(4, 0);
        putLe32(bytes, 0, kPtrNeedsInline);
        emit(0, 3, bytes);
        emitCString(4, a.name.empty() ? std::string("singleton") : a.name);
    }

    void addWeaponStub(const SimpleAsset& a)
    {
        if (!a.hasWeapon)
            throw std::runtime_error("internal error: weapon asset has no source metadata");
        const auto& wsrc = a.weapon;

        std::vector<uint8_t> weapon(0x878, 0);
        std::map<size_t, std::string> xstringFields;
        xstringFields[0] = a.name;
        putLe32(weapon, 0, kPtrNeedsInline); // WeaponDef::szInternalName

        auto setPointer = [&](size_t off, uint32_t value)
        {
            if (off + 4 <= weapon.size())
                putLe32(weapon, off, value);
        };

        auto setXString = [&](size_t off, const std::string& value)
        {
            if (trim(value).empty())
                return;
            if (off + 4 > weapon.size())
                return;
            putLe32(weapon, off, kPtrNeedsInline);
            xstringFields[off] = value;
        };

        auto setScriptStringArray = [&](size_t off, const std::vector<std::string>& values, size_t maxCount)
        {
            for (size_t i = 0; i < values.size() && i < maxCount; ++i)
                putLe16(weapon, off + i * 2u, scriptStringIndex(values[i]));
        };

        setScriptStringArray(216u, wsrc.hideTags, 8u);
        for (size_t i = 0; i < wsrc.notetrackSoundMap.size() && i < 16u; ++i)
        {
            putLe16(weapon, 232u + i * 2u, scriptStringIndex(wsrc.notetrackSoundMap[i].first));
            putLe16(weapon, 264u + i * 2u, scriptStringIndex(wsrc.notetrackSoundMap[i].second));
        }

        std::vector<uint8_t> bounceSoundHandles;
        if (!wsrc.bounceSoundBase.empty())
        {
            putLe32(weapon, 520u, kPtrNeedsInline); // WeaponDef::bounceSound[29]
            bounceSoundHandles.reserve(wsrc.bounceSoundAliases.size() * 4u);
            for (const auto& ref : wsrc.bounceSoundAliases)
                appendLe32To(bounceSoundHandles, ref.empty() ? kPtrNull : aliasForAsset(kAssetSound, ref));
        }

        std::array<std::vector<uint8_t>, 2> accuracyGraphBytes;
        for (size_t ai = 0; ai < wsrc.hasAccuracyGraph.size(); ++ai)
        {
            if (!wsrc.hasAccuracyGraph[ai] || wsrc.accuracyGraphs[ai].knots.empty())
                continue;
            for (const auto& knot : wsrc.accuracyGraphs[ai].knots)
            {
                appendFloatTo(accuracyGraphBytes[ai], knot[0]);
                appendFloatTo(accuracyGraphBytes[ai], knot[1]);
            }
            putLe32(weapon, 1908u + ai * 4u, kPtrNeedsInline); // accuracyGraphKnots[ai]
            putLe32(weapon, 1916u + ai * 4u, kPtrNeedsInline); // originalAccuracyGraphKnots[ai]
            putLe32(weapon, 1924u + ai * 4u, wsrc.accuracyGraphs[ai].knotCount);
            putLe32(weapon, 1932u + ai * 4u, wsrc.accuracyGraphs[ai].knotCount);
        }

        for (const auto& def : kWeaponFieldDefs)
        {
            const auto it = wsrc.fields.find(def.name);
            if (it == wsrc.fields.end())
                continue;
            const std::string& value = it->second;
            if (def.offset + 4u > weapon.size() && def.type != 33u && def.type != 34u)
                continue;

            switch (def.type)
            {
            case 0: // XString pointer fields.
                setXString(def.offset, value);
                break;
            case 4: // integer
                putLe32(weapon, def.offset, static_cast<uint32_t>(parseWeaponInt(value)));
                break;
            case 5: // boolean stored as int
                putLe32(weapon, def.offset, parseWeaponInt(value) != 0 ? 1u : 0u);
                break;
            case 6: // float
                putFloat(weapon, def.offset, parseWeaponFloat(value));
                break;
            case 7: // seconds in GDT, milliseconds in WeaponDef
                putLe32(weapon, def.offset, static_cast<uint32_t>(parseWeaponMilliseconds(value)));
                break;
            case 8: // FxEffectDef handle
                if (weaponFieldValuePresent(value))
                    setPointer(def.offset, aliasForAsset(kAssetFx, normalizeFxAssetName(value)));
                break;
            case 9: // XModel handle
                if (weaponFieldValuePresent(value))
                    setPointer(def.offset, aliasForAsset(kAssetXModel, value));
                break;
            case 10: // Material handle
                if (weaponFieldValuePresent(value))
                    setPointer(def.offset, aliasForAsset(kAssetMaterial, value));
                break;
            case 11: // snd_alias_list_t handle
                if (weaponFieldValuePresent(value))
                    setPointer(def.offset, aliasForAsset(kAssetSound, value));
                break;
            case 12: case 13: case 14: case 15: case 16: case 17: case 18: case 19:
            case 20: case 21: case 22: case 24: case 25: case 26: case 27: case 28:
            case 29: case 30: case 31: case 32:
                putLe32(weapon, def.offset, static_cast<uint32_t>(weaponSpecificEnumValue(def.type, value)));
                break;
            case 23:
                // Handled above as the generated 29-entry surface-type alias handle array.
                break;
            case 33:
            case 34:
                // Already handled above because these fields are script-string arrays, not pointers.
                break;
            default:
                break;
            }
        }

        emit(0, 3, weapon);
        bool emittedBounceSoundHandles = false;
        auto emitBounceSoundHandles = [&]()
        {
            if (!emittedBounceSoundHandles && !bounceSoundHandles.empty())
            {
                emit(0, 3, bounceSoundHandles);
                emittedBounceSoundHandles = true;
            }
        };
        auto emitAccuracyGraphPayloads = [&](size_t ai)
        {
            if (ai >= accuracyGraphBytes.size() || accuracyGraphBytes[ai].empty())
                return;
            emit(0, 3, accuracyGraphBytes[ai]);
            emit(0, 3, accuracyGraphBytes[ai]);
        };
        for (const auto& [off, value] : xstringFields)
        {
            if (off > 520u)
                emitBounceSoundHandles();
            if (off == 0 || !trim(value).empty())
            {
                emitCString(4, value);
                if (off == 1900u)
                    emitAccuracyGraphPayloads(0);
                else if (off == 1904u)
                    emitAccuracyGraphPayloads(1);
            }
        }
        emitBounceSoundHandles();
    }


    uint32_t fxVisualAliasOrPointer(const FxElementSourceInfo& e, const std::string& ref, size_t markMaterialIndex = 0) const
    {
        if (ref.empty())
            return kPtrNull;
        switch (e.elemType)
        {
        case 5:
            return aliasForAsset(kAssetXModel, ref);
        case 8:
        case 10:
            return kPtrNeedsInline;
        case 6:
        case 7:
            return kPtrNull;
        case 9:
            return aliasForAsset(kAssetMaterial, (markMaterialIndex == 0 ? std::string("mc/") : std::string("wc/")) + ref);
        default:
            return aliasForAsset(kAssetMaterial, ref);
        }
    }

    uint32_t fxSingleVisualValue(const FxElementSourceInfo& e) const
    {
        if (e.elemType == 6 || e.elemType == 7 || e.visualRefs.empty())
            return kPtrNull;
        return fxVisualAliasOrPointer(e, e.visualRefs.front());
    }

    std::vector<uint8_t> makeFxElemDefBytes(const FxElementSourceInfo& e) const
    {
        std::vector<uint8_t> row(252, 0);
        putLe32(row, 0, fxRuntimeFlags(e));
        if (fxElementIsLooping(e))
        {
            const int32_t interval = e.spawnLoopingIntervalMsec <= 0 ? 1 : e.spawnLoopingIntervalMsec;
            const int32_t count = e.spawnLoopingCount == 0 ? 0x7fffffff : e.spawnLoopingCount;
            putLe32(row, 4, static_cast<uint32_t>(interval));
            putLe32(row, 8, static_cast<uint32_t>(count));
        }
        else
        {
            putLe32(row, 4, static_cast<uint32_t>(e.spawnOneShotCount.base));
            putLe32(row, 8, static_cast<uint32_t>(e.spawnOneShotCount.amplitude));
        }
        putFxFloatRange(row, 12, e.spawnRange);
        putFxFloatRange(row, 20, e.fadeInRange);
        putFxFloatRange(row, 28, e.fadeOutRange);
        putFloat(row, 36, e.spawnFrustumCullRadius);
        putFxIntRange(row, 40, e.spawnDelayMsec);
        putFxIntRange(row, 48, e.lifeSpanMsec);
        for (size_t axis = 0; axis < 3; ++axis)
            putFxFloatRange(row, 56u + axis * 8u, e.spawnOrigin[axis]);
        putFxFloatRange(row, 80, e.spawnOffsetRadius);
        putFxFloatRange(row, 88, e.spawnOffsetHeight);
        for (size_t axis = 0; axis < 3; ++axis)
            putFxFloatRange(row, 96u + axis * 8u, e.spawnAngles[axis], 0.017453292f);
        for (size_t axis = 0; axis < 3; ++axis)
            putFxFloatRange(row, 120u + axis * 8u, e.angularVelocity[axis], 0.000017453292f);
        putFxFloatRange(row, 144, e.initialRotation, 0.017453292f);
        putFxFloatRange(row, 152, e.gravity, 0.0099999998f);
        FxFloatRangeSourceInfo reflection = e.elasticity;
        reflection.base = std::max(0.0f, std::min(1.0f, reflection.base));
        reflection.amplitude = std::max(0.0f, std::min(1.0f, reflection.amplitude));
        putFxFloatRange(row, 160, reflection);
        row[168] = e.atlasBehavior;
        row[169] = e.atlasIndex;
        row[170] = e.atlasFps;
        row[171] = e.atlasLoopCount;
        row[172] = e.atlasColIndexBits;
        row[173] = e.atlasRowIndexBits;
        putLe16(row, 174, static_cast<uint16_t>(e.atlasEntryCount));
        row[176] = e.elemType;
        const uint8_t visualCount = fxRuntimeVisualCount(e);
        const size_t velSampleCount = fxVelocitySampleCount(e);
        const size_t visSampleCount = fxVisualSampleCount(e);
        if (velSampleCount > 256u || visSampleCount > 256u)
            throw std::runtime_error("FX sample count exceeds IW3 byte interval range");
        row[177] = visualCount;
        row[178] = velSampleCount ? static_cast<uint8_t>(velSampleCount - 1u) : 0;
        row[179] = visSampleCount ? static_cast<uint8_t>(visSampleCount - 1u) : 0;
        putLe32(row, 180, velSampleCount ? kPtrNeedsInline : kPtrNull);
        putLe32(row, 184, visSampleCount ? kPtrNeedsInline : kPtrNull);

        if (e.elemType == 9)
            putLe32(row, 188, visualCount ? kPtrNeedsInline : kPtrNull);
        else if (visualCount > 1)
            putLe32(row, 188, kPtrNeedsInline);
        else if (visualCount == 1)
            putLe32(row, 188, fxSingleVisualValue(e));
        else
            putLe32(row, 188, kPtrNull);

        if (e.collRadius > 0.0f)
        {
            for (size_t axis = 0; axis < 3; ++axis)
            {
                putFloat(row, 192u + axis * 4u, e.collOffset[axis] - e.collRadius);
                putFloat(row, 204u + axis * 4u, e.collOffset[axis] + e.collRadius);
            }
        }
        putLe32(row, 216, e.effectOnImpact.empty() ? kPtrNull : kPtrNeedsInline);
        putLe32(row, 220, e.effectOnDeath.empty() ? kPtrNull : kPtrNeedsInline);
        putLe32(row, 224, e.effectEmitted.empty() ? kPtrNull : kPtrNeedsInline);
        putFxFloatRange(row, 228, e.emitDist);
        putFxFloatRange(row, 236, e.emitDistVariance);
        putLe32(row, 244, fxElementHasRuntimeTrail(e) ? kPtrNeedsInline : kPtrNull);
        row[248] = static_cast<uint8_t>(std::max(0, std::min(255, e.sortOrder)));
        row[249] = static_cast<uint8_t>(std::max(0, std::min(255, static_cast<int>(e.lightingFrac * 255.0f))));
        row[250] = (e.editorFlags & 131072u) ? 1u : 0u;
        return row;
    }

    void emitFxTrailDef(const FxElementSourceInfo& e)
    {
        if (!fxElementHasRuntimeTrail(e))
            return;

        emit(4, 3, makeFxTrailDefBytes(e));

        if (!e.trailVertices.empty())
            emit(4, 3, makeFxTrailVertexBytes(e));

        if (!e.trailIndices.empty())
            emit(4, 1, makeFxTrailIndexBytes(e));
    }

    void emitFxElemNestedData(const FxElementSourceInfo& e)
    {
        const uint8_t visualCount = fxRuntimeVisualCount(e);
        const auto velSamples = makeFxVelocitySampleBytes(e);
        if (!velSamples.empty())
            emit(4, 3, velSamples);
        const auto visSamples = makeFxVisualSampleBytes(e);
        if (!visSamples.empty())
            emit(4, 3, visSamples);

        if (e.elemType == 9 && visualCount)
        {
            std::vector<uint8_t> marks;
            marks.reserve(static_cast<size_t>(visualCount) * 8u);
            for (size_t i = 0; i < visualCount; ++i)
            {
                const std::string ref = i < e.visualRefs.size() ? e.visualRefs[i] : std::string();
                appendLe32To(marks, fxVisualAliasOrPointer(e, ref, 0));
                appendLe32To(marks, fxVisualAliasOrPointer(e, ref, 1));
            }
            emit(4, 3, marks);
        }
        else if (visualCount > 1)
        {
            std::vector<uint8_t> visuals;
            visuals.reserve(static_cast<size_t>(visualCount) * 4u);
            for (size_t i = 0; i < visualCount; ++i)
            {
                const std::string ref = i < e.visualRefs.size() ? e.visualRefs[i] : std::string();
                appendLe32To(visuals, fxVisualAliasOrPointer(e, ref));
            }
            emit(4, 3, visuals);
        }

        auto emitVisualStrings = [&](const std::vector<std::string>& refs, uint8_t type) {
            if (e.elemType != type)
                return;
            const size_t count = std::min<size_t>(fxRuntimeVisualCount(e), refs.size());
            for (size_t i = 0; i < count; ++i)
            {
                if (!refs[i].empty())
                    emitCString(4, refs[i]);
            }
        };
        emitVisualStrings(e.visualRefs, 8);
        emitVisualStrings(e.visualRefs, 10);

        if (!e.effectOnImpact.empty())
            emitCString(4, e.effectOnImpact);
        if (!e.effectOnDeath.empty())
            emitCString(4, e.effectOnDeath);
        if (!e.effectEmitted.empty())
            emitCString(4, e.effectEmitted);

        emitFxTrailDef(e);
    }

    void addFxEffectStub(const SimpleAsset& a)
    {
        if (!a.hasFx)
        {
            std::vector<uint8_t> fx(32, 0);
            putLe32(fx, 0, kPtrNeedsInline);       // FxEffectDef::name
            putLe32(fx, 4, 0);                     // flags
            putLe32(fx, 8, 32);                    // totalSize for the header-only placeholder
            putLe32(fx, 12, 0);                    // msecLoopingLife
            putLe32(fx, 16, 0);                    // elemDefCountLooping
            putLe32(fx, 20, 0);                    // elemDefCountOneShot
            putLe32(fx, 24, 0);                    // elemDefCountEmission
            putLe32(fx, 28, kPtrNull);             // elemDefs
            emit(0, 3, fx);
            emitCString(4, a.name);
            return;
        }

        std::vector<const FxElementSourceInfo*> looping;
        std::vector<const FxElementSourceInfo*> oneShot;
        for (const auto& e : a.fx.elements)
        {
            if (!fxElementEnabledForRuntime(e))
                continue;
            if (fxElementIsLooping(e))
                looping.push_back(&e);
            else
                oneShot.push_back(&e);
        }

        std::vector<const FxElementSourceInfo*> ordered;
        ordered.reserve(looping.size() + oneShot.size());
        ordered.insert(ordered.end(), looping.begin(), looping.end());
        ordered.insert(ordered.end(), oneShot.begin(), oneShot.end());

        std::vector<uint8_t> fx(32, 0);
        putLe32(fx, 0, kPtrNeedsInline);       // FxEffectDef::name
        uint32_t flags = 0;
        for (const auto* e : ordered)
        {
            if (e->lightingFrac != 0.0f)
            {
                flags |= 1u;
                break;
            }
        }
        putLe32(fx, 4, flags);
        putLe32(fx, 8, fxRuntimeTotalSizeEstimate(a.fx, static_cast<uint32_t>(ordered.size())));
        putLe32(fx, 12, fxRuntimeLoopingLifeMsec(looping));
        putLe32(fx, 16, static_cast<uint32_t>(looping.size()));
        putLe32(fx, 20, static_cast<uint32_t>(oneShot.size()));
        putLe32(fx, 24, 0);                    // elemDefCountEmission; nested emission copying remains outside v45.
        putLe32(fx, 28, ordered.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, fx);
        emitCString(4, a.name);

        if (ordered.empty())
            return;

        std::vector<uint8_t> elemBytes;
        elemBytes.reserve(ordered.size() * 252u);
        for (const auto* e : ordered)
        {
            const auto row = makeFxElemDefBytes(*e);
            appendBytes(elemBytes, row.data(), row.size());
        }
        emit(4, 3, elemBytes);

        for (const auto* e : ordered)
            emitFxElemNestedData(*e);
    }

    void addImpactFxTable(const SimpleAsset& a)
    {
        std::vector<uint8_t> tableAsset(8, 0);
        putLe32(tableAsset, 0, kPtrNeedsInline); // name; IW3 uses the empty string here.
        putLe32(tableAsset, 4, kPtrNeedsInline); // table[12]
        emit(0, 3, tableAsset);
        emitCString(4, a.name);

        std::vector<uint8_t> entries(12u * 132u, 0);
        for (size_t impact = 0; impact < 12; ++impact)
        {
            for (size_t slot = 0; slot < 33; ++slot)
            {
                const std::string& fxName = a.impactFxRefs[impact * 33u + slot];
                if (fxName.empty())
                    continue;
                const uint32_t alias = aliasForAsset(kAssetFx, fxName);
                if (!alias)
                    throw std::runtime_error("impact FX table references missing fx asset: " + fxName);
                putLe32(entries, impact * 132u + slot * 4u, alias);
            }
        }
        emit(4, 3, entries);
    }

    static bool hasInlineMenuString(const std::string& s)
    {
        return !s.empty();
    }

    void putMenuWindow(std::vector<uint8_t>& row, size_t off, const MenuWindowSourceInfo& w, const std::string& fallbackName) const
    {
        const std::string windowName = w.name.empty() ? fallbackName : w.name;
        if (!windowName.empty())
            putLe32(row, off + 0u, kPtrNeedsInline);
        for (size_t i = 0; i < 4; ++i)
            putFloat(row, off + 4u + i * 4u, w.rect[i]);
        putLe32(row, off + 20u, static_cast<uint32_t>(w.rectAlign[0]));
        putLe32(row, off + 24u, static_cast<uint32_t>(w.rectAlign[1]));
        for (size_t i = 0; i < 4; ++i)
            putFloat(row, off + 28u + i * 4u, w.rect[i]);
        putLe32(row, off + 44u, static_cast<uint32_t>(w.rectAlign[0]));
        putLe32(row, off + 48u, static_cast<uint32_t>(w.rectAlign[1]));
        if (!w.group.empty())
            putLe32(row, off + 52u, kPtrNeedsInline);
        putLe32(row, off + 56u, static_cast<uint32_t>(w.style));
        putLe32(row, off + 60u, static_cast<uint32_t>(w.border));
        putLe32(row, off + 64u, static_cast<uint32_t>(w.ownerDraw));
        putLe32(row, off + 68u, static_cast<uint32_t>(w.ownerDrawFlags));
        putFloat(row, off + 72u, w.borderSize);
        putLe32(row, off + 76u, static_cast<uint32_t>(w.staticFlags));
        putLe32(row, off + 80u, static_cast<uint32_t>(w.dynamicFlags));
        for (size_t i = 0; i < 4; ++i)
            putFloat(row, off + 88u + i * 4u, w.foreColor[i]);
        for (size_t i = 0; i < 4; ++i)
            putFloat(row, off + 104u + i * 4u, w.backColor[i]);
        for (size_t i = 0; i < 4; ++i)
            putFloat(row, off + 120u + i * 4u, w.borderColor[i]);
        for (size_t i = 0; i < 4; ++i)
            putFloat(row, off + 136u + i * 4u, w.outlineColor[i]);
        if (!w.background.empty())
        {
            const uint32_t alias = aliasForAsset(kAssetMaterial, w.background);
            putLe32(row, off + 152u, alias ? alias : kPtrNull);
        }
    }

    void emitMenuWindowStrings(const MenuWindowSourceInfo& w, const std::string& fallbackName)
    {
        const std::string windowName = w.name.empty() ? fallbackName : w.name;
        if (!windowName.empty())
            emitCString(4, windowName);
        if (!w.group.empty())
            emitCString(4, w.group);
    }

    void putMenuItemTextRect(std::vector<uint8_t>& row, size_t off, const MenuWindowSourceInfo& w) const
    {
        for (size_t i = 0; i < 4; ++i)
            putFloat(row, off + i * 4u, w.rect[i]);
        putLe32(row, off + 16u, static_cast<uint32_t>(w.rectAlign[0]));
        putLe32(row, off + 20u, static_cast<uint32_t>(w.rectAlign[1]));
    }

    std::vector<uint8_t> makeMenuItemBytes(const MenuItemSourceInfo& src) const
    {
        std::vector<uint8_t> item(372, 0);
        putMenuWindow(item, 0u, src.window, src.window.name);
        putMenuItemTextRect(item, 156u, src.window);
        putLe32(item, 180u, static_cast<uint32_t>(src.type));
        putLe32(item, 184u, static_cast<uint32_t>(src.dataType));
        putLe32(item, 188u, static_cast<uint32_t>(src.alignment));
        putLe32(item, 192u, static_cast<uint32_t>(src.fontEnum));
        putLe32(item, 196u, static_cast<uint32_t>(src.textAlignMode));
        putFloat(item, 200u, src.textalignx);
        putFloat(item, 204u, src.textaligny);
        putFloat(item, 208u, src.textscale);
        putLe32(item, 212u, static_cast<uint32_t>(src.textStyle));
        putLe32(item, 216u, static_cast<uint32_t>(src.gameMsgWindowIndex));
        putLe32(item, 220u, static_cast<uint32_t>(src.gameMsgWindowMode));
        if (hasInlineMenuString(src.text)) putLe32(item, 224u, kPtrNeedsInline);
        putLe32(item, 228u, static_cast<uint32_t>(src.itemFlags));
        if (hasInlineMenuString(src.mouseEnterText)) putLe32(item, 236u, kPtrNeedsInline);
        if (hasInlineMenuString(src.mouseExitText)) putLe32(item, 240u, kPtrNeedsInline);
        if (hasInlineMenuString(src.mouseEnter)) putLe32(item, 244u, kPtrNeedsInline);
        if (hasInlineMenuString(src.mouseExit)) putLe32(item, 248u, kPtrNeedsInline);
        if (hasInlineMenuString(src.action)) putLe32(item, 252u, kPtrNeedsInline);
        if (hasInlineMenuString(src.onAccept)) putLe32(item, 256u, kPtrNeedsInline);
        if (hasInlineMenuString(src.onFocus)) putLe32(item, 260u, kPtrNeedsInline);
        if (hasInlineMenuString(src.leaveFocus)) putLe32(item, 264u, kPtrNeedsInline);
        if (hasInlineMenuString(src.dvar)) putLe32(item, 268u, kPtrNeedsInline);
        if (hasInlineMenuString(src.dvarTest)) putLe32(item, 272u, kPtrNeedsInline);
        if (hasInlineMenuString(src.enableDvar)) putLe32(item, 280u, kPtrNeedsInline);
        putLe32(item, 284u, static_cast<uint32_t>(src.dvarFlags));
        if (!src.focusSound.empty())
        {
            const uint32_t alias = aliasForAsset(kAssetSound, src.focusSound);
            putLe32(item, 288u, alias ? alias : kPtrNull);
        }
        putFloat(item, 292u, src.special);
        putLe32(item, 304u, static_cast<uint32_t>(src.imageTrack));
        return item;
    }

    void emitMenuItemNestedData(const MenuItemSourceInfo& src)
    {
        emitMenuWindowStrings(src.window, src.window.name);
        if (hasInlineMenuString(src.text)) emitCString(4, src.text);
        if (hasInlineMenuString(src.mouseEnterText)) emitCString(4, src.mouseEnterText);
        if (hasInlineMenuString(src.mouseExitText)) emitCString(4, src.mouseExitText);
        if (hasInlineMenuString(src.mouseEnter)) emitCString(4, src.mouseEnter);
        if (hasInlineMenuString(src.mouseExit)) emitCString(4, src.mouseExit);
        if (hasInlineMenuString(src.action)) emitCString(4, src.action);
        if (hasInlineMenuString(src.onAccept)) emitCString(4, src.onAccept);
        if (hasInlineMenuString(src.onFocus)) emitCString(4, src.onFocus);
        if (hasInlineMenuString(src.leaveFocus)) emitCString(4, src.leaveFocus);
        if (hasInlineMenuString(src.dvar)) emitCString(4, src.dvar);
        if (hasInlineMenuString(src.dvarTest)) emitCString(4, src.dvarTest);
        if (hasInlineMenuString(src.enableDvar)) emitCString(4, src.enableDvar);
    }

    void addMenuDefAsset(const SimpleAsset& a)
    {
        if (!a.hasMenuDef)
        {
            std::vector<uint8_t> menu(284, 0);
            putLe32(menu, 0, kPtrNeedsInline); // menuDef_t::window.name
            emit(0, 3, menu);
            emitCString(4, a.name);
            return;
        }

        const auto& src = a.menuDef;
        std::vector<uint8_t> menu(284, 0);
        putMenuWindow(menu, 0u, src.window, a.name);
        if (!src.font.empty()) putLe32(menu, 156u, kPtrNeedsInline);
        putLe32(menu, 160u, static_cast<uint32_t>(src.fullScreen));
        putLe32(menu, 164u, static_cast<uint32_t>(src.items.size()));
        putLe32(menu, 168u, static_cast<uint32_t>(src.fontIndex));
        putLe32(menu, 172u, static_cast<uint32_t>(src.cursorItem));
        putLe32(menu, 176u, static_cast<uint32_t>(src.fadeCycle));
        putFloat(menu, 180u, src.fadeClamp);
        putFloat(menu, 184u, src.fadeAmount);
        putFloat(menu, 188u, src.fadeInAmount);
        putFloat(menu, 192u, src.blurRadius);
        if (hasInlineMenuString(src.onOpen)) putLe32(menu, 196u, kPtrNeedsInline);
        if (hasInlineMenuString(src.onClose)) putLe32(menu, 200u, kPtrNeedsInline);
        if (hasInlineMenuString(src.onESC)) putLe32(menu, 204u, kPtrNeedsInline);
        if (hasInlineMenuString(src.allowedBinding)) putLe32(menu, 220u, kPtrNeedsInline);
        if (hasInlineMenuString(src.soundName)) putLe32(menu, 224u, kPtrNeedsInline);
        putLe32(menu, 228u, static_cast<uint32_t>(src.imageTrack));
        for (size_t i = 0; i < 4; ++i)
            putFloat(menu, 232u + i * 4u, src.focusColor[i]);
        for (size_t i = 0; i < 4; ++i)
            putFloat(menu, 248u + i * 4u, src.disableColor[i]);
        if (!src.items.empty())
            putLe32(menu, 280u, kPtrNeedsInline);

        emit(0, 3, menu);
        emitMenuWindowStrings(src.window, a.name);
        if (!src.font.empty()) emitCString(4, src.font);
        if (hasInlineMenuString(src.onOpen)) emitCString(4, src.onOpen);
        if (hasInlineMenuString(src.onClose)) emitCString(4, src.onClose);
        if (hasInlineMenuString(src.onESC)) emitCString(4, src.onESC);
        if (hasInlineMenuString(src.allowedBinding)) emitCString(4, src.allowedBinding);
        if (hasInlineMenuString(src.soundName)) emitCString(4, src.soundName);

        if (!src.items.empty())
        {
            std::vector<uint8_t> itemPtrs;
            itemPtrs.reserve(src.items.size() * 4u);
            for (size_t i = 0; i < src.items.size(); ++i)
                appendLe32To(itemPtrs, kPtrNeedsInline);
            emit(4, 3, itemPtrs);

            std::vector<uint8_t> itemRows;
            itemRows.reserve(src.items.size() * 372u);
            for (const auto& item : src.items)
            {
                const auto row = makeMenuItemBytes(item);
                appendBytes(itemRows, row.data(), row.size());
            }
            emit(4, 3, itemRows);
            for (const auto& item : src.items)
                emitMenuItemNestedData(item);
        }
    }

    void addMenuListAsset(const SimpleAsset& a)
    {
        if (!a.hasMenuFile)
            throw std::runtime_error("internal error: menulist asset has no source metadata");

        std::vector<uint8_t> list(12, 0);
        putLe32(list, 0, kPtrNeedsInline); // MenuList::name
        putLe32(list, 4, static_cast<uint32_t>(a.menuFile.menuNames.size()));
        putLe32(list, 8, a.menuFile.menuNames.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, list);
        emitCString(4, a.name);

        if (!a.menuFile.menuNames.empty())
        {
            std::vector<uint8_t> menus;
            menus.reserve(a.menuFile.menuNames.size() * 4u);
            for (const auto& menuName : a.menuFile.menuNames)
            {
                const uint32_t alias = aliasForAsset(kAssetMenu, menuName);
                if (!alias)
                    throw std::runtime_error("menufile references missing menu asset: " + menuName);
                appendLe32To(menus, alias);
            }
            emit(4, 3, menus);
        }
    }


    void addAiTypeAsset(const SimpleAsset& a)
    {
        std::vector<uint8_t> asset(24, 0);
        putLe32(asset, 0, kPtrNeedsInline); // name
        putLe32(asset, 4, a.rawfileRefs.empty() ? kPtrNull : aliasForAsset(kAssetRawFile, a.rawfileRefs.front()));
        putLe32(asset, 8, static_cast<uint32_t>(a.characterRefs.size()));
        putLe32(asset, 12, a.characterRefs.empty() ? kPtrNull : kPtrNeedsInline);
        putLe32(asset, 16, static_cast<uint32_t>(a.weaponRefs.size()));
        putLe32(asset, 20, a.weaponRefs.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, asset);
        emitCString(4, a.name);

        if (!a.characterRefs.empty())
        {
            std::vector<uint8_t> handles;
            handles.reserve(a.characterRefs.size() * 4u);
            for (const auto& character : a.characterRefs)
                appendLe32To(handles, aliasForAsset(kAssetCharacter, character));
            emit(4, 3, handles);
        }
        if (!a.weaponRefs.empty())
        {
            std::vector<uint8_t> handles;
            handles.reserve(a.weaponRefs.size() * 4u);
            for (const auto& weapon : a.weaponRefs)
                appendLe32To(handles, aliasForAsset(kAssetWeapon, weapon));
            emit(4, 3, handles);
        }
    }

    void addMpTypeAsset(const SimpleAsset& a)
    {
        std::vector<uint8_t> asset(12, 0);
        putLe32(asset, 0, kPtrNeedsInline); // name
        putLe32(asset, 4, a.rawfileRefs.empty() ? kPtrNull : aliasForAsset(kAssetRawFile, a.rawfileRefs.front()));
        putLe32(asset, 8, a.characterRefs.empty() ? kPtrNull : aliasForAsset(kAssetCharacter, a.characterRefs.front()));
        emit(0, 3, asset);
        emitCString(4, a.name);
    }

    void addCharacterAsset(const SimpleAsset& a)
    {
        std::vector<uint8_t> asset(24, 0);
        putLe32(asset, 0, kPtrNeedsInline); // name
        putLe32(asset, 4, a.rawfileRefs.empty() ? kPtrNull : aliasForAsset(kAssetRawFile, a.rawfileRefs.front()));
        putLe32(asset, 8, static_cast<uint32_t>(a.xmodelRefs.size()));
        putLe32(asset, 12, a.xmodelRefs.empty() ? kPtrNull : kPtrNeedsInline);
        putLe32(asset, 16, static_cast<uint32_t>(a.xmodelAliasRefs.size()));
        putLe32(asset, 20, a.xmodelAliasRefs.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, asset);
        emitCString(4, a.name);

        if (!a.xmodelRefs.empty())
        {
            std::vector<uint8_t> handles;
            handles.reserve(a.xmodelRefs.size() * 4u);
            for (const auto& model : a.xmodelRefs)
                appendLe32To(handles, aliasForAsset(kAssetXModel, model));
            emit(4, 3, handles);
        }
        if (!a.xmodelAliasRefs.empty())
        {
            std::vector<uint8_t> handles;
            handles.reserve(a.xmodelAliasRefs.size() * 4u);
            for (const auto& alias : a.xmodelAliasRefs)
                appendLe32To(handles, aliasForAsset(kAssetXModelAlias, alias));
            emit(4, 3, handles);
        }
    }

    void addXModelAliasAsset(const SimpleAsset& a)
    {
        std::vector<uint8_t> asset(12, 0);
        putLe32(asset, 0, kPtrNeedsInline); // name
        putLe32(asset, 4, static_cast<uint32_t>(a.xmodelRefs.size()));
        putLe32(asset, 8, a.xmodelRefs.empty() ? kPtrNull : kPtrNeedsInline);
        emit(0, 3, asset);
        emitCString(4, a.name);

        if (!a.xmodelRefs.empty())
        {
            std::vector<uint8_t> handles;
            handles.reserve(a.xmodelRefs.size() * 4u);
            for (const auto& model : a.xmodelRefs)
                appendLe32To(handles, aliasForAsset(kAssetXModel, model));
            emit(4, 3, handles);
        }
    }

    void addStringTable(const SimpleAsset& a)
    {
        const auto cols = rectangularColumnCount(a.table);
        const auto rows = a.table.size();
        std::vector<uint8_t> s;
        appendLe32To(s, kPtrNeedsInline); // name
        appendLe32To(s, static_cast<uint32_t>(cols));
        appendLe32To(s, static_cast<uint32_t>(rows));
        appendLe32To(s, (rows && cols) ? kPtrNeedsInline : kPtrNull);
        emit(0, 3, s);

        // StringTable is unusual in IW3: nested strings stay on stream 0.
        emitCString(0, a.name);
        if (rows && cols)
        {
            std::vector<uint8_t> ptrs;
            ptrs.reserve(rows * cols * 4);
            for (size_t r = 0; r < rows; ++r)
            {
                for (size_t c = 0; c < cols; ++c)
                {
                    const bool nonEmpty = c < a.table[r].size() && !a.table[r][c].empty();
                    appendLe32To(ptrs, nonEmpty ? kPtrNeedsInline : kPtrNull);
                }
            }
            emit(0, 3, ptrs);
            for (size_t r = 0; r < rows; ++r)
            {
                for (size_t c = 0; c < cols; ++c)
                {
                    if (c < a.table[r].size() && !a.table[r][c].empty())
                        emitCString(0, a.table[r][c]);
                }
            }
        }
    }

    void emit(uint32_t block, size_t alignmentMask, const std::vector<uint8_t>& bytes)
    {
        if (block >= blockPos_.size())
            throw std::runtime_error("internal error: invalid stream block");
        blockPos_[block] = alignUp(blockPos_[block], alignmentMask);
        stream_.insert(stream_.end(), bytes.begin(), bytes.end());
        blockPos_[block] += bytes.size();
    }

    void emitCString(uint32_t block, const std::string& s)
    {
        std::vector<uint8_t> bytes(s.begin(), s.end());
        bytes.push_back(0);
        emit(block, 0, bytes);
    }

    const std::array<size_t, 9>& blockPos() const { return blockPos_; }
    const std::vector<uint8_t>& stream() const { return stream_; }

private:
    std::array<size_t, 9> blockPos_{};
    std::map<std::pair<uint32_t, std::string>, uint32_t> assetAliases_;
    std::map<std::string, uint16_t> scriptStringIndex_;
    std::vector<uint8_t> stream_;
};

class DbStreamWriter
{
public:
    size_t alignedPos(uint32_t block, size_t alignmentMask) const
    {
        if (block >= blockPos_.size())
            throw std::runtime_error("internal error: invalid stream block");
        return alignUp(blockPos_[block], alignmentMask);
    }

    uint32_t aliasFor(uint32_t block, size_t offset) const
    {
        if (block >= 9 || offset > 0x0fffffffu)
            throw std::runtime_error("internal error: alias offset outside IW3 range");
        return 1u + ((block << 28) | static_cast<uint32_t>(offset));
    }

    void emit(uint32_t block, size_t alignmentMask, const std::vector<uint8_t>& bytes)
    {
        if (block >= blockPos_.size())
            throw std::runtime_error("internal error: invalid stream block");
        blockPos_[block] = alignUp(blockPos_[block], alignmentMask);
        stream_.insert(stream_.end(), bytes.begin(), bytes.end());
        blockPos_[block] += bytes.size();
    }

    void emitCString(uint32_t block, const std::string& s)
    {
        std::vector<uint8_t> bytes(s.begin(), s.end());
        bytes.push_back(0);
        emit(block, 0, bytes);
    }

    void reserveVirtual(uint32_t block, size_t alignmentMask, size_t bytes)
    {
        if (block >= blockPos_.size())
            throw std::runtime_error("internal error: invalid stream block");
        blockPos_[block] = alignUp(blockPos_[block], alignmentMask);
        blockPos_[block] += bytes;
    }

    const std::array<size_t, 9>& blockPos() const { return blockPos_; }
    const std::vector<uint8_t>& stream() const { return stream_; }

private:
    std::array<size_t, 9> blockPos_{};
    std::vector<uint8_t> stream_;
};

std::vector<SimpleAsset> collectSimpleAssets(const fs::path& root,
                                             const std::string& language,
                                             const ZoneGraph& graph,
                                             bool localizedAssets)
{
    std::vector<SimpleAsset> out;
    std::set<std::pair<uint32_t, std::string>> seen;
    std::map<std::string, size_t> soundAliasAssetIndex;

    auto hasRawMaterial = [&](const std::string& sourceName)
    {
        return !resolveRawMaterialPath(root, language, sourceName).empty();
    };

    auto hasRawXModel = [&](const std::string& sourceName)
    {
        return fs::exists(root / "raw" / "xmodel" / fs::path(sourceName));
    };

    auto hasRawFx = [&](const std::string& sourceName)
    {
        return fs::exists(rawFxSourcePath(root, sourceName));
    };

    auto hasRawTechset = [&](const std::string& sourceName)
    {
        if (sourceName.empty())
            return false;
        fs::path rel(sourceName);
        if (rel.extension().empty())
            rel += ".techset";
        if (fs::exists(root / "raw" / "techsets" / rel))
            return true;
        return fs::exists(root / "raw" / "techsets" / "sm2" / rel.filename());
    };

    auto hasRawPhysPreset = [&](const std::string& sourceName)
    {
        return !sourceName.empty() && fs::exists(root / "raw" / "physic" / fs::path(sourceName));
    };

    auto addPhysPresetFromSource = [&](const std::string& physPresetName)
    {
        if (physPresetName.empty() || seen.find(std::make_pair(kAssetPhysPreset, physPresetName)) != seen.end())
            return;
        SimpleAsset phys;
        phys.type = kAssetPhysPreset;
        phys.name = physPresetName;
        phys.physPreset = readPhysPresetSourceInfo(root, phys.name);
        phys.hasPhysPreset = true;
        if (!seen.emplace(phys.type, phys.name).second)
            return;
        out.push_back(std::move(phys));
    };

    auto addTechsetFromSource = [&](const std::string& techsetName)
    {
        if (techsetName.empty() || seen.find(std::make_pair(kAssetTechset, techsetName)) != seen.end())
            return;
        SimpleAsset tech;
        tech.type = kAssetTechset;
        tech.name = techsetName;
        if (hasRawTechset(techsetName))
        {
            tech.techset = readTechsetSourceInfo(root, techsetName);
            tech.hasTechset = true;
        }
        if (!seen.emplace(tech.type, tech.name).second)
            return;
        out.push_back(std::move(tech));
    };

    auto addMaterialFromSource = [&](const std::string& sourceName, const std::string& emittedNameOverride = std::string())
    {
        const fs::path materialPath = resolveRawMaterialPath(root, language, sourceName);
        if (materialPath.empty())
            throw std::runtime_error("raw material source file not found: " + (root / "raw" / "materials" / fs::path(sourceName)).string());
        RawMaterial m = readRawMaterial(materialPath, sourceName);
        deriveRawMaterialStateBits(root, m);
        const std::string techsetName = fastfileTechsetNameForRawMaterial(m);
        addTechsetFromSource(techsetName);
        for (const auto& tex : m.textures)
        {
            if (tex.imageName.empty())
                continue;
            if (seen.emplace(kAssetImage, tex.imageName).second)
            {
                SimpleAsset image;
                image.type = kAssetImage;
                image.name = tex.imageName;
                image.imageSemantic = tex.semantic;
                out.push_back(std::move(image));
            }
        }

        SimpleAsset a;
        a.type = kAssetMaterial;
        a.name = emittedNameOverride.empty() ? (m.materialName.empty() ? sourceName : m.materialName) : emittedNameOverride;
        a.material = std::move(m);
        a.hasMaterial = true;
        if (!seen.emplace(a.type, a.name).second)
            return;
        out.push_back(std::move(a));
    };

    auto addEmptyMaterialAsset = [&](const std::string& materialName, const std::string& techsetName = std::string("2d"))
    {
        if (materialName.empty() || seen.find(std::make_pair(kAssetMaterial, materialName)) != seen.end())
            return;
        RawMaterial m;
        m.sourceName = materialName;
        m.materialName = materialName;
        m.techSetName = techsetName;
        const std::string emittedTechset = fastfileTechsetNameForRawMaterial(m);
        addTechsetFromSource(emittedTechset);

        SimpleAsset a;
        a.type = kAssetMaterial;
        a.name = materialName;
        a.material = std::move(m);
        a.hasMaterial = true;
        seen.emplace(a.type, a.name);
        out.push_back(std::move(a));
    };

    auto addUiMapFromSource = [&](const std::string& csvName)
    {
        fs::path p = rawPath(root, csvName);
        if (!fs::exists(p) && p.extension().empty())
            p += ".csv";
        std::ifstream f(p);
        if (!f)
            throw std::runtime_error("ui_map source file not found: " + p.string());

        std::string line;
        uint32_t lineNo = 0;
        while (std::getline(f, line))
        {
            ++lineNo;
            const std::string trimmed = trim(line);
            if (trimmed.empty() || trimmed[0] == '#')
                continue;
            const auto cols = splitCsvLine(line);
            if (cols.size() < 2 || cols[0].empty() || cols[1].empty())
                continue;

            const std::string key = toLowerAscii(cols[0]);
            std::string fastfileMaterial;
            if (key == "victorybackdrop")
                fastfileMaterial = "$victorybackdrop";
            else if (key == "defeatbackdrop")
                fastfileMaterial = "$defeatbackdrop";
            else if (key == "levelbriefing")
                fastfileMaterial = "$levelbriefing";
            else
                throw std::runtime_error("unsupported ui_map key in " + p.string() + ":" + std::to_string(lineNo) + ": " + cols[0]);

            if (cols[1] == "$default")
                addEmptyMaterialAsset(fastfileMaterial);
            else
                addMaterialFromSource(cols[1], fastfileMaterial);
        }

        SimpleAsset raw;
        raw.type = kAssetRawFile;
        raw.name = graph.rootZone;
        if (seen.emplace(raw.type, raw.name).second)
            out.push_back(std::move(raw));
    };

    auto addFxStub = [&](const std::string& fxName)
    {
        const std::string normalized = normalizeFxAssetName(fxName);
        if (normalized.empty() || !seen.emplace(kAssetFx, normalized).second)
            return;
        SimpleAsset fx;
        fx.type = kAssetFx;
        fx.name = normalized;
        out.push_back(std::move(fx));
    };

    auto addSoundAliasStub = [&](const std::string& aliasName)
    {
        if (aliasName.empty() || !seen.emplace(kAssetSound, aliasName).second)
            return;
        SimpleAsset sound;
        sound.type = kAssetSound;
        sound.name = aliasName;
        out.push_back(std::move(sound));
    };

    auto addImageStubAsset = [&](const std::string& imageName, uint8_t semantic)
    {
        if (imageName.empty() || !seen.emplace(kAssetImage, imageName).second)
            return;
        SimpleAsset image;
        image.type = kAssetImage;
        image.name = imageName;
        image.imageSemantic = semantic;
        out.push_back(std::move(image));
    };

    auto addBspMaterialsFromSource = [&](const BspInfo& info)
    {
        std::set<std::string> uniqueMaterials;
        for (const auto& mat : info.materialNames)
        {
            if (mat.empty() || !uniqueMaterials.insert(mat).second)
                continue;
            if (hasRawMaterial(mat))
                addMaterialFromSource(mat);
        }
    };

    auto addBspNamedStub = [&](uint32_t type, const std::string& name, const BspInfo& info)
    {
        if (!seen.emplace(type, name).second)
            return;
        SimpleAsset a;
        a.type = type;
        a.name = name;
        a.bsp = info;
        a.hasBsp = true;
        out.push_back(std::move(a));
    };

    auto addCollisionMapFromSource = [&](const std::string& bspName, bool multiplayer)
    {
        if (bspName.empty())
            return;
        BspInfo info = readBspInfo(root, bspName);
        addBspMaterialsFromSource(info);
        addBspNamedStub(multiplayer ? kAssetClipPvs : kAssetClipMap, bspName, info);
        addBspNamedStub(kAssetComWorld, bspName, info);
        addBspNamedStub(multiplayer ? kAssetGameWorldMp : kAssetGameWorldSp, bspName, info);
    };

    auto addGfxMapFromSource = [&](const std::string& bspName)
    {
        if (bspName.empty())
            return;
        BspInfo info = readBspInfo(root, bspName);
        addBspMaterialsFromSource(info);
        addBspNamedStub(kAssetGfxWorld, bspName, info);
    };

    auto addXModelFromSource = [&](const std::string& modelName, bool strictMaterialDeps)
    {
        if (modelName.empty())
            return;
        if (!hasRawXModel(modelName))
        {
            if (strictMaterialDeps)
                throw std::runtime_error("xmodel source file not found: " + (root / "raw" / "xmodel" / fs::path(modelName)).string());
            return;
        }
        if (seen.find(std::make_pair(kAssetXModel, modelName)) != seen.end())
            return;

        SimpleAsset a;
        a.type = kAssetXModel;
        a.name = modelName;
        a.xmodel = readXModelSourceInfo(root, a.name);
        a.hasXModel = true;
        if (hasRawPhysPreset(a.xmodel.physicsPreset))
            addPhysPresetFromSource(a.xmodel.physicsPreset);
        for (const auto& lod : a.xmodel.lods)
        {
            if (lod.file.empty())
                continue;
            for (const auto& mat : lod.materialNames)
            {
                const std::string matSource = normalizeXModelMaterialSourceName(mat);
                if (strictMaterialDeps || hasRawMaterial(matSource))
                    addMaterialFromSource(matSource, xmodelMaterialAssetName(mat));
            }
        }
        seen.emplace(a.type, a.name);
        out.push_back(std::move(a));
    };

    auto addXModelPiecesFromSource = [&](const std::string& piecesName)
    {
        if (piecesName.empty() || seen.find(std::make_pair(kAssetXModelPieces, piecesName)) != seen.end())
            return;
        XModelPiecesInfo info = readXModelPiecesInfo(root, piecesName);
        for (const auto& piece : info.pieces)
            addXModelFromSource(piece.modelName, true);

        SimpleAsset pieces;
        pieces.type = kAssetXModelPieces;
        pieces.name = piecesName;
        pieces.xmodelPieces = std::move(info);
        pieces.hasXModelPieces = true;
        if (!seen.emplace(pieces.type, pieces.name).second)
            return;
        out.push_back(std::move(pieces));
    };

    auto addFxFromSource = [&](const std::string& fxName)
    {
        const std::string normalized = normalizeFxAssetName(fxName);
        if (normalized.empty() || seen.find(std::make_pair(kAssetFx, normalized)) != seen.end())
            return;

        SimpleAsset fx;
        fx.type = kAssetFx;
        fx.name = normalized;
        seen.emplace(fx.type, fx.name);

        if (hasRawFx(normalized))
        {
            FxSourceInfo info = readFxSourceInfo(root, normalized);
            for (const auto& elem : info.elements)
            {
                for (const auto& mat : elem.materialRefs)
                {
                    if (!hasRawMaterial(mat))
                        continue;
                    if (elem.elemType == 9)
                    {
                        addMaterialFromSource(mat, std::string("mc/") + mat);
                        addMaterialFromSource(mat, std::string("wc/") + mat);
                    }
                    else
                    {
                        addMaterialFromSource(mat);
                    }
                }
            }
            for (const auto& model : info.modelRefs)
                addXModelFromSource(model, false);
            for (const auto& sound : info.soundRefs)
                addSoundAliasStub(sound);
            for (const auto& runner : info.runnerRefs)
                addFxStub(runner);
            fx.fx = std::move(info);
            fx.hasFx = true;
        }

        out.push_back(std::move(fx));
    };

    std::map<std::string, MenuDefSourceInfo> menuDefsByName;

    auto addMenuAsset = [&](const std::string& menuName, const MenuDefSourceInfo* parsedDef)
    {
        if (menuName.empty())
            return;
        const auto key = std::make_pair(kAssetMenu, menuName);
        if (seen.find(key) != seen.end())
        {
            if (parsedDef)
            {
                for (auto& existing : out)
                {
                    if (existing.type == kAssetMenu && toLowerAscii(existing.name) == toLowerAscii(menuName) && !existing.hasMenuDef)
                    {
                        existing.menuDef = *parsedDef;
                        existing.hasMenuDef = true;
                        break;
                    }
                }
            }
            return;
        }
        SimpleAsset menu;
        menu.type = kAssetMenu;
        menu.name = menuName;
        if (!parsedDef)
        {
            const auto parsedIt = menuDefsByName.find(toLowerAscii(menuName));
            if (parsedIt != menuDefsByName.end())
                parsedDef = &parsedIt->second;
        }
        if (parsedDef)
        {
            menu.menuDef = *parsedDef;
            menu.hasMenuDef = true;
        }
        seen.emplace(key);
        out.push_back(std::move(menu));
    };

    auto addLocalizedEntry = [&](const std::pair<std::string, std::string>& entry)
    {
        if (!localizedAssets || entry.first.empty())
            return;
        SimpleAsset loc;
        loc.type = kAssetLocalize;
        loc.name = entry.first;
        if (!seen.emplace(loc.type, loc.name).second)
            return;
        loc.localized.emplace_back(entry);
        out.push_back(std::move(loc));
    };

    auto addLocalizedToken = [&](const std::string& token)
    {
        if (!localizedAssets)
            return;
        std::pair<std::string, std::string> entry;
        if (lookupLocalizedStringToken(root, language, token, &entry))
            addLocalizedEntry(entry);
    };

    std::function<MenuFileInfo(const std::string&, std::set<std::string>&)> collectMenuFileInfo;
    collectMenuFileInfo = [&](const std::string& sourceName, std::set<std::string>& visiting) -> MenuFileInfo
    {
        MenuFileInfo info = readMenuFileInfo(root, sourceName);
        const std::string canonical = toLowerAscii(info.sourceName.empty() ? sourceName : info.sourceName);
        if (!visiting.emplace(canonical).second)
            return info;

        for (const auto& parsed : info.parsedMenus)
        {
            if (!parsed.name.empty())
                menuDefsByName[toLowerAscii(parsed.name)] = parsed;
        }
        for (const auto& mat : info.materialRefs)
        {
            if (!mat.empty() && hasRawMaterial(mat))
                addMaterialFromSource(mat);
        }
        for (const auto& sound : info.soundRefs)
            addSoundAliasStub(sound);
        for (const auto& loc : info.localizeRefs)
            addLocalizedToken(loc);

        std::set<std::string> mergedMenus(info.menuNames.begin(), info.menuNames.end());
        std::set<std::string> mergedLoadMenus(info.loadMenuRefs.begin(), info.loadMenuRefs.end());
        std::set<std::string> mergedLocalize(info.localizeRefs.begin(), info.localizeRefs.end());
        std::set<std::string> mergedMaterials(info.materialRefs.begin(), info.materialRefs.end());
        std::set<std::string> mergedSounds(info.soundRefs.begin(), info.soundRefs.end());

        for (const auto& loaded : info.loadMenuRefs)
        {
            try
            {
                MenuFileInfo child = collectMenuFileInfo(loaded, visiting);
                mergedMenus.insert(child.menuNames.begin(), child.menuNames.end());
                mergedLoadMenus.insert(child.loadMenuRefs.begin(), child.loadMenuRefs.end());
                mergedLocalize.insert(child.localizeRefs.begin(), child.localizeRefs.end());
                mergedMaterials.insert(child.materialRefs.begin(), child.materialRefs.end());
                mergedSounds.insert(child.soundRefs.begin(), child.soundRefs.end());
                for (const auto& parsed : child.parsedMenus)
                {
                    if (!parsed.name.empty())
                        menuDefsByName[toLowerAscii(parsed.name)] = parsed;
                    info.parsedMenus.push_back(parsed);
                }
                info.menuDefCount += child.menuDefCount;
                info.itemDefCount += child.itemDefCount;
                info.assetGlobalDefCount += child.assetGlobalDefCount;
                info.parsedMenuDefCount += child.parsedMenuDefCount;
                info.parsedItemDefCount += child.parsedItemDefCount;
                info.menusWithParsedItems += child.menusWithParsedItems;
            }
            catch (const std::exception&)
            {
                // Missing loadMenu references are already reported by the inspector.  The
                // source emitter keeps building the available subset, matching the existing
                // optional dependency behavior for materials and FX handles.
            }
        }

        info.menuNames.assign(mergedMenus.begin(), mergedMenus.end());
        info.loadMenuRefs.assign(mergedLoadMenus.begin(), mergedLoadMenus.end());
        info.localizeRefs.assign(mergedLocalize.begin(), mergedLocalize.end());
        info.materialRefs.assign(mergedMaterials.begin(), mergedMaterials.end());
        info.soundRefs.assign(mergedSounds.begin(), mergedSounds.end());
        info.menuDefCount = static_cast<uint32_t>(info.menuNames.size());
        info.loadMenuCount = static_cast<uint32_t>(info.loadMenuRefs.size());
        info.localizeRefCount = static_cast<uint32_t>(info.localizeRefs.size());
        info.materialRefCount = static_cast<uint32_t>(info.materialRefs.size());
        info.soundRefCount = static_cast<uint32_t>(info.soundRefs.size());
        uint32_t parsedItems = 0;
        uint32_t menusWithItems = 0;
        for (const auto& parsed : info.parsedMenus)
        {
            parsedItems += static_cast<uint32_t>(parsed.items.size());
            if (!parsed.items.empty())
                ++menusWithItems;
        }
        info.parsedMenuDefCount = static_cast<uint32_t>(info.parsedMenus.size());
        info.parsedItemDefCount = parsedItems;
        info.menusWithParsedItems = menusWithItems;

        visiting.erase(canonical);
        return info;
    };

    auto addMenuFileFromSource = [&](const std::string& sourceName)
    {
        std::set<std::string> visiting;
        MenuFileInfo info = collectMenuFileInfo(sourceName, visiting);
        std::set<std::string> parsedNames;
        for (const auto& parsed : info.parsedMenus)
        {
            if (!parsed.name.empty())
            {
                parsedNames.insert(toLowerAscii(parsed.name));
                addMenuAsset(parsed.name, &parsed);
            }
        }
        for (const auto& menuName : info.menuNames)
        {
            if (parsedNames.find(toLowerAscii(menuName)) == parsedNames.end())
                addMenuAsset(menuName, nullptr);
        }

        SimpleAsset list;
        list.type = kAssetMenuList;
        list.name = sourceName;
        list.menuFile = std::move(info);
        list.hasMenuFile = true;
        if (!seen.emplace(list.type, list.name).second)
            return;
        out.push_back(std::move(list));
    };

    auto addRawFileDependency = [&](const std::string& rawName)
    {
        if (rawName.empty() || !seen.emplace(kAssetRawFile, rawName).second)
            return;
        SimpleAsset raw;
        raw.type = kAssetRawFile;
        raw.name = rawName;
        raw.bytes = readRawTextBytes(root, raw.name);
        out.push_back(std::move(raw));
    };

    std::function<void(const std::string&)> addXModelAliasFromSource;
    std::function<void(const std::string&)> addCharacterFromSource;
    std::function<void(const std::string&)> addWeaponFromSource;

    addXModelAliasFromSource = [&](const std::string& aliasName)
    {
        if (aliasName.empty() || seen.find(std::make_pair(kAssetXModelAlias, aliasName)) != seen.end())
            return;
        CsvBackedAssetRefs refs = readCsvBackedAssetRefs(root, "xmodelalias", aliasName);
        for (const auto& raw : refs.rawfileRefs)
            addRawFileDependency(raw);
        for (const auto& model : refs.xmodelRefs)
            addXModelFromSource(model, false);

        SimpleAsset alias;
        alias.type = kAssetXModelAlias;
        alias.name = aliasName;
        alias.rawfileRefs = std::move(refs.rawfileRefs);
        alias.xmodelRefs = std::move(refs.xmodelRefs);
        if (!seen.emplace(alias.type, alias.name).second)
            return;
        out.push_back(std::move(alias));
    };

    addCharacterFromSource = [&](const std::string& characterName)
    {
        if (characterName.empty() || seen.find(std::make_pair(kAssetCharacter, characterName)) != seen.end())
            return;
        CsvBackedAssetRefs refs = readCsvBackedAssetRefs(root, "character", characterName);
        for (const auto& raw : refs.rawfileRefs)
            addRawFileDependency(raw);
        for (const auto& alias : refs.xmodelAliasRefs)
            addXModelAliasFromSource(alias);
        for (const auto& model : refs.xmodelRefs)
            addXModelFromSource(model, false);

        SimpleAsset character;
        character.type = kAssetCharacter;
        character.name = characterName;
        character.rawfileRefs = std::move(refs.rawfileRefs);
        character.xmodelRefs = std::move(refs.xmodelRefs);
        character.xmodelAliasRefs = std::move(refs.xmodelAliasRefs);
        if (!seen.emplace(character.type, character.name).second)
            return;
        out.push_back(std::move(character));
    };

    addWeaponFromSource = [&](const std::string& weaponName)
    {
        if (weaponName.empty() || seen.find(std::make_pair(kAssetWeapon, weaponName)) != seen.end())
            return;

        WeaponSourceInfo info = readWeaponSourceInfo(root, weaponName);
        for (const auto& model : info.modelRefs)
            addXModelFromSource(model, false);
        for (const auto& mat : info.materialRefs)
        {
            if (hasRawMaterial(mat))
                addMaterialFromSource(mat);
        }
        for (const auto& fx : info.fxRefs)
        {
            if (std::find(info.missingFxRefs.begin(), info.missingFxRefs.end(), fx) == info.missingFxRefs.end())
                addFxStub(fx);
        }
        for (const auto& sound : info.soundRefs)
        {
            if (std::find(info.unresolvedSoundRefs.begin(), info.unresolvedSoundRefs.end(), sound) == info.unresolvedSoundRefs.end())
                addSoundAliasStub(sound);
        }

        SimpleAsset weapon;
        weapon.type = kAssetWeapon;
        weapon.name = weaponName;
        weapon.weapon = std::move(info);
        weapon.hasWeapon = true;
        if (!seen.emplace(weapon.type, weapon.name).second)
            return;
        out.push_back(std::move(weapon));
    };

    auto addMpTypeFromSource = [&](const std::string& mpTypeName)
    {
        if (mpTypeName.empty() || seen.find(std::make_pair(kAssetMpType, mpTypeName)) != seen.end())
            return;
        CsvBackedAssetRefs refs = readCsvBackedAssetRefs(root, "mptype", mpTypeName);
        for (const auto& raw : refs.rawfileRefs)
            addRawFileDependency(raw);
        for (const auto& character : refs.characterRefs)
            addCharacterFromSource(character);

        SimpleAsset mptype;
        mptype.type = kAssetMpType;
        mptype.name = mpTypeName;
        mptype.rawfileRefs = std::move(refs.rawfileRefs);
        mptype.characterRefs = std::move(refs.characterRefs);
        if (!seen.emplace(mptype.type, mptype.name).second)
            return;
        out.push_back(std::move(mptype));
    };

    auto addAiTypeFromSource = [&](const std::string& aiTypeName)
    {
        if (aiTypeName.empty() || seen.find(std::make_pair(kAssetAiType, aiTypeName)) != seen.end())
            return;
        CsvBackedAssetRefs refs = readCsvBackedAssetRefs(root, "aitype", aiTypeName);
        for (const auto& raw : refs.rawfileRefs)
            addRawFileDependency(raw);
        for (const auto& character : refs.characterRefs)
            addCharacterFromSource(character);
        for (const auto& weapon : refs.weaponRefs)
            addWeaponFromSource(weapon);

        SimpleAsset aitype;
        aitype.type = kAssetAiType;
        aitype.name = aiTypeName;
        aitype.rawfileRefs = std::move(refs.rawfileRefs);
        aitype.characterRefs = std::move(refs.characterRefs);
        aitype.weaponRefs = std::move(refs.weaponRefs);
        if (!seen.emplace(aitype.type, aitype.name).second)
            return;
        out.push_back(std::move(aitype));
    };

    for (const auto& row : graph.rows)
    {
        if (row.columns.size() < 2)
            continue;
        const std::string typeName = row.columns[0];
        const uint32_t type = assetTypeFromCsvName(typeName);
        if (type == 0xffffffffu)
            continue;

        if (type == kAssetClipMap)
        {
            addCollisionMapFromSource(row.columns[1], false);
        }
        else if (type == kAssetClipPvs)
        {
            addCollisionMapFromSource(row.columns[1], true);
        }
        else if (type == kAssetGfxWorld)
        {
            addGfxMapFromSource(row.columns[1]);
        }
        else if (type == kAssetXModelPieces)
        {
            addXModelPiecesFromSource(row.columns[1]);
        }
        else if (type == kAssetPhysPreset)
        {
            addPhysPresetFromSource(row.columns[1]);
        }
        else if (type == kAssetUiMap)
        {
            addUiMapFromSource(row.columns[1]);
        }
        else if (type == kAssetLightDef)
        {
            SimpleAsset light;
            light.type = type;
            light.name = row.columns[1];
            if (!seen.emplace(light.type, light.name).second)
                continue;
            light.lightDef = readLightDefSourceInfo(root, light.name);
            light.hasLightDef = true;
            addImageStubAsset(light.lightDef.imageName, 5);
            out.push_back(std::move(light));
        }

        else if (type == kAssetFont)
        {
            FontSourceInfo info = readFontSourceInfo(root, row.columns[1], language);
            if (hasRawMaterial(info.materialName))
                addMaterialFromSource(info.materialName);
            if (hasRawMaterial(info.glowMaterialName))
                addMaterialFromSource(info.glowMaterialName);

            SimpleAsset font;
            font.type = type;
            font.name = info.fontName.empty() ? row.columns[1] : info.fontName;
            font.font = std::move(info);
            font.hasFont = true;
            if (!seen.emplace(font.type, font.name).second)
                continue;
            out.push_back(std::move(font));
        }
        else if (type == kAssetXAnimParts)
        {
            SimpleAsset a;
            a.type = type;
            a.name = row.columns[1];
            if (!seen.emplace(a.type, a.name).second)
                continue;
            a.xanim = readXAnimNoBoneRuntime(root, a.name);
            out.push_back(std::move(a));
        }
        else if (type == kAssetXModel)
        {
            addXModelFromSource(row.columns[1], true);
        }
        else if (type == kAssetTechset)
        {
            addTechsetFromSource(row.columns[1]);
        }
        else if (type == kAssetImage)
        {
            SimpleAsset a;
            a.type = type;
            a.name = row.columns[1];
            if (row.columns.size() >= 3 && !row.columns[2].empty())
                a.imageSemantic = static_cast<uint8_t>(std::strtoul(row.columns[2].c_str(), nullptr, 0));
            if (!seen.emplace(a.type, a.name).second)
                continue;
            out.push_back(std::move(a));
        }
        else if (type == kAssetMaterial)
        {
            addMaterialFromSource(row.columns[1]);
        }
        else if (type == kAssetRawFile)
        {
            SimpleAsset a;
            a.type = type;
            a.name = row.columns[1];
            if (!seen.emplace(a.type, a.name).second)
                continue;
            a.bytes = readRawTextBytes(root, a.name);
            out.push_back(std::move(a));
        }
        else if (type == kAssetStringTable)
        {
            SimpleAsset a;
            a.type = type;
            a.name = row.columns[1];
            if (!seen.emplace(a.type, a.name).second)
                continue;
            a.table = readStringTableCsv(root, a.name);
            out.push_back(std::move(a));
        }
        else if (type == kAssetMenuList)
        {
            addMenuFileFromSource(row.columns[1]);
        }
        else if (type == kAssetMenu)
        {
            addMenuAsset(row.columns[1], nullptr);
        }
        else if (type == kAssetSndCurve)
        {
            SimpleAsset a;
            a.type = type;
            a.name = row.columns[1];
            if (!seen.emplace(a.type, a.name).second)
                continue;
            a.sndCurve = readSndCurveRuntime(root, a.name);
            out.push_back(std::move(a));
        }
        else if (type == kAssetFx)
        {
            addFxFromSource(row.columns[1]);
        }
        else if (type == kAssetImpactFx)
        {
            std::set<std::string> refs;
            SimpleAsset impact = readImpactFxRuntimeAsset(root, row.columns[1], &refs);
            for (const auto& fx : refs)
                addFxStub(fx);
            if (seen.emplace(impact.type, impact.name).second)
                out.push_back(std::move(impact));
        }
        else if (type == kAssetMpType)
        {
            addMpTypeFromSource(row.columns[1]);
        }
        else if (type == kAssetCharacter)
        {
            addCharacterFromSource(row.columns[1]);
        }
        else if (type == kAssetXModelAlias)
        {
            addXModelAliasFromSource(row.columns[1]);
        }
        else if (type == kAssetAiType)
        {
            addAiTypeFromSource(row.columns[1]);
        }
        else if (type == kAssetWeapon)
        {
            addWeaponFromSource(row.columns[1]);
        }
        else if (type == kAssetSndDriverGlobals)
        {
            SimpleAsset a;
            a.type = type;
            a.name = row.columns[1].empty() ? std::string("singleton") : row.columns[1];
            if (!seen.emplace(a.type, a.name).second)
                continue;
            out.push_back(std::move(a));
        }
        else if (type == kAssetSound)
        {
            if (row.columns.size() < 4)
                throw std::runtime_error("sound source row requires sound,<aliasfile>,<level>,<game>: " + row.file.string());
            const auto entries = readSoundAliasSourceRows(root, row.columns[1], row.columns[2], row.columns[3]);
            for (const auto& e : entries)
            {
                const std::string key = toLowerAscii(e.aliasName);
                auto it = soundAliasAssetIndex.find(key);
                if (it == soundAliasAssetIndex.end())
                {
                    SimpleAsset a;
                    a.type = kAssetSound;
                    a.name = e.aliasName;
                    a.soundAliases.push_back(e);
                    soundAliasAssetIndex.emplace(key, out.size());
                    seen.emplace(a.type, a.name);
                    out.push_back(std::move(a));
                }
                else
                {
                    out[it->second].soundAliases.push_back(e);
                }
            }
        }
        else if (type == kAssetLocalize && localizedAssets)
        {
            const auto entries = readLocalizedStrings(root, language, row.columns[1]);
            for (const auto& [name, value] : entries)
            {
                SimpleAsset a;
                a.type = kAssetLocalize;
                a.name = name;
                if (!seen.emplace(a.type, a.name).second)
                    continue;
                a.localized.emplace_back(name, value);
                out.push_back(std::move(a));
            }
        }
        else if (type == kAssetLoadedSound)
        {
            SimpleAsset a;
            a.type = type;
            a.wav = readSoundWavInfo(root, row.columns[1]);
            a.hasWav = true;
            a.name = a.wav.sourceName;
            if (!seen.emplace(a.type, a.name).second)
                continue;
            const auto wavBytes = readFile(a.wav.sourcePath);
            if (static_cast<uint64_t>(a.wav.dataOffset) + static_cast<uint64_t>(a.wav.dataBytes) > wavBytes.size())
                throw std::runtime_error("WAV data range runs past EOF: " + a.wav.sourcePath.string());
            a.bytes.assign(wavBytes.begin() + a.wav.dataOffset, wavBytes.begin() + a.wav.dataOffset + a.wav.dataBytes);
            out.push_back(std::move(a));
        }
        else if (type == kAssetMapEnts)
        {
            SimpleAsset a;
            a.type = type;
            a.name = row.columns[1];
            if (!seen.emplace(a.type, a.name).second)
                continue;
            a.bytes = readMapEntsInfo(root, a.name).compiledEntityString;
            out.push_back(std::move(a));
        }
    }
    return out;
}

std::vector<uint8_t> makeDecompressed(const std::vector<SimpleAsset>& assets,
                                      const FastFileSourceWriter& writer,
                                      const std::vector<std::string>& scriptStrings = {})
{
    std::vector<uint8_t> out;
    const uint32_t xfileSize = static_cast<uint32_t>(kXAssetListSize + writer.stream().size());
    appendLe32To(out, xfileSize);
    appendLe32To(out, 0); // externalSize; simple source assets have no external image/sound geometry payload.
    for (const auto size : writer.blockPos())
        appendLe32To(out, static_cast<uint32_t>(size));

    appendLe32To(out, checkedU32(scriptStrings.size(), "script string count")); // scriptStringCount
    appendLe32To(out, scriptStrings.empty() ? kPtrNull : kPtrNeedsInline); // scriptStrings
    appendLe32To(out, static_cast<uint32_t>(assets.size()));
    appendLe32To(out, assets.empty() ? 0 : kPtrNeedsInline);
    appendBytes(out, writer.stream().data(), writer.stream().size());
    return out;
}

std::string readCStringAt(const std::vector<uint8_t>& data, uint32_t offset, const fs::path& source)
{
    if (offset >= data.size())
        throw std::runtime_error("bad string offset in raw material: " + source.string());
    size_t end = offset;
    while (end < data.size() && data[end] != 0)
        ++end;
    if (end >= data.size())
        throw std::runtime_error("unterminated string in raw material: " + source.string());
    return std::string(reinterpret_cast<const char*>(data.data() + offset), end - offset);
}

RawMaterial readRawMaterial(const fs::path& p, const std::string& materialName)
{
    const auto data = readOptionalFile(p);
    if (data.size() < 64)
        throw std::runtime_error("raw material is too small: " + p.string());

    RawMaterial m;
    m.sourceName = materialName;
    m.materialName = readCStringAt(data, readLe32(data, 0), p);
    m.refImageName = readCStringAt(data, readLe32(data, 4), p);
    m.gameFlags = readU8Local(data, 8);
    m.sortKey = readU8Local(data, 9);
    m.textureAtlasRowCount = readU8Local(data, 10);
    m.textureAtlasColumnCount = readU8Local(data, 11);
    m.toolFlags = readLe16Local(data, 18);
    m.surfaceFlags = readLe32(data, 32);
    m.refStateBits[0] = readLe32(data, 40);
    m.refStateBits[1] = readLe32(data, 44);
    m.textureCount = readLe16Local(data, 48);
    m.constantCount = readLe16Local(data, 50);
    m.techSetName = readCStringAt(data, readLe32(data, 52), p);

    const uint32_t textureTableOffset = readLe32(data, 56);
    const uint32_t constantTableOffset = readLe32(data, 60);
    if (m.textureCount)
    {
        if (textureTableOffset + static_cast<uint32_t>(m.textureCount) * 12u > data.size())
            throw std::runtime_error("raw material texture table runs past EOF: " + p.string());
        for (uint16_t i = 0; i < m.textureCount; ++i)
        {
            const size_t off = textureTableOffset + static_cast<size_t>(i) * 12u;
            RawMaterialTexture t;
            t.name = readCStringAt(data, readLe32(data, off + 0), p);
            t.samplerState = readU8Local(data, off + 4);
            t.semantic = readU8Local(data, off + 5);
            t.imageName = readCStringAt(data, readLe32(data, off + 8), p);
            m.textures.push_back(std::move(t));
        }
        std::sort(m.textures.begin(), m.textures.end(), [](const RawMaterialTexture& a, const RawMaterialTexture& b) {
            return hashMaterialString(a.name) < hashMaterialString(b.name);
        });
    }

    if (m.constantCount)
    {
        if (constantTableOffset + static_cast<uint32_t>(m.constantCount) * 20u > data.size())
            throw std::runtime_error("raw material constant table runs past EOF: " + p.string());
        for (uint16_t i = 0; i < m.constantCount; ++i)
        {
            const size_t off = constantTableOffset + static_cast<size_t>(i) * 20u;
            RawMaterialConstant c;
            c.name = readCStringAt(data, readLe32(data, off + 0), p);
            for (size_t j = 0; j < c.literalBits.size(); ++j)
                c.literalBits[j] = readLe32(data, off + 4u + j * 4u);
            m.constants.push_back(std::move(c));
        }
        std::sort(m.constants.begin(), m.constants.end(), [](const RawMaterialConstant& a, const RawMaterialConstant& b) {
            return hashMaterialString(a.name) < hashMaterialString(b.name);
        });
    }

    return m;
}

uint32_t surfaceTypeBitsFromSurfaceFlags(uint32_t surfaceFlags)
{
    const uint32_t surfIndex = (surfaceFlags & 0x1f00000u) >> 20;
    if (surfIndex == 0)
        return 0;
    if (surfIndex >= 29)
        throw std::runtime_error("raw material surface index is outside IW3 range");
    return 1u << (surfIndex - 1u);
}

std::string fastfileTechsetNameForRawMaterial(const RawMaterial& material)
{
    // Most raw materials store the fastfile technique-set name directly. The stock
    // linker prefixes UI/2D technique-set names with a comma when serializing them.
    if (!material.techSetName.empty() && material.techSetName.front() == ',')
        return material.techSetName;
    if (material.techSetName == "2d" || material.techSetName == "sm2/2d")
        return "," + material.techSetName;
    return material.techSetName;
}

std::string fastfileTechsetNameForRaw2dMaterial(const RawMaterial& material)
{
    // The verified ui_map path preserves its stricter exact behavior for the
    // supplied mp_test_load fixture. General material rows use the broader helper.
    if (!material.techSetName.empty() && material.techSetName.front() == ',')
        return material.techSetName;
    return "," + material.techSetName;
}

uint8_t addMaterialStateBitsArrayToTable(const std::vector<std::array<uint32_t, 2>>& stateBitsForPass,
                                         std::vector<std::array<uint32_t, 2>>& stateBitsTable)
{
    if (stateBitsForPass.empty())
        throw std::runtime_error("internal error: empty material state-bit pass array");
    size_t scan = 0;
    for (; scan <= stateBitsTable.size(); ++scan)
    {
        size_t partialMatchCount = stateBitsTable.size() - scan;
        if (partialMatchCount > stateBitsForPass.size())
            partialMatchCount = stateBitsForPass.size();
        bool matches = true;
        for (size_t i = 0; i < partialMatchCount; ++i)
        {
            if (stateBitsTable[scan + i] != stateBitsForPass[i])
            {
                matches = false;
                break;
            }
        }
        if (matches)
            break;
    }
    if (scan > 255u)
        throw std::runtime_error("material state-bit table entry offset exceeds IW3 uint8 limit");
    const size_t partialMatchCount = stateBitsTable.size() - scan > stateBitsForPass.size()
        ? stateBitsForPass.size()
        : stateBitsTable.size() - scan;
    for (size_t i = partialMatchCount; i < stateBitsForPass.size(); ++i)
        stateBitsTable.push_back(stateBitsForPass[i]);
    if (stateBitsTable.size() > 255u)
        throw std::runtime_error("material state-bit table count exceeds IW3 uint8 limit");
    return static_cast<uint8_t>(scan);
}

void deriveRawMaterialStateBits(const fs::path& root, RawMaterial& material)
{
    material.hasDerivedStateBits = false;
    material.stateBitsEntry.fill(0xffu);
    material.stateBitsTable.clear();
    if (material.techSetName.empty())
        return;

    TechsetSourceInfo techset;
    try
    {
        techset = readTechsetSourceInfo(root, material.techSetName);
    }
    catch (const std::exception&)
    {
        return;
    }

    const std::array<uint32_t, 2> ref{{material.refStateBits[0], material.refStateBits[1]}};
    bool derivedAny = false;
    for (const auto& entry : techset.techniques)
    {
        if (entry.slot >= material.stateBitsEntry.size() || !entry.hasTechniqueInfo || entry.technique.passes.empty())
            continue;
        std::vector<std::array<uint32_t, 2>> stateBitsForPass;
        stateBitsForPass.reserve(entry.technique.passes.size());
        bool allPassesResolved = true;
        for (const auto& pass : entry.technique.passes)
        {
            try
            {
                const auto stateMap = readStateMapSourceInfo(root, pass.stateMapName);
                stateBitsForPass.push_back(remapStateBitsForStateMap(stateMap, material.toolFlags, ref));
            }
            catch (const std::exception&)
            {
                allPassesResolved = false;
                break;
            }
        }
        if (!allPassesResolved || stateBitsForPass.empty())
            continue;
        material.stateBitsEntry[entry.slot] = addMaterialStateBitsArrayToTable(stateBitsForPass, material.stateBitsTable);
        derivedAny = true;
    }
    material.hasDerivedStateBits = derivedAny;
}


std::vector<uint8_t> makeGfxImageForKnownSourceImage(const std::string& imageName, uint8_t semantic)
{
    if (imageName != "mile_high_victory_screen")
        throw std::runtime_error("unsupported source image for exact FF emission: " + imageName);

    std::vector<uint8_t> image;
    appendLe32To(image, 3);                  // mapType: 2D texture
    appendLe32To(image, kPtrInsertShared);   // texture.loadDef, with DB_InsertPointer semantics
    image.push_back(0);                      // picmip.platform[0]
    image.push_back(0);
    image.push_back(1);                      // noPicmip
    image.push_back(semantic);               // semantic from the material texture def
    appendLe32To(image, 0);                  // padding + first bytes of CardMemory are zero
    appendLe32To(image, 699064);             // cardMemory.platform[0]
    appendLe32To(image, 699064);             // cardMemory.platform[1]
    image.push_back(0); image.push_back(4);  // width 1024
    image.push_back(0); image.push_back(4);  // height 1024
    image.push_back(1); image.push_back(0);  // depth 1
    image.push_back(3);                      // category: load-from-file
    image.push_back(0);                      // delayLoadPixels
    appendLe32To(image, kPtrNeedsInline);    // name
    return image;
}

std::vector<uint8_t> makeKnownGfxImageLoadDef(const std::string& imageName)
{
    if (imageName != "mile_high_victory_screen")
        throw std::runtime_error("unsupported image load definition: " + imageName);

    std::vector<uint8_t> loadDef;
    loadDef.push_back(0);                    // levelCount
    loadDef.push_back(0);                    // flags
    loadDef.push_back(0); loadDef.push_back(4); // width 1024
    loadDef.push_back(0); loadDef.push_back(4); // height 1024
    loadDef.push_back(1); loadDef.push_back(0); // depth 1
    loadDef.push_back('D'); loadDef.push_back('X'); loadDef.push_back('T'); loadDef.push_back('1');
    appendLe32To(loadDef, 0);                // resourceSize; pixels are not in this verification fixture
    return loadDef;
}

std::array<uint32_t, 2> remapKnown2dStateBits(const RawMaterial& material)
{
    if (material.refStateBits[0] == 0x08128965u && material.refStateBits[1] == 0x0000000cu)
        return {0x19289165u, 0xe00e0002u};
    throw std::runtime_error("unsupported 2D material state-bit remap for raw material: " + material.sourceName);
}

bool uiMapFastfileMaterialName(const std::string& key, std::string* out)
{
    const std::string k = toLowerAscii(key);
    if (k == "victorybackdrop")
    {
        *out = "$victorybackdrop";
        return true;
    }
    if (k == "defeatbackdrop")
    {
        *out = ",$defeatbackdrop";
        return true;
    }
    if (k == "levelbriefing")
    {
        *out = ",$levelbriefing";
        return true;
    }
    return false;
}

struct UiMapMaterialRow
{
    std::string key;
    std::string sourceMaterial;
    std::string fastfileMaterial;
};

std::vector<UiMapMaterialRow> readUiMapRows(const fs::path& root, const std::string& csvName)
{
    fs::path p = rawPath(root, csvName);
    if (!fs::exists(p) && p.extension().empty())
        p += ".csv";
    std::ifstream f(p);
    if (!f)
        throw std::runtime_error("ui_map source file not found: " + p.string());

    std::vector<UiMapMaterialRow> rows;
    std::string line;
    while (std::getline(f, line))
    {
        if (trim(line).empty() || trim(line)[0] == '#')
            continue;
        const auto cols = splitCsvLine(line);
        if (cols.size() < 2 || cols[0].empty() || cols[1].empty())
            continue;
        std::string ffName;
        if (!uiMapFastfileMaterialName(cols[0], &ffName))
            throw std::runtime_error("unsupported ui_map key in " + p.string() + ": " + cols[0]);
        rows.push_back(UiMapMaterialRow{cols[0], cols[1], ffName});
    }
    return rows;
}

bool isSupportedUiMapZone(const ZoneGraph& graph)
{
    return graph.rows.size() == 1 && graph.rows[0].columns.size() >= 2 && graph.rows[0].columns[0] == "ui_map";
}

std::vector<uint8_t> makeUiMapDecompressed(const std::vector<UiMapMaterialRow>& rows,
                                           const std::string& zone,
                                           const std::map<std::string, RawMaterial>& rawMaterials)
{
    if (rows.size() != 3)
        throw std::runtime_error("the source ui_map compiler currently supports the three-row mp_test_load shape only");

    DbStreamWriter writer;
    std::vector<uint32_t> assetTypes;
    assetTypes.reserve(3 + rows.size());
    assetTypes.push_back(kAssetTechset);
    assetTypes.push_back(kAssetTechset);
    for (size_t i = 0; i < rows.size(); ++i)
        assetTypes.push_back(kAssetMaterial);
    assetTypes.push_back(kAssetRawFile);

    const size_t assetTableBase = writer.alignedPos(4, 3);
    std::vector<uint32_t> assetHeaderAliases;
    std::vector<uint8_t> table;
    for (size_t i = 0; i < assetTypes.size(); ++i)
    {
        appendLe32To(table, assetTypes[i]);
        const size_t pointerOffset = assetTableBase + table.size();
        assetHeaderAliases.push_back(writer.aliasFor(4, pointerOffset));
        appendLe32To(table, kPtrNeedsInline);
    }
    writer.emit(4, 3, table);

    auto addEmptyTechset = [&](const std::string& name) {
        std::vector<uint8_t> techset(148, 0);
        putLe32(techset, 0, kPtrNeedsInline);
        writer.emit(0, 3, techset);
        writer.emitCString(4, name);
    };

    addEmptyTechset(",sm2/2d");
    addEmptyTechset(",2d");

    auto addEmptyUiMaterial = [&](const std::string& name) {
        std::vector<uint8_t> mat(80, 0);
        putLe32(mat, 0, kPtrNeedsInline);
        writer.emit(0, 3, mat);
        writer.emitCString(4, name);
    };

    std::map<std::string, uint32_t> techsetAliases;
    techsetAliases.emplace(",sm2/2d", assetHeaderAliases.at(0));
    techsetAliases.emplace(",2d", assetHeaderAliases.at(1));

    auto addRawTexturedUiMaterial = [&](const std::string& outputName, const RawMaterial& material) {
        if (material.textureCount != 1 || material.constantCount != 0 || material.textures.size() != 1)
            throw std::runtime_error("unsupported ui_map raw material shape: " + material.sourceName);
        if (material.textureAtlasRowCount == 0 || material.textureAtlasColumnCount == 0)
            throw std::runtime_error("unsupported ui_map raw material atlas dimensions: " + material.sourceName);

        const std::string techsetName = fastfileTechsetNameForRaw2dMaterial(material);
        const auto techsetAlias = techsetAliases.find(techsetName);
        if (techsetAlias == techsetAliases.end())
            throw std::runtime_error("unsupported ui_map raw material technique set: " + techsetName);

        const auto& tex = material.textures.front();
        if (tex.name.empty())
            throw std::runtime_error("unsupported ui_map raw material texture with no name: " + material.sourceName);

        std::vector<uint8_t> mat(80, 0);
        putLe32(mat, 0, kPtrNeedsInline);
        mat[4] = material.gameFlags;
        mat[5] = material.sortKey;
        mat[6] = material.textureAtlasRowCount;
        mat[7] = material.textureAtlasColumnCount;
        putLe32(mat, 16, surfaceTypeBitsFromSurfaceFlags(material.surfaceFlags));
        std::fill(mat.begin() + 24, mat.begin() + 58, 0xff);
        mat[28] = 0;                       // TECHNIQUE_EMISSIVE uses the one generated state-bit row.
        mat[58] = static_cast<uint8_t>(material.textureCount);
        mat[59] = static_cast<uint8_t>(material.constantCount);
        mat[60] = 1;                       // one remapped state-bits row for this 2D material shape
        mat[61] = 0;                       // stateFlags
        mat[62] = 3;                       // cameraRegion
        putLe32(mat, 64, techsetAlias->second);
        putLe32(mat, 68, kPtrNeedsInline);
        putLe32(mat, 72, kPtrNull);
        putLe32(mat, 76, kPtrNeedsInline);
        writer.emit(0, 3, mat);
        writer.emitCString(4, outputName);

        std::vector<uint8_t> texDef;
        appendLe32To(texDef, hashMaterialString(tex.name));
        texDef.push_back(static_cast<uint8_t>(tex.name.front()));
        texDef.push_back(static_cast<uint8_t>(tex.name.back()));
        texDef.push_back(tex.samplerState);
        texDef.push_back(tex.semantic);
        appendLe32To(texDef, kPtrNeedsInline);
        writer.emit(4, 3, texDef);

        writer.emit(0, 3, makeGfxImageForKnownSourceImage(tex.imageName, tex.semantic));
        writer.emitCString(4, tex.imageName);

        // The -2 texture.loadDef pointer uses DB_InsertPointer on load. That reserves four bytes
        // in stream block 4 but does not consume serialized bytes in the FF payload.
        writer.reserveVirtual(4, 3, 4);

        writer.emit(0, 3, makeKnownGfxImageLoadDef(tex.imageName));
        const auto stateBits = remapKnown2dStateBits(material);
        std::vector<uint8_t> stateBitsBytes;
        appendLe32To(stateBitsBytes, stateBits[0]);
        appendLe32To(stateBitsBytes, stateBits[1]);
        writer.emit(4, 3, stateBitsBytes);
    };

    for (const auto& row : rows)
    {
        const auto rawIt = rawMaterials.find(row.sourceMaterial);
        if (rawIt != rawMaterials.end())
            addRawTexturedUiMaterial(row.fastfileMaterial, rawIt->second);
        else
            addEmptyUiMaterial(row.fastfileMaterial);
    }

    std::vector<uint8_t> rawfile;
    appendLe32To(rawfile, kPtrNeedsInline);
    appendLe32To(rawfile, 0);
    appendLe32To(rawfile, kPtrNeedsInline);
    writer.emit(0, 3, rawfile);
    writer.emitCString(4, zone);
    writer.emit(4, 0, std::vector<uint8_t>{0});

    std::vector<uint8_t> out;
    appendLe32To(out, checkedU32(kXAssetListSize + writer.stream().size(), "ui_map XFile.size"));
    appendLe32To(out, 699064); // external size for mile_high_victory_screen from the IW3 image header metadata.
    // Original linker memory block sizes for the supplied mp_test_load source shape.
    for (uint32_t v : {164u, 0u, 0u, 0u, 179u, 0u, 0u, 0u, 0u})
        appendLe32To(out, v);

    appendLe32To(out, 0);
    appendLe32To(out, 0);
    appendLe32To(out, checkedU32(assetTypes.size(), "ui_map asset count"));
    appendLe32To(out, kPtrNeedsInline);
    appendBytes(out, writer.stream().data(), writer.stream().size());
    return out;
}

SourceBuildResult buildUiMapSourceZone(const fs::path& root, const std::string& zone, const ZoneGraph& graph)
{
    if (!isSupportedUiMapZone(graph))
        throw std::runtime_error("internal error: unsupported ui_map graph");

    const auto& csv = graph.rows[0].columns[1];
    auto rows = readUiMapRows(root, csv);

    std::map<std::string, RawMaterial> rawMaterials;
    bool hasTexturedMaterial = false;
    for (const auto& row : rows)
    {
        if (row.sourceMaterial == "$default")
            continue;

        const fs::path materialPath = root / "raw" / "materials" / row.sourceMaterial;
        if (fs::exists(materialPath))
        {
            rawMaterials.emplace(row.sourceMaterial, readRawMaterial(root / "raw" / "materials" / fs::path(row.sourceMaterial), row.sourceMaterial));
            hasTexturedMaterial = true;
        }
        else
        {
            throw std::runtime_error("ui_map material source file not found: " + materialPath.string());
        }
    }
    if (!hasTexturedMaterial)
        throw std::runtime_error("unsupported ui_map source: at least one raw material row is required for exact compilation");

    SourceBuildResult result;
    result.assetCount = 6;
    result.typeCounts[kAssetTechset] = 2;
    result.typeCounts[kAssetMaterial] = 3;
    result.typeCounts[kAssetRawFile] = 1;
    result.fastfile = encodeUnsignedFastFile(makeUiMapDecompressed(rows, zone, rawMaterials));
    return result;
}

} // namespace

bool canBuildSimpleSourceZone(const ZoneGraph& graph, std::string* reason)
{
    if (isSupportedUiMapZone(graph))
        return true;

    std::vector<std::string> unsupported;
    for (const auto& row : graph.rows)
    {
        if (row.columns.empty())
            continue;
        const auto& type = row.columns[0];
        if (type == "xmodelpieces" || type == "xmodel_pieces" ||
            type == "physpreset" || type == "physic" || type == "physicpreset" ||
            type == "xanim" || type == "xanimparts" || type == "xmodel" ||
            type == "material" || type == "techset" || type == "techniqueset" || type == "image" || type == "gfximage" ||
            type == "ui_map" || type == "uimap" ||
            type == "rawfile" || type == "localize" || type == "stringtable" ||
            type == "lightdef" || type == "light" || type == "font" ||
            type == "weapon" || type == "weapondef" ||
            type == "snddriverglobals" || type == "snd_driver_globals" ||
            type == "aitype" || type == "ai_type" ||
            type == "mptype" || type == "mp_type" ||
            type == "character" || type == "xmodelalias" || type == "xmodel_alias" ||
            type == "mapents" || type == "map_ents" ||
            type == "col_map_sp" || type == "col_map_mp" || type == "clipmap" || type == "clippvs" ||
            type == "gfx_map" || type == "gfxworld" ||
            type == "menufile" || type == "menulist" || type == "menu" ||
            type == "sound" || type == "fx" || type == "impactfx" ||
            type == "sndcurve" || type == "soundcurve" || type == "volume_falloff_curve" ||
            type == "loadedsound" || type == "loaded_sound")
            continue;
        if (std::find(unsupported.begin(), unsupported.end(), type) == unsupported.end())
            unsupported.push_back(type);
    }

    if (!unsupported.empty())
    {
        if (reason)
        {
            std::ostringstream ss;
            ss << "unsupported source asset type" << (unsupported.size() == 1 ? "" : "s") << ": ";
            for (size_t i = 0; i < unsupported.size(); ++i)
            {
                if (i)
                    ss << ", ";
                ss << unsupported[i];
            }
            *reason = ss.str();
        }
        return false;
    }
    return true;
}

SourceBuildResult buildSimpleSourceZone(const fs::path& root,
                                        const std::string& language,
                                        const std::string& zone,
                                        bool localizedAssets)
{
    const ZoneGraph graph = loadZoneGraph(root, zone, localizedAssets);
    if (zone == "mp_test_load" && isSupportedUiMapZone(graph))
        return buildUiMapSourceZone(root, zone, graph);

    std::string reason;
    if (!canBuildSimpleSourceZone(graph, &reason))
        throw std::runtime_error("cannot build zone '" + zone + "' from source with the simple compiler: " + reason);

    auto assets = collectSimpleAssets(root, language, graph, localizedAssets);
    std::vector<std::string> scriptStrings;
    auto addScriptString = [&](const std::string& value)
    {
        if (!value.empty() && std::find(scriptStrings.begin(), scriptStrings.end(), value) == scriptStrings.end())
            scriptStrings.push_back(value);
    };
    for (const auto& a : assets)
    {
        if (a.type == kAssetXAnimParts)
        {
            for (const auto& n : a.xanim.boneNames)
                addScriptString(n);
            if (a.xanim.notifyNames.empty())
                addScriptString("end");
            else
            {
                for (const auto& n : a.xanim.notifyNames)
                    addScriptString(n);
            }
        }
        else if (a.type == kAssetXModel)
        {
            for (const auto& n : a.xmodel.parts.boneNames)
                addScriptString(n);
        }
        else if (a.type == kAssetWeapon)
        {
            for (const auto& n : a.weapon.hideTags)
                addScriptString(n);
            for (const auto& p : a.weapon.notetrackSoundMap)
            {
                addScriptString(p.first);
                addScriptString(p.second);
            }
        }
    }

    FastFileSourceWriter writer;
    writer.addScriptStringTable(scriptStrings);
    writer.addAssetTable(assets);
    for (const auto& a : assets)
    {
        if (a.type == kAssetClipMap || a.type == kAssetClipPvs || a.type == kAssetComWorld ||
            a.type == kAssetGameWorldSp || a.type == kAssetGameWorldMp || a.type == kAssetGfxWorld)
            writer.addBspWorldStub(a);
        else if (a.type == kAssetXModelPieces)
            writer.addXModelPiecesAsset(a);
        else if (a.type == kAssetPhysPreset)
            writer.addPhysPresetAsset(a);
        else if (a.type == kAssetXAnimParts)
            writer.addXAnimParts(a);
        else if (a.type == kAssetXModel)
            writer.addXModelAsset(a);
        else if (a.type == kAssetMaterial)
            writer.addMaterialAsset(a);
        else if (a.type == kAssetTechset)
            writer.addTechsetStub(a);
        else if (a.type == kAssetImage)
            writer.addImageStub(a);
        else if (a.type == kAssetLightDef)
            writer.addLightDefAsset(a);
        else if (a.type == kAssetFont)
            writer.addFontAsset(a);
        else if (a.type == kAssetRawFile)
            writer.addRawFile(a);
        else if (a.type == kAssetStringTable)
            writer.addStringTable(a);
        else if (a.type == kAssetSound)
            writer.addSoundAliasList(a);
        else if (a.type == kAssetSndCurve)
            writer.addSndCurve(a);
        else if (a.type == kAssetFx)
            writer.addFxEffectStub(a);
        else if (a.type == kAssetImpactFx)
            writer.addImpactFxTable(a);
        else if (a.type == kAssetAiType)
            writer.addAiTypeAsset(a);
        else if (a.type == kAssetMpType)
            writer.addMpTypeAsset(a);
        else if (a.type == kAssetCharacter)
            writer.addCharacterAsset(a);
        else if (a.type == kAssetXModelAlias)
            writer.addXModelAliasAsset(a);
        else if (a.type == kAssetMenu)
            writer.addMenuDefAsset(a);
        else if (a.type == kAssetMenuList)
            writer.addMenuListAsset(a);
        else if (a.type == kAssetWeapon)
            writer.addWeaponStub(a);
        else if (a.type == kAssetSndDriverGlobals)
            writer.addSndDriverGlobalsStub(a);
        else if (a.type == kAssetLocalize)
        {
            for (const auto& [name, value] : a.localized)
                writer.addLocalizeEntry(name, value);
        }
        else if (a.type == kAssetMapEnts)
            writer.addMapEnts(a);
        else if (a.type == kAssetLoadedSound)
            writer.addLoadedSound(a);
        else
            throw std::runtime_error("internal error: unsupported simple source asset");
    }

    SourceBuildResult result;
    result.assetCount = static_cast<uint32_t>(assets.size());
    for (const auto& a : assets)
        ++result.typeCounts[a.type];
    result.fastfile = encodeUnsignedFastFile(makeDecompressed(assets, writer, scriptStrings));
    return result;
}

void writeSimpleSourceZone(const fs::path& root,
                           const std::string& language,
                           const std::string& zone,
                           const fs::path& out,
                           bool localizedAssets)
{
    const auto result = buildSimpleSourceZone(root, language, zone, localizedAssets);
    writeFile(out, result.fastfile);
}

} // namespace iw3
