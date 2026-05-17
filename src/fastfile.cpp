#include "fastfile.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace iw3
{

uint32_t readLe32(const std::vector<uint8_t>& data, size_t off)
{
    if (off + 4 > data.size())
        throw std::runtime_error("unexpected EOF while reading uint32");
    return static_cast<uint32_t>(data[off]) |
           (static_cast<uint32_t>(data[off + 1]) << 8) |
           (static_cast<uint32_t>(data[off + 2]) << 16) |
           (static_cast<uint32_t>(data[off + 3]) << 24);
}

void writeLe32(std::vector<uint8_t>& data, uint32_t v)
{
    data.push_back(static_cast<uint8_t>(v & 0xff));
    data.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
    data.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
    data.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
}

std::vector<uint8_t> readFile(const fs::path& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        throw std::runtime_error("failed to open for read: " + path.string());

    f.seekg(0, std::ios::end);
    const auto size = f.tellg();
    if (size < 0)
        throw std::runtime_error("failed to determine size: " + path.string());

    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<size_t>(size));
    if (!data.empty())
        f.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!f && !data.empty())
        throw std::runtime_error("failed to read complete file: " + path.string());
    return data;
}

void writeFile(const fs::path& path, const std::vector<uint8_t>& data)
{
    if (path.has_parent_path())
        fs::create_directories(path.parent_path());

    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f)
        throw std::runtime_error("failed to open for write: " + path.string());
    if (!data.empty())
        f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!f)
        throw std::runtime_error("failed to write complete file: " + path.string());
}

bool isKnownMagic(const std::array<char, 8>& magic)
{
    return magic == kUnsignedMagic || magic == kSignedMagic;
}

std::string magicToString(const std::array<char, 8>& magic)
{
    return std::string(magic.begin(), magic.end());
}

const char* assetTypeName(uint32_t type)
{
    static constexpr std::array<const char*, 33> names{
        "xmodelpieces", "physpreset", "xanimparts", "xmodel", "material", "techset",
        "image", "sound", "sndcurve", "loadedsound", "clipmap", "clippvs", "comworld",
        "gameworld_sp", "gameworld_mp", "mapents", "gfxworld", "lightdef", "ui_map", "font",
        "menulist", "menu", "localize", "weapon", "snddriverglobals", "fx", "impactfx",
        "aitype", "mptype", "character", "xmodelalias", "rawfile", "stringtable"};
    if (type < names.size())
        return names[type];
    return "unknown";
}

FastFileHeader parseHeader(const std::vector<uint8_t>& ff)
{
    if (ff.size() < kHeaderSize)
        throw std::runtime_error("file is too small to be an IW3 fastfile");

    FastFileHeader h{};
    std::copy_n(reinterpret_cast<const char*>(ff.data()), 8, h.magic.begin());
    h.version = readLe32(ff, 8);

    if (!isKnownMagic(h.magic))
        throw std::runtime_error("bad fastfile magic: " + magicToString(h.magic));
    if (h.version != kVersion)
        throw std::runtime_error("unsupported fastfile version " + std::to_string(h.version) + ", expected 5");
    return h;
}

std::vector<uint8_t> inflateZlibPayload(const std::vector<uint8_t>& ff)
{
    (void)parseHeader(ff);

    z_stream zs{};
    int rc = inflateInit(&zs);
    if (rc != Z_OK)
        throw std::runtime_error("inflateInit failed");

    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(ff.data() + kHeaderSize));
    zs.avail_in = static_cast<uInt>(ff.size() - kHeaderSize);

    std::vector<uint8_t> out;
    std::array<uint8_t, 256 * 1024> buf{};

    do
    {
        zs.next_out = reinterpret_cast<Bytef*>(buf.data());
        zs.avail_out = static_cast<uInt>(buf.size());
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END)
        {
            inflateEnd(&zs);
            throw std::runtime_error("inflate failed with zlib code " + std::to_string(rc));
        }
        const size_t produced = buf.size() - zs.avail_out;
        out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(produced));
    } while (rc != Z_STREAM_END);

    inflateEnd(&zs);
    return out;
}

