// (c) mrpotatoheado
// Licensed under the MIT License. See LICENSE file in the project root for full license information.

#include "zip_writer.hpp"
#include <algorithm>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

namespace Slack {

    namespace {

        // ---------------------------------------------------------------- CRC32

        uint32_t Crc32(const std::string& data) {
            static uint32_t table[256];
            static bool initialized = false;
            if (!initialized) {
                for (uint32_t i = 0; i < 256; ++i) {
                    uint32_t c = i;
                    for (int k = 0; k < 8; ++k) {
                        c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                    }
                    table[i] = c;
                }
                initialized = true;
            }

            uint32_t crc = 0xFFFFFFFFu;
            for (unsigned char ch : data) {
                crc = table[(crc ^ ch) & 0xFF] ^ (crc >> 8);
            }
            return crc ^ 0xFFFFFFFFu;
        }

        // ------------------------------------------------------- Deflate (fixed)

        class BitWriter {
        public:
            explicit BitWriter(std::string& out) : m_out(out) {}

            void PutBits(uint32_t value, int count) {
                m_buffer |= (value << m_count);
                m_count += count;
                while (m_count >= 8) {
                    m_out.push_back(static_cast<char>(m_buffer & 0xFF));
                    m_buffer >>= 8;
                    m_count -= 8;
                }
            }

            // Huffman codes are packed most-significant bit first.
            void PutCode(uint32_t code, int length) {
                uint32_t reversed = 0;
                for (int i = 0; i < length; ++i) {
                    reversed = (reversed << 1) | ((code >> i) & 1u);
                }
                PutBits(reversed, length);
            }

            void Flush() {
                if (m_count > 0) {
                    m_out.push_back(static_cast<char>(m_buffer & 0xFF));
                    m_buffer = 0;
                    m_count = 0;
                }
            }

        private:
            std::string& m_out;
            uint32_t m_buffer = 0;
            int m_count = 0;
        };

        struct CodeEntry {
            int code;
            int extraBits;
            int base;
        };

        const CodeEntry kLengthCodes[] = {
            {257, 0, 3},   {258, 0, 4},   {259, 0, 5},   {260, 0, 6},
            {261, 0, 7},   {262, 0, 8},   {263, 0, 9},   {264, 0, 10},
            {265, 1, 11},  {266, 1, 13},  {267, 1, 15},  {268, 1, 17},
            {269, 2, 19},  {270, 2, 23},  {271, 2, 27},  {272, 2, 31},
            {273, 3, 35},  {274, 3, 43},  {275, 3, 51},  {276, 3, 59},
            {277, 4, 67},  {278, 4, 83},  {279, 4, 99},  {280, 4, 115},
            {281, 5, 131}, {282, 5, 163}, {283, 5, 195}, {284, 5, 227},
            {285, 0, 258}
        };

        const CodeEntry kDistanceCodes[] = {
            {0, 0, 1},      {1, 0, 2},      {2, 0, 3},      {3, 0, 4},
            {4, 1, 5},      {5, 1, 7},      {6, 2, 9},      {7, 2, 13},
            {8, 3, 17},     {9, 3, 25},     {10, 4, 33},    {11, 4, 49},
            {12, 5, 65},    {13, 5, 97},    {14, 6, 129},   {15, 6, 193},
            {16, 7, 257},   {17, 7, 385},   {18, 8, 513},   {19, 8, 769},
            {20, 9, 1025},  {21, 9, 1537},  {22, 10, 2049}, {23, 10, 3073},
            {24, 11, 4097}, {25, 11, 6145}, {26, 12, 8193}, {27, 12, 12289},
            {28, 13, 16385},{29, 13, 24577}
        };

        constexpr int kLengthCodeCount = sizeof(kLengthCodes) / sizeof(kLengthCodes[0]);
        constexpr int kDistanceCodeCount = sizeof(kDistanceCodes) / sizeof(kDistanceCodes[0]);

        const CodeEntry& FindLengthCode(int length) {
            for (int i = kLengthCodeCount - 1; i >= 0; --i) {
                const int maxLength = (i == kLengthCodeCount - 1)
                                          ? 258
                                          : kLengthCodes[i + 1].base - 1;
                if (length >= kLengthCodes[i].base && length <= maxLength) {
                    return kLengthCodes[i];
                }
            }
            return kLengthCodes[0];
        }

        const CodeEntry& FindDistanceCode(int distance) {
            for (int i = kDistanceCodeCount - 1; i >= 0; --i) {
                const int maxDistance = (i == kDistanceCodeCount - 1)
                                            ? 32768
                                            : kDistanceCodes[i + 1].base - 1;
                if (distance >= kDistanceCodes[i].base && distance <= maxDistance) {
                    return kDistanceCodes[i];
                }
            }
            return kDistanceCodes[0];
        }

