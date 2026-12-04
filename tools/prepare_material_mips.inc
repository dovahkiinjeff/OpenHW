#include "../src/Modern/ImportedMaterialMips.h"
#include "../src/Game/RemasteredEmission.h"
#include <map>
#include <system_error>

namespace
{
namespace fs = std::filesystem;
using namespace hwmodern;

struct SourceDds
{
    fs::path loose;
    std::uint64_t offset = 0;
    std::uint32_t size = 0;
};

bool materialDds(const std::string &name)
{
    const auto ends = [&](const char *suffix) {
        const std::size_t length = std::strlen(suffix);
        return name.size() >= length && name.compare(name.size() - length, length, suffix) == 0;
    };
    return ends(".dds") && (name.find("/rmnative/") != std::string::npos ||
        name.rfind("subsystems/", 0) == 0 || name.rfind("data/ships/", 0) == 0) &&
        !ends("_paintshade.dds") && !ends("_teameffect0.dds") && !ends("_teameffect1.dds") && !ends("_spec.dds");
}

class MaterialMipImporter
{
    std::ifstream archive_;
    std::map<std::string, SourceDds> assets_;
    std::ofstream output_;
    std::map<ImportedMipKey, ImportedMipEntry> index_;
    std::vector<unsigned char> encoded_, payload_, compressed_, pixels_;
    COMPRESSOR_HANDLE compressor_ = nullptr;
    bool full_ = false;

    bool decode(const std::string &name, ScratchImage &decoded)
    {
        const auto found = assets_.find(name);
        if (found == assets_.end() || found->second.size == 0 || found->second.size > 128u << 20) return false;
        const auto &source = found->second;
        encoded_.resize(source.size);
        if (!source.loose.empty())
        {
            std::ifstream file(source.loose, std::ios::binary);
            if (!file.read(reinterpret_cast<char *>(encoded_.data()), source.size)) return false;
        }
        else
        {
            archive_.clear();
            if (!archive_.seekg(source.offset).read(reinterpret_cast<char *>(encoded_.data()), source.size)) return false;
        }
        ScratchImage dds;
        if (FAILED(LoadFromDDSMemory(encoded_.data(), encoded_.size(), DDS_FLAGS_NONE, nullptr, dds))) return false;
        const auto *base = dds.GetImage(0, 0, 0);
        if (!base || base->width == 0 || base->height == 0 || base->width > 4096 || base->height > 4096) return false;
        if (base->format == DXGI_FORMAT_R8G8B8A8_UNORM) return SUCCEEDED(decoded.InitializeFromImage(*base));
        if (IsCompressed(base->format)) return SUCCEEDED(Decompress(*base, DXGI_FORMAT_R8G8B8A8_UNORM, decoded));
        return SUCCEEDED(Convert(*base, DXGI_FORMAT_R8G8B8A8_UNORM, TEX_FILTER_DEFAULT, 0.0f, decoded));
    }

    void save(const Image &base)
    {
        if (full_ || (base.width == 1 && base.height == 1)) return;
        ImportedMipEntry entry{};
        entry.key.width = static_cast<std::uint32_t>(base.width);
        entry.key.height = static_cast<std::uint32_t>(base.height);
        if (base.rowPitch != base.width * 4 || !mipDigest(base.pixels, base.slicePitch, entry.key.base) ||
            index_.find(entry.key) != index_.end()) return;
        ScratchImage mips;
        if (FAILED(GenerateMipMaps(base, TEX_FILTER_FANT | TEX_FILTER_FORCE_NON_WIC, 0, mips)))
            return; // This layout keeps its existing runtime fallback.
        payload_.clear();
        for (size_t mip = 1; mip < mips.GetImageCount(); ++mip)
        {
            const auto &image = mips.GetImages()[mip];
            for (size_t y = 0; y < image.height; ++y)
            {
                const auto *row = image.pixels + y * image.rowPitch;
                payload_.insert(payload_.end(), row, row + image.width * 4);
            }
        }
        const unsigned char *data = payload_.data();
        entry.rawSize = entry.size = static_cast<std::uint32_t>(payload_.size());
        if (compressor_)
        {
            compressed_.resize(payload_.size());
            SIZE_T bytes = 0;
            if (Compress(compressor_, payload_.data(), payload_.size(), compressed_.data(), compressed_.size(), &bytes) && bytes < payload_.size())
            {
                data = compressed_.data();
                entry.size = static_cast<std::uint32_t>(bytes);
            }
        }
        entry.offset = static_cast<std::uint64_t>(output_.tellp());
        full_ = entry.offset + entry.size + (index_.size() + 1) * sizeof(entry) > importedMipArchiveLimit ||
            index_.size() == importedMipMaxEntries;
        if (full_) return;
        if (!mipDigest(data, entry.size, entry.payload) || !output_.write(reinterpret_cast<const char *>(data), entry.size))
            throw std::runtime_error("Could not write material mip archive");
        index_.emplace(entry.key, entry);
    }

