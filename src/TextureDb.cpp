#include "TextureDb.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace texdb {
namespace {

using std::uint8_t;
using std::uint16_t;
using std::uint32_t;
using std::uint64_t;

constexpr uint16_t ENC_RGBA8888 = 0x1401;
constexpr uint16_t ENC_RGBA4444 = 0x8033;
constexpr uint16_t ENC_RGB565 = 0x8363;
constexpr uint16_t ENC_DXT1 = 0x83F0;
constexpr uint16_t ENC_DXT5 = 0x83F3;

std::vector<uint8_t> readAll(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) {
        throw std::runtime_error("Cannot open file: " + p.string());
    }
    f.seekg(0, std::ios::end);
    const auto n = f.tellg();
    f.seekg(0, std::ios::beg);
    if (n < 0) {
        throw std::runtime_error("Cannot determine file size: " + p.string());
    }
    std::vector<uint8_t> b(static_cast<std::size_t>(n));
    if (!b.empty()) {
        f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()));
    }
    if (!f && !b.empty()) {
        throw std::runtime_error("Cannot read file: " + p.string());
    }
    return b;
}

std::string readText(const std::filesystem::path& p) {
    auto b = readAll(p);
    if (b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        return std::string(reinterpret_cast<const char*>(b.data() + 3), b.size() - 3);
    }
    return std::string(reinterpret_cast<const char*>(b.data()), b.size());
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t e = text.find('\n', pos);
        std::string line = text.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        out.push_back(std::move(line));
        if (e == std::string::npos) {
            break;
        }
        pos = e + 1;
    }
    if (!out.empty() && out.back().empty() && !text.empty() && text.back() == '\n') {
        out.pop_back();
    }
    return out;
}

bool startsWith(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), s.begin());
}

bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && std::equal(suffix.rbegin(), suffix.rend(), s.rbegin());
}

std::string parseTextureName(const std::string& line) {
    if (line.size() < 3 || line.front() != '"') return {};
    const auto q = line.find('"', 1);
    if (q == std::string::npos) return {};
    return line.substr(1, q - 1);
}

std::optional<std::string> getProperty(const std::string& line, const std::string& key) {
    const std::string needle = key + "=";
    std::size_t pos = 0;
    while ((pos = line.find(needle, pos)) != std::string::npos) {
        if (pos > 0) {
            const char prev = line[pos - 1];
            if (prev != ' ' && prev != '\t' && prev != '"') {
                pos += needle.size();
                continue;
            }
        }
        std::size_t begin = pos + needle.size();
        // "key=value with spaces" : the whole key=value token is quoted, so the value runs to the closing quote.
        if (pos > 0 && line[pos - 1] == '"') {
            const auto end = line.find('"', begin);
            return end == std::string::npos ? line.substr(begin) : line.substr(begin, end - begin);
        }
        if (begin < line.size() && line[begin] == '"') {
            const auto end = line.find('"', begin + 1);
            if (end == std::string::npos) {
                return line.substr(begin + 1);
            }
            return line.substr(begin + 1, end - begin - 1);
        }
        std::size_t end = begin;
        while (end < line.size() && line[end] != ' ' && line[end] != '\t' && line[end] != '"') {
            ++end;
        }
        return line.substr(begin, end - begin);
    }
    return std::nullopt;
}

int getIntProperty(const std::string& line, const std::string& key, int fallback) {
    const auto v = getProperty(line, key);
    if (!v || v->empty()) {
        return fallback;
    }
    int result = fallback;
    const char* first = v->data();
    const char* last = first + v->size();
    const auto [ptr, ec] = std::from_chars(first, last, result);
    return (ec == std::errc{} && ptr == last) ? result : fallback;
}

std::string removeProperty(std::string line, const std::string& key) {
    const std::string quotedNeedle = "\"" + key + "=";
    if (const auto qp = line.find(quotedNeedle); qp != std::string::npos) {
        const auto qe = line.find('"', qp + quotedNeedle.size());
        if (qe != std::string::npos) {
            std::size_t from = qp;
            if (from > 0 && line[from - 1] == ' ') {
                --from;
            }
            line.erase(from, qe - from + 1);
        }
    }

    const std::string needle = key + "=";
    std::size_t p = line.find(needle);
    if (p == std::string::npos) {
        return line;
    }
    std::size_t from = p;
    while (from > 0 && line[from - 1] == ' ') {
        --from;
    }
    std::size_t to = p + needle.size();
    while (to < line.size() && line[to] != ' ' && line[to] != '\t' && line[to] != '"') {
        ++to;
    }
    line.erase(from, to - from);
    return line;
}

std::string setProperty(std::string line, const std::string& key, const std::string& value) {
    const std::string needle = key + "=";
    std::size_t p = line.find(needle);
    if (p != std::string::npos) {
        std::size_t begin = p + needle.size();
        std::size_t end = begin;
        while (end < line.size() && line[end] != ' ' && line[end] != '\t' && line[end] != '"') {
            ++end;
        }
        line.replace(begin, end - begin, value);
        return line;
    }
    if (!line.empty() && line.back() != ' ') {
        line.push_back(' ');
    }
    line += key + "=" + value;
    return line;
}

std::string hex8(uint32_t v) {
    char buf[9]{};
    static constexpr char digits[] = "0123456789abcdef";
    for (int i = 7; i >= 0; --i) {
        buf[i] = digits[v & 0xF];
        v >>= 4;
    }
    return std::string(buf, 8);
}

// Sets key=value. A missing key is inserted right after `afterKey` (so new rows keep the
// usual "width height png img ..." order); if that key is absent too, it is appended.
std::string setPropertyAfter(std::string line, const std::string& key, const std::string& value,
                             const std::string& afterKey) {
    if (getProperty(line, key).has_value()) {
        return setProperty(std::move(line), key, value);
    }
    const std::string needle = afterKey + "=";
    const std::size_t p = line.find(needle);
    if (p == std::string::npos) {
        return setProperty(std::move(line), key, value);
    }
    std::size_t end = p + needle.size();
    while (end < line.size() && line[end] != ' ' && line[end] != '\t' && line[end] != '"') {
        ++end;
    }
    line.insert(end, " " + key + "=" + value);
    return line;
}

// Case-insensitive ASCII compare where digit runs compare by value ("tex2" < "tex10").
int naturalCompare(const std::string& a, const std::string& b) {
    const auto lower = [](unsigned char c) { return static_cast<int>(c >= 'A' && c <= 'Z' ? c + 32 : c); };
    const auto isDigit = [](unsigned char c) { return c >= '0' && c <= '9'; };
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < a.size() && j < b.size()) {
        if (isDigit(static_cast<unsigned char>(a[i])) && isDigit(static_cast<unsigned char>(b[j]))) {
            std::size_t ie = i;
            std::size_t je = j;
            while (ie < a.size() && isDigit(static_cast<unsigned char>(a[ie]))) ++ie;
            while (je < b.size() && isDigit(static_cast<unsigned char>(b[je]))) ++je;
            std::size_t is = i;
            std::size_t js = j;
            while (is + 1 < ie && a[is] == '0') ++is; // ignore leading zeros
            while (js + 1 < je && b[js] == '0') ++js;
            if (ie - is != je - js) {
                return (ie - is) < (je - js) ? -1 : 1;
            }
            const int c = a.compare(is, ie - is, b, js, je - js);
            if (c != 0) {
                return c < 0 ? -1 : 1;
            }
            i = ie;
            j = je;
            continue;
        }
        const int ca = lower(static_cast<unsigned char>(a[i]));
        const int cb = lower(static_cast<unsigned char>(b[j]));
        if (ca != cb) {
            return ca < cb ? -1 : 1;
        }
        ++i;
        ++j;
    }
    if (i < a.size()) return 1;
    if (j < b.size()) return -1;
    return 0;
}

uint16_t rd16(const uint8_t* p, Endian e) {
    if (e == Endian::Big) {
        return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
    }
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}
uint32_t rd32(const uint8_t* p, Endian e) {
    if (e == Endian::Big) {
        return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
    }
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void wr16(std::ostream& o, uint16_t v, Endian e) {
    const std::array<uint8_t, 2> b = e == Endian::Big
        ? std::array<uint8_t, 2>{static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)}
        : std::array<uint8_t, 2>{static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)};
    o.write(reinterpret_cast<const char*>(b.data()), b.size());
}
void wr32(std::ostream& o, uint32_t v, Endian e) {
    const std::array<uint8_t, 4> b = e == Endian::Big
        ? std::array<uint8_t, 4>{static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)}
        : std::array<uint8_t, 4>{static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 24)};
    o.write(reinterpret_cast<const char*>(b.data()), b.size());
}

// PS3 databases are big-endian; every other platform tag seen so far is little-endian.
Endian endianForTag(const std::string& tag);

