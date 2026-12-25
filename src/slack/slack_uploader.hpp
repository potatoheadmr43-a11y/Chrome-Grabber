// (c) mrpotatoheado
// Licensed under the MIT License. See LICENSE file in the project root for full license information.

#pragma once

#include "../core/common.hpp"
#include "../core/console.hpp"
#include <filesystem>
#include <string>

namespace Slack {

    struct UploadResult {
        bool ok = false;
        std::string error;
        std::string fileId;
    };

    // Uploads extracted files to a Slack channel using a bot token.
    // Uses the external upload flow:
    //   files.getUploadURLExternal -> POST upload_url -> files.completeUploadExternal
    class SlackUploader {
    public:
        SlackUploader(std::string token, std::string channelId);

        bool IsConfigured() const { return !m_token.empty() && !m_channelId.empty(); }

        UploadResult UploadFile(const std::filesystem::path& file,
                                const std::string& title,
                                const std::string& comment);

        // Uploads a raw buffer (e.g. a ZIP archive) under `filename`.
        UploadResult UploadBuffer(const std::string& data,
                                  const std::string& filename,
                                  const std::string& title,
                                  const std::string& comment);

        // Uploads every file below `dir`. Returns the number of successful uploads.
        int UploadDirectory(const std::filesystem::path& dir,
                            const std::string& comment,
                            const Core::Console& console);

        // Packs `dir` into a single ZIP and uploads it. Returns true on success.
        bool UploadDirectoryAsZip(const std::filesystem::path& dir,
                                  const std::string& archiveName,
                                  const std::string& comment,
                                  const Core::Console& console);

    private:
        std::string m_token;
        std::string m_channelId;
    };

}
