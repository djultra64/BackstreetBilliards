// Backstreet Billiards PC port by djultra64.
#pragma once

#include "sendspin/client.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace backstreet::audio::detail {

// What the player chose. Kept beside the port's other settings.
struct SendspinSettings {
    bool enabled = false;
    std::string server; // the server to prefer, by mDNS instance name
    int volume = 100;
    bool muted = false;
};

SendspinSettings readSendspinSettings(const std::filesystem::path& file);
void writeSendspinSettings(const std::filesystem::path& file, const SendspinSettings& settings);

// The client identity and pairing records, readable only by their owner.
class SendspinKeys final : public sendspin::SendspinPersistenceProvider {
public:
    explicit SendspinKeys(std::filesystem::path file);
    std::optional<size_t> read_blob(std::string_view key, std::span<uint8_t> out) override;
    bool write_blob(std::string_view key, std::span<const uint8_t> data) override;
    bool paired() const;
    // Drops the pairing records and keeps the identity, so the server still knows this player.
    void forget();

private:
    bool save() const;

    std::filesystem::path file_;
    std::map<std::string, std::vector<uint8_t>, std::less<>> blobs_;
};

} // namespace backstreet::audio::detail