std::string lowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

Endian endianForTag(const std::string& tag) {
    return lowerAscii(tag) == "ps3" ? Endian::Big : Endian::Little;
}

bool isPs3(const PlatformInfo& p) {
    return lowerAscii(p.tag) == "ps3";
}

// Rebuilds the offset table by walking the DAT. Records are stored back to back in TXT
// order; affiliate entries have no record. Every record's hash must match its TXT name.
std::vector<std::int32_t> scanDatOffsets(const std::filesystem::path& datPath, uint32_t datSize,
                                         const std::vector<TextureEntry>& entries, Endian endian,
                                         const std::string& tag) {
    std::ifstream f(datPath, std::ios::binary);
    if (!f) {
        throw std::runtime_error("Cannot open DAT: " + datPath.string());
    }
    std::vector<std::int32_t> offsets;
    offsets.reserve(entries.size());
    uint64_t pos = 0;
    for (const auto& e : entries) {
        if (getProperty(e.line, "affiliate").has_value()) {
            offsets.push_back(-1);
            continue;
        }
        if (pos + 16 > datSize) {
            throw std::runtime_error("DAT ends before record for '" + e.name + "' (" + tag + ")");
        }
        f.seekg(static_cast<std::streamoff>(pos), std::ios::beg);
        std::array<uint8_t, 16> b{};
        f.read(reinterpret_cast<char*>(b.data()), b.size());
        if (f.gcount() != static_cast<std::streamsize>(b.size())) {
            throw std::runtime_error("Truncated DAT header while scanning '" + e.name + "'");
        }
        const uint16_t hash = rd16(b.data(), endian);
        if (hash != TextureDatabase::hash16(e.name)) {
            std::ostringstream ss;
            ss << "DAT record hash mismatch for '" << e.name << "' at offset " << pos << " (" << tag << ")";
            throw std::runtime_error(ss.str());
        }
        const uint32_t stored = rd32(b.data() + 8, endian);
        offsets.push_back(static_cast<std::int32_t>(pos));
        // Header is 12 bytes before the stored block, which includes the 4-byte RLE word.
        pos += 12ull + stored;
        if (pos > datSize) {
            throw std::runtime_error("DAT record for '" + e.name + "' runs past end of file (" + tag + ")");
        }
    }
    return offsets;
}

std::size_t encodedMipSize(uint16_t encoding, uint32_t w, uint32_t h) {
    switch (encoding) {
    case ENC_RGBA8888:
        return static_cast<std::size_t>(w) * h * 4;
    case ENC_RGB565:
    case ENC_RGBA4444:
        return static_cast<std::size_t>(w) * h * 2;
    case ENC_DXT1:
        return static_cast<std::size_t>((w + 3) / 4) * ((h + 3) / 4) * 8;
    case ENC_DXT5:
        return static_cast<std::size_t>((w + 3) / 4) * ((h + 3) / 4) * 16;
    default:
        return 0;
    }
}

std::size_t totalEncodedSize(uint16_t encoding, uint32_t w, uint32_t h, bool hasMipChain, bool ps3) {
    std::size_t total = encodedMipSize(encoding, w, h);
    if (!hasMipChain || total == 0) {
        return total;
    }

    // Non-PS3 DXT chains stop at 4x4, as the original reader did. PS3 chains go down to 1x1.
    if (!ps3 && (encoding == ENC_DXT1 || encoding == ENC_DXT5)) {
        while (w > 4 && h > 4) {
            w = std::max<uint32_t>(1, w / 2);
            h = std::max<uint32_t>(1, h / 2);
            total += encodedMipSize(encoding, w, h);
        }
        return total;
    }

    while (w > 1 || h > 1) {
        w = std::max<uint32_t>(1, w / 2);
        h = std::max<uint32_t>(1, h / 2);
        total += encodedMipSize(encoding, w, h);
    }
    return total;
}

std::size_t rlePixelBlockSize(uint16_t encoding) {
    switch (encoding) {
    case ENC_DXT1:
        return 8;
    case ENC_DXT5:
        return 16;
    case ENC_RGBA8888:
        return 4;
    case ENC_RGB565:
    case ENC_RGBA4444:
        return 2;
    default:
        return 4;
    }
}

std::vector<uint8_t> rleDecompress(const std::vector<uint8_t>& stored, std::size_t expected, std::size_t pixelBlockSize, Endian e) {
    if (stored.size() < 4) {
        throw std::runtime_error("Broken RLE payload");
    }
    // The first 4 bytes are the RLE word; the control byte is its least significant byte,
    // which is the first byte for little-endian and the last byte for big-endian.
    const uint8_t control = e == Endian::Big ? stored[3] : stored[0];
    const std::size_t block = std::max<std::size_t>(4, pixelBlockSize);
    std::vector<uint8_t> out;
    out.reserve(expected);

    std::size_t in = 4;
    while (in < stored.size() && out.size() < expected) {
        if (stored[in] != control) {
            const std::size_t copy = std::min(block, expected - out.size());
            if (in + copy > stored.size()) {
                throw std::runtime_error("Truncated RLE stream");
            }
            out.insert(out.end(), stored.begin() + static_cast<std::ptrdiff_t>(in), stored.begin() + static_cast<std::ptrdiff_t>(in + copy));
            in += block;
        } else {
            if (in + 2 + block > stored.size()) {
                throw std::runtime_error("Truncated RLE repeat");
            }
            const uint8_t count = stored[in + 1];
            in += 2;
            for (uint32_t n = 0; n < count && out.size() < expected; ++n) {
                const std::size_t copy = std::min(block, expected - out.size());
                out.insert(out.end(), stored.begin() + static_cast<std::ptrdiff_t>(in), stored.begin() + static_cast<std::ptrdiff_t>(in + copy));
            }
            in += block;
        }
    }
    if (out.size() < expected) {
        throw std::runtime_error("RLE stream decoded to fewer bytes than expected");
    }
    out.resize(expected);
    return out;
}

struct Color { uint8_t r, g, b, a; };

Color rgb565(uint16_t c) {
    const uint8_t r5 = static_cast<uint8_t>((c >> 11) & 31);
    const uint8_t g6 = static_cast<uint8_t>((c >> 5) & 63);
    const uint8_t b5 = static_cast<uint8_t>(c & 31);
    return Color{static_cast<uint8_t>((r5 << 3) | (r5 >> 2)), static_cast<uint8_t>((g6 << 2) | (g6 >> 4)), static_cast<uint8_t>((b5 << 3) | (b5 >> 2)), 255};
}

void putPixel(ImageRGBA& img, uint32_t x, uint32_t y, const Color& c) {
    if (x >= img.width || y >= img.height) {
        return;
    }
    const std::size_t p = (static_cast<std::size_t>(y) * img.width + x) * 4;
    img.pixels[p + 0] = c.r;
    img.pixels[p + 1] = c.g;
    img.pixels[p + 2] = c.b;
    img.pixels[p + 3] = c.a;
}

ImageRGBA decodeDxt1(const std::vector<uint8_t>& data, uint32_t w, uint32_t h, Endian e) {
    const std::size_t need = encodedMipSize(ENC_DXT1, w, h);
    if (data.size() < need) {
        throw std::runtime_error("DXT1 payload is truncated");
    }
    ImageRGBA out{w, h, std::vector<uint8_t>(static_cast<std::size_t>(w) * h * 4)};
    std::size_t p = 0;
    for (uint32_t by = 0; by < (h + 3) / 4; ++by) {
        for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
            const uint16_t c0 = rd16(&data[p], e);
            const uint16_t c1 = rd16(&data[p + 2], e);
            const uint32_t bits = rd32(&data[p + 4], e);
            p += 8;
            std::array<Color, 4> pal{};
            pal[0] = rgb565(c0);
            pal[1] = rgb565(c1);
            if (c0 > c1) {
                pal[2] = Color{static_cast<uint8_t>((2 * pal[0].r + pal[1].r) / 3), static_cast<uint8_t>((2 * pal[0].g + pal[1].g) / 3), static_cast<uint8_t>((2 * pal[0].b + pal[1].b) / 3), 255};
                pal[3] = Color{static_cast<uint8_t>((pal[0].r + 2 * pal[1].r) / 3), static_cast<uint8_t>((pal[0].g + 2 * pal[1].g) / 3), static_cast<uint8_t>((pal[0].b + 2 * pal[1].b) / 3), 255};
            } else {
                pal[2] = Color{static_cast<uint8_t>((pal[0].r + pal[1].r) / 2), static_cast<uint8_t>((pal[0].g + pal[1].g) / 2), static_cast<uint8_t>((pal[0].b + pal[1].b) / 2), 255};
                pal[3] = Color{0, 0, 0, 0};
            }
            for (uint32_t py = 0; py < 4; ++py) {
                for (uint32_t px = 0; px < 4; ++px) {
                    const uint32_t idx = (bits >> (2 * (py * 4 + px))) & 3u;
                    putPixel(out, bx * 4 + px, by * 4 + py, pal[idx]);
                }
            }
        }
    }
    return out;
}

