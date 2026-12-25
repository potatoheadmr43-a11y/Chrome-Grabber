// (c) mrpotatoheado
// Licensed under the MIT License. See LICENSE file in the project root for full license information.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Slack {

    // Minimal ZIP writer (deflate, fixed Huffman + LZ77) used to pack the
    // extracted data into a single archive before uploading it to Slack.
    class ZipWriter {
    public:
        // Adds a single file. `entryName` uses forward slashes.
        bool AddFile(const std::filesystem::path& file, const std::string& entryName);

        // Adds every file below `dir`, prefixed with `rootName` when non-empty.
        bool AddDirectory(const std::filesystem::path& dir, const std::string& rootName);

        // Serializes the archive into `out`.
        bool Save(std::string& out) const;

        size_t FileCount() const { return m_entries.size(); }

    private:
        struct Entry {
            std::string name;
            uint32_t crc = 0;
            uint32_t compressedSize = 0;
            uint32_t uncompressedSize = 0;
            uint16_t method = 0;
            uint32_t offset = 0;
        };

        std::vector<Entry> m_entries;
        std::string m_data;
    };

}