        void PutLiteral(BitWriter& writer, int symbol) {
            if (symbol <= 143) {
                writer.PutCode(0x30 + symbol, 8);
            } else if (symbol <= 255) {
                writer.PutCode(0x190 + (symbol - 144), 9);
            } else if (symbol <= 279) {
                writer.PutCode(symbol - 256, 7);
            } else {
                writer.PutCode(0xC0 + (symbol - 280), 8);
            }
        }

        // Single fixed-Huffman deflate block with greedy LZ77 matching.
        void DeflateFixed(const std::string& input, std::string& output) {
            BitWriter writer(output);

            writer.PutBits(1, 1);  // BFINAL
            writer.PutBits(1, 2);  // BTYPE = 01 (fixed Huffman)

            const int size = static_cast<int>(input.size());
            constexpr int kWindow = 32768;
            constexpr int kMinMatch = 3;
            constexpr int kMaxMatch = 258;
            constexpr int kHashBits = 15;
            constexpr int kHashSize = 1 << kHashBits;
            constexpr int kMaxChain = 64;

            std::vector<int> head(kHashSize, -1);
            std::vector<int> prev(size, -1);

            auto hashAt = [&](int pos) {
                return static_cast<int>(
                    ((static_cast<uint8_t>(input[pos]) << 10) ^
                     (static_cast<uint8_t>(input[pos + 1]) << 5) ^
                     static_cast<uint8_t>(input[pos + 2])) & (kHashSize - 1));
            };

            auto insert = [&](int pos) {
                if (pos + kMinMatch > size) return;
                const int h = hashAt(pos);
                prev[pos] = head[h];
                head[h] = pos;
            };

            int pos = 0;
            while (pos < size) {
                int bestLength = 0;
                int bestDistance = 0;

                if (pos + kMinMatch <= size) {
                    int candidate = head[hashAt(pos)];
                    int chain = 0;
                    const int maxLength = std::min(kMaxMatch, size - pos);

                    while (candidate >= 0 && chain < kMaxChain && pos - candidate <= kWindow) {
                        int length = 0;
                        while (length < maxLength &&
                               input[candidate + length] == input[pos + length]) {
                            ++length;
                        }
                        if (length > bestLength) {
                            bestLength = length;
                            bestDistance = pos - candidate;
                            if (length >= maxLength) break;
                        }
                        candidate = prev[candidate];
                        ++chain;
                    }
                }

                if (bestLength >= kMinMatch) {
                    const CodeEntry& lengthCode = FindLengthCode(bestLength);
                    PutLiteral(writer, lengthCode.code);
                    if (lengthCode.extraBits > 0) {
                        writer.PutBits(static_cast<uint32_t>(bestLength - lengthCode.base),
                                       lengthCode.extraBits);
                    }

                    const CodeEntry& distanceCode = FindDistanceCode(bestDistance);
                    writer.PutCode(static_cast<uint32_t>(distanceCode.code), 5);
                    if (distanceCode.extraBits > 0) {
                        writer.PutBits(static_cast<uint32_t>(bestDistance - distanceCode.base),
                                       distanceCode.extraBits);
                    }

                    for (int i = 0; i < bestLength; ++i) {
                        insert(pos + i);
                    }
                    pos += bestLength;
                } else {
                    PutLiteral(writer, static_cast<uint8_t>(input[pos]));
                    insert(pos);
                    ++pos;
                }
            }

            PutLiteral(writer, 256);  // end of block
            writer.Flush();
        }

        // ------------------------------------------------------------ ZIP helpers

        void PutU16(std::string& out, uint16_t value) {
            out.push_back(static_cast<char>(value & 0xFF));
            out.push_back(static_cast<char>((value >> 8) & 0xFF));
        }

        void PutU32(std::string& out, uint32_t value) {
            out.push_back(static_cast<char>(value & 0xFF));
            out.push_back(static_cast<char>((value >> 8) & 0xFF));
            out.push_back(static_cast<char>((value >> 16) & 0xFF));
            out.push_back(static_cast<char>((value >> 24) & 0xFF));
        }

        void DosTimestamp(uint16_t& dosTime, uint16_t& dosDate) {
            std::time_t now = std::time(nullptr);
            std::tm local{};
            localtime_s(&local, &now);

            dosTime = static_cast<uint16_t>((local.tm_hour << 11) |
                                            (local.tm_min << 5) |
                                            (local.tm_sec / 2));
            dosDate = static_cast<uint16_t>(((local.tm_year + 1900 - 1980) << 9) |
                                            ((local.tm_mon + 1) << 5) |
                                            local.tm_mday);
        }