ImageRGBA decodeDxt5(const std::vector<uint8_t>& data, uint32_t w, uint32_t h, Endian e) {
    const std::size_t need = encodedMipSize(ENC_DXT5, w, h);
    if (data.size() < need) {
        throw std::runtime_error("DXT5 payload is truncated");
    }
    ImageRGBA out{w, h, std::vector<uint8_t>(static_cast<std::size_t>(w) * h * 4)};
    std::size_t p = 0;
    for (uint32_t by = 0; by < (h + 3) / 4; ++by) {
        for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
            const uint8_t a0 = data[p + 0];
            const uint8_t a1 = data[p + 1];
            uint64_t abits = 0;
            for (int i = 0; i < 6; ++i) {
                abits |= static_cast<uint64_t>(data[p + 2 + i]) << (8 * i);
            }
            std::array<uint8_t, 8> alpha{};
            alpha[0] = a0; alpha[1] = a1;
            if (a0 > a1) {
                for (int i = 1; i <= 6; ++i)
                    alpha[i + 1] = static_cast<uint8_t>(((7 - i) * a0 + i * a1) / 7);
            } else {
                for (int i = 1; i <= 4; ++i)
                    alpha[i + 1] = static_cast<uint8_t>(((5 - i) * a0 + i * a1) / 5);
                alpha[6] = 0; alpha[7] = 255;
            }

            const uint16_t c0 = rd16(&data[p + 8], e);
            const uint16_t c1 = rd16(&data[p + 10], e);
            const uint32_t cbits = rd32(&data[p + 12], e);
            p += 16;
            std::array<Color, 4> pal{};
            pal[0] = rgb565(c0); pal[1] = rgb565(c1);
            pal[2] = Color{static_cast<uint8_t>((2 * pal[0].r + pal[1].r) / 3), static_cast<uint8_t>((2 * pal[0].g + pal[1].g) / 3), static_cast<uint8_t>((2 * pal[0].b + pal[1].b) / 3), 255};
            pal[3] = Color{static_cast<uint8_t>((pal[0].r + 2 * pal[1].r) / 3), static_cast<uint8_t>((pal[0].g + 2 * pal[1].g) / 3), static_cast<uint8_t>((pal[0].b + 2 * pal[1].b) / 3), 255};

            for (uint32_t py = 0; py < 4; ++py) {
                for (uint32_t px = 0; px < 4; ++px) {
                    const uint32_t n = py * 4 + px;
                    const uint32_t ci = (cbits >> (2 * n)) & 3;
                    const uint32_t ai = static_cast<uint32_t>((abits >> (3 * n)) & 7);
                    Color c = pal[ci]; c.a = alpha[ai];
                    putPixel(out, bx * 4 + px, by * 4 + py, c);
                }
            }
        }
    }
    return out;
}

ImageRGBA decode565(const std::vector<uint8_t>& data, uint32_t w, uint32_t h, Endian e) {
    const std::size_t need = static_cast<std::size_t>(w) * h * 2;
    if (data.size() < need) {
        throw std::runtime_error("RGB565 payload is truncated");
    }
    ImageRGBA out{w, h, std::vector<uint8_t>(static_cast<std::size_t>(w) * h * 4)};
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
        const auto c = rgb565(rd16(&data[i * 2], e));
        out.pixels[i * 4 + 0] = c.r;
        out.pixels[i * 4 + 1] = c.g;
        out.pixels[i * 4 + 2] = c.b;
        out.pixels[i * 4 + 3] = 255;
    }
    return out;
}

ImageRGBA decode4444(const std::vector<uint8_t>& data, uint32_t w, uint32_t h, Endian e) {
    const std::size_t need = static_cast<std::size_t>(w) * h * 2;
    if (data.size() < need) {
        throw std::runtime_error("RGBA4444 payload is truncated");
    }
    ImageRGBA out{w, h, std::vector<uint8_t>(static_cast<std::size_t>(w) * h * 4)};
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
        const uint16_t v = rd16(&data[i * 2], e);
        const uint8_t r = static_cast<uint8_t>((v >> 12) & 0xF);
        const uint8_t g = static_cast<uint8_t>((v >> 8) & 0xF);
        const uint8_t b = static_cast<uint8_t>((v >> 4) & 0xF);
        const uint8_t a = static_cast<uint8_t>(v & 0xF);
        out.pixels[i * 4 + 0] = static_cast<uint8_t>(r * 17);
        out.pixels[i * 4 + 1] = static_cast<uint8_t>(g * 17);
        out.pixels[i * 4 + 2] = static_cast<uint8_t>(b * 17);
        out.pixels[i * 4 + 3] = static_cast<uint8_t>(a * 17);
    }
    return out;
}

// ---- DXT encoding: the inverse of decodeDxt1 / decodeDxt5 ----
// Colour and alpha endpoints are written little-endian, which matches the PS3 texel
// data. Every colour block uses 4-colour mode (c0 > c1), which the decoders expect.

uint16_t packRgb565(int r, int g, int b) {
    const int r5 = std::clamp((r * 31 + 127) / 255, 0, 31);
    const int g6 = std::clamp((g * 63 + 127) / 255, 0, 63);
    const int b5 = std::clamp((b * 31 + 127) / 255, 0, 31);
    return static_cast<uint16_t>((r5 << 11) | (g6 << 5) | b5);
}

// Chooses endpoints for a block of 16 colours and returns the 2-bit indices, in the
// same order the decoders read them (pixel n uses bits 2n..2n+1).
void encodeColourBlock(const std::array<Color, 16>& px, uint16_t& c0, uint16_t& c1, uint32_t& bits) {
    int lo = 0, hi = 0;
    for (int i = 1; i < 16; ++i) {
        const int li = 2 * px[i].r + 5 * px[i].g + px[i].b;
        if (li > 2 * px[hi].r + 5 * px[hi].g + px[hi].b) hi = i;
        if (li < 2 * px[lo].r + 5 * px[lo].g + px[lo].b) lo = i;
    }
    c0 = packRgb565(px[hi].r, px[hi].g, px[hi].b);
    c1 = packRgb565(px[lo].r, px[lo].g, px[lo].b);
    if (c0 == c1) {
        if (c0 > 0) c1 = static_cast<uint16_t>(c0 - 1);
        else c0 = static_cast<uint16_t>(c1 + 1);
    }
    if (c0 < c1) std::swap(c0, c1);

    // Same palette the decoder builds from the endpoints.
    const Color p0 = rgb565(c0), p1 = rgb565(c1);
    const std::array<Color, 4> pal{
        p0, p1,
        Color{static_cast<uint8_t>((2 * p0.r + p1.r) / 3), static_cast<uint8_t>((2 * p0.g + p1.g) / 3), static_cast<uint8_t>((2 * p0.b + p1.b) / 3), 255},
        Color{static_cast<uint8_t>((p0.r + 2 * p1.r) / 3), static_cast<uint8_t>((p0.g + 2 * p1.g) / 3), static_cast<uint8_t>((p0.b + 2 * p1.b) / 3), 255},
    };
    bits = 0;
    for (int n = 0; n < 16; ++n) {
        int best = 0;
        long bestErr = -1;
        for (int k = 0; k < 4; ++k) {
            const long dr = px[n].r - pal[k].r, dg = px[n].g - pal[k].g, db = px[n].b - pal[k].b;
            const long err = dr * dr + dg * dg + db * db;
            if (bestErr < 0 || err < bestErr) { bestErr = err; best = k; }
        }
        bits |= static_cast<uint32_t>(best) << (2 * n);
    }
}

// Alpha block for DXT5: 2 endpoints + 16 3-bit indices (48 bits, little-endian).
void encodeAlphaBlock(const std::array<Color, 16>& px, uint8_t& a0, uint8_t& a1, uint64_t& bits) {
    int lo = 0, hi = 0;
    for (int i = 1; i < 16; ++i) {
        if (px[i].a > px[hi].a) hi = i;
        if (px[i].a < px[lo].a) lo = i;
    }
    int A0 = px[hi].a, A1 = px[lo].a;
    if (A0 == A1) {
        if (A0 < 255) A0 += 1;
        else A1 -= 1;
    }
    if (A0 < A1) std::swap(A0, A1);
    a0 = static_cast<uint8_t>(A0);
    a1 = static_cast<uint8_t>(A1);

    std::array<int, 8> pal{};
    pal[0] = a0; pal[1] = a1;
    for (int i = 1; i <= 6; ++i) pal[i + 1] = ((7 - i) * a0 + i * a1) / 7;

    bits = 0;
    for (int n = 0; n < 16; ++n) {
        int best = 0, bestErr = -1;
        for (int k = 0; k < 8; ++k) {
            const int err = std::abs(static_cast<int>(px[n].a) - pal[k]);
            if (bestErr < 0 || err < bestErr) { bestErr = err; best = k; }
        }
        bits |= static_cast<uint64_t>(best) << (3 * n);
    }
}