std::vector<uint8_t> deflateZlibPayloadBestSpeed(const std::vector<uint8_t>& decompressed)
{
    z_stream zs{};
    int rc = deflateInit(&zs, Z_BEST_SPEED);
    if (rc != Z_OK)
        throw std::runtime_error("deflateInit failed");

    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(decompressed.data()));
    zs.avail_in = static_cast<uInt>(decompressed.size());

    std::vector<uint8_t> out;
    std::array<uint8_t, 256 * 1024> buf{};
    do
    {
        zs.next_out = reinterpret_cast<Bytef*>(buf.data());
        zs.avail_out = static_cast<uInt>(buf.size());
        rc = deflate(&zs, Z_FINISH);
        if (rc != Z_OK && rc != Z_STREAM_END)
        {
            deflateEnd(&zs);
            throw std::runtime_error("deflate failed with zlib code " + std::to_string(rc));
        }
        const size_t produced = buf.size() - zs.avail_out;
        out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(produced));
    } while (rc != Z_STREAM_END);

    deflateEnd(&zs);
    return out;
}

std::vector<uint8_t> encodeUnsignedFastFile(const std::vector<uint8_t>& decompressed)
{
    std::vector<uint8_t> out;
    out.reserve(kHeaderSize + decompressed.size());
    out.insert(out.end(), kUnsignedMagic.begin(), kUnsignedMagic.end());
    writeLe32(out, kVersion);
    auto compressed = deflateZlibPayloadBestSpeed(decompressed);
    out.insert(out.end(), compressed.begin(), compressed.end());
    return out;
}

XFile parseXFile(const std::vector<uint8_t>& decompressed)
{
    if (decompressed.size() < kXFileSize)
        throw std::runtime_error("decompressed stream is too small for XFile");

    XFile xf{};
    xf.size = readLe32(decompressed, 0);
    xf.externalSize = readLe32(decompressed, 4);
    for (size_t i = 0; i < xf.blockSize.size(); ++i)
        xf.blockSize[i] = readLe32(decompressed, 8 + i * 4);
    return xf;
}

XAssetList parseXAssetList(const std::vector<uint8_t>& decompressed)
{
    if (decompressed.size() < kXFileSize + kXAssetListSize)
        throw std::runtime_error("decompressed stream is too small for XAssetList");

    XAssetList list{};
    const size_t off = kXFileSize;
    list.scriptStringCount = readLe32(decompressed, off + 0);
    list.scriptStringsPtr = readLe32(decompressed, off + 4);
    list.assetCount = readLe32(decompressed, off + 8);
    list.assetsPtr = readLe32(decompressed, off + 12);
    return list;
}

static size_t skipCString(const std::vector<uint8_t>& data, size_t off, std::string* sample)
{
    const auto begin = off;
    while (off < data.size() && data[off] != 0)
        ++off;
    if (off >= data.size())
        throw std::runtime_error("unterminated string while parsing script string table");
    if (sample)
        sample->assign(reinterpret_cast<const char*>(data.data() + begin), off - begin);
    return off + 1;
}