        std::string ReadFile(const std::filesystem::path& file) {
            std::ifstream in(file, std::ios::binary);
            if (!in) return {};
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }

    }

    bool ZipWriter::AddFile(const std::filesystem::path& file, const std::string& entryName) {
        std::error_code ec;
        const auto size = std::filesystem::file_size(file, ec);
        if (ec) return false;

        const std::string content = ReadFile(file);
        if (content.size() != static_cast<size_t>(size)) return false;

        Entry entry;
        entry.name = entryName;
        entry.crc = Crc32(content);
        entry.uncompressedSize = static_cast<uint32_t>(content.size());
        entry.offset = static_cast<uint32_t>(m_data.size());

        std::string compressed;
        DeflateFixed(content, compressed);

        // Fall back to stored when deflate does not help.
        if (compressed.size() >= content.size()) {
            entry.method = 0;
            entry.compressedSize = entry.uncompressedSize;
            m_data += content;
        } else {
            entry.method = 8;
            entry.compressedSize = static_cast<uint32_t>(compressed.size());
            m_data += compressed;
        }

        m_entries.push_back(entry);
        return true;
    }

    bool ZipWriter::AddDirectory(const std::filesystem::path& dir, const std::string& rootName) {
        if (!std::filesystem::exists(dir)) return false;

        bool added = false;
        for (const auto& item : std::filesystem::recursive_directory_iterator(dir)) {
            if (!item.is_regular_file()) continue;

            auto relative = std::filesystem::relative(item.path(), dir);
            std::string name = relative.generic_string();
            if (!rootName.empty()) {
                name = rootName + "/" + name;
            }

            if (AddFile(item.path(), name)) {
                added = true;
            }
        }
        return added;
    }

    bool ZipWriter::Save(std::string& out) const {
        if (m_entries.empty()) return false;

        uint16_t dosTime = 0;
        uint16_t dosDate = 0;
        DosTimestamp(dosTime, dosDate);

        out.clear();
        out.reserve(m_data.size() + m_entries.size() * 128 + 64);

        // Local file headers + payloads. The central directory must point at
        // these headers, so record their real offsets as we write them.
        std::vector<uint32_t> localOffsets;
        localOffsets.reserve(m_entries.size());

        for (const auto& entry : m_entries) {
            localOffsets.push_back(static_cast<uint32_t>(out.size()));

            PutU32(out, 0x04034b50);
            PutU16(out, 20);                       // version needed
            PutU16(out, 0);                        // flags
            PutU16(out, entry.method);
            PutU16(out, dosTime);
            PutU16(out, dosDate);
            PutU32(out, entry.crc);
            PutU32(out, entry.compressedSize);
            PutU32(out, entry.uncompressedSize);
            PutU16(out, static_cast<uint16_t>(entry.name.size()));
            PutU16(out, 0);                        // extra length
            out += entry.name;
            out.append(m_data.data() + entry.offset, entry.compressedSize);
        }

        const uint32_t centralOffset = static_cast<uint32_t>(out.size());

        // Central directory
        for (size_t i = 0; i < m_entries.size(); ++i) {
            const auto& entry = m_entries[i];

            PutU32(out, 0x02014b50);
            PutU16(out, 20);                       // version made by
            PutU16(out, 20);                       // version needed
            PutU16(out, 0);                        // flags
            PutU16(out, entry.method);
            PutU16(out, dosTime);
            PutU16(out, dosDate);
            PutU32(out, entry.crc);
            PutU32(out, entry.compressedSize);
            PutU32(out, entry.uncompressedSize);
            PutU16(out, static_cast<uint16_t>(entry.name.size()));
            PutU16(out, 0);                        // extra length
            PutU16(out, 0);                        // comment length
            PutU16(out, 0);                        // disk number
            PutU16(out, 0);                        // internal attributes
            PutU32(out, 0);                        // external attributes
            PutU32(out, localOffsets[i]);
            out += entry.name;
        }

        const uint32_t centralSize = static_cast<uint32_t>(out.size()) - centralOffset;

        // End of central directory
        PutU32(out, 0x06054b50);
        PutU16(out, 0);
        PutU16(out, 0);
        PutU16(out, static_cast<uint16_t>(m_entries.size()));
        PutU16(out, static_cast<uint16_t>(m_entries.size()));
        PutU32(out, centralSize);
        PutU32(out, centralOffset);
        PutU16(out, 0);

        return true;
    }

}