// Encodes one image level. Partial blocks at the right and bottom edges repeat the last row/column.
std::vector<uint8_t> encodeDxtLevel(const ImageRGBA& img, bool dxt5) {
    const uint32_t bw = (img.width + 3) / 4, bh = (img.height + 3) / 4;
    std::vector<uint8_t> out;
    out.reserve(static_cast<std::size_t>(bw) * bh * (dxt5 ? 16 : 8));
    for (uint32_t by = 0; by < bh; ++by) {
        for (uint32_t bx = 0; bx < bw; ++bx) {
            std::array<Color, 16> px{};
            for (uint32_t py = 0; py < 4; ++py) {
                for (uint32_t pxi = 0; pxi < 4; ++pxi) {
                    const uint32_t x = std::min(bx * 4 + pxi, img.width - 1);
                    const uint32_t y = std::min(by * 4 + py, img.height - 1);
                    const std::size_t i = (static_cast<std::size_t>(y) * img.width + x) * 4;
                    px[py * 4 + pxi] = Color{img.pixels[i], img.pixels[i + 1], img.pixels[i + 2], img.pixels[i + 3]};
                }
            }
            if (dxt5) {
                uint8_t a0 = 0, a1 = 0;
                uint64_t abits = 0;
                encodeAlphaBlock(px, a0, a1, abits);
                out.push_back(a0);
                out.push_back(a1);
                for (int i = 0; i < 6; ++i) out.push_back(static_cast<uint8_t>(abits >> (8 * i)));
            }
            uint16_t c0 = 0, c1 = 0;
            uint32_t cbits = 0;
            encodeColourBlock(px, c0, c1, cbits);
            out.push_back(static_cast<uint8_t>(c0));
            out.push_back(static_cast<uint8_t>(c0 >> 8));
            out.push_back(static_cast<uint8_t>(c1));
            out.push_back(static_cast<uint8_t>(c1 >> 8));
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(cbits >> (8 * i)));
        }
    }
    return out;
}

std::string encodingName(uint16_t e) {
    switch (e) {
    case ENC_RGBA8888:
        return "RGBA8888";
    case ENC_RGBA4444:
        return "RGBA4444";
    case ENC_RGB565:
        return "RGB565";
    case ENC_DXT1:
        return "DXT1";
    case ENC_DXT5:
        return "DXT5";
    case 0x8C02:
        return "PVRTC";
    default: {
        std::ostringstream ss;
        ss << "0x" << std::hex << std::uppercase << e;
        return ss.str();
    }
    }
}

void copyRange(std::ifstream& in, std::ofstream& out, uint64_t offset, uint64_t count) {
    constexpr std::size_t BUF = 1 << 20;
    std::vector<char> buffer(BUF);
    in.clear();
    in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!in) {
        throw std::runtime_error("Seek failed while copying DAT record");
    }
    while (count) {
        const std::size_t n = static_cast<std::size_t>(std::min<uint64_t>(count, buffer.size()));
        in.read(buffer.data(), static_cast<std::streamsize>(n));
        if (in.gcount() != static_cast<std::streamsize>(n)) {
            throw std::runtime_error("Unexpected EOF in DAT");
        }
        out.write(buffer.data(), static_cast<std::streamsize>(n));
        if (!out) {
            throw std::runtime_error("Write failed while rebuilding DAT");
        }
        count -= n;
    }
}

} // namespace

bool ImageRGBA::hasAlpha() const noexcept {
    if (!valid()) {
        return false;
    }
    for (std::size_t i = 3; i < pixels.size(); i += 4) {
        if (pixels[i] != 255) {
            return true;
        }
    }
    return false;
}

std::uint32_t TextureDatabase::hash32(const std::uint8_t* data, std::size_t size) noexcept {
    uint32_t h = 0;
    for (std::size_t i = 0; i < size; ++i) {
        h += (h << 5);
        h += static_cast<uint32_t>(data[i]);
    }
    h += (h >> 5);
    return h;
}

