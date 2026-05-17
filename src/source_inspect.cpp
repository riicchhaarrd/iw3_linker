#include "source_inspect.hpp"

#include "zone_csv.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <map>
#include <iomanip>
#include <iostream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace iw3
{
namespace
{
constexpr uint32_t kBspIdent = 0x50534249u; // "IBSP" on disk, read little-endian.
constexpr uint32_t kBspVersion = 22;
constexpr uint32_t kBspLumpMaterials = 0;
constexpr uint32_t kBspLumpEntities = 39;
constexpr size_t kDiskMaterialSize = 72;
constexpr size_t kDiskMaterialNameSize = 64;

class SourceReader
{
public:
    SourceReader(std::vector<uint8_t> data, fs::path path) : data_(std::move(data)), path_(std::move(path)) {}

    size_t pos() const { return pos_; }
    size_t size() const { return data_.size(); }
    const fs::path& path() const { return path_; }

    void seek(size_t p)
    {
        if (p > data_.size())
            fail("seek past EOF");
        pos_ = p;
    }

    void skip(size_t n)
    {
        require(n, "skip past EOF");
        pos_ += n;
    }

    uint8_t u8()
    {
        require(1, "byte");
        return data_[pos_++];
    }

    uint16_t u16()
    {
        require(2, "uint16");
        const uint16_t v = static_cast<uint16_t>(data_[pos_]) |
                           static_cast<uint16_t>(data_[pos_ + 1] << 8);
        pos_ += 2;
        return v;
    }

    int16_t i16() { return static_cast<int16_t>(u16()); }

    uint32_t u32()
    {
        require(4, "uint32");
        const uint32_t v = static_cast<uint32_t>(data_[pos_]) |
                           (static_cast<uint32_t>(data_[pos_ + 1]) << 8) |
                           (static_cast<uint32_t>(data_[pos_ + 2]) << 16) |
                           (static_cast<uint32_t>(data_[pos_ + 3]) << 24);
        pos_ += 4;
        return v;
    }

    int32_t i32() { return static_cast<int32_t>(u32()); }

    float f32()
    {
        const uint32_t bits = u32();
        float v{};
        static_assert(sizeof(v) == sizeof(bits));
        std::memcpy(&v, &bits, sizeof(v));
        return v;
    }

    std::string cstring()
    {
        const size_t begin = pos_;
        while (pos_ < data_.size() && data_[pos_] != 0)
            ++pos_;
        if (pos_ >= data_.size())
            fail("unterminated string");
        std::string out(reinterpret_cast<const char*>(data_.data() + begin), pos_ - begin);
        ++pos_;
        return out;
    }

    std::string cstringAt(size_t p, size_t maxLen) const
    {
        if (p > data_.size())
            fail("string offset past EOF");
        const size_t endLimit = std::min(data_.size(), p + maxLen);
        size_t end = p;
        while (end < endLimit && data_[end] != 0)
            ++end;
        return std::string(reinterpret_cast<const char*>(data_.data() + p), end - p);
    }

private:
    [[noreturn]] void fail(const std::string& message) const
    {
        throw std::runtime_error(path_.string() + ": " + message);
    }

    void require(size_t n, const char* what) const
    {
        if (n > data_.size() - pos_)
            fail(std::string("unexpected EOF while reading ") + what);
    }

    std::vector<uint8_t> data_;
    fs::path path_;
    size_t pos_{};
};

uint32_t align4(uint32_t v)
{
    return (v + 3u) & ~3u;
}

int16_t completeXModelQuatW(int32_t x, int32_t y, int32_t z)
{
    const int64_t temp = 1073676289ll - (static_cast<int64_t>(x) * x + static_cast<int64_t>(y) * y + static_cast<int64_t>(z) * z);
    if (temp <= 0)
        return 0;
    const double root = std::sqrt(static_cast<double>(temp));
    const auto rounded = static_cast<int32_t>(std::floor(root + 0.5));
    return static_cast<int16_t>(rounded);
}


fs::path sourcePath(const fs::path& root, const std::string& rel)
{
    return root / "raw" / fs::path(rel);
}

fs::path materialPath(const fs::path& root, const std::string& name)
{
    return root / "raw" / "materials" / name;
}

fs::path lightDefPath(const fs::path& root, const std::string& name)
{
    return root / "raw" / "lights" / fs::path(name);
}


std::string lowerAscii(std::string s);

fs::path physPresetPath(const fs::path& root, const std::string& name)
{
    return root / "raw" / "physic" / fs::path(name);
}

std::vector<std::string> splitBackslashFields(const std::string& text)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : text)
    {
        if (c == '\\')
        {
            out.push_back(cur);
            cur.clear();
        }
        else
        {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

float parsePhysFloat(const std::map<std::string, std::string>& fields, const std::string& key, float fallback)
{
    const auto it = fields.find(lowerAscii(key));
    if (it == fields.end() || trim(it->second).empty())
        return fallback;
    char* end = nullptr;
    const std::string value = trim(it->second);
    const float parsed = std::strtof(value.c_str(), &end);
    if (end == value.c_str())
        return fallback;
    return parsed;
}

bool parsePhysBool(const std::map<std::string, std::string>& fields, const std::string& key, bool fallback)
{
    const auto it = fields.find(lowerAscii(key));
    if (it == fields.end() || trim(it->second).empty())
        return fallback;
    const std::string value = lowerAscii(trim(it->second));
    return value == "1" || value == "true" || value == "yes";
}

std::string parsePhysString(const std::map<std::string, std::string>& fields, const std::string& key, const std::string& fallback = {})
{
    const auto it = fields.find(lowerAscii(key));
    if (it == fields.end())
        return fallback;
    return it->second;
}

uint16_t readU16At(const std::vector<uint8_t>& data, size_t off, const fs::path& path)
{
    if (off + 2 > data.size())
        throw std::runtime_error(path.string() + ": unexpected EOF while reading uint16");
    return static_cast<uint16_t>(data[off]) | static_cast<uint16_t>(data[off + 1] << 8);
}

uint32_t readU32At(const std::vector<uint8_t>& data, size_t off, const fs::path& path)
{
    if (off + 4 > data.size())
        throw std::runtime_error(path.string() + ": unexpected EOF while reading uint32");
    return static_cast<uint32_t>(data[off]) |
           (static_cast<uint32_t>(data[off + 1]) << 8) |
           (static_cast<uint32_t>(data[off + 2]) << 16) |
           (static_cast<uint32_t>(data[off + 3]) << 24);
}

uint8_t readU8At(const std::vector<uint8_t>& data, size_t off, const fs::path& path)
{
    if (off >= data.size())
        throw std::runtime_error(path.string() + ": unexpected EOF while reading byte");
    return data[off];
}

std::string readCStringAtRaw(const std::vector<uint8_t>& data, uint32_t offset, const fs::path& path)
{
    if (offset >= data.size())
        throw std::runtime_error(path.string() + ": bad string offset " + std::to_string(offset));
    size_t end = offset;
    while (end < data.size() && data[end] != 0)
        ++end;
    if (end >= data.size())
        throw std::runtime_error(path.string() + ": unterminated string");
    return std::string(reinterpret_cast<const char*>(data.data() + offset), end - offset);
}



fs::path resolveCaseInsensitivePath(const fs::path& base, const fs::path& rel)
{
    if (base.empty())
        return {};
    fs::path cur = base;
    if (!fs::exists(cur))
        return {};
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
        const std::string want = lowerAscii(comp.string());
        bool matched = false;
        std::error_code ec;
        for (const auto& ent : fs::directory_iterator(cur, ec))
        {
            if (lowerAscii(ent.path().filename().string()) == want)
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

std::vector<fs::path> fontNameCandidates(const std::string& name)
{
    std::vector<fs::path> rels;
    rels.emplace_back(fs::path(name));
    if (name.find('/') == std::string::npos && name.find('\\') == std::string::npos)
        rels.emplace_back(fs::path("fonts") / name);
    return rels;
}


uint32_t techsetTechniqueSlotForLabel(const std::string& label)
{
    static const std::map<std::string, uint32_t> kSlots{
        {"depth prepass", 0},
        {"build floatz", 1},
        {"build shadowmap depth", 2},
        {"build shadowmap color", 3},
        {"unlit", 4},
        {"emissive", 5},
        {"emissive shadow", 6},
        {"lit", 7},
        {"lit sun", 8},
        {"lit sun shadow", 9},
        {"lit spot", 10},
        {"lit spot shadow", 11},
        {"lit omni", 12},
        {"lit omni shadow", 13},
        {"lit instanced", 14},
        {"lit instanced sun", 15},
        {"lit instanced sun shadow", 16},
        {"lit instanced spot", 17},
        {"lit instanced spot shadow", 18},
        {"lit instanced omni", 19},
        {"lit instanced omni shadow", 20},
        {"light spot", 21},
        {"light omni", 22},
        {"light spot shadow", 23},
        {"fakelight normal", 24},
        {"fakelight view", 25},
        {"sunlight preview", 26},
        {"case texture", 27},
        {"solid wireframe", 28},
        {"shaded wireframe", 29},
        {"shadowcookie caster", 30},
        {"shadowcookie receiver", 31},
        {"debug bumpmap", 32},
        {"debug bumpmap instanced", 33},
    };
    const auto it = kSlots.find(lowerAscii(trim(label)));
    if (it == kSlots.end())
        return 0xffffffffu;
    return it->second;
}

fs::path resolveTechsetSourcePath(const fs::path& root, std::string name)
{
    name = trim(name);
    if (name.empty())
        return {};
    fs::path rel(name);
    if (rel.extension().empty())
        rel += ".techset";
    const fs::path base = root / "raw" / "techsets";
    fs::path direct = resolveCaseInsensitivePath(base, rel);
    if (!direct.empty() && fs::is_regular_file(direct))
        return direct;
    direct = resolveCaseInsensitivePath(base / "sm2", rel.filename());
    if (!direct.empty() && fs::is_regular_file(direct))
        return direct;
    return {};
}

fs::path resolveTechniqueSourcePath(const fs::path& root, std::string name)
{
    name = trim(name);
    if (name.empty())
        return {};
    fs::path rel(name);
    if (rel.extension().empty())
        rel += ".tech";
    const fs::path base = root / "raw" / "techniques";
    fs::path direct = resolveCaseInsensitivePath(base, rel);
    if (!direct.empty() && fs::is_regular_file(direct))
        return direct;
    direct = resolveCaseInsensitivePath(base / "sm2", rel.filename());
    if (!direct.empty() && fs::is_regular_file(direct))
        return direct;
    return {};
}

std::string stripLineComment(std::string line);

fs::path resolveStateMapSourcePath(const fs::path& root, std::string name)
{
    name = trim(name);
    if (name.empty())
        return {};
    fs::path rel(name);
    if (rel.extension().empty())
        rel += ".sm";
    const fs::path base = root / "raw" / "statemaps";
    const fs::path direct = resolveCaseInsensitivePath(base, rel);
    if (!direct.empty() && fs::is_regular_file(direct))
        return direct;
    return {};
}

struct StateMapBitNameLocal
{
    const char* name;
    uint32_t bits;
};

struct StateMapBitGroupLocal
{
    const char* name;
    const StateMapBitNameLocal* bitNames;
    uint32_t mask[2];
};

const StateMapBitNameLocal kAlphaTestBitNames[] = {
    {"Always", 0x800u}, {"GE128", 0x3000u}, {"GT0", 0x1000u}, {"LT128", 0x2000u}, {nullptr, 0}
};
const StateMapBitNameLocal kBlendOpRgbBitNames[] = {
    {"Disable", 0u}, {"Add", 0x100u}, {"Subtract", 0x200u}, {"RevSubtract", 0x300u},
    {"Min", 0x400u}, {"Max", 0x500u}, {nullptr, 0}
};
const StateMapBitNameLocal kSrcBlendRgbBitNames[] = {
    {"Zero", 1u}, {"One", 2u}, {"SrcColor", 3u}, {"InvSrcColor", 4u}, {"SrcAlpha", 5u},
    {"InvSrcAlpha", 6u}, {"DestAlpha", 7u}, {"InvDestAlpha", 8u}, {"DestColor", 9u},
    {"InvDestColor", 10u}, {nullptr, 0}
};
const StateMapBitNameLocal kDstBlendRgbBitNames[] = {
    {"Zero", 0x10u}, {"One", 0x20u}, {"SrcColor", 0x30u}, {"InvSrcColor", 0x40u},
    {"SrcAlpha", 0x50u}, {"InvSrcAlpha", 0x60u}, {"DestAlpha", 0x70u}, {"InvDestAlpha", 0x80u},
    {"DestColor", 0x90u}, {"InvDestColor", 0xA0u}, {nullptr, 0}
};
const StateMapBitNameLocal kBlendOpAlphaBitNames[] = {
    {"Disable", 0u}, {"Add", 0x1000000u}, {"Subtract", 0x2000000u}, {"RevSubtract", 0x3000000u},
    {"Min", 0x4000000u}, {"Max", 0x5000000u}, {nullptr, 0}
};
const StateMapBitNameLocal kSrcBlendAlphaBitNames[] = {
    {"Zero", 0x10000u}, {"One", 0x20000u}, {"SrcColor", 0x30000u}, {"InvSrcColor", 0x40000u},
    {"SrcAlpha", 0x50000u}, {"InvSrcAlpha", 0x60000u}, {"DestAlpha", 0x70000u},
    {"InvDestAlpha", 0x80000u}, {"DestColor", 0x90000u}, {"InvDestColor", 0xA0000u}, {nullptr, 0}
};
const StateMapBitNameLocal kDstBlendAlphaBitNames[] = {
    {"Zero", 0x100000u}, {"One", 0x200000u}, {"SrcColor", 0x300000u}, {"InvSrcColor", 0x400000u},
    {"SrcAlpha", 0x500000u}, {"InvSrcAlpha", 0x600000u}, {"DestAlpha", 0x700000u},
    {"InvDestAlpha", 0x800000u}, {"DestColor", 0x900000u}, {"InvDestColor", 0xA00000u}, {nullptr, 0}
};
const StateMapBitNameLocal kCullFaceBitNames[] = {
    {"None", 0x4000u}, {"Back", 0x8000u}, {"Front", 0xC000u}, {nullptr, 0}
};
const StateMapBitNameLocal kColorWriteRgbBitNames[] = {
    {"Enable", 0x8000000u}, {"Disable", 0u}, {nullptr, 0}
};
const StateMapBitNameLocal kColorWriteAlphaBitNames[] = {
    {"Enable", 0x10000000u}, {"Disable", 0u}, {nullptr, 0}
};
const StateMapBitNameLocal kDepthTestBitNames[] = {
    {"Disable", 2u}, {"Less", 4u}, {"LessEqual", 0xCu}, {"Equal", 8u}, {"Always", 0u}, {nullptr, 0}
};
const StateMapBitNameLocal kDepthWriteBitNames[] = {
    {"Enable", 1u}, {"Disable", 0u}, {nullptr, 0}
};
const StateMapBitNameLocal kPolygonOffsetBitNames[] = {
    {"0", 0u}, {"1", 0x10u}, {"2", 0x20u}, {"shadowmap", 0x30u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilBitNames[] = {
    {"Disable", 0u}, {"OneSided", 0x40u}, {"TwoSided", 0xC0u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilFuncFrontBitNames[] = {
    {"Never", 0u}, {"Less", 0x20000u}, {"Equal", 0x40000u}, {"LessEqual", 0x60000u},
    {"Greater", 0x80000u}, {"NotEqual", 0xA0000u}, {"GreaterEqual", 0xC0000u},
    {"Always", 0xE0000u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilOpFrontPassBitNames[] = {
    {"Keep", 0u}, {"Zero", 0x100u}, {"Replace", 0x200u}, {"IncrSat", 0x300u}, {"DecrSat", 0x400u},
    {"Invert", 0x500u}, {"Incr", 0x600u}, {"Decr", 0x700u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilOpFrontFailBitNames[] = {
    {"Keep", 0u}, {"Zero", 0x800u}, {"Replace", 0x1000u}, {"IncrSat", 0x1800u}, {"DecrSat", 0x2000u},
    {"Invert", 0x2800u}, {"Incr", 0x3000u}, {"Decr", 0x3800u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilOpFrontZFailBitNames[] = {
    {"Keep", 0u}, {"Zero", 0x4000u}, {"Replace", 0x8000u}, {"IncrSat", 0xC000u}, {"DecrSat", 0x10000u},
    {"Invert", 0x14000u}, {"Incr", 0x18000u}, {"Decr", 0x1C000u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilFuncBackBitNames[] = {
    {"Never", 0u}, {"Less", 0x20000000u}, {"Equal", 0x40000000u}, {"LessEqual", 0x60000000u},
    {"Greater", 0x80000000u}, {"NotEqual", 0xA0000000u}, {"GreaterEqual", 0xC0000000u},
    {"Always", 0xE0000000u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilOpBackPassBitNames[] = {
    {"Keep", 0u}, {"Zero", 0x100000u}, {"Replace", 0x200000u}, {"IncrSat", 0x300000u},
    {"DecrSat", 0x400000u}, {"Invert", 0x500000u}, {"Incr", 0x600000u}, {"Decr", 0x700000u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilOpBackFailBitNames[] = {
    {"Keep", 0u}, {"Zero", 0x800000u}, {"Replace", 0x1000000u}, {"IncrSat", 0x1800000u},
    {"DecrSat", 0x2000000u}, {"Invert", 0x2800000u}, {"Incr", 0x3000000u}, {"Decr", 0x3800000u}, {nullptr, 0}
};
const StateMapBitNameLocal kStencilOpBackZFailBitNames[] = {
    {"Keep", 0u}, {"Zero", 0x4000000u}, {"Replace", 0x8000000u}, {"IncrSat", 0xC000000u},
    {"DecrSat", 0x10000000u}, {"Invert", 0x14000000u}, {"Incr", 0x18000000u}, {"Decr", 0x1C000000u}, {nullptr, 0}
};
const StateMapBitNameLocal kWireframeBitNames[] = {
    {"Enable", 0x80000000u}, {"Disable", 0u}, {nullptr, 0}
};

const StateMapBitGroupLocal kStateMapSrcBitGroups[] = {
    {"mtlAlphaTest", kAlphaTestBitNames, {0x3800u, 0u}},
    {"mtlBlendOp", kBlendOpRgbBitNames, {0x700u, 0u}},
    {"mtlSrcBlend", kSrcBlendRgbBitNames, {0xFu, 0u}},
    {"mtlDestBlend", kDstBlendRgbBitNames, {0xF0u, 0u}},
    {"mtlBlendOpAlpha", kBlendOpAlphaBitNames, {0x7000000u, 0u}},
    {"mtlSrcBlendAlpha", kSrcBlendAlphaBitNames, {0xF0000u, 0u}},
    {"mtlDestBlendAlpha", kDstBlendAlphaBitNames, {0xF00000u, 0u}},
    {"mtlCullFace", kCullFaceBitNames, {0xC000u, 0u}},
    {"mtlColorWriteRgb", kColorWriteRgbBitNames, {0x8000000u, 0u}},
    {"mtlColorWriteAlpha", kColorWriteAlphaBitNames, {0x10000000u, 0u}},
    {"mtlDepthTest", kDepthTestBitNames, {0u, 0xEu}},
    {"mtlDepthWrite", kDepthWriteBitNames, {0u, 0x1u}},
    {"mtlPolygonOffset", kPolygonOffsetBitNames, {0u, 0x30u}},
    {"mtlStencil", kStencilBitNames, {0u, 0xC0u}},
    {"mtlStencilFuncFront", kStencilFuncFrontBitNames, {0u, 0xE0000u}},
    {"mtlStencilOpFrontPass", kStencilOpFrontPassBitNames, {0u, 0x700u}},
    {"mtlStencilOpFrontFail", kStencilOpFrontFailBitNames, {0u, 0x3800u}},
    {"mtlStencilOpFrontZFail", kStencilOpFrontZFailBitNames, {0u, 0x1C000u}},
    {"mtlStencilFuncBack", kStencilFuncBackBitNames, {0u, 0xE0000u}},
    {"mtlStencilOpBackPass", kStencilOpBackPassBitNames, {0u, 0x700u}},
    {"mtlStencilOpBackFail", kStencilOpBackFailBitNames, {0u, 0x3800u}},
    {"mtlStencilOpBackZFail", kStencilOpBackZFailBitNames, {0u, 0x1C000u}},
    {nullptr, nullptr, {0u, 0u}}
};

const StateMapBitGroupLocal kDstAlphaTestBitGroups[] = {
    {"alphaTest", kAlphaTestBitNames, {0x3800u, 0u}}, {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstBlendFuncRgbBitGroups[] = {
    {"blendFuncRgb", kBlendOpRgbBitNames, {0x700u, 0u}},
    {"blendFuncRgb", kSrcBlendRgbBitNames, {0x70Fu, 0u}},
    {"blendFuncRgb", kDstBlendRgbBitNames, {0x7F0u, 0u}},
    {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstBlendFuncAlphaBitGroups[] = {
    {"blendFuncAlpha", kBlendOpAlphaBitNames, {0x7000000u, 0u}},
    {"blendFuncAlpha", kSrcBlendAlphaBitNames, {0xF0000u, 0u}},
    {"blendFuncAlpha", kDstBlendAlphaBitNames, {0xF00000u, 0u}},
    {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstCullFaceBitGroups[] = {
    {"cullFace", kCullFaceBitNames, {0xC000u, 0u}}, {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstDepthTestBitGroups[] = {
    {"depthTest", kDepthTestBitNames, {0u, 0xEu}}, {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstDepthWriteBitGroups[] = {
    {"depthWrite", kDepthWriteBitNames, {0u, 0x1u}}, {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstColorWriteBitGroups[] = {
    {"colorWrite", kColorWriteRgbBitNames, {0x8000000u, 0u}},
    {"colorWrite", kColorWriteAlphaBitNames, {0x10000000u, 0u}},
    {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstPolygonOffsetBitGroups[] = {
    {"polygonOffset", kPolygonOffsetBitNames, {0u, 0x30u}}, {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstWireframeBitGroups[] = {
    {"wireframe", kWireframeBitNames, {0x80000000u, 0u}}, {nullptr, nullptr, {0u, 0u}}
};
const StateMapBitGroupLocal kDstStencilBitGroups[] = {
    {"stencil", kStencilBitNames, {0u, 0xC0u}},
    {"stencil", kStencilFuncFrontBitNames, {0u, 0xE0000u}},
    {"stencil", kStencilOpFrontPassBitNames, {0u, 0x700u}},
    {"stencil", kStencilOpFrontFailBitNames, {0u, 0x3800u}},
    {"stencil", kStencilOpFrontZFailBitNames, {0u, 0x1C000u}},
    {"stencil", kStencilFuncBackBitNames, {0u, 0xE0000u}},
    {"stencil", kStencilOpBackPassBitNames, {0u, 0x700u}},
    {"stencil", kStencilOpBackFailBitNames, {0u, 0x3800u}},
    {"stencil", kStencilOpBackZFailBitNames, {0u, 0x1C000u}},
    {nullptr, nullptr, {0u, 0u}}
};

struct StateMapRuleSetSpec
{
    const char* name;
    const StateMapBitGroupLocal* dstGroups;
};

const StateMapRuleSetSpec kStateMapRuleSetSpecs[] = {
    {"alphaTest", kDstAlphaTestBitGroups},
    {"blendFunc", kDstBlendFuncRgbBitGroups},
    {"separateAlphaBlendFunc", kDstBlendFuncAlphaBitGroups},
    {"cullFace", kDstCullFaceBitGroups},
    {"depthTest", kDstDepthTestBitGroups},
    {"depthWrite", kDstDepthWriteBitGroups},
    {"colorWrite", kDstColorWriteBitGroups},
    {"polygonOffset", kDstPolygonOffsetBitGroups},
    {"stencil", kDstStencilBitGroups},
    {"wireframe", kDstWireframeBitGroups},
};

class StateMapTokenStream
{
public:
    StateMapTokenStream(std::string text, fs::path path) : path_(std::move(path))
    {
        tokenize(std::move(text));
    }

    bool eof() const { return pos_ >= tokens_.size(); }
    const std::string& peek() const
    {
        if (eof())
            fail("unexpected EOF");
        return tokens_[pos_];
    }
    std::string consume()
    {
        const std::string t = peek();
        ++pos_;
        return t;
    }
    bool match(const std::string& token)
    {
        if (!eof() && peek() == token)
        {
            ++pos_;
            return true;
        }
        return false;
    }
    void expect(const std::string& token)
    {
        if (!match(token))
            fail("expected '" + token + "'" + (eof() ? std::string() : ", found '" + peek() + "'"));
    }
    [[noreturn]] void fail(const std::string& message) const
    {
        throw std::runtime_error(path_.string() + ": " + message);
    }

private:
    void tokenize(std::string text)
    {
        for (size_t i = 0; i < text.size();)
        {
            const unsigned char ch = static_cast<unsigned char>(text[i]);
            if (std::isspace(ch))
            {
                ++i;
                continue;
            }
            if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/')
            {
                i += 2;
                while (i < text.size() && text[i] != '\n')
                    ++i;
                continue;
            }
            if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '*')
            {
                i += 2;
                while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/'))
                    ++i;
                if (i + 1 >= text.size())
                    fail("unterminated block comment");
                i += 2;
                continue;
            }
            if (i + 1 < text.size() && ((text[i] == '&' && text[i + 1] == '&') || (text[i] == '=' && text[i + 1] == '=')))
            {
                tokens_.push_back(text.substr(i, 2));
                i += 2;
                continue;
            }
            if (std::string("{}:;,").find(text[i]) != std::string::npos)
            {
                tokens_.push_back(text.substr(i, 1));
                ++i;
                continue;
            }
            if (text[i] == '"')
            {
                const size_t q1 = text.find('"', i + 1);
                if (q1 == std::string::npos)
                    fail("unterminated string literal");
                tokens_.push_back(text.substr(i + 1, q1 - i - 1));
                i = q1 + 1;
                continue;
            }
            size_t j = i;
            while (j < text.size())
            {
                const unsigned char cj = static_cast<unsigned char>(text[j]);
                if (std::isspace(cj) || std::string("{}:;,&=\"").find(text[j]) != std::string::npos)
                    break;
                if (text[j] == '/' && j + 1 < text.size() && (text[j + 1] == '/' || text[j + 1] == '*'))
                    break;
                ++j;
            }
            if (j == i)
                fail("unexpected character '" + std::string(1, text[i]) + "'");
            tokens_.push_back(text.substr(i, j - i));
            i = j;
        }
    }

    fs::path path_;
    std::vector<std::string> tokens_;
    size_t pos_{};
};

const StateMapBitNameLocal* findStateMapBitName(const StateMapBitNameLocal* names, const std::string& token)
{
    const std::string want = lowerAscii(token);
    for (const StateMapBitNameLocal* it = names; it && it->name; ++it)
        if (lowerAscii(it->name) == want)
            return it;
    return nullptr;
}

const StateMapBitGroupLocal* findStateMapSrcBitGroup(const std::string& token)
{
    const std::string want = lowerAscii(token);
    for (const StateMapBitGroupLocal* it = kStateMapSrcBitGroups; it->name; ++it)
        if (lowerAscii(it->name) == want)
            return it;
    return nullptr;
}

unsigned stateMapMaskIndex(const StateMapBitGroupLocal& group)
{
    if (group.mask[0])
        return 0;
    if (group.mask[1])
        return 1;
    throw std::runtime_error("internal error: state-map group has no mask");
}

StateMapRuleInfo parseStateMapCondition(StateMapTokenStream& ts)
{
    StateMapRuleInfo rule;
    if (lowerAscii(ts.peek()) == "default")
    {
        rule.defaultRule = true;
        rule.conditionText = ts.consume();
        ts.expect(":");
        return rule;
    }

    std::ostringstream condition;
    bool first = true;
    while (true)
    {
        const std::string sourceName = ts.consume();
        const StateMapBitGroupLocal* group = findStateMapSrcBitGroup(sourceName);
        if (!group)
            ts.fail("unknown state-map condition source '" + sourceName + "'");
        ts.expect("==");
        const std::string valueName = ts.consume();
        const StateMapBitNameLocal* bit = findStateMapBitName(group->bitNames, valueName);
        if (!bit)
            ts.fail("invalid state-map condition value '" + valueName + "' for " + sourceName);
        const unsigned index = stateMapMaskIndex(*group);
        rule.stateBitsMask[index] |= group->mask[index];
        rule.stateBitsValue[index] |= bit->bits;
        if (!first)
            condition << " && ";
        condition << sourceName << " == " << valueName;
        first = false;
        if (ts.match(":"))
            break;
        ts.expect("&&");
    }
    rule.conditionText = condition.str();
    return rule;
}

void applyStateMapValue(StateMapTokenStream& ts, const StateMapBitGroupLocal* dstGroups, std::vector<StateMapRuleInfo>& rules, size_t firstPending)
{
    if (firstPending >= rules.size())
        ts.fail("state-map value without a pending rule condition");

    StateMapRuleInfo value;
    if (lowerAscii(ts.peek()) == "passthrough")
    {
        value.passthrough = true;
        value.valueText = ts.consume();
        ts.expect(";");
    }
    else
    {
        uint32_t clearMask[2]{};
        std::ostringstream valueText;
        for (size_t groupIndex = 0; dstGroups[groupIndex].name; ++groupIndex)
        {
            const StateMapBitGroupLocal& group = dstGroups[groupIndex];
            const std::string token = ts.consume();
            const StateMapBitNameLocal* bit = findStateMapBitName(group.bitNames, token);
            if (!bit)
                ts.fail("invalid state-map value '" + token + "' for " + group.name);
            const unsigned index = stateMapMaskIndex(group);
            value.stateBitsSet[index] |= bit->bits;
            clearMask[index] |= group.mask[index];
            if (groupIndex)
                valueText << ", ";
            valueText << token;
            if (dstGroups[groupIndex + 1].name)
                ts.expect(",");
            else
                ts.expect(";");
        }
        value.stateBitsClear[0] = ~clearMask[0];
        value.stateBitsClear[1] = ~clearMask[1];
        value.valueText = valueText.str();
    }

    for (size_t i = firstPending; i < rules.size(); ++i)
    {
        rules[i].stateBitsSet[0] = value.stateBitsSet[0];
        rules[i].stateBitsSet[1] = value.stateBitsSet[1];
        rules[i].stateBitsClear[0] = value.stateBitsClear[0];
        rules[i].stateBitsClear[1] = value.stateBitsClear[1];
        rules[i].passthrough = value.passthrough;
        rules[i].valueText = value.valueText;
    }
}

StateMapRuleSetInfo parseStateMapRuleSet(StateMapTokenStream& ts, const StateMapRuleSetSpec& spec)
{
    ts.expect(spec.name);
    ts.expect("{");
    StateMapRuleSetInfo set;
    set.name = spec.name;
    size_t firstPending = 0;
    while (!ts.match("}"))
    {
        if (ts.eof())
            ts.fail("unterminated state-map rule set '" + std::string(spec.name) + "'");
        const std::string tokenLower = lowerAscii(ts.peek());
        if (tokenLower == "default" || findStateMapSrcBitGroup(ts.peek()))
        {
            set.rules.push_back(parseStateMapCondition(ts));
            if (set.rules.size() > 256)
                ts.fail("state-map rule set '" + std::string(spec.name) + "' exceeds 256 rules");
        }
        else
        {
            applyStateMapValue(ts, spec.dstGroups, set.rules, firstPending);
            firstPending = set.rules.size();
        }
    }
    if (set.rules.empty())
        ts.fail("state-map rule set '" + std::string(spec.name) + "' has no rules");
    if (firstPending != set.rules.size())
        ts.fail("state-map rule set '" + std::string(spec.name) + "' is missing a value");
    return set;
}

StateMapSourceInfo readStateMapSourceInfoAtPath(const fs::path& p, const std::string& requestedName)
{
    const auto data = readFile(p);
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());
    StateMapTokenStream ts(text, p);

    StateMapSourceInfo info;
    info.sourceName = requestedName;
    info.sourcePath = p;
    info.fileBytes = data.size();
    for (const auto& spec : kStateMapRuleSetSpecs)
    {
        auto set = parseStateMapRuleSet(ts, spec);
        info.totalRules += static_cast<uint32_t>(set.rules.size());
        for (const auto& rule : set.rules)
        {
            if (rule.passthrough)
                ++info.passthroughRules;
            if (!rule.defaultRule)
                ++info.conditionalRules;
        }
        info.ruleSets.push_back(std::move(set));
    }
    if (!ts.eof())
        ts.fail("trailing tokens after state-map rule sets");
    info.ruleSetCount = static_cast<uint32_t>(info.ruleSets.size());
    return info;
}


bool parseQuotedStringFrom(const std::string& text, size_t from, std::string* out)
{
    const size_t q0 = text.find('"', from);
    if (q0 == std::string::npos)
        return false;
    const size_t q1 = text.find('"', q0 + 1);
    if (q1 == std::string::npos)
        return false;
    if (out)
        *out = text.substr(q0 + 1, q1 - q0 - 1);
    return true;
}

bool parseShaderDeclLine(const std::string& line, const std::string& keyword, std::string* model, std::string* name)
{
    std::string t = trim(line);
    if (t.rfind(keyword, 0) != 0)
        return false;
    const size_t keywordEnd = keyword.size();
    const size_t quote = t.find('"', keywordEnd);
    if (quote == std::string::npos)
        throw std::runtime_error("shader declaration is missing quoted shader name: " + line);
    if (!parseQuotedStringFrom(t, quote, name))
        throw std::runtime_error("shader declaration has unterminated quoted shader name: " + line);
    if (model)
        *model = trim(t.substr(keywordEnd, quote - keywordEnd));
    return true;
}

bool parseBracketedIndexName(const std::string& text, const std::string& stem, unsigned maxExclusive, uint8_t base, uint8_t* out)
{
    if (text.rfind(stem + "[", 0) != 0 || text.empty() || text.back() != ']')
        return false;
    const size_t lb = stem.size();
    const std::string number = text.substr(lb + 1, text.size() - lb - 2);
    if (number.empty())
        return false;
    unsigned value = 0;
    for (char c : number)
    {
        if (c < '0' || c > '9')
            return false;
        value = value * 10u + static_cast<unsigned>(c - '0');
    }
    if (value >= maxExclusive)
        return false;
    if (out)
        *out = static_cast<uint8_t>(base + value);
    return true;
}

bool techniqueStreamDestForName(const std::string& rawName, uint8_t* dest)
{
    const std::string name = lowerAscii(trim(rawName));
    if (name == "position")
    {
        *dest = 0;
        return true;
    }
    if (name == "normal")
    {
        *dest = 1;
        return true;
    }
    if (parseBracketedIndexName(name, "color", 2, 2, dest))
        return true;
    if (parseBracketedIndexName(name, "texcoord", 8, 4, dest))
        return true;
    return false;
}

bool techniqueStreamSourceForName(const std::string& rawName, uint8_t* source)
{
    const std::string name = lowerAscii(trim(rawName));
    if (name == "position")
    {
        *source = 0;
        return true;
    }
    if (name == "color")
    {
        *source = 1;
        return true;
    }
    if (name == "normal")
    {
        *source = 3;
        return true;
    }
    if (name == "tangent")
    {
        *source = 4;
        return true;
    }
    uint8_t indexed{};
    if (parseBracketedIndexName(name, "texcoord", 3, 0, &indexed))
    {
        *source = indexed == 0 ? 2u : static_cast<uint8_t>(indexed + 4u);
        return true;
    }
    if (parseBracketedIndexName(name, "normaltransform", 2, 7, source))
        return true;
    return false;
}

TechniqueVertexRouting parseTechniqueVertexRoutingLine(const std::string& line)
{
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
        throw std::runtime_error("vertex declaration line is missing '=': " + line);

    std::string lhs = trim(line.substr(0, eq));
    std::string rhs = trim(line.substr(eq + 1));
    if (!rhs.empty() && rhs.back() == ';')
        rhs = trim(rhs.substr(0, rhs.size() - 1));
    lhs = lowerAscii(lhs);
    rhs = lowerAscii(rhs);

    if (lhs.rfind("vertex.", 0) != 0)
        throw std::runtime_error("vertex declaration destination must start with vertex.: " + line);
    if (rhs.rfind("code.", 0) != 0)
        throw std::runtime_error("vertex declaration source must start with code.: " + line);

    TechniqueVertexRouting route;
    route.destName = lhs.substr(7);
    route.sourceName = rhs.substr(5);
    if (!techniqueStreamDestForName(route.destName, &route.streamDest))
        throw std::runtime_error("unknown vertex declaration destination '" + route.destName + "'");
    if (!techniqueStreamSourceForName(route.sourceName, &route.source))
        throw std::runtime_error("unknown vertex declaration source '" + route.sourceName + "'");

    // IW3's D3DX-derived varying input table uses the stream destination as the
    // resource destination for POSITION/NORMAL/COLOR/TEXCOORD semantics.
    route.resourceDest = route.streamDest;
    return route;
}

std::string techniqueVertexDeclSignature(const std::vector<TechniqueVertexRouting>& routes)
{
    std::ostringstream ss;
    for (const auto& r : routes)
        ss << static_cast<unsigned>(r.source) << ':' << static_cast<unsigned>(r.resourceDest) << ';';
    return ss.str();
}

std::string shaderHashHex(uint32_t v)
{
    std::ostringstream ss;
    ss << std::hex << std::nouppercase << std::setfill('0') << std::setw(8) << v;
    return ss.str();
}

uint32_t hashAssetNameExact(const std::string& name)
{
    uint32_t hash = 0;
    for (unsigned char c : name)
        hash = static_cast<uint32_t>(c) ^ (33u * hash);
    return hash;
}

bool parseShaderModelString(const std::string& model, uint8_t* major, uint8_t* minor)
{
    const std::string t = trim(model);
    const size_t dot = t.find('.');
    if (dot == std::string::npos)
        return false;
    const std::string majorText = t.substr(0, dot);
    const std::string minorText = t.substr(dot + 1);
    char* end = nullptr;
    const unsigned long maj = std::strtoul(majorText.c_str(), &end, 10);
    if (!end || *end != '\0')
        return false;
    end = nullptr;
    const unsigned long min = std::strtoul(minorText.c_str(), &end, 10);
    if (!end || *end != '\0' || maj > 255 || min > 255)
        return false;
    if (major)
        *major = static_cast<uint8_t>(maj);
    if (minor)
        *minor = static_cast<uint8_t>(min);
    return true;
}

std::string shaderTargetName(const std::string& shaderType, uint8_t major, uint8_t minor)
{
    return lowerAscii(shaderType) + "_" + std::to_string(static_cast<unsigned>(major)) + "_" +
           std::to_string(static_cast<unsigned>(minor));
}

struct ShaderNameTable
{
    bool present{};
    std::map<uint32_t, uint32_t> vertex;
    std::map<uint32_t, uint32_t> pixel;
    std::set<uint32_t> vertexCacheValues;
    std::set<uint32_t> pixelCacheValues;
};

void parseShaderNamePairs(const std::vector<uint8_t>& data, const fs::path& path, size_t* off,
                          uint32_t count, std::map<uint32_t, uint32_t>* out,
                          std::set<uint32_t>* values, const char* label)
{
    uint32_t prev = 0;
    bool havePrev = false;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (*off + 8 > data.size())
            throw std::runtime_error(path.string() + ": truncated shader_names " + label + " table");
        const uint32_t key = readU32At(data, *off, path);
        const uint32_t val = readU32At(data, *off + 4, path);
        *off += 8;
        if (havePrev && key <= prev)
            throw std::runtime_error(path.string() + ": shader_names " + label + " table is not sorted");
        havePrev = true;
        prev = key;
        (*out)[key] = val;
        values->insert(val);
    }
}

ShaderNameTable readShaderNameTableUncached(const fs::path& root)
{
    ShaderNameTable table;
    const fs::path path = root / "raw" / "shader_bin" / "shader_names";
    if (!fs::exists(path))
        return table;
    table.present = true;
    const auto data = readFile(path);
    if (data.size() < 8)
        throw std::runtime_error(path.string() + ": shader_names file is too small");
    size_t off = 0;
    const uint32_t vertexCount = readU32At(data, off, path);
    off += 4;
    parseShaderNamePairs(data, path, &off, vertexCount, &table.vertex, &table.vertexCacheValues, "vertex");
    if (off + 4 > data.size())
        throw std::runtime_error(path.string() + ": shader_names is missing pixel table count");
    const uint32_t pixelCount = readU32At(data, off, path);
    off += 4;
    parseShaderNamePairs(data, path, &off, pixelCount, &table.pixel, &table.pixelCacheValues, "pixel");
    if (off != data.size())
        throw std::runtime_error(path.string() + ": shader_names has trailing bytes");
    return table;
}

const ShaderNameTable& cachedShaderNameTable(const fs::path& root)
{
    static std::map<std::string, ShaderNameTable> cache;
    const std::string key = fs::absolute(root).generic_string();
    const auto it = cache.find(key);
    if (it != cache.end())
        return it->second;
    return cache.emplace(key, readShaderNameTableUncached(root)).first->second;
}

bool parseShaderBinFilename(const fs::path& path, std::string* shaderType, std::string* target,
                            uint32_t* cacheHash)
{
    const std::string name = lowerAscii(path.filename().string());
    if (name.size() != 15)
        return false;
    if ((name.rfind("vs_", 0) != 0 && name.rfind("ps_", 0) != 0) || name[4] != '_' || name[6] != '_')
        return false;
    const std::string type = name.substr(0, 2);
    const std::string targetName = name.substr(0, 6);
    const std::string hex = name.substr(7);
    uint32_t value = 0;
    for (char c : hex)
    {
        value <<= 4;
        if (c >= '0' && c <= '9')
            value |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f')
            value |= static_cast<uint32_t>(c - 'a' + 10);
        else
            return false;
    }
    if (shaderType)
        *shaderType = type;
    if (target)
        *target = targetName;
    if (cacheHash)
        *cacheHash = value;
    return true;
}

void parseShaderTargetName(const std::string& targetName, std::string* shaderType, uint8_t* major, uint8_t* minor)
{
    const std::string t = lowerAscii(trim(targetName));
    if (t.size() != 6 || (t.rfind("vs_", 0) != 0 && t.rfind("ps_", 0) != 0) || t[4] != '_')
        throw std::runtime_error("invalid shader target name: " + targetName);
    if (shaderType)
        *shaderType = t.substr(0, 2);
    if (major)
        *major = static_cast<uint8_t>(t[3] - '0');
    if (minor)
        *minor = static_cast<uint8_t>(t[5] - '0');
}

std::vector<uint8_t> readShaderProgramPayload(const fs::path& path, const std::string& expectedType,
                                              const std::string& expectedTarget, ShaderProgramInfo* info)
{
    const auto data = readFile(path);
    if (data.size() < 8)
        throw std::runtime_error(path.string() + ": shader bytecode file is too small");
    const uint32_t programBytes = readU32At(data, 0, path);
    if (programBytes != data.size() - 4)
        throw std::runtime_error(path.string() + ": shader byte count header does not match file size");
    if ((programBytes % 4) != 0)
        throw std::runtime_error(path.string() + ": shader program byte count is not DWORD aligned");
    const uint32_t token = readU32At(data, 4, path);
    const uint16_t tokenType = static_cast<uint16_t>(token >> 16);
    const uint8_t major = static_cast<uint8_t>((token >> 8) & 0xffu);
    const uint8_t minor = static_cast<uint8_t>(token & 0xffu);
    const uint16_t expectedTokenType = lowerAscii(expectedType) == "vs" ? 0xfffeu : 0xffffu;
    if (tokenType != expectedTokenType)
        throw std::runtime_error(path.string() + ": shader bytecode token type does not match " + expectedType);
    std::string targetType;
    uint8_t targetMajor = 0;
    uint8_t targetMinor = 0;
    parseShaderTargetName(expectedTarget, &targetType, &targetMajor, &targetMinor);
    if (targetType != lowerAscii(expectedType) || major != targetMajor || minor != targetMinor)
        throw std::runtime_error(path.string() + ": shader bytecode token does not match target " + expectedTarget);
    if (programBytes / 4 > std::numeric_limits<uint16_t>::max())
        throw std::runtime_error(path.string() + ": shader program is too large for IW3 loadDef");

    if (info)
    {
        info->sourcePath = path;
        info->fileBytes = data.size();
        info->programBytes = programBytes;
        info->programDwords = programBytes / 4;
        info->bytecodeMajor = major;
        info->bytecodeMinor = minor;
        info->bytecodeType = tokenType;
        info->loadForRenderer = (major == 3 && minor == 0) ? 1u : 0u;
    }
    return std::vector<uint8_t>(data.begin() + 4, data.end());
}

std::string shaderProgramStatusLine(const ShaderProgramInfo& p)
{
    if (p.sourceName.empty())
        return "missing shader declaration";
    std::ostringstream ss;
    ss << p.shaderType << " " << p.declaredModel << " " << p.sourceName << " hash " << shaderHashHex(p.sourceNameHash);
    if (!p.nameTablePresent)
    {
        ss << " (shader_names missing)";
        return ss.str();
    }
    if (!p.nameTableEntryPresent)
    {
        ss << " (not in shader_names)";
        return ss.str();
    }
    ss << " -> " << p.targetName << "_" << shaderHashHex(p.cacheNameHash);
    if (!p.bytecodePresent)
    {
        ss << " (bytecode missing)";
        return ss.str();
    }
    ss << " (" << p.programBytes << " bytes, " << p.programDwords << " dwords, renderer " << p.loadForRenderer << ")";
    return ss.str();
}


uint32_t hashMaterialIdentifier(const std::string& s)
{
    uint32_t hash = 0;
    for (unsigned char c : s)
        hash = static_cast<uint32_t>((c | 0x20u) ^ (33u * hash));
    return hash;
}

bool shaderParameterTypeFromD3DType(uint16_t type, uint16_t* out)
{
    switch (type)
    {
    case 3:  *out = 0; return true; // D3DXPT_FLOAT -> SHADER_PARAM_FLOAT4.
    case 12: *out = 1; return true; // D3DXPT_SAMPLER2D.
    case 13: *out = 2; return true; // D3DXPT_SAMPLER3D.
    case 14: *out = 3; return true; // D3DXPT_SAMPLERCUBE.
    default: return false;
    }
}

std::string ctabStringAt(const std::vector<uint8_t>& data, size_t offset, size_t limit, const fs::path& path)
{
    if (offset >= limit || offset >= data.size())
        throw std::runtime_error(path.string() + ": CTAB string offset is out of range");
    size_t end = offset;
    while (end < limit && end < data.size() && data[end] != 0)
        ++end;
    if (end >= limit || end >= data.size())
        throw std::runtime_error(path.string() + ": unterminated CTAB string");
    return std::string(reinterpret_cast<const char*>(data.data() + offset), end - offset);
}

std::vector<ShaderUniformInfo> parseShaderUniformsFromProgramData(const std::vector<uint8_t>& program, const fs::path& path)
{
    std::vector<ShaderUniformInfo> uniforms;
    size_t off = 0;
    while (off + 4 <= program.size())
    {
        const uint32_t token = readU32At(program, off, path);
        if (token == 0x0000ffffu)
            break;
        const uint16_t opcode = static_cast<uint16_t>(token & 0xffffu);
        if (opcode != 0xfffeu)
        {
            off += 4;
            continue;
        }

        const uint32_t commentDwords = token >> 16;
        const size_t commentBegin = off + 4;
        const size_t commentEnd = commentBegin + static_cast<size_t>(commentDwords) * 4u;
        if (commentEnd > program.size())
            throw std::runtime_error(path.string() + ": shader comment token runs past EOF");
        if (commentDwords > 0 && commentBegin + 4 <= commentEnd &&
            program[commentBegin + 0] == 'C' && program[commentBegin + 1] == 'T' &&
            program[commentBegin + 2] == 'A' && program[commentBegin + 3] == 'B')
        {
            const size_t base = commentBegin + 4;
            if (base + 28 > commentEnd)
                throw std::runtime_error(path.string() + ": truncated CTAB header");
            const uint32_t constants = readU32At(program, base + 12, path);
            const uint32_t constantInfoOff = readU32At(program, base + 16, path);
            if (base + constantInfoOff > commentEnd)
                throw std::runtime_error(path.string() + ": CTAB constant table offset is out of range");
            for (uint32_t i = 0; i < constants; ++i)
            {
                const size_t ci = base + constantInfoOff + static_cast<size_t>(i) * 20u;
                if (ci + 20 > commentEnd)
                    throw std::runtime_error(path.string() + ": truncated CTAB constant record");
                const uint32_t nameOff = readU32At(program, ci + 0, path);
                const uint16_t registerSet = readU16At(program, ci + 4, path);
                const uint16_t registerIndex = readU16At(program, ci + 6, path);
                const uint16_t registerCount = readU16At(program, ci + 8, path);
                const uint32_t typeInfoOff = readU32At(program, ci + 12, path);
                const size_t ti = base + typeInfoOff;
                if (ti + 10 > commentEnd)
                    throw std::runtime_error(path.string() + ": truncated CTAB type record");
                const uint16_t klass = readU16At(program, ti + 0, path);
                const uint16_t type = readU16At(program, ti + 2, path);
                uint16_t parameterType = 0;
                if (!shaderParameterTypeFromD3DType(type, &parameterType))
                    continue;
                const std::string name = ctabStringAt(program, base + nameOff, commentEnd, path);
                for (uint16_t paramIndex = 0; paramIndex < registerCount; ++paramIndex)
                {
                    ShaderUniformInfo u;
                    u.name = name;
                    u.registerSet = registerSet;
                    u.registerIndex = registerIndex;
                    u.registerCount = registerCount;
                    u.parameterIndex = paramIndex;
                    u.resourceDest = static_cast<uint16_t>(registerIndex + paramIndex);
                    u.parameterType = parameterType;
                    u.isTransposed = klass == 3;
                    uniforms.push_back(u);
                }
            }
        }
        off = commentEnd;
    }
    return uniforms;
}

bool parseFloatLiteralExpression(const std::string& expr, std::array<float, 4>* out)
{
    const std::string t = lowerAscii(trim(expr));
    unsigned count = 0;
    if (t.rfind("float1", 0) == 0) count = 1;
    else if (t.rfind("float2", 0) == 0) count = 2;
    else if (t.rfind("float3", 0) == 0) count = 3;
    else if (t.rfind("float4", 0) == 0) count = 4;
    else return false;

    const size_t lb = t.find('(');
    const size_t rb = t.rfind(')');
    if (lb == std::string::npos || rb == std::string::npos || rb <= lb)
        return false;
    std::array<float, 4> values{{0.0f, 0.0f, 0.0f, 1.0f}};
    std::string inside = t.substr(lb + 1, rb - lb - 1);
    std::vector<std::string> parts;
    std::string cur;
    std::istringstream ss(inside);
    while (std::getline(ss, cur, ','))
        parts.push_back(trim(cur));
    if (parts.size() != count)
        return false;
    for (unsigned i = 0; i < count; ++i)
    {
        char* end = nullptr;
        const float v = std::strtof(parts[i].c_str(), &end);
        if (end == parts[i].c_str() || *end != '\0')
            return false;
        values[i] = v;
    }
    if (out)
        *out = values;
    return true;
}

bool parseCodeSamplerExpression(const std::string& expr, uint32_t* out)
{
    const std::string source = lowerAscii(trim(expr));
    if (source.rfind("sampler.", 0) != 0)
        return false;
    const std::string name = source.substr(8);
    static const std::map<std::string, uint32_t> kSamplers{
        {"black", 0}, {"white", 1}, {"identitynormalmap", 2},
        {"lightmap", 4}, {"lightmap.primary", 4}, {"lightmap.secondary", 5},
        {"shadowcookie", 6}, {"shadowmapsun", 7}, {"shadowmapspot", 8},
        {"feedback", 9}, {"resolvedpostsun", 10}, {"resolvedscene", 11},
        {"posteffect0", 12}, {"posteffect1", 13}, {"sky", 14},
        {"light", 15}, {"light.attenuation", 15}, {"dynamicshadow", 16},
        {"outdoor", 17}, {"floatz", 18}, {"processedfloatz", 19},
        {"rawfloatz", 20}, {"casetexture", 21}, {"cinematicy", 22},
        {"cinematiccr", 23}, {"cinematiccb", 24}, {"cinematica", 25},
        {"reflectionprobe", 26},
    };
    const auto it = kSamplers.find(name);
    if (it == kSamplers.end())
        return false;
    if (out)
        *out = it->second;
    return true;
}

uint8_t updateFrequencyForCodeSampler(uint32_t sampler)
{
    static const uint8_t kUpdateFreq[27]{
        2, 2, 2, 2, 3, 3, 2, 2, 2, 1, 2, 2, 2, 2, 2, 1, 1, 2, 2, 2, 2, 1, 1, 1, 1, 1, 3
    };
    if (sampler >= 27)
        return 2;
    return kUpdateFreq[sampler];
}

uint8_t updateFrequencyForCodeConst(uint32_t codeIndex)
{
    // Values mirror IW3's update-frequency buckets for the explicit constants
    // this parser can currently resolve.  Unmapped constants fall back to the
    // stable bucket rather than being emitted as dynamic per-frame data.
    switch (codeIndex)
    {
    case 0: case 1: case 2: case 3: case 4:
        return 0;
    case 10: case 11: case 15: case 16: case 17: case 18:
    case 21: case 22: case 23: case 24: case 25: case 26:
    case 27: case 28: case 35: case 36: case 37:
        return 1;
    default:
        return 2;
    }
}

bool parseCodeConstantExpression(const std::string& expr, uint32_t* out)
{
    const std::string source = lowerAscii(trim(expr));
    if (source.rfind("constant.", 0) != 0)
        return false;
    const std::string name = source.substr(9);
    static const std::map<std::string, uint32_t> kConstants{
        {"light.position", 0}, {"light.diffuse", 1}, {"light.specular", 2},
        {"light.spotdir", 3}, {"light.spotfactors", 4}, {"nearplaneorg", 5},
        {"nearplane.org", 5}, {"nearplanedx", 6}, {"nearplane.dx", 6},
        {"nearplanedy", 7}, {"nearplane.dy", 7}, {"shadowparms", 8},
        {"shadowmappolygonoffset", 9}, {"rendertargetsize", 10},
        {"light.falloffplacement", 11}, {"dofequationviewmodelandfarblur", 12},
        {"dofequationscene", 13}, {"doflerpscale", 14}, {"doflerpbias", 15},
        {"dofrowdelta", 16}, {"particlecloudcolor", 17}, {"gametime", 18},
        {"pixelcostfracs", 19}, {"pixelcostdecode", 20}, {"filtertap", 21},
        {"shadowmapswitchpartition", 32}, {"shadowmapscale", 33}, {"znear", 34},
        {"sun.position", 35}, {"sun.diffuse", 36}, {"sun.specular", 37},
        {"lightinglookupscale", 38}, {"debugbumpmap", 39}, {"materialcolor", 40},
        {"fogconsts", 41}, {"fogcolor", 42}, {"glowsetup", 43},
        {"glowapply", 44}, {"colorbias", 45}, {"colortintbase", 46},
        {"colortintdelta", 47}, {"outdoorfeatherparms", 48}, {"envmapparms", 49},
        {"spotshadowmappixeladjust", 50}, {"clipspacelookupscale", 51},
        {"clipspacelookupoffset", 52}, {"particlecloudmatrix", 53},
        {"depthfromclip", 54}, {"codemesharg", 55}, {"baseLightingCoords", 57},
        {"baselightingcoords", 57},
        {"worldmatrix", 58}, {"inverseworldmatrix", 59}, {"transposeworldmatrix", 60},
        {"inversetransposeworldmatrix", 61}, {"viewmatrix", 62}, {"inverseviewmatrix", 63},
        {"transposeviewmatrix", 64}, {"inversetransposeviewmatrix", 65}, {"projectionmatrix", 66},
        {"inverseprojectionmatrix", 67}, {"transposeprojectionmatrix", 68}, {"inversetransposeprojectionmatrix", 69},
        {"worldviewmatrix", 70}, {"inverseworldviewmatrix", 71}, {"transposeworldviewmatrix", 72},
        {"inversetransposeworldviewmatrix", 73}, {"viewprojectionmatrix", 74}, {"inverseviewprojectionmatrix", 75},
        {"transposeviewprojectionmatrix", 76}, {"inversetransposeviewprojectionmatrix", 77},
        {"worldviewprojectionmatrix", 78}, {"inverseworldviewprojectionmatrix", 79}, {"transposeworldviewprojectionmatrix", 80},
        {"inversetransposeworldviewprojectionmatrix", 81}, {"shadowlookupmatrix", 82}, {"inverseshadowlookupmatrix", 83},
        {"transposeshadowlookupmatrix", 84}, {"inversetransposeshadowlookupmatrix", 85},
        {"worldoutdoorlookupmatrix", 86}, {"inverseworldoutdoorlookupmatrix", 87},
        {"transposeworldoutdoorlookupmatrix", 88}, {"inversetransposeworldoutdoorlookupmatrix", 89}
    };
    const auto it = kConstants.find(name);
    if (it == kConstants.end())
        return false;
    if (out)
        *out = it->second;
    return true;
}

int compareArgsForCombining(const TechniquePassArgumentRecord& a, const TechniquePassArgumentRecord& b)
{
    const bool aSamplerLike = a.type == 4 || a.type == 2;
    const bool bSamplerLike = b.type == 4 || b.type == 2;
    if (aSamplerLike != bSamplerLike)
        return aSamplerLike ? 1 : -1;
    if (a.dest != b.dest)
        return a.dest < b.dest ? -1 : 1;
    if (a.type != b.type)
        return a.type < b.type ? -1 : 1;
    if (a.data != b.data)
        return a.data < b.data ? -1 : 1;
    return 0;
}

bool tryCombineTechniqueArgs(TechniquePassArgumentRecord& a, const TechniquePassArgumentRecord& b)
{
    if (a.type != b.type)
        return false;
    if (a.type != 3 && a.type != 5)
        return false;
    const uint16_t firstRow = static_cast<uint8_t>((a.data >> 16) & 0xffu);
    const uint16_t rowCount = static_cast<uint8_t>((a.data >> 24) & 0xffu);
    const uint16_t nextFirstRow = static_cast<uint8_t>((b.data >> 16) & 0xffu);
    const uint16_t nextRowCount = static_cast<uint8_t>((b.data >> 24) & 0xffu);
    const uint16_t index = static_cast<uint16_t>(a.data & 0xffffu);
    const uint16_t nextIndex = static_cast<uint16_t>(b.data & 0xffffu);
    if (rowCount + a.dest != b.dest)
        return false;
    if (index < 0x3au || index != nextIndex)
        return false;
    if (rowCount + firstRow != nextFirstRow)
        return false;
    if (nextRowCount + rowCount + firstRow < 2 || nextRowCount + rowCount + firstRow > 4)
        return false;
    a.data = (a.data & 0x00ffffffu) | (static_cast<uint32_t>(rowCount + nextRowCount) << 24);
    return true;
}

std::vector<TechniquePassArgumentRecord> combineTechniqueArguments(std::vector<TechniquePassArgumentRecord> args)
{
    std::sort(args.begin(), args.end(), [](const auto& a, const auto& b) { return compareArgsForCombining(a, b) < 0; });
    if (args.empty())
        return args;
    std::vector<TechniquePassArgumentRecord> out;
    out.reserve(args.size());
    out.push_back(args.front());
    for (size_t i = 1; i < args.size(); ++i)
    {
        if (!tryCombineTechniqueArgs(out.back(), args[i]))
            out.push_back(args[i]);
    }
    return out;
}

uint8_t materialArgUpdateFrequency(const TechniquePassArgumentRecord& arg)
{
    if (arg.type == 4)
        return updateFrequencyForCodeSampler(arg.data);
    if (arg.type == 3 || arg.type == 5)
        return updateFrequencyForCodeConst(arg.data & 0xffffu);
    return 2;
}

int compareArgsForRuntime(const TechniquePassArgumentRecord& a, const TechniquePassArgumentRecord& b)
{
    const uint8_t fa = materialArgUpdateFrequency(a);
    const uint8_t fb = materialArgUpdateFrequency(b);
    if (fa != fb)
        return fa < fb ? -1 : 1;
    if (a.type != b.type)
        return a.type < b.type ? -1 : 1;
    if (a.type == 0 || a.type == 6 || a.type == 2)
    {
        if (a.data != b.data)
            return a.data < b.data ? -1 : 1;
    }
    else if (a.dest != b.dest)
    {
        return a.dest < b.dest ? -1 : 1;
    }
    if (a.dest != b.dest)
        return a.dest < b.dest ? -1 : 1;
    if (a.data != b.data)
        return a.data < b.data ? -1 : 1;
    return 0;
}

const ShaderUniformInfo* findAssignedUniform(const ShaderProgramInfo& shader, const std::string& paramName, bool* ambiguous)
{
    const std::string want = lowerAscii(trim(paramName));
    const ShaderUniformInfo* found = nullptr;
    if (ambiguous)
        *ambiguous = false;
    for (const auto& u : shader.uniforms)
    {
        if (lowerAscii(u.name) != want)
            continue;
        if (found)
        {
            if (ambiguous)
                *ambiguous = true;
            return nullptr;
        }
        found = &u;
    }
    return found;
}

void appendResolvedShaderArguments(TechniquePassSourceInfo& pass, const ShaderProgramInfo& shader,
                                   const std::vector<TechniqueShaderAssignment>& assignments,
                                   bool vertexShader, std::vector<TechniquePassArgumentRecord>* out)
{
    if (!shader.bytecodePresent)
    {
        pass.unsupportedArgAssignments += static_cast<uint32_t>(assignments.size());
        return;
    }
    for (const auto& assignment : assignments)
    {
        bool ambiguous = false;
        const ShaderUniformInfo* uniform = findAssignedUniform(shader, assignment.paramName, &ambiguous);
        if (!uniform)
        {
            if (ambiguous)
                ++pass.unsupportedArgAssignments;
            else
                ++pass.ignoredArgAssignments;
            continue;
        }

        TechniquePassArgumentRecord arg;
        arg.dest = uniform->resourceDest;
        arg.paramName = assignment.paramName;
        arg.sourceExpression = assignment.sourceExpression;
        const std::string rhs = trim(assignment.sourceExpression);
        const std::string rhsLower = lowerAscii(rhs);

        if (rhsLower.rfind("material.", 0) == 0)
        {
            const std::string materialName = trim(rhs.substr(9));
            if (uniform->parameterType == 0)
                arg.type = vertexShader ? 0u : 6u;
            else if (uniform->parameterType >= 1 && uniform->parameterType <= 3)
                arg.type = 2u;
            else
            {
                ++pass.unsupportedArgAssignments;
                continue;
            }
            arg.data = hashMaterialIdentifier(materialName);
        }
        else if (rhsLower.rfind("sampler.", 0) == 0)
        {
            uint32_t sampler = 0;
            if (uniform->parameterType < 1 || uniform->parameterType > 3 || !parseCodeSamplerExpression(rhs, &sampler))
            {
                ++pass.unsupportedArgAssignments;
                continue;
            }
            arg.type = 4;
            arg.data = sampler;
            const uint8_t freq = updateFrequencyForCodeSampler(sampler);
            arg.updateFrequency = freq;
            if (sampler == 10) pass.inferredTechniqueFlags |= 1u;
            if (sampler == 11) pass.inferredTechniqueFlags |= 2u;
            if (sampler == 18 || sampler == 19 || sampler == 20) pass.inferredTechniqueFlags |= 0x20u;
            if (freq == 3)
            {
                if (sampler == 26 && arg.dest == 1) pass.customSamplerFlags |= 1u;
                else if (sampler == 4 && arg.dest == 2) pass.customSamplerFlags |= 2u;
                else if (sampler == 5 && arg.dest == 3) pass.customSamplerFlags |= 4u;
                else
                {
                    ++pass.unsupportedArgAssignments;
                    continue;
                }
                ++pass.resolvedArgAssignments;
                continue;
            }
        }
        else if (rhsLower.rfind("constant.", 0) == 0)
        {
            uint32_t codeIndex = 0;
            if (uniform->parameterType != 0 || !parseCodeConstantExpression(rhs, &codeIndex))
            {
                ++pass.unsupportedArgAssignments;
                continue;
            }
            arg.type = vertexShader ? 3u : 5u;
            uint16_t storedIndex = static_cast<uint16_t>(codeIndex);
            uint8_t firstRow = 0;
            if (codeIndex < 0x3au)
            {
                storedIndex = static_cast<uint16_t>(codeIndex);
            }
            else
            {
                if (uniform->isTransposed)
                    storedIndex = static_cast<uint16_t>(((codeIndex - 58u) ^ 2u) + 58u);
                firstRow = 0;
            }
            arg.data = static_cast<uint32_t>(storedIndex) | (static_cast<uint32_t>(firstRow) << 16) | (1u << 24);
            arg.updateFrequency = updateFrequencyForCodeConst(storedIndex);
            if (!vertexShader && storedIndex == 4)
                pass.inferredTechniqueFlags |= 0x10u;
        }
        else
        {
            std::array<float, 4> literal{};
            if (uniform->parameterType != 0 || !parseFloatLiteralExpression(rhs, &literal))
            {
                ++pass.unsupportedArgAssignments;
                continue;
            }
            arg.type = vertexShader ? 1u : 7u;
            arg.data = 0xffffffffu;
            arg.literal = literal;
            arg.hasInlineLiteral = true;
        }

        arg.updateFrequency = materialArgUpdateFrequency(arg);
        ++pass.resolvedArgAssignments;
        out->push_back(arg);
    }
}

void finalizeTechniquePassArguments(TechniquePassSourceInfo& pass)
{
    std::vector<TechniquePassArgumentRecord> args;
    args.reserve(pass.vertexAssignments.size() + pass.pixelAssignments.size());
    appendResolvedShaderArguments(pass, pass.vertexShaderProgram, pass.vertexAssignments, true, &args);
    appendResolvedShaderArguments(pass, pass.pixelShaderProgram, pass.pixelAssignments, false, &args);
    args = combineTechniqueArguments(std::move(args));
    std::sort(args.begin(), args.end(), [](const auto& a, const auto& b) { return compareArgsForRuntime(a, b) < 0; });

    std::vector<TechniquePassArgumentRecord> emitted;
    emitted.reserve(args.size());
    uint32_t perPrim = 0;
    uint32_t perObj = 0;
    uint32_t stable = 0;
    for (auto& arg : args)
    {
        const uint8_t freq = materialArgUpdateFrequency(arg);
        arg.updateFrequency = freq;
        if (freq == 3)
            continue;
        if (freq == 0)
            ++perPrim;
        else if (freq == 1)
            ++perObj;
        else
            ++stable;
        emitted.push_back(arg);
    }
    if (perPrim > 255 || perObj > 255 || stable > 255)
        throw std::runtime_error("technique pass argument count exceeds IW3 uint8 limit");
    pass.perPrimArgCount = static_cast<uint8_t>(perPrim);
    pass.perObjArgCount = static_cast<uint8_t>(perObj);
    pass.stableArgCount = static_cast<uint8_t>(stable);
    pass.materialArgs = std::move(emitted);
}

void classifyTechniqueShaderAssignment(TechniquePassSourceInfo& pass, const std::string& block, const std::string& line)
{
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
        return;
    if (block == "vertex")
        ++pass.vertexArgAssignments;
    else if (block == "pixel")
        ++pass.pixelArgAssignments;
    else
        return;

    const std::string lhs = lowerAscii(trim(line.substr(0, eq)));
    std::string rhs = trim(line.substr(eq + 1));
    if (!rhs.empty() && rhs.back() == ';')
        rhs = trim(rhs.substr(0, rhs.size() - 1));
    const std::string rhsLower = lowerAscii(rhs);

    TechniqueShaderAssignment assignment;
    assignment.paramName = lhs;
    assignment.sourceExpression = rhs;
    if (block == "vertex")
        pass.vertexAssignments.push_back(assignment);
    else
        pass.pixelAssignments.push_back(assignment);

    if (lhs.find("sampler") != std::string::npos)
        ++pass.samplerArgAssignments;
    if (rhsLower.find("material.") != std::string::npos)
        ++pass.materialArgAssignments;
    else if (rhsLower.find("code.") != std::string::npos || rhsLower.find("constant.") != std::string::npos || rhsLower.find("sampler.") != std::string::npos)
        ++pass.codeArgAssignments;
    else
        ++pass.literalArgAssignments;
}

void finalizeTechniquePass(TechniquePassSourceInfo& pass, const fs::path& p, const fs::path& root)
{
    const std::string passLabel = " pass " + std::to_string(pass.passIndex);
    if (pass.stateMapName.empty())
        throw std::runtime_error(p.string() + ": missing stateMap declaration in" + passLabel);
    if (pass.vertexShaderName.empty())
        throw std::runtime_error(p.string() + ": missing vertexShader declaration in" + passLabel);
    if (pass.pixelShaderName.empty())
        throw std::runtime_error(p.string() + ": missing pixelShader declaration in" + passLabel);
    if (pass.vertexRouting.empty())
        throw std::runtime_error(p.string() + ": missing vertex declaration assignments in" + passLabel);

    std::sort(pass.vertexRouting.begin(), pass.vertexRouting.end(), [](const TechniqueVertexRouting& a, const TechniqueVertexRouting& b) {
        if (a.source != b.source)
            return a.source < b.source;
        return a.resourceDest < b.resourceDest;
    });
    pass.vertexRouting.erase(std::unique(pass.vertexRouting.begin(), pass.vertexRouting.end(),
        [](const TechniqueVertexRouting& a, const TechniqueVertexRouting& b) {
            return a.source == b.source && a.resourceDest == b.resourceDest;
        }), pass.vertexRouting.end());
    if (pass.vertexRouting.size() > 16)
        throw std::runtime_error(p.string() + ": vertex declaration route count exceeds IW3 limit in" + passLabel);
    pass.vertexDeclHasOptionalSource = std::any_of(pass.vertexRouting.begin(), pass.vertexRouting.end(),
        [](const TechniqueVertexRouting& r) { return r.source >= 5u; });
    pass.vertexShaderProgram = resolveShaderProgramInfo(root, "vs", pass.vertexShaderModel, pass.vertexShaderName);
    pass.pixelShaderProgram = resolveShaderProgramInfo(root, "ps", pass.pixelShaderModel, pass.pixelShaderName);
    finalizeTechniquePassArguments(pass);
}

TechniqueSourceInfo readTechniqueSourceInfoAtPath(const fs::path& p, const std::string& requestedName, const fs::path& root)
{
    const std::string cacheKey = fs::absolute(root).generic_string() + "|" + fs::absolute(p).generic_string() + "|" + requestedName;
    static std::map<std::string, TechniqueSourceInfo> cache;
    const auto cached = cache.find(cacheKey);
    if (cached != cache.end())
        return cached->second;

    const auto data = readFile(p);
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());

    TechniqueSourceInfo info;
    info.sourceName = requestedName;
    info.sourcePath = p;
    info.fileBytes = data.size();

    std::istringstream lines(text);
    std::string line;
    uint32_t lineNo = 0;
    bool inPass = false;
    std::string block;
    std::string pendingBlock;
    int blockDepth = 0;
    TechniquePassSourceInfo pass;

    auto beginShaderBlock = [&](const std::string& name, const std::string& t) {
        if (t.find('{') != std::string::npos)
        {
            block = name;
            blockDepth = 1;
        }
        else
        {
            pendingBlock = name;
        }
    };

    auto finishPass = [&]() {
        finalizeTechniquePass(pass, p, root);
        info.passes.push_back(pass);
        pass = TechniquePassSourceInfo{};
    };

    while (std::getline(lines, line))
    {
        ++lineNo;
        std::string t = trim(stripLineComment(line));
        if (t.empty())
            continue;
        if (t.rfind("#include", 0) == 0)
            continue;

        if (!inPass)
        {
            if (t.find('{') != std::string::npos)
            {
                inPass = true;
                block.clear();
                pendingBlock.clear();
                blockDepth = 0;
                pass = TechniquePassSourceInfo{};
                pass.passIndex = static_cast<uint32_t>(info.passes.size());
            }
            continue;
        }

        if (!pendingBlock.empty() && t.find('{') != std::string::npos)
        {
            block = pendingBlock;
            pendingBlock.clear();
            blockDepth = 1;
            continue;
        }

        if (!block.empty())
        {
            if (t.find('{') != std::string::npos)
                blockDepth += static_cast<int>(std::count(t.begin(), t.end(), '{'));
            if (t.find('}') != std::string::npos)
            {
                blockDepth -= static_cast<int>(std::count(t.begin(), t.end(), '}'));
                if (blockDepth <= 0)
                {
                    block.clear();
                    blockDepth = 0;
                }
                continue;
            }
            if (t.find('=') != std::string::npos)
                classifyTechniqueShaderAssignment(pass, block, t);
            continue;
        }

        const std::string lower = lowerAscii(t);
        if (lower == "}" || lower == "};")
        {
            finishPass();
            inPass = false;
            continue;
        }
        if (lower.rfind("statemap", 0) == 0)
        {
            if (!parseQuotedStringFrom(t, 0, &pass.stateMapName))
                throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": stateMap declaration is missing a quoted name");
            pass.stateMapPresent = !resolveStateMapSourcePath(root, pass.stateMapName).empty();
            continue;
        }
        if (parseShaderDeclLine(t, "vertexShader", &pass.vertexShaderModel, &pass.vertexShaderName))
        {
            beginShaderBlock("vertex", t);
            continue;
        }
        if (parseShaderDeclLine(t, "pixelShader", &pass.pixelShaderModel, &pass.pixelShaderName))
        {
            beginShaderBlock("pixel", t);
            continue;
        }
        if (lower.rfind("vertex.", 0) == 0 && t.find('=') != std::string::npos)
        {
            try
            {
                pass.vertexRouting.push_back(parseTechniqueVertexRoutingLine(t));
                ++pass.vertexDeclAssignments;
            }
            catch (const std::exception& e)
            {
                throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": " + e.what());
            }
            continue;
        }
    }

    if (inPass)
        throw std::runtime_error(p.string() + ": unterminated technique pass block");
    if (info.passes.empty())
        throw std::runtime_error(p.string() + ": missing technique pass block");

    info.passCount = static_cast<uint32_t>(info.passes.size());
    for (const auto& parsedPass : info.passes)
    {
        info.vertexArgAssignments += parsedPass.vertexArgAssignments;
        info.pixelArgAssignments += parsedPass.pixelArgAssignments;
        info.samplerArgAssignments += parsedPass.samplerArgAssignments;
        info.materialArgAssignments += parsedPass.materialArgAssignments;
        info.codeArgAssignments += parsedPass.codeArgAssignments;
        info.literalArgAssignments += parsedPass.literalArgAssignments;
        info.vertexDeclAssignments += parsedPass.vertexDeclAssignments;
        info.resolvedArgAssignments += parsedPass.resolvedArgAssignments;
        info.ignoredArgAssignments += parsedPass.ignoredArgAssignments;
        info.unsupportedArgAssignments += parsedPass.unsupportedArgAssignments;
        info.perPrimArgCount = static_cast<uint8_t>(info.perPrimArgCount + parsedPass.perPrimArgCount);
        info.perObjArgCount = static_cast<uint8_t>(info.perObjArgCount + parsedPass.perObjArgCount);
        info.stableArgCount = static_cast<uint8_t>(info.stableArgCount + parsedPass.stableArgCount);
        info.customSamplerFlags |= parsedPass.customSamplerFlags;
        if (parsedPass.vertexDeclHasOptionalSource)
            info.vertexDeclHasOptionalSource = true;
    }

    const auto& first = info.passes.front();
    info.stateMapName = first.stateMapName;
    info.stateMapPresent = first.stateMapPresent;
    info.vertexShaderModel = first.vertexShaderModel;
    info.vertexShaderName = first.vertexShaderName;
    info.pixelShaderModel = first.pixelShaderModel;
    info.pixelShaderName = first.pixelShaderName;
    info.vertexShaderProgram = first.vertexShaderProgram;
    info.pixelShaderProgram = first.pixelShaderProgram;
    info.vertexRouting = first.vertexRouting;

    return cache.emplace(cacheKey, std::move(info)).first->second;
}

std::string stripLineComment(std::string line)
{
    bool quote = false;
    for (size_t i = 0; i + 1 < line.size(); ++i)
    {
        if (line[i] == '"')
            quote = !quote;
        if (!quote && line[i] == '/' && line[i + 1] == '/')
            return line.substr(0, i);
    }
    return line;
}

fs::path resolveFontSourcePath(const fs::path& root, const std::string& language, const std::string& name)
{
    const std::vector<fs::path> bases{
        root / "raw" / language,
        root / "raw"
    };
    for (const auto& rel : fontNameCandidates(name))
    {
        for (const auto& base : bases)
        {
            const fs::path p = resolveCaseInsensitivePath(base, rel);
            if (!p.empty() && fs::is_regular_file(p))
                return p;
        }
    }
    return {};
}

bool looksLikeNonFontRecord(const std::vector<uint8_t>& data, const fs::path& path)
{
    if (data.size() < 16)
        return false;
    const uint32_t glyphCount = readU32At(data, 8, path);
    const uint32_t fontNameOffset = readU32At(data, 0, path);
    if (glyphCount <= data.size() / 24u + 1u)
        return false;
    if (fontNameOffset >= data.size())
        return false;
    try
    {
        const std::string s = readCStringAtRaw(data, fontNameOffset, path);
        return !s.empty();
    }
    catch (const std::exception&)
    {
        return false;
    }
}

FontSourceInfo readFontSourceInfoAtPath(const fs::path& p, const std::string& requestedName)
{
    const auto data = readFile(p);
    if (data.size() < 16)
        throw std::runtime_error(p.string() + ": font source is too small");

    const uint32_t fontNameOffset = readU32At(data, 0, p);
    const int32_t pixelHeight = static_cast<int32_t>(readU32At(data, 4, p));
    const uint32_t glyphCount = readU32At(data, 8, p);
    const uint32_t materialNameOffset = readU32At(data, 12, p);
    const uint64_t glyphBytes = static_cast<uint64_t>(glyphCount) * 24ull;
    const uint64_t glyphEnd = 16ull + glyphBytes;
    if (glyphCount > 4096)
        throw std::runtime_error(p.string() + ": implausible font glyph count " + std::to_string(glyphCount));
    if (glyphEnd > data.size())
        throw std::runtime_error(p.string() + ": font glyph array runs past EOF");
    if (fontNameOffset < glyphEnd || materialNameOffset < glyphEnd)
        throw std::runtime_error(p.string() + ": font string offsets overlap the glyph array");

    FontSourceInfo info;
    info.sourceName = requestedName;
    info.sourcePath = p;
    info.fileBytes = data.size();
    info.fontName = readCStringAtRaw(data, fontNameOffset, p);
    info.materialName = readCStringAtRaw(data, materialNameOffset, p);
    info.glowMaterialName = info.materialName.empty() ? std::string() : info.materialName + "_glow";
    info.pixelHeight = pixelHeight;
    info.glyphCount = glyphCount;
    info.glyphBytes = static_cast<uint32_t>(glyphBytes);
    info.glyphData.assign(data.begin() + 16, data.begin() + static_cast<size_t>(glyphEnd));
    if (info.fontName.empty())
        throw std::runtime_error(p.string() + ": empty font name string");
    if (info.materialName.empty())
        throw std::runtime_error(p.string() + ": empty font material name string");
    return info;
}

void readVec3(SourceReader& r, float out[3])
{
    out[0] = r.f32();
    out[1] = r.f32();
    out[2] = r.f32();
}

void appendU16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
}

void appendU32(std::vector<uint8_t>& out, uint32_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
}

void appendF32(std::vector<uint8_t>& out, float v)
{
    uint32_t bits{};
    static_assert(sizeof(bits) == sizeof(v), "float must be 32-bit");
    std::memcpy(&bits, &v, sizeof(bits));
    appendU32(out, bits);
}

float vec3Dot(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

std::array<float, 3> vec3Cross(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
    return {{
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0]
    }};
}

std::array<float, 3> normalizedVec3(std::array<float, 3> v)
{
    const double lenSq = static_cast<double>(v[0]) * v[0] + static_cast<double>(v[1]) * v[1] + static_cast<double>(v[2]) * v[2];
    if (lenSq <= 0.0)
        return {{0.0f, 0.0f, 1.0f}};
    const float invLen = static_cast<float>(1.0 / std::sqrt(lenSq));
    v[0] *= invLen;
    v[1] *= invLen;
    v[2] *= invLen;
    return v;
}

uint32_t packUnitVec(const std::array<float, 3>& unitVec)
{
    const auto normalized = normalizedVec3(unitVec);
    uint32_t bestPacked = 0;
    float bestDirError = std::numeric_limits<float>::max();
    float bestLenError = std::numeric_limits<float>::max();

    for (uint32_t w = 0; w < 256u; ++w)
    {
        const double encodeScale = 32385.0 / (static_cast<double>(w) + 192.0);
        std::array<uint8_t, 4> test{{0, 0, 0, static_cast<uint8_t>(w)}};
        for (size_t axis = 0; axis < 3; ++axis)
            test[axis] = static_cast<uint8_t>(static_cast<int>(normalized[axis] * encodeScale + 127.5));

        const double decodeScale = (static_cast<double>(w) + 192.0) / 32385.0;
        std::array<float, 3> decoded{{
            static_cast<float>((static_cast<double>(test[0]) - 127.0) * decodeScale),
            static_cast<float>((static_cast<double>(test[1]) - 127.0) * decodeScale),
            static_cast<float>((static_cast<double>(test[2]) - 127.0) * decodeScale)
        }};
        const auto normalizedDecoded = normalizedVec3(decoded);
        const float decodedLen = std::sqrt(vec3Dot(decoded, decoded));
        const float lenError = std::fabs(decodedLen - 1.0f);
        if (lenError < 0.001000000047497451f)
        {
            const float dirError = std::fabs(vec3Dot(normalizedDecoded, normalized) - 1.0f);
            if (dirError < bestDirError || (dirError == bestDirError && lenError < bestLenError))
            {
                bestDirError = dirError;
                bestLenError = lenError;
                bestPacked = static_cast<uint32_t>(test[0]) |
                             (static_cast<uint32_t>(test[1]) << 8) |
                             (static_cast<uint32_t>(test[2]) << 16) |
                             (static_cast<uint32_t>(test[3]) << 24);
                if (lenError + dirError == 0.0f)
                    return bestPacked;
            }
        }
    }

    if (!bestPacked)
    {
        // Degenerate source vectors should not occur in valid xmodelsurfs, but emit
        // the canonical +Z encoding rather than losing the whole asset if one appears.
        const std::array<float, 3> up{{0.0f, 0.0f, 1.0f}};
        if (&unitVec != &up)
            return packUnitVec(up);
    }
    return bestPacked;
}

uint16_t packTexCoordHalf(float coord)
{
    uint32_t bits{};
    std::memcpy(&bits, &coord, sizeof(bits));
    int32_t low14 = static_cast<int32_t>((bits * 2u) ^ 0x80000000u) >> 14;
    low14 = std::max<int32_t>(-16384, std::min<int32_t>(0x3fff, low14));
    return static_cast<uint16_t>((low14 & 0x3fff) | ((bits >> 16) & 0xc000u));
}

uint32_t packTexCoords(float u, float v)
{
    const uint32_t up = packTexCoordHalf(u);
    const uint32_t vp = packTexCoordHalf(v);
    return vp | (up << 16);
}

struct RawXModelVertex
{
    std::array<float, 3> normal{};
    std::array<uint8_t, 4> color{{255, 255, 255, 255}};
    std::array<float, 2> texCoord{};
    std::array<float, 3> binormal{};
    std::array<float, 3> tangent{};
    std::array<float, 3> offset{};
    uint8_t numWeights{};
    uint16_t boneOffset{};
    std::vector<std::pair<uint16_t, uint16_t>> blends;
};

std::array<float, 3> readVec3Array(SourceReader& r)
{
    return {{r.f32(), r.f32(), r.f32()}};
}

void markXModelPartBit(std::array<uint32_t, 4>& partBits, uint16_t boneIndex)
{
    const uint16_t group = static_cast<uint16_t>(boneIndex >> 5u);
    if (group < partBits.size())
        partBits[group] |= 0x80000000u >> (boneIndex & 0x1fu);
}

uint16_t quantizeXSurfaceCollisionCoord(float value, float trans, float scale)
{
    const double q = static_cast<double>(value + trans) * static_cast<double>(scale) + 0.5;
    if (q <= 0.0)
        return 0;
    if (q >= 65535.0)
        return 0xffffu;
    return static_cast<uint16_t>(q);
}

XSurfaceCollisionTreeInfo buildXSurfaceCollisionTree(const XModelSurfaceInfo& s,
                                                     const XModelRigidListInfo& rigidList,
                                                     const std::vector<RawXModelVertex>& vertices)
{
    struct LeafBuild
    {
        uint16_t triangleBeginIndex{};
        std::array<float, 3> mins{};
        std::array<float, 3> maxs{};
    };

    auto clearBounds = []()
    {
        return std::pair<std::array<float, 3>, std::array<float, 3>>{
            {{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()}},
            {{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()}}
        };
    };
    auto expandPoint = [](std::array<float, 3>& mins, std::array<float, 3>& maxs, const std::array<float, 3>& p)
    {
        for (size_t axis = 0; axis < 3; ++axis)
        {
            mins[axis] = std::min(mins[axis], p[axis]);
            maxs[axis] = std::max(maxs[axis], p[axis]);
        }
    };
    auto expandBounds = [](std::array<float, 3>& mins, std::array<float, 3>& maxs,
                           const std::array<float, 3>& addMins, const std::array<float, 3>& addMaxs)
    {
        for (size_t axis = 0; axis < 3; ++axis)
        {
            mins[axis] = std::min(mins[axis], addMins[axis]);
            maxs[axis] = std::max(maxs[axis], addMaxs[axis]);
        }
    };
    auto volume = [](const std::array<float, 3>& mins, const std::array<float, 3>& maxs)
    {
        const double dx = std::max(0.0f, maxs[0] - mins[0]);
        const double dy = std::max(0.0f, maxs[1] - mins[1]);
        const double dz = std::max(0.0f, maxs[2] - mins[2]);
        return dx * dy * dz;
    };
    auto triangleBounds = [&](uint32_t tri)
    {
        auto [mins, maxs] = clearBounds();
        for (uint32_t corner = 0; corner < 3; ++corner)
        {
            const uint32_t vi = s.triIndices[static_cast<size_t>(tri) * 3u + corner];
            if (vi >= vertices.size())
                throw std::runtime_error("internal error: xmodelsurfs collision-tree triangle index exceeds vertex count");
            expandPoint(mins, maxs, vertices[vi].offset);
        }
        return std::pair<std::array<float, 3>, std::array<float, 3>>{mins, maxs};
    };

    XSurfaceCollisionTreeInfo tree;
    if (s.deformed || !rigidList.triCount || s.triIndices.empty() || vertices.empty())
        return tree;
    if (static_cast<uint32_t>(rigidList.triOffset) + rigidList.triCount > s.triangleCount)
        throw std::runtime_error("internal error: xmodelsurfs rigid-list triangle range exceeds surface triangle count");

    auto [globalMins, globalMaxs] = clearBounds();
    std::vector<LeafBuild> leaves;
    leaves.reserve(rigidList.triCount);

    std::array<float, 3> prevMins{};
    std::array<float, 3> prevMaxs{};
    bool lastMergeable = false;
    const uint32_t triEnd = static_cast<uint32_t>(rigidList.triOffset) + rigidList.triCount;
    for (uint32_t tri = rigidList.triOffset; tri < triEnd; ++tri)
    {
        if (tri >= 0x8000u)
            throw std::runtime_error("internal error: xmodelsurfs collision-tree triangle index exceeds IW3 high-bit encoding range");
        auto [triMins, triMaxs] = triangleBounds(tri);
        expandBounds(globalMins, globalMaxs, triMins, triMaxs);

        bool merge = false;
        std::array<float, 3> mergedMins = prevMins;
        std::array<float, 3> mergedMaxs = prevMaxs;
        if (lastMergeable)
        {
            const double prevVolume = volume(prevMins, prevMaxs);
            const double thisVolume = volume(triMins, triMaxs);
            expandBounds(mergedMins, mergedMaxs, triMins, triMaxs);
            const double combinedVolume = volume(mergedMins, mergedMaxs);
            merge = combinedVolume <= prevVolume + thisVolume;
        }

        if (merge)
        {
            if (leaves.empty())
                throw std::runtime_error("internal error: xmodelsurfs collision-tree merge without previous leaf");
            leaves.back().triangleBeginIndex = static_cast<uint16_t>(leaves.back().triangleBeginIndex | 0x8000u);
            leaves.back().mins = mergedMins;
            leaves.back().maxs = mergedMaxs;
            lastMergeable = false;
        }
        else
        {
            LeafBuild leaf;
            leaf.triangleBeginIndex = static_cast<uint16_t>(tri);
            leaf.mins = triMins;
            leaf.maxs = triMaxs;
            leaves.push_back(leaf);
            prevMins = triMins;
            prevMaxs = triMaxs;
            lastMergeable = true;
        }
    }

    if (leaves.empty())
        return tree;
    if (leaves.size() >= 0x8000u)
        throw std::runtime_error("internal error: xmodelsurfs collision-tree leaf count exceeds IW3 high-bit encoding range");

    tree.present = true;
    for (size_t axis = 0; axis < 3; ++axis)
    {
        tree.trans[axis] = -globalMins[axis];
        float delta = globalMaxs[axis] - globalMins[axis];
        if (std::fabs(delta) < 0.000001f)
            delta = 1.0f;
        tree.scale[axis] = 65535.0f / delta;
    }

    XSurfaceCollisionNodeInfo root;
    for (size_t axis = 0; axis < 3; ++axis)
    {
        root.mins[axis] = quantizeXSurfaceCollisionCoord(globalMins[axis], tree.trans[axis], tree.scale[axis]);
        root.maxs[axis] = quantizeXSurfaceCollisionCoord(globalMaxs[axis], tree.trans[axis], tree.scale[axis]);
    }
    root.childBeginIndex = 0;
    root.childCount = static_cast<uint16_t>(0x8000u | static_cast<uint16_t>(leaves.size()));
    tree.nodes.push_back(root);
    tree.leafTriangleBeginIndices.reserve(leaves.size());
    for (const auto& leaf : leaves)
        tree.leafTriangleBeginIndices.push_back(leaf.triangleBeginIndex);
    return tree;
}

std::vector<uint8_t> packXModelVertices(const std::vector<RawXModelVertex>& vertices)
{
    std::vector<uint8_t> out;
    out.reserve(vertices.size() * 32u);
    if (vertices.empty())
        return out;

    std::array<float, 2> texCoordAv{};
    std::array<bool, 2> texCoordUnitRange{{true, true}};
    for (const auto& v : vertices)
    {
        texCoordAv[0] += v.texCoord[0];
        texCoordAv[1] += v.texCoord[1];
        if (v.texCoord[0] < 0.0f || v.texCoord[0] > 1.0f)
            texCoordUnitRange[0] = false;
        if (v.texCoord[1] < 0.0f || v.texCoord[1] > 1.0f)
            texCoordUnitRange[1] = false;
    }
    texCoordAv[0] /= static_cast<float>(vertices.size());
    texCoordAv[1] /= static_cast<float>(vertices.size());
    for (size_t axis = 0; axis < 2; ++axis)
        texCoordAv[axis] = texCoordUnitRange[axis] ? 0.0f : std::floor(texCoordAv[axis] + 0.5f);

    for (const auto& v : vertices)
    {
        appendF32(out, v.offset[0]);
        appendF32(out, v.offset[1]);
        appendF32(out, v.offset[2]);
        const auto binormal = vec3Cross(v.normal, v.tangent);
        appendF32(out, vec3Dot(binormal, v.binormal) < 0.0f ? -1.0f : 1.0f);
        appendU32(out, static_cast<uint32_t>(v.color[0]) |
                       (static_cast<uint32_t>(v.color[1]) << 8) |
                       (static_cast<uint32_t>(v.color[2]) << 16) |
                       (static_cast<uint32_t>(v.color[3]) << 24));
        appendU32(out, packTexCoords(v.texCoord[0] - texCoordAv[0], v.texCoord[1] - texCoordAv[1]));
        appendU32(out, packUnitVec(v.normal));
        appendU32(out, packUnitVec(v.tangent));
    }
    return out;
}

std::vector<uint8_t> buildVertsBlend(const std::vector<RawXModelVertex>& vertices,
                                     std::array<uint16_t, 4>& counts)
{
    counts = {};
    for (const auto& v : vertices)
    {
        if (v.numWeights >= counts.size())
            throw std::runtime_error("internal error: xmodelsurfs vertex weight count exceeded blend groups");
        ++counts[v.numWeights];
    }

    std::vector<uint8_t> out;
    for (uint8_t weightCount = 0; weightCount < 4; ++weightCount)
    {
        for (const auto& v : vertices)
        {
            if (v.numWeights != weightCount)
                continue;
            appendU16(out, v.boneOffset);
            for (const auto& blend : v.blends)
            {
                appendU16(out, blend.first);
                appendU16(out, blend.second);
            }
        }
    }
    return out;
}

void skipXModelSurfacePayload(SourceReader& r, XModelSurfaceInfo& s)
{
    s.tileMode = r.u8();
    (void)r.u16(); // exporter-side unused field in the stock loader.
    s.vertexCount = r.u16();
    s.triangleCount = r.u16();
    if (s.triangleCount == 0)
        throw std::runtime_error(r.path().string() + ": xmodelsurfs surface has zero triangles");

    struct RawRigidRange
    {
        uint16_t vertCount{};
        uint16_t boneIndex{};
        uint32_t vertexBegin{};
        uint32_t vertexEnd{};
    };
    std::vector<RawRigidRange> rigidRanges;
    uint32_t rigidVertexCount = 0;
    while (true)
    {
        const uint16_t vertCount = r.u16();
        if (!vertCount)
            break;
        const uint16_t boneIndex = r.u16();
        RawRigidRange range;
        range.vertCount = vertCount;
        range.boneIndex = boneIndex;
        range.vertexBegin = rigidVertexCount;
        range.vertexEnd = rigidVertexCount + vertCount;
        rigidRanges.push_back(range);
        rigidVertexCount += vertCount;
        if (rigidRanges.size() > 129)
            throw std::runtime_error(r.path().string() + ": xmodelsurfs rigid-list count exceeds IW3 limit");
    }

    s.rigidVertexCount = static_cast<uint16_t>(std::min<uint32_t>(rigidVertexCount, 0xffffu));
    s.deformed = (rigidVertexCount != s.vertexCount);
    s.rigidListCount = s.deformed ? 0 : static_cast<uint16_t>(rigidRanges.size());
    if (s.rigidListCount == 1)
    {
        s.blendCount = 0;
        markXModelPartBit(s.partBits, rigidRanges.front().boneIndex);
    }
    else
    {
        s.blendCount = r.u16();
    }

    std::vector<RawXModelVertex> vertices;
    vertices.reserve(s.vertexCount);
    std::array<uint32_t, 4> rawWeightCounts{};
    for (uint16_t i = 0; i < s.vertexCount; ++i)
    {
        RawXModelVertex v;
        v.normal = readVec3Array(r);
        for (size_t c = 0; c < 4; ++c)
            v.color[c] = r.u8();
        v.texCoord[0] = r.f32();
        v.texCoord[1] = r.f32();
        v.binormal = readVec3Array(r);
        v.tangent = readVec3Array(r);
        if (s.rigidListCount == 1)
        {
            v.numWeights = 0;
            v.boneOffset = static_cast<uint16_t>(rigidRanges.front().boneIndex << 6u);
            v.offset = readVec3Array(r);
        }
        else
        {
            v.numWeights = r.u8();
            if (v.numWeights > 3)
                throw std::runtime_error(r.path().string() + ": xmodelsurfs vertex uses more than three blend weights");
            const uint16_t baseBoneIndex = r.u16();
            markXModelPartBit(s.partBits, baseBoneIndex);
            v.boneOffset = static_cast<uint16_t>(baseBoneIndex << 6u);
            v.offset = readVec3Array(r);
            ++rawWeightCounts[v.numWeights];
            v.blends.reserve(v.numWeights);
            for (uint8_t w = 0; w < v.numWeights; ++w)
            {
                const uint16_t blendBoneIndex = r.u16();
                const uint16_t blendWeight = r.u16();
                markXModelPartBit(s.partBits, blendBoneIndex);
                v.blends.emplace_back(static_cast<uint16_t>(blendBoneIndex << 6u), blendWeight);
            }
        }
        vertices.push_back(std::move(v));
    }

    s.packedVerts = packXModelVertices(vertices);
    if (s.deformed)
        s.vertsBlend = buildVertsBlend(vertices, s.vertInfoCounts);
    else
        s.vertInfoCounts = {};

    s.triIndices.clear();
    s.triIndices.reserve(static_cast<size_t>(s.triangleCount) * 3u + 3u);
    for (uint32_t i = 0; i < static_cast<uint32_t>(s.triangleCount) * 3u; ++i)
        s.triIndices.push_back(r.u16());

    s.rigidLists.clear();
    if (s.rigidListCount)
    {
        s.rigidLists.resize(s.rigidListCount);
        std::vector<uint16_t> triCounts(s.rigidListCount, 0);
        std::vector<uint16_t> triOffsets(s.rigidListCount, 0xffffu);
        for (uint16_t tri = 0; tri < s.triangleCount; ++tri)
        {
            const uint32_t i0 = s.triIndices[static_cast<size_t>(tri) * 3u + 0u];
            const uint32_t i1 = s.triIndices[static_cast<size_t>(tri) * 3u + 1u];
            const uint32_t i2 = s.triIndices[static_cast<size_t>(tri) * 3u + 2u];
            for (size_t ri = 0; ri < rigidRanges.size(); ++ri)
            {
                const auto& range = rigidRanges[ri];
                if (i0 >= range.vertexBegin && i0 < range.vertexEnd &&
                    i1 >= range.vertexBegin && i1 < range.vertexEnd &&
                    i2 >= range.vertexBegin && i2 < range.vertexEnd)
                {
                    if (triOffsets[ri] == 0xffffu)
                        triOffsets[ri] = tri;
                    ++triCounts[ri];
                    break;
                }
            }
        }
        for (size_t i = 0; i < rigidRanges.size(); ++i)
        {
            XModelRigidListInfo out;
            out.vertCount = rigidRanges[i].vertCount;
            out.boneIndex = rigidRanges[i].boneIndex;
            out.triOffset = triOffsets[i] == 0xffffu ? 0 : triOffsets[i];
            out.triCount = triCounts[i];
            out.collisionTree = buildXSurfaceCollisionTree(s, out, vertices);
            s.rigidLists[i] = out;
        }
    }
}

void printFloat3(const char* label, const float v[3])
{
    std::cout << "  " << label << ": " << v[0] << ' ' << v[1] << ' ' << v[2] << "\n";
}

void skipXAnimFrameIndices(SourceReader& r, uint16_t frameCount, uint16_t numLoopFrames, bool useSmallIndices)
{
    if (frameCount > numLoopFrames)
        throw std::runtime_error(r.path().string() + ": xanim frame index count exceeds loop-frame count");
    if (frameCount < numLoopFrames)
        r.skip(static_cast<size_t>(frameCount) * (useSmallIndices ? 1u : 2u));
}

bool skipXAnimQuatTrack(SourceReader& r, uint16_t numLoopFrames, bool useSmallIndices, bool simpleQuat)
{
    const uint16_t frameCount = r.u16();
    if (!frameCount)
    {
        if (!simpleQuat)
            throw std::runtime_error(r.path().string() + ": xanim non-simple quaternion track has no frames");
        return false;
    }

    if (frameCount > 1)
        skipXAnimFrameIndices(r, frameCount, numLoopFrames, useSmallIndices);

    r.skip(static_cast<size_t>(frameCount) * (simpleQuat ? 2u : 6u));
    return true;
}

bool skipXAnimTransTrack(SourceReader& r, uint16_t numLoopFrames, bool useSmallIndices)
{
    const uint16_t frameCount = r.u16();
    if (!frameCount)
        return false;

    if (frameCount == 1)
    {
        r.skip(12); // constant translation vector
        return true;
    }

    skipXAnimFrameIndices(r, frameCount, numLoopFrames, useSmallIndices);
    const uint8_t smallTrans = r.u8();
    r.skip(24); // mins[3], size[3]
    r.skip(static_cast<size_t>(frameCount) * (smallTrans ? 3u : 6u));
    return true;
}

std::string xanimPathName(const fs::path& p)
{
    return p.filename().string();
}

std::string lowerAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> splitWords(const std::string& text)
{
    std::istringstream ss(text);
    std::vector<std::string> out;
    std::string tok;
    while (ss >> tok)
        out.push_back(tok);
    return out;
}

bool soundAliasPlatformAllowsPcInspect(const std::string& platformIn)
{
    std::string text = lowerAscii(trim(platformIn));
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

uint32_t keyIndex(const std::vector<std::string>& keys, const std::string& key)
{
    for (uint32_t i = 0; i < keys.size(); ++i)
        if (lowerAscii(keys[i]) == lowerAscii(key))
            return i;
    return 0xffffffffu;
}

std::string csvValue(const std::vector<std::string>& row, uint32_t index)
{
    if (index == 0xffffffffu || index >= row.size())
        return {};
    return row[index];
}

bool hasCsvKey(const std::vector<std::string>& row, const std::string& key)
{
    return keyIndex(row, key) != 0xffffffffu;
}

fs::path soundAliasPath(const fs::path& root, std::string name)
{
    fs::path p = root / "raw" / "soundaliases" / fs::path(name);
    if (!fs::exists(p) && p.extension().empty())
        p += ".csv";
    return p;
}


fs::path soundDataPath(const fs::path& root, const std::string& file)
{
    if (file.empty() || lowerAscii(file) == "null.wav")
        return {};
    fs::path p = root / "raw" / "sound" / fs::path(file);
    if (fs::exists(p))
        return p;
    p = root / "raw" / fs::path(file);
    if (fs::exists(p))
        return p;
    return {};
}

std::string soundNameFromPath(const fs::path& root, const fs::path& path)
{
    const fs::path base = root / "raw" / "sound";
    std::error_code ec;
    fs::path rel = fs::relative(path, base, ec);
    if (ec || rel.empty() || rel.native().rfind("..", 0) == 0)
        rel = path.filename();
    return rel.generic_string();
}

bool soundDataFileExists(const fs::path& root, const std::string& file)
{
    return !soundDataPath(root, file).empty();
}

void pushSample(std::vector<std::string>& samples, const std::string& value, size_t limit = 12)
{
    if (value.empty() || samples.size() >= limit)
        return;
    if (std::find(samples.begin(), samples.end(), value) == samples.end())
        samples.push_back(value);
}

bool isCommentFirstColumn(const std::string& value)
{
    const std::string t = trim(value);
    return !t.empty() && t.front() == '#';
}



float parseSoundAliasFloatDefault(const std::string& text, float fallback)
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

std::map<std::string, float> readSoundAliasVolumeModGroups(const fs::path& root)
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
        std::string group;
        std::string valueText;
        ss >> group;
        if (group.empty())
            continue;
        if (lowerAscii(group) == "volumemodgroups")
            continue;
        ss >> valueText;
        if (valueText.empty())
            throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": volume mod group row is missing value");
        char* end = nullptr;
        const float v = std::strtof(valueText.c_str(), &end);
        if (end == valueText.c_str() || !std::isfinite(v))
            throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": volume mod value is not numeric");
        out[lowerAscii(group)] = v;
    }
    return out;
}

float resolveSoundAliasVolumeMod(const std::map<std::string, float>& groups,
                                 const std::string& name,
                                 const fs::path& source,
                                 uint32_t line)
{
    const std::string key = lowerAscii(trim(name));
    if (key.empty())
        return 1.0f;
    const auto it = groups.find(key);
    if (it == groups.end())
        throw std::runtime_error(source.string() + ":" + std::to_string(line) + ": volume mod group not found: " + name);
    return it->second;
}

float resolveSoundAliasSlavePercentage(const std::string& masterSlave, const fs::path& source, uint32_t line)
{
    const std::string ms = lowerAscii(trim(masterSlave));
    if (ms.empty() || ms == "master")
        return 1.0f;
    const float v = parseSoundAliasFloatDefault(ms, std::numeric_limits<float>::quiet_NaN());
    if (!(v >= 0.0f && v <= 1.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(line) + ": slave percentage is outside 0..1: " + masterSlave);
    return v;
}

float clampSoundAliasVolume(float v)
{
    if (v < 0.0f)
        return 0.0f;
    if (v > 1.0f)
        return 1.0f;
    return v;
}

void finishSoundAliasEntryInfo(SoundAliasEntryInfo& e, const fs::path& source)
{
    if (e.pitchMax < e.pitchMin)
        std::swap(e.pitchMax, e.pitchMin);
    if (!(e.pitchMin > 0.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(e.line) + ": pitch_min must be greater than zero for alias " + e.name);
    if (e.volMax < e.volMin)
        std::swap(e.volMax, e.volMin);
    if (!(e.volMin >= 0.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(e.line) + ": vol_min must be non-negative for alias " + e.name);
    if (e.distMax == 0.0f)
        e.distMax = e.distMin * 5.0f;
    if (!(e.distMin < e.distMax))
        throw std::runtime_error(source.string() + ":" + std::to_string(e.line) + ": dist_min must be less than dist_max for alias " + e.name);
    if (!(e.distMin > 0.0f))
        throw std::runtime_error(source.string() + ":" + std::to_string(e.line) + ": dist_min must be greater than zero for alias " + e.name);
    if (e.hasVolumeMod && e.volumeMod != 1.0f)
    {
        e.volMin = clampSoundAliasVolume(e.volMin * e.volumeMod);
        e.volMax = clampSoundAliasVolume(e.volMax * e.volumeMod);
    }
}

const char* bspLumpName(uint32_t type)
{
    switch (type)
    {
    case 0: return "materials";
    case 1: return "lightbytes";
    case 2: return "lightgridentries";
    case 3: return "lightgridcolors";
    case 4: return "planes";
    case 5: return "brushsides";
    case 6: return "brushsideedgecounts";
    case 7: return "brushedges";
    case 8: return "brushes";
    case 9: return "triangles";
    case 10: return "drawverts";
    case 11: return "drawindices";
    case 12: return "cullgroups";
    case 13: return "cullgroupindices";
    case 19: return "portalverts";
    case 24: return "aabbtrees";
    case 25: return "cells";
    case 26: return "portals";
    case 27: return "nodes";
    case 28: return "leafs";
    case 29: return "leafbrushes";
    case 30: return "leafsurfaces";
    case 31: return "collisionverts";
    case 32: return "collisiontris";
    case 33: return "collisionedgewalkable";
    case 34: return "collisionborders";
    case 35: return "collisionpartitions";
    case 36: return "collisionaabbs";
    case 37: return "models";
    case 38: return "visibility";
    case 39: return "entities";
    case 40: return "pathconnections";
    case 41: return "reflection_probes";
    case 42: return "vertex_layer_data";
    case 43: return "primary_lights";
    case 44: return "lightgridheader";
    case 45: return "lightgridrows";
    case 47: return "unlayered_triangles";
    case 48: return "unlayered_drawverts";
    case 49: return "unlayered_drawindices";
    case 50: return "unlayered_cullgroups";
    case 51: return "unlayered_aabbtrees";
    case 52: return "lightregions";
    case 53: return "lightregion_hulls";
    case 54: return "lightregion_axes";
    default: return "unknown";
    }
}


uint32_t bspLumpRecordSize(uint32_t type)
{
    switch (type)
    {
    case 0: return 72;
    case 2: return 4;
    case 3: return 56;
    case 4: return 16;
    case 5: return 8;
    case 6: return 1;
    case 7: return 1;
    case 8: return 4;
    case 9: return 6;
    case 10: return 68;
    case 11: return 2;
    case 24: return 12;
    case 25: return 56;
    case 27: return 12;
    case 28: return 24;
    case 29: return 2;
    case 31: return 12;
    case 32: return 24;
    case 33: return 1;
    case 34: return 28;
    case 35: return 12;
    case 36: return 32;
    case 37: return 48;
    case 41: return 131140;
    case 43: return 64;
    case 45: return 8;
    case 47: return 6;
    case 48: return 68;
    case 49: return 2;
    case 51: return 12;
    default: return 0;
    }
}

} // namespace

ShaderProgramInfo resolveShaderProgramInfo(const fs::path& root, const std::string& shaderType,
                                           const std::string& declaredModel, const std::string& sourceName)
{
    const std::string normalizedType = lowerAscii(trim(shaderType));
    const std::string normalizedModel = trim(declaredModel);
    const std::string normalizedName = trim(sourceName);
    const std::string cacheKey = fs::absolute(root).generic_string() + "|" + normalizedType + "|" +
                                 normalizedModel + "|" + normalizedName;
    static std::map<std::string, ShaderProgramInfo> cache;
    const auto cached = cache.find(cacheKey);
    if (cached != cache.end())
        return cached->second;

    ShaderProgramInfo info;
    info.shaderType = normalizedType;
    info.declaredModel = normalizedModel;
    info.sourceName = normalizedName;
    info.sourceNameHash = hashAssetNameExact(info.sourceName);

    const auto store = [&](ShaderProgramInfo value) -> ShaderProgramInfo {
        return cache.emplace(cacheKey, std::move(value)).first->second;
    };

    const ShaderNameTable& names = cachedShaderNameTable(root);
    info.nameTablePresent = names.present;
    if (!names.present || info.sourceName.empty() || (info.shaderType != "vs" && info.shaderType != "ps"))
        return store(std::move(info));

    const auto& table = info.shaderType == "vs" ? names.vertex : names.pixel;
    const auto it = table.find(info.sourceNameHash);
    if (it == table.end())
        return store(std::move(info));
    info.nameTableEntryPresent = true;
    info.cacheNameHash = it->second;

    uint8_t declaredMajor = 0;
    uint8_t declaredMinor = 0;
    std::vector<std::string> targets;
    if (parseShaderModelString(info.declaredModel, &declaredMajor, &declaredMinor))
        targets.push_back(shaderTargetName(info.shaderType, declaredMajor, declaredMinor));
    const std::string sm3 = shaderTargetName(info.shaderType, 3, 0);
    if (std::find(targets.begin(), targets.end(), sm3) == targets.end())
        targets.push_back(sm3);
    const std::string sm2 = shaderTargetName(info.shaderType, 2, 0);
    if (std::find(targets.begin(), targets.end(), sm2) == targets.end())
        targets.push_back(sm2);
    const std::string sm11 = shaderTargetName(info.shaderType, 1, 1);
    if (std::find(targets.begin(), targets.end(), sm11) == targets.end())
        targets.push_back(sm11);

    for (const auto& target : targets)
    {
        const fs::path path = root / "raw" / "shader_bin" / (target + "_" + shaderHashHex(info.cacheNameHash));
        if (!fs::exists(path))
            continue;
        info.targetName = target;
        info.programData = readShaderProgramPayload(path, info.shaderType, target, &info);
        info.uniforms = parseShaderUniformsFromProgramData(info.programData, path);
        info.bytecodePresent = true;
        return store(std::move(info));
    }

    if (!targets.empty())
        info.targetName = targets.front();
    return store(std::move(info));
}

ShaderCacheCorpusInfo readShaderCacheCorpusInfo(const fs::path& root)
{
    ShaderCacheCorpusInfo corpus;
    const ShaderNameTable& table = cachedShaderNameTable(root);
    if (table.present)
    {
        corpus.vertexNameEntries = static_cast<uint32_t>(table.vertex.size());
        corpus.pixelNameEntries = static_cast<uint32_t>(table.pixel.size());
    }

    const fs::path shaderDir = root / "raw" / "shader_bin";
    if (fs::exists(shaderDir))
    {
        std::error_code ec;
        for (const auto& ent : fs::directory_iterator(shaderDir, ec))
        {
            if (ec)
                break;
            if (!ent.is_regular_file())
                continue;
            if (ent.path().filename().string() == "shader_names")
                continue;
            ++corpus.bytecodeFiles;
            std::string type;
            std::string target;
            uint32_t cacheHash = 0;
            try
            {
                if (!parseShaderBinFilename(ent.path(), &type, &target, &cacheHash))
                    throw std::runtime_error(ent.path().string() + ": unexpected shader_bin filename");
                ShaderProgramInfo parsed;
                parsed.shaderType = type;
                parsed.targetName = target;
                parsed.cacheNameHash = cacheHash;
                const auto payload = readShaderProgramPayload(ent.path(), type, target, &parsed);
                (void)payload;
                corpus.totalProgramBytes += parsed.programBytes;
                corpus.totalProgramDwords += parsed.programDwords;
                ++corpus.targetCounts[target];
                if (type == "vs")
                {
                    ++corpus.vertexBytecodeFiles;
                    if (table.present && table.vertexCacheValues.count(cacheHash) == 0)
                    {
                        ++corpus.unmatchedBytecodeFiles;
                        pushSample(corpus.unmatchedBytecodeSamples, target + "_" + shaderHashHex(cacheHash), 16);
                    }
                }
                else if (type == "ps")
                {
                    ++corpus.pixelBytecodeFiles;
                    if (table.present && table.pixelCacheValues.count(cacheHash) == 0)
                    {
                        ++corpus.unmatchedBytecodeFiles;
                        pushSample(corpus.unmatchedBytecodeSamples, target + "_" + shaderHashHex(cacheHash), 16);
                    }
                }
                pushSample(corpus.bytecodeSamples, target + "_" + shaderHashHex(cacheHash), 16);
            }
            catch (const std::exception& e)
            {
                ++corpus.parseFailures;
                pushSample(corpus.failureSamples, ent.path().filename().string() + ": " + e.what(), 16);
            }
        }
    }

    std::set<std::string> uniqueVertexPrograms;
    std::set<std::string> uniquePixelPrograms;
    const fs::path techniqueDir = root / "raw" / "techniques";
    if (fs::exists(techniqueDir))
    {
        std::error_code ec;
        for (const auto& ent : fs::recursive_directory_iterator(techniqueDir, ec))
        {
            if (ec)
                break;
            if (!ent.is_regular_file() || lowerAscii(ent.path().extension().string()) != ".tech")
                continue;
            const std::string sourceName = ent.path().stem().string();
            try
            {
                const auto info = readTechniqueSourceInfoAtPath(ent.path(), sourceName, root);
                const auto account = [&](const std::string& label, const ShaderProgramInfo& p, uint32_t* resolved,
                                         uint32_t* missingName, uint32_t* missingBytecode,
                                         std::set<std::string>* uniquePrograms) {
                    if (!p.nameTablePresent || !p.nameTableEntryPresent)
                    {
                        ++(*missingName);
                        pushSample(corpus.missingNameSamples, label + ": " + p.shaderType + " " + p.sourceName, 16);
                    }
                    else if (!p.bytecodePresent)
                    {
                        ++(*missingBytecode);
                        pushSample(corpus.missingBytecodeSamples,
                                   label + ": " + p.shaderType + " " + p.declaredModel + " " + p.sourceName +
                                       " -> " + p.targetName + "_" + shaderHashHex(p.cacheNameHash),
                                   16);
                    }
                    else
                    {
                        ++(*resolved);
                        uniquePrograms->insert(p.targetName + "_" + shaderHashHex(p.cacheNameHash));
                    }
                };
                for (const auto& pass : info.passes)
                {
                    const std::string label = sourceName + (info.passes.size() > 1 ? ("#" + std::to_string(pass.passIndex)) : std::string());
                    ++corpus.techniqueVertexRefs;
                    ++corpus.techniquePixelRefs;
                    account(label, pass.vertexShaderProgram, &corpus.resolvedVertexBytecodeRefs, &corpus.missingVertexNameRefs,
                            &corpus.missingVertexBytecodeRefs, &uniqueVertexPrograms);
                    account(label, pass.pixelShaderProgram, &corpus.resolvedPixelBytecodeRefs, &corpus.missingPixelNameRefs,
                            &corpus.missingPixelBytecodeRefs, &uniquePixelPrograms);
                }
            }
            catch (const std::exception& e)
            {
                ++corpus.parseFailures;
                pushSample(corpus.failureSamples, ent.path().filename().string() + ": " + e.what(), 16);
            }
        }
    }
    corpus.uniqueResolvedVertexBytecode = static_cast<uint32_t>(uniqueVertexPrograms.size());
    corpus.uniqueResolvedPixelBytecode = static_cast<uint32_t>(uniquePixelPrograms.size());
    return corpus;
}

TechniqueSourceInfo readTechniqueSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = resolveTechniqueSourcePath(root, name);
    if (p.empty())
        throw std::runtime_error("technique source file not found: " + name);
    std::string sourceName = trim(name);
    fs::path rel(sourceName);
    if (rel.has_extension())
        sourceName = rel.stem().string();
    return readTechniqueSourceInfoAtPath(p, sourceName, root);
}

TechniqueCorpusInfo readTechniqueCorpusInfo(const fs::path& root)
{
    const fs::path base = root / "raw" / "techniques";
    TechniqueCorpusInfo corpus;
    std::set<std::string> stateMaps;
    std::set<std::string> vertexShaders;
    std::set<std::string> pixelShaders;
    std::set<std::string> vertexPrograms;
    std::set<std::string> pixelPrograms;
    std::set<std::string> vertexDeclarations;
    if (!fs::exists(base))
        return corpus;

    std::error_code ec;
    for (const auto& ent : fs::recursive_directory_iterator(base, ec))
    {
        if (ec)
            break;
        if (!ent.is_regular_file())
            continue;
        if (lowerAscii(ent.path().extension().string()) != ".tech")
            continue;
        const std::string sourceName = ent.path().stem().string();
        try
        {
            const auto info = readTechniqueSourceInfoAtPath(ent.path(), sourceName, root);
            ++corpus.filesRead;
            corpus.totalTechniquePasses += info.passCount;
            if (info.passCount > 1)
                ++corpus.multiPassTechniques;
            if (corpus.techniqueSamples.size() < 16)
                corpus.techniqueSamples.push_back(sourceName);
            for (const auto& pass : info.passes)
            {
                const std::string label = sourceName + (info.passes.size() > 1 ? ("#" + std::to_string(pass.passIndex)) : std::string());
                if (!pass.stateMapPresent)
                    ++corpus.missingStateMaps;
                if (pass.vertexShaderName.empty() || pass.pixelShaderName.empty())
                    ++corpus.missingShaderDecls;
                if (!pass.stateMapName.empty())
                    stateMaps.insert(pass.stateMapName);
                if (!pass.vertexShaderName.empty())
                    vertexShaders.insert(pass.vertexShaderName);
                if (!pass.pixelShaderName.empty())
                    pixelShaders.insert(pass.pixelShaderName);
                if (pass.vertexShaderProgram.bytecodePresent)
                {
                    ++corpus.resolvedVertexShaderPrograms;
                    vertexPrograms.insert(pass.vertexShaderProgram.targetName + "_" + shaderHashHex(pass.vertexShaderProgram.cacheNameHash));
                }
                else
                {
                    ++corpus.missingVertexShaderPrograms;
                    pushSample(corpus.missingProgramSamples, label + ": vs " + pass.vertexShaderName, 16);
                }
                if (pass.pixelShaderProgram.bytecodePresent)
                {
                    ++corpus.resolvedPixelShaderPrograms;
                    pixelPrograms.insert(pass.pixelShaderProgram.targetName + "_" + shaderHashHex(pass.pixelShaderProgram.cacheNameHash));
                }
                else
                {
                    ++corpus.missingPixelShaderPrograms;
                    pushSample(corpus.missingProgramSamples, label + ": ps " + pass.pixelShaderName, 16);
                }
                corpus.totalVertexArgAssignments += pass.vertexArgAssignments;
                corpus.totalPixelArgAssignments += pass.pixelArgAssignments;
                corpus.totalVertexDeclAssignments += pass.vertexDeclAssignments;
                corpus.totalResolvedArgAssignments += pass.resolvedArgAssignments;
                corpus.totalIgnoredArgAssignments += pass.ignoredArgAssignments;
                corpus.totalUnsupportedArgAssignments += pass.unsupportedArgAssignments;
                corpus.totalPerPrimArgs += pass.perPrimArgCount;
                corpus.totalPerObjArgs += pass.perObjArgCount;
                corpus.totalStableArgs += pass.stableArgCount;
                if (pass.customSamplerFlags)
                    ++corpus.passesWithCustomSamplerFlags;
                vertexDeclarations.insert(techniqueVertexDeclSignature(pass.vertexRouting));
                if (pass.vertexDeclHasOptionalSource)
                    ++corpus.optionalVertexDeclarations;
            }
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            if (corpus.failureSamples.size() < 16)
                corpus.failureSamples.push_back(ent.path().filename().string() + ": " + e.what());
        }
    }
    corpus.uniqueStateMaps = static_cast<uint32_t>(stateMaps.size());
    corpus.uniqueVertexShaders = static_cast<uint32_t>(vertexShaders.size());
    corpus.uniquePixelShaders = static_cast<uint32_t>(pixelShaders.size());
    corpus.uniqueVertexShaderPrograms = static_cast<uint32_t>(vertexPrograms.size());
    corpus.uniquePixelShaderPrograms = static_cast<uint32_t>(pixelPrograms.size());
    corpus.uniqueVertexDeclarations = static_cast<uint32_t>(vertexDeclarations.size());
    for (const auto& s : stateMaps)
        if (corpus.stateMapSamples.size() < 16)
            corpus.stateMapSamples.push_back(s);
    for (const auto& s : vertexShaders)
        if (corpus.vertexShaderSamples.size() < 16)
            corpus.vertexShaderSamples.push_back(s);
    for (const auto& s : pixelShaders)
        if (corpus.pixelShaderSamples.size() < 16)
            corpus.pixelShaderSamples.push_back(s);
    for (const auto& s : vertexPrograms)
        if (corpus.vertexProgramSamples.size() < 16)
            corpus.vertexProgramSamples.push_back(s);
    for (const auto& s : pixelPrograms)
        if (corpus.pixelProgramSamples.size() < 16)
            corpus.pixelProgramSamples.push_back(s);
    return corpus;
}

struct ParsedEntityBlock
{
    std::string text;
    std::string classname;
};

std::vector<uint8_t> readBspLumpBytes(const fs::path& root, const std::string& relPath, uint32_t desiredType)
{
    const fs::path p = sourcePath(root, relPath);
    const auto data = readFile(p);
    if (data.size() < 12)
        throw std::runtime_error(p.string() + ": BSP file is too small");
    const uint32_t ident = readU32At(data, 0, p);
    const uint32_t version = readU32At(data, 4, p);
    if (ident != kBspIdent)
        throw std::runtime_error(p.string() + ": bad BSP ident; expected IBSP");
    if (version < 6 || version > kBspVersion)
        throw std::runtime_error(p.string() + ": unsupported BSP version " + std::to_string(version));

    if (version > 18)
    {
        const uint32_t chunkCount = readU32At(data, 8, p);
        if (chunkCount > 100)
            throw std::runtime_error(p.string() + ": BSP chunk count exceeds IW3 header limit");
        uint32_t dataOffset = 12u + chunkCount * 8u;
        if (dataOffset > data.size())
            throw std::runtime_error(p.string() + ": BSP chunk table runs past EOF");
        for (uint32_t i = 0; i < chunkCount; ++i)
        {
            const size_t ent = 12u + static_cast<size_t>(i) * 8u;
            const uint32_t type = readU32At(data, ent + 0, p);
            const uint32_t length = readU32At(data, ent + 4, p);
            if (dataOffset > data.size() || length > data.size() - dataOffset)
                throw std::runtime_error(p.string() + ": BSP lump runs past EOF");
            if (type == desiredType)
                return std::vector<uint8_t>(data.begin() + dataOffset, data.begin() + dataOffset + length);
            dataOffset += align4(length);
        }
    }
    else
    {
        static constexpr uint32_t kOldLumpCounts[] = {0, 0, 0, 0, 0, 0, 26, 26, 28, 30, 30, 30, 31, 31, 35, 35, 37, 38, 46};
        const uint32_t chunkCount = kOldLumpCounts[version];
        if (8u + chunkCount * 8u > data.size())
            throw std::runtime_error(p.string() + ": old BSP chunk table runs past EOF");
        for (uint32_t i = 0; i < chunkCount; ++i)
        {
            const size_t ent = 8u + static_cast<size_t>(i) * 8u;
            const uint32_t offset = readU32At(data, ent + 0, p);
            const uint32_t length = readU32At(data, ent + 4, p);
            if (offset > data.size() || length > data.size() - offset)
                throw std::runtime_error(p.string() + ": BSP lump runs past EOF");
            if (i == desiredType)
                return std::vector<uint8_t>(data.begin() + offset, data.begin() + offset + length);
        }
    }
    return {};
}

std::string quotedEntityValue(const std::string& block, const std::string& wantedKey)
{
    std::vector<std::string> tokens;
    for (size_t i = 0; i < block.size(); ++i)
    {
        if (block[i] != '"')
            continue;
        std::string token;
        ++i;
        bool escape = false;
        for (; i < block.size(); ++i)
        {
            const char c = block[i];
            if (escape)
            {
                token.push_back(c);
                escape = false;
            }
            else if (c == '\\')
            {
                escape = true;
            }
            else if (c == '"')
            {
                break;
            }
            else
            {
                token.push_back(c);
            }
        }
        tokens.push_back(std::move(token));
    }
    for (size_t i = 0; i + 1 < tokens.size(); i += 2)
    {
        if (tokens[i] == wantedKey)
            return tokens[i + 1];
    }
    return {};
}

std::vector<ParsedEntityBlock> parseBspEntityBlocks(const std::vector<uint8_t>& lump, const fs::path& source)
{
    size_t textLen = lump.size();
    while (textLen && lump[textLen - 1] == 0)
        --textLen;
    const std::string text(reinterpret_cast<const char*>(lump.data()), textLen);

    std::vector<ParsedEntityBlock> blocks;
    size_t i = 0;
    while (i < text.size())
    {
        while (i < text.size() && text[i] != '{')
        {
            if (!std::isspace(static_cast<unsigned char>(text[i])))
                throw std::runtime_error(source.string() + ": unexpected non-whitespace before entity block");
            ++i;
        }
        if (i >= text.size())
            break;

        const size_t start = i;
        int depth = 1;
        bool inQuote = false;
        bool escape = false;
        ++i;
        for (; i < text.size(); ++i)
        {
            const char c = text[i];
            if (inQuote)
            {
                if (escape)
                    escape = false;
                else if (c == '\\')
                    escape = true;
                else if (c == '"')
                    inQuote = false;
            }
            else
            {
                if (c == '"')
                    inQuote = true;
                else if (c == '{')
                    ++depth;
                else if (c == '}')
                {
                    --depth;
                    if (depth == 0)
                    {
                        ++i;
                        if (i < text.size() && text[i] == '\r')
                            ++i;
                        if (i < text.size() && text[i] == '\n')
                            ++i;
                        ParsedEntityBlock b;
                        b.text = text.substr(start, i - start);
                        b.classname = quotedEntityValue(b.text, "classname");
                        blocks.push_back(std::move(b));
                        break;
                    }
                }
            }
        }
        if (depth != 0)
            throw std::runtime_error(source.string() + ": unterminated entity block");
    }
    return blocks;
}

std::vector<uint8_t> compileMapEntsEntityString(const std::vector<ParsedEntityBlock>& blocks)
{
    std::string out;
    for (const auto& block : blocks)
    {
        // The original linker consumes misc_model entities while building world/model data and does
        // not keep those editor-only blocks in MapEnts. This is visible in the supplied fixtures.
        if (block.classname == "misc_model")
            continue;
        out += block.text;
    }
    if (out.size() >= 2 && out[out.size() - 2] == '\r' && out[out.size() - 1] == '\n')
        out.resize(out.size() - 2);
    else if (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();

    std::vector<uint8_t> bytes(out.begin(), out.end());
    bytes.push_back(0);
    return bytes;
}

std::string findMapBspInZone(const fs::path& root, const std::string& zone)
{
    const ZoneGraph graph = loadZoneGraph(root, zone, true);
    for (const auto& row : graph.rows)
    {
        if (row.columns.size() < 2)
            continue;
        const std::string& type = row.columns[0];
        if (type == "col_map_sp" || type == "col_map_mp")
            return row.columns[1];
    }
    throw std::runtime_error("zone has no col_map_sp/col_map_mp row: " + zone);
}

BspInfo readBspInfo(const fs::path& root, const std::string& relPath)
{
    const fs::path p = sourcePath(root, relPath);
    const auto bytes = readFile(p);
    SourceReader r(bytes, p);

    BspInfo info;
    if (r.size() > 0xffffffffull)
        throw std::runtime_error(p.string() + ": BSP file is too large");
    info.fileSize = static_cast<uint32_t>(r.size());
    info.ident = r.u32();
    info.version = r.u32();
    if (info.ident != kBspIdent)
        throw std::runtime_error(p.string() + ": bad BSP ident; expected IBSP");
    if (info.version < 6 || info.version > kBspVersion)
        throw std::runtime_error(p.string() + ": unsupported BSP version " + std::to_string(info.version));

    if (info.version > 18)
    {
        info.chunkCount = r.u32();
        if (info.chunkCount > 100)
            throw std::runtime_error(p.string() + ": BSP chunk count exceeds IW3 header limit");
        uint32_t dataOffset = 12u + info.chunkCount * 8u;
        for (uint32_t i = 0; i < info.chunkCount; ++i)
        {
            BspLumpInfo lump;
            lump.type = r.u32();
            lump.length = r.u32();
            lump.offset = dataOffset;
            if (lump.offset > info.fileSize || lump.length > info.fileSize - lump.offset)
                throw std::runtime_error(p.string() + ": BSP lump runs past EOF");
            info.lumps.push_back(lump);
            dataOffset += align4(lump.length);
        }
    }
    else
    {
        static constexpr uint32_t kOldLumpCounts[] = {0, 0, 0, 0, 0, 0, 26, 26, 28, 30, 30, 30, 31, 31, 35, 35, 37, 38, 46};
        info.chunkCount = kOldLumpCounts[info.version];
        for (uint32_t i = 0; i < info.chunkCount; ++i)
        {
            BspLumpInfo lump;
            lump.type = i;
            lump.offset = r.u32();
            lump.length = r.u32();
            if (lump.offset > info.fileSize || lump.length > info.fileSize - lump.offset)
                throw std::runtime_error(p.string() + ": BSP lump runs past EOF");
            info.lumps.push_back(lump);
        }
    }

    for (const auto& lump : info.lumps)
    {
        const uint32_t recordSize = bspLumpRecordSize(lump.type);
        uint32_t recordCount = 0;
        if (recordSize != 0)
        {
            if (lump.length % recordSize != 0)
                throw std::runtime_error(p.string() + ": BSP lump " + std::to_string(lump.type) +
                                         " (" + bspLumpName(lump.type) + ") length is not a multiple of record size");
            recordCount = lump.length / recordSize;
            info.lumpRecordCounts[lump.type] = recordCount;
        }

        switch (lump.type)
        {
        case 0:
            for (uint32_t i = 0; i < recordCount; ++i)
            {
                const size_t off = static_cast<size_t>(lump.offset) + static_cast<size_t>(i) * kDiskMaterialSize;
                BspMaterialInfo material;
                material.name = r.cstringAt(off, kDiskMaterialNameSize);
                material.surfaceFlags = readU32At(bytes, off + 64u, p);
                material.contentFlags = readU32At(bytes, off + 68u, p);
                info.materialNames.push_back(material.name);
                pushSample(info.materialSamples, material.name, 12);
                info.materials.push_back(std::move(material));
            }
            break;
        case 2: info.lightGridEntryCount = recordCount; break;
        case 3: info.lightGridColorCount = recordCount; break;
        case 4: info.planeCount = recordCount; break;
        case 5: info.brushSideCount = recordCount; break;
        case 6: info.brushSideEdgeCount = recordCount; break;
        case 7: info.brushEdgeCount = recordCount; break;
        case 8: info.brushCount = recordCount; break;
        case 9: info.drawTriangleCount = recordCount; break;
        case 10: info.drawVertexCount = recordCount; break;
        case 11: info.drawIndexCount = recordCount; break;
        case 24: info.aabbTreeCount = recordCount; break;
        case 25: info.cellCount = recordCount; break;
        case 27: info.nodeCount = recordCount; break;
        case 28: info.leafCount = recordCount; break;
        case 29: info.leafBrushCount = recordCount; break;
        case 31: info.collisionVertexCount = recordCount; break;
        case 32: info.collisionTriangleCount = recordCount; break;
        case 33: info.collisionEdgeWalkableCount = recordCount; break;
        case 34: info.collisionBorderCount = recordCount; break;
        case 35: info.collisionPartitionCount = recordCount; break;
        case 36: info.collisionAabbCount = recordCount; break;
        case 37: info.modelCount = recordCount; break;
        case 39: info.entityBytes = lump.length; break;
        case 40: info.pathConnectionBytes = lump.length; break;
        case 41: info.reflectionProbeCount = recordCount; break;
        case 43: info.primaryLightCount = recordCount; break;
        case 45: info.lightGridRowCount = recordCount; break;
        case 47: info.unlayeredTriangleCount = recordCount; break;
        case 48: info.unlayeredDrawVertexCount = recordCount; break;
        case 49: info.unlayeredDrawIndexCount = recordCount; break;
        case 51: info.unlayeredAabbTreeCount = recordCount; break;
        default: break;
        }
    }

    return info;
}

BspCorpusInfo readBspCorpusInfo(const fs::path& root)
{
    BspCorpusInfo corpus;
    std::set<std::string> uniqueMaterials;
    const fs::path mapsRoot = root / "raw" / "maps";
    if (!fs::exists(mapsRoot))
        return corpus;

    for (const auto& ent : fs::recursive_directory_iterator(mapsRoot))
    {
        if (!ent.is_regular_file() || lowerAscii(ent.path().extension().string()) != ".d3dbsp")
            continue;
        std::error_code ec;
        const fs::path rel = fs::relative(ent.path(), root / "raw", ec);
        const std::string relName = (ec ? ent.path().filename() : rel).generic_string();
        ++corpus.filesRead;
        try
        {
            const auto info = readBspInfo(root, relName);
            corpus.totalChunks += info.chunkCount;
            corpus.totalFileBytes += info.fileSize;
            corpus.totalMaterialRefs += static_cast<uint32_t>(info.materialNames.size());
            corpus.totalPlanes += info.planeCount;
            corpus.totalBrushes += info.brushCount;
            corpus.totalBrushSides += info.brushSideCount;
            corpus.totalDrawVerts += info.drawVertexCount + info.unlayeredDrawVertexCount;
            corpus.totalDrawIndices += info.drawIndexCount + info.unlayeredDrawIndexCount;
            corpus.totalDrawTriangles += info.drawTriangleCount + info.unlayeredTriangleCount;
            corpus.totalCollisionVerts += info.collisionVertexCount;
            corpus.totalCollisionTris += info.collisionTriangleCount;
            corpus.totalCollisionAabbs += info.collisionAabbCount;
            corpus.totalModels += info.modelCount;
            corpus.totalPrimaryLights += info.primaryLightCount;
            corpus.totalReflectionProbes += info.reflectionProbeCount;
            corpus.totalEntityBytes += info.entityBytes;
            corpus.totalPathConnectionBytes += info.pathConnectionBytes;
            pushSample(corpus.bspSamples, relName, 12);
            for (const auto& material : info.materialNames)
            {
                if (uniqueMaterials.insert(material).second)
                    pushSample(corpus.materialSamples, material, 12);
            }
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            std::cout << "FAIL " << ent.path().string() << ": " << e.what() << "\n";
        }
    }
    corpus.uniqueMaterialRefs = static_cast<uint32_t>(uniqueMaterials.size());
    return corpus;
}

MapEntsInfo readMapEntsInfo(const fs::path& root, const std::string& relPath)
{
    const fs::path p = sourcePath(root, relPath);
    const auto lump = readBspLumpBytes(root, relPath, kBspLumpEntities);
    if (lump.empty())
        throw std::runtime_error(p.string() + ": BSP has no entities lump");

    const auto blocks = parseBspEntityBlocks(lump, p);
    MapEntsInfo info;
    info.sourceName = relPath;
    info.sourcePath = p;
    info.originalBytes = static_cast<uint32_t>(lump.size());
    info.originalEntityCount = static_cast<uint32_t>(blocks.size());
    std::set<std::string> sampled;
    for (const auto& block : blocks)
    {
        if (block.classname == "misc_model")
            ++info.strippedMiscModelCount;
        else
            ++info.emittedEntityCount;
        if (!block.classname.empty() && sampled.insert(block.classname).second && info.classnameSamples.size() < 16)
            info.classnameSamples.push_back(block.classname);
    }
    info.compiledEntityString = compileMapEntsEntityString(blocks);
    info.compiledBytes = static_cast<uint32_t>(info.compiledEntityString.size());
    return info;
}

MapEntsFixtureCheck verifyMapEntsAgainstFixture(const fs::path& root, const std::string& zone, const std::string& language)
{
    MapEntsFixtureCheck check;
    check.zone = zone;
    check.bspPath = findMapBspInZone(root, zone);
    const auto info = readMapEntsInfo(root, check.bspPath);
    check.compiledBytes = info.compiledBytes;

    const fs::path fixture = root / "zone" / language / (zone + ".ff");
    if (!fs::exists(fixture))
        throw std::runtime_error("fixture fastfile not found: " + fixture.string());
    const auto ff = readFile(fixture);
    const auto dec = inflateZlibPayload(ff);
    const auto it = std::search(dec.begin(), dec.end(), info.compiledEntityString.begin(), info.compiledEntityString.end());
    if (it != dec.end())
    {
        check.matched = true;
        check.fixtureOffset = static_cast<size_t>(std::distance(dec.begin(), it));
        if (check.fixtureOffset >= 4)
            check.fixtureLengthField = readLe32(dec, check.fixtureOffset - 4);
    }
    return check;
}


StateMapSourceInfo readStateMapSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = resolveStateMapSourcePath(root, name);
    if (p.empty())
        throw std::runtime_error("statemap source file not found: " + (root / "raw" / "statemaps" / fs::path(name)).string());
    std::string sourceName = name;
    if (sourceName.size() > 3 && lowerAscii(sourceName.substr(sourceName.size() - 3)) == ".sm")
        sourceName.resize(sourceName.size() - 3);
    const std::string cacheKey = fs::absolute(p).generic_string() + "|" + sourceName;
    static std::map<std::string, StateMapSourceInfo> cache;
    const auto it = cache.find(cacheKey);
    if (it != cache.end())
        return it->second;
    return cache.emplace(cacheKey, readStateMapSourceInfoAtPath(p, sourceName)).first->second;
}

StateMapCorpusInfo readStateMapCorpusInfo(const fs::path& root)
{
    const fs::path dir = root / "raw" / "statemaps";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/statemaps does not exist under root: " + root.string());

    StateMapCorpusInfo corpus;
    std::set<std::string> ruleSets;
    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file() || lowerAscii(ent.path().extension().string()) != ".sm")
            continue;
        ++corpus.filesRead;
        const std::string sourceName = ent.path().stem().generic_string();
        try
        {
            const auto info = readStateMapSourceInfoAtPath(ent.path(), sourceName);
            corpus.totalRuleSets += info.ruleSetCount;
            corpus.totalRules += info.totalRules;
            corpus.passthroughRules += info.passthroughRules;
            corpus.conditionalRules += info.conditionalRules;
            if (corpus.stateMapSamples.size() < 16)
                corpus.stateMapSamples.push_back(sourceName);
            for (const auto& set : info.ruleSets)
                ruleSets.insert(set.name);
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            if (corpus.failureSamples.size() < 16)
                corpus.failureSamples.push_back(sourceName + ": " + e.what());
        }
    }
    for (const auto& name : ruleSets)
        if (corpus.ruleSetSamples.size() < 16)
            corpus.ruleSetSamples.push_back(name);
    return corpus;
}

std::array<uint32_t, 2> remapStateBitsForStateMap(const StateMapSourceInfo& stateMap, uint16_t toolFlags, const std::array<uint32_t, 2>& refStateBits)
{
    if (stateMap.ruleSets.size() != 10)
        throw std::runtime_error("statemap '" + stateMap.sourceName + "' does not contain the 10 IW3 rule sets");
    std::array<uint32_t, 2> out = refStateBits;
    for (size_t ruleSetIndex = 0; ruleSetIndex < stateMap.ruleSets.size(); ++ruleSetIndex)
    {
        const auto& set = stateMap.ruleSets[ruleSetIndex];
        bool matched = false;
        for (const auto& rule : set.rules)
        {
            if ((rule.stateBitsMask[0] & refStateBits[0]) == rule.stateBitsValue[0] &&
                (rule.stateBitsMask[1] & refStateBits[1]) == rule.stateBitsValue[1])
            {
                out[0] = rule.stateBitsSet[0] | (rule.stateBitsClear[0] & out[0]);
                out[1] = rule.stateBitsSet[1] | (rule.stateBitsClear[1] & out[1]);
                matched = true;
                break;
            }
        }
        if (!matched)
            throw std::runtime_error("no rule in statemap '" + stateMap.sourceName + "' rule set '" + set.name + "' matched ref state bits");
    }
    if ((toolFlags & 0x200u) == 0 && (out[1] & 0x30u) == 0x10u)
        out[1] &= 0xffffffcfu;
    return out;
}

MaterialSourceInfo readMaterialSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = materialPath(root, name);
    const auto data = readFile(p);
    if (data.size() < 64)
        throw std::runtime_error(p.string() + ": raw material is too small");

    MaterialSourceInfo info;
    info.sourceName = name;
    info.fileBytes = data.size();
    info.materialName = readCStringAtRaw(data, readU32At(data, 0, p), p);
    info.refImageName = readCStringAtRaw(data, readU32At(data, 4, p), p);
    info.gameFlags = readU8At(data, 8, p);
    info.sortKey = readU8At(data, 9, p);
    info.textureAtlasRowCount = readU8At(data, 10, p);
    info.textureAtlasColumnCount = readU8At(data, 11, p);
    info.toolFlags = readU16At(data, 18, p);
    info.surfaceFlags = readU32At(data, 32, p);
    info.refStateBits[0] = readU32At(data, 40, p);
    info.refStateBits[1] = readU32At(data, 44, p);
    info.textureCount = readU16At(data, 48, p);
    info.constantCount = readU16At(data, 50, p);
    info.techSetName = readCStringAtRaw(data, readU32At(data, 52, p), p);

    const uint32_t textureTableOffset = readU32At(data, 56, p);
    if (info.textureCount)
    {
        const uint64_t end = static_cast<uint64_t>(textureTableOffset) + static_cast<uint64_t>(info.textureCount) * 12ull;
        if (end > data.size())
            throw std::runtime_error(p.string() + ": texture table runs past EOF");
        for (uint16_t i = 0; i < info.textureCount; ++i)
        {
            const size_t off = static_cast<size_t>(textureTableOffset) + static_cast<size_t>(i) * 12u;
            MaterialTextureSourceInfo tex;
            tex.name = readCStringAtRaw(data, readU32At(data, off + 0, p), p);
            tex.samplerState = readU8At(data, off + 4, p);
            tex.semantic = readU8At(data, off + 5, p);
            tex.imageName = readCStringAtRaw(data, readU32At(data, off + 8, p), p);
            info.textures.push_back(std::move(tex));
        }
    }
    return info;
}




TechsetSourceInfo readTechsetSourceInfoAtPath(const fs::path& p, const std::string& requestedName, const fs::path& root, bool parseTechniqueDetails)
{
    const auto data = readFile(p);
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());

    TechsetSourceInfo info;
    info.sourceName = requestedName;
    info.sourcePath = p;
    info.fileBytes = data.size();

    std::vector<TechsetTechniqueSourceInfo> pending;
    std::map<uint32_t, TechsetTechniqueSourceInfo> bySlot;
    std::set<std::string> uniqueTechniques;
    std::set<std::string> missingTechniques;
    std::istringstream lines(text);
    std::string line;
    uint32_t lineNo = 0;
    while (std::getline(lines, line))
    {
        ++lineNo;
        std::string rest = trim(stripLineComment(line));
        if (rest.empty())
            continue;

        while (!rest.empty())
        {
            std::string label;
            if (rest[0] == '"')
            {
                const size_t endQuote = rest.find('"', 1);
                if (endQuote == std::string::npos)
                    throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": unterminated technique-set label");
                label = rest.substr(1, endQuote - 1);
                rest = trim(rest.substr(endQuote + 1));
                if (rest.empty() || rest[0] != ':')
                    throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": expected ':' after technique-set label");
                rest = trim(rest.substr(1));
            }
            else
            {
                const size_t colon = rest.find(':');
                const size_t semiBefore = rest.find(';');
                if (colon == std::string::npos || (semiBefore != std::string::npos && semiBefore < colon))
                    break;
                label = trim(rest.substr(0, colon));
                rest = trim(rest.substr(colon + 1));
            }
            if (label.empty())
                throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": empty technique-set label");
            const uint32_t slot = techsetTechniqueSlotForLabel(label);
            if (slot == 0xffffffffu)
                throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": unknown technique-set label '" + label + "'");
            TechsetTechniqueSourceInfo entry;
            entry.slot = slot;
            entry.label = label;
            pending.push_back(std::move(entry));
        }

        const size_t semi = rest.find(';');
        if (semi != std::string::npos)
        {
            const std::string technique = trim(rest.substr(0, semi));
            if (technique.empty())
                throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": empty technique name");
            if (pending.empty())
                throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": technique name without pending labels");
            const bool present = !resolveTechniqueSourcePath(root, technique).empty();
            TechniqueSourceInfo techniqueInfo;
            bool hasTechniqueInfo = false;
            if (present && parseTechniqueDetails)
            {
                techniqueInfo = readTechniqueSourceInfo(root, technique);
                hasTechniqueInfo = true;
            }
            uniqueTechniques.insert(technique);
            if (!present)
                missingTechniques.insert(technique);
            if (pending.size() > 1)
                info.aliasLabelCount += static_cast<uint32_t>(pending.size() - 1u);
            for (auto entry : pending)
            {
                entry.techniqueName = technique;
                entry.techniqueFilePresent = present;
                if (hasTechniqueInfo)
                {
                    entry.technique = techniqueInfo;
                    entry.hasTechniqueInfo = true;
                }
                bySlot[entry.slot] = std::move(entry);
            }
            pending.clear();
        }
        else if (!rest.empty())
        {
            throw std::runtime_error(p.string() + ":" + std::to_string(lineNo) + ": expected quoted label or technique name ending in ';'");
        }
    }

    if (!pending.empty())
        throw std::runtime_error(p.string() + ": EOF reached with pending technique-set labels");

    for (const auto& [slot, entry] : bySlot)
        info.techniques.push_back(entry);
    info.populatedSlotCount = static_cast<uint32_t>(info.techniques.size());
    info.uniqueTechniqueCount = static_cast<uint32_t>(uniqueTechniques.size());
    for (const auto& name : uniqueTechniques)
    {
        if (info.techniqueSamples.size() < 16)
            info.techniqueSamples.push_back(name);
    }
    for (const auto& name : missingTechniques)
        info.missingTechniqueRefs.push_back(name);
    return info;
}

TechsetSourceInfo readTechsetSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = resolveTechsetSourcePath(root, name);
    if (p.empty())
        throw std::runtime_error("techset source file not found: " + (root / "raw" / "techsets" / fs::path(name)).string());
    std::string sourceName = name;
    if (sourceName.size() > 8 && sourceName.substr(sourceName.size() - 8) == ".techset")
        sourceName.resize(sourceName.size() - 8);
    return readTechsetSourceInfoAtPath(p, sourceName, root, true);
}

TechsetCorpusInfo readTechsetCorpusInfo(const fs::path& root)
{
    const fs::path dir = root / "raw" / "techsets";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/techsets does not exist under root: " + root.string());

    TechsetCorpusInfo corpus;
    std::set<std::string> uniqueTechniques;
    std::set<std::string> missingTechniques;
    for (const auto& ent : fs::recursive_directory_iterator(dir))
    {
        if (!ent.is_regular_file() || lowerAscii(ent.path().extension().string()) != ".techset")
            continue;
        ++corpus.filesRead;
        const fs::path rel = fs::relative(ent.path(), dir);
        std::string sourceName = rel.generic_string();
        if (sourceName.size() > 8 && sourceName.substr(sourceName.size() - 8) == ".techset")
            sourceName.resize(sourceName.size() - 8);
        try
        {
            const auto info = readTechsetSourceInfoAtPath(ent.path(), sourceName, root, false);
            corpus.techniqueRefs += info.populatedSlotCount;
            if (corpus.techsetSamples.size() < 12)
                corpus.techsetSamples.push_back(sourceName);
            for (const auto& entry : info.techniques)
                uniqueTechniques.insert(entry.techniqueName);
            for (const auto& missing : info.missingTechniqueRefs)
                missingTechniques.insert(missing);
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            std::cout << "FAIL " << rel.generic_string() << ": " << e.what() << "\n";
        }
    }
    corpus.uniqueTechniqueRefs = static_cast<uint32_t>(uniqueTechniques.size());
    corpus.missingTechniqueRefs = static_cast<uint32_t>(missingTechniques.size());
    for (const auto& name : uniqueTechniques)
        if (corpus.techniqueSamples.size() < 16)
            corpus.techniqueSamples.push_back(name);
    for (const auto& name : missingTechniques)
        if (corpus.missingTechniqueSamples.size() < 16)
            corpus.missingTechniqueSamples.push_back(name);
    return corpus;
}


FontSourceInfo readFontSourceInfo(const fs::path& root, const std::string& name, const std::string& language)
{
    const fs::path p = resolveFontSourcePath(root, language, name);
    if (p.empty())
        throw std::runtime_error("font source file not found: " + (root / "raw" / fs::path(name)).string());
    return readFontSourceInfoAtPath(p, name);
}

FontCorpusInfo readFontCorpusInfo(const fs::path& root, const std::string& language)
{
    FontCorpusInfo corpus;
    std::set<std::string> materialNames;
    std::set<std::string> visitedPaths;
    const std::vector<fs::path> dirs{
        root / "raw" / "fonts",
        root / "raw" / language / "fonts"
    };
    for (const auto& dir : dirs)
    {
        if (!fs::exists(dir))
            continue;
        for (const auto& ent : fs::directory_iterator(dir))
        {
            if (!ent.is_regular_file())
                continue;
            const std::string canonicalPath = fs::weakly_canonical(ent.path()).string();
            if (!visitedPaths.insert(canonicalPath).second)
                continue;
            const auto bytes = readFile(ent.path());
            if (looksLikeNonFontRecord(bytes, ent.path()))
            {
                ++corpus.skippedNonFontRecords;
                continue;
            }
            try
            {
                const std::string requested = std::string("fonts/") + ent.path().filename().string();
                const auto info = readFontSourceInfoAtPath(ent.path(), requested);
                ++corpus.filesRead;
                corpus.totalGlyphs += info.glyphCount;
                if (corpus.fontSamples.size() < 8)
                    corpus.fontSamples.push_back(info.fontName);
                if (materialNames.insert(info.materialName).second && corpus.materialSamples.size() < 8)
                    corpus.materialSamples.push_back(info.materialName);
                if (!info.glowMaterialName.empty())
                    materialNames.insert(info.glowMaterialName);
            }
            catch (const std::exception&)
            {
                ++corpus.filesRead;
                ++corpus.parseFailures;
            }
        }
    }
    corpus.uniqueMaterials = static_cast<uint32_t>(materialNames.size());
    return corpus;
}

LightDefSourceInfo readLightDefSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = lightDefPath(root, name);
    const auto bytes = readFile(p);
    if (bytes.size() < 2)
        throw std::runtime_error(p.string() + ": lightdef source is too small");

    size_t end = 1;
    while (end < bytes.size() && bytes[end] != 0)
        ++end;
    if (end >= bytes.size())
        throw std::runtime_error(p.string() + ": missing NUL terminator after attenuation image name");
    if (end + 1 != bytes.size())
        throw std::runtime_error(p.string() + ": unexpected trailing bytes after attenuation image name");

    LightDefSourceInfo info;
    info.sourceName = lowerAscii(name);
    info.sourcePath = p;
    info.fileBytes = bytes.size();
    info.samplerState = bytes[0];
    info.imageName.assign(reinterpret_cast<const char*>(bytes.data() + 1), end - 1);
    if (info.imageName.empty())
        throw std::runtime_error(p.string() + ": empty attenuation image name");
    return info;
}

LightDefCorpusInfo readLightDefCorpusInfo(const fs::path& root)
{
    LightDefCorpusInfo corpus;
    const fs::path dir = root / "raw" / "lights";
    std::set<std::string> images;
    if (!fs::exists(dir))
        return corpus;

    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file())
            continue;
        ++corpus.filesRead;
        const std::string name = ent.path().filename().string();
        try
        {
            const auto info = readLightDefSourceInfo(root, name);
            if (corpus.lightSamples.size() < 8)
                corpus.lightSamples.push_back(info.sourceName);
            if (images.insert(info.imageName).second && corpus.imageSamples.size() < 8)
                corpus.imageSamples.push_back(info.imageName);
        }
        catch (const std::exception&)
        {
            ++corpus.parseFailures;
        }
    }
    corpus.uniqueImages = static_cast<uint32_t>(images.size());
    return corpus;
}

PhysPresetSourceInfo readPhysPresetSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = physPresetPath(root, name);
    const auto bytes = readFile(p);
    if (bytes.size() < 6)
        throw std::runtime_error(p.string() + ": physic source is too small");
    std::string text(bytes.begin(), bytes.end());
    if (text.rfind("PHYSIC", 0) != 0)
        throw std::runtime_error(p.string() + ": physic source does not start with PHYSIC");

    std::string rest = text.substr(6);
    if (!rest.empty() && rest.back() == '\0')
        rest.pop_back();
    auto tokens = splitBackslashFields(rest);
    if (!tokens.empty() && tokens.front().empty())
        tokens.erase(tokens.begin());

    std::map<std::string, std::string> fields;
    for (size_t i = 0; i + 1 < tokens.size(); i += 2)
    {
        const std::string key = lowerAscii(trim(tokens[i]));
        if (!key.empty())
            fields[key] = tokens[i + 1];
    }

    PhysPresetSourceInfo info;
    info.sourceName = name;
    info.sourcePath = p;
    info.fileBytes = bytes.size();
    info.fieldCount = static_cast<uint32_t>(fields.size());
    info.sndAliasPrefix = parsePhysString(fields, "sndAliasPrefix", "");
    info.mass = parsePhysFloat(fields, "mass", 0.0f);
    info.bounce = parsePhysFloat(fields, "bounce", 0.0f);
    info.friction = parsePhysFloat(fields, "friction", 0.0f);
    info.isFrictionInfinity = parsePhysBool(fields, "isFrictionInfinity", false);
    info.effectiveFriction = info.isFrictionInfinity ? std::numeric_limits<float>::max() : info.friction;
    info.bulletForceScale = parsePhysFloat(fields, "bulletForceScale", 0.0f);
    info.explosiveForceScale = parsePhysFloat(fields, "explosiveForceScale", 0.0f);
    info.piecesSpreadFraction = parsePhysFloat(fields, "piecesSpreadFraction", 0.0f);
    info.piecesUpwardVelocity = parsePhysFloat(fields, "piecesUpwardVelocity", 0.0f);
    info.tempDefaultToCylinder = parsePhysBool(fields, "tempDefaultToCylinder", false);
    return info;
}

PhysPresetCorpusInfo readPhysPresetCorpusInfo(const fs::path& root)
{
    PhysPresetCorpusInfo corpus;
    const fs::path dir = root / "raw" / "physic";
    std::set<std::string> prefixes;
    if (!fs::exists(dir))
        return corpus;

    for (const auto& ent : fs::recursive_directory_iterator(dir))
    {
        if (!ent.is_regular_file())
            continue;
        ++corpus.filesRead;
        const std::string name = fs::relative(ent.path(), dir).generic_string();
        try
        {
            const auto info = readPhysPresetSourceInfo(root, name);
            if (corpus.presetSamples.size() < 8)
                corpus.presetSamples.push_back(info.sourceName);
            if (info.isFrictionInfinity)
                ++corpus.infiniteFrictionCount;
            if (info.tempDefaultToCylinder)
                ++corpus.cylinderDefaultCount;
            if (!info.sndAliasPrefix.empty())
            {
                if (prefixes.insert(info.sndAliasPrefix).second && corpus.soundAliasPrefixSamples.size() < 8)
                    corpus.soundAliasPrefixSamples.push_back(info.sndAliasPrefix);
            }
        }
        catch (const std::exception&)
        {
            ++corpus.parseFailures;
        }
    }
    corpus.uniqueSoundAliasPrefixes = static_cast<uint32_t>(prefixes.size());
    return corpus;
}


fs::path resolvePhysCollmapPath(const fs::path& root, const std::string& name)
{
    fs::path rel = fs::path(name);
    if (rel.extension().empty())
        rel += ".map";
    const fs::path dir = root / "raw" / "phys_collmaps";
    const fs::path direct = dir / rel;
    if (fs::exists(direct) && fs::is_regular_file(direct))
        return direct;
    if (!fs::exists(dir))
        return {};
    const std::string want = lowerAscii(rel.filename().string());
    std::error_code ec;
    for (const auto& ent : fs::directory_iterator(dir, ec))
    {
        if (ent.is_regular_file() && lowerAscii(ent.path().filename().string()) == want)
            return ent.path();
    }
    return {};
}

struct PhysMapToken
{
    std::string value;
    uint32_t line{};
};

std::vector<PhysMapToken> tokenizePhysCollmapText(const std::string& text)
{
    std::vector<PhysMapToken> out;
    uint32_t line = 1;
    for (size_t i = 0; i < text.size();)
    {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        if (text[i] == '\n')
        {
            ++line;
            ++i;
            continue;
        }
        if (std::isspace(ch))
        {
            ++i;
            continue;
        }
        if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/')
        {
            i += 2;
            while (i < text.size() && text[i] != '\n')
                ++i;
            continue;
        }
        if (text[i] == '"')
        {
            ++i;
            std::string value;
            while (i < text.size() && text[i] != '"')
            {
                if (text[i] == '\n')
                    ++line;
                value.push_back(text[i++]);
            }
            if (i < text.size() && text[i] == '"')
                ++i;
            out.push_back({std::move(value), line});
            continue;
        }
        if (text[i] == '{' || text[i] == '}')
        {
            out.push_back({std::string(1, text[i]), line});
            ++i;
            continue;
        }
        std::string value;
        while (i < text.size())
        {
            const unsigned char c = static_cast<unsigned char>(text[i]);
            if (std::isspace(c) || text[i] == '{' || text[i] == '}' || (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/'))
                break;
            value.push_back(text[i++]);
        }
        if (!value.empty())
            out.push_back({std::move(value), line});
    }
    return out;
}

float parsePhysMapFloat(const PhysMapToken& token, const fs::path& path)
{
    char* end = nullptr;
    const float v = std::strtof(token.value.c_str(), &end);
    if (end == token.value.c_str() || (end && *end != '\0'))
        throw std::runtime_error(path.string() + ":" + std::to_string(token.line) + ": expected float, got '" + token.value + "'");
    return v;
}

void normalizeVec3(float v[3])
{
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len <= 0.000001f)
    {
        v[0] = 1.0f;
        v[1] = 0.0f;
        v[2] = 0.0f;
        return;
    }
    v[0] /= len;
    v[1] /= len;
    v[2] /= len;
}

void crossVec3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

void makeCylinderBasis(const float axisIn[3], float orientation[3][3])
{
    float axis[3]{axisIn[0], axisIn[1], axisIn[2]};
    normalizeVec3(axis);
    orientation[0][0] = axis[0];
    orientation[0][1] = axis[1];
    orientation[0][2] = axis[2];

    float up[3]{0.0f, 0.0f, 1.0f};
    if (std::fabs(axis[2]) > 0.95f)
    {
        up[0] = 0.0f;
        up[1] = 1.0f;
        up[2] = 0.0f;
    }
    float side[3]{};
    crossVec3(up, axis, side);
    normalizeVec3(side);
    orientation[1][0] = side[0];
    orientation[1][1] = side[1];
    orientation[1][2] = side[2];

    float side2[3]{};
    crossVec3(axis, side, side2);
    normalizeVec3(side2);
    orientation[2][0] = side2[0];
    orientation[2][1] = side2[1];
    orientation[2][2] = side2[2];
}

uint32_t countPhysBrushComments(const std::string& text)
{
    uint32_t count = 0;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line))
    {
        if (lowerAscii(line).find("// brush") != std::string::npos)
            ++count;
    }
    return count;
}

bool parsePhysMapPointGroup(const std::vector<PhysMapToken>& tokens, size_t& i, float out[3], const fs::path& path)
{
    if (i >= tokens.size() || tokens[i].value != "(")
        return false;
    if (i + 4 >= tokens.size())
        throw std::runtime_error(path.string() + ":" + std::to_string(tokens[i].line) + ": truncated brush point group");
    ++i;
    for (int axis = 0; axis < 3; ++axis)
        out[axis] = parsePhysMapFloat(tokens[i++], path);
    if (i >= tokens.size() || tokens[i].value != ")")
        throw std::runtime_error(path.string() + ":" + std::to_string(tokens[i - 1].line) + ": expected ')' after brush point group");
    ++i;
    return true;
}

PhysBrushPlaneSource makePhysBrushPlane(const float a[3], const float b[3], const float c[3])
{
    float ab[3]{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float ac[3]{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    float n[3]{};
    crossVec3(ab, ac, n);
    normalizeVec3(n);

    PhysBrushPlaneSource plane;
    for (int axis = 0; axis < 3; ++axis)
        plane.normal[axis] = n[axis];
    plane.dist = n[0] * a[0] + n[1] * a[1] + n[2] * a[2];
    return plane;
}

void includePhysBrushPoint(PhysBrushSource& brush, const float point[3], bool& havePoint)
{
    if (!havePoint)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            brush.mins[axis] = point[axis];
            brush.maxs[axis] = point[axis];
        }
        havePoint = true;
        return;
    }
    for (int axis = 0; axis < 3; ++axis)
    {
        brush.mins[axis] = std::min(brush.mins[axis], point[axis]);
        brush.maxs[axis] = std::max(brush.maxs[axis], point[axis]);
    }
}

std::vector<PhysBrushSource> parsePhysBrushSideBlocks(const std::vector<PhysMapToken>& tokens, const fs::path& path)
{
    std::vector<PhysBrushSource> brushes;
    for (size_t blockStart = 0; blockStart < tokens.size(); ++blockStart)
    {
        if (tokens[blockStart].value != "{")
            continue;

        size_t i = blockStart + 1;
        int depth = 1;
        PhysBrushSource brush;
        bool haveSide = false;
        bool havePoint = false;
        while (i < tokens.size() && depth > 0)
        {
            if (tokens[i].value == "{")
            {
                ++depth;
                ++i;
                continue;
            }
            if (tokens[i].value == "}")
            {
                --depth;
                ++i;
                continue;
            }
            if (depth == 1 && tokens[i].value == "(")
            {
                const uint32_t sideLine = tokens[i].line;
                float p0[3]{}, p1[3]{}, p2[3]{};
                if (!parsePhysMapPointGroup(tokens, i, p0, path) ||
                    !parsePhysMapPointGroup(tokens, i, p1, path) ||
                    !parsePhysMapPointGroup(tokens, i, p2, path))
                {
                    throw std::runtime_error(path.string() + ":" + std::to_string(sideLine) + ": malformed brush side");
                }
                includePhysBrushPoint(brush, p0, havePoint);
                includePhysBrushPoint(brush, p1, havePoint);
                includePhysBrushPoint(brush, p2, havePoint);
                brush.planes.push_back(makePhysBrushPlane(p0, p1, p2));
                haveSide = true;
                continue;
            }
            ++i;
        }
        if (depth != 0)
            throw std::runtime_error(path.string() + ":" + std::to_string(tokens[blockStart].line) + ": unterminated phys-collmap block");
        if (haveSide && !brush.planes.empty())
            brushes.push_back(std::move(brush));
    }
    return brushes;
}

PhysCollmapSourceInfo readPhysCollmapSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = resolvePhysCollmapPath(root, name);
    if (p.empty())
        throw std::runtime_error("phys_collmap source not found: " + (root / "raw" / "phys_collmaps" / (name + ".map")).string());
    const auto bytes = readFile(p);
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const auto tokens = tokenizePhysCollmapText(text);
    PhysCollmapSourceInfo info;
    info.sourceName = name;
    info.sourcePath = p;
    info.fileBytes = bytes.size();

    if (tokens.size() < 2 || lowerAscii(tokens[0].value) != "iwmap" || tokens[1].value != "4")
        throw std::runtime_error(p.string() + ": expected iwmap 4 header");

    for (size_t i = 0; i < tokens.size(); ++i)
    {
        const std::string token = lowerAscii(tokens[i].value);
        if (token != "physics_box" && token != "physics_cylinder")
            continue;
        if (i + 1 >= tokens.size() || tokens[i + 1].value != "{")
            throw std::runtime_error(p.string() + ":" + std::to_string(tokens[i].line) + ": expected '{' after " + tokens[i].value);
        size_t j = i + 2;
        std::vector<float> values;
        while (j < tokens.size() && tokens[j].value != "}")
        {
            values.push_back(parsePhysMapFloat(tokens[j], p));
            ++j;
        }
        if (j >= tokens.size())
            throw std::runtime_error(p.string() + ":" + std::to_string(tokens[i].line) + ": unterminated " + tokens[i].value + " block");

        PhysGeomPrimitiveSource geom;
        if (token == "physics_box")
        {
            if (values.size() != 15)
                throw std::runtime_error(p.string() + ":" + std::to_string(tokens[i].line) + ": physics_box requires 15 floats");
            geom.type = 1;
            size_t k = 0;
            for (int row = 0; row < 3; ++row)
                for (int axis = 0; axis < 3; ++axis)
                    geom.orientation[row][axis] = values[k++];
            for (int axis = 0; axis < 3; ++axis)
                geom.offset[axis] = values[k++];
            for (int axis = 0; axis < 3; ++axis)
                geom.halfLengths[axis] = values[k++];
            ++info.explicitBoxCount;
        }
        else
        {
            if (values.size() != 8)
                throw std::runtime_error(p.string() + ":" + std::to_string(tokens[i].line) + ": physics_cylinder requires 8 floats");
            geom.type = 4;
            float axis[3]{values[0], values[1], values[2]};
            makeCylinderBasis(axis, geom.orientation);
            geom.offset[0] = values[3];
            geom.offset[1] = values[4];
            geom.offset[2] = values[5];
            geom.halfLengths[0] = values[6] * 0.5f;
            geom.halfLengths[1] = values[7];
            geom.halfLengths[2] = values[7];
            ++info.explicitCylinderCount;
        }
        info.geoms.push_back(geom);
        i = j;
    }

    info.brushes = parsePhysBrushSideBlocks(tokens, p);

    const uint32_t brushComments = countPhysBrushComments(text);
    info.brushLikeCount = static_cast<uint32_t>(info.brushes.size());
    if (info.brushLikeCount == 0 && brushComments > info.geoms.size())
        info.brushLikeCount = brushComments - static_cast<uint32_t>(info.geoms.size());
    return info;
}

PhysCollmapCorpusInfo readPhysCollmapCorpusInfo(const fs::path& root)
{
    const fs::path dir = root / "raw" / "phys_collmaps";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/phys_collmaps does not exist under root: " + root.string());
    PhysCollmapCorpusInfo corpus;
    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file() || ent.path().extension() != ".map")
            continue;
        ++corpus.filesRead;
        const std::string stem = ent.path().stem().string();
        try
        {
            const auto info = readPhysCollmapSourceInfo(root, stem);
            if (corpus.collmapSamples.size() < 12)
                corpus.collmapSamples.push_back(ent.path().filename().string());
            if (!info.geoms.empty())
                ++corpus.filesWithExplicitGeoms;
            corpus.totalBoxes += info.explicitBoxCount;
            corpus.totalCylinders += info.explicitCylinderCount;
            corpus.totalExplicitGeoms += static_cast<uint32_t>(info.geoms.size());
            corpus.brushLikeGeoms += info.brushLikeCount;
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            std::cout << "FAIL " << ent.path().filename().string() << ": " << e.what() << "\n";
        }
    }
    return corpus;
}

XModelPartInfo readXModelPartInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = root / "raw" / "xmodelparts" / name;
    SourceReader r(readFile(p), p);
    XModelPartInfo info;
    info.version = r.u16();
    if (info.version != 25)
        throw std::runtime_error(p.string() + ": unsupported xmodelparts version " + std::to_string(info.version));
    info.childBones = r.u16();
    info.rootBones = r.u16();
    info.totalBones = static_cast<uint16_t>(info.rootBones + info.childBones);
    if (info.totalBones > 127)
        throw std::runtime_error(p.string() + ": xmodelparts bone count exceeds IW3 limit");

    info.parentList.reserve(info.childBones);
    info.translations.reserve(static_cast<size_t>(info.childBones) * 3u);
    info.quats.reserve(static_cast<size_t>(info.childBones) * 4u);
    for (uint16_t child = 0; child < info.childBones; ++child)
    {
        const uint16_t absoluteBoneIndex = static_cast<uint16_t>(info.rootBones + child);
        const uint8_t parentAbsoluteIndex = r.u8();
        if (parentAbsoluteIndex >= absoluteBoneIndex)
            throw std::runtime_error(p.string() + ": xmodelparts parent index is not before the child bone");
        info.parentList.push_back(static_cast<uint8_t>(absoluteBoneIndex - parentAbsoluteIndex));

        info.translations.push_back(r.f32());
        info.translations.push_back(r.f32());
        info.translations.push_back(r.f32());

        const int16_t q0 = r.i16();
        const int16_t q1 = r.i16();
        const int16_t q2 = r.i16();
        const int16_t q3 = completeXModelQuatW(q0, q1, q2);
        info.quats.push_back(q0);
        info.quats.push_back(q1);
        info.quats.push_back(q2);
        info.quats.push_back(q3);
    }

    info.boneNames.reserve(info.totalBones);
    for (uint16_t i = 0; i < info.totalBones; ++i)
    {
        auto bone = r.cstring();
        if (info.boneSamples.size() < 12)
            info.boneSamples.push_back(bone);
        info.boneNames.push_back(std::move(bone));
    }

    info.partClassification.reserve(info.totalBones);
    for (uint16_t i = 0; i < info.totalBones; ++i)
        info.partClassification.push_back(r.u8());
    info.useBones = r.u8() != 0;
    return info;
}

XModelSourceInfo readXModelSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = root / "raw" / "xmodel" / name;
    SourceReader r(readFile(p), p);

    XModelSourceInfo info;
    info.sourceName = name;
    info.sourcePath = p;
    info.fileBytes = r.size();
    info.version = r.u16();
    if (info.version != 25)
        throw std::runtime_error(p.string() + ": unsupported xmodel version " + std::to_string(info.version));
    info.flags = r.u8();
    readVec3(r, info.mins);
    readVec3(r, info.maxs);
    info.physicsPreset = r.cstring();
    const fs::path physCollmapPath = resolvePhysCollmapPath(root, name);
    if (!physCollmapPath.empty())
    {
        info.physCollmap = readPhysCollmapSourceInfo(root, name);
        info.physCollmapFilePresent = true;
    }

    info.lods.resize(4);
    for (auto& lod : info.lods)
    {
        lod.dist = r.f32();
        lod.file = r.cstring();
    }
    info.collisionLod = r.i32();

    info.collisionSurfaceCount = r.u32();
    for (uint32_t i = 0; i < info.collisionSurfaceCount; ++i)
    {
        XModelCollSurfaceInfo coll;
        coll.triangleCount = r.u32();
        if (coll.triangleCount == 0)
            throw std::runtime_error(p.string() + ": xmodel collision surface has zero triangles");
        coll.triangles.reserve(coll.triangleCount);
        for (uint32_t triIndex = 0; triIndex < coll.triangleCount; ++triIndex)
        {
            XModelCollTriSource tri;
            for (float& v : tri.plane)
                v = r.f32();
            for (float& v : tri.svec)
                v = r.f32();
            for (float& v : tri.tvec)
                v = r.f32();
            coll.triangles.push_back(tri);
        }
        readVec3(r, coll.mins);
        readVec3(r, coll.maxs);
        coll.boneIndex = r.i32();
        coll.contents = r.u32() & 0xdffffffbu;
        coll.surfaceFlags = r.u32();
        info.collisionSurfaces.push_back(std::move(coll));
    }

    for (auto& lod : info.lods)
    {
        if (lod.file.empty())
            continue;
        lod.surfaceCount = r.u16();
        for (uint16_t j = 0; j < lod.surfaceCount; ++j)
            lod.materialNames.push_back(r.cstring());
        lod.surfacesFilePresent = fs::exists(root / "raw" / "xmodelsurfs" / lod.file);
        if (lod.surfacesFilePresent)
        {
            const auto surfs = readXModelSurfsInfo(root, lod.file);
            if (surfs.surfaceCount != lod.surfaceCount)
                throw std::runtime_error(p.string() + ": xmodel LOD surface count does not match xmodelsurfs file " + lod.file);
            lod.surfacesParsed = true;
            lod.surfaces = surfs.surfaces;
        }
    }

    const auto partsName = info.lods.empty() ? std::string{} : info.lods[0].file;
    if (!partsName.empty() && fs::exists(root / "raw" / "xmodelparts" / partsName))
    {
        info.parts = readXModelPartInfo(root, partsName);
        info.partsFilePresent = true;
        info.boneInfos.reserve(info.parts.totalBones);
        for (uint16_t i = 0; i < info.parts.totalBones; ++i)
        {
            XModelBoneInfoSource bone;
            for (int axis = 0; axis < 3; ++axis)
                bone.bounds[0][axis] = r.f32();
            for (int axis = 0; axis < 3; ++axis)
                bone.bounds[1][axis] = r.f32();
            for (int axis = 0; axis < 3; ++axis)
            {
                bone.offset[axis] = (bone.bounds[0][axis] + bone.bounds[1][axis]) * 0.5f;
                const float halfExtent = bone.bounds[1][axis] - bone.offset[axis];
                bone.radiusSquared += halfExtent * halfExtent;
            }
            info.boneInfos.push_back(bone);
        }
    }

    info.consumedBytes = r.pos();
    return info;
}

XModelCorpusInfo readXModelCorpusInfo(const fs::path& root)
{
    const fs::path dir = root / "raw" / "xmodel";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/xmodel does not exist under root: " + root.string());

    XModelCorpusInfo corpus;
    std::set<std::string> physicsPresets;
    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file())
            continue;
        ++corpus.filesRead;
        const std::string modelName = ent.path().filename().string();
        try
        {
            const auto info = readXModelSourceInfo(root, modelName);
            if (corpus.modelSamples.size() < 12)
                corpus.modelSamples.push_back(modelName);
            if (!info.physicsPreset.empty())
            {
                ++corpus.modelsWithPhysicsPreset;
                physicsPresets.insert(info.physicsPreset);
            }
            if (info.physCollmapFilePresent)
            {
                ++corpus.modelsWithPhysCollmap;
                corpus.physCollmapExplicitGeoms += static_cast<uint32_t>(info.physCollmap.geoms.size());
                corpus.physCollmapBrushLikeGeoms += info.physCollmap.brushLikeCount;
            }
            if (info.collisionSurfaceCount)
            {
                ++corpus.modelsWithCollision;
                corpus.collisionSurfaces += info.collisionSurfaceCount;
                for (const auto& coll : info.collisionSurfaces)
                    corpus.collisionTriangles += coll.triangleCount;
            }
            if (info.partsFilePresent)
                ++corpus.modelsWithXModelParts;
            bool hasSurfs = false;
            for (const auto& lod : info.lods)
                hasSurfs = hasSurfs || lod.surfacesFilePresent;
            if (hasSurfs)
                ++corpus.modelsWithXModelSurfs;
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            std::cout << "FAIL " << modelName << ": " << e.what() << "\n";
        }
    }
    corpus.uniquePhysicsPresets = static_cast<uint32_t>(physicsPresets.size());
    for (const auto& preset : physicsPresets)
        if (corpus.physicsPresetSamples.size() < 12)
            corpus.physicsPresetSamples.push_back(preset);
    return corpus;
}

XModelSurfsInfo readXModelSurfsInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = root / "raw" / "xmodelsurfs" / name;
    SourceReader r(readFile(p), p);
    XModelSurfsInfo info;
    info.fileBytes = r.size();
    info.version = r.u16();
    if (info.version != 25)
        throw std::runtime_error(p.string() + ": unsupported xmodelsurfs version " + std::to_string(info.version));
    info.surfaceCount = r.u16();
    for (uint16_t i = 0; i < info.surfaceCount; ++i)
    {
        XModelSurfaceInfo s;
        skipXModelSurfacePayload(r, s);
        info.surfaces.push_back(s);
    }
    info.consumedBytes = r.pos();
    if (info.consumedBytes != info.fileBytes)
        throw std::runtime_error(p.string() + ": xmodelsurfs parser did not consume the complete file");
    return info;
}

XModelPiecesInfo readXModelPiecesInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = root / "raw" / "xmodelpieces" / name;
    SourceReader r(readFile(p), p);
    XModelPiecesInfo info;
    info.sourceName = name;
    info.sourcePath = p;
    info.fileBytes = r.size();
    info.version = r.u16();
    if (info.version != 1)
        throw std::runtime_error(p.string() + ": unsupported xmodelpieces version " + std::to_string(info.version));
    info.pieceCount = r.u16();
    info.pieces.reserve(info.pieceCount);
    std::set<std::string> missing;
    for (uint16_t i = 0; i < info.pieceCount; ++i)
    {
        XModelPieceSourceInfo piece;
        piece.modelName = r.cstring();
        if (piece.modelName.size() >= 64)
            throw std::runtime_error(p.string() + ": xmodel piece name exceeds IW3 63-character limit: " + piece.modelName);
        piece.offset[0] = r.f32();
        piece.offset[1] = r.f32();
        piece.offset[2] = r.f32();
        piece.modelFilePresent = fs::exists(root / "raw" / "xmodel" / fs::path(piece.modelName));
        if (info.modelSamples.size() < 8)
            info.modelSamples.push_back(piece.modelName);
        if (!piece.modelFilePresent)
            missing.insert(piece.modelName);
        info.pieces.push_back(std::move(piece));
    }
    info.consumedBytes = r.pos();
    if (info.consumedBytes != info.fileBytes)
        throw std::runtime_error(p.string() + ": xmodelpieces parser did not consume the complete file");
    info.missingModelRefs.assign(missing.begin(), missing.end());
    return info;
}

XAnimSourceInfo readXAnimSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = root / "raw" / "xanim" / name;
    SourceReader r(readFile(p), p);

    XAnimSourceInfo info;
    info.fileBytes = r.size();
    info.version = r.u16();
    if (info.version != 17)
        throw std::runtime_error(p.string() + ": unsupported xanim version " + std::to_string(info.version));

    info.numFramesOnDisk = r.u16();
    info.numBones = r.u16();
    if (info.numBones > 128)
        throw std::runtime_error(p.string() + ": xanim bone count exceeds IW3 limit");

    info.partFlags = r.u8();
    info.loop = (info.partFlags & 1u) != 0;
    info.delta = (info.partFlags & 2u) != 0;
    info.assetType = r.u8();
    info.framerate = r.i16();
    if (!info.numFramesOnDisk)
        throw std::runtime_error(p.string() + ": xanim has zero frames");

    const uint32_t totalFrames = static_cast<uint32_t>(info.numFramesOnDisk) + (info.loop ? 1u : 0u);
    if (totalFrames > 0xffffu)
        throw std::runtime_error(p.string() + ": xanim frame count exceeds IW3 limit");
    const uint16_t numLoopFrames = static_cast<uint16_t>(totalFrames);
    info.numFrames = static_cast<uint16_t>(numLoopFrames - 1u);
    const bool useSmallIndices = numLoopFrames <= 0x100u;

    if (info.delta)
    {
        info.deltaQuat = skipXAnimQuatTrack(r, numLoopFrames, useSmallIndices, true);
        info.deltaTrans = skipXAnimTransTrack(r, numLoopFrames, useSmallIndices);
    }

    std::vector<uint8_t> flipQuatBits;
    std::vector<uint8_t> simpleQuatBits;
    if (info.numBones)
    {
        const size_t bitBytes = ((static_cast<size_t>(info.numBones) - 1u) >> 3u) + 1u;
        flipQuatBits.reserve(bitBytes);
        for (size_t i = 0; i < bitBytes; ++i)
            flipQuatBits.push_back(r.u8());
        simpleQuatBits.reserve(bitBytes);
        for (size_t i = 0; i < bitBytes; ++i)
            simpleQuatBits.push_back(r.u8());
    }

    for (uint16_t i = 0; i < info.numBones; ++i)
    {
        auto bone = r.cstring();
        if (info.boneSamples.size() < 12)
            info.boneSamples.push_back(std::move(bone));
    }

    for (uint16_t i = 0; i < info.numBones; ++i)
    {
        const uint8_t mask = static_cast<uint8_t>(1u << (i & 7u));
        const bool flipQuat = (flipQuatBits[i >> 3u] & mask) != 0;
        const bool simpleQuat = (simpleQuatBits[i >> 3u] & mask) != 0;
        if (flipQuat)
            ++info.flipQuatBones;
        if (simpleQuat)
            ++info.simpleQuatBones;
        if (skipXAnimQuatTrack(r, numLoopFrames, useSmallIndices, simpleQuat))
            ++info.quatTracks;
        if (skipXAnimTransTrack(r, numLoopFrames, useSmallIndices))
            ++info.transTracks;
    }

    info.noteTrackCount = r.u8();
    for (uint8_t i = 0; i < info.noteTrackCount; ++i)
    {
        auto note = r.cstring();
        if (info.noteSamples.size() < 12)
            info.noteSamples.push_back(std::move(note));
        (void)r.u16(); // frame index converted to normalized notify time by the original loader.
    }

    info.consumedBytes = r.pos();
    if (info.consumedBytes != info.fileBytes)
        throw std::runtime_error(p.string() + ": xanim parser did not consume the complete file");
    return info;
}


SoundAliasFileInfo readSoundAliasFileInfo(const fs::path& root, const std::string& name)
{
    const fs::path p = soundAliasPath(root, name);
    std::ifstream f(p);
    if (!f)
        throw std::runtime_error("failed to open sound alias CSV: " + p.string());

    SoundAliasFileInfo info;
    info.sourceName = p.stem().string();
    info.sourcePath = p;

    std::set<std::string> uniqueAliases;
    std::set<std::string> uniqueFiles;
    std::set<std::string> uniqueLoadspecTokens;
    std::set<std::string> uniqueVolumeModGroups;
    const auto volumeModGroups = readSoundAliasVolumeModGroups(root);
    std::map<std::string, uint32_t> keyMap;
    bool haveHeader = false;
    uint32_t idxName = 0xffffffffu;
    uint32_t idxSequence = 0xffffffffu;
    uint32_t idxFile = 0xffffffffu;
    uint32_t idxChannel = 0xffffffffu;
    uint32_t idxType = 0xffffffffu;
    uint32_t idxLoop = 0xffffffffu;
    uint32_t idxLoadspec = 0xffffffffu;
    uint32_t idxPlatform = 0xffffffffu;
    uint32_t idxVolMin = 0xffffffffu;
    uint32_t idxVolMax = 0xffffffffu;
    uint32_t idxVolMod = 0xffffffffu;
    uint32_t idxPitchMin = 0xffffffffu;
    uint32_t idxPitchMax = 0xffffffffu;
    uint32_t idxDistMin = 0xffffffffu;
    uint32_t idxDistMax = 0xffffffffu;
    uint32_t idxMasterSlave = 0xffffffffu;
    uint32_t idxVolumeFalloffCurve = 0xffffffffu;
    uint32_t idxSpeakerMap = 0xffffffffu;
    uint32_t idxSubtitle = 0xffffffffu;

    std::string line;
    while (std::getline(f, line))
    {
        ++info.rowsRead;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto cols = splitCsvLine(line);
        if (cols.empty() || trim(cols.front()).empty())
        {
            ++info.ignoredRows;
            continue;
        }
        if (isCommentFirstColumn(cols.front()))
        {
            ++info.commentRows;
            continue;
        }

        if (!haveHeader)
        {
            if (hasCsvKey(cols, "name") && hasCsvKey(cols, "file"))
            {
                info.keys = cols;
                haveHeader = true;
                idxName = keyIndex(info.keys, "name");
                idxSequence = keyIndex(info.keys, "sequence");
                idxFile = keyIndex(info.keys, "file");
                idxChannel = keyIndex(info.keys, "channel");
                idxType = keyIndex(info.keys, "type");
                idxLoop = keyIndex(info.keys, "loop");
                idxLoadspec = keyIndex(info.keys, "loadspec");
                idxPlatform = keyIndex(info.keys, "platform");
                idxVolMin = keyIndex(info.keys, "vol_min");
                idxVolMax = keyIndex(info.keys, "vol_max");
                idxVolMod = keyIndex(info.keys, "vol_mod");
                idxPitchMin = keyIndex(info.keys, "pitch_min");
                idxPitchMax = keyIndex(info.keys, "pitch_max");
                idxDistMin = keyIndex(info.keys, "dist_min");
                idxDistMax = keyIndex(info.keys, "dist_max");
                idxMasterSlave = keyIndex(info.keys, "masterslave");
                idxVolumeFalloffCurve = keyIndex(info.keys, "volumefalloffcurve");
                idxSpeakerMap = keyIndex(info.keys, "speakermap");
                idxSubtitle = keyIndex(info.keys, "subtitle");
            }
            else
            {
                ++info.ignoredRows;
            }
            continue;
        }

        SoundAliasEntryInfo e;
        e.line = info.rowsRead;
        e.name = csvValue(cols, idxName);
        if (e.name.empty() || isCommentFirstColumn(e.name))
        {
            ++info.ignoredRows;
            continue;
        }
        e.sequence = csvValue(cols, idxSequence);
        e.file = csvValue(cols, idxFile);
        e.channel = csvValue(cols, idxChannel);
        e.type = csvValue(cols, idxType);
        e.loop = csvValue(cols, idxLoop);
        e.loadspec = csvValue(cols, idxLoadspec);
        e.platform = csvValue(cols, idxPlatform);
        if (!soundAliasPlatformAllowsPcInspect(e.platform))
        {
            ++info.platformExcludedRows;
            pushSample(info.platformExcludedSamples, e.name + "=" + e.platform);
            continue;
        }
        e.volumeModGroup = lowerAscii(trim(csvValue(cols, idxVolMod)));
        e.masterSlave = csvValue(cols, idxMasterSlave);
        e.volMin = parseSoundAliasFloatDefault(csvValue(cols, idxVolMin), 1.0f);
        e.volMax = parseSoundAliasFloatDefault(csvValue(cols, idxVolMax), e.volMin);
        e.pitchMin = parseSoundAliasFloatDefault(csvValue(cols, idxPitchMin), 1.0f);
        e.pitchMax = parseSoundAliasFloatDefault(csvValue(cols, idxPitchMax), e.pitchMin);
        e.distMin = parseSoundAliasFloatDefault(csvValue(cols, idxDistMin), 120.0f);
        e.distMax = parseSoundAliasFloatDefault(csvValue(cols, idxDistMax), 0.0f);
        e.hasVolumeMod = !e.volumeModGroup.empty();
        e.volumeMod = resolveSoundAliasVolumeMod(volumeModGroups, e.volumeModGroup, p, e.line);
        const std::string masterSlaveLower = lowerAscii(trim(e.masterSlave));
        e.master = masterSlaveLower == "master";
        e.slave = !masterSlaveLower.empty() && !e.master;
        e.slavePercentage = resolveSoundAliasSlavePercentage(e.masterSlave, p, e.line);
        finishSoundAliasEntryInfo(e, p);
        e.volumeFalloffCurve = csvValue(cols, idxVolumeFalloffCurve);
        e.speakerMap = csvValue(cols, idxSpeakerMap);
        e.subtitle = csvValue(cols, idxSubtitle);

        const std::string fileLower = lowerAscii(e.file);
        e.nullFile = e.file.empty() || fileLower == "null.wav";
        e.soundFilePresent = !e.nullFile && soundDataFileExists(root, e.file);

        uniqueAliases.insert(e.name);
        if (!e.nullFile)
            uniqueFiles.insert(e.file);
        pushSample(info.aliasSamples, e.name);
        if (e.nullFile)
            ++info.nullFileCount;
        else if (!e.soundFilePresent)
        {
            ++info.missingSoundFileCount;
            pushSample(info.missingSoundFileSamples, e.file);
        }
        if (e.hasVolumeMod)
        {
            ++info.volumeModEntryCount;
            uniqueVolumeModGroups.insert(e.volumeModGroup);
            pushSample(info.volumeModSamples, e.volumeModGroup);
        }
        if (e.master)
        {
            ++info.masterCount;
            pushSample(info.masterSlaveSamples, e.name + "=master");
        }
        if (e.slave)
        {
            ++info.slaveCount;
            pushSample(info.masterSlaveSamples, e.name + "=" + e.masterSlave);
        }
        if (!trim(e.volumeFalloffCurve).empty())
            ++info.volumeFalloffCurveRefCount;
        if (!trim(e.speakerMap).empty())
            ++info.speakerMapRefCount;

        const std::string typeLower = lowerAscii(e.type);
        if (typeLower == "streamed")
            ++info.streamedCount;
        else if (typeLower == "primed")
            ++info.primedCount;
        else
            ++info.loadedCount;

        if (lowerAscii(e.loop) == "looping")
            ++info.loopingCount;

        for (const auto& tok : splitWords(e.loadspec))
        {
            uniqueLoadspecTokens.insert(tok);
            pushSample(info.loadspecSamples, tok);
        }

        info.entries.push_back(std::move(e));
    }

    if (!haveHeader)
        throw std::runtime_error(p.string() + ": no sound alias header row containing name and file");

    info.uniqueAliasCount = static_cast<uint32_t>(uniqueAliases.size());
    info.uniqueSoundFileCount = static_cast<uint32_t>(uniqueFiles.size());
    info.uniqueLoadspecTokenCount = static_cast<uint32_t>(uniqueLoadspecTokens.size());
    info.uniqueVolumeModGroupCount = static_cast<uint32_t>(uniqueVolumeModGroups.size());
    return info;
}


SoundWavInfo readSoundWavInfo(const fs::path& root, const std::string& name)
{
    fs::path path = soundDataPath(root, name);
    if (path.empty())
    {
        path = root / "raw" / "sound" / fs::path(name);
        if (!fs::exists(path))
            throw std::runtime_error("sound WAV source file not found: " + name);
    }

    const auto bytes = readFile(path);
    SourceReader r(bytes, path);
    if (r.size() < 12)
        throw std::runtime_error(path.string() + ": WAV file too short");
    const auto riff = r.cstringAt(0, 4);
    if (riff != "RIFF")
        throw std::runtime_error(path.string() + ": missing RIFF header");
    r.seek(4);
    const uint32_t riffSize = r.u32();
    if (riffSize + 8u != r.size())
        throw std::runtime_error(path.string() + ": RIFF size does not match file size");
    const auto wave = r.cstringAt(8, 4);
    if (wave != "WAVE")
        throw std::runtime_error(path.string() + ": missing WAVE signature");

    SoundWavInfo info;
    info.sourcePath = path;
    info.sourceName = soundNameFromPath(root, path);
    info.riffSize = riffSize;
    info.fileBytes = bytes.size();

    r.seek(12);
    bool haveFmt = false;
    bool haveData = false;
    while (r.pos() + 8 <= r.size())
    {
        const size_t chunkStart = r.pos();
        const std::string id = r.cstringAt(chunkStart, 4);
        r.seek(chunkStart + 4);
        const uint32_t size = r.u32();
        const size_t payload = r.pos();
        if (payload + size > r.size())
            throw std::runtime_error(path.string() + ": WAV chunk overruns file: " + id);
        info.chunks.push_back({id, size});

        if (id == "fmt ")
        {
            if (size < 16)
                throw std::runtime_error(path.string() + ": fmt chunk is smaller than PCM header");
            info.audioFormat = r.u16();
            info.channelCount = r.u16();
            info.sampleRate = r.u32();
            info.byteRate = r.u32();
            info.blockAlign = r.u16();
            info.bitsPerSample = r.u16();
            haveFmt = true;
        }
        else if (id == "data")
        {
            info.dataBytes = size;
            info.dataOffset = static_cast<uint32_t>(payload);
            haveData = true;
        }

        r.seek(payload + size + (size & 1u));
    }

    if (!haveFmt)
        throw std::runtime_error(path.string() + ": missing fmt chunk");
    if (!haveData)
        throw std::runtime_error(path.string() + ": missing data chunk");
    if (info.audioFormat != 1)
        throw std::runtime_error(path.string() + ": unsupported non-PCM WAV format " + std::to_string(info.audioFormat));
    if (!info.channelCount || !info.sampleRate || !info.blockAlign || !info.bitsPerSample)
        throw std::runtime_error(path.string() + ": invalid zero-valued WAV format field");
    const uint32_t expectedBlockAlign = static_cast<uint32_t>(info.channelCount) * info.bitsPerSample / 8u;
    if (expectedBlockAlign != info.blockAlign)
        throw std::runtime_error(path.string() + ": blockAlign does not match channels*bitsPerSample");
    if (info.byteRate != info.sampleRate * info.blockAlign)
        throw std::runtime_error(path.string() + ": byteRate does not match sampleRate*blockAlign");
    if (info.dataBytes % info.blockAlign != 0)
        throw std::runtime_error(path.string() + ": data chunk is not block-aligned");
    info.frameCount = info.dataBytes / info.blockAlign;
    info.durationMs = static_cast<uint32_t>((static_cast<uint64_t>(info.frameCount) * 1000ull + info.sampleRate / 2u) / info.sampleRate);
    return info;
}

SoundWavCorpusInfo readSoundWavCorpusInfo(const fs::path& root)
{
    const fs::path dir = root / "raw" / "sound";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/sound does not exist under root: " + root.string());

    SoundWavCorpusInfo corpus;
    for (const auto& ent : fs::recursive_directory_iterator(dir))
    {
        if (!ent.is_regular_file() || lowerAscii(ent.path().extension().string()) != ".wav")
            continue;
        ++corpus.filesRead;
        try
        {
            const auto info = readSoundWavInfo(root, soundNameFromPath(root, ent.path()));
            corpus.dataBytes += info.dataBytes;
            corpus.frameCount += info.frameCount;
            ++corpus.sampleRateCounts[info.sampleRate];
            ++corpus.channelCounts[info.channelCount];
            ++corpus.bitsPerSampleCounts[info.bitsPerSample];
            ++corpus.formatCounts[info.audioFormat];
            pushSample(corpus.fileSamples, info.sourceName, 16);
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            std::cout << "FAIL " << ent.path().string() << ": " << e.what() << "\n";
        }
    }
    return corpus;
}

void printBspInfo(const fs::path& root, const std::string& relPath)
{
    const auto info = readBspInfo(root, relPath);
    std::cout << relPath << "\n";
    std::cout << "  ident: IBSP\n";
    std::cout << "  version: " << info.version << "\n";
    std::cout << "  chunks: " << info.chunkCount << "\n";
    std::cout << "  file bytes: " << info.fileSize << "\n";
    std::cout << "  typed counts:\n";
    std::cout << "    materials: " << info.materials.size() << "\n";
    std::cout << "    planes: " << info.planeCount << "\n";
    std::cout << "    brushes: " << info.brushCount << " sides=" << info.brushSideCount << " edges=" << info.brushEdgeCount << "\n";
    std::cout << "    draw: tris=" << info.drawTriangleCount << " verts=" << info.drawVertexCount << " indices=" << info.drawIndexCount << "\n";
    std::cout << "    unlayered draw: tris=" << info.unlayeredTriangleCount << " verts=" << info.unlayeredDrawVertexCount << " indices=" << info.unlayeredDrawIndexCount << "\n";
    std::cout << "    collision: verts=" << info.collisionVertexCount << " tris=" << info.collisionTriangleCount << " borders=" << info.collisionBorderCount << " partitions=" << info.collisionPartitionCount << " aabbs=" << info.collisionAabbCount << "\n";
    std::cout << "    world tree: cells=" << info.cellCount << " nodes=" << info.nodeCount << " leafs=" << info.leafCount << " leafBrushes=" << info.leafBrushCount << "\n";
    std::cout << "    models: " << info.modelCount << "\n";
    std::cout << "    primary lights: " << info.primaryLightCount << "\n";
    std::cout << "    reflection probes: " << info.reflectionProbeCount << "\n";
    std::cout << "    entity bytes: " << info.entityBytes << "\n";
    std::cout << "    path connection bytes: " << info.pathConnectionBytes << "\n";
    std::cout << "  lumps:\n";
    for (const auto& lump : info.lumps)
    {
        if (!lump.length)
            continue;
        std::cout << "    " << std::setw(2) << lump.type << ' ' << std::left << std::setw(24)
                  << bspLumpName(lump.type) << std::right << " offset " << std::setw(9) << lump.offset
                  << " bytes " << lump.length;
        const auto recIt = info.lumpRecordCounts.find(lump.type);
        if (recIt != info.lumpRecordCounts.end())
            std::cout << " records " << recIt->second;
        std::cout << "\n";
    }
    if (!info.materialSamples.empty())
    {
        std::cout << "  material samples:";
        for (const auto& m : info.materialSamples)
            std::cout << " [" << m << "]";
        std::cout << "\n";
    }
    if (!info.materials.empty())
    {
        std::cout << "  material flag samples:";
        const size_t limit = std::min<size_t>(info.materials.size(), 8u);
        for (size_t i = 0; i < limit; ++i)
        {
            const auto& m = info.materials[i];
            std::cout << " [" << m.name << " sf=0x" << std::hex << m.surfaceFlags
                      << " cf=0x" << m.contentFlags << std::dec << "]";
        }
        std::cout << "\n";
    }
}

void validateBsps(const fs::path& root)
{
    const auto corpus = readBspCorpusInfo(root);
    std::cout << "raw BSP files checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "total chunks: " << corpus.totalChunks << "\n";
    std::cout << "total material refs: " << corpus.totalMaterialRefs << "\n";
    std::cout << "unique material refs: " << corpus.uniqueMaterialRefs << "\n";
    std::cout << "total planes: " << corpus.totalPlanes << "\n";
    std::cout << "total brushes: " << corpus.totalBrushes << "\n";
    std::cout << "total brush sides: " << corpus.totalBrushSides << "\n";
    std::cout << "total draw verts: " << corpus.totalDrawVerts << "\n";
    std::cout << "total draw indices: " << corpus.totalDrawIndices << "\n";
    std::cout << "total draw triangles: " << corpus.totalDrawTriangles << "\n";
    std::cout << "total collision verts: " << corpus.totalCollisionVerts << "\n";
    std::cout << "total collision tris: " << corpus.totalCollisionTris << "\n";
    std::cout << "total collision aabbs: " << corpus.totalCollisionAabbs << "\n";
    std::cout << "total models: " << corpus.totalModels << "\n";
    std::cout << "total primary lights: " << corpus.totalPrimaryLights << "\n";
    std::cout << "total reflection probes: " << corpus.totalReflectionProbes << "\n";
    std::cout << "total entity bytes: " << corpus.totalEntityBytes << "\n";
    std::cout << "total path connection bytes: " << corpus.totalPathConnectionBytes << "\n";
    std::cout << "total BSP bytes: " << corpus.totalFileBytes << "\n";
    if (!corpus.bspSamples.empty())
    {
        std::cout << "bsp samples:";
        for (const auto& sample : corpus.bspSamples)
            std::cout << " [" << sample << "]";
        std::cout << "\n";
    }
    if (!corpus.materialSamples.empty())
    {
        std::cout << "material samples:";
        for (const auto& sample : corpus.materialSamples)
            std::cout << " [" << sample << "]";
        std::cout << "\n";
    }
    if (corpus.parseFailures)
        throw std::runtime_error("one or more BSP files failed validation");
}


void printMapEntsInfo(const fs::path& root, const std::string& relPath)
{
    const auto info = readMapEntsInfo(root, relPath);
    std::cout << relPath << "\n";
    std::cout << "  source entity bytes: " << info.originalBytes << "\n";
    std::cout << "  compiled MapEnts bytes: " << info.compiledBytes << "\n";
    std::cout << "  source entity blocks: " << info.originalEntityCount << "\n";
    std::cout << "  emitted entity blocks: " << info.emittedEntityCount << "\n";
    std::cout << "  stripped misc_model blocks: " << info.strippedMiscModelCount << "\n";
    if (!info.classnameSamples.empty())
    {
        std::cout << "  classname samples:";
        for (const auto& c : info.classnameSamples)
            std::cout << " [" << c << "]";
        std::cout << "\n";
    }
}

void printMapEntsFixtureCheck(const fs::path& root, const std::string& zone, const std::string& language)
{
    const auto check = verifyMapEntsAgainstFixture(root, zone, language);
    std::cout << zone << "\n";
    std::cout << "  bsp: " << check.bspPath << "\n";
    std::cout << "  compiled MapEnts bytes: " << check.compiledBytes << "\n";
    std::cout << "  fixture match: " << (check.matched ? "yes" : "no") << "\n";
    if (check.matched)
    {
        std::cout << "  fixture offset: " << check.fixtureOffset << "\n";
        std::cout << "  preceding length field: " << check.fixtureLengthField << "\n";
        if (check.fixtureLengthField != check.compiledBytes)
            throw std::runtime_error("MapEnts fixture match found, but preceding length field differs");
    }
    else
    {
        throw std::runtime_error("compiled MapEnts entity string not found in fixture fastfile");
    }
}


void printStateMapInfo(const fs::path& root, const std::string& name)
{
    const auto info = readStateMapSourceInfo(root, name);
    std::cout << "statemaps/" << info.sourceName << ".sm\n";
    std::cout << "  file bytes: " << info.fileBytes << "\n";
    std::cout << "  rule sets: " << info.ruleSetCount << "\n";
    std::cout << "  rules: " << info.totalRules << "\n";
    std::cout << "  conditional rules: " << info.conditionalRules << "\n";
    std::cout << "  passthrough rules: " << info.passthroughRules << "\n";
    const std::array<uint32_t, 2> defaultRef{{0x08128965u, 0x0000000cu}};
    const auto remapped = remapStateBitsForStateMap(info, 0, defaultRef);
    std::cout << "  sample remap 0x" << std::hex << defaultRef[0] << " 0x" << defaultRef[1]
              << " -> 0x" << remapped[0] << " 0x" << remapped[1] << std::dec << "\n";
    for (const auto& set : info.ruleSets)
    {
        std::cout << "  " << set.name << ": rules=" << set.rules.size();
        if (!set.rules.empty())
        {
            const auto& rule = set.rules.front();
            std::cout << " firstCondition=\"" << rule.conditionText << "\" firstValue=\"" << rule.valueText << "\"";
        }
        std::cout << "\n";
    }
}

void validateStateMaps(const fs::path& root)
{
    const auto info = readStateMapCorpusInfo(root);
    std::cout << "raw/statemaps checked: " << info.filesRead << ", failed: " << info.parseFailures << "\n";
    std::cout << "rule sets parsed: " << info.totalRuleSets << "\n";
    std::cout << "rules parsed: " << info.totalRules << "\n";
    std::cout << "conditional rules: " << info.conditionalRules << "\n";
    std::cout << "passthrough rules: " << info.passthroughRules << "\n";
    if (!info.stateMapSamples.empty())
    {
        std::cout << "statemap samples:";
        for (const auto& s : info.stateMapSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (!info.ruleSetSamples.empty())
    {
        std::cout << "rule set samples:";
        for (const auto& s : info.ruleSetSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    for (const auto& failure : info.failureSamples)
        std::cout << "FAIL " << failure << "\n";
    if (info.parseFailures)
        throw std::runtime_error("one or more raw statemaps failed validation");
}

void printMaterialInfo(const fs::path& root, const std::string& name)
{
    const auto info = readMaterialSourceInfo(root, name);
    std::cout << "materials/" << name << "\n";
    std::cout << "  file bytes: " << info.fileBytes << "\n";
    std::cout << "  material name: " << info.materialName << "\n";
    std::cout << "  ref image: " << (info.refImageName.empty() ? "<none>" : info.refImageName) << "\n";
    std::cout << "  techset: " << (info.techSetName.empty() ? "<none>" : info.techSetName) << "\n";
    std::cout << "  flags: game=" << static_cast<uint32_t>(info.gameFlags)
              << " sort=" << static_cast<uint32_t>(info.sortKey)
              << " tool=0x" << std::hex << info.toolFlags
              << " surface=0x" << info.surfaceFlags << std::dec << "\n";
    std::cout << "  atlas: " << static_cast<uint32_t>(info.textureAtlasRowCount)
              << "x" << static_cast<uint32_t>(info.textureAtlasColumnCount) << "\n";
    std::cout << "  state bits: 0x" << std::hex << info.refStateBits[0]
              << " 0x" << info.refStateBits[1] << std::dec << "\n";
    std::cout << "  textures: " << info.textureCount << " constants: " << info.constantCount << "\n";
    for (size_t i = 0; i < info.textures.size(); ++i)
    {
        const auto& tex = info.textures[i];
        std::cout << "    texture " << i << ": name=" << tex.name
                  << " sampler=" << static_cast<uint32_t>(tex.samplerState)
                  << " semantic=" << static_cast<uint32_t>(tex.semantic)
                  << " image=" << tex.imageName << "\n";
    }
}

void validateMaterials(const fs::path& root)
{
    const fs::path dir = root / "raw" / "materials";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/materials does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    std::set<std::string> techsets;
    std::set<std::string> images;
    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file())
            continue;
        ++checked;
        try
        {
            const auto info = readMaterialSourceInfo(root, ent.path().filename().string());
            if (!info.techSetName.empty())
                techsets.insert(info.techSetName);
            for (const auto& tex : info.textures)
                if (!tex.imageName.empty())
                    images.insert(tex.imageName);
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::cout << "FAIL " << ent.path().filename().string() << ": " << e.what() << "\n";
        }
    }
    std::cout << "raw/materials checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "unique techsets referenced: " << techsets.size() << "\n";
    std::cout << "unique images referenced: " << images.size() << "\n";
    if (failed)
        throw std::runtime_error("one or more raw materials failed validation");
}




void printTechniqueInfo(const fs::path& root, const std::string& name)
{
    const auto info = readTechniqueSourceInfo(root, name);
    std::cout << "raw technique " << info.sourceName << "\n";
    std::cout << "  source: " << info.sourcePath.string() << "\n";
    std::cout << "  file bytes: " << info.fileBytes << "\n";
    std::cout << "  passes: " << info.passCount << "\n";
    std::cout << "  stateMap: " << info.stateMapName << (info.stateMapPresent ? "" : " (missing)") << "\n";
    std::cout << "  vertexShader: " << info.vertexShaderModel << " " << info.vertexShaderName << "\n";
    std::cout << "  vertex shader cache: " << shaderProgramStatusLine(info.vertexShaderProgram) << "\n";
    std::cout << "  pixelShader: " << info.pixelShaderModel << " " << info.pixelShaderName << "\n";
    std::cout << "  pixel shader cache: " << shaderProgramStatusLine(info.pixelShaderProgram) << "\n";
    std::cout << "  vertex args: " << info.vertexArgAssignments << "\n";
    std::cout << "  pixel args: " << info.pixelArgAssignments << "\n";
    std::cout << "  sampler args: " << info.samplerArgAssignments << "\n";
    std::cout << "  material args: " << info.materialArgAssignments << "\n";
    std::cout << "  code args: " << info.codeArgAssignments << "\n";
    std::cout << "  literal args: " << info.literalArgAssignments << "\n";
    std::cout << "  resolved shader arg assignments: " << info.resolvedArgAssignments << "\n";
    std::cout << "  ignored shader arg assignments: " << info.ignoredArgAssignments << "\n";
    std::cout << "  unsupported shader arg assignments: " << info.unsupportedArgAssignments << "\n";
    std::cout << "  pass arg buckets: perPrim " << static_cast<unsigned>(info.perPrimArgCount)
              << ", perObj " << static_cast<unsigned>(info.perObjArgCount)
              << ", stable " << static_cast<unsigned>(info.stableArgCount)
              << ", customSamplerFlags 0x" << std::hex << static_cast<unsigned>(info.customSamplerFlags) << std::dec << "\n";
    std::cout << "  vertex decl assignments: " << info.vertexDeclAssignments << "\n";
    std::cout << "  vertex routing streams: " << info.vertexRouting.size()
              << (info.vertexDeclHasOptionalSource ? " (optional sources)" : "") << "\n";
    for (const auto& r : info.vertexRouting)
    {
        std::cout << "    source " << static_cast<unsigned>(r.source) << " -> resource "
                  << static_cast<unsigned>(r.resourceDest) << " (code." << r.sourceName
                  << " -> vertex." << r.destName << ")\n";
    }
    if (info.passes.size() > 1)
    {
        for (const auto& pass : info.passes)
        {
            std::cout << "  pass " << pass.passIndex << ": stateMap " << pass.stateMapName
                      << (pass.stateMapPresent ? "" : " (missing)") << "\n";
            std::cout << "    vertexShader: " << pass.vertexShaderModel << " " << pass.vertexShaderName << "\n";
            std::cout << "    vertex shader cache: " << shaderProgramStatusLine(pass.vertexShaderProgram) << "\n";
            std::cout << "    pixelShader: " << pass.pixelShaderModel << " " << pass.pixelShaderName << "\n";
            std::cout << "    pixel shader cache: " << shaderProgramStatusLine(pass.pixelShaderProgram) << "\n";
            std::cout << "    vertex args: " << pass.vertexArgAssignments << " pixel args: " << pass.pixelArgAssignments << "\n";
            std::cout << "    resolved shader arg assignments: " << pass.resolvedArgAssignments
                      << " ignored: " << pass.ignoredArgAssignments
                      << " unsupported: " << pass.unsupportedArgAssignments << "\n";
            std::cout << "    pass arg buckets: perPrim " << static_cast<unsigned>(pass.perPrimArgCount)
                      << ", perObj " << static_cast<unsigned>(pass.perObjArgCount)
                      << ", stable " << static_cast<unsigned>(pass.stableArgCount)
                      << ", customSamplerFlags 0x" << std::hex << static_cast<unsigned>(pass.customSamplerFlags) << std::dec << "\n";
            std::cout << "    vertex decl assignments: " << pass.vertexDeclAssignments << "\n";
            std::cout << "    vertex routing streams: " << pass.vertexRouting.size()
                      << (pass.vertexDeclHasOptionalSource ? " (optional sources)" : "") << "\n";
            for (const auto& r : pass.vertexRouting)
            {
                std::cout << "      source " << static_cast<unsigned>(r.source) << " -> resource "
                          << static_cast<unsigned>(r.resourceDest) << " (code." << r.sourceName
                          << " -> vertex." << r.destName << ")\n";
            }
        }
    }
}

void validateTechniques(const fs::path& root)
{
    const auto info = readTechniqueCorpusInfo(root);
    std::cout << "raw/techniques checked: " << info.filesRead << ", failed: " << info.parseFailures << "\n";
    std::cout << "missing statemaps: " << info.missingStateMaps << "\n";
    std::cout << "missing shader declarations: " << info.missingShaderDecls << "\n";
    std::cout << "unique statemaps: " << info.uniqueStateMaps << "\n";
    std::cout << "unique vertex shaders: " << info.uniqueVertexShaders << "\n";
    std::cout << "unique pixel shaders: " << info.uniquePixelShaders << "\n";
    std::cout << "technique passes: " << info.totalTechniquePasses << "\n";
    std::cout << "multi-pass techniques: " << info.multiPassTechniques << "\n";
    std::cout << "resolved vertex shader programs: " << info.resolvedVertexShaderPrograms << "\n";
    std::cout << "resolved pixel shader programs: " << info.resolvedPixelShaderPrograms << "\n";
    std::cout << "missing vertex shader programs: " << info.missingVertexShaderPrograms << "\n";
    std::cout << "missing pixel shader programs: " << info.missingPixelShaderPrograms << "\n";
    std::cout << "unique vertex shader programs: " << info.uniqueVertexShaderPrograms << "\n";
    std::cout << "unique pixel shader programs: " << info.uniquePixelShaderPrograms << "\n";
    std::cout << "vertex arg assignments: " << info.totalVertexArgAssignments << "\n";
    std::cout << "pixel arg assignments: " << info.totalPixelArgAssignments << "\n";
    std::cout << "vertex decl assignments: " << info.totalVertexDeclAssignments << "\n";
    std::cout << "resolved shader arg assignments: " << info.totalResolvedArgAssignments << "\n";
    std::cout << "ignored shader arg assignments: " << info.totalIgnoredArgAssignments << "\n";
    std::cout << "unsupported shader arg assignments: " << info.totalUnsupportedArgAssignments << "\n";
    std::cout << "material pass arg buckets: perPrim " << info.totalPerPrimArgs
              << ", perObj " << info.totalPerObjArgs
              << ", stable " << info.totalStableArgs
              << ", custom-sampler passes " << info.passesWithCustomSamplerFlags << "\n";
    std::cout << "unique vertex declarations: " << info.uniqueVertexDeclarations << "\n";
    std::cout << "vertex declarations with optional sources: " << info.optionalVertexDeclarations << "\n";
    if (!info.techniqueSamples.empty())
    {
        std::cout << "technique samples:";
        for (const auto& s : info.techniqueSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.stateMapSamples.empty())
    {
        std::cout << "statemap samples:";
        for (const auto& s : info.stateMapSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.vertexShaderSamples.empty())
    {
        std::cout << "vertex shader samples:";
        for (const auto& s : info.vertexShaderSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.pixelShaderSamples.empty())
    {
        std::cout << "pixel shader samples:";
        for (const auto& s : info.pixelShaderSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.vertexProgramSamples.empty())
    {
        std::cout << "vertex program samples:";
        for (const auto& s : info.vertexProgramSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.pixelProgramSamples.empty())
    {
        std::cout << "pixel program samples:";
        for (const auto& s : info.pixelProgramSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.missingProgramSamples.empty())
    {
        std::cout << "missing program samples:";
        for (const auto& s : info.missingProgramSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.failureSamples.empty())
    {
        std::cout << "failure samples:\n";
        for (const auto& s : info.failureSamples)
            std::cout << "  " << s << "\n";
    }
    if (info.parseFailures || info.missingStateMaps || info.missingShaderDecls)
        throw std::runtime_error("one or more raw techniques failed validation");
}

void printShaderBinInfo(const fs::path& root, const std::string& shaderType,
                        const std::string& declaredModel, const std::string& sourceName)
{
    const auto info = resolveShaderProgramInfo(root, shaderType, declaredModel, sourceName);
    std::cout << "shader cache lookup\n";
    std::cout << "  shader: " << info.shaderType << " " << info.declaredModel << " " << info.sourceName << "\n";
    std::cout << "  source name hash: " << shaderHashHex(info.sourceNameHash) << "\n";
    std::cout << "  shader_names present: " << (info.nameTablePresent ? "yes" : "no") << "\n";
    std::cout << "  shader_names entry: " << (info.nameTableEntryPresent ? "yes" : "no") << "\n";
    if (info.nameTableEntryPresent)
        std::cout << "  cache name hash: " << shaderHashHex(info.cacheNameHash) << "\n";
    if (!info.targetName.empty())
        std::cout << "  target: " << info.targetName << "\n";
    std::cout << "  bytecode present: " << (info.bytecodePresent ? "yes" : "no") << "\n";
    if (info.bytecodePresent)
    {
        std::cout << "  bytecode file: " << info.sourcePath.string() << "\n";
        std::cout << "  file bytes: " << info.fileBytes << "\n";
        std::cout << "  program bytes: " << info.programBytes << "\n";
        std::cout << "  program dwords: " << info.programDwords << "\n";
        std::cout << "  bytecode type: 0x" << std::hex << std::setw(4) << std::setfill('0') << info.bytecodeType
                  << std::dec << std::setfill(' ') << "\n";
        std::cout << "  bytecode version: " << static_cast<unsigned>(info.bytecodeMajor) << "."
                  << static_cast<unsigned>(info.bytecodeMinor) << "\n";
        std::cout << "  loadForRenderer: " << info.loadForRenderer << "\n";
        std::cout << "  uniform rows: " << info.uniforms.size() << "\n";
        if (!info.uniforms.empty())
        {
            std::cout << "  uniform samples:";
            const size_t sampleCount = std::min<size_t>(info.uniforms.size(), 8);
            for (size_t i = 0; i < sampleCount; ++i)
            {
                const auto& u = info.uniforms[i];
                const char* typeName = "float4";
                if (u.parameterType == 1)
                    typeName = "sampler2D";
                else if (u.parameterType == 2)
                    typeName = "sampler3D";
                else if (u.parameterType == 3)
                    typeName = "samplerCube";
                std::cout << " [" << u.name << ": set=" << u.registerSet
                          << " reg=" << u.registerIndex << "+" << u.parameterIndex
                          << " count=" << u.registerCount << " dest=" << u.resourceDest
                          << " type=" << typeName << (u.isTransposed ? " transposed" : "") << "]";
            }
            std::cout << "\n";
        }
    }
}

void validateShaderBin(const fs::path& root)
{
    const auto info = readShaderCacheCorpusInfo(root);
    std::cout << "raw/shader_bin bytecode files: " << info.bytecodeFiles << ", failed: " << info.parseFailures << "\n";
    std::cout << "shader_names vertex entries: " << info.vertexNameEntries << "\n";
    std::cout << "shader_names pixel entries: " << info.pixelNameEntries << "\n";
    std::cout << "vertex bytecode files: " << info.vertexBytecodeFiles << "\n";
    std::cout << "pixel bytecode files: " << info.pixelBytecodeFiles << "\n";
    std::cout << "unmatched bytecode files: " << info.unmatchedBytecodeFiles << "\n";
    std::cout << "technique vertex refs: " << info.techniqueVertexRefs << "\n";
    std::cout << "technique pixel refs: " << info.techniquePixelRefs << "\n";
    std::cout << "resolved technique vertex bytecode refs: " << info.resolvedVertexBytecodeRefs << "\n";
    std::cout << "resolved technique pixel bytecode refs: " << info.resolvedPixelBytecodeRefs << "\n";
    std::cout << "missing technique vertex name refs: " << info.missingVertexNameRefs << "\n";
    std::cout << "missing technique pixel name refs: " << info.missingPixelNameRefs << "\n";
    std::cout << "missing technique vertex bytecode refs: " << info.missingVertexBytecodeRefs << "\n";
    std::cout << "missing technique pixel bytecode refs: " << info.missingPixelBytecodeRefs << "\n";
    std::cout << "unique resolved vertex bytecode: " << info.uniqueResolvedVertexBytecode << "\n";
    std::cout << "unique resolved pixel bytecode: " << info.uniqueResolvedPixelBytecode << "\n";
    std::cout << "program bytes: " << info.totalProgramBytes << "\n";
    std::cout << "program dwords: " << info.totalProgramDwords << "\n";
    if (!info.targetCounts.empty())
    {
        std::cout << "target counts:";
        for (const auto& [target, count] : info.targetCounts)
            std::cout << ' ' << target << '=' << count;
        std::cout << "\n";
    }
    if (!info.bytecodeSamples.empty())
    {
        std::cout << "bytecode samples:";
        for (const auto& s : info.bytecodeSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.unmatchedBytecodeSamples.empty())
    {
        std::cout << "unmatched bytecode samples:";
        for (const auto& s : info.unmatchedBytecodeSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.missingNameSamples.empty())
    {
        std::cout << "missing name samples:";
        for (const auto& s : info.missingNameSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.missingBytecodeSamples.empty())
    {
        std::cout << "missing bytecode samples:";
        for (const auto& s : info.missingBytecodeSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.failureSamples.empty())
    {
        std::cout << "failure samples:\n";
        for (const auto& s : info.failureSamples)
            std::cout << "  " << s << "\n";
    }
    if (info.parseFailures)
        throw std::runtime_error("one or more raw shader_bin files failed validation");
}

void printTechsetInfo(const fs::path& root, const std::string& name)
{
    const auto info = readTechsetSourceInfo(root, name);
    std::cout << "raw techset " << info.sourceName << "\n";
    std::cout << "  source: " << info.sourcePath.string() << "\n";
    std::cout << "  file bytes: " << info.fileBytes << "\n";
    std::cout << "  populated slots: " << info.populatedSlotCount << "\n";
    std::cout << "  unique techniques: " << info.uniqueTechniqueCount << "\n";
    std::cout << "  aliased labels: " << info.aliasLabelCount << "\n";
    if (!info.missingTechniqueRefs.empty())
    {
        std::cout << "  missing technique files:";
        for (const auto& ref : info.missingTechniqueRefs)
            std::cout << ' ' << ref;
        std::cout << "\n";
    }
    for (const auto& entry : info.techniques)
    {
        std::cout << "    slot " << entry.slot << " " << entry.label << ": " << entry.techniqueName;
        if (!entry.techniqueFilePresent)
            std::cout << " (missing .tech)";
        if (entry.hasTechniqueInfo)
        {
            std::cout << " [stateMap=" << entry.technique.stateMapName
                      << ", vs=" << entry.technique.vertexShaderName
                      << ", ps=" << entry.technique.pixelShaderName
                      << ", pixelArgs=" << entry.technique.pixelArgAssignments
                      << ", vertexDecls=" << entry.technique.vertexDeclAssignments << "]";
        }
        std::cout << "\n";
    }
}

void validateTechsets(const fs::path& root)
{
    const auto info = readTechsetCorpusInfo(root);
    std::cout << "raw/techsets checked: " << info.filesRead << ", failed: " << info.parseFailures << "\n";
    std::cout << "technique refs: " << info.techniqueRefs << "\n";
    std::cout << "unique techniques referenced: " << info.uniqueTechniqueRefs << "\n";
    std::cout << "missing technique refs: " << info.missingTechniqueRefs << "\n";
    if (!info.techsetSamples.empty())
    {
        std::cout << "techset samples:";
        for (const auto& s : info.techsetSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.techniqueSamples.empty())
    {
        std::cout << "technique samples:";
        for (const auto& s : info.techniqueSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (!info.missingTechniqueSamples.empty())
    {
        std::cout << "missing technique samples:";
        for (const auto& s : info.missingTechniqueSamples)
            std::cout << ' ' << s;
        std::cout << "\n";
    }
    if (info.parseFailures || info.missingTechniqueRefs)
        throw std::runtime_error("one or more raw techsets failed validation");
}


void printFontInfo(const fs::path& root, const std::string& name, const std::string& language)
{
    const auto info = readFontSourceInfo(root, name, language);
    std::cout << "raw font " << info.fontName << "\n";
    std::cout << "  source: " << info.sourcePath.string() << "\n";
    std::cout << "  bytes: " << info.fileBytes << "\n";
    std::cout << "  pixelHeight: " << info.pixelHeight << "\n";
    std::cout << "  glyphCount: " << info.glyphCount << "\n";
    std::cout << "  glyph bytes: " << info.glyphBytes << "\n";
    std::cout << "  material: " << info.materialName << "\n";
    std::cout << "  glow material: " << info.glowMaterialName << "\n";
}

void validateFonts(const fs::path& root, const std::string& language)
{
    const auto corpus = readFontCorpusInfo(root, language);
    std::cout << "raw/fonts checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "  skipped non-font records: " << corpus.skippedNonFontRecords << "\n";
    std::cout << "  total glyphs: " << corpus.totalGlyphs << "\n";
    std::cout << "  unique materials: " << corpus.uniqueMaterials << "\n";
    if (!corpus.fontSamples.empty())
    {
        std::cout << "  font samples:";
        for (const auto& s : corpus.fontSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (!corpus.materialSamples.empty())
    {
        std::cout << "  material samples:";
        for (const auto& s : corpus.materialSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (corpus.parseFailures)
        throw std::runtime_error("one or more raw font files failed validation");
}

void printLightDefInfo(const fs::path& root, const std::string& name)
{
    const auto info = readLightDefSourceInfo(root, name);
    std::cout << "raw/lights/" << info.sourceName << "\n";
    std::cout << "  bytes: " << info.fileBytes << "\n";
    std::cout << "  samplerState: " << static_cast<uint32_t>(info.samplerState) << "\n";
    std::cout << "  attenuation image: " << info.imageName << "\n";
}

void validateLightDefs(const fs::path& root)
{
    const auto corpus = readLightDefCorpusInfo(root);
    std::cout << "raw/lights checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "  unique attenuation images: " << corpus.uniqueImages << "\n";
    if (!corpus.lightSamples.empty())
    {
        std::cout << "  light samples:";
        for (const auto& s : corpus.lightSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (!corpus.imageSamples.empty())
    {
        std::cout << "  image samples:";
        for (const auto& s : corpus.imageSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (corpus.parseFailures)
        throw std::runtime_error("one or more raw lightdef files failed validation");
}

void printPhysPresetInfo(const fs::path& root, const std::string& name)
{
    const auto info = readPhysPresetSourceInfo(root, name);
    std::cout << "raw/physic/" << info.sourceName << "\n";
    std::cout << "  bytes: " << info.fileBytes << "\n";
    std::cout << "  fields: " << info.fieldCount << "\n";
    std::cout << "  sndAliasPrefix: " << info.sndAliasPrefix << "\n";
    std::cout << "  mass: " << info.mass << "\n";
    std::cout << "  bounce: " << info.bounce << "\n";
    std::cout << "  friction: " << info.friction << "\n";
    std::cout << "  isFrictionInfinity: " << (info.isFrictionInfinity ? "yes" : "no") << "\n";
    std::cout << "  effective friction: " << info.effectiveFriction << "\n";
    std::cout << "  bulletForceScale: " << info.bulletForceScale << "\n";
    std::cout << "  explosiveForceScale: " << info.explosiveForceScale << "\n";
    std::cout << "  piecesSpreadFraction: " << info.piecesSpreadFraction << "\n";
    std::cout << "  piecesUpwardVelocity: " << info.piecesUpwardVelocity << "\n";
    std::cout << "  tempDefaultToCylinder: " << (info.tempDefaultToCylinder ? "yes" : "no") << "\n";
}

void validatePhysPresets(const fs::path& root)
{
    const auto corpus = readPhysPresetCorpusInfo(root);
    std::cout << "raw/physic checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "  unique sound alias prefixes: " << corpus.uniqueSoundAliasPrefixes << "\n";
    std::cout << "  infinite friction presets: " << corpus.infiniteFrictionCount << "\n";
    std::cout << "  cylinder default presets: " << corpus.cylinderDefaultCount << "\n";
    if (!corpus.presetSamples.empty())
    {
        std::cout << "  preset samples:";
        for (const auto& s : corpus.presetSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (!corpus.soundAliasPrefixSamples.empty())
    {
        std::cout << "  sound alias prefix samples:";
        for (const auto& s : corpus.soundAliasPrefixSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (corpus.parseFailures)
        throw std::runtime_error("one or more raw physic files failed to parse");
}


void printPhysCollmapInfo(const fs::path& root, const std::string& name)
{
    const auto info = readPhysCollmapSourceInfo(root, name);
    std::cout << "phys_collmaps/" << info.sourcePath.filename().string() << "\n";
    std::cout << "  bytes: " << info.fileBytes << "\n";
    std::cout << "  explicit geoms: " << info.geoms.size() << "\n";
    std::cout << "  boxes: " << info.explicitBoxCount << "\n";
    std::cout << "  cylinders: " << info.explicitCylinderCount << "\n";
    std::cout << "  brush-like geoms: " << info.brushLikeCount << "\n";
    for (size_t i = 0; i < info.geoms.size() && i < 8; ++i)
    {
        const auto& g = info.geoms[i];
        std::cout << "    geom " << i << ": type=" << g.type
                  << " offset=" << g.offset[0] << "," << g.offset[1] << "," << g.offset[2]
                  << " half=" << g.halfLengths[0] << "," << g.halfLengths[1] << "," << g.halfLengths[2] << "\n";
    }
    for (size_t i = 0; i < info.brushes.size() && i < 8; ++i)
    {
        const auto& b = info.brushes[i];
        std::cout << "    brush " << i << ": planes=" << b.planes.size()
                  << " mins=" << b.mins[0] << "," << b.mins[1] << "," << b.mins[2]
                  << " maxs=" << b.maxs[0] << "," << b.maxs[1] << "," << b.maxs[2] << "\n";
    }
}

void validatePhysCollmaps(const fs::path& root)
{
    const auto corpus = readPhysCollmapCorpusInfo(root);
    std::cout << "raw/phys_collmaps checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "  files with explicit geoms: " << corpus.filesWithExplicitGeoms << "\n";
    std::cout << "  explicit geoms: " << corpus.totalExplicitGeoms << "\n";
    std::cout << "  boxes: " << corpus.totalBoxes << "\n";
    std::cout << "  cylinders: " << corpus.totalCylinders << "\n";
    std::cout << "  brush-like geoms: " << corpus.brushLikeGeoms << "\n";
    if (!corpus.collmapSamples.empty())
    {
        std::cout << "  collmap samples:";
        for (const auto& s : corpus.collmapSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (corpus.parseFailures)
        throw std::runtime_error("one or more raw phys_collmaps failed to parse");
}

void printXModelInfo(const fs::path& root, const std::string& name)
{
    const auto info = readXModelSourceInfo(root, name);
    std::cout << "xmodel/" << name << "\n";
    std::cout << "  version: " << info.version << "\n";
    std::cout << "  flags: " << static_cast<uint32_t>(info.flags) << "\n";
    printFloat3("mins", info.mins);
    printFloat3("maxs", info.maxs);
    std::cout << "  physics preset: " << (info.physicsPreset.empty() ? "<none>" : info.physicsPreset) << "\n";
    if (info.physCollmapFilePresent)
    {
        std::cout << "  phys collmap: " << info.physCollmap.sourcePath.filename().string()
                  << " explicit=" << info.physCollmap.geoms.size()
                  << " boxes=" << info.physCollmap.explicitBoxCount
                  << " cylinders=" << info.physCollmap.explicitCylinderCount
                  << " brush-like=" << info.physCollmap.brushLikeCount << "\n";
    }
    else
    {
        std::cout << "  phys collmap: missing\n";
    }
    std::cout << "  collision lod: " << info.collisionLod << "\n";
    uint32_t totalCollTris = 0;
    for (const auto& c : info.collisionSurfaces)
        totalCollTris += c.triangleCount;
    std::cout << "  collision surfaces: " << info.collisionSurfaceCount << "\n";
    std::cout << "  collision tris: " << totalCollTris << "\n";
    for (size_t i = 0; i < info.collisionSurfaces.size(); ++i)
    {
        const auto& c = info.collisionSurfaces[i];
        std::cout << "    coll " << i << ": tris=" << c.triangleCount << " bone=" << c.boneIndex
                  << " contents=0x" << std::hex << c.contents << " surf=0x" << c.surfaceFlags << std::dec
                  << " mins=" << c.mins[0] << "," << c.mins[1] << "," << c.mins[2]
                  << " maxs=" << c.maxs[0] << "," << c.maxs[1] << "," << c.maxs[2] << "\n";
    }
    for (size_t i = 0; i < info.lods.size(); ++i)
    {
        const auto& lod = info.lods[i];
        if (lod.file.empty())
            continue;
        std::cout << "  lod " << i << ": file=" << lod.file << " dist=" << lod.dist
                  << " surfaces=" << lod.surfaceCount
                  << " xmodelsurfs=" << (lod.surfacesFilePresent ? "present" : "missing") << "\n";
        if (lod.surfacesParsed)
        {
            uint32_t treeCount = 0;
            uint32_t nodeCount = 0;
            uint32_t leafCount = 0;
            for (const auto& surface : lod.surfaces)
            {
                for (const auto& rigidList : surface.rigidLists)
                {
                    if (!rigidList.collisionTree.present)
                        continue;
                    ++treeCount;
                    nodeCount += static_cast<uint32_t>(rigidList.collisionTree.nodes.size());
                    leafCount += static_cast<uint32_t>(rigidList.collisionTree.leafTriangleBeginIndices.size());
                }
            }
            std::cout << "    xsurface collision trees=" << treeCount
                      << " nodes=" << nodeCount
                      << " leafs=" << leafCount << "\n";
        }
        if (!lod.materialNames.empty())
        {
            std::cout << "    materials:";
            for (const auto& m : lod.materialNames)
                std::cout << " [" << m << "]";
            std::cout << "\n";
        }
    }
    if (info.partsFilePresent)
    {
        std::cout << "  parts: bones=" << info.parts.totalBones << " roots=" << info.parts.rootBones
                  << " children=" << info.parts.childBones << " useBones=" << (info.parts.useBones ? 1 : 0) << "\n";
        if (!info.parts.boneSamples.empty())
        {
            std::cout << "    bone samples:";
            for (const auto& b : info.parts.boneSamples)
                std::cout << " [" << b << "]";
            std::cout << "\n";
        }
    }
    else
    {
        std::cout << "  parts: missing\n";
    }
    std::cout << "  consumed bytes: " << info.consumedBytes << "/" << info.fileBytes << "\n";
}

void validateXModels(const fs::path& root)
{
    const auto corpus = readXModelCorpusInfo(root);
    std::cout << "raw/xmodel checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "  models with physics presets: " << corpus.modelsWithPhysicsPreset << "\n";
    std::cout << "  unique physics presets: " << corpus.uniquePhysicsPresets << "\n";
    std::cout << "  models with phys collmaps: " << corpus.modelsWithPhysCollmap << "\n";
    std::cout << "  phys collmap explicit geoms: " << corpus.physCollmapExplicitGeoms << "\n";
    std::cout << "  phys collmap brush-like geoms: " << corpus.physCollmapBrushLikeGeoms << "\n";
    std::cout << "  models with collision: " << corpus.modelsWithCollision << "\n";
    std::cout << "  collision surfaces: " << corpus.collisionSurfaces << "\n";
    std::cout << "  collision tris: " << corpus.collisionTriangles << "\n";
    std::cout << "  models with xmodelparts: " << corpus.modelsWithXModelParts << "\n";
    std::cout << "  models with xmodelsurfs: " << corpus.modelsWithXModelSurfs << "\n";
    if (!corpus.modelSamples.empty())
    {
        std::cout << "  model samples:";
        for (const auto& s : corpus.modelSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (!corpus.physicsPresetSamples.empty())
    {
        std::cout << "  physics preset samples:";
        for (const auto& s : corpus.physicsPresetSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (corpus.parseFailures)
        throw std::runtime_error("one or more raw xmodel files failed to parse");
}

void printXModelPartsInfo(const fs::path& root, const std::string& name)
{
    const auto info = readXModelPartInfo(root, name);
    std::cout << "xmodelparts/" << name << "\n";
    std::cout << "  version: " << info.version << "\n";
    std::cout << "  bones: " << info.totalBones << "\n";
    std::cout << "  root bones: " << info.rootBones << "\n";
    std::cout << "  child bones: " << info.childBones << "\n";
    std::cout << "  useBones: " << (info.useBones ? 1 : 0) << "\n";
    if (!info.boneSamples.empty())
    {
        std::cout << "  bone samples:";
        for (const auto& b : info.boneSamples)
            std::cout << " [" << b << "]";
        std::cout << "\n";
    }
}

void printXModelSurfsInfo(const fs::path& root, const std::string& name)
{
    const auto info = readXModelSurfsInfo(root, name);
    std::cout << "xmodelsurfs/" << name << "\n";
    std::cout << "  version: " << info.version << "\n";
    std::cout << "  surfaces: " << info.surfaceCount << "\n";
    for (size_t i = 0; i < info.surfaces.size(); ++i)
    {
        const auto& s = info.surfaces[i];
        uint32_t collisionTreeCount = 0;
        uint32_t collisionNodeCount = 0;
        uint32_t collisionLeafCount = 0;
        for (const auto& rl : s.rigidLists)
        {
            if (!rl.collisionTree.present)
                continue;
            ++collisionTreeCount;
            collisionNodeCount += static_cast<uint32_t>(rl.collisionTree.nodes.size());
            collisionLeafCount += static_cast<uint32_t>(rl.collisionTree.leafTriangleBeginIndices.size());
        }
        std::cout << "    surface " << i << ": verts=" << s.vertexCount << " tris=" << s.triangleCount
                  << " tile=" << static_cast<uint32_t>(s.tileMode)
                  << " rigidLists=" << s.rigidListCount << " rigidVerts=" << s.rigidVertexCount
                  << " blends=" << s.blendCount << " deformed=" << (s.deformed ? 1 : 0)
                  << " collisionTrees=" << collisionTreeCount
                  << " treeNodes=" << collisionNodeCount
                  << " treeLeafs=" << collisionLeafCount
                  << " packedVerts=" << s.packedVerts.size()
                  << " vertsBlend=" << s.vertsBlend.size() << "\n";
    }
    std::cout << "  consumed bytes: " << info.consumedBytes << "/" << info.fileBytes << "\n";
}


void validateXModelSurfs(const fs::path& root)
{
    const fs::path dir = root / "raw" / "xmodelsurfs";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/xmodelsurfs does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t surfaces = 0;
    uint64_t verts = 0;
    uint64_t tris = 0;
    uint64_t rigidLists = 0;
    uint64_t deformedSurfaces = 0;
    uint64_t collisionTrees = 0;
    uint64_t collisionTreeNodes = 0;
    uint64_t collisionTreeLeafs = 0;
    uint64_t packedVertexBytes = 0;
    uint64_t vertsBlendBytes = 0;

    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir))
    {
        if (fs::is_regular_file(entry.path()))
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    for (const auto& path : files)
    {
        const std::string name = path.filename().string();
        try
        {
            const auto info = readXModelSurfsInfo(root, name);
            ++checked;
            surfaces += info.surfaceCount;
            for (const auto& surface : info.surfaces)
            {
                verts += surface.vertexCount;
                tris += surface.triangleCount;
                rigidLists += surface.rigidListCount;
                for (const auto& rl : surface.rigidLists)
                {
                    if (!rl.collisionTree.present)
                        continue;
                    ++collisionTrees;
                    collisionTreeNodes += rl.collisionTree.nodes.size();
                    collisionTreeLeafs += rl.collisionTree.leafTriangleBeginIndices.size();
                }
                packedVertexBytes += surface.packedVerts.size();
                vertsBlendBytes += surface.vertsBlend.size();
                if (surface.deformed)
                    ++deformedSurfaces;
            }
        }
        catch (const std::exception&)
        {
            ++checked;
            ++failed;
        }
    }

    std::cout << "raw/xmodelsurfs checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "total surfaces: " << surfaces << "\n";
    std::cout << "total verts: " << verts << "\n";
    std::cout << "total tris: " << tris << "\n";
    std::cout << "rigid lists: " << rigidLists << "\n";
    std::cout << "deformed surfaces: " << deformedSurfaces << "\n";
    std::cout << "collision trees: " << collisionTrees << "\n";
    std::cout << "collision tree nodes: " << collisionTreeNodes << "\n";
    std::cout << "collision tree leafs: " << collisionTreeLeafs << "\n";
    std::cout << "packed vertex bytes: " << packedVertexBytes << "\n";
    std::cout << "vertsBlend bytes: " << vertsBlendBytes << "\n";
}

void printXModelPiecesInfo(const fs::path& root, const std::string& name)
{
    const auto info = readXModelPiecesInfo(root, name);
    std::cout << "xmodelpieces/" << name << "\n";
    std::cout << "  version: " << info.version << "\n";
    std::cout << "  pieces: " << info.pieceCount << "\n";
    if (!info.modelSamples.empty())
    {
        std::cout << "  model samples:";
        for (const auto& m : info.modelSamples)
            std::cout << " [" << m << "]";
        std::cout << "\n";
    }
    std::cout << "  missing model refs: " << info.missingModelRefs.size() << "\n";
    if (!info.pieces.empty())
    {
        const auto& p0 = info.pieces.front();
        std::cout << "  first offset: " << p0.offset[0] << ' ' << p0.offset[1] << ' ' << p0.offset[2] << "\n";
    }
    std::cout << "  consumed bytes: " << info.consumedBytes << "/" << info.fileBytes << "\n";
}

void validateXModelPieces(const fs::path& root)
{
    const fs::path dir = root / "raw" / "xmodelpieces";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/xmodelpieces does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t pieces = 0;
    std::set<std::string> uniqueModels;
    std::set<std::string> missingModels;
    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file())
            continue;
        ++checked;
        try
        {
            const auto info = readXModelPiecesInfo(root, ent.path().filename().string());
            pieces += info.pieceCount;
            for (const auto& p : info.pieces)
                uniqueModels.insert(p.modelName);
            missingModels.insert(info.missingModelRefs.begin(), info.missingModelRefs.end());
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::cout << "FAIL " << ent.path().filename().string() << ": " << e.what() << "\n";
        }
    }
    std::cout << "raw/xmodelpieces checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "total pieces: " << pieces << "\n";
    std::cout << "unique model refs: " << uniqueModels.size() << "\n";
    std::cout << "missing model refs: " << missingModels.size() << "\n";
    if (failed)
        throw std::runtime_error("one or more raw xmodelpieces files failed validation");
}


void printXAnimInfo(const fs::path& root, const std::string& name)
{
    const auto info = readXAnimSourceInfo(root, name);
    std::cout << "xanim/" << name << "\n";
    std::cout << "  version: " << info.version << "\n";
    std::cout << "  frames: disk=" << info.numFramesOnDisk << " runtime=" << info.numFrames << "\n";
    std::cout << "  bones: " << info.numBones << "\n";
    std::cout << "  flags: 0x" << std::hex << static_cast<uint32_t>(info.partFlags) << std::dec
              << " loop=" << (info.loop ? 1 : 0) << " delta=" << (info.delta ? 1 : 0) << "\n";
    std::cout << "  assetType: " << static_cast<uint32_t>(info.assetType)
              << " framerate=" << info.framerate << "\n";
    std::cout << "  tracks: quat=" << info.quatTracks << " trans=" << info.transTracks
              << " deltaQuat=" << (info.deltaQuat ? 1 : 0)
              << " deltaTrans=" << (info.deltaTrans ? 1 : 0) << "\n";
    std::cout << "  quat flags: simpleBones=" << info.simpleQuatBones
              << " flippedBones=" << info.flipQuatBones << "\n";
    std::cout << "  note tracks: " << static_cast<uint32_t>(info.noteTrackCount) << "\n";
    if (!info.boneSamples.empty())
    {
        std::cout << "  bone samples:";
        for (const auto& b : info.boneSamples)
            std::cout << " [" << b << "]";
        std::cout << "\n";
    }
    if (!info.noteSamples.empty())
    {
        std::cout << "  note samples:";
        for (const auto& n : info.noteSamples)
            std::cout << " [" << n << "]";
        std::cout << "\n";
    }
    std::cout << "  consumed bytes: " << info.consumedBytes << "/" << info.fileBytes << "\n";
}

void validateXAnims(const fs::path& root)
{
    const fs::path dir = root / "raw" / "xanim";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/xanim does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t bones = 0;
    uint64_t quatTracks = 0;
    uint64_t transTracks = 0;
    uint64_t noteTracks = 0;
    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file())
            continue;
        ++checked;
        try
        {
            const auto info = readXAnimSourceInfo(root, xanimPathName(ent.path()));
            bones += info.numBones;
            quatTracks += info.quatTracks + (info.deltaQuat ? 1u : 0u);
            transTracks += info.transTracks + (info.deltaTrans ? 1u : 0u);
            noteTracks += info.noteTrackCount;
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::cout << "FAIL " << ent.path().filename().string() << ": " << e.what() << "\n";
        }
    }
    std::cout << "raw/xanim checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "total bones referenced: " << bones << "\n";
    std::cout << "total quat tracks: " << quatTracks << "\n";
    std::cout << "total trans tracks: " << transTracks << "\n";
    std::cout << "total note tracks: " << noteTracks << "\n";
    if (failed)
        throw std::runtime_error("one or more raw xanims failed validation");
}


void printSoundAliasInfo(const fs::path& root, const std::string& name)
{
    const auto info = readSoundAliasFileInfo(root, name);
    std::cout << "soundaliases/" << info.sourcePath.filename().string() << "\n";
    std::cout << "  rows read: " << info.rowsRead << "\n";
    std::cout << "  entries: " << info.entries.size() << "\n";
    std::cout << "  unique aliases: " << info.uniqueAliasCount << "\n";
    std::cout << "  unique sound files: " << info.uniqueSoundFileCount << "\n";
    std::cout << "  type counts: loaded=" << info.loadedCount
              << " streamed=" << info.streamedCount
              << " primed=" << info.primedCount << "\n";
    std::cout << "  looping entries: " << info.loopingCount << "\n";
    std::cout << "  null file entries: " << info.nullFileCount << "\n";
    std::cout << "  missing sound files: " << info.missingSoundFileCount << "\n";
    std::cout << "  platform-excluded rows: " << info.platformExcludedRows << "\n";
    std::cout << "  volume-mod entries: " << info.volumeModEntryCount
              << " groups=" << info.uniqueVolumeModGroupCount << "\n";
    std::cout << "  master/slave entries: master=" << info.masterCount
              << " slave=" << info.slaveCount << "\n";
    std::cout << "  inline curve/map refs: curves=" << info.volumeFalloffCurveRefCount
              << " speakerMaps=" << info.speakerMapRefCount << "\n";
    std::cout << "  loadspec tokens: " << info.uniqueLoadspecTokenCount << "\n";
    if (!info.aliasSamples.empty())
    {
        std::cout << "  alias samples:";
        for (const auto& a : info.aliasSamples)
            std::cout << " [" << a << "]";
        std::cout << "\n";
    }
    if (!info.loadspecSamples.empty())
    {
        std::cout << "  loadspec samples:";
        for (const auto& a : info.loadspecSamples)
            std::cout << " [" << a << "]";
        std::cout << "\n";
    }
    if (!info.platformExcludedSamples.empty())
    {
        std::cout << "  platform-excluded samples:";
        for (const auto& a : info.platformExcludedSamples)
            std::cout << " [" << a << "]";
        std::cout << "\n";
    }
    if (!info.volumeModSamples.empty())
    {
        std::cout << "  volume-mod samples:";
        for (const auto& a : info.volumeModSamples)
            std::cout << " [" << a << "]";
        std::cout << "\n";
    }
    if (!info.masterSlaveSamples.empty())
    {
        std::cout << "  master/slave samples:";
        for (const auto& a : info.masterSlaveSamples)
            std::cout << " [" << a << "]";
        std::cout << "\n";
    }
    if (!info.missingSoundFileSamples.empty())
    {
        std::cout << "  missing sound samples:";
        for (const auto& a : info.missingSoundFileSamples)
            std::cout << " [" << a << "]";
        std::cout << "\n";
    }
}

void validateSoundAliases(const fs::path& root)
{
    const fs::path dir = root / "raw" / "soundaliases";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/soundaliases does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t entries = 0;
    uint64_t loaded = 0;
    uint64_t streamed = 0;
    uint64_t primed = 0;
    uint64_t missing = 0;
    uint64_t platformExcluded = 0;
    uint64_t volumeMods = 0;
    uint64_t masters = 0;
    uint64_t slaves = 0;
    uint64_t curveRefs = 0;
    uint64_t speakerMapRefs = 0;
    std::set<std::string> aliases;
    std::set<std::string> files;
    std::set<std::string> loadspecTokens;

    for (const auto& ent : fs::directory_iterator(dir))
    {
        if (!ent.is_regular_file() || ent.path().extension() != ".csv")
            continue;
        ++checked;
        try
        {
            const auto info = readSoundAliasFileInfo(root, ent.path().filename().string());
            entries += info.entries.size();
            loaded += info.loadedCount;
            streamed += info.streamedCount;
            primed += info.primedCount;
            missing += info.missingSoundFileCount;
            platformExcluded += info.platformExcludedRows;
            volumeMods += info.volumeModEntryCount;
            masters += info.masterCount;
            slaves += info.slaveCount;
            curveRefs += info.volumeFalloffCurveRefCount;
            speakerMapRefs += info.speakerMapRefCount;
            for (const auto& e : info.entries)
            {
                aliases.insert(e.name);
                if (!e.nullFile)
                    files.insert(e.file);
                for (const auto& tok : splitWords(e.loadspec))
                    loadspecTokens.insert(tok);
            }
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::cout << "FAIL " << ent.path().filename().string() << ": " << e.what() << "\n";
        }
    }

    std::cout << "raw/soundaliases checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "total alias entries: " << entries << "\n";
    std::cout << "unique aliases: " << aliases.size() << "\n";
    std::cout << "unique sound files referenced: " << files.size() << "\n";
    std::cout << "unique loadspec tokens: " << loadspecTokens.size() << "\n";
    std::cout << "type totals: loaded=" << loaded << " streamed=" << streamed << " primed=" << primed << "\n";
    std::cout << "volume-mod entries: " << volumeMods << "\n";
    std::cout << "master/slave totals: master=" << masters << " slave=" << slaves << "\n";
    std::cout << "inline curve/map refs: curves=" << curveRefs << " speakerMaps=" << speakerMapRefs << "\n";
    std::cout << "platform-excluded rows: " << platformExcluded << "\n";
    std::cout << "missing referenced sound files: " << missing << "\n";
    if (failed)
        throw std::runtime_error("one or more sound alias CSVs failed validation");
}



void printSoundWavInfo(const fs::path& root, const std::string& name)
{
    const auto info = readSoundWavInfo(root, name);
    std::cout << "sound/" << info.sourceName << "\n";
    std::cout << "  file bytes: " << info.fileBytes << "\n";
    std::cout << "  riff size: " << info.riffSize << "\n";
    std::cout << "  format: " << info.audioFormat << "\n";
    std::cout << "  channels: " << info.channelCount << "\n";
    std::cout << "  sample rate: " << info.sampleRate << "\n";
    std::cout << "  byte rate: " << info.byteRate << "\n";
    std::cout << "  block align: " << info.blockAlign << "\n";
    std::cout << "  bits per sample: " << info.bitsPerSample << "\n";
    std::cout << "  data bytes: " << info.dataBytes << "\n";
    std::cout << "  frames: " << info.frameCount << "\n";
    std::cout << "  duration ms: " << info.durationMs << "\n";
    if (!info.chunks.empty())
    {
        std::cout << "  chunks:";
        for (const auto& c : info.chunks)
            std::cout << " [" << c.id << ":" << c.size << "]";
        std::cout << "\n";
    }
}

void validateSoundWavs(const fs::path& root)
{
    const auto corpus = readSoundWavCorpusInfo(root);
    std::cout << "raw/sound WAV files checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "total data bytes: " << corpus.dataBytes << "\n";
    std::cout << "total PCM frames: " << corpus.frameCount << "\n";
    std::cout << "formats:";
    for (const auto& [fmt, count] : corpus.formatCounts)
        std::cout << " [" << fmt << ":" << count << "]";
    std::cout << "\n";
    std::cout << "channels:";
    for (const auto& [channels, count] : corpus.channelCounts)
        std::cout << " [" << channels << ":" << count << "]";
    std::cout << "\n";
    std::cout << "sample rates:";
    for (const auto& [rate, count] : corpus.sampleRateCounts)
        std::cout << " [" << rate << ":" << count << "]";
    std::cout << "\n";
    std::cout << "bits per sample:";
    for (const auto& [bits, count] : corpus.bitsPerSampleCounts)
        std::cout << " [" << bits << ":" << count << "]";
    std::cout << "\n";
    if (!corpus.fileSamples.empty())
    {
        std::cout << "sound samples:";
        for (const auto& s : corpus.fileSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (corpus.parseFailures)
        throw std::runtime_error("one or more raw sound WAV files failed validation");
}



namespace
{

enum class FxTokKind
{
    Word,
    String,
    LBrace,
    RBrace,
    Semicolon
};

struct FxToken
{
    FxTokKind kind{};
    std::string text;
    uint32_t line{};
};

bool fxIsWordChar(unsigned char c)
{
    return !std::isspace(c) && c != '{' && c != '}' && c != ';' && c != '"';
}

std::vector<FxToken> tokenizeFxText(const std::string& text, const fs::path& path)
{
    std::vector<FxToken> out;
    uint32_t line = 1;
    for (size_t i = 0; i < text.size();)
    {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\r' || c == '\t' || c == ' ')
        {
            ++i;
            continue;
        }
        if (c == '\n')
        {
            ++line;
            ++i;
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/')
        {
            while (i < text.size() && text[i] != '\n')
                ++i;
            continue;
        }
        if (c == '#')
        {
            while (i < text.size() && text[i] != '\n')
                ++i;
            continue;
        }
        if (c == '{' || c == '}' || c == ';')
        {
            out.push_back({c == '{' ? FxTokKind::LBrace : (c == '}' ? FxTokKind::RBrace : FxTokKind::Semicolon),
                           std::string(1, static_cast<char>(c)), line});
            ++i;
            continue;
        }
        if (c == '"')
        {
            const uint32_t startLine = line;
            ++i;
            std::string s;
            bool closed = false;
            while (i < text.size())
            {
                char ch = text[i++];
                if (ch == '"')
                {
                    closed = true;
                    break;
                }
                if (ch == '\\' && i < text.size())
                {
                    s.push_back(text[i++]);
                    continue;
                }
                if (ch == '\n')
                    ++line;
                s.push_back(ch);
            }
            if (!closed)
                throw std::runtime_error(path.string() + ": unterminated quoted string in FX source");
            out.push_back({FxTokKind::String, s, startLine});
            continue;
        }

        const size_t start = i;
        const uint32_t startLine = line;
        while (i < text.size() && fxIsWordChar(static_cast<unsigned char>(text[i])))
            ++i;
        out.push_back({FxTokKind::Word, text.substr(start, i - start), startLine});
    }
    return out;
}

bool fxTokenIsValue(const FxToken& t)
{
    return t.kind == FxTokKind::Word || t.kind == FxTokKind::String;
}

bool fxIsMaterialBlockKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    return k == "billboardsprite" || k == "orientedsprite" || k == "tail" ||
           k == "trail" || k == "decal" || k == "cloud";
}

bool fxIsModelBlockKey(const std::string& key)
{
    return lowerAscii(key) == "model";
}

bool fxIsRunnerBlockKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    return k == "runner" || k == "effect";
}

bool fxIsSoundBlockKey(const std::string& key)
{
    return lowerAscii(key) == "sound";
}


fs::path fxSourcePath(const fs::path& root, std::string name)
{
    fs::path p = root / "raw" / "fx" / fs::path(name);
    if (!fs::exists(p) && p.extension().empty())
        p += ".efx";
    return p;
}

std::string fxNameFromPath(const fs::path& root, const fs::path& path)
{
    const fs::path base = root / "raw" / "fx";
    std::error_code ec;
    fs::path rel = fs::relative(path, base, ec);
    if (ec)
        rel = path.filename();
    rel.replace_extension();
    return rel.generic_string();
}


std::string stripAssetExtension(std::string path)
{
    const auto slash = path.find_last_of("/\\");
    const auto dot = path.find_last_of('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
        path.erase(dot);
    return path;
}

void pushUniqueString(std::vector<std::string>& values, const std::string& value)
{
    if (value.empty())
        return;
    if (std::find(values.begin(), values.end(), value) == values.end())
        values.push_back(value);
}

void pushFxSample(std::vector<std::string>& samples, const std::string& value, size_t limit = 12)
{
    if (value.empty() || samples.size() >= limit)
        return;
    if (std::find(samples.begin(), samples.end(), value) == samples.end())
        samples.push_back(value);
}


float fxParseFloatToken(const FxToken& t)
{
    if (!fxTokenIsValue(t))
        throw std::runtime_error("expected FX numeric token");
    char* end = nullptr;
    const double v = std::strtod(t.text.c_str(), &end);
    if (!end || *end != '\0')
        throw std::runtime_error("bad FX float token: " + t.text);
    return static_cast<float>(v);
}

int32_t fxParseIntToken(const FxToken& t)
{
    if (!fxTokenIsValue(t))
        throw std::runtime_error("expected FX integer token");
    char* end = nullptr;
    const long v = std::strtol(t.text.c_str(), &end, 10);
    if (!end || *end != '\0')
        throw std::runtime_error("bad FX integer token: " + t.text);
    return static_cast<int32_t>(v);
}

bool fxTryFloatRange(const std::vector<FxToken>& tokens, size_t i, FxFloatRangeSourceInfo& r)
{
    if (i + 2 >= tokens.size() || !fxTokenIsValue(tokens[i + 1]) || !fxTokenIsValue(tokens[i + 2]))
        return false;
    r.base = fxParseFloatToken(tokens[i + 1]);
    r.amplitude = fxParseFloatToken(tokens[i + 2]);
    return true;
}

bool fxTryIntRange(const std::vector<FxToken>& tokens, size_t i, FxIntRangeSourceInfo& r)
{
    if (i + 2 >= tokens.size() || !fxTokenIsValue(tokens[i + 1]) || !fxTokenIsValue(tokens[i + 2]))
        return false;
    r.base = fxParseIntToken(tokens[i + 1]);
    r.amplitude = fxParseIntToken(tokens[i + 2]);
    return true;
}

std::vector<std::string> fxInlineValues(const std::vector<FxToken>& tokens, size_t keyIndex)
{
    std::vector<std::string> values;
    for (size_t j = keyIndex + 1; j < tokens.size(); ++j)
    {
        if (tokens[j].kind == FxTokKind::Semicolon || tokens[j].kind == FxTokKind::LBrace || tokens[j].kind == FxTokKind::RBrace)
            break;
        if (fxTokenIsValue(tokens[j]))
            values.push_back(tokens[j].text);
    }
    return values;
}

uint32_t fxParseFlagList(uint32_t current, const std::vector<std::string>& values, uint8_t flagType)
{
    struct FlagDef
    {
        const char* name;
        uint8_t type;
        uint32_t mask;
        uint32_t value;
    };
    static const FlagDef defs[] = {
        {"looping", 0, 1u, 1u},
        {"useRandColor", 0, 2u, 2u},
        {"useRandAlpha", 0, 4u, 4u},
        {"useRandSize0", 0, 8u, 8u},
        {"useRandSize1", 0, 16u, 16u},
        {"useRandScale", 0, 32u, 32u},
        {"useRandRotDelta", 0, 64u, 64u},
        {"modColorByAlpha", 0, 128u, 128u},
        {"useRandVel0", 0, 256u, 256u},
        {"useRandVel1", 0, 512u, 512u},
        {"useBackCompatVel", 0, 1024u, 1024u},
        {"absVel0", 0, 2048u, 2048u},
        {"absVel1", 0, 4096u, 4096u},
        {"playOnTouch", 0, 8192u, 8192u},
        {"playOnDeath", 0, 16384u, 16384u},
        {"playOnRun", 0, 32768u, 32768u},
        {"boundingSphere", 0, 65536u, 65536u},
        {"useItemClip", 0, 131072u, 131072u},
        {"disabled", 0, 0x80000000u, 0x80000000u},
        {"spawnRelative", 1, 2u, 2u},
        {"spawnFrustumCull", 1, 4u, 4u},
        {"runnerUsesRandRot", 1, 8u, 8u},
        {"spawnOffsetNone", 1, 48u, 0u},
        {"spawnOffsetSphere", 1, 48u, 16u},
        {"spawnOffsetCylinder", 1, 48u, 32u},
        {"runRelToWorld", 1, 192u, 0u},
        {"runRelToSpawn", 1, 192u, 64u},
        {"runRelToEffect", 1, 192u, 128u},
        {"runRelToOffset", 1, 192u, 192u},
        {"useCollision", 1, 256u, 256u},
        {"dieOnTouch", 1, 512u, 512u},
        {"drawPastFog", 1, 1024u, 1024u},
        {"drawWithViewModel", 1, 2048u, 2048u},
        {"blocksSight", 1, 4096u, 4096u},
        {"modelUsesPhysics", 1, 134217728u, 134217728u},
        {"nonUniformScale", 1, 268435456u, 268435456u},
        {"startFixed", 2, 3u, 0u},
        {"startRandom", 2, 3u, 1u},
        {"startIndexed", 2, 3u, 2u},
        {"playOverLife", 2, 4u, 4u},
        {"loopOnlyNTimes", 2, 8u, 8u},
    };

    for (const auto& raw : values)
    {
        bool matched = false;
        const std::string want = lowerAscii(raw);
        for (const auto& def : defs)
        {
            if (def.type == flagType && want == lowerAscii(def.name))
            {
                current &= ~def.mask;
                current |= def.value;
                matched = true;
                break;
            }
        }
        if (!matched)
            throw std::runtime_error("unknown FX flag: " + raw);
    }
    return current;
}


void fxApplyNonAtlasFlag(uint32_t& editorFlags, uint32_t& runtimeFlags, const std::string& raw)
{
    const std::string k = lowerAscii(raw);
    auto apply = [&](uint32_t& out, uint32_t mask, uint32_t value) {
        out &= ~mask;
        out |= value;
    };

    if (k == "looping") apply(editorFlags, 1u, 1u);
    else if (k == "userandcolor") apply(editorFlags, 2u, 2u);
    else if (k == "userandalpha") apply(editorFlags, 4u, 4u);
    else if (k == "userandsize0") apply(editorFlags, 8u, 8u);
    else if (k == "userandsize1") apply(editorFlags, 16u, 16u);
    else if (k == "userandscale") apply(editorFlags, 32u, 32u);
    else if (k == "userandrotdelta") apply(editorFlags, 64u, 64u);
    else if (k == "modcolorbyalpha") apply(editorFlags, 128u, 128u);
    else if (k == "userandvel0") apply(editorFlags, 256u, 256u);
    else if (k == "userandvel1") apply(editorFlags, 512u, 512u);
    else if (k == "usebackcompatvel") apply(editorFlags, 1024u, 1024u);
    else if (k == "absvel0") apply(editorFlags, 2048u, 2048u);
    else if (k == "absvel1") apply(editorFlags, 4096u, 4096u);
    else if (k == "playontouch") apply(editorFlags, 8192u, 8192u);
    else if (k == "playondeath") apply(editorFlags, 16384u, 16384u);
    else if (k == "playonrun") apply(editorFlags, 32768u, 32768u);
    else if (k == "boundingsphere") apply(editorFlags, 65536u, 65536u);
    else if (k == "useitemclip") apply(editorFlags, 131072u, 131072u);
    else if (k == "disabled") apply(editorFlags, 0x80000000u, 0x80000000u);
    else if (k == "spawnrelative") apply(runtimeFlags, 2u, 2u);
    else if (k == "spawnfrustumcull") apply(runtimeFlags, 4u, 4u);
    else if (k == "runnerusesrandrot") apply(runtimeFlags, 8u, 8u);
    else if (k == "spawnoffsetnone") apply(runtimeFlags, 48u, 0u);
    else if (k == "spawnoffsetsphere") apply(runtimeFlags, 48u, 16u);
    else if (k == "spawnoffsetcylinder") apply(runtimeFlags, 48u, 32u);
    else if (k == "runreltoworld") apply(runtimeFlags, 192u, 0u);
    else if (k == "runreltospawn") apply(runtimeFlags, 192u, 64u);
    else if (k == "runreltoeffect") apply(runtimeFlags, 192u, 128u);
    else if (k == "runreltooffset") apply(runtimeFlags, 192u, 192u);
    else if (k == "usecollision") apply(runtimeFlags, 256u, 256u);
    else if (k == "dieontouch") apply(runtimeFlags, 512u, 512u);
    else if (k == "drawpastfog") apply(runtimeFlags, 1024u, 1024u);
    else if (k == "drawwithviewmodel") apply(runtimeFlags, 2048u, 2048u);
    else if (k == "blockssight") apply(runtimeFlags, 4096u, 4096u);
    else if (k == "modelusesphysics") apply(runtimeFlags, 134217728u, 134217728u);
    else if (k == "nonuniformscale") apply(runtimeFlags, 268435456u, 268435456u);
    else throw std::runtime_error("unknown FX flag: " + raw);
}


const char* fxElemTypeName(uint8_t type)
{
    switch (type)
    {
    case 0: return "billboardSprite";
    case 1: return "orientedSprite";
    case 2: return "tail";
    case 3: return "trail";
    case 4: return "cloud";
    case 5: return "model";
    case 6: return "light";
    case 7: return "spotLight";
    case 8: return "sound";
    case 9: return "decal";
    case 10: return "runner";
    default: return "unknown";
    }
}

uint8_t fxElemTypeForVisualKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    if (k == "billboardsprite") return 0;
    if (k == "orientedsprite") return 1;
    if (k == "tail") return 2;
    if (k == "trail") return 3;
    if (k == "cloud") return 4;
    if (k == "model") return 5;
    if (k == "light") return 6;
    if (k == "spotlight") return 7;
    if (k == "sound") return 8;
    if (k == "decal") return 9;
    if (k == "runner" || k == "effect") return 10;
    return 11;
}

std::vector<std::string> fxBlockValues(const std::vector<FxToken>& tokens, size_t lbraceIndex)
{
    std::vector<std::string> values;
    uint32_t depth = 1;
    for (size_t i = lbraceIndex + 1; i < tokens.size(); ++i)
    {
        const auto& t = tokens[i];
        if (t.kind == FxTokKind::LBrace)
        {
            ++depth;
            continue;
        }
        if (t.kind == FxTokKind::RBrace)
        {
            if (--depth == 0)
                break;
            continue;
        }
        if (depth == 1 && fxTokenIsValue(t))
            values.push_back(t.text);
    }
    return values;
}

size_t fxMatchingRBrace(const std::vector<FxToken>& tokens, size_t lbraceIndex)
{
    if (lbraceIndex >= tokens.size() || tokens[lbraceIndex].kind != FxTokKind::LBrace)
        throw std::runtime_error("internal error: FX block parse did not start at a block");
    uint32_t depth = 1;
    for (size_t i = lbraceIndex + 1; i < tokens.size(); ++i)
    {
        if (tokens[i].kind == FxTokKind::LBrace)
            ++depth;
        else if (tokens[i].kind == FxTokKind::RBrace && --depth == 0)
            return i;
    }
    throw std::runtime_error("unbalanced FX nested block");
}

int fxVelGraphIndexForKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    if (k == "velgraph0x") return 0;
    if (k == "velgraph0y") return 1;
    if (k == "velgraph0z") return 2;
    if (k == "velgraph1x") return 3;
    if (k == "velgraph1y") return 4;
    if (k == "velgraph1z") return 5;
    return -1;
}

bool fxVisualGraphKey(const std::string& key, uint8_t& componentCount)
{
    const std::string k = lowerAscii(key);
    if (k == "colorgraph")
    {
        componentCount = 3;
        return true;
    }
    if (k == "rotgraph" || k == "sizegraph0" || k == "sizegraph1" ||
        k == "scalegraph" || k == "alphagraph")
    {
        componentCount = 1;
        return true;
    }
    return false;
}

std::vector<FxGraphPointSourceInfo> fxParseGraphCurveValues(const std::vector<std::string>& values,
                                                            uint8_t componentCount)
{
    const size_t stride = static_cast<size_t>(componentCount) + 1u;
    if (componentCount == 0 || componentCount > 3 || values.size() % stride != 0)
        throw std::runtime_error("FX graph curve has an unexpected point arity");

    std::vector<FxGraphPointSourceInfo> points;
    points.reserve(values.size() / stride);
    for (size_t i = 0; i < values.size(); i += stride)
    {
        FxGraphPointSourceInfo p;
        p.time = fxParseFloatToken({FxTokKind::Word, values[i], 0});
        if (p.time < -0.0001f || p.time > 1.0001f)
            throw std::runtime_error("FX graph time is outside [0,1]");
        p.time = std::max(0.0f, std::min(1.0f, p.time));
        for (uint8_t c = 0; c < componentCount; ++c)
            p.value[c] = fxParseFloatToken({FxTokKind::Word, values[i + 1u + c], 0});
        points.push_back(p);
    }
    if (points.empty())
        throw std::runtime_error("FX graph curve has no points");
    std::sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    return points;
}

FxGraphSourceInfo fxParseGraphBlock(const std::vector<FxToken>& elementTokens,
                                    size_t graphIndex,
                                    uint8_t componentCount)
{
    if (graphIndex + 2u >= elementTokens.size() || !fxTokenIsValue(elementTokens[graphIndex + 1u]) ||
        elementTokens[graphIndex + 2u].kind != FxTokKind::LBrace)
        throw std::runtime_error("FX graph is missing a scale and block");

    FxGraphSourceInfo graph;
    graph.present = true;
    graph.scale = fxParseFloatToken(elementTokens[graphIndex + 1u]);
    graph.componentCount = componentCount;

    const size_t outerOpen = graphIndex + 2u;
    const size_t outerClose = fxMatchingRBrace(elementTokens, outerOpen);
    std::vector<std::vector<std::string>> curves;
    for (size_t i = outerOpen + 1u; i < outerClose; ++i)
    {
        if (elementTokens[i].kind != FxTokKind::LBrace)
            continue;
        const size_t curveClose = fxMatchingRBrace(elementTokens, i);
        curves.push_back(fxBlockValues(elementTokens, i));
        i = curveClose;
    }
    if (curves.empty())
        throw std::runtime_error("FX graph has no base curve");
    if (curves.size() > 2u)
        throw std::runtime_error("FX graph has more than base/amplitude curves");

    graph.basePoints = fxParseGraphCurveValues(curves[0], componentCount);
    if (curves.size() == 2u)
        graph.amplitudePoints = fxParseGraphCurveValues(curves[1], componentCount);
    else
    {
        graph.amplitudePoints = graph.basePoints;
        for (auto& p : graph.amplitudePoints)
            p.value = {{0.0f, 0.0f, 0.0f}};
    }
    return graph;
}

void fxAccumulateGraphStats(FxElementSourceInfo& elem)
{
    elem.graphBlockCount = 0;
    elem.graphCurveCount = 0;
    elem.graphPointCount = 0;
    auto countGraph = [&](const FxGraphSourceInfo& graph) {
        if (!graph.present)
            return;
        ++elem.graphBlockCount;
        if (!graph.basePoints.empty())
        {
            ++elem.graphCurveCount;
            elem.graphPointCount += static_cast<uint32_t>(graph.basePoints.size());
        }
        if (!graph.amplitudePoints.empty())
        {
            ++elem.graphCurveCount;
            elem.graphPointCount += static_cast<uint32_t>(graph.amplitudePoints.size());
        }
    };
    for (const auto& graph : elem.velGraphs)
        countGraph(graph);
    countGraph(elem.rotGraph);
    countGraph(elem.sizeGraph0);
    countGraph(elem.sizeGraph1);
    countGraph(elem.scaleGraph);
    countGraph(elem.colorGraph);
    countGraph(elem.alphaGraph);
}

struct FxEditorTrailVertexLocal
{
    float pos[2]{};
    float texCoord{};
};

float fxVec2Distance(const float a[2], const float b[2])
{
    const float dx = a[0] - b[0];
    const float dy = a[1] - b[1];
    return std::sqrt(dx * dx + dy * dy);
}

void fxVec2Normalize(float v[2])
{
    const float lenSq = v[0] * v[0] + v[1] * v[1];
    if (lenSq <= 0.0f)
    {
        v[0] = 0.0f;
        v[1] = 0.0f;
        return;
    }
    const float invLen = 1.0f / std::sqrt(lenSq);
    v[0] *= invLen;
    v[1] *= invLen;
}

void fxTrailCalcNormForSegment(const FxEditorTrailVertexLocal& v0, const FxEditorTrailVertexLocal& v1, float outNormal[2])
{
    outNormal[0] = v0.pos[1] - v1.pos[1];
    outNormal[1] = v1.pos[0] - v0.pos[0];
    fxVec2Normalize(outNormal);
}

bool fxTrailRuntimeVertexMatches(const FxTrailVertexSourceInfo& a, const FxTrailVertexSourceInfo& b)
{
    constexpr float kSnapTolerancePos = 0.0099999998f;
    constexpr float kSnapToleranceTexCoord = 0.0099999998f;
    constexpr float kSnapToleranceNorm = 0.94999999f;
    const float apos[2] = {a.pos[0], a.pos[1]};
    const float bpos[2] = {b.pos[0], b.pos[1]};
    if (fxVec2Distance(apos, bpos) > kSnapTolerancePos)
        return false;
    if (std::fabs(a.texCoord - b.texCoord) > kSnapToleranceTexCoord)
        return false;
    const float dot = a.normal[0] * b.normal[0] + a.normal[1] * b.normal[1];
    return dot >= kSnapToleranceNorm;
}

void fxCompileTrailVertices(const std::vector<FxEditorTrailVertexLocal>& inputVerts,
                            const std::vector<uint16_t>& inputInds,
                            std::vector<FxTrailVertexSourceInfo>& outVerts,
                            std::vector<uint16_t>& outInds)
{
    if (inputInds.size() % 2u != 0)
        throw std::runtime_error("FX trail index block must contain an even number of edge indices");

    std::vector<FxTrailVertexSourceInfo> expanded;
    expanded.reserve(inputInds.size());
    for (size_t edgeStart = 0; edgeStart < inputInds.size(); edgeStart += 2u)
    {
        const uint16_t edge0 = inputInds[edgeStart];
        const uint16_t edge1 = inputInds[edgeStart + 1u];
        if (edge0 >= inputVerts.size() || edge1 >= inputVerts.size())
            throw std::runtime_error("FX trail index references a missing trail vertex");

        float primaryNorm[2]{};
        fxTrailCalcNormForSegment(inputVerts[edge0], inputVerts[edge1], primaryNorm);
        for (size_t edgeEndpoint = 0; edgeEndpoint < 2u; ++edgeEndpoint)
        {
            const uint16_t primaryIndex = inputInds[edgeStart + edgeEndpoint];
            const auto& primaryVert = inputVerts[primaryIndex];
            float accumNorm[2]{};
            for (size_t secondaryStart = 0; secondaryStart < inputInds.size(); secondaryStart += 2u)
            {
                const uint16_t secondary0 = inputInds[secondaryStart];
                const uint16_t secondary1 = inputInds[secondaryStart + 1u];
                const auto& v0 = inputVerts[secondary0];
                const auto& v1 = inputVerts[secondary1];
                if (fxVec2Distance(v0.pos, primaryVert.pos) > 0.0099999998f &&
                    fxVec2Distance(v1.pos, primaryVert.pos) > 0.0099999998f)
                    continue;
                float secondaryNorm[2]{};
                fxTrailCalcNormForSegment(v0, v1, secondaryNorm);
                const float dot = secondaryNorm[0] * primaryNorm[0] + secondaryNorm[1] * primaryNorm[1];
                if (dot > 0.0f)
                {
                    accumNorm[0] += secondaryNorm[0];
                    accumNorm[1] += secondaryNorm[1];
                }
            }
            fxVec2Normalize(accumNorm);

            FxTrailVertexSourceInfo runtimeVert;
            runtimeVert.pos = {{primaryVert.pos[0], primaryVert.pos[1]}};
            runtimeVert.normal = {{accumNorm[0], accumNorm[1]}};
            runtimeVert.texCoord = primaryVert.texCoord;
            expanded.push_back(runtimeVert);
        }
    }

    outVerts.clear();
    outInds.clear();
    outVerts.reserve(expanded.size());
    outInds.reserve(expanded.size());
    for (const auto& v : expanded)
    {
        auto it = std::find_if(outVerts.begin(), outVerts.end(), [&](const FxTrailVertexSourceInfo& existing) {
            return fxTrailRuntimeVertexMatches(existing, v);
        });
        if (it == outVerts.end())
        {
            if (outVerts.size() >= 65536u)
                throw std::runtime_error("FX trail emits too many runtime vertices");
            outVerts.push_back(v);
            outInds.push_back(static_cast<uint16_t>(outVerts.size() - 1u));
        }
        else
        {
            outInds.push_back(static_cast<uint16_t>(std::distance(outVerts.begin(), it)));
        }
    }
}

bool fxElementHasRuntimeTrailDef(const FxElementSourceInfo& e)
{
    return e.elemType == 3 && e.hasTrailDef && !e.trailVertices.empty() && !e.trailIndices.empty() &&
           e.trailSplitDist > 0 && e.trailRepeatDist > 0;
}

void fxParseTrailDefBlock(const std::vector<FxToken>& elementTokens, size_t trailDefIndex, FxElementSourceInfo& elem)
{
    if (trailDefIndex + 1u >= elementTokens.size() || elementTokens[trailDefIndex + 1u].kind != FxTokKind::LBrace)
        throw std::runtime_error("FX trailDef is missing a vertex block");

    const size_t vertOpen = trailDefIndex + 1u;
    const size_t vertClose = fxMatchingRBrace(elementTokens, vertOpen);
    const auto vertexValues = fxBlockValues(elementTokens, vertOpen);
    if (vertexValues.size() % 3u != 0)
        throw std::runtime_error("FX trailDef vertex block must contain x/y/texCoord triples");

    std::vector<FxEditorTrailVertexLocal> sourceVerts;
    sourceVerts.reserve(vertexValues.size() / 3u);
    for (size_t v = 0; v < vertexValues.size(); v += 3u)
    {
        FxEditorTrailVertexLocal tv;
        tv.pos[0] = fxParseFloatToken({FxTokKind::Word, vertexValues[v + 0u], 0});
        tv.pos[1] = fxParseFloatToken({FxTokKind::Word, vertexValues[v + 1u], 0});
        tv.texCoord = fxParseFloatToken({FxTokKind::Word, vertexValues[v + 2u], 0});
        sourceVerts.push_back(tv);
    }

    size_t indexOpen = vertClose + 1u;
    while (indexOpen < elementTokens.size() && elementTokens[indexOpen].kind == FxTokKind::Semicolon)
        ++indexOpen;
    if (indexOpen >= elementTokens.size() || elementTokens[indexOpen].kind != FxTokKind::LBrace)
        throw std::runtime_error("FX trailDef is missing an index block");

    const auto indexValues = fxBlockValues(elementTokens, indexOpen);
    std::vector<uint16_t> sourceInds;
    sourceInds.reserve(indexValues.size());
    for (const auto& raw : indexValues)
    {
        const int32_t index = fxParseIntToken({FxTokKind::Word, raw, 0});
        if (index < 0 || static_cast<size_t>(index) >= sourceVerts.size())
            throw std::runtime_error("FX trailDef index out of range");
        sourceInds.push_back(static_cast<uint16_t>(index));
    }

    elem.hasTrailDef = true;
    fxCompileTrailVertices(sourceVerts, sourceInds, elem.trailVertices, elem.trailIndices);
    elem.trailVertexCount = static_cast<uint16_t>(elem.trailVertices.size());
    elem.trailIndexCount = static_cast<uint16_t>(elem.trailIndices.size());
}

std::vector<FxToken> fxElementTokens(const std::vector<FxToken>& tokens, size_t& index, uint32_t& maxDepth)
{
    if (index >= tokens.size() || tokens[index].kind != FxTokKind::LBrace)
        throw std::runtime_error("internal error: FX element parse did not start at a block");

    std::vector<FxToken> element;
    uint32_t depth = 1;
    maxDepth = std::max(maxDepth, depth);
    ++index;
    while (index < tokens.size() && depth)
    {
        const auto t = tokens[index++];
        if (t.kind == FxTokKind::LBrace)
        {
            ++depth;
            maxDepth = std::max(maxDepth, depth);
            element.push_back(t);
        }
        else if (t.kind == FxTokKind::RBrace)
        {
            if (--depth == 0)
                break;
            element.push_back(t);
        }
        else
        {
            element.push_back(t);
        }
    }
    if (depth)
        throw std::runtime_error("unbalanced FX element block");
    return element;
}

void analyzeFxElement(const std::vector<FxToken>& elementTokens, FxElementSourceInfo& elem)
{
    uint32_t depth = 1;
    for (size_t i = 0; i < elementTokens.size(); ++i)
    {
        const auto& t = elementTokens[i];

        if (t.kind == FxTokKind::LBrace)
        {
            ++depth;
            continue;
        }
        if (t.kind == FxTokKind::RBrace)
        {
            if (depth)
                --depth;
            continue;
        }
        if (depth != 1 || !fxTokenIsValue(t))
            continue;

        const std::string key = t.text;
        const std::string keyLower = lowerAscii(key);
        if (keyLower == "name" && i + 1 < elementTokens.size() && fxTokenIsValue(elementTokens[i + 1]))
        {
            elem.name = elementTokens[i + 1].text;
            elem.line = t.line;
            continue;
        }

        if (keyLower == "editorflags" || keyLower == "flags")
        {
            const auto values = fxInlineValues(elementTokens, i);
            for (const auto& v : values)
                fxApplyNonAtlasFlag(elem.editorFlags, elem.flags, v);
            continue;
        }
        if (keyLower == "spawnrange") { fxTryFloatRange(elementTokens, i, elem.spawnRange); continue; }
        if (keyLower == "fadeinrange") { fxTryFloatRange(elementTokens, i, elem.fadeInRange); continue; }
        if (keyLower == "fadeoutrange") { fxTryFloatRange(elementTokens, i, elem.fadeOutRange); continue; }
        if (keyLower == "spawnfrustumcullradius" && i + 1 < elementTokens.size() && fxTokenIsValue(elementTokens[i + 1])) { elem.spawnFrustumCullRadius = fxParseFloatToken(elementTokens[i + 1]); continue; }
        if (keyLower == "spawnlooping" && i + 2 < elementTokens.size())
        {
            elem.spawnLoopingIntervalMsec = fxParseIntToken(elementTokens[i + 1]);
            elem.spawnLoopingCount = fxParseIntToken(elementTokens[i + 2]);
            continue;
        }
        if (keyLower == "spawnoneshot") { fxTryIntRange(elementTokens, i, elem.spawnOneShotCount); continue; }
        if (keyLower == "spawndelaymsec") { fxTryIntRange(elementTokens, i, elem.spawnDelayMsec); continue; }
        if (keyLower == "lifespanmsec") { fxTryIntRange(elementTokens, i, elem.lifeSpanMsec); continue; }
        if (keyLower == "spawnorgx") { fxTryFloatRange(elementTokens, i, elem.spawnOrigin[0]); continue; }
        if (keyLower == "spawnorgy") { fxTryFloatRange(elementTokens, i, elem.spawnOrigin[1]); continue; }
        if (keyLower == "spawnorgz") { fxTryFloatRange(elementTokens, i, elem.spawnOrigin[2]); continue; }
        if (keyLower == "spawnoffsetradius") { fxTryFloatRange(elementTokens, i, elem.spawnOffsetRadius); continue; }
        if (keyLower == "spawnoffsetheight") { fxTryFloatRange(elementTokens, i, elem.spawnOffsetHeight); continue; }
        if (keyLower == "spawnanglepitch") { fxTryFloatRange(elementTokens, i, elem.spawnAngles[0]); continue; }
        if (keyLower == "spawnangleyaw") { fxTryFloatRange(elementTokens, i, elem.spawnAngles[1]); continue; }
        if (keyLower == "spawnangleroll") { fxTryFloatRange(elementTokens, i, elem.spawnAngles[2]); continue; }
        if (keyLower == "anglevelpitch") { fxTryFloatRange(elementTokens, i, elem.angularVelocity[0]); continue; }
        if (keyLower == "anglevelyaw") { fxTryFloatRange(elementTokens, i, elem.angularVelocity[1]); continue; }
        if (keyLower == "anglevelroll") { fxTryFloatRange(elementTokens, i, elem.angularVelocity[2]); continue; }
        if (keyLower == "initialrot") { fxTryFloatRange(elementTokens, i, elem.initialRotation); continue; }
        if (keyLower == "gravity") { fxTryFloatRange(elementTokens, i, elem.gravity); continue; }
        if (keyLower == "elasticity") { fxTryFloatRange(elementTokens, i, elem.elasticity); continue; }
        const int velGraphIndex = fxVelGraphIndexForKey(key);
        if (velGraphIndex >= 0)
        {
            elem.velGraphs[static_cast<size_t>(velGraphIndex)] = fxParseGraphBlock(elementTokens, i, 1);
            const auto& graph = elem.velGraphs[static_cast<size_t>(velGraphIndex)];
            ++elem.graphBlockCount;
            elem.graphCurveCount += static_cast<uint32_t>((!graph.basePoints.empty() ? 1u : 0u) + (!graph.amplitudePoints.empty() ? 1u : 0u));
            elem.graphPointCount += static_cast<uint32_t>(graph.basePoints.size() + graph.amplitudePoints.size());
            continue;
        }
        uint8_t graphComponentCount = 0;
        if (fxVisualGraphKey(key, graphComponentCount))
        {
            FxGraphSourceInfo graph = fxParseGraphBlock(elementTokens, i, graphComponentCount);
            if (keyLower == "rotgraph") elem.rotGraph = std::move(graph);
            else if (keyLower == "sizegraph0") elem.sizeGraph0 = std::move(graph);
            else if (keyLower == "sizegraph1") elem.sizeGraph1 = std::move(graph);
            else if (keyLower == "scalegraph") elem.scaleGraph = std::move(graph);
            else if (keyLower == "colorgraph") elem.colorGraph = std::move(graph);
            else if (keyLower == "alphagraph") elem.alphaGraph = std::move(graph);
            const FxGraphSourceInfo* stored = nullptr;
            if (keyLower == "rotgraph") stored = &elem.rotGraph;
            else if (keyLower == "sizegraph0") stored = &elem.sizeGraph0;
            else if (keyLower == "sizegraph1") stored = &elem.sizeGraph1;
            else if (keyLower == "scalegraph") stored = &elem.scaleGraph;
            else if (keyLower == "colorgraph") stored = &elem.colorGraph;
            else if (keyLower == "alphagraph") stored = &elem.alphaGraph;
            if (stored)
            {
                ++elem.graphBlockCount;
                elem.graphCurveCount += static_cast<uint32_t>((!stored->basePoints.empty() ? 1u : 0u) + (!stored->amplitudePoints.empty() ? 1u : 0u));
                elem.graphPointCount += static_cast<uint32_t>(stored->basePoints.size() + stored->amplitudePoints.size());
            }
            continue;
        }
        if (keyLower == "atlasbehavior")
        {
            const auto values = fxInlineValues(elementTokens, i);
            elem.atlasBehavior = static_cast<uint8_t>(fxParseFlagList(elem.atlasBehavior, values, 2));
            continue;
        }
        if (keyLower == "atlasindex" && i + 1 < elementTokens.size()) { elem.atlasIndex = static_cast<uint8_t>(std::max<int32_t>(0, fxParseIntToken(elementTokens[i + 1]))); continue; }
        if (keyLower == "atlasfps" && i + 1 < elementTokens.size()) { elem.atlasFps = static_cast<uint8_t>(std::max<int32_t>(0, fxParseIntToken(elementTokens[i + 1]))); continue; }
        if (keyLower == "atlasloopcount" && i + 1 < elementTokens.size()) { elem.atlasLoopCount = static_cast<uint8_t>(std::max<int32_t>(0, fxParseIntToken(elementTokens[i + 1]))); continue; }
        if (keyLower == "atlascolindexbits" && i + 1 < elementTokens.size()) { elem.atlasColIndexBits = static_cast<uint8_t>(std::max<int32_t>(0, fxParseIntToken(elementTokens[i + 1]))); continue; }
        if (keyLower == "atlasrowindexbits" && i + 1 < elementTokens.size()) { elem.atlasRowIndexBits = static_cast<uint8_t>(std::max<int32_t>(0, fxParseIntToken(elementTokens[i + 1]))); continue; }
        if (keyLower == "atlasentrycount" && i + 1 < elementTokens.size()) { elem.atlasEntryCount = static_cast<int16_t>(fxParseIntToken(elementTokens[i + 1])); continue; }
        if (keyLower == "lightingfrac" && i + 1 < elementTokens.size()) { elem.lightingFrac = fxParseFloatToken(elementTokens[i + 1]); continue; }
        if (keyLower == "colloffset" && i + 3 < elementTokens.size())
        {
            elem.collOffset[0] = fxParseFloatToken(elementTokens[i + 1]);
            elem.collOffset[1] = fxParseFloatToken(elementTokens[i + 2]);
            elem.collOffset[2] = fxParseFloatToken(elementTokens[i + 3]);
            continue;
        }
        if (keyLower == "collradius" && i + 1 < elementTokens.size()) { elem.collRadius = fxParseFloatToken(elementTokens[i + 1]); continue; }
        if (keyLower == "fxonimpact" && i + 1 < elementTokens.size() && fxTokenIsValue(elementTokens[i + 1]))
        {
            elem.effectOnImpact = stripAssetExtension(elementTokens[i + 1].text);
            pushUniqueString(elem.runnerRefs, elem.effectOnImpact);
            continue;
        }
        if (keyLower == "fxondeath" && i + 1 < elementTokens.size() && fxTokenIsValue(elementTokens[i + 1]))
        {
            elem.effectOnDeath = stripAssetExtension(elementTokens[i + 1].text);
            pushUniqueString(elem.runnerRefs, elem.effectOnDeath);
            continue;
        }
        if (keyLower == "emission" && i + 1 < elementTokens.size() && fxTokenIsValue(elementTokens[i + 1]))
        {
            elem.effectEmitted = stripAssetExtension(elementTokens[i + 1].text);
            pushUniqueString(elem.runnerRefs, elem.effectEmitted);
            continue;
        }
        if (keyLower == "sortorder" && i + 1 < elementTokens.size()) { elem.sortOrder = fxParseIntToken(elementTokens[i + 1]); continue; }
        if (keyLower == "emitdist") { fxTryFloatRange(elementTokens, i, elem.emitDist); continue; }
        if (keyLower == "emitdistvariance") { fxTryFloatRange(elementTokens, i, elem.emitDistVariance); continue; }
        if (keyLower == "trailsplitdist" && i + 1 < elementTokens.size()) { elem.trailSplitDist = fxParseIntToken(elementTokens[i + 1]); continue; }
        if (keyLower == "trailrepeatdist" && i + 1 < elementTokens.size()) { elem.trailRepeatDist = fxParseIntToken(elementTokens[i + 1]); continue; }
        if (keyLower == "trailscrolltime" && i + 1 < elementTokens.size()) { elem.trailScrollTime = fxParseFloatToken(elementTokens[i + 1]); continue; }
        if (keyLower == "traildef" && i + 1 < elementTokens.size() && elementTokens[i + 1].kind == FxTokKind::LBrace)
        {
            fxParseTrailDefBlock(elementTokens, i, elem);
            continue;
        }

        if (i + 1 < elementTokens.size() && elementTokens[i + 1].kind == FxTokKind::LBrace)
        {
            const auto values = fxBlockValues(elementTokens, i + 1);
            const uint8_t type = fxElemTypeForVisualKey(key);
            if (type != 11)
            {
                elem.visualType = key;
                elem.elemType = type;
                elem.visualCount = static_cast<uint8_t>(std::min<size_t>(values.size(), 255));
            }
            if (fxIsMaterialBlockKey(key))
            {
                for (const auto& v : values)
                {
                    elem.visualRefs.push_back(v);
                    pushUniqueString(elem.materialRefs, v);
                }
            }
            else if (fxIsModelBlockKey(key))
            {
                for (const auto& v : values)
                {
                    elem.visualRefs.push_back(v);
                    pushUniqueString(elem.modelRefs, v);
                }
            }
            else if (fxIsRunnerBlockKey(key))
            {
                for (const auto& v : values)
                {
                    const std::string ref = stripAssetExtension(v);
                    elem.visualRefs.push_back(ref);
                    pushUniqueString(elem.runnerRefs, ref);
                }
            }
            else if (fxIsSoundBlockKey(key))
            {
                for (const auto& v : values)
                {
                    elem.visualRefs.push_back(v);
                    pushUniqueString(elem.soundRefs, v);
                }
            }
            continue;
        }

        const uint8_t type = fxElemTypeForVisualKey(key);
        if (type == 6 || type == 7)
        {
            elem.visualType = key;
            elem.elemType = type;
            elem.visualCount = 1;
        }
    }
}

void gatherFxElementRefs(FxSourceInfo& info, const FxElementSourceInfo& elem)
{
    for (const auto& v : elem.materialRefs)
        pushUniqueString(info.materialRefs, v);
    for (const auto& v : elem.modelRefs)
        pushUniqueString(info.modelRefs, v);
    for (const auto& v : elem.runnerRefs)
        pushUniqueString(info.runnerRefs, v);
    for (const auto& v : elem.soundRefs)
        pushUniqueString(info.soundRefs, v);
    pushFxSample(info.elementNameSamples, elem.name);
}

bool fxGraphInfoHasPoints(const FxGraphSourceInfo& graph)
{
    return graph.present && (!graph.basePoints.empty() || !graph.amplitudePoints.empty());
}

uint32_t fxGraphPointCount(const FxGraphSourceInfo& graph)
{
    return static_cast<uint32_t>(graph.basePoints.size() + graph.amplitudePoints.size());
}

uint32_t fxElementVelocityGraphCount(const FxElementSourceInfo& elem)
{
    uint32_t count = 0;
    for (const auto& graph : elem.velGraphs)
        if (fxGraphInfoHasPoints(graph))
            ++count;
    return count;
}

uint32_t fxElementVisualGraphCount(const FxElementSourceInfo& elem)
{
    uint32_t count = 0;
    const std::array<const FxGraphSourceInfo*, 6> graphs{{
        &elem.rotGraph, &elem.sizeGraph0, &elem.sizeGraph1, &elem.scaleGraph, &elem.colorGraph, &elem.alphaGraph}};
    for (const auto* graph : graphs)
        if (fxGraphInfoHasPoints(*graph))
            ++count;
    return count;
}

uint32_t fxElementGraphPointCount(const FxElementSourceInfo& elem)
{
    uint32_t count = 0;
    for (const auto& graph : elem.velGraphs)
        count += fxGraphPointCount(graph);
    count += fxGraphPointCount(elem.rotGraph);
    count += fxGraphPointCount(elem.sizeGraph0);
    count += fxGraphPointCount(elem.sizeGraph1);
    count += fxGraphPointCount(elem.scaleGraph);
    count += fxGraphPointCount(elem.colorGraph);
    count += fxGraphPointCount(elem.alphaGraph);
    return count;
}

bool fxInspectCurveHasSamples(const FxGraphSourceInfo& graph, bool amplitude)
{
    return fxGraphInfoHasPoints(graph) && !(amplitude ? graph.amplitudePoints : graph.basePoints).empty();
}

int fxInspectIntervalLimit(const FxElementSourceInfo& elem)
{
    const int64_t life = static_cast<int64_t>(elem.lifeSpanMsec.base) + static_cast<int64_t>(elem.lifeSpanMsec.amplitude) / 2;
    if (life <= 0)
        return 0;
    return std::min<int>(80, static_cast<int>(life / 100));
}

float fxInspectEvalCurve(const std::vector<FxGraphPointSourceInfo>& points,
                         float time,
                         uint8_t component,
                         float defaultValue)
{
    if (points.empty() || component >= 3u)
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

float fxInspectEvalGraphRaw(const FxGraphSourceInfo& graph,
                            bool amplitude,
                            float time,
                            uint8_t component,
                            float defaultValue)
{
    if (!fxInspectCurveHasSamples(graph, amplitude) || component >= graph.componentCount)
        return defaultValue;
    return fxInspectEvalCurve(amplitude ? graph.amplitudePoints : graph.basePoints, time, component, defaultValue);
}

struct FxInspectCurveForSampling
{
    const FxGraphSourceInfo* graph{};
    bool amplitude{};
};

void fxInspectAddCurve(std::vector<FxInspectCurveForSampling>& curves, const FxGraphSourceInfo& graph, bool amplitude)
{
    if (fxInspectCurveHasSamples(graph, amplitude))
        curves.push_back({&graph, amplitude});
}

float fxInspectMaxErrorForIntervalCount(const FxGraphSourceInfo& graph,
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
            v0[c] = fxInspectEvalGraphRaw(graph, amplitude, t0, c, 0.0f);
            v1[c] = fxInspectEvalGraphRaw(graph, amplitude, t1, c, 0.0f);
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

size_t fxInspectDecideSampleCount(const std::vector<FxInspectCurveForSampling>& curves, int intervalLimit)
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
            const float error = fxInspectMaxErrorForIntervalCount(*curve.graph, curve.amplitude, intervalCount, bestError);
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
    return static_cast<size_t>(bestIntervalCount + 1);
}

enum FxInspectVisualRoute
{
    kFxInspectRouteRgba = 0,
    kFxInspectRouteSize0 = 1,
    kFxInspectRouteSize1 = 2,
    kFxInspectRouteScale = 3,
    kFxInspectRouteRotation = 4,
    kFxInspectRouteNone = 6
};

std::array<uint8_t, 5> fxInspectVisualRouting(const FxElementSourceInfo& elem)
{
    std::array<uint8_t, 5> route{{kFxInspectRouteNone, kFxInspectRouteNone, kFxInspectRouteNone, kFxInspectRouteNone, kFxInspectRouteNone}};
    switch (elem.elemType)
    {
    case 0:
    case 1:
    case 2:
    case 3:
        route[0] = kFxInspectRouteRgba;
        route[1] = kFxInspectRouteSize0;
        route[2] = (elem.elemType == 2 || (elem.flags & 0x10000000u)) ? kFxInspectRouteSize1 : kFxInspectRouteSize0;
        route[4] = kFxInspectRouteRotation;
        break;
    case 4:
        route[0] = kFxInspectRouteRgba;
        route[1] = kFxInspectRouteSize0;
        route[2] = kFxInspectRouteSize1;
        route[3] = kFxInspectRouteScale;
        break;
    case 5:
    case 8:
        route[3] = kFxInspectRouteScale;
        break;
    case 6:
        route[0] = kFxInspectRouteRgba;
        route[1] = kFxInspectRouteSize0;
        break;
    case 7:
    case 9:
        route[0] = kFxInspectRouteRgba;
        route[1] = kFxInspectRouteSize0;
        route[4] = kFxInspectRouteRotation;
        break;
    default:
        break;
    }
    return route;
}

bool fxInspectRouteUses(const std::array<uint8_t, 5>& route, uint8_t channel)
{
    return std::find(route.begin(), route.end(), channel) != route.end();
}

size_t fxElementVelocitySampleRows(const FxElementSourceInfo& elem)
{
    std::vector<FxInspectCurveForSampling> curves;
    curves.reserve(12u);
    for (const auto& graph : elem.velGraphs)
    {
        fxInspectAddCurve(curves, graph, false);
        fxInspectAddCurve(curves, graph, true);
    }
    return fxInspectDecideSampleCount(curves, fxInspectIntervalLimit(elem));
}

size_t fxElementVisualSampleRows(const FxElementSourceInfo& elem)
{
    const auto route = fxInspectVisualRouting(elem);
    std::vector<FxInspectCurveForSampling> curves;
    curves.reserve(10u);
    if (fxInspectRouteUses(route, kFxInspectRouteRgba))
    {
        fxInspectAddCurve(curves, elem.colorGraph, false);
        if (elem.editorFlags & 2u)
            fxInspectAddCurve(curves, elem.colorGraph, true);
        fxInspectAddCurve(curves, elem.alphaGraph, false);
        if (elem.editorFlags & 4u)
            fxInspectAddCurve(curves, elem.alphaGraph, true);
    }
    if (fxInspectRouteUses(route, kFxInspectRouteSize0))
    {
        fxInspectAddCurve(curves, elem.sizeGraph0, false);
        if (elem.editorFlags & 8u)
            fxInspectAddCurve(curves, elem.sizeGraph0, true);
    }
    if (fxInspectRouteUses(route, kFxInspectRouteSize1))
    {
        fxInspectAddCurve(curves, elem.sizeGraph1, false);
        if (elem.editorFlags & 16u)
            fxInspectAddCurve(curves, elem.sizeGraph1, true);
    }
    if (fxInspectRouteUses(route, kFxInspectRouteScale))
    {
        fxInspectAddCurve(curves, elem.scaleGraph, false);
        if (elem.editorFlags & 32u)
            fxInspectAddCurve(curves, elem.scaleGraph, true);
    }
    if (fxInspectRouteUses(route, kFxInspectRouteRotation))
    {
        fxInspectAddCurve(curves, elem.rotGraph, false);
        if (elem.editorFlags & 64u)
            fxInspectAddCurve(curves, elem.rotGraph, true);
    }
    return fxInspectDecideSampleCount(curves, fxInspectIntervalLimit(elem));
}

bool impactCsvFileName(const fs::path& p)
{
    return lowerAscii(p.filename().string()) == "iw_impacts.csv";
}

} // namespace

FxSourceInfo readFxSourceInfo(const fs::path& root, const std::string& name)
{
    const fs::path path = fxSourcePath(root, name);
    const auto bytes = readFile(path);
    const std::string text(bytes.begin(), bytes.end());
    const auto tokens = tokenizeFxText(text, path);
    if (tokens.size() < 2 || lowerAscii(tokens[0].text) != "iwfx")
        throw std::runtime_error(path.string() + ": expected iwfx header");
    if (tokens[1].kind != FxTokKind::Word)
        throw std::runtime_error(path.string() + ": expected numeric iwfx version");

    FxSourceInfo info;
    info.sourcePath = path;
    info.sourceName = fxNameFromPath(root, path);
    info.fileBytes = bytes.size();
    info.tokenCount = static_cast<uint32_t>(tokens.size());
    try
    {
        info.version = static_cast<uint32_t>(std::stoul(tokens[1].text));
    }
    catch (...)
    {
        throw std::runtime_error(path.string() + ": bad iwfx version: " + tokens[1].text);
    }
    if (info.version != 1 && info.version != 2)
        throw std::runtime_error(path.string() + ": unsupported iwfx version " + std::to_string(info.version));

    size_t index = 2;
    while (index < tokens.size())
    {
        if (tokens[index].kind == FxTokKind::Semicolon)
        {
            ++index;
            continue;
        }
        if (tokens[index].kind != FxTokKind::LBrace)
            throw std::runtime_error(path.string() + ": expected FX element block near line " + std::to_string(tokens[index].line));

        uint32_t maxDepth = info.maxBraceDepth;
        const auto elemTokens = fxElementTokens(tokens, index, maxDepth);
        info.maxBraceDepth = maxDepth;

        FxElementSourceInfo elem;
        elem.index = static_cast<uint32_t>(info.elements.size());
        if (info.version < 2)
            elem.editorFlags = 1024u; // IW3 v1 FX sources implicitly set useBackCompatVel.
        if (!elemTokens.empty())
            elem.line = elemTokens.front().line;
        analyzeFxElement(elemTokens, elem);
        fxAccumulateGraphStats(elem);
        if (elem.name.empty())
            throw std::runtime_error(path.string() + ": FX element missing name at index " + std::to_string(elem.index));
        gatherFxElementRefs(info, elem);
        info.elements.push_back(std::move(elem));
    }
    info.elementCount = static_cast<uint32_t>(info.elements.size());
    if (!info.elementCount)
        throw std::runtime_error(path.string() + ": no FX elements found");
    return info;
}

ImpactFxTableInfo readImpactFxTableInfo(const fs::path& root, const std::string& name)
{
    fs::path path = root / "raw" / "fx" / fs::path(name);
    if (!fs::exists(path) && path.extension().empty())
        path += ".csv";
    const std::string lower = lowerAscii(path.filename().string());
    if (fs::is_directory(path))
        path /= "iw_impacts.csv";
    if (!fs::exists(path))
        throw std::runtime_error("impact FX table not found: " + path.string());

    ImpactFxTableInfo info;
    info.sourcePath = path;
    info.sourceName = fs::relative(path, root / "raw" / "fx").generic_string();

    std::ifstream f(path);
    if (!f)
        throw std::runtime_error("failed to open impact FX table: " + path.string());

    std::set<std::string> impacts;
    std::set<std::string> surfaces;
    std::set<std::string> fxRefs;
    std::string line;
    while (std::getline(f, line))
    {
        ++info.rowsRead;
        auto row = splitCsvLine(line);
        if (row.empty())
        {
            ++info.ignoredRows;
            continue;
        }
        for (auto& col : row)
            col = trim(col);
        if (row.empty() || (row.size() == 1 && row[0].empty()))
        {
            ++info.ignoredRows;
            continue;
        }
        if (isCommentFirstColumn(row[0]))
        {
            ++info.commentRows;
            continue;
        }
        if (row.size() < 2)
        {
            ++info.ignoredRows;
            continue;
        }

        const std::string impact = row.size() > 0 ? row[0] : "";
        const std::string surface = row.size() > 1 ? row[1] : "";
        std::string fx = row.size() > 2 ? row[2] : "";
        if (impact.empty() && surface.empty() && fx.empty())
        {
            ++info.ignoredRows;
            continue;
        }

        ++info.entryRows;
        if (!impact.empty())
        {
            impacts.insert(impact);
            pushUniqueString(info.impactTypes, impact);
            pushFxSample(info.impactSamples, impact);
        }
        if (!surface.empty())
        {
            surfaces.insert(surface);
            pushUniqueString(info.surfaceTypes, surface);
            pushFxSample(info.surfaceSamples, surface);
        }
        if (!fx.empty())
        {
            fx = stripAssetExtension(fx);
            fxRefs.insert(fx);
            pushUniqueString(info.fxRefs, fx);
            pushFxSample(info.fxSamples, fx);
        }
    }

    info.uniqueImpactTypes = static_cast<uint32_t>(impacts.size());
    info.uniqueSurfaceTypes = static_cast<uint32_t>(surfaces.size());
    info.uniqueFxRefs = static_cast<uint32_t>(fxRefs.size());
    return info;
}

void printFxInfo(const fs::path& root, const std::string& name)
{
    const auto info = readFxSourceInfo(root, name);
    std::cout << "fx/" << info.sourceName << "\n";
    std::cout << "  version: " << info.version << "\n";
    std::cout << "  elements: " << info.elementCount << "\n";
    std::cout << "  tokens: " << info.tokenCount << "\n";
    std::cout << "  max brace depth: " << info.maxBraceDepth << "\n";
    std::cout << "  materials: " << info.materialRefs.size() << "\n";
    std::cout << "  models: " << info.modelRefs.size() << "\n";
    std::cout << "  runners: " << info.runnerRefs.size() << "\n";
    std::cout << "  sounds: " << info.soundRefs.size() << "\n";
    uint32_t disabled = 0;
    uint32_t looping = 0;
    uint32_t oneShot = 0;
    uint32_t colliding = 0;
    uint32_t trailDefs = 0;
    uint32_t runtimeTrailDefs = 0;
    uint32_t trailRuntimeVerts = 0;
    uint32_t trailRuntimeInds = 0;
    uint64_t graphBlocks = 0;
    uint64_t graphCurves = 0;
    uint64_t graphPoints = 0;
    uint64_t velocityGraphs = 0;
    uint64_t visualGraphs = 0;
    uint64_t velocitySampleRows = 0;
    uint64_t visualSampleRows = 0;
    uint32_t effectRefs = 0;
    uint32_t typeCounts[12]{};
    uint32_t visualRefs = 0;
    for (const auto& e : info.elements)
    {
        if (e.elemType < 12)
            ++typeCounts[e.elemType];
        visualRefs += static_cast<uint32_t>(e.visualRefs.size());
        if (e.editorFlags & 0x80000000u)
        {
            ++disabled;
            continue;
        }
        if ((e.editorFlags & 0x80000001u) == 1u)
            ++looping;
        else
            ++oneShot;
        if (e.collRadius > 0.0f)
            ++colliding;
        graphBlocks += e.graphBlockCount;
        graphCurves += e.graphCurveCount;
        graphPoints += fxElementGraphPointCount(e);
        velocityGraphs += fxElementVelocityGraphCount(e);
        visualGraphs += fxElementVisualGraphCount(e);
        velocitySampleRows += fxElementVelocitySampleRows(e);
        visualSampleRows += fxElementVisualSampleRows(e);
        if (e.hasTrailDef)
            ++trailDefs;
        if (fxElementHasRuntimeTrailDef(e))
        {
            ++runtimeTrailDefs;
            trailRuntimeVerts += static_cast<uint32_t>(e.trailVertices.size());
            trailRuntimeInds += static_cast<uint32_t>(e.trailIndices.size());
        }
        if (!e.effectOnImpact.empty()) ++effectRefs;
        if (!e.effectOnDeath.empty()) ++effectRefs;
        if (!e.effectEmitted.empty()) ++effectRefs;
    }
    std::cout << "  runtime elems: looping=" << looping
              << " oneShot=" << oneShot
              << " disabled=" << disabled << "\n";
    std::cout << "  visual refs: " << visualRefs << ", effect refs: " << effectRefs
              << ", collision elems: " << colliding
              << ", trail defs: " << trailDefs
              << ", runtime trail defs: " << runtimeTrailDefs << "\n";
    std::cout << "  trail runtime verts: " << trailRuntimeVerts
              << ", trail runtime indices: " << trailRuntimeInds << "\n";
    std::cout << "  graph blocks: " << graphBlocks
              << ", curves: " << graphCurves
              << ", points: " << graphPoints
              << ", velocity graphs: " << velocityGraphs
              << ", visual graphs: " << visualGraphs << "\n";
    std::cout << "  emitted sample rows: velocity=" << velocitySampleRows
              << ", visual=" << visualSampleRows << "\n";
    std::cout << "  elem type counts:";
    for (uint8_t t = 0; t < 11; ++t)
    {
        if (typeCounts[t])
            std::cout << ' ' << fxElemTypeName(t) << '=' << typeCounts[t];
    }
    if (typeCounts[11])
        std::cout << " unknown=" << typeCounts[11];
    std::cout << "\n";
    if (!info.elementNameSamples.empty())
    {
        std::cout << "  element samples:";
        for (const auto& s : info.elementNameSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    auto printRefs = [](const char* label, const std::vector<std::string>& refs)
    {
        if (refs.empty())
            return;
        std::cout << "  " << label << ':';
        for (size_t i = 0; i < std::min<size_t>(refs.size(), 12); ++i)
            std::cout << " [" << refs[i] << "]";
        std::cout << "\n";
    };
    printRefs("material refs", info.materialRefs);
    printRefs("model refs", info.modelRefs);
    printRefs("runner refs", info.runnerRefs);
    printRefs("sound refs", info.soundRefs);

    for (size_t i = 0; i < std::min<size_t>(info.elements.size(), 8); ++i)
    {
        const auto& e = info.elements[i];
        std::cout << "    elem " << e.index << ": name=" << e.name
                  << " type=" << (e.visualType.empty() ? "<none>" : e.visualType)
                  << " mats=" << e.materialRefs.size()
                  << " models=" << e.modelRefs.size()
                  << " runners=" << e.runnerRefs.size()
                  << " sounds=" << e.soundRefs.size();
        if (e.hasTrailDef)
            std::cout << " trailVerts=" << e.trailVertices.size()
                      << " trailIndices=" << e.trailIndices.size()
                      << " runtimeTrail=" << (fxElementHasRuntimeTrailDef(e) ? 1 : 0);
        if (e.graphBlockCount)
            std::cout << " graphs=" << e.graphBlockCount
                      << " graphPoints=" << e.graphPointCount
                      << " velSamples=" << fxElementVelocitySampleRows(e)
                      << " visSamples=" << fxElementVisualSampleRows(e);
        std::cout << "\n";
    }
}

void validateFx(const fs::path& root)
{
    const fs::path dir = root / "raw" / "fx";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/fx does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t elements = 0;
    uint64_t looping = 0;
    uint64_t oneShot = 0;
    uint64_t disabled = 0;
    uint64_t visualRefs = 0;
    uint64_t effectRefs = 0;
    uint64_t collisionElems = 0;
    uint64_t trailDefs = 0;
    uint64_t runtimeTrailDefs = 0;
    uint64_t trailRuntimeVerts = 0;
    uint64_t trailRuntimeIndices = 0;
    uint64_t graphBlocks = 0;
    uint64_t graphCurves = 0;
    uint64_t graphPoints = 0;
    uint64_t velocityGraphs = 0;
    uint64_t visualGraphs = 0;
    uint64_t velocitySampleRows = 0;
    uint64_t visualSampleRows = 0;
    uint64_t typeCounts[12]{};
    std::set<std::string> materials;
    std::set<std::string> models;
    std::set<std::string> runners;
    std::set<std::string> sounds;

    for (const auto& ent : fs::recursive_directory_iterator(dir))
    {
        if (!ent.is_regular_file() || ent.path().extension() != ".efx")
            continue;
        ++checked;
        try
        {
            const auto relName = fxNameFromPath(root, ent.path());
            const auto info = readFxSourceInfo(root, relName);
            elements += info.elementCount;
            for (const auto& e : info.elements)
            {
                if (e.elemType < 12)
                    ++typeCounts[e.elemType];
                visualRefs += e.visualRefs.size();
                if (e.editorFlags & 0x80000000u)
                    ++disabled;
                else if ((e.editorFlags & 0x80000001u) == 1u)
                    ++looping;
                else
                    ++oneShot;
                if (e.collRadius > 0.0f)
                    ++collisionElems;
                graphBlocks += e.graphBlockCount;
                graphCurves += e.graphCurveCount;
                graphPoints += fxElementGraphPointCount(e);
                velocityGraphs += fxElementVelocityGraphCount(e);
                visualGraphs += fxElementVisualGraphCount(e);
                velocitySampleRows += fxElementVelocitySampleRows(e);
                visualSampleRows += fxElementVisualSampleRows(e);
                if (e.hasTrailDef)
                    ++trailDefs;
                if (fxElementHasRuntimeTrailDef(e))
                {
                    ++runtimeTrailDefs;
                    trailRuntimeVerts += e.trailVertices.size();
                    trailRuntimeIndices += e.trailIndices.size();
                }
                if (!e.effectOnImpact.empty()) ++effectRefs;
                if (!e.effectOnDeath.empty()) ++effectRefs;
                if (!e.effectEmitted.empty()) ++effectRefs;
            }
            materials.insert(info.materialRefs.begin(), info.materialRefs.end());
            models.insert(info.modelRefs.begin(), info.modelRefs.end());
            runners.insert(info.runnerRefs.begin(), info.runnerRefs.end());
            sounds.insert(info.soundRefs.begin(), info.soundRefs.end());
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::cout << "FAIL " << fs::relative(ent.path(), dir).generic_string() << ": " << e.what() << "\n";
        }
    }

    std::cout << "raw/fx checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "total FX elements: " << elements << "\n";
    std::cout << "unique material refs: " << materials.size() << "\n";
    std::cout << "unique model refs: " << models.size() << "\n";
    std::cout << "unique runner refs: " << runners.size() << "\n";
    std::cout << "unique sound refs: " << sounds.size() << "\n";
    std::cout << "runtime looping elems: " << looping << "\n";
    std::cout << "runtime one-shot elems: " << oneShot << "\n";
    std::cout << "disabled elems: " << disabled << "\n";
    std::cout << "total visual refs: " << visualRefs << "\n";
    std::cout << "total effect refs: " << effectRefs << "\n";
    std::cout << "collision elems: " << collisionElems << "\n";
    std::cout << "trail defs: " << trailDefs << "\n";
    std::cout << "runtime trail defs: " << runtimeTrailDefs << "\n";
    std::cout << "trail runtime verts: " << trailRuntimeVerts << "\n";
    std::cout << "trail runtime indices: " << trailRuntimeIndices << "\n";
    std::cout << "graph blocks: " << graphBlocks << "\n";
    std::cout << "graph curves: " << graphCurves << "\n";
    std::cout << "graph points: " << graphPoints << "\n";
    std::cout << "velocity graph blocks: " << velocityGraphs << "\n";
    std::cout << "visual graph blocks: " << visualGraphs << "\n";
    std::cout << "velocity sample rows: " << velocitySampleRows << "\n";
    std::cout << "visual sample rows: " << visualSampleRows << "\n";
    std::cout << "elem type histogram:";
    for (uint8_t t = 0; t < 11; ++t)
    {
        if (typeCounts[t])
            std::cout << ' ' << fxElemTypeName(t) << '=' << typeCounts[t];
    }
    if (typeCounts[11])
        std::cout << " unknown=" << typeCounts[11];
    std::cout << "\n";
    if (failed)
        throw std::runtime_error("one or more raw FX files failed validation");
}

void printImpactFxInfo(const fs::path& root, const std::string& name)
{
    const auto info = readImpactFxTableInfo(root, name);
    std::cout << "impactfx/" << info.sourceName << "\n";
    std::cout << "  rows read: " << info.rowsRead << "\n";
    std::cout << "  entries: " << info.entryRows << "\n";
    std::cout << "  comments: " << info.commentRows << "\n";
    std::cout << "  ignored: " << info.ignoredRows << "\n";
    std::cout << "  impact types: " << info.uniqueImpactTypes << "\n";
    std::cout << "  surface types: " << info.uniqueSurfaceTypes << "\n";
    std::cout << "  fx refs: " << info.uniqueFxRefs << "\n";
    if (!info.impactSamples.empty())
    {
        std::cout << "  impact samples:";
        for (const auto& s : info.impactSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (!info.surfaceSamples.empty())
    {
        std::cout << "  surface samples:";
        for (const auto& s : info.surfaceSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    if (!info.fxSamples.empty())
    {
        std::cout << "  fx samples:";
        for (const auto& s : info.fxSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
}

void validateImpactFx(const fs::path& root)
{
    const fs::path dir = root / "raw" / "fx";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/fx does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t entries = 0;
    std::set<std::string> impacts;
    std::set<std::string> surfaces;
    std::set<std::string> fxRefs;

    for (const auto& ent : fs::recursive_directory_iterator(dir))
    {
        if (!ent.is_regular_file() || !impactCsvFileName(ent.path()))
            continue;
        ++checked;
        try
        {
            const auto rel = fs::relative(ent.path(), dir).generic_string();
            const auto info = readImpactFxTableInfo(root, rel);
            entries += info.entryRows;
            for (const auto& s : info.impactTypes)
                impacts.insert(s);
            for (const auto& s : info.surfaceTypes)
                surfaces.insert(s);
            for (const auto& s : info.fxRefs)
                fxRefs.insert(s);
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::cout << "FAIL " << fs::relative(ent.path(), dir).generic_string() << ": " << e.what() << "\n";
        }
    }

    std::cout << "raw/fx impact tables checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "total impact entries: " << entries << "\n";
    std::cout << "unique impact types: " << impacts.size() << "\n";
    std::cout << "unique surface types: " << surfaces.size() << "\n";
    std::cout << "unique fx refs: " << fxRefs.size() << "\n";
    if (failed)
        throw std::runtime_error("one or more impact FX tables failed validation");
}

namespace
{

enum class MenuTokKind
{
    Word,
    String,
    LBrace,
    RBrace
};

struct MenuToken
{
    MenuTokKind kind{};
    std::string text;
    uint32_t line{};
};

bool menuTokenIsValue(const MenuToken& t)
{
    return t.kind == MenuTokKind::Word || t.kind == MenuTokKind::String;
}

std::string menuLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

void pushUniqueLimited(std::vector<std::string>& out, std::set<std::string>& seen, const std::string& value)
{
    if (value.empty())
        return;
    if (seen.insert(value).second)
        out.push_back(value);
}

std::string stripMenuLineComment(const std::string& line)
{
    bool quoted = false;
    bool escaped = false;
    for (size_t i = 0; i + 1 < line.size(); ++i)
    {
        const char c = line[i];
        if (quoted)
        {
            if (escaped)
            {
                escaped = false;
                continue;
            }
            if (c == '\\')
            {
                escaped = true;
                continue;
            }
            if (c == '"')
                quoted = false;
            continue;
        }
        if (c == '"')
        {
            quoted = true;
            continue;
        }
        if (c == '/' && line[i + 1] == '/')
            return line.substr(0, i);
    }
    return line;
}

std::vector<MenuToken> tokenizeMenuText(const std::string& text)
{
    std::vector<MenuToken> out;
    uint32_t line = 1;
    size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (c == '\n')
        {
            ++line;
            ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c)))
        {
            ++i;
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/')
        {
            i += 2;
            while (i < text.size() && text[i] != '\n')
                ++i;
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/'))
            {
                if (text[i] == '\n')
                    ++line;
                ++i;
            }
            if (i + 1 < text.size())
                i += 2;
            continue;
        }
        if (c == '{' || c == '}')
        {
            out.push_back({c == '{' ? MenuTokKind::LBrace : MenuTokKind::RBrace, std::string(1, c), line});
            ++i;
            continue;
        }
        if (c == '"')
        {
            const uint32_t startLine = line;
            ++i;
            std::string value;
            bool escaped = false;
            while (i < text.size())
            {
                const char q = text[i++];
                if (q == '\n')
                    ++line;
                if (escaped)
                {
                    if (q == 'n' || q == 'r')
                        value.push_back(' ');
                    else if (q == 't')
                        value.push_back('\t');
                    else
                        value.push_back(q);
                    escaped = false;
                    continue;
                }
                if (q == '\\')
                {
                    escaped = true;
                    continue;
                }
                if (q == '"')
                    break;
                value.push_back(q);
            }
            out.push_back({MenuTokKind::String, value, startLine});
            continue;
        }

        const uint32_t startLine = line;
        const size_t begin = i;
        while (i < text.size())
        {
            const char w = text[i];
            if (w == '\n' || std::isspace(static_cast<unsigned char>(w)) || w == '{' || w == '}' || w == '"')
                break;
            if (w == '/' && i + 1 < text.size() && (text[i + 1] == '/' || text[i + 1] == '*'))
                break;
            ++i;
        }
        if (i > begin)
            out.push_back({MenuTokKind::Word, text.substr(begin, i - begin), startLine});
        else
            ++i;
    }
    return out;
}

uint32_t countTextLines(const std::string& text)
{
    if (text.empty())
        return 0;
    return static_cast<uint32_t>(std::count(text.begin(), text.end(), '\n') + 1);
}

std::string extractFirstQuoted(const std::string& line)
{
    const auto a = line.find('"');
    if (a == std::string::npos)
        return {};
    bool escaped = false;
    std::string out;
    for (size_t i = a + 1; i < line.size(); ++i)
    {
        const char c = line[i];
        if (escaped)
        {
            out.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\')
        {
            escaped = true;
            continue;
        }
        if (c == '"')
            return out;
        out.push_back(c);
    }
    return {};
}

fs::path resolveMenuPath(const fs::path& root, const std::string& name)
{
    std::vector<fs::path> candidates;
    const fs::path raw = root / "raw";
    const fs::path input(name);
    candidates.push_back(raw / input);
    if (!input.has_extension())
    {
        candidates.push_back(raw / (name + ".menu"));
        candidates.push_back(raw / (name + ".txt"));
        candidates.push_back(raw / "ui_mp" / input);
        candidates.push_back(raw / "ui_mp" / (name + ".menu"));
        candidates.push_back(raw / "ui_mp" / (name + ".txt"));
    }
    for (const auto& c : candidates)
        if (fs::exists(c))
            return c;
    throw std::runtime_error("menu source not found under raw/: " + name);
}

bool menuReferenceExists(const fs::path& root, const std::string& ref)
{
    return fs::exists(root / "raw" / fs::path(ref));
}

bool isMenuMaterialKey(const std::string& key)
{
    const std::string k = menuLower(key);
    return k == "background" || k == "shader" || k == "selectborder" ||
           k == "border" || k == "image" || k == "icon" ||
           k == "highlightshader" || k == "disableimage";
}

bool plausibleMenuMaterialValue(const std::string& v)
{
    if (v.empty())
        return false;
    if (v[0] == '@')
        return false;
    if (v.find(' ') != std::string::npos || v.find(';') != std::string::npos)
        return false;
    if (v.find('(') != std::string::npos || v.find(')') != std::string::npos)
        return false;
    return true;
}

void extractMenuPreprocessorInfo(const fs::path& root, const std::string& text, MenuFileInfo& info,
                                 std::set<std::string>& includeSet, std::set<std::string>& missingSet)
{
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        const std::string t = trim(stripMenuLineComment(line));
        if (t.rfind("#define", 0) == 0)
        {
            ++info.defineCount;
            continue;
        }
        if (t.rfind("#include", 0) == 0)
        {
            const std::string ref = extractFirstQuoted(t);
            if (!ref.empty())
            {
                pushUniqueLimited(info.includeRefs, includeSet, ref);
                if (!menuReferenceExists(root, ref))
                    pushUniqueLimited(info.missingRefs, missingSet, ref);
            }
        }
    }
    info.includeCount = static_cast<uint32_t>(info.includeRefs.size());
}

std::string cleanMenuScalar(std::string text)
{
    text = trim(text);
    while (!text.empty() && (text.front() == '(' || text.front() == ','))
        text.erase(text.begin());
    while (!text.empty() && (text.back() == ';' || text.back() == ',' || text.back() == ')'))
        text.pop_back();
    return trim(text);
}

int32_t menuConstantInt(const std::string& text, int32_t fallback)
{
    const std::string k = menuLower(cleanMenuScalar(text));
    static const std::map<std::string, int32_t> constants = {
        {"item_type_text", 0}, {"item_type_button", 1}, {"item_type_radiobutton", 2},
        {"item_type_checkbox", 3}, {"item_type_editfield", 4}, {"item_type_combo", 5},
        {"item_type_listbox", 6}, {"item_type_model", 7}, {"item_type_ownerdraw", 8},
        {"item_type_numericfield", 9}, {"item_type_slider", 10}, {"item_type_yesno", 11},
        {"item_type_multi", 12}, {"item_type_dvarenum", 13}, {"item_type_bind", 14},
        {"item_type_menumodel", 15}, {"item_type_validfilefield", 16}, {"item_type_decimalfield", 17},
        {"item_type_upreditfield", 18}, {"item_type_game_message_window", 19},
        {"item_align_left", 0}, {"item_align_center", 1}, {"item_align_right", 2},
        {"item_align_top", 4}, {"item_align_middle", 8}, {"item_align_bottom", 12},
        {"item_textstyle_normal", 0}, {"item_textstyle_blink", 1}, {"item_textstyle_shadowed", 3},
        {"item_textstyle_shadowedmore", 6}, {"item_textstyle_monospace", 128},
        {"window_border_none", 0}, {"window_border_full", 1}, {"window_border_horz", 2},
        {"window_border_vert", 3}, {"window_border_kcgradient", 4}, {"window_border_raised", 5},
        {"window_border_sunken", 6},
        {"window_style_empty", 0}, {"window_style_filled", 1}, {"window_style_gradient", 2},
        {"window_style_shader", 3}, {"window_style_teamcolor", 4}, {"window_style_dvar_shader", 5},
        {"window_style_loadbar", 6},
        {"ui_font_default", 0}, {"ui_font_normal", 1}, {"ui_font_big", 2},
        {"ui_font_small", 3}, {"ui_font_bold", 4}, {"ui_font_console", 5}, {"ui_font_objective", 6},
        {"horizontal_align_subleft", 0}, {"horizontal_align_left", 1}, {"horizontal_align_center", 2},
        {"horizontal_align_right", 3}, {"horizontal_align_fullscreen", 4}, {"horizontal_align_noscale", 5},
        {"horizontal_align_to640", 6}, {"horizontal_align_center_safearea", 7}, {"horizontal_align_default", 0},
        {"vertical_align_subtop", 0}, {"vertical_align_top", 1}, {"vertical_align_center", 2},
        {"vertical_align_bottom", 3}, {"vertical_align_fullscreen", 4}, {"vertical_align_noscale", 5},
        {"vertical_align_to480", 6}, {"vertical_align_center_safearea", 7}, {"vertical_align_default", 0},
        {"yes", 1}, {"true", 1}, {"on", 1}, {"no", 0}, {"false", 0}, {"off", 0}
    };
    const auto it = constants.find(k);
    return it == constants.end() ? fallback : it->second;
}

float parseMenuFloatValue(const std::string& text, float fallback = 0.0f)
{
    const std::string cleaned = cleanMenuScalar(text);
    try
    {
        size_t used = 0;
        const float v = std::stof(cleaned, &used);
        return used ? v : fallback;
    }
    catch (...)
    {
        return fallback;
    }
}

int32_t parseMenuIntValue(const std::string& text, int32_t fallback = 0)
{
    const std::string cleaned = cleanMenuScalar(text);
    const int32_t c = menuConstantInt(cleaned, std::numeric_limits<int32_t>::min());
    if (c != std::numeric_limits<int32_t>::min())
        return c;
    try
    {
        size_t used = 0;
        long v = std::stol(cleaned, &used, 0);
        return used ? static_cast<int32_t>(v) : fallback;
    }
    catch (...)
    {
        return fallback;
    }
}

size_t findMenuBlockBegin(const std::vector<MenuToken>& tokens, size_t pos, size_t limit)
{
    while (pos < limit && tokens[pos].kind != MenuTokKind::LBrace)
        ++pos;
    return pos;
}

size_t findMenuBlockEnd(const std::vector<MenuToken>& tokens, size_t lbrace, size_t limit)
{
    if (lbrace >= limit || tokens[lbrace].kind != MenuTokKind::LBrace)
        return lbrace;
    uint32_t depth = 0;
    for (size_t i = lbrace; i < limit; ++i)
    {
        if (tokens[i].kind == MenuTokKind::LBrace)
        {
            ++depth;
            continue;
        }
        if (tokens[i].kind == MenuTokKind::RBrace)
        {
            if (depth == 0 || --depth == 0)
                return i;
        }
    }
    return limit;
}

bool isFirstMenuTokenOnLine(const std::vector<MenuToken>& tokens, size_t index)
{
    if (index >= tokens.size())
        return false;
    const uint32_t line = tokens[index].line;
    for (size_t j = index; j > 0 && tokens[j - 1].line == line; --j)
    {
        if (tokens[j - 1].kind != MenuTokKind::LBrace && tokens[j - 1].kind != MenuTokKind::RBrace)
            return false;
    }
    return true;
}

std::string menuBlockText(const std::vector<MenuToken>& tokens, size_t lbrace, size_t end)
{
    if (lbrace >= end || tokens[lbrace].kind != MenuTokKind::LBrace)
        return {};
    std::string out;
    uint32_t depth = 0;
    for (size_t i = lbrace + 1; i < end; ++i)
    {
        const auto& t = tokens[i];
        if (t.kind == MenuTokKind::LBrace)
        {
            if (!out.empty()) out.push_back(' ');
            out.push_back('{');
            ++depth;
            continue;
        }
        if (t.kind == MenuTokKind::RBrace)
        {
            if (depth == 0)
                break;
            if (!out.empty()) out.push_back(' ');
            out.push_back('}');
            --depth;
            continue;
        }
        if (!out.empty()) out.push_back(' ');
        if (t.kind == MenuTokKind::String)
        {
            out.push_back('"');
            out += t.text;
            out.push_back('"');
        }
        else
        {
            out += t.text;
        }
    }
    return trim(out);
}

std::string parseMenuStringFollowing(const std::vector<MenuToken>& tokens, size_t keyIndex, size_t limit)
{
    if (keyIndex + 1 >= limit)
        return {};
    if (menuTokenIsValue(tokens[keyIndex + 1]))
        return cleanMenuScalar(tokens[keyIndex + 1].text);
    if (tokens[keyIndex + 1].kind == MenuTokKind::LBrace)
    {
        const size_t end = findMenuBlockEnd(tokens, keyIndex + 1, limit);
        return menuBlockText(tokens, keyIndex + 1, end);
    }
    return {};
}

std::array<float, 4> parseMenuColorFollowing(const std::vector<MenuToken>& tokens, size_t keyIndex, size_t limit, const std::array<float, 4>& fallback)
{
    std::array<float, 4> c = fallback;
    size_t j = keyIndex + 1;
    for (size_t n = 0; n < 4 && j < limit; ++j)
    {
        if (!menuTokenIsValue(tokens[j]))
            break;
        c[n] = parseMenuFloatValue(tokens[j].text, c[n]);
        ++n;
    }
    return c;
}

void parseMenuRectFollowing(MenuWindowSourceInfo& w, const std::vector<MenuToken>& tokens, size_t keyIndex, size_t limit)
{
    size_t j = keyIndex + 1;
    for (size_t n = 0; n < 4 && j < limit; ++j)
    {
        if (!menuTokenIsValue(tokens[j]))
            return;
        w.rect[n] = parseMenuFloatValue(tokens[j].text, w.rect[n]);
        ++n;
    }
    w.hasRect = true;
    if (j < limit && menuTokenIsValue(tokens[j]))
        w.rectAlign[0] = parseMenuIntValue(tokens[j++].text, w.rectAlign[0]);
    if (j < limit && menuTokenIsValue(tokens[j]))
        w.rectAlign[1] = parseMenuIntValue(tokens[j].text, w.rectAlign[1]);
}

int32_t parseMenuIntFollowing(const std::vector<MenuToken>& tokens, size_t keyIndex, size_t limit, int32_t fallback = 0)
{
    if (keyIndex + 1 >= limit || !menuTokenIsValue(tokens[keyIndex + 1]))
        return fallback;
    return parseMenuIntValue(tokens[keyIndex + 1].text, fallback);
}

float parseMenuFloatFollowing(const std::vector<MenuToken>& tokens, size_t keyIndex, size_t limit, float fallback = 0.0f)
{
    if (keyIndex + 1 >= limit || !menuTokenIsValue(tokens[keyIndex + 1]))
        return fallback;
    return parseMenuFloatValue(tokens[keyIndex + 1].text, fallback);
}

void menuAddMaterialRef(MenuFileInfo& info, std::set<std::string>& materialSet, const std::string& mat)
{
    if (plausibleMenuMaterialValue(mat))
        pushUniqueLimited(info.materialRefs, materialSet, mat);
}

void menuAddSoundRef(MenuFileInfo& info, std::set<std::string>& soundSet, const std::string& snd)
{
    if (!snd.empty() && snd.find(' ') == std::string::npos && snd[0] != '@')
        pushUniqueLimited(info.soundRefs, soundSet, snd);
}

void menuCountScriptString(MenuFileInfo& info, const std::string& value, bool item)
{
    if (value.empty())
        return;
    if (item)
        ++info.itemScriptStringCount;
    else
        ++info.menuScriptStringCount;
}

void parseMenuWindowField(MenuWindowSourceInfo& w,
                          const std::vector<MenuToken>& tokens,
                          size_t i,
                          size_t limit,
                          MenuFileInfo& info,
                          std::set<std::string>& materialSet)
{
    const std::string key = menuLower(tokens[i].text);
    if (key == "name") w.name = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "group") w.group = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "rect") parseMenuRectFollowing(w, tokens, i, limit);
    else if (key == "style") w.style = parseMenuIntFollowing(tokens, i, limit, w.style);
    else if (key == "border") w.border = parseMenuIntFollowing(tokens, i, limit, w.border);
    else if (key == "bordersize") w.borderSize = parseMenuFloatFollowing(tokens, i, limit, w.borderSize);
    else if (key == "ownerdraw") w.ownerDraw = parseMenuIntFollowing(tokens, i, limit, w.ownerDraw);
    else if (key == "ownerdrawflag" || key == "ownerdrawflags") w.ownerDrawFlags |= parseMenuIntFollowing(tokens, i, limit, 0);
    else if (key == "forecolor") w.foreColor = parseMenuColorFollowing(tokens, i, limit, w.foreColor);
    else if (key == "backcolor") w.backColor = parseMenuColorFollowing(tokens, i, limit, w.backColor);
    else if (key == "bordercolor") w.borderColor = parseMenuColorFollowing(tokens, i, limit, w.borderColor);
    else if (key == "outlinecolor") w.outlineColor = parseMenuColorFollowing(tokens, i, limit, w.outlineColor);
    else if (key == "background" || key == "shader" || key == "image" || key == "icon")
    {
        w.background = parseMenuStringFollowing(tokens, i, limit);
        menuAddMaterialRef(info, materialSet, w.background);
    }
    else if (key == "visible")
    {
        const int32_t v = parseMenuIntFollowing(tokens, i, limit, 1);
        if (v)
            w.dynamicFlags |= 0x4;
    }
    else if (key == "decoration") w.staticFlags |= 0x100000;
    else if (key == "popup") w.staticFlags |= 0x1000000;
    else if (key == "outofboundsclick") w.staticFlags |= 0x2000000;
    else if (key == "legacysplitscreenscale") w.staticFlags |= 0x4000000;
    else if (key == "hiddenduringscope") w.staticFlags |= 0x20000000;
    else if (key == "hiddenduringflashbang") w.staticFlags |= 0x10000000;
    else if (key == "hiddenduringui") w.staticFlags |= 0x40000000;
    else if (key == "notselectable") w.staticFlags |= 0x200000;
    else if (key == "autowrapped") w.staticFlags |= 0x800000;
    else if (key == "noscrollbars") w.staticFlags |= 0x400000;
    else if (key == "horizontalscroll") w.staticFlags |= 0x100000;
}

void parseMenuItemField(MenuItemSourceInfo& item,
                        const std::vector<MenuToken>& tokens,
                        size_t i,
                        size_t limit,
                        MenuFileInfo& info,
                        std::set<std::string>& materialSet,
                        std::set<std::string>& soundSet)
{
    const std::string key = menuLower(tokens[i].text);
    parseMenuWindowField(item.window, tokens, i, limit, info, materialSet);
    if (key == "text")
    {
        item.text = parseMenuStringFollowing(tokens, i, limit);
        menuCountScriptString(info, item.text, true);
    }
    else if (key == "focussound")
    {
        item.focusSound = parseMenuStringFollowing(tokens, i, limit);
        menuAddSoundRef(info, soundSet, item.focusSound);
    }
    else if (key == "mouseentertext") item.mouseEnterText = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "mouseexittext") item.mouseExitText = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "mouseenter") item.mouseEnter = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "mouseexit") item.mouseExit = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "action") item.action = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "accept") item.onAccept = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "onaccept") item.onAccept = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "onfocus") item.onFocus = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "leavefocus") item.leaveFocus = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "dvar") item.dvar = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "dvartest") item.dvarTest = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "enabledvar") item.enableDvar = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "type") { item.type = parseMenuIntFollowing(tokens, i, limit, item.type); if (!item.dataType) item.dataType = item.type; }
    else if (key == "datatype") item.dataType = parseMenuIntFollowing(tokens, i, limit, item.dataType);
    else if (key == "align") item.alignment = parseMenuIntFollowing(tokens, i, limit, item.alignment);
    else if (key == "textfont" || key == "font") item.fontEnum = parseMenuIntFollowing(tokens, i, limit, item.fontEnum);
    else if (key == "textalign") item.textAlignMode = parseMenuIntFollowing(tokens, i, limit, item.textAlignMode);
    else if (key == "textalignx") item.textalignx = parseMenuFloatFollowing(tokens, i, limit, item.textalignx);
    else if (key == "textaligny") item.textaligny = parseMenuFloatFollowing(tokens, i, limit, item.textaligny);
    else if (key == "textscale") item.textscale = parseMenuFloatFollowing(tokens, i, limit, item.textscale);
    else if (key == "textstyle") item.textStyle = parseMenuIntFollowing(tokens, i, limit, item.textStyle);
    else if (key == "gamemsgwindowindex") item.gameMsgWindowIndex = parseMenuIntFollowing(tokens, i, limit, item.gameMsgWindowIndex);
    else if (key == "gamemsgwindowmode") item.gameMsgWindowMode = parseMenuIntFollowing(tokens, i, limit, item.gameMsgWindowMode);
    else if (key == "itemflags") item.itemFlags |= parseMenuIntFollowing(tokens, i, limit, 0);
    else if (key == "dvarflags") item.dvarFlags |= parseMenuIntFollowing(tokens, i, limit, 0);
    else if (key == "special" || key == "feeder") item.special = parseMenuFloatFollowing(tokens, i, limit, item.special);
    else if (key == "imagetrack") item.imageTrack = parseMenuIntFollowing(tokens, i, limit, item.imageTrack);
}

MenuItemSourceInfo parseMenuItemBlock(const std::vector<MenuToken>& tokens,
                                      size_t itemDefIndex,
                                      size_t lbrace,
                                      size_t end,
                                      MenuFileInfo& info,
                                      std::set<std::string>& materialSet,
                                      std::set<std::string>& soundSet)
{
    MenuItemSourceInfo item{};
    item.line = tokens[itemDefIndex].line;
    item.window.borderSize = 1.0f;
    item.window.foreColor = {{1.0f, 1.0f, 1.0f, 1.0f}};
    uint32_t depth = 0;
    for (size_t i = lbrace + 1; i < end; ++i)
    {
        if (tokens[i].kind == MenuTokKind::LBrace) { ++depth; continue; }
        if (tokens[i].kind == MenuTokKind::RBrace) { if (depth) --depth; continue; }
        if (depth == 0 && tokens[i].kind == MenuTokKind::Word && isFirstMenuTokenOnLine(tokens, i))
            parseMenuItemField(item, tokens, i, end, info, materialSet, soundSet);
    }
    if (item.dataType == 0)
        item.dataType = item.type;
    if (!item.window.background.empty())
        ++info.itemBackgroundHandleCount;
    if (!item.focusSound.empty())
        ++info.focusSoundHandleCount;
    return item;
}

void parseMenuDefField(MenuDefSourceInfo& def,
                       const std::vector<MenuToken>& tokens,
                       size_t i,
                       size_t limit,
                       MenuFileInfo& info,
                       std::set<std::string>& materialSet,
                       std::set<std::string>& soundSet)
{
    const std::string key = menuLower(tokens[i].text);
    parseMenuWindowField(def.window, tokens, i, limit, info, materialSet);
    if (key == "name")
    {
        def.name = parseMenuStringFollowing(tokens, i, limit);
        def.window.name = def.name;
    }
    else if (key == "font") def.font = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "fullscreen") def.fullScreen = parseMenuIntFollowing(tokens, i, limit, def.fullScreen);
    else if (key == "fontindex") def.fontIndex = parseMenuIntFollowing(tokens, i, limit, def.fontIndex);
    else if (key == "fadecycle") def.fadeCycle = parseMenuIntFollowing(tokens, i, limit, def.fadeCycle);
    else if (key == "fadeclamp") def.fadeClamp = parseMenuFloatFollowing(tokens, i, limit, def.fadeClamp);
    else if (key == "fadeamount") def.fadeAmount = parseMenuFloatFollowing(tokens, i, limit, def.fadeAmount);
    else if (key == "fadeinamount") def.fadeInAmount = parseMenuFloatFollowing(tokens, i, limit, def.fadeInAmount);
    else if (key == "blurworld") def.blurRadius = parseMenuFloatFollowing(tokens, i, limit, def.blurRadius);
    else if (key == "onopen") { def.onOpen = parseMenuStringFollowing(tokens, i, limit); menuCountScriptString(info, def.onOpen, false); }
    else if (key == "onclose") { def.onClose = parseMenuStringFollowing(tokens, i, limit); menuCountScriptString(info, def.onClose, false); }
    else if (key == "onesc") { def.onESC = parseMenuStringFollowing(tokens, i, limit); menuCountScriptString(info, def.onESC, false); }
    else if (key == "allowedbinding") def.allowedBinding = parseMenuStringFollowing(tokens, i, limit);
    else if (key == "soundloop" || key == "soundname")
    {
        def.soundName = parseMenuStringFollowing(tokens, i, limit);
        menuAddSoundRef(info, soundSet, def.soundName);
    }
    else if (key == "focuscolor") def.focusColor = parseMenuColorFollowing(tokens, i, limit, def.focusColor);
    else if (key == "disablecolor") def.disableColor = parseMenuColorFollowing(tokens, i, limit, def.disableColor);
    else if (key == "imagetrack") def.imageTrack = parseMenuIntFollowing(tokens, i, limit, def.imageTrack);
}

MenuDefSourceInfo parseMenuDefBlock(const std::vector<MenuToken>& tokens,
                                    size_t menuDefIndex,
                                    size_t lbrace,
                                    size_t end,
                                    const std::string& sourceName,
                                    const fs::path& sourcePath,
                                    MenuFileInfo& info,
                                    std::set<std::string>& materialSet,
                                    std::set<std::string>& soundSet)
{
    MenuDefSourceInfo def{};
    def.line = tokens[menuDefIndex].line;
    def.sourceName = sourceName;
    def.sourcePath = sourcePath;
    def.window.borderSize = 1.0f;
    def.window.foreColor = {{1.0f, 1.0f, 1.0f, 1.0f}};
    def.focusColor = {{1.0f, 1.0f, 1.0f, 1.0f}};
    uint32_t depth = 0;
    for (size_t i = lbrace + 1; i < end; ++i)
    {
        if (tokens[i].kind == MenuTokKind::LBrace) { ++depth; continue; }
        if (tokens[i].kind == MenuTokKind::RBrace) { if (depth) --depth; continue; }
        if (depth == 0 && tokens[i].kind == MenuTokKind::Word && isFirstMenuTokenOnLine(tokens, i))
        {
            const std::string key = menuLower(tokens[i].text);
            if (key == "itemdef")
            {
                const size_t itemLBrace = findMenuBlockBegin(tokens, i + 1, end);
                if (itemLBrace < end)
                {
                    const size_t itemEnd = findMenuBlockEnd(tokens, itemLBrace, end);
                    if (itemEnd < end)
                    {
                        def.items.push_back(parseMenuItemBlock(tokens, i, itemLBrace, itemEnd, info, materialSet, soundSet));
                        i = itemEnd;
                    }
                }
            }
            else
            {
                parseMenuDefField(def, tokens, i, end, info, materialSet, soundSet);
            }
        }
    }
    if (!def.name.empty())
        def.window.name = def.name;
    if (!def.window.background.empty())
        ++info.menuBackgroundHandleCount;
    return def;
}

void extractMenuTokenInfo(const fs::path& root, const std::vector<MenuToken>& tokens, MenuFileInfo& info,
                          std::set<std::string>& menuNameSet, std::set<std::string>& loadMenuSet,
                          std::set<std::string>& localizeSet, std::set<std::string>& materialSet,
                          std::set<std::string>& soundSet,
                          std::set<std::string>& missingSet)
{
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        const auto& t = tokens[i];
        if (t.kind != MenuTokKind::Word || !isFirstMenuTokenOnLine(tokens, i))
            continue;
        const std::string key = menuLower(t.text);
        if (key == "assetglobaldef")
        {
            ++info.assetGlobalDefCount;
        }
        else if (key == "itemdef")
        {
            ++info.itemDefCount;
        }
        else if (key == "menudef")
        {
            ++info.menuDefCount;
            const size_t blockBegin = findMenuBlockBegin(tokens, i + 1, tokens.size());
            if (blockBegin < tokens.size())
            {
                const size_t blockEnd = findMenuBlockEnd(tokens, blockBegin, tokens.size());
                if (blockEnd < tokens.size())
                {
                    MenuDefSourceInfo def = parseMenuDefBlock(tokens, i, blockBegin, blockEnd, info.sourceName, info.sourcePath, info, materialSet, soundSet);
                    if (!def.name.empty())
                        pushUniqueLimited(info.menuNames, menuNameSet, def.name);
                    info.parsedMenus.push_back(std::move(def));
                }
            }
        }
        else if (key == "loadmenu")
        {
            ++info.loadMenuCount;
            for (size_t j = i + 1; j < std::min(tokens.size(), i + 8); ++j)
            {
                if (tokens[j].kind == MenuTokKind::String)
                {
                    pushUniqueLimited(info.loadMenuRefs, loadMenuSet, tokens[j].text);
                    if (!menuReferenceExists(root, tokens[j].text))
                        pushUniqueLimited(info.missingRefs, missingSet, tokens[j].text);
                    break;
                }
            }
        }

        if (isMenuMaterialKey(t.text) && i + 1 < tokens.size() && menuTokenIsValue(tokens[i + 1]) &&
            plausibleMenuMaterialValue(tokens[i + 1].text))
        {
            pushUniqueLimited(info.materialRefs, materialSet, tokens[i + 1].text);
        }
    }

    uint32_t parsedItems = 0;
    uint32_t menusWithItems = 0;
    for (const auto& def : info.parsedMenus)
    {
        parsedItems += static_cast<uint32_t>(def.items.size());
        if (!def.items.empty())
            ++menusWithItems;
    }
    info.parsedMenuDefCount = static_cast<uint32_t>(info.parsedMenus.size());
    info.parsedItemDefCount = parsedItems;
    info.menusWithParsedItems = menusWithItems;
    if (parsedItems > info.itemDefCount)
        info.itemDefCount = parsedItems;

    for (const auto& t : tokens)
    {
        if (t.kind == MenuTokKind::String && !t.text.empty() && t.text[0] == '@')
            pushUniqueLimited(info.localizeRefs, localizeSet, t.text);
    }

    info.localizeRefCount = static_cast<uint32_t>(info.localizeRefs.size());
    info.materialRefCount = static_cast<uint32_t>(info.materialRefs.size());
    info.soundRefCount = static_cast<uint32_t>(info.soundRefs.size());
}

void printStringSamples(const char* label, const std::vector<std::string>& values, size_t limit = 10)
{
    if (values.empty())
        return;
    std::cout << "  " << label << ':';
    for (size_t i = 0; i < std::min(values.size(), limit); ++i)
        std::cout << " [" << values[i] << "]";
    if (values.size() > limit)
        std::cout << " ... total=" << values.size();
    std::cout << "\n";
}

bool isMenuLikeFile(const fs::path& p)
{
    const std::string ext = menuLower(p.extension().generic_string());
    return ext == ".menu" || ext == ".inc" || ext == ".txt";
}

} // namespace

MenuFileInfo readMenuFileInfo(const fs::path& root, const std::string& name)
{
    const fs::path path = resolveMenuPath(root, name);
    const auto bytes = readFile(path);
    const std::string text(bytes.begin(), bytes.end());

    MenuFileInfo info;
    info.sourcePath = path;
    info.sourceName = fs::relative(path, root / "raw").generic_string();
    info.fileBytes = bytes.size();
    info.lineCount = countTextLines(text);

    std::set<std::string> includeSet;
    std::set<std::string> menuNameSet;
    std::set<std::string> loadMenuSet;
    std::set<std::string> localizeSet;
    std::set<std::string> materialSet;
    std::set<std::string> soundSet;
    std::set<std::string> missingSet;

    extractMenuPreprocessorInfo(root, text, info, includeSet, missingSet);
    const auto tokens = tokenizeMenuText(text);
    extractMenuTokenInfo(root, tokens, info, menuNameSet, loadMenuSet, localizeSet, materialSet, soundSet, missingSet);

    uint32_t missingIncludes = 0;
    for (const auto& ref : info.includeRefs)
        if (!menuReferenceExists(root, ref))
            ++missingIncludes;
    uint32_t missingLoadMenus = 0;
    for (const auto& ref : info.loadMenuRefs)
        if (!menuReferenceExists(root, ref))
            ++missingLoadMenus;
    info.missingIncludeCount = missingIncludes;
    info.missingLoadMenuCount = missingLoadMenus;
    return info;
}

void printMenuFileInfo(const fs::path& root, const std::string& name)
{
    const auto info = readMenuFileInfo(root, name);
    std::cout << "menufile/" << info.sourceName << "\n";
    std::cout << "  bytes: " << info.fileBytes << "\n";
    std::cout << "  lines: " << info.lineCount << "\n";
    std::cout << "  includes: " << info.includeCount << "\n";
    std::cout << "  defines: " << info.defineCount << "\n";
    std::cout << "  assetGlobalDef blocks: " << info.assetGlobalDefCount << "\n";
    std::cout << "  menuDef blocks: " << info.menuDefCount << "\n";
    std::cout << "  itemDef blocks: " << info.itemDefCount << "\n";
    std::cout << "  parsed menuDef blocks: " << info.parsedMenuDefCount << "\n";
    std::cout << "  parsed itemDef blocks: " << info.parsedItemDefCount << "\n";
    std::cout << "  menus with parsed items: " << info.menusWithParsedItems << "\n";
    std::cout << "  menu background handles: " << info.menuBackgroundHandleCount << "\n";
    std::cout << "  item background handles: " << info.itemBackgroundHandleCount << "\n";
    std::cout << "  focus sound handles: " << info.focusSoundHandleCount << "\n";
    std::cout << "  menu XString fields: " << info.menuScriptStringCount << "\n";
    std::cout << "  item XString fields: " << info.itemScriptStringCount << "\n";
    std::cout << "  loadMenu refs: " << info.loadMenuCount << "\n";
    std::cout << "  localize refs: " << info.localizeRefCount << "\n";
    std::cout << "  material-like refs: " << info.materialRefCount << "\n";
    std::cout << "  sound alias refs: " << info.soundRefCount << "\n";
    std::cout << "  missing include refs: " << info.missingIncludeCount << "\n";
    std::cout << "  missing loadMenu refs: " << info.missingLoadMenuCount << "\n";
    printStringSamples("menu names", info.menuNames);
    printStringSamples("loadMenu samples", info.loadMenuRefs);
    printStringSamples("include samples", info.includeRefs);
    printStringSamples("localize samples", info.localizeRefs);
    printStringSamples("material-like samples", info.materialRefs);
    printStringSamples("sound alias samples", info.soundRefs);
    printStringSamples("missing ref samples", info.missingRefs);
    if (!info.parsedMenus.empty())
    {
        std::cout << "  parsed menu samples:";
        for (size_t i = 0; i < std::min<size_t>(info.parsedMenus.size(), 6); ++i)
            std::cout << " [" << info.parsedMenus[i].name << " items=" << info.parsedMenus[i].items.size() << "]";
        if (info.parsedMenus.size() > 6)
            std::cout << " ... total=" << info.parsedMenus.size();
        std::cout << "\n";
    }
}

void validateMenuFiles(const fs::path& root)
{
    const fs::path dir = root / "raw" / "ui_mp";
    if (!fs::exists(dir))
        throw std::runtime_error("raw/ui_mp does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    uint64_t menuDefs = 0;
    uint64_t itemDefs = 0;
    uint64_t parsedMenuDefs = 0;
    uint64_t parsedItemDefs = 0;
    uint64_t menusWithItems = 0;
    uint64_t menuBackgroundHandles = 0;
    uint64_t itemBackgroundHandles = 0;
    uint64_t focusSoundHandles = 0;
    uint64_t menuXStrings = 0;
    uint64_t itemXStrings = 0;
    uint64_t loadMenus = 0;
    uint64_t includes = 0;
    uint64_t missingIncludes = 0;
    uint64_t missingLoadMenus = 0;
    std::set<std::string> uniqueMenus;
    std::set<std::string> uniqueLoadMenus;
    std::set<std::string> uniqueIncludes;
    std::set<std::string> uniqueLocalize;
    std::set<std::string> uniqueMaterials;
    std::set<std::string> uniqueSounds;

    for (const auto& ent : fs::recursive_directory_iterator(dir))
    {
        if (!ent.is_regular_file() || !isMenuLikeFile(ent.path()))
            continue;
        ++checked;
        try
        {
            const std::string rel = fs::relative(ent.path(), root / "raw").generic_string();
            const auto info = readMenuFileInfo(root, rel);
            menuDefs += info.menuDefCount;
            itemDefs += info.itemDefCount;
            parsedMenuDefs += info.parsedMenuDefCount;
            parsedItemDefs += info.parsedItemDefCount;
            menusWithItems += info.menusWithParsedItems;
            menuBackgroundHandles += info.menuBackgroundHandleCount;
            itemBackgroundHandles += info.itemBackgroundHandleCount;
            focusSoundHandles += info.focusSoundHandleCount;
            menuXStrings += info.menuScriptStringCount;
            itemXStrings += info.itemScriptStringCount;
            loadMenus += info.loadMenuCount;
            includes += info.includeCount;
            missingIncludes += info.missingIncludeCount;
            missingLoadMenus += info.missingLoadMenuCount;
            uniqueMenus.insert(info.menuNames.begin(), info.menuNames.end());
            uniqueLoadMenus.insert(info.loadMenuRefs.begin(), info.loadMenuRefs.end());
            uniqueIncludes.insert(info.includeRefs.begin(), info.includeRefs.end());
            uniqueLocalize.insert(info.localizeRefs.begin(), info.localizeRefs.end());
            uniqueMaterials.insert(info.materialRefs.begin(), info.materialRefs.end());
            uniqueSounds.insert(info.soundRefs.begin(), info.soundRefs.end());
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::cout << "FAIL " << fs::relative(ent.path(), dir).generic_string() << ": " << e.what() << "\n";
        }
    }

    std::cout << "raw/ui_mp menu-like files checked: " << checked << ", failed: " << failed << "\n";
    std::cout << "total menuDef blocks: " << menuDefs << "\n";
    std::cout << "total itemDef blocks: " << itemDefs << "\n";
    std::cout << "parsed menuDef blocks: " << parsedMenuDefs << "\n";
    std::cout << "parsed itemDef blocks: " << parsedItemDefs << "\n";
    std::cout << "menus with parsed items: " << menusWithItems << "\n";
    std::cout << "menu background handles: " << menuBackgroundHandles << "\n";
    std::cout << "item background handles: " << itemBackgroundHandles << "\n";
    std::cout << "focus sound handles: " << focusSoundHandles << "\n";
    std::cout << "menu XString fields: " << menuXStrings << "\n";
    std::cout << "item XString fields: " << itemXStrings << "\n";
    std::cout << "total loadMenu refs: " << loadMenus << "\n";
    std::cout << "total include refs: " << includes << "\n";
    std::cout << "unique menu names: " << uniqueMenus.size() << "\n";
    std::cout << "unique loadMenu refs: " << uniqueLoadMenus.size() << "\n";
    std::cout << "unique include refs: " << uniqueIncludes.size() << "\n";
    std::cout << "unique localize refs: " << uniqueLocalize.size() << "\n";
    std::cout << "unique material-like refs: " << uniqueMaterials.size() << "\n";
    std::cout << "unique sound alias refs: " << uniqueSounds.size() << "\n";
    std::cout << "missing include refs: " << missingIncludes << "\n";
    std::cout << "missing loadMenu refs: " << missingLoadMenus << "\n";
    if (failed)
        throw std::runtime_error("one or more menu files failed validation");
}


namespace
{

enum class GdtTokKind
{
    Word,
    String,
    LBrace,
    RBrace,
    LParen,
    RParen
};

struct GdtToken
{
    GdtTokKind kind{};
    std::string text;
    uint32_t line{};
};

std::vector<GdtToken> tokenizeGdtText(const std::string& text, const fs::path& path)
{
    std::vector<GdtToken> out;
    uint32_t line = 1;
    size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (c == '\n')
        {
            ++line;
            ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c)))
        {
            ++i;
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/')
        {
            i += 2;
            while (i < text.size() && text[i] != '\n')
                ++i;
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/'))
            {
                if (text[i] == '\n')
                    ++line;
                ++i;
            }
            if (i + 1 >= text.size())
                throw std::runtime_error(path.string() + ": unterminated block comment in GDT");
            i += 2;
            continue;
        }
        if (c == '{' || c == '}' || c == '(' || c == ')')
        {
            GdtTokKind kind = GdtTokKind::LBrace;
            if (c == '}') kind = GdtTokKind::RBrace;
            else if (c == '(') kind = GdtTokKind::LParen;
            else if (c == ')') kind = GdtTokKind::RParen;
            out.push_back({kind, std::string(1, c), line});
            ++i;
            continue;
        }
        if (c == '"')
        {
            const uint32_t startLine = line;
            ++i;
            std::string value;
            bool escaped = false;
            bool closed = false;
            while (i < text.size())
            {
                const char q = text[i++];
                if (q == '\n')
                    ++line;
                if (escaped)
                {
                    if (q == 'n' || q == 'r')
                        value.push_back(' ');
                    else if (q == 't')
                        value.push_back('\t');
                    else
                        value.push_back(q);
                    escaped = false;
                    continue;
                }
                if (q == '\\')
                {
                    escaped = true;
                    continue;
                }
                if (q == '"')
                {
                    closed = true;
                    break;
                }
                value.push_back(q);
            }
            if (!closed)
                throw std::runtime_error(path.string() + ": unterminated string in GDT");
            out.push_back({GdtTokKind::String, value, startLine});
            continue;
        }

        const uint32_t startLine = line;
        const size_t begin = i;
        while (i < text.size())
        {
            const char w = text[i];
            if (w == '\n' || std::isspace(static_cast<unsigned char>(w)) || w == '{' || w == '}' ||
                w == '(' || w == ')' || w == '"')
                break;
            if (w == '/' && i + 1 < text.size() && (text[i + 1] == '/' || text[i + 1] == '*'))
                break;
            ++i;
        }
        if (i > begin)
            out.push_back({GdtTokKind::Word, text.substr(begin, i - begin), startLine});
        else
            ++i;
    }
    return out;
}

bool gdtTokenIsValue(const GdtToken& t)
{
    return t.kind == GdtTokKind::Word || t.kind == GdtTokKind::String;
}

const GdtToken& requireGdtToken(const std::vector<GdtToken>& tokens, size_t pos, GdtTokKind kind,
                                const fs::path& path, const char* what)
{
    if (pos >= tokens.size())
        throw std::runtime_error(path.string() + ": unexpected EOF while parsing GDT, expected " + what);
    if (tokens[pos].kind != kind)
        throw std::runtime_error(path.string() + ": line " + std::to_string(tokens[pos].line) +
                                 ": expected " + what + ", got '" + tokens[pos].text + "'");
    return tokens[pos];
}

std::vector<GdtObjectInfo> parseGdtObjects(const fs::path& path)
{
    const auto bytes = readFile(path);
    const std::string text(bytes.begin(), bytes.end());
    const auto tokens = tokenizeGdtText(text, path);
    std::vector<GdtObjectInfo> objects;
    size_t i = 0;
    if (i < tokens.size() && tokens[i].kind == GdtTokKind::LBrace)
        ++i;

    while (i < tokens.size())
    {
        if (tokens[i].kind == GdtTokKind::RBrace)
        {
            ++i;
            break;
        }
        if (!gdtTokenIsValue(tokens[i]))
            throw std::runtime_error(path.string() + ": line " + std::to_string(tokens[i].line) +
                                     ": expected object name in GDT");
        GdtObjectInfo obj;
        obj.name = tokens[i++].text;
        requireGdtToken(tokens, i++, GdtTokKind::LParen, path, "(");
        if (i >= tokens.size() || !gdtTokenIsValue(tokens[i]))
            throw std::runtime_error(path.string() + ": expected GDF name for object " + obj.name);
        obj.gdf = tokens[i++].text;
        requireGdtToken(tokens, i++, GdtTokKind::RParen, path, ")");
        requireGdtToken(tokens, i++, GdtTokKind::LBrace, path, "{");
        while (i < tokens.size() && tokens[i].kind != GdtTokKind::RBrace)
        {
            if (!gdtTokenIsValue(tokens[i]))
                throw std::runtime_error(path.string() + ": line " + std::to_string(tokens[i].line) +
                                         ": expected field key in object " + obj.name);
            const std::string key = tokens[i++].text;
            if (i >= tokens.size() || !gdtTokenIsValue(tokens[i]))
                throw std::runtime_error(path.string() + ": line " + std::to_string(tokens[i - 1].line) +
                                         ": expected field value after " + key + " in object " + obj.name);
            obj.fields[key] = tokens[i++].text;
        }
        requireGdtToken(tokens, i++, GdtTokKind::RBrace, path, "}");
        objects.push_back(std::move(obj));
    }
    return objects;
}

const std::vector<GdtObjectInfo>& cachedGdtObjects(const fs::path& path)
{
    static std::map<std::string, std::vector<GdtObjectInfo>> cache;
    const std::string key = fs::absolute(path).generic_string();
    const auto it = cache.find(key);
    if (it != cache.end())
        return it->second;
    return cache.emplace(key, parseGdtObjects(path)).first->second;
}

std::string fieldOrEmpty(const GdtObjectInfo& obj, const std::string& key)
{
    const auto it = obj.fields.find(key);
    return it == obj.fields.end() ? std::string() : it->second;
}

std::vector<std::string> splitWeaponList(const std::string& value)
{
    std::vector<std::string> out;
    std::istringstream ss(value);
    std::string tok;
    while (ss >> tok)
    {
        tok = lowerAscii(trim(tok));
        if (!tok.empty() && std::find(out.begin(), out.end(), tok) == out.end())
            out.push_back(tok);
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> splitWeaponSoundMap(const std::string& value)
{
    std::vector<std::pair<std::string, std::string>> out;
    std::istringstream ss(value);
    std::string key;
    std::string val;
    while (ss >> key >> val)
    {
        key = lowerAscii(trim(key));
        val = lowerAscii(trim(val));
        if (!key.empty() && !val.empty())
            out.emplace_back(key, val);
    }
    return out;
}

bool allCharsOf(const std::string& value, const std::string& chars)
{
    if (value.empty())
        return false;
    for (const char c : value)
        if (chars.find(c) == std::string::npos)
            return false;
    return true;
}

bool plausibleWeaponAssetValue(const std::string& value)
{
    const std::string t = trim(value);
    if (t.empty())
        return false;
    const std::string l = lowerAscii(t);
    if (l == "none" || l == "null" || l == "null.wav" || l == "default" || l == "no" || l == "yes")
        return false;
    if (allCharsOf(t, "+-.0123456789"))
        return false;
    if (t.find(':') != std::string::npos)
        return false;
    return true;
}

bool isWeaponModelKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    if (k == "ishandmodeloverridable")
        return false;
    return k == "handmodel" || k == "worldclipmodel" || k == "rocketmodel" ||
           k == "knifemodel" || k == "worldknifemodel" || k == "projectilemodel" ||
           k.rfind("gunmodel", 0) == 0 || k.rfind("worldmodel", 0) == 0;
}

bool isWeaponAnimKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    return k.size() >= 4 && k.substr(k.size() - 4) == "anim" && k != "playeranim" && k != "playeranimtype";
}

bool isWeaponSoundKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    return (k.size() >= 5 && k.substr(k.size() - 5) == "sound") ||
           (k.size() >= 11 && k.substr(k.size() - 11) == "soundplayer");
}

const std::array<const char*, 29> kWeaponSurfaceSoundSuffixes{{
    "default", "bark", "brick", "carpet", "cloth", "concrete", "dirt", "flesh", "foliage",
    "glass", "grass", "gravel", "ice", "metal", "mud", "paper", "plaster", "rock",
    "sand", "snow", "water", "wood", "asphalt", "ceramic", "plastic", "rubber",
    "cushion", "fruit", "paintedmetal"
}};


std::array<std::string, 29> resolveWeaponBounceSoundAliases(const std::string& prefix,
                                                            const std::set<std::string>& aliasNames,
                                                            uint32_t& resolvedCount,
                                                            uint32_t& defaultFallbackCount,
                                                            uint32_t& missingCount)
{
    std::array<std::string, 29> refs{};
    resolvedCount = 0;
    defaultFallbackCount = 0;
    missingCount = 0;

    const std::string base = trim(prefix);
    if (base.empty())
        return refs;

    const std::string defaultAlias = base + "_default";
    const bool haveAliasSet = !aliasNames.empty();
    const bool haveDefault = haveAliasSet && aliasNames.count(defaultAlias) != 0;
    for (size_t i = 0; i < kWeaponSurfaceSoundSuffixes.size(); ++i)
    {
        const std::string surfaceAlias = base + "_" + kWeaponSurfaceSoundSuffixes[i];
        if (!haveAliasSet || aliasNames.count(surfaceAlias))
        {
            refs[i] = surfaceAlias;
        }
        else if (haveDefault)
        {
            refs[i] = defaultAlias;
            ++defaultFallbackCount;
        }

        if (!refs[i].empty())
            ++resolvedCount;
        else
            ++missingCount;
    }
    return refs;
}

bool isWeaponFxKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    return k.size() >= 6 && k.substr(k.size() - 6) == "effect" &&
           k != "projexplosioneffectforcenormalup";
}

bool isWeaponMaterialKey(const std::string& key)
{
    const std::string k = lowerAscii(key);
    return k == "adsoverlayshader" || k == "adsoverlayshaderlowres" || k == "hudicon" ||
           k == "killicon" || k == "dpadicon" || k == "ammocountericon" ||
           k == "reticlecenter" || k == "reticleside";
}

std::string normalizeFxReference(std::string value)
{
    for (char& c : value)
        if (c == '\\')
            c = '/';
    if (value.rfind("fx/", 0) == 0)
        value.erase(0, 3);
    const std::string lower = lowerAscii(value);
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".efx")
        value.erase(value.size() - 4);
    return value;
}


std::string normalizeAccuracyGraphFileName(std::string value)
{
    value = trim(value);
    for (char& c : value)
        if (c == '\\')
            c = '/';
    if (value.empty())
        return value;
    const std::string lower = lowerAscii(value);
    if (lower.rfind("raw/accuracy/", 0) == 0)
        value.erase(0, 13);
    const auto slash = value.find_last_of('/');
    if (slash != std::string::npos)
        value = value.substr(slash + 1);
    if (lowerAscii(value).size() < 5 || lowerAscii(value).substr(lowerAscii(value).size() - 5) != ".accu")
        value += ".accu";
    return value;
}

std::pair<std::string, std::string> splitAccuracyGraphSpec(std::string spec)
{
    spec = trim(spec);
    for (char& c : spec)
        if (c == '\\')
            c = '/';
    std::string category;
    std::string name;
    const std::string lower = lowerAscii(spec);
    const std::string prefix = "raw/accuracy/";
    if (lower.rfind(prefix, 0) == 0)
        spec.erase(0, prefix.size());
    const auto slash = spec.find('/');
    if (slash == std::string::npos)
    {
        category = "aivsplayer";
        name = spec;
    }
    else
    {
        category = lowerAscii(spec.substr(0, slash));
        name = spec.substr(slash + 1);
    }
    if (category != "aivsai" && category != "aivsplayer")
        throw std::runtime_error("accuracy graph category must be aivsai or aivsplayer: " + category);
    name = normalizeAccuracyGraphFileName(name);
    if (name.empty())
        throw std::runtime_error("empty accuracy graph name");
    return {category, name};
}

fs::path accuracyGraphPath(const fs::path& root, const std::string& category, const std::string& name)
{
    return root / "raw" / "accuracy" / category / normalizeAccuracyGraphFileName(name);
}

AccuracyGraphInfo parseAccuracyGraphFile(const fs::path& root, const std::string& category,
                                         const std::string& name, const fs::path& path)
{
    std::ifstream in(path);
    if (!in)
        throw std::runtime_error("unable to open accuracy graph: " + path.string());

    AccuracyGraphInfo info;
    info.sourcePath = path;
    info.sourceName = fs::relative(path, root).generic_string();
    info.category = category;
    info.name = normalizeAccuracyGraphFileName(name);

    std::string token;
    if (!(in >> token) || token != "WEAPONACCUFILE")
        throw std::runtime_error(path.string() + ": missing WEAPONACCUFILE magic");
    int count = 0;
    if (!(in >> count) || count < 0 || count > 1024)
        throw std::runtime_error(path.string() + ": invalid accuracy graph knot count");
    info.knots.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i)
    {
        std::array<float, 2> knot{};
        if (!(in >> knot[0] >> knot[1]))
            throw std::runtime_error(path.string() + ": truncated accuracy graph knot table");
        if (!std::isfinite(knot[0]) || !std::isfinite(knot[1]))
            throw std::runtime_error(path.string() + ": non-finite accuracy graph knot value");
        info.knots.push_back(knot);
    }
    std::string extra;
    if (in >> extra)
        throw std::runtime_error(path.string() + ": trailing tokens after accuracy graph knot table");
    info.knotCount = static_cast<uint32_t>(info.knots.size());
    return info;
}

bool tryReadAccuracyGraph(const fs::path& root, const std::string& category, const std::string& name,
                          AccuracyGraphInfo& out)
{
    const std::string normalized = normalizeAccuracyGraphFileName(name);
    if (normalized.empty())
        return false;
    const fs::path path = accuracyGraphPath(root, category, normalized);
    if (!fs::exists(path))
        return false;
    out = parseAccuracyGraphFile(root, category, normalized, path);
    return true;
}

std::pair<std::string, std::string> splitWeaponName(const std::string& name)
{
    const auto slash = name.find('/');
    if (slash == std::string::npos)
        return {std::string(), name};
    return {name.substr(0, slash), name.substr(slash + 1)};
}

std::vector<fs::path> weaponGdtCandidates(const fs::path& root, const std::string& prefix)
{
    const fs::path sd = root / "source_data";
    std::vector<fs::path> out;
    if (prefix == "mp")
        out.push_back(sd / "weaponsettings_mp.gdt");
    else if (prefix == "sp")
        out.push_back(sd / "weaponsettings.gdt");
    else
    {
        out.push_back(sd / "weaponsettings_mp.gdt");
        out.push_back(sd / "weaponsettings.gdt");
    }
    return out;
}

const std::set<std::string>& cachedFlatFileNames(const fs::path& dir)
{
    static std::map<std::string, std::set<std::string>> cache;
    const std::string key = fs::absolute(dir).generic_string();
    const auto cached = cache.find(key);
    if (cached != cache.end())
        return cached->second;
    std::set<std::string> names;
    if (fs::exists(dir))
    {
        for (const auto& ent : fs::directory_iterator(dir))
            if (ent.is_regular_file())
                names.insert(lowerAscii(ent.path().filename().generic_string()));
    }
    return cache.emplace(key, std::move(names)).first->second;
}

const std::set<std::string>& cachedRecursiveRelativeFileNames(const fs::path& dir)
{
    static std::map<std::string, std::set<std::string>> cache;
    const std::string key = fs::absolute(dir).generic_string();
    const auto cached = cache.find(key);
    if (cached != cache.end())
        return cached->second;
    std::set<std::string> names;
    if (fs::exists(dir))
    {
        for (const auto& ent : fs::recursive_directory_iterator(dir))
            if (ent.is_regular_file())
                names.insert(lowerAscii(fs::relative(ent.path(), dir).generic_string()));
    }
    return cache.emplace(key, std::move(names)).first->second;
}

bool xmodelExists(const fs::path& root, const std::string& name)
{
    if (fs::exists(root / "raw" / "xmodel" / fs::path(name)))
        return true;
    const fs::path dir = root / "raw" / "xmodel";
    const auto& names = cachedFlatFileNames(dir);
    return names.count(lowerAscii(fs::path(name).filename().generic_string())) != 0;
}

bool xanimExists(const fs::path& root, const std::string& name)
{
    if (fs::exists(root / "raw" / "xanim" / fs::path(name)))
        return true;
    const fs::path dir = root / "raw" / "xanim";
    const auto& names = cachedFlatFileNames(dir);
    return names.count(lowerAscii(fs::path(name).filename().generic_string())) != 0;
}

bool fxExists(const fs::path& root, const std::string& normalizedName)
{
    if (fs::exists(root / "raw" / "fx" / fs::path(normalizedName + ".efx")))
        return true;
    const fs::path dir = root / "raw" / "fx";
    const auto& names = cachedRecursiveRelativeFileNames(dir);
    return names.count(lowerAscii(normalizedName + ".efx")) != 0;
}

void addWeaponRef(std::vector<std::string>& refs, std::set<std::string>& seen, const std::string& value)
{
    const std::string t = trim(value);
    if (plausibleWeaponAssetValue(t) && seen.insert(t).second)
        refs.push_back(t);
}

const std::set<std::string>& buildSoundAliasNameSet(const fs::path& root)
{
    static std::map<std::string, std::set<std::string>> cache;
    const std::string key = fs::absolute(root).generic_string();
    const auto cached = cache.find(key);
    if (cached != cache.end())
        return cached->second;

    std::set<std::string> names;
    const fs::path dir = root / "raw" / "soundaliases";
    if (fs::exists(dir))
    {
        for (const auto& ent : fs::directory_iterator(dir))
        {
            if (!ent.is_regular_file() || lowerAscii(ent.path().extension().generic_string()) != ".csv")
                continue;
            try
            {
                const auto info = readSoundAliasFileInfo(root, ent.path().stem().generic_string());
                for (const auto& e : info.entries)
                    if (!e.name.empty())
                        names.insert(e.name);
            }
            catch (...)
            {
                // Sound alias diagnostics report their own parse failures. Weapon dependency validation remains best-effort.
            }
        }
    }
    return cache.emplace(key, std::move(names)).first->second;
}

WeaponSourceInfo buildWeaponInfoFromObject(const fs::path& root, const fs::path& path, const std::string& prefix,
                                           const GdtObjectInfo& obj)
{
    WeaponSourceInfo info;
    info.sourcePath = path;
    info.sourceName = fs::relative(path, root).generic_string();
    info.objectName = obj.name;
    info.folderPrefix = prefix;
    info.gdf = obj.gdf;
    info.weaponType = fieldOrEmpty(obj, "weaponType");
    info.weaponClass = fieldOrEmpty(obj, "weaponClass");
    info.inventoryType = fieldOrEmpty(obj, "inventoryType");
    info.displayName = fieldOrEmpty(obj, "displayName");
    info.fields = obj.fields;
    info.accuracyGraphNames[0] = normalizeAccuracyGraphFileName(fieldOrEmpty(obj, "aiVsAiAccuracyGraph"));
    info.accuracyGraphNames[1] = normalizeAccuracyGraphFileName(fieldOrEmpty(obj, "aiVsPlayerAccuracyGraph"));
    for (size_t ai = 0; ai < info.accuracyGraphNames.size(); ++ai)
    {
        const std::string category = ai == 0 ? std::string("aivsai") : std::string("aivsplayer");
        if (!info.accuracyGraphNames[ai].empty())
            info.hasAccuracyGraph[ai] = tryReadAccuracyGraph(root, category, info.accuracyGraphNames[ai], info.accuracyGraphs[ai]);
    }
    info.hideTags = splitWeaponList(fieldOrEmpty(obj, "hideTags"));
    if (info.hideTags.size() > 8)
        info.hideTags.resize(8);
    info.notetrackSoundMap = splitWeaponSoundMap(fieldOrEmpty(obj, "notetrackSoundMap"));
    if (info.notetrackSoundMap.size() > 16)
        info.notetrackSoundMap.resize(16);
    info.fieldCount = static_cast<uint32_t>(obj.fields.size());

    std::set<std::string> models;
    std::set<std::string> anims;
    std::set<std::string> sounds;
    std::set<std::string> fx;
    std::set<std::string> materials;
    const auto& aliasNames = buildSoundAliasNameSet(root);

    info.bounceSoundBase = trim(fieldOrEmpty(obj, "bounceSound"));
    if (!plausibleWeaponAssetValue(info.bounceSoundBase))
        info.bounceSoundBase.clear();
    if (!info.bounceSoundBase.empty())
    {
        info.bounceSoundAliases = resolveWeaponBounceSoundAliases(info.bounceSoundBase,
                                                                  aliasNames,
                                                                  info.bounceSoundAliasCount,
                                                                  info.bounceSoundDefaultFallbackCount,
                                                                  info.bounceSoundMissingCount);
        for (const auto& ref : info.bounceSoundAliases)
            addWeaponRef(info.soundRefs, sounds, ref);
    }

    for (const auto& [key, value] : obj.fields)
    {
        if (isWeaponModelKey(key))
            addWeaponRef(info.modelRefs, models, value);
        else if (isWeaponAnimKey(key))
            addWeaponRef(info.animRefs, anims, value);
        else if (isWeaponSoundKey(key) && lowerAscii(key) != "bouncesound")
            addWeaponRef(info.soundRefs, sounds, value);
        else if (isWeaponFxKey(key))
        {
            const std::string ref = normalizeFxReference(value);
            addWeaponRef(info.fxRefs, fx, ref);
        }
        else if (isWeaponMaterialKey(key))
            addWeaponRef(info.materialRefs, materials, value);
    }

    for (const auto& ref : info.modelRefs)
        if (!xmodelExists(root, ref))
            info.missingModelRefs.push_back(ref);
    for (const auto& ref : info.animRefs)
        if (!xanimExists(root, ref))
            info.missingAnimRefs.push_back(ref);
    for (const auto& ref : info.fxRefs)
        if (!fxExists(root, ref))
            info.missingFxRefs.push_back(ref);

    if (!aliasNames.empty())
    {
        for (const auto& ref : info.soundRefs)
            if (!aliasNames.count(ref))
                info.unresolvedSoundRefs.push_back(ref);
    }

    info.modelRefCount = static_cast<uint32_t>(info.modelRefs.size());
    info.animRefCount = static_cast<uint32_t>(info.animRefs.size());
    info.soundRefCount = static_cast<uint32_t>(info.soundRefs.size());
    info.fxRefCount = static_cast<uint32_t>(info.fxRefs.size());
    info.materialRefCount = static_cast<uint32_t>(info.materialRefs.size());
    return info;
}

} // namespace



AccuracyGraphInfo readAccuracyGraphInfo(const fs::path& root, const std::string& spec)
{
    const auto [category, name] = splitAccuracyGraphSpec(spec);
    const fs::path path = accuracyGraphPath(root, category, name);
    if (!fs::exists(path))
        throw std::runtime_error("accuracy graph source not found: " + path.string());
    return parseAccuracyGraphFile(root, category, name, path);
}

AccuracyGraphCorpusInfo readAccuracyGraphCorpusInfo(const fs::path& root)
{
    AccuracyGraphCorpusInfo corpus;
    corpus.minKnots = std::numeric_limits<uint32_t>::max();
    const fs::path base = root / "raw" / "accuracy";
    const std::array<std::string, 2> categories{{"aivsai", "aivsplayer"}};
    for (const auto& category : categories)
    {
        const fs::path dir = base / category;
        if (!fs::exists(dir))
            continue;
        for (const auto& ent : fs::directory_iterator(dir))
        {
            if (!ent.is_regular_file() || lowerAscii(ent.path().extension().generic_string()) != ".accu")
                continue;
            ++corpus.filesRead;
            try
            {
                const auto info = parseAccuracyGraphFile(root, category, ent.path().filename().generic_string(), ent.path());
                corpus.totalKnots += info.knotCount;
                corpus.minKnots = std::min(corpus.minKnots, info.knotCount);
                corpus.maxKnots = std::max(corpus.maxKnots, info.knotCount);
                pushSample(corpus.graphSamples, category + "/" + info.name, 16);
            }
            catch (const std::exception& e)
            {
                ++corpus.parseFailures;
                std::cout << "FAIL " << fs::relative(ent.path(), root).generic_string() << ": " << e.what() << "\n";
            }
        }
    }
    if (!corpus.filesRead)
        corpus.minKnots = 0;
    return corpus;
}

void printAccuracyGraphInfo(const fs::path& root, const std::string& spec)
{
    const auto info = readAccuracyGraphInfo(root, spec);
    std::cout << "accuracy/" << info.category << "/" << info.name << "\n";
    std::cout << "  source: " << info.sourceName << "\n";
    std::cout << "  knots: " << info.knotCount << "\n";
    const size_t sampleCount = std::min<size_t>(info.knots.size(), 8u);
    for (size_t i = 0; i < sampleCount; ++i)
        std::cout << "  knot[" << i << "]: " << info.knots[i][0] << ' ' << info.knots[i][1] << "\n";
}

void validateAccuracyGraphs(const fs::path& root)
{
    const auto corpus = readAccuracyGraphCorpusInfo(root);
    std::cout << "raw/accuracy checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "total knots: " << corpus.totalKnots << "\n";
    std::cout << "min knots: " << corpus.minKnots << "\n";
    std::cout << "max knots: " << corpus.maxKnots << "\n";
    printStringSamples("accuracy graph samples", corpus.graphSamples);
    if (corpus.parseFailures)
        throw std::runtime_error("one or more accuracy graph files failed validation");
}

WeaponSourceInfo readWeaponSourceInfo(const fs::path& root, const std::string& name)
{
    const auto [prefix, objectName] = splitWeaponName(name);
    for (const auto& path : weaponGdtCandidates(root, prefix))
    {
        if (!fs::exists(path))
            continue;
        const auto& objects = cachedGdtObjects(path);
        for (const auto& obj : objects)
        {
            if (obj.name == objectName)
                return buildWeaponInfoFromObject(root, path, prefix, obj);
        }
    }
    throw std::runtime_error("weapon source object not found: " + name);
}

WeaponCorpusInfo readWeaponCorpusInfo(const fs::path& root)
{
    WeaponCorpusInfo corpus;
    std::set<std::string> uniqueModels;
    std::set<std::string> uniqueAnims;
    std::set<std::string> uniqueSounds;
    std::set<std::string> uniqueFx;
    std::set<std::string> uniqueMaterials;
    std::set<std::string> missingModels;
    std::set<std::string> missingAnims;
    std::set<std::string> missingFx;
    std::set<std::string> missingAccuracyGraphs;
    std::set<std::string> uniqueBounceSoundBases;
    std::set<std::string> missingBounceSounds;

    const std::vector<std::pair<std::string, fs::path>> files = {
        {"sp", root / "source_data" / "weaponsettings.gdt"},
        {"mp", root / "source_data" / "weaponsettings_mp.gdt"},
    };

    for (const auto& [prefix, path] : files)
    {
        if (!fs::exists(path))
            continue;
        ++corpus.filesRead;
        try
        {
            const auto& objects = cachedGdtObjects(path);
            corpus.objectCount += static_cast<uint32_t>(objects.size());
            for (const auto& obj : objects)
            {
                pushSample(corpus.weaponSamples, prefix + "/" + obj.name, 16);
                const auto info = buildWeaponInfoFromObject(root, path, prefix, obj);
                uniqueModels.insert(info.modelRefs.begin(), info.modelRefs.end());
                uniqueAnims.insert(info.animRefs.begin(), info.animRefs.end());
                uniqueSounds.insert(info.soundRefs.begin(), info.soundRefs.end());
                uniqueFx.insert(info.fxRefs.begin(), info.fxRefs.end());
                uniqueMaterials.insert(info.materialRefs.begin(), info.materialRefs.end());
                missingModels.insert(info.missingModelRefs.begin(), info.missingModelRefs.end());
                missingAnims.insert(info.missingAnimRefs.begin(), info.missingAnimRefs.end());
                missingFx.insert(info.missingFxRefs.begin(), info.missingFxRefs.end());
                if (!info.hideTags.empty())
                    ++corpus.weaponsWithHideTags;
                corpus.hideTagRefs += static_cast<uint32_t>(info.hideTags.size());
                if (!info.notetrackSoundMap.empty())
                    ++corpus.weaponsWithNotetrackMaps;
                corpus.notetrackSoundMapPairs += static_cast<uint32_t>(info.notetrackSoundMap.size());
                if (!info.bounceSoundBase.empty())
                {
                    ++corpus.weaponsWithBounceSounds;
                    uniqueBounceSoundBases.insert(info.bounceSoundBase);
                    corpus.generatedBounceSoundAliases += info.bounceSoundAliasCount;
                    corpus.bounceSoundDefaultFallbacks += info.bounceSoundDefaultFallbackCount;
                    corpus.bounceSoundMissingAliases += info.bounceSoundMissingCount;
                    pushSample(corpus.bounceSoundSamples, prefix + "/" + obj.name + "=" + info.bounceSoundBase, 16);
                    for (size_t bi = 0; bi < info.bounceSoundAliases.size(); ++bi)
                    {
                        if (info.bounceSoundAliases[bi].empty())
                            missingBounceSounds.insert(prefix + "/" + obj.name + ":" + info.bounceSoundBase + "_" + kWeaponSurfaceSoundSuffixes[bi]);
                    }
                }
                bool weaponHasAccuracy = false;
                for (size_t ai = 0; ai < info.accuracyGraphNames.size(); ++ai)
                {
                    if (info.accuracyGraphNames[ai].empty())
                        continue;
                    weaponHasAccuracy = true;
                    ++corpus.accuracyGraphRefs;
                    if (!info.hasAccuracyGraph[ai])
                    {
                        const std::string category = ai == 0 ? std::string("aivsai") : std::string("aivsplayer");
                        missingAccuracyGraphs.insert(category + "/" + info.accuracyGraphNames[ai]);
                    }
                }
                if (weaponHasAccuracy)
                    ++corpus.weaponsWithAccuracyGraphs;
            }
        }
        catch (const std::exception& e)
        {
            ++corpus.parseFailures;
            std::cout << "FAIL " << fs::relative(path, root).generic_string() << ": " << e.what() << "\n";
        }
    }

    corpus.uniqueModelRefs = static_cast<uint32_t>(uniqueModels.size());
    corpus.uniqueAnimRefs = static_cast<uint32_t>(uniqueAnims.size());
    corpus.uniqueSoundRefs = static_cast<uint32_t>(uniqueSounds.size());
    corpus.uniqueFxRefs = static_cast<uint32_t>(uniqueFx.size());
    corpus.uniqueMaterialRefs = static_cast<uint32_t>(uniqueMaterials.size());
    corpus.uniqueBounceSoundBases = static_cast<uint32_t>(uniqueBounceSoundBases.size());
    corpus.missingModelRefs = static_cast<uint32_t>(missingModels.size());
    corpus.missingAnimRefs = static_cast<uint32_t>(missingAnims.size());
    corpus.missingFxRefs = static_cast<uint32_t>(missingFx.size());
    corpus.missingAccuracyGraphRefs = static_cast<uint32_t>(missingAccuracyGraphs.size());
    for (const auto& ref : missingModels)
        pushSample(corpus.missingModelSamples, ref, 16);
    for (const auto& ref : missingAnims)
        pushSample(corpus.missingAnimSamples, ref, 16);
    for (const auto& ref : missingFx)
        pushSample(corpus.missingFxSamples, ref, 16);
    for (const auto& ref : missingBounceSounds)
        pushSample(corpus.missingBounceSoundSamples, ref, 16);
    for (const auto& ref : missingAccuracyGraphs)
        pushSample(corpus.missingAccuracyGraphSamples, ref, 16);
    return corpus;
}

void printWeaponInfo(const fs::path& root, const std::string& name)
{
    const auto info = readWeaponSourceInfo(root, name);
    const std::string prefix = info.folderPrefix.empty() ? std::string("auto") : info.folderPrefix;
    std::cout << "weapon/" << prefix << "/" << info.objectName << "\n";
    std::cout << "  source: " << info.sourceName << "\n";
    std::cout << "  gdf: " << info.gdf << "\n";
    std::cout << "  fields: " << info.fieldCount << "\n";
    std::cout << "  type: " << info.weaponType << "\n";
    std::cout << "  class: " << info.weaponClass << "\n";
    std::cout << "  inventory: " << info.inventoryType << "\n";
    std::cout << "  displayName: " << info.displayName << "\n";
    std::cout << "  model refs: " << info.modelRefCount << "\n";
    std::cout << "  anim refs: " << info.animRefCount << "\n";
    std::cout << "  sound alias refs: " << info.soundRefCount << "\n";
    std::cout << "  fx refs: " << info.fxRefCount << "\n";
    std::cout << "  material refs: " << info.materialRefCount << "\n";
    std::cout << "  hide tags: " << info.hideTags.size() << "\n";
    std::cout << "  notetrack sound map pairs: " << info.notetrackSoundMap.size() << "\n";
    std::cout << "  bounce sound base: " << (info.bounceSoundBase.empty() ? std::string("<none>") : info.bounceSoundBase) << "\n";
    std::cout << "  bounce sound aliases: " << info.bounceSoundAliasCount << "\n";
    std::cout << "  bounce sound default fallbacks: " << info.bounceSoundDefaultFallbackCount << "\n";
    std::cout << "  missing bounce sound aliases: " << info.bounceSoundMissingCount << "\n";
    std::cout << "  accuracy graph refs: " << ((!info.accuracyGraphNames[0].empty() ? 1 : 0) + (!info.accuracyGraphNames[1].empty() ? 1 : 0)) << "\n";
    std::cout << "  resolved accuracy graphs: " << ((info.hasAccuracyGraph[0] ? 1 : 0) + (info.hasAccuracyGraph[1] ? 1 : 0)) << "\n";
    if (!info.accuracyGraphNames[0].empty())
        std::cout << "  aiVsAiAccuracyGraph: " << info.accuracyGraphNames[0] << " knots=" << (info.hasAccuracyGraph[0] ? info.accuracyGraphs[0].knotCount : 0) << "\n";
    if (!info.accuracyGraphNames[1].empty())
        std::cout << "  aiVsPlayerAccuracyGraph: " << info.accuracyGraphNames[1] << " knots=" << (info.hasAccuracyGraph[1] ? info.accuracyGraphs[1].knotCount : 0) << "\n";
    std::cout << "  missing model refs: " << info.missingModelRefs.size() << "\n";
    std::cout << "  missing anim refs: " << info.missingAnimRefs.size() << "\n";
    std::cout << "  missing fx refs: " << info.missingFxRefs.size() << "\n";
    std::cout << "  unresolved sound aliases: " << info.unresolvedSoundRefs.size() << "\n";
    printStringSamples("model samples", info.modelRefs);
    printStringSamples("anim samples", info.animRefs);
    printStringSamples("sound samples", info.soundRefs);
    printStringSamples("fx samples", info.fxRefs);
    printStringSamples("material samples", info.materialRefs);
    printStringSamples("hide tag samples", info.hideTags);
    std::vector<std::string> bounceSamples;
    for (size_t bi = 0; bi < info.bounceSoundAliases.size(); ++bi)
    {
        if (!info.bounceSoundAliases[bi].empty())
            bounceSamples.push_back(std::string(kWeaponSurfaceSoundSuffixes[bi]) + "=" + info.bounceSoundAliases[bi]);
    }
    printStringSamples("bounce sound samples", bounceSamples);
    if (!info.notetrackSoundMap.empty())
    {
        std::vector<std::string> pairs;
        for (const auto& p : info.notetrackSoundMap)
            pairs.push_back(p.first + "=" + p.second);
        printStringSamples("notetrack samples", pairs);
    }
    printStringSamples("missing model samples", info.missingModelRefs);
    printStringSamples("missing anim samples", info.missingAnimRefs);
    printStringSamples("missing fx samples", info.missingFxRefs);
    printStringSamples("unresolved sound samples", info.unresolvedSoundRefs);
}

void validateWeapons(const fs::path& root)
{
    const auto corpus = readWeaponCorpusInfo(root);
    std::cout << "weapon GDT files checked: " << corpus.filesRead << ", failed: " << corpus.parseFailures << "\n";
    std::cout << "weapon objects: " << corpus.objectCount << "\n";
    std::cout << "unique model refs: " << corpus.uniqueModelRefs << "\n";
    std::cout << "unique anim refs: " << corpus.uniqueAnimRefs << "\n";
    std::cout << "unique sound alias refs: " << corpus.uniqueSoundRefs << "\n";
    std::cout << "unique fx refs: " << corpus.uniqueFxRefs << "\n";
    std::cout << "unique material refs: " << corpus.uniqueMaterialRefs << "\n";
    std::cout << "weapons with hide tags: " << corpus.weaponsWithHideTags << "\n";
    std::cout << "hide tag refs: " << corpus.hideTagRefs << "\n";
    std::cout << "weapons with notetrack maps: " << corpus.weaponsWithNotetrackMaps << "\n";
    std::cout << "notetrack sound map pairs: " << corpus.notetrackSoundMapPairs << "\n";
    std::cout << "weapons with bounce sounds: " << corpus.weaponsWithBounceSounds << "\n";
    std::cout << "unique bounce sound bases: " << corpus.uniqueBounceSoundBases << "\n";
    std::cout << "generated bounce sound aliases: " << corpus.generatedBounceSoundAliases << "\n";
    std::cout << "bounce sound default fallbacks: " << corpus.bounceSoundDefaultFallbacks << "\n";
    std::cout << "missing bounce sound aliases: " << corpus.bounceSoundMissingAliases << "\n";
    std::cout << "weapons with accuracy graphs: " << corpus.weaponsWithAccuracyGraphs << "\n";
    std::cout << "accuracy graph refs: " << corpus.accuracyGraphRefs << "\n";
    std::cout << "missing accuracy graph refs: " << corpus.missingAccuracyGraphRefs << "\n";
    std::cout << "missing model refs: " << corpus.missingModelRefs << "\n";
    std::cout << "missing anim refs: " << corpus.missingAnimRefs << "\n";
    std::cout << "missing fx refs: " << corpus.missingFxRefs << "\n";
    printStringSamples("weapon samples", corpus.weaponSamples);
    printStringSamples("bounce sound samples", corpus.bounceSoundSamples);
    printStringSamples("missing bounce sound samples", corpus.missingBounceSoundSamples);
    printStringSamples("missing model samples", corpus.missingModelSamples);
    printStringSamples("missing anim samples", corpus.missingAnimSamples);
    printStringSamples("missing fx samples", corpus.missingFxSamples);
    printStringSamples("missing accuracy graph samples", corpus.missingAccuracyGraphSamples);
    if (corpus.parseFailures)
        throw std::runtime_error("one or more weapon GDT files failed validation");
}



} // namespace iw3