FastFileInfo parseInfo(const std::vector<uint8_t>& ff)
{
    FastFileInfo info{};
    info.header = parseHeader(ff);
    const auto decompressed = inflateZlibPayload(ff);
    info.xfile = parseXFile(decompressed);
    info.assetList = parseXAssetList(decompressed);

    if (info.xfile.size + kXFileSize != decompressed.size())
    {
        std::ostringstream ss;
        ss << "XFile.size mismatch: header says " << info.xfile.size
           << ", decompressed payload after XFile is " << (decompressed.size() - kXFileSize);
        throw std::runtime_error(ss.str());
    }

    size_t off = kXFileSize + kXAssetListSize;
    if (info.assetList.scriptStringsPtr != 0)
    {
        if (off + static_cast<size_t>(info.assetList.scriptStringCount) * 4 > decompressed.size())
            throw std::runtime_error("script string pointer array runs past EOF");

        std::vector<uint32_t> ptrs;
        ptrs.reserve(info.assetList.scriptStringCount);
        for (uint32_t i = 0; i < info.assetList.scriptStringCount; ++i)
        {
            ptrs.push_back(readLe32(decompressed, off));
            off += 4;
        }
        for (uint32_t p : ptrs)
        {
            if (p == 0xffffffffu)
            {
                std::string s;
                off = skipCString(decompressed, off, info.scriptStringSamples.size() < 8 ? &s : nullptr);
                if (info.scriptStringSamples.size() < 8)
                    info.scriptStringSamples.push_back(s);
            }
        }
    }

    info.assetArrayOffset = off;
    if (info.assetList.assetsPtr != 0)
    {
        const size_t bytes = static_cast<size_t>(info.assetList.assetCount) * 8;
        if (off + bytes > decompressed.size())
            throw std::runtime_error("asset array runs past EOF");

        for (uint32_t i = 0; i < info.assetList.assetCount; ++i)
        {
            const uint32_t type = readLe32(decompressed, off + i * 8);
            ++info.assetTypeCounts[type];
        }
    }

    return info;
}

void printInfo(const fs::path& path)
{
    const auto ff = readFile(path);
    const auto info = parseInfo(ff);
    const auto decompressed = inflateZlibPayload(ff);

    std::cout << path.string() << "\n";
    std::cout << "  magic: " << magicToString(info.header.magic) << "\n";
    std::cout << "  version: " << info.header.version << "\n";
    std::cout << "  compressed size: " << ff.size() << "\n";
    std::cout << "  decompressed size: " << decompressed.size() << "\n";
    std::cout << "  XFile.size: " << info.xfile.size << "\n";
    std::cout << "  XFile.externalSize: " << info.xfile.externalSize << "\n";
    std::cout << "  block sizes:";
    for (auto v : info.xfile.blockSize)
        std::cout << ' ' << v;
    std::cout << "\n";
    std::cout << "  script strings: " << info.assetList.scriptStringCount << "\n";
    if (!info.scriptStringSamples.empty())
    {
        std::cout << "  script string samples:";
        for (const auto& s : info.scriptStringSamples)
            std::cout << " [" << s << "]";
        std::cout << "\n";
    }
    std::cout << "  assets: " << info.assetList.assetCount << "\n";
    for (const auto& [type, count] : info.assetTypeCounts)
    {
        std::cout << "    " << std::setw(2) << type << ' ' << std::left << std::setw(17)
                  << assetTypeName(type) << std::right << ' ' << count << "\n";
    }
}

bool roundTripMatches(const fs::path& path, bool verbose)
{
    const auto ff = readFile(path);
    const auto decompressed = inflateZlibPayload(ff);
    const auto encoded = encodeUnsignedFastFile(decompressed);
    const bool ok = (ff == encoded);
    if (verbose)
        std::cout << (ok ? "OK   " : "FAIL ") << path.string() << "\n";
    return ok;
}

void roundTripFile(const fs::path& in, const fs::path& out, bool verify)
{
    const auto ff = readFile(in);
    const auto decompressed = inflateZlibPayload(ff);
    const auto encoded = encodeUnsignedFastFile(decompressed);
    writeFile(out, encoded);
    if (verify && ff != encoded)
        throw std::runtime_error("round-trip output differs from input");
}

void verifyRoot(const fs::path& root)
{
    const fs::path zoneDir = root / "zone" / "english";
    if (!fs::exists(zoneDir))
        throw std::runtime_error("zone/english does not exist under root: " + root.string());

    uint32_t checked = 0;
    uint32_t failed = 0;
    for (const auto& ent : fs::directory_iterator(zoneDir))
    {
        if (!ent.is_regular_file() || ent.path().extension() != ".ff")
            continue;
        ++checked;
        if (!roundTripMatches(ent.path(), true))
            ++failed;
    }

    std::cout << "checked: " << checked << ", failed: " << failed << "\n";
    if (failed)
        throw std::runtime_error("one or more fastfiles failed round-trip verification");
}

} // namespace iw3