std::uint32_t TextureDatabase::hash32(const std::string& text) noexcept {
    return hash32(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

std::uint32_t TextureDatabase::imageHash(const ImageRGBA& image) noexcept {
    return hash32(image.pixels.data(), image.pixels.size());
}

TextureDatabase TextureDatabase::Open(const std::filesystem::path& txtFile) {
    TextureDatabase db;
    db.m_txtPath = std::filesystem::absolute(txtFile);
    db.m_sourceDir = db.m_txtPath.parent_path();
    db.m_baseName = db.m_txtPath.stem().string();

    if (!std::filesystem::exists(db.m_txtPath))
        throw std::runtime_error("TXT database file does not exist");

    const auto lines = splitLines(readText(db.m_txtPath));
    int textureIndex = 0;
    for (const auto& line : lines) {
        const std::string name = parseTextureName(line);
        if (!name.empty()) {
            TextureEntry e;
            e.name = name;
            e.line = line;
            e.originalIndex = textureIndex;
            db.m_entries.push_back(std::move(e));
            db.m_rows.push_back(Row{true, textureIndex, {}});
            ++textureIndex;
        } else {
            db.m_rows.push_back(Row{false, -1, line});
        }
    }
    if (db.m_entries.empty()) {
        throw std::runtime_error("No texture entries found in TXT file");
    }

    const std::string prefix = db.m_baseName + ".";
    for (const auto& de : std::filesystem::directory_iterator(db.m_sourceDir)) {
        if (!de.is_regular_file()) {
            continue;
        }
        const std::string fn = de.path().filename().string();
        if (!startsWith(fn, prefix) || !endsWith(lowerAscii(fn), ".dat")) {
            continue;
        }
        const std::size_t tagStart = prefix.size();
        const std::size_t tagLen = fn.size() - prefix.size() - 4;
        if (tagLen == 0) {
            continue;
        }
        const std::string tag = fn.substr(tagStart, tagLen);
        const auto toc = db.m_sourceDir / (db.m_baseName + "." + tag + ".toc");
        if (!std::filesystem::exists(toc)) {
            continue;
        }

        PlatformInfo p;
        p.tag = tag;
        p.datPath = de.path();
        p.tocPath = toc;
        p.tmbPath = db.m_sourceDir / (db.m_baseName + "." + tag + ".tmb");

        auto tb = readAll(toc);
        if (tb.size() < 4 || (tb.size() - 4) % 4 != 0)
            throw std::runtime_error("Malformed TOC: " + toc.string());
        p.endian = endianForTag(tag);
        p.datSize = rd32(tb.data(), p.endian);
        const std::size_t count = (tb.size() - 4) / 4;
        if (count != db.m_entries.size()) {
            std::ostringstream ss;
            ss << "TOC entry count mismatch for " << tag << ": TXT=" << db.m_entries.size() << ", TOC=" << count;
            throw std::runtime_error(ss.str());
        }
        p.offsets.resize(count);
        for (std::size_t i = 0; i < count; ++i)
            p.offsets[i] = static_cast<std::int32_t>(rd32(tb.data() + 4 + i * 4, p.endian));

        const auto realSize = std::filesystem::file_size(p.datPath);
        if (realSize > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error("DAT is larger than 4 GiB and is not supported by this editor");
        if (p.datSize != realSize) {
            // The game ignores a TOC whose size does not match the DAT and reads the
            // offsets from the DAT itself. Do the same instead of refusing the database.
            p.offsets = scanDatOffsets(p.datPath, static_cast<uint32_t>(realSize), db.m_entries, p.endian, tag);
        }
        db.m_platforms.push_back(std::move(p));
    }

    if (db.m_platforms.empty())
        throw std::runtime_error("No matching <name>.<platform>.dat/.toc pairs were found");

    std::sort(db.m_platforms.begin(), db.m_platforms.end(), [](const auto& a, const auto& b) {
        auto rank = [](const std::string& t) {
            const auto l = lowerAscii(t);
            if (l == "dxt") {
                return 0;
            }
            if (l == "etc") {
                return 1;
            }
            if (l == "pvr") {
                return 2;
            }
            return 3;
        };
        const int ra = rank(a.tag), rb = rank(b.tag);
        return ra != rb ? ra < rb : a.tag < b.tag;
    });

    return db;
}

int TextureDatabase::findByName(const std::string& name) const {
    if (!m_nameIndexValid) {
        m_nameIndex.clear();
        m_nameIndex.reserve(m_entries.size());
        for (std::size_t i = 0; i < m_entries.size(); ++i) {
            if (!m_entries[i].deleted) {
                m_nameIndex.emplace(m_entries[i].name, i); // first one wins, like a linear scan
            }
        }
        m_nameIndexValid = true;
    }
    const auto it = m_nameIndex.find(name);
    return it == m_nameIndex.end() ? -1 : static_cast<int>(it->second);
}

std::size_t TextureDatabase::sizeSourceIndex(std::size_t index) const {
    std::size_t current = index;
    for (int hop = 0; hop < 16; ++hop) {
        const auto& e = m_entries.at(current);
        if (e.replacement) {
            return current;
        }
        const auto target = getProperty(e.line, "affiliate");
        if (!target) {
            return current;
        }
        const int next = findByName(*target);
        if (next < 0 || static_cast<std::size_t>(next) == current) {
            return index;
        }
        current = static_cast<std::size_t>(next);
    }
    return index;
}

std::uint32_t TextureDatabase::widthOf(std::size_t index) const {
    const auto& e = m_entries.at(sizeSourceIndex(index));
    if (e.replacement) {
        return e.replacement->width;
    }
    return static_cast<uint32_t>(std::max(0, getIntProperty(e.line, "width", 0)));
}
std::uint32_t TextureDatabase::heightOf(std::size_t index) const {
    const auto& e = m_entries.at(sizeSourceIndex(index));
    if (e.replacement) {
        return e.replacement->height;
    }
    return static_cast<uint32_t>(std::max(0, getIntProperty(e.line, "height", 0)));
}
int TextureDatabase::alphaModeOf(std::size_t index) const {
    return getIntProperty(m_entries.at(index).line, "alphamode", 0);
}
bool TextureDatabase::mipModeOf(std::size_t index) const {
    return getIntProperty(m_entries.at(index).line, "mipmode", 1) != 0;
}
int TextureDatabase::affiliateTargetOf(std::size_t index) const {
    const auto target = getProperty(m_entries.at(index).line, "affiliate");
    if (!target) {
        return -1;
    }
    const int found = findByName(*target);
    return found == static_cast<int>(index) ? -1 : found;
}

int TextureDatabase::affiliateRootOf(std::size_t index) const {
    if (!isAffiliate(index)) {
        return -1;
    }
    std::size_t current = index;
    for (int hop = 0; hop < 16; ++hop) {
        const int next = affiliateTargetOf(current);
        if (next < 0) {
            return -1;
        }
        current = static_cast<std::size_t>(next);
        if (!isAffiliate(current)) {
            return static_cast<int>(current);
        }
    }
    return -1; // loop
}

std::string TextureDatabase::affiliateTargetName(std::size_t index) const {
    return getProperty(m_entries.at(index).line, "affiliate").value_or(std::string());
}

std::vector<std::size_t> TextureDatabase::affiliatesOf(std::size_t index) const {
    std::vector<std::size_t> result;
    const std::string& name = m_entries.at(index).name;
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        if (i == index || m_entries[i].deleted) {
            continue;
        }
        const auto target = getProperty(m_entries[i].line, "affiliate");
        if (target && *target == name) {
            result.push_back(i);
        }
    }
    return result;
}

bool TextureDatabase::isAffiliate(std::size_t index) const {
    return getProperty(m_entries.at(index).line, "affiliate").has_value();
}
void TextureDatabase::sortIndices(std::vector<std::size_t>& indices, ListSortKey key, bool ascending) const {
    if (key == ListSortKey::None) {
        std::sort(indices.begin(), indices.end());
        return;
    }

    // Same order as the State column shows: new, modified, affiliate, original.
    const auto stateRank = [this](std::size_t i) {
        const auto& e = m_entries[i];
        if (e.originalIndex < 0) return 0;
        if (e.replacement) return 1;
        if (isAffiliate(i)) return 2;
        return 3;
    };

    // Sort keys are computed once per entry instead of re-reading the TXT row on every
    // comparison (sorting tens of thousands of rows would otherwise take a noticeable time).
    std::vector<std::array<std::uint64_t, 3>> keys;
    if (key != ListSortKey::Name) {
        keys.resize(m_entries.size());
        for (const std::size_t i : indices) {
            switch (key) {
            case ListSortKey::Size:
                keys[i] = {static_cast<std::uint64_t>(widthOf(i)) * heightOf(i), widthOf(i), heightOf(i)};
                break;
            case ListSortKey::Alpha:
                keys[i] = {static_cast<std::uint64_t>(alphaModeOf(i)), 0, 0};
                break;
            case ListSortKey::State:
                keys[i] = {static_cast<std::uint64_t>(stateRank(i)), 0, 0};
                break;
            default:
                break;
            }
        }
    }

    // <0, 0, >0 for the chosen column only; direction is applied to this, not to the tie-break.
    const auto compare = [&](std::size_t a, std::size_t b) -> int {
        if (key == ListSortKey::Name) {
            return naturalCompare(m_entries[a].name, m_entries[b].name);
        }
        if (keys[a] == keys[b]) {
            return 0;
        }
        return keys[a] < keys[b] ? -1 : 1;
    };

    std::stable_sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b) {
        const int c = compare(a, b);
        if (c != 0) {
            return ascending ? c < 0 : c > 0;
        }
        return a < b;
    });
}

bool TextureDatabase::isModified(std::size_t index) const {
    const auto& e = m_entries.at(index);
    return e.deleted || e.replacement.has_value() || e.originalIndex < 0;
}

std::string TextureDatabase::makeImageLine(const std::string& name, const ImageRGBA& image, int alphaMode,
                                           std::optional<std::uint32_t> sourceFileHash) {
    std::ostringstream ss;
    ss << '"' << name << '"' << " width=" << image.width << " height=" << image.height;
    if (sourceFileHash) {
        ss << " png=" << hex8(*sourceFileHash);
    }
    ss << " img=" << hex8(imageHash(image)) << " mipmode=0 alphamode=" << alphaMode;
    return ss.str();
}

std::string TextureDatabase::updateImageLine(std::string line, const ImageRGBA& image,
                                             std::optional<std::uint32_t> sourceFileHash) {
    line = removeProperty(std::move(line), "affiliate");
    line = setProperty(std::move(line), "width", std::to_string(image.width));
    line = setProperty(std::move(line), "height", std::to_string(image.height));
    // png= / img= fingerprint the source image. A stale png= from the old image would be
    // wrong, so it is dropped when the new file's hash is not known.
    if (sourceFileHash) {
        line = setPropertyAfter(std::move(line), "png", hex8(*sourceFileHash), "height");
    } else {
        line = removeProperty(std::move(line), "png");
    }
    const std::string imgAfter = getProperty(line, "png").has_value() ? "png" : "height";
    line = setPropertyAfter(std::move(line), "img", hex8(imageHash(image)), imgAfter);
    line = setProperty(std::move(line), "mipmode", "0");
    if (!getProperty(line, "alphamode")) {
        line = setProperty(std::move(line), "alphamode", "2");
    }
    return line;
}

void TextureDatabase::replace(std::size_t index, ImageRGBA image, std::optional<std::uint32_t> sourceFileHash) {
    if (isAffiliate(index)) {
        // The game crashes when an affiliate gets an image of its own.
        throw std::runtime_error("Affiliate textures cannot be replaced (\"" + m_entries.at(index).name + "\" uses the image of \"" + affiliateTargetName(index) + "\")");
    }
    if (!image.valid()) {
        throw std::runtime_error("Replacement image is invalid");
    }
    if (image.width > 32767 || image.height > 32767)
        throw std::runtime_error("Texture dimensions must fit into 15 bits");
    auto& e = m_entries.at(index);
    if (e.deleted) {
        throw std::runtime_error("Cannot replace a deleted texture");
    }
    e.line = updateImageLine(e.line, image, sourceFileHash);
    e.replacement = std::move(image);
}

std::size_t TextureDatabase::add(std::string name, ImageRGBA image, std::optional<std::uint32_t> sourceFileHash) {
    if (name.empty()) {
        throw std::runtime_error("Texture name is empty");
    }
    if (name.find('"') != std::string::npos) {
        throw std::runtime_error("Texture name cannot contain quotes");
    }
    if (findByName(name) >= 0) {
        throw std::runtime_error("A texture with this name already exists");
    }
    if (!image.valid()) {
        throw std::runtime_error("Image is invalid");
    }
    if (image.width > 32767 || image.height > 32767)
        throw std::runtime_error("Texture dimensions must fit into 15 bits");

    TextureEntry e;
    e.name = std::move(name);
    e.originalIndex = -1;
    e.line = makeImageLine(e.name, image, 2, sourceFileHash);
    e.replacement = std::move(image);
    const std::size_t newIndex = m_entries.size();
    const std::string newName = e.name;
    m_entries.push_back(std::move(e));
    if (m_nameIndexValid) {
        m_nameIndex.emplace(newName, newIndex);
    }
    return m_entries.size() - 1;
}

