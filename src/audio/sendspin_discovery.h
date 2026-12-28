// Backstreet Billiards PC port by djultra64.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace backstreet::audio::detail {

struct SendspinServer {
    std::string id;   // mDNS instance name, stable for a server
    std::string name; // what the player calls it
    std::string url;  // ws://address:port/path
};

// Text from the network: keeps valid UTF-8 without control characters, at most `limit` characters.
std::string networkText(std::string_view text, std::size_t limit = 200);

// One-shot mDNS query for _sendspin-server._tcp on every usable IPv4 interface. Blocks for up to
// `wait`, less when cancelled. Only sends and reads replies to its own query; listens on nothing.
std::vector<SendspinServer> discoverSendspinServers(std::chrono::milliseconds wait,
                                                    const std::atomic<bool>& cancel);

} // namespace backstreet::audio::detail
