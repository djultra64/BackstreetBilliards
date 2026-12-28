// Backstreet Billiards PC port by djultra64.
#include "sendspin_store.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace backstreet::audio::detail {
namespace {

// Replaces the file in one step. A private file never exists with wider permissions.
bool replace(const std::filesystem::path& file, const std::string& text, bool secret) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    auto temporary = file;
    temporary += ".tmp";
    std::filesystem::remove(temporary, ec);
#ifdef _WIN32
    (void)secret;
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    bool written = static_cast<bool>(out);
#else
    const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL, secret ? 0600 : 0644);
    bool written = fd >= 0
        && ::write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
    if (fd >= 0) written = ::close(fd) == 0 && written;
#endif
    if (written) {
        std::filesystem::rename(temporary, file, ec);
        if (!ec) return true;
    }
    std::filesystem::remove(temporary, ec);
    return false;
}

} // namespace

SendspinSettings readSendspinSettings(const std::filesystem::path& file) {
    SendspinSettings settings;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        const auto split = line.find('=');
        if (split == std::string::npos) continue;
        const auto key = line.substr(0, split);
        const auto value = line.substr(split + 1);
        if (key == "enabled") settings.enabled = value == "1";
        else if (key == "server") settings.server = value;
        else if (key == "volume")
            std::istringstream(value) >> settings.volume;
        else if (key == "muted") settings.muted = value == "1";
    }
    settings.volume = std::clamp(settings.volume, 0, 100);
    return settings;
}

void writeSendspinSettings(const std::filesystem::path& file, const SendspinSettings& settings) {
    std::ostringstream out;
    out << "enabled=" << settings.enabled << "\nserver=" << settings.server
        << "\nvolume=" << settings.volume << "\nmuted=" << settings.muted << '\n';
    replace(file, out.str(), false);
}

SendspinKeys::SendspinKeys(std::filesystem::path file) : file_(std::move(file)) {
    std::ifstream in(file_);
    std::string key, hex;
    while (in >> key >> hex) {
        if (hex.size() % 2 || hex.size() > 1024) continue;
        std::vector<uint8_t> data(hex.size() / 2);
        bool valid = true;
        for (std::size_t i = 0; i < data.size(); ++i) {
            unsigned value = 0;
            for (int k = 0; k < 2; ++k) {
                const char c = hex[2 * i + k];
                const int digit = c >= '0' && c <= '9' ? c - '0'
                                  : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                valid = valid && digit >= 0;
                value = value * 16 + static_cast<unsigned>(digit);
            }
            data[i] = static_cast<uint8_t>(value);
        }
        if (valid) blobs_[key] = std::move(data);
    }
}

std::optional<size_t> SendspinKeys::read_blob(std::string_view key, std::span<uint8_t> out) {
    const auto found = blobs_.find(key);
    if (found == blobs_.end() || found->second.size() > out.size()) return std::nullopt;
    std::copy(found->second.begin(), found->second.end(), out.begin());
    return found->second.size();
}

bool SendspinKeys::write_blob(std::string_view key, std::span<const uint8_t> data) {
    blobs_[std::string(key)].assign(data.begin(), data.end());
    return save();
}

bool SendspinKeys::save() const {
    static constexpr char digits[] = "0123456789abcdef";
    std::string text;
    for (const auto& [key, data] : blobs_) {
        text += key + ' ';
        for (const auto byte : data) {
            text += digits[byte >> 4];
            text += digits[byte & 15];
        }
        text += '\n';
    }
    return replace(file_, text, true);
}

bool SendspinKeys::paired() const {
    using sendspin::persistence_keys::RecordSlotKey;
    for (unsigned slot = 0; slot < sendspin::SendspinClientConfig::DEFAULT_MAX_PAIRING_RECORDS;
         ++slot) {
        const auto found = blobs_.find(RecordSlotKey(slot).view());
        if (found != blobs_.end()
            && std::any_of(found->second.begin(), found->second.end(),
                           [](uint8_t byte) { return byte != 0; }))
            return true;
    }
    return false;
}

void SendspinKeys::forget() {
    using namespace sendspin::persistence_keys;
    for (unsigned slot = 0; slot < sendspin::SendspinClientConfig::DEFAULT_MAX_PAIRING_RECORDS;
         ++slot)
        blobs_.erase(std::string(RecordSlotKey(slot).view()));
    blobs_.erase(std::string(RECORD_ORDER));
    blobs_.erase(std::string(LAST_PLAYED));
    save();
}

} // namespace backstreet::audio::detail