void TextureDatabase::erase(std::size_t index) {
    m_entries.at(index).deleted = true;
    m_nameIndexValid = false; // a later duplicate name may now be the match
}

TextureDatabase::RecordHeader TextureDatabase::readHeader(const PlatformInfo& p, int originalIndex) {
    if (originalIndex < 0 || static_cast<std::size_t>(originalIndex) >= p.offsets.size()) 
        throw std::runtime_error("Invalid original texture index");
    const std::int32_t off = p.offsets[static_cast<std::size_t>(originalIndex)];
    if (off < 0) {
        throw std::runtime_error("Affiliate texture has no DAT record");
    }
    std::ifstream f(p.datPath, std::ios::binary);
    if (!f) {
        throw std::runtime_error("Cannot open DAT: " + p.datPath.string());
    }
    f.seekg(off, std::ios::beg);
    std::array<uint8_t, 16> b{};
    f.read(reinterpret_cast<char*>(b.data()), b.size());
    if (f.gcount() != static_cast<std::streamsize>(b.size())) {
        throw std::runtime_error("Truncated DAT header");
    }
    const Endian e = p.endian;
    return RecordHeader{ rd16(b.data(), e), rd16(b.data() + 2, e), rd16(b.data() + 4, e), rd16(b.data() + 6, e), rd32(b.data() + 8, e), rd32(b.data() + 12, e) };
}

std::uint64_t TextureDatabase::recordSpan(const PlatformInfo& p, int originalIndex) {
    const std::size_t i = static_cast<std::size_t>(originalIndex);
    const auto off = p.offsets.at(i);
    if (off < 0) {
        return 0;
    }
    std::uint64_t next = p.datSize;
    for (std::size_t j = i + 1; j < p.offsets.size(); ++j) {
        if (p.offsets[j] >= 0) { next = static_cast<uint32_t>(p.offsets[j]); break; }
    }
    if (next < static_cast<uint32_t>(off)) {
        throw std::runtime_error("TOC offsets are not ordered");
    }
    return next - static_cast<uint32_t>(off);
}

ImageRGBA TextureDatabase::decodeRecord(const PlatformInfo& p, int originalIndex, const std::string& name) {
    const RecordHeader h = readHeader(p, originalIndex);
    const std::int32_t off = p.offsets.at(static_cast<std::size_t>(originalIndex));
    const uint32_t w = h.width;
    // PS3 stores 2 * height with the mip flag in the low bit; other platforms store the
    // height directly with the mip flag in bit 15 (the original layout).
    const bool ps3 = isPs3(p);
    const uint32_t hh = ps3 ? ((h.heightMask & 0x7FFF) >> 1) : (h.heightMask & 0x7FFF);
    if (!w || !hh) {
        throw std::runtime_error("Texture has zero dimensions");
    }

    const bool hasMipChain = ps3 ? (h.heightMask & 0x0001) != 0 : (h.heightMask & 0x8000) != 0;
    const std::size_t expected = totalEncodedSize(h.encoding, w, hh, hasMipChain, ps3);
    if (expected == 0) {
        throw std::runtime_error("Preview decoder does not support encoding " + encodingName(h.encoding));
    }
    if (h.storedSize < 4) {
        throw std::runtime_error("Invalid stored size in DAT record");
    }

    std::ifstream f(p.datPath, std::ios::binary);
    if (!f) {
        throw std::runtime_error("Cannot open DAT: " + p.datPath.string());
    }
    f.seekg(static_cast<std::streamoff>(off) + 12, std::ios::beg);
    std::vector<uint8_t> stored(h.storedSize);
    f.read(reinterpret_cast<char*>(stored.data()), static_cast<std::streamsize>(stored.size()));
    if (f.gcount() != static_cast<std::streamsize>(stored.size()))
        throw std::runtime_error("Truncated DAT record: " + name);

    std::vector<uint8_t> encoded;
    if (h.rle == 0) {
        encoded.assign(stored.begin() + 4, stored.end());
    } else {
        encoded = rleDecompress(stored, expected, rlePixelBlockSize(h.encoding), p.endian);
    }

    const std::size_t firstMip = encodedMipSize(h.encoding, w, hh);
    if (encoded.size() < firstMip) {
        throw std::runtime_error("Texture payload is shorter than the first mip");
    }
    encoded.resize(firstMip);

    switch (h.encoding) {
    case ENC_RGBA8888:
        return ImageRGBA{w, hh, std::move(encoded)};
    case ENC_RGB565:
        return decode565(encoded, w, hh, p.endian);
    case ENC_RGBA4444:
        return decode4444(encoded, w, hh, p.endian);
    case ENC_DXT1:
        // DXT endpoints are little-endian in the PS3 data (checked on menu.ps3).
        return decodeDxt1(encoded, w, hh, Endian::Little);
    case ENC_DXT5:
        return decodeDxt5(encoded, w, hh, Endian::Little);
    default:
        throw std::runtime_error("Preview decoder does not support encoding " + encodingName(h.encoding));
    }
}

ImageRGBA TextureDatabase::decode(std::size_t index, std::string* sourceDescription) const {
    const auto& e = m_entries.at(index);
    if (e.deleted) {
        throw std::runtime_error("Texture is deleted");
    }
    if (e.replacement) {
        if (sourceDescription) {
            *sourceDescription = "edited RGBA8888";
        }
        return *e.replacement;
    }
    if (e.originalIndex < 0) {
        throw std::runtime_error("New texture has no image data");
    }

    if (isAffiliate(index)) {
        // An affiliate has no record of its own: show the image of the texture it points to.
        const std::size_t source = sizeSourceIndex(index);
        if (source == index) {
            throw std::runtime_error("Affiliate target \"" + affiliateTargetName(index) + "\" was not found");
        }
        std::string inner;
        auto img = decode(source, &inner);
        if (sourceDescription) {
            *sourceDescription = "affiliate of \"" + m_entries.at(source).name + "\" / " + inner;
        }
        return img;
    }

    std::string errors;
    for (const auto& p : m_platforms) {
        if (p.offsets.at(static_cast<std::size_t>(e.originalIndex)) < 0) {
            continue;
        }
        try {
            auto img = decodeRecord(p, e.originalIndex, e.name);
            if (sourceDescription) {
                const auto h = readHeader(p, e.originalIndex);
                *sourceDescription = p.tag + " / " + encodingName(h.encoding);
            }
            return img;
        } catch (const std::exception& ex) {
            if (!errors.empty()) {
                errors += "; ";
            }
            errors += p.tag + ": " + ex.what();
        }
    }
    throw std::runtime_error(errors.empty() ? "Texture cannot be decoded" : errors);
}