    void process(const std::string &name)
    {
        const auto hasSuffix = [&](const char *suffix) {
            const auto length = std::strlen(suffix);
            return name.size() >= length && name.compare(name.size() - length, length, suffix) == 0;
        };
        const bool normal = hasSuffix("_normal.dds");
        const bool control = hasSuffix("_material.dds") || hasSuffix("_orm.dds");
        const bool emission = hasSuffix("_emissive.dds");
        ScratchImage image;
        if (!decode(name, image)) return;
        const auto *base = image.GetImage(0, 0, 0);
        if (normal)
        {
            for (size_t i = 0; i < base->slicePitch; i += 4)
            {
                auto *p = base->pixels + i;
                const float x = p[0] / 127.5f - 1.0f;
                const float y = p[1] / 127.5f - 1.0f;
                const float z = std::sqrt(std::max(0.0f, 1.0f - x*x - y*y));
                p[0] = static_cast<unsigned char>((x * 0.5f + 0.5f) * 255.0f);
                p[1] = static_cast<unsigned char>((y * 0.5f + 0.5f) * 255.0f);
                p[2] = static_cast<unsigned char>((z * 0.5f + 0.5f) * 255.0f);
                p[3] = 255;
            }
        }
        if (!emission) save(*base);
        if (control)
        {
            for (size_t i = 0; i < base->slicePitch; i += 4)
            {
                auto *p = base->pixels + i;
                if (p[3] == 255) p[0] = static_cast<unsigned char>(255.0f * std::clamp((0.52f - p[1]/255.0f) / 0.39f, 0.0f, 1.0f));
                p[3] = 128;
            }
            save(*base);
        }
        if (emission)
        {
            ScratchImage hull;
            if (!decode(name.substr(0, name.size() - std::strlen("_emissive.dds")) + ".dds", hull)) return;
            const auto *diffuse = hull.GetImage(0, 0, 0);
            if (!meshRemasteredEmissionDimensionsValid(static_cast<unsigned>(base->width), static_cast<unsigned>(base->height),
                static_cast<unsigned>(diffuse->width), static_cast<unsigned>(diffuse->height))) return;
            pixels_.resize(diffuse->slicePitch);
            for (size_t i = 0; i < diffuse->width * diffuse->height; ++i)
            {
                const auto *p = base->pixels + (base->width == 1 && base->height == 1 ? 0 : 4*i);
                std::memcpy(pixels_.data() + i*4, p, 3);
                pixels_[4*i+3] = meshRemasteredEmissionCoverage(p, diffuse->pixels[4*i+3]);
            }
            Image material = *diffuse;
            material.pixels = pixels_.data();
            save(material);
        }
    }

public:
    ~MaterialMipImporter() { if (compressor_) CloseCompressor(compressor_); }

