#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace iw3
{
namespace fs = std::filesystem;

constexpr std::array<char, 8> kUnsignedMagic{'I', 'W', 'f', 'f', 'u', '1', '0', '0'};
constexpr std::array<char, 8> kSignedMagic{'I', 'W', 'f', 'f', '0', '1', '0', '0'};
constexpr uint32_t kVersion = 5;
constexpr size_t kHeaderSize = 12;
constexpr size_t kXFileSize = 44;
constexpr size_t kXAssetListSize = 16;

struct FastFileHeader
{
    std::array<char, 8> magic{};
    uint32_t version{};
};

struct XFile
{
    uint32_t size{};
    uint32_t externalSize{};
    std::array<uint32_t, 9> blockSize{};
};

struct XAssetList
{
    uint32_t scriptStringCount{};
    uint32_t scriptStringsPtr{};
    uint32_t assetCount{};
    uint32_t assetsPtr{};
};

struct FastFileInfo
{
    FastFileHeader header{};
    XFile xfile{};
    XAssetList assetList{};
    size_t assetArrayOffset{};
    std::map<uint32_t, uint32_t> assetTypeCounts{};
    std::vector<std::string> scriptStringSamples{};
};

uint32_t readLe32(const std::vector<uint8_t>& data, size_t off);
void writeLe32(std::vector<uint8_t>& data, uint32_t v);

std::vector<uint8_t> readFile(const fs::path& path);
void writeFile(const fs::path& path, const std::vector<uint8_t>& data);

bool isKnownMagic(const std::array<char, 8>& magic);
std::string magicToString(const std::array<char, 8>& magic);
const char* assetTypeName(uint32_t type);

FastFileHeader parseHeader(const std::vector<uint8_t>& ff);
std::vector<uint8_t> inflateZlibPayload(const std::vector<uint8_t>& ff);
std::vector<uint8_t> deflateZlibPayloadBestSpeed(const std::vector<uint8_t>& decompressed);
std::vector<uint8_t> encodeUnsignedFastFile(const std::vector<uint8_t>& decompressed);

XFile parseXFile(const std::vector<uint8_t>& decompressed);
XAssetList parseXAssetList(const std::vector<uint8_t>& decompressed);
FastFileInfo parseInfo(const std::vector<uint8_t>& ff);

void printInfo(const fs::path& path);
bool roundTripMatches(const fs::path& path, bool verbose);
void roundTripFile(const fs::path& in, const fs::path& out, bool verify);
void verifyRoot(const fs::path& root);

} // namespace iw3