namespace {

// Box-filters `src` down to w x h (both >= 1). Used for the small mip stored in a .tmb record.
ImageRGBA shrinkImage(const ImageRGBA& src, uint32_t w, uint32_t h) {
    ImageRGBA out;
    out.width = w;
    out.height = h;
    out.pixels.assign(static_cast<std::size_t>(w) * h * 4, 0);
    const auto span = [](uint32_t i, uint32_t n, uint32_t srcN, uint32_t& from, uint32_t& to) {
        from = static_cast<uint32_t>(static_cast<uint64_t>(i) * srcN / n);
        to = std::max(from + 1, static_cast<uint32_t>(static_cast<uint64_t>(i + 1) * srcN / n));
    };
    for (uint32_t y = 0; y < h; ++y) {
        uint32_t y0 = 0;
        uint32_t y1 = 0;
        span(y, h, src.height, y0, y1);
        for (uint32_t x = 0; x < w; ++x) {
            uint32_t x0 = 0;
            uint32_t x1 = 0;
            span(x, w, src.width, x0, x1);
            uint64_t sum[4]{};
            for (uint32_t yy = y0; yy < y1; ++yy) {
                for (uint32_t xx = x0; xx < x1; ++xx) {
                    const std::size_t s = (static_cast<std::size_t>(yy) * src.width + xx) * 4;
                    for (std::size_t c = 0; c < 4; ++c) {
                        sum[c] += src.pixels[s + c];
                    }
                }
            }
            const uint64_t n = static_cast<uint64_t>(y1 - y0) * (x1 - x0);
            const std::size_t d = (static_cast<std::size_t>(y) * w + x) * 4;
            for (std::size_t c = 0; c < 4; ++c) {
                out.pixels[d + c] = static_cast<uint8_t>((sum[c] + n / 2) / n);
            }
        }
    }
    return out;
}

// Rebuilds a PS3 .tmb file so it matches the entries that will be saved. One record per
// non-affiliate texture, in TXT order, each a 16-byte header (hash, encoding, width,
// 2 x height, stored size, RLE word) followed by the smallest mip. Unchanged records are
// copied byte for byte; a replaced texture gets a new small mip from its new image; a
// deleted texture's record is dropped; an added texture's record is appended.
void writeTmb(const PlatformInfo& p, const std::filesystem::path& outPath, const std::vector<TextureEntry>& allEntries,
              const std::vector<const TextureEntry*>& finalEntries) {
    const auto orig = readAll(p.tmbPath);
    struct Record {
        std::size_t pos{};
        std::size_t size{};
        uint16_t hash{};
        uint16_t enc{};
    };
    std::vector<Record> records;
    for (std::size_t pos = 0; pos < orig.size();) {
        if (orig.size() - pos < 16) {
            throw std::runtime_error("Malformed TMB (truncated record header): " + p.tmbPath.string());
        }
        const uint32_t stored = rd32(orig.data() + pos + 8, p.endian);
        if (stored < 4 || stored > orig.size() - pos - 12) {
            throw std::runtime_error("Malformed TMB (record size): " + p.tmbPath.string());
        }
        records.push_back({pos, 12 + static_cast<std::size_t>(stored), rd16(orig.data() + pos, p.endian), rd16(orig.data() + pos + 2, p.endian)});
        pos += 12 + static_cast<std::size_t>(stored);
    }

    // Original (non-affiliate) textures map one-to-one, in order, onto the TMB records.
    constexpr std::size_t none = static_cast<std::size_t>(-1);
    std::vector<std::size_t> recordOf(p.offsets.size(), none);
    std::size_t next = 0;
    for (std::size_t i = 0; i < p.offsets.size(); ++i) {
        if (p.offsets[i] < 0) {
            continue;
        }
        if (next >= records.size()) {
            break;
        }
        recordOf[i] = next++;
    }
    if (next != records.size()) {
        throw std::runtime_error("TMB record count mismatch for " + p.tag + ": " + p.tmbPath.string());
    }
    for (std::size_t i = 0; i < p.offsets.size(); ++i) {
        if (recordOf[i] != none && records[recordOf[i]].hash != TextureDatabase::hash16(allEntries.at(i).name)) {
            throw std::runtime_error("TMB hash mismatch for '" + allEntries.at(i).name + "' (" + p.tag + ")");
        }
    }

    std::ostringstream out(std::ios::binary);
    for (const TextureEntry* ep : finalEntries) {
        const auto& e = *ep;
        const bool originalAffiliate = e.originalIndex >= 0 && p.offsets.at(static_cast<std::size_t>(e.originalIndex)) < 0;
        if (!e.replacement && originalAffiliate) {
            continue; // affiliates have no record
        }
        if (!e.replacement) {
            if (e.originalIndex < 0) {
                throw std::runtime_error("Internal error: new texture without replacement image");
            }
            const auto& r = records.at(recordOf.at(static_cast<std::size_t>(e.originalIndex)));
            out.write(reinterpret_cast<const char*>(orig.data() + r.pos), static_cast<std::streamsize>(r.size));
            continue;
        }

        // Same kind of small mip as the record it replaces; new textures use DXT as the DAT does.
        const bool hadRecord = e.originalIndex >= 0 && recordOf.at(static_cast<std::size_t>(e.originalIndex)) != none;
        const uint16_t origEnc = hadRecord ? records[recordOf[static_cast<std::size_t>(e.originalIndex)]].enc : uint16_t{0};
        // Any original encoding other than RGBA8888 (DXT1/DXT5, but also RGB565, RGBA4444, PVRTC or
        // anything unknown) is replaced by a DXT small mip, the same way the DAT record is rewritten
        // for PS3. The record header carries its own encoding, so the old one need not be reproduced.
        const auto& img = *e.replacement;
        uint16_t enc = ENC_RGBA8888;
        uint32_t w = 1;
        uint32_t h = 1;
        std::vector<uint8_t> payload;
        if (!hadRecord || origEnc != ENC_RGBA8888) {
            enc = img.hasAlpha() ? ENC_DXT5 : ENC_DXT1;
            w = 8;
            h = 8;
            payload = encodeDxtLevel(shrinkImage(img, w, h), enc == ENC_DXT5);
        } else {
            payload = shrinkImage(img, w, h).pixels;
        }
        wr16(out, TextureDatabase::hash16(e.name), p.endian);
        wr16(out, enc, p.endian);
        wr16(out, static_cast<uint16_t>(w), p.endian);
        wr16(out, static_cast<uint16_t>(h * 2), p.endian); // height field = 2 x height, mip bit 0
        wr32(out, static_cast<uint32_t>(payload.size()) + 4, p.endian);
        wr32(out, 0, p.endian); // RLE word 0: stored raw
        out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    }

    const std::string bytes = out.str();
    std::ofstream f(outPath, std::ios::binary | std::ios::trunc);
    if (!f) {
        throw std::runtime_error("Cannot create output TMB: " + outPath.string());
    }
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    f.close();
    if (!f) {
        throw std::runtime_error("Failed writing TMB: " + outPath.string());
    }
}

} // namespace

