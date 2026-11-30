#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace texdb {

struct ImageRGBA {
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::uint8_t> pixels; // RGBA8

    [[nodiscard]] bool valid() const noexcept {
        return width > 0 && height > 0 && pixels.size() == static_cast<std::size_t>(width) * height * 4;
    }

    [[nodiscard]] bool hasAlpha() const noexcept;
};

// Column a texture list can be ordered by. None = the order of the database itself.
enum class ListSortKey { None, Name, Size, Alpha, State };

struct TextureEntry {
    std::string name;
    std::string line;
    int originalIndex{-1};
    bool deleted{false};
    std::optional<ImageRGBA> replacement;
};

// Byte order used by a platform's TOC, DAT record headers and texel data.
enum class Endian { Little, Big };

struct PlatformInfo {
    std::string tag; // dxt / etc / pvr / ps3 / ...
    Endian endian{Endian::Little};
    std::filesystem::path datPath;
    std::filesystem::path tocPath;
    std::filesystem::path tmbPath;
    std::uint32_t datSize{};
    std::vector<std::int32_t> offsets;
};

class TextureDatabase {
public:
    static TextureDatabase Open(const std::filesystem::path& txtFile);

    [[nodiscard]] const std::filesystem::path& sourceTxt() const noexcept {
        return m_txtPath;
    }
    [[nodiscard]] const std::filesystem::path& sourceDir() const noexcept {
        return m_sourceDir;
    }
    [[nodiscard]] const std::string& baseName() const noexcept {
        return m_baseName;
    }
    [[nodiscard]] const std::vector<TextureEntry>& entries() const noexcept {
        return m_entries;
    }
    [[nodiscard]] std::vector<TextureEntry>& entries() noexcept {
        return m_entries;
    }
    [[nodiscard]] const std::vector<PlatformInfo>& platforms() const noexcept {
        return m_platforms;
    }

    [[nodiscard]] int findByName(const std::string& name) const;
    [[nodiscard]] std::uint32_t widthOf(std::size_t index) const;
    [[nodiscard]] std::uint32_t heightOf(std::size_t index) const;
    [[nodiscard]] int alphaModeOf(std::size_t index) const;
    [[nodiscard]] bool mipModeOf(std::size_t index) const;
    [[nodiscard]] bool isAffiliate(std::size_t index) const;
    [[nodiscard]] bool isModified(std::size_t index) const;

    // Affiliate rows have no image of their own: the game uses the image of another texture.
    // The texture an affiliate points to (-1 if `index` is not an affiliate or the target is missing).
    [[nodiscard]] int affiliateTargetOf(std::size_t index) const;
    // The texture whose image an affiliate finally uses (follows affiliate -> affiliate chains).
    // -1 if `index` is not an affiliate, or the chain ends at a missing texture.
    [[nodiscard]] int affiliateRootOf(std::size_t index) const;
    // Name written in the affiliate= property ("" if `index` is not an affiliate).
    [[nodiscard]] std::string affiliateTargetName(std::size_t index) const;
    // All (not deleted) affiliates that point to the texture `index`.
    [[nodiscard]] std::vector<std::size_t> affiliatesOf(std::size_t index) const;

    // Orders a list of entry indices for display only. The entries (and so the saved
    // files) are never touched. Name sorting is case-insensitive and numeric-aware
    // ("tex2" before "tex10"); equal keys keep the database order, in both directions.
    void sortIndices(std::vector<std::size_t>& indices, ListSortKey key, bool ascending) const;

    // `sourceFileHash` is hash32 of the imported image file's bytes; it is written as png=.
    // img= is always computed from the RGBA pixels.
    void replace(std::size_t index, ImageRGBA image, std::optional<std::uint32_t> sourceFileHash = std::nullopt);
    std::size_t add(std::string name, ImageRGBA image, std::optional<std::uint32_t> sourceFileHash = std::nullopt);
    void erase(std::size_t index);

    [[nodiscard]] ImageRGBA decode(std::size_t index, std::string* sourceDescription = nullptr) const;

    void saveAs(const std::filesystem::path& outputDir) const;

    // Writes the database over its own files (txt, dat, toc, sz, tmb). The new files are built
    // in a temporary folder first; files whose content did not change are left alone. With
    // keepBackup, a file that gets replaced is first copied to "<name>.bak", unless such a
    // backup already exists, so the .bak keeps holding the original. This object still points
    // into the old dat/toc afterwards: open the database again before using it.
    void saveInPlace(bool keepBackup = true) const;

    [[nodiscard]] std::string validationSummary() const;

    static std::uint32_t hash32(const std::string& text) noexcept;
    static std::uint32_t hash32(const std::uint8_t* data, std::size_t size) noexcept;
    // img= value of a TXT row: hash32 over the RGBA8 pixel bytes of the source image.
    static std::uint32_t imageHash(const ImageRGBA& image) noexcept;
    static std::uint16_t hash16(const std::string& text) noexcept {
        return static_cast<std::uint16_t>(hash32(text) & 0xFFFF);
    }

private:
    // Entry whose width/height an entry displays: itself, or for an affiliate the texture it
    // points to (followed through chains). Unresolvable affiliates return `index` (size 0).
    [[nodiscard]] std::size_t sizeSourceIndex(std::size_t index) const;

    struct Row {
        bool isTexture{false};
        int entryIndex{-1};
        std::string raw;
    };

    struct RecordHeader {
        std::uint16_t hash{};
        std::uint16_t encoding{};
        std::uint16_t width{};
        std::uint16_t heightMask{};
        std::uint32_t storedSize{};
        std::uint32_t rle{};
    };

    std::filesystem::path m_txtPath;
    std::filesystem::path m_sourceDir;
    std::string m_baseName;
    std::vector<Row> m_rows;
    std::vector<TextureEntry> m_entries;
    // name -> first non-deleted entry with that name; built on first lookup, kept up to date by
    // add(), dropped by erase(). Makes findByName O(1) instead of scanning every entry.
    mutable std::unordered_map<std::string, std::size_t> m_nameIndex;
    mutable bool m_nameIndexValid{false};
    std::vector<PlatformInfo> m_platforms;

    static RecordHeader readHeader(const PlatformInfo& platform, int originalIndex);
    static std::uint64_t recordSpan(const PlatformInfo& platform, int originalIndex);
    static ImageRGBA decodeRecord(const PlatformInfo& platform, int originalIndex, const std::string& name);

    static std::string makeImageLine(const std::string& name, const ImageRGBA& image, int alphaMode = 2,
                                     std::optional<std::uint32_t> sourceFileHash = std::nullopt);
    static std::string updateImageLine(std::string line, const ImageRGBA& image,
                                       std::optional<std::uint32_t> sourceFileHash = std::nullopt);
};

} // namespace texdb