    void run(const fs::path &root, const fs::path &destination)
    {
        archive_.open(root / L"OpenHW-HW1.obig", std::ios::binary | std::ios::ate);
        const std::uint64_t archiveSize = archive_ ? static_cast<std::uint64_t>(archive_.tellg()) : 0;
        struct ObigHeader { char magic[8]; std::uint32_t version, count; std::uint64_t offset; } header{};
        struct ObigEntry { char name[256]; std::uint64_t offset; std::uint32_t size, crc; };
        static_assert(sizeof(ObigEntry) == 272 && sizeof(ObigHeader) == 24);
        if (!archive_.seekg(0).read(reinterpret_cast<char *>(&header), sizeof(header)) ||
            std::memcmp(header.magic,"OBIGPK01",8) || header.version != 1 || header.count > 1000000 ||
            header.offset != sizeof(header) + std::uint64_t(header.count) * sizeof(ObigEntry) || header.offset > archiveSize)
            throw std::runtime_error("Invalid installed OpenHW asset archive");
        for (unsigned int i = 0; i < header.count; ++i)
        {
            ObigEntry entry{};
            if (!archive_.read(reinterpret_cast<char *>(&entry), sizeof(entry)) || !std::memchr(entry.name, 0, sizeof(entry.name)) ||
                entry.offset < header.offset || entry.offset > archiveSize || entry.size > archiveSize - entry.offset)
                throw std::runtime_error("Invalid OpenHW asset directory");
            if (materialDds(entry.name)) assets_.emplace(entry.name, SourceDds{{},entry.offset,entry.size});
        }
        for (const auto *category : {L"R1", L"R2", L"P1", L"P2", L"P3", L"Traders", L"Derelicts", L"Subsystems", L"Data/Ships"})
        {
            const auto directory = root / category;
            if (!fs::is_directory(directory)) continue;
            for (const auto &file : fs::recursive_directory_iterator(directory))
            {
                if (!file.is_regular_file() || file.is_symlink() || file.file_size() > 128u << 20) continue;
                auto name = file.path().lexically_relative(root).generic_string();
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (materialDds(name)) assets_[name] = {file.path(),0,static_cast<std::uint32_t>(file.file_size())};
            }
        }
        CreateCompressor(COMPRESS_ALGORITHM_XPRESS, nullptr, &compressor_);
        auto temporary = destination;
        temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".pending";
        fs::create_directories(destination.parent_path());
        output_.open(temporary, std::ios::binary | std::ios::trunc);
        ImportedMipHeader outputHeader{importedMipMagic,0,0,0};
        if (!output_.write(reinterpret_cast<const char *>(&outputHeader), sizeof(outputHeader)))
            throw std::runtime_error("Could not create material mip archive");
        // Prioritize fleet hulls when the installation contains more authored
        // textures than the bounded archive can hold.
        for (const auto *prefix : {"r1/", "r2/", "data/ships/", "subsystems/", ""})
            for (const auto &asset : assets_)
            {
                if (full_) break;
                if (asset.first.rfind(prefix, 0) != 0) continue;
                if (!*prefix && (asset.first.rfind("r1/",0)==0 || asset.first.rfind("r2/",0)==0 ||
                    asset.first.rfind("data/ships/",0)==0 || asset.first.rfind("subsystems/",0)==0)) continue;
                process(asset.first);
            }
        outputHeader.indexOffset = static_cast<std::uint64_t>(output_.tellp());
        outputHeader.count = static_cast<std::uint32_t>(index_.size());
        for (const auto &item : index_)
            output_.write(reinterpret_cast<const char *>(&item.second), sizeof(item.second));
        output_.seekp(0).write(reinterpret_cast<const char *>(&outputHeader), sizeof(outputHeader));
        output_.close();
        if (!output_ || index_.empty() || !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            DeleteFileW(temporary.c_str());
            throw std::runtime_error("Material mip archive was not installed");
        }
        std::printf("Imported %zu exact material mip chains, %.1f MiB%s.\n", index_.size(),
            static_cast<double>(fs::file_size(destination)) / (1024.0 * 1024.0), full_ ? " (archive limit reached)" : "");
    }
};
}