void TextureDatabase::saveAs(const std::filesystem::path& outputDir) const {
    if (m_platforms.empty()) {
        throw std::runtime_error("Database has no platform files");
    }
    const auto out = std::filesystem::absolute(outputDir);
    std::filesystem::create_directories(out);

    if (std::filesystem::equivalent(out, m_sourceDir)) {
        throw std::runtime_error("Refusing to overwrite the source database. Choose another output folder.");
    }

    std::vector<const TextureEntry*> finalEntries;
    finalEntries.reserve(m_entries.size());
    for (const auto& row : m_rows) {
        if (!row.isTexture) {
            continue;
        }
        const auto& e = m_entries.at(static_cast<std::size_t>(row.entryIndex));
        if (!e.deleted) {
            finalEntries.push_back(&e);
        }
    }
    for (const auto& e : m_entries) {
        if (e.originalIndex < 0 && !e.deleted) {
            finalEntries.push_back(&e);
        }
    }

    for (const auto& p : m_platforms) {
        const auto outDat = out / (m_baseName + "." + p.tag + ".dat");
        const auto outToc = out / (m_baseName + "." + p.tag + ".toc");
        std::filesystem::path tmpDat = outDat;
        std::filesystem::path tmpToc = outToc;
        tmpDat += L".tmp";
        tmpToc += L".tmp";

        std::ifstream in(p.datPath, std::ios::binary);
        if (!in) {
            throw std::runtime_error("Cannot open source DAT: " + p.datPath.string());
        }
        std::ofstream dat(tmpDat, std::ios::binary | std::ios::trunc);
        if (!dat) {
            throw std::runtime_error("Cannot create output DAT: " + outDat.string());
        }

        std::vector<std::int32_t> newOffsets;
        newOffsets.reserve(finalEntries.size());
        std::vector<std::uint32_t> newSizes; // per-entry stored size (.sz), 0xFFFFFFFF for affiliates
        newSizes.reserve(finalEntries.size());

        for (const TextureEntry* ep : finalEntries) {
            const auto& e = *ep;
            const bool originalAffiliate = e.originalIndex >= 0 && p.offsets.at(static_cast<std::size_t>(e.originalIndex)) < 0;
            const bool finalAffiliate = !e.replacement && originalAffiliate;
            if (finalAffiliate) {
                newOffsets.push_back(-1);
                newSizes.push_back(0xFFFFFFFFu);
                continue;
            }

            const auto currentPos = dat.tellp();
            if (currentPos < 0 || static_cast<uint64_t>(currentPos) > std::numeric_limits<std::int32_t>::max())
                throw std::runtime_error("Output DAT exceeds signed 32-bit TOC offset range");
            newOffsets.push_back(static_cast<std::int32_t>(currentPos));

            if (e.replacement) {
                const auto& img = *e.replacement;
                if (img.width > 0xFFFF || img.height > 0x3FFF)
                    throw std::runtime_error("Texture is too large for the DAT header: " + e.name);
                // PS3: DXT with 2 * height in the header. Other platforms: raw RGBA8888 with the
                // plain height, as the original editor wrote them.
                uint16_t encoding = ENC_RGBA8888;
                uint16_t heightField = static_cast<uint16_t>(img.height);
                std::vector<uint8_t> payload = img.pixels;
                if (isPs3(p)) {
                    const bool dxt5 = img.hasAlpha();
                    encoding = dxt5 ? ENC_DXT5 : ENC_DXT1;
                    heightField = static_cast<uint16_t>(img.height * 2); // mip bit 0: no mip chain
                    payload = encodeDxtLevel(img, dxt5);
                }
                wr16(dat, hash16(e.name), p.endian);
                wr16(dat, encoding, p.endian);
                wr16(dat, static_cast<uint16_t>(img.width), p.endian);
                wr16(dat, heightField, p.endian);
                const uint32_t stored = static_cast<uint32_t>(payload.size()) + 4;
                wr32(dat, stored, p.endian);
                wr32(dat, 0, p.endian); // RLE word 0: stored raw
                dat.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
                if (!dat) {
                    throw std::runtime_error("Failed writing texture: " + e.name);
                }
                newSizes.push_back(stored);
            } else {
                if (e.originalIndex < 0)
                    throw std::runtime_error("Internal error: new texture without replacement image");
                const auto off = p.offsets.at(static_cast<std::size_t>(e.originalIndex));
                if (off < 0) {
                    throw std::runtime_error("Internal error: affiliate without replacement");
                }
                const auto span = recordSpan(p, e.originalIndex);
                copyRange(in, dat, static_cast<uint32_t>(off), span);
                newSizes.push_back(static_cast<std::uint32_t>(span - 12));
            }
        }

        dat.flush();
        if (!dat) {
            throw std::runtime_error("Failed finalizing output DAT");
        }
        const auto datSizePos = dat.tellp();
        dat.close();
        if (datSizePos < 0 || static_cast<uint64_t>(datSizePos) > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error("Output DAT is larger than 4 GiB");
        const uint32_t newDatSize = static_cast<uint32_t>(datSizePos);

        std::ofstream toc(tmpToc, std::ios::binary | std::ios::trunc);
        if (!toc) {
            throw std::runtime_error("Cannot create output TOC: " + outToc.string());
        }
        wr32(toc, newDatSize, p.endian);
        for (const auto off : newOffsets) {
            wr32(toc, static_cast<uint32_t>(off), p.endian);
        }
        toc.close();

        // Only write .sz when the source database had one; databases without it do not need it.
        const bool wantSz = std::filesystem::exists(std::filesystem::path(p.datPath).replace_extension(".sz"));
        const auto outSz = out / (m_baseName + "." + p.tag + ".sz");
        std::filesystem::path tmpSz = outSz;
        tmpSz += L".tmp";
        if (wantSz) {
            std::ofstream sz(tmpSz, std::ios::binary | std::ios::trunc);
            if (!sz) {
                throw std::runtime_error("Cannot create output SZ: " + outSz.string());
            }
            wr32(sz, newDatSize, p.endian);
            for (const auto s : newSizes) {
                wr32(sz, s, p.endian);
            }
            sz.close();
        }

        std::error_code ec;
        std::filesystem::remove(outDat, ec);
        ec.clear();
        std::filesystem::rename(tmpDat, outDat, ec);
        if (ec) {
            throw std::runtime_error("Cannot finalize DAT: " + ec.message());
        }
        std::filesystem::remove(outToc, ec);
        ec.clear();
        std::filesystem::rename(tmpToc, outToc, ec);
        if (ec) {
            throw std::runtime_error("Cannot finalize TOC: " + ec.message());
        }
        if (wantSz) {
            std::filesystem::remove(outSz, ec);
            ec.clear();
            std::filesystem::rename(tmpSz, outSz, ec);
            if (ec) {
                throw std::runtime_error("Cannot finalize SZ: " + ec.message());
            }
        }
    }

    const auto outTxt = out / (m_baseName + ".txt");
    std::ofstream tf(outTxt, std::ios::binary | std::ios::trunc);
    if (!tf) {
        throw std::runtime_error("Cannot create output TXT");
    }
    for (const auto& row : m_rows) {
        if (row.isTexture) {
            const auto& e = m_entries.at(static_cast<std::size_t>(row.entryIndex));
            if (e.deleted) {
                continue;
            }
            tf << e.line << "\r\n";
        } else {
            tf << row.raw << "\r\n";
        }
    }
    for (const auto& e : m_entries) {
        if (e.originalIndex < 0 && !e.deleted) {
            tf << e.line << "\r\n";
        }
    }
    tf.close();

    // PS3 .tmb files list every texture, so they are rebuilt to follow the saved entries.
    std::vector<std::string> rebuiltTmb;
    for (const auto& p : m_platforms) {
        if (!isPs3(p) || !std::filesystem::exists(p.tmbPath)) {
            continue;
        }
        const auto name = p.tmbPath.filename();
        writeTmb(p, out / name, m_entries, finalEntries);
        rebuiltTmb.push_back(name.string());
    }

    const std::string prefix = lowerAscii(m_baseName) + ".";
    for (const auto& de : std::filesystem::directory_iterator(m_sourceDir)) {
        if (!de.is_regular_file()) {
            continue;
        }
        const auto fn = de.path().filename().string();
        const auto lfn = lowerAscii(fn);
        if (std::find(rebuiltTmb.begin(), rebuiltTmb.end(), fn) != rebuiltTmb.end()) {
            continue;
        }
        if (startsWith(lfn, prefix) && endsWith(lfn, ".tmb")) {
            std::error_code ec;
            std::filesystem::copy_file(de.path(), out / de.path().filename(), std::filesystem::copy_options::overwrite_existing, ec);
        }
    }
}

void TextureDatabase::saveInPlace(bool keepBackup) const {
    namespace fs = std::filesystem;

    const fs::path stage = m_sourceDir / (".texdb_save_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } cleanup{stage};

    saveAs(stage);

    const auto identical = [](const fs::path& a, const fs::path& b) {
        std::error_code ec;
        if (fs::file_size(a, ec) != fs::file_size(b, ec) || ec) {
            return false;
        }
        std::ifstream fa(a, std::ios::binary);
        std::ifstream fb(b, std::ios::binary);
        if (!fa || !fb) {
            return false;
        }
        std::array<char, 65536> bufA{};
        std::array<char, 65536> bufB{};
        while (fa && fb) {
            fa.read(bufA.data(), bufA.size());
            fb.read(bufB.data(), bufB.size());
            if (fa.gcount() != fb.gcount() || std::memcmp(bufA.data(), bufB.data(), static_cast<std::size_t>(fa.gcount())) != 0) {
                return false;
            }
        }
        return true;
    };

    struct Item {
        fs::path staged;
        fs::path target;
    };
    std::vector<Item> items;
    for (const auto& de : fs::directory_iterator(stage)) {
        if (!de.is_regular_file()) {
            continue;
        }
        Item item{de.path(), m_sourceDir / de.path().filename()};
        if (fs::exists(item.target) && identical(item.staged, item.target)) {
            continue;
        }
        items.push_back(std::move(item));
    }

    // The TXT goes last: it is what the database is opened from.
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        const bool aTxt = lowerAscii(a.target.extension().string()) == ".txt";
        const bool bTxt = lowerAscii(b.target.extension().string()) == ".txt";
        return !aTxt && bTxt;
    });

    // All backups first, so the originals are safe before the first file is replaced.
    if (keepBackup) {
        for (const auto& item : items) {
            if (!fs::exists(item.target)) {
                continue;
            }
            fs::path backup = item.target;
            backup += ".bak";
            if (!fs::exists(backup)) {
                std::error_code ec;
                fs::copy_file(item.target, backup, ec);
                if (ec) {
                    throw std::runtime_error("Cannot create backup " + backup.string() + ": " + ec.message());
                }
            }
        }
    }

    for (const auto& item : items) {
        std::error_code ec;
        fs::rename(item.staged, item.target, ec);
        if (ec) {
            throw std::runtime_error("Cannot replace " + item.target.string() + ": " + ec.message() +
                                     (keepBackup ? " (the .bak backups hold the original files)" : ""));
        }
    }
}

std::string TextureDatabase::validationSummary() const {
    std::ostringstream ss;
    std::size_t affiliates = 0;
    for (const auto& e : m_entries) {
        if (getProperty(e.line, "affiliate")) {
            ++affiliates;
        }
    }
    ss << m_entries.size() << " textures, " << affiliates << " affiliates, " << m_platforms.size() << " platform DB(s)";

    std::size_t hashMismatch = 0;
    for (const auto& p : m_platforms) {
        for (std::size_t i = 0; i < m_entries.size(); ++i) {
            if (p.offsets[i] < 0) {
                continue;
            }
            try {
                if (readHeader(p, static_cast<int>(i)).hash != hash16(m_entries[i].name)) {
                    ++hashMismatch;
                }
            } catch (...) {
                ++hashMismatch;
            }
        }
    }
    if (hashMismatch) {
        ss << ", " << hashMismatch << " header/hash warning(s)";
    }
    else ss << ", headers OK";
    return ss.str();
}

} // namespace texdb
