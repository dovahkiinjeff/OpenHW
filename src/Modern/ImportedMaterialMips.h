#pragma once

#include <windows.h>
#include <bcrypt.h>
#include <compressapi.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "cabinet.lib")

namespace hwmodern
{
using MipDigest = std::array<unsigned char, 32>;

inline bool mipDigest(const void *data, std::size_t bytes, MipDigest &digest)
{
    return bytes <= UINT32_MAX && BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        const_cast<unsigned char *>(static_cast<const unsigned char *>(data)),
        static_cast<ULONG>(bytes), digest.data(), static_cast<ULONG>(digest.size())) >= 0;
}

struct ImportedMipKey
{
    MipDigest base;
    std::uint32_t width, height;

    bool operator<(const ImportedMipKey &other) const noexcept
    {
        if (base != other.base) return base < other.base;
        if (width != other.width) return width < other.width;
        return height < other.height;
    }
};

struct ImportedMipEntry
{
    ImportedMipKey key;
    MipDigest payload;
    std::uint64_t offset;
    std::uint32_t size, rawSize;
};

struct ImportedMipHeader
{
    std::array<char, 8> magic;
    std::uint64_t indexOffset;
    std::uint32_t count, reserved;
};

inline constexpr std::array<char, 8> importedMipMagic = {'O','H','M','I','P','S','0','1'};
inline constexpr std::uint64_t importedMipArchiveLimit = 2ull << 30;
inline constexpr std::uint32_t importedMipMaxEntries = 32768;
static_assert(sizeof(ImportedMipEntry) == 88 && sizeof(ImportedMipHeader) == 24);

// Contains only the levels below mip zero. The original selected-resolution
// RGBA base is still uploaded byte-for-byte from the material registration.
class ImportedMaterialMips
{
    std::ifstream file_;
    std::vector<ImportedMipEntry> entries_;
    std::vector<unsigned char> encoded_;
    DECOMPRESSOR_HANDLE decompressor_ = nullptr;
    bool attempted_ = false;

public:
    ~ImportedMaterialMips() { close(); }

    void open(const std::filesystem::path &path)
    {
        if (attempted_) return;
        attempted_ = true;
        file_.open(path, std::ios::binary | std::ios::ate);
        if (!file_) return;
        const auto length = file_.tellg();
        ImportedMipHeader header{};
        if (length < sizeof(header) || length > importedMipArchiveLimit ||
            !file_.seekg(0).read(reinterpret_cast<char *>(&header), sizeof(header)) ||
            header.magic != importedMipMagic || header.count == 0 || header.count > importedMipMaxEntries ||
            header.indexOffset < sizeof(header) || header.indexOffset > static_cast<std::uint64_t>(length) ||
            static_cast<std::uint64_t>(length) - header.indexOffset != std::uint64_t(header.count) * sizeof(ImportedMipEntry))
            return;
        entries_.resize(header.count);
        if (!file_.seekg(header.indexOffset).read(reinterpret_cast<char *>(entries_.data()),
                entries_.size() * sizeof(ImportedMipEntry)) ||
            !std::is_sorted(entries_.begin(), entries_.end(), [](const auto &a, const auto &b) { return a.key < b.key; }))
        {
            entries_.clear();
            return;
        }
        for (const auto &entry : entries_)
            if (entry.offset < sizeof(header) || entry.offset > header.indexOffset || entry.size == 0 ||
                entry.size > entry.rawSize || entry.size > header.indexOffset - entry.offset)
            {
                entries_.clear();
                return;
            }
    }

    bool available() const noexcept { return !entries_.empty(); }

    bool read(const ImportedMipKey &key, void *destination, std::size_t bytes)
    {
        auto entry = std::lower_bound(entries_.begin(), entries_.end(), key,
            [](const ImportedMipEntry &item, const ImportedMipKey &value) { return item.key < value; });
        if (entry == entries_.end() || key < entry->key || entry->rawSize != bytes) return false;
        encoded_.resize(entry->size);
        file_.clear();
        if (!file_.seekg(entry->offset).read(reinterpret_cast<char *>(encoded_.data()), entry->size)) return false;
        MipDigest payload;
        if (!mipDigest(encoded_.data(), encoded_.size(), payload) || payload != entry->payload) return false;
        if (encoded_.size() == bytes)
        {
            std::memcpy(destination, encoded_.data(), bytes);
            return true;
        }
        if (!decompressor_ && !CreateDecompressor(COMPRESS_ALGORITHM_XPRESS, nullptr, &decompressor_)) return false;
        SIZE_T written = 0;
        return Decompress(decompressor_, encoded_.data(), encoded_.size(), destination, bytes, &written) && written == bytes;
    }

    void close() noexcept
    {
        if (decompressor_) CloseDecompressor(decompressor_);
        decompressor_ = nullptr;
        file_.close();
        entries_ = {};
        encoded_ = {};
        attempted_ = false;
    }
};
}
