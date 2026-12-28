// Backstreet Billiards PC port by djultra64.
#include "sendspin_discovery.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>

namespace backstreet::audio::detail {
namespace {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket noSocket = INVALID_SOCKET;
void closeSocket(Socket s) { closesocket(s); }
int pollSockets(WSAPOLLFD* fds, std::size_t count, int ms) {
    return WSAPoll(fds, static_cast<ULONG>(count), ms);
}
using PollFd = WSAPOLLFD;
#else
using Socket = int;
constexpr Socket noSocket = -1;
void closeSocket(Socket s) { close(s); }
int pollSockets(pollfd* fds, std::size_t count, int ms) { return poll(fds, count, ms); }
using PollFd = pollfd;
#endif

constexpr std::string_view serviceName = "_sendspin-server._tcp.local";
enum RecordType : std::uint16_t { typeA = 1, typePtr = 12, typeTxt = 16, typeSrv = 33 };

struct Interface {
    in_addr address;
    in_addr mask;
};

std::vector<Interface> interfaces() {
    std::vector<Interface> result;
#ifdef _WIN32
    ULONG size = 16 * 1024;
    std::vector<std::uint8_t> buffer;
    ULONG status = ERROR_BUFFER_OVERFLOW;
    for (int tries = 0; tries < 3 && status == ERROR_BUFFER_OVERFLOW; ++tries) {
        buffer.resize(size);
        status = GetAdaptersAddresses(
            AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
            nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    if (status != NO_ERROR) return result;
    for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter;
         adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK
            || (adapter->Flags & IP_ADAPTER_NO_MULTICAST))
            continue;
        for (auto* unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next) {
            Interface item{};
            item.address = reinterpret_cast<sockaddr_in*>(unicast->Address.lpSockaddr)->sin_addr;
            const int bits = std::min<int>(unicast->OnLinkPrefixLength, 32);
            item.mask.s_addr = bits ? htonl(~0u << (32 - bits)) : 0;
            result.push_back(item);
        }
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return result;
    for (auto* item = list; item; item = item->ifa_next) {
        if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET || !item->ifa_netmask
            || !(item->ifa_flags & IFF_UP) || !(item->ifa_flags & IFF_MULTICAST)
            || (item->ifa_flags & IFF_LOOPBACK))
            continue;
        result.push_back({reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr,
                          reinterpret_cast<sockaddr_in*>(item->ifa_netmask)->sin_addr});
    }
    freeifaddrs(list);
#endif
    return result;
}

void put16(std::vector<std::uint8_t>& out, unsigned value) {
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

void putName(std::vector<std::uint8_t>& out, std::string_view name) {
    while (!name.empty()) {
        const auto dot = name.find('.');
        const auto label = name.substr(0, std::min<std::size_t>(dot, 63));
        out.push_back(static_cast<std::uint8_t>(label.size()));
        out.insert(out.end(), label.begin(), label.end());
        name.remove_prefix(dot == std::string_view::npos ? name.size() : dot + 1);
    }
    out.push_back(0);
}

std::string lower(std::string text) {
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}

struct Service {
    std::string host;
    std::uint16_t port = 0;
    std::string path, name;
};

struct Records {
    std::map<std::string, std::string> instances; // lowercase full name to full name
    std::map<std::string, Service> services;      // by lowercase full name
    std::map<std::string, std::vector<in_addr>> hosts;
    std::map<std::string, in_addr> sources; // who answered for an instance
};

// Bounds-checked reader of one DNS message.
struct Reader {
    const std::uint8_t* data;
    std::size_t size;

    std::optional<unsigned> u16(std::size_t at) const {
        if (at + 2 > size) return std::nullopt;
        return static_cast<unsigned>(data[at]) << 8 | data[at + 1];
    }
    // Reads a possibly compressed name and leaves `at` behind it.
    bool name(std::size_t& at, std::string& out) const {
        out.clear();
        std::size_t p = at;
        bool jumped = false;
        for (int labels = 0; labels < 64; ++labels) {
            if (p >= size) return false;
            const unsigned length = data[p];
            if ((length & 0xc0) == 0xc0) {
                const auto pointer = u16(p);
                if (!pointer) return false;
                if (!jumped) at = p + 2;
                jumped = true;
                const std::size_t target = *pointer & 0x3fff;
                if (target >= p) return false; // only backwards, so it ends
                p = target;
                continue;
            }
            if (length & 0xc0) return false;
            ++p;
            if (!length) {
                if (!jumped) at = p;
                return true;
            }
            if (p + length > size || out.size() + length > 255) return false;
            if (!out.empty()) out += '.';
            out.append(reinterpret_cast<const char*>(data + p), length);
            p += length;
        }
        return false;
    }
};

void parse(const std::uint8_t* data, std::size_t size, in_addr source, Records& records) {
    const Reader reader{data, size};
    const auto flags = reader.u16(2);
    if (!flags || !(*flags & 0x8000)) return;
    const unsigned questions = reader.u16(4).value_or(0);
    const unsigned answers = reader.u16(6).value_or(0) + reader.u16(8).value_or(0)
                             + reader.u16(10).value_or(0);
    std::size_t at = 12;
    std::string name;
    for (unsigned i = 0; i < questions; ++i) {
        if (!reader.name(at, name)) return;
        at += 4;
    }
    for (unsigned i = 0; i < answers && i < 256; ++i) {
        if (!reader.name(at, name)) return;
        const auto type = reader.u16(at);
        const auto length = reader.u16(at + 8);
        if (!type || !length || at + 10 + *length > size) return;
        const std::size_t body = at + 10;
        at = body + *length;
        const auto key = lower(name);
        std::size_t p = body;
        std::string target;
        if (*type == typePtr && key == serviceName) {
            if (reader.name(p, target) && records.instances.size() < 16) {
                records.instances.emplace(lower(target), target);
                records.sources.emplace(lower(target), source);
            }
        } else if (*type == typeSrv && *length > 6) {
            p = body + 6;
            if (reader.name(p, target) && records.services.size() < 32) {
                auto& service = records.services[key];
                service.port = static_cast<std::uint16_t>(reader.u16(body + 4).value_or(0));
                service.host = lower(target);
            }
        } else if (*type == typeTxt && records.services.size() < 32) {
            auto& service = records.services[key];
            while (p < at) {
                const std::size_t n = data[p++];
                if (p + n > at) break;
                const std::string_view entry(reinterpret_cast<const char*>(data + p), n);
                p += n;
                if (entry.starts_with("path=")) service.path = entry.substr(5);
                else if (entry.starts_with("name=")) service.name = entry.substr(5);
            }
        } else if (*type == typeA && *length == 4 && records.hosts.size() < 32) {
            in_addr address{};
            std::copy_n(data + body, 4, reinterpret_cast<std::uint8_t*>(&address));
            auto& list = records.hosts[key];
            const bool known = std::any_of(list.begin(), list.end(), [&](in_addr other) {
                return other.s_addr == address.s_addr;
            });
            if (!known && list.size() < 16) list.push_back(address);
        }
    }
}

// Asks for the service and for whatever is still missing about the instances seen so far.
std::vector<std::uint8_t> query(const Records& records) {
    std::vector<std::pair<std::string, unsigned>> questions{{std::string(serviceName), typePtr}};
    for (const auto& [key, full] : records.instances) {
        const auto found = records.services.find(key);
        if (found == records.services.end() || !found->second.port) {
            questions.emplace_back(full, typeSrv);
            questions.emplace_back(full, typeTxt);
        } else if (!records.hosts.contains(found->second.host)) {
            questions.emplace_back(found->second.host, typeA);
        }
    }
    std::vector<std::uint8_t> out(12, 0);
    out[5] = static_cast<std::uint8_t>(questions.size());
    for (const auto& [name, type] : questions) {
        putName(out, name);
        put16(out, type);
        put16(out, 0x8001); // IN, unicast reply wanted
    }
    return out;
}

bool usable(in_addr address) {
    const auto value = ntohl(address.s_addr);
    return value != 0 && (value >> 24) != 127 && (value >> 28) != 14 && value != 0xffffffffu;
}

std::vector<SendspinServer> results(const Records& records, const std::vector<Interface>& local) {
    std::vector<SendspinServer> result;
    for (const auto& [key, full] : records.instances) {
        const auto found = records.services.find(key);
        if (found == records.services.end() || !found->second.port) continue;
        const auto& service = found->second;
        // Prefer an address on a network this machine is on. Container hosts announce several.
        std::optional<in_addr> address;
        const auto hosts = records.hosts.find(service.host);
        if (hosts != records.hosts.end()) {
            const auto source = records.sources.at(key);
            int best = 0;
            for (const auto candidate : hosts->second) {
                if (!usable(candidate)) continue;
                const bool nearby = std::any_of(local.begin(), local.end(), [&](const auto& i) {
                    return ((candidate.s_addr ^ i.address.s_addr) & i.mask.s_addr) == 0;
                });
                const int rank = candidate.s_addr == source.s_addr ? 3 : nearby ? 2 : 1;
                if (rank > best) {
                    best = rank;
                    address = candidate;
                }
            }
        }
        if (!address) continue;
        const auto& path = service.path;
        const bool validPath = !path.empty() && path.size() < 128 && path.front() == '/'
            && std::all_of(path.begin(), path.end(), [](unsigned char c) {
                   return c > ' ' && c < 127 && c != '#';
               });
        if (!validPath) continue;
        char text[INET_ADDRSTRLEN]{};
        if (!inet_ntop(AF_INET, &*address, text, sizeof text)) continue;
        SendspinServer server;
        server.id = networkText(full.substr(0, full.size() > serviceName.size() + 1
                                                   ? full.size() - serviceName.size() - 1
                                                   : full.size()),
                                128);
        server.name = networkText(service.name, 64);
        if (server.name.empty()) server.name = text;
        server.url = "ws://" + std::string(text) + ':' + std::to_string(service.port) + path;
        result.push_back(std::move(server));
    }
    return result;
}

} // namespace

std::string networkText(std::string_view text, std::size_t limit) {
    std::string result;
    std::size_t characters = 0;
    for (std::size_t i = 0; i < text.size() && characters < limit;) {
        const auto first = static_cast<unsigned char>(text[i]);
        const std::size_t length = first < 0x80 ? 1 : (first >> 5) == 6 ? 2
                                 : (first >> 4) == 14 ? 3 : (first >> 3) == 30 ? 4 : 0;
        std::uint32_t code = length == 1 ? first : first & (0x7f >> length);
        bool valid = length && i + length <= text.size();
        for (std::size_t k = 1; valid && k < length; ++k) {
            const auto next = static_cast<unsigned char>(text[i + k]);
            valid = (next >> 6) == 2;
            code = code << 6 | (next & 0x3f);
        }
        valid = valid && code <= 0x10ffff && (code < 0xd800 || code > 0xdfff)
                && code >= (length == 1 ? 0u : length == 2 ? 0x80u : length == 3 ? 0x800u : 0x10000u);
        if (!valid) {
            ++i;
            continue;
        }
        if (code >= 0x20 && (code < 0x7f || code > 0x9f)) {
            result.append(text.substr(i, length));
            ++characters;
        }
        i += length;
    }
    return result;
}

std::vector<SendspinServer> discoverSendspinServers(std::chrono::milliseconds wait,
                                                    const std::atomic<bool>& cancel) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return {};
#endif
    const auto local = interfaces();
    std::vector<Socket> sockets;
    std::vector<PollFd> fds;
    for (const auto& item : local) {
        if (sockets.size() == 16) break;
        const Socket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == noSocket) continue;
        sockaddr_in bound{};
        bound.sin_family = AF_INET;
        bound.sin_addr = item.address;
        const unsigned char ttl = 255;
        if (bind(s, reinterpret_cast<const sockaddr*>(&bound), sizeof bound) != 0
            || setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF,
                          reinterpret_cast<const char*>(&item.address), sizeof item.address) != 0) {
            closeSocket(s);
            continue;
        }
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*>(&ttl), sizeof ttl);
        sockets.push_back(s);
        fds.push_back({s, POLLIN, 0});
    }

    sockaddr_in group{};
    group.sin_family = AF_INET;
    group.sin_port = htons(5353);
    inet_pton(AF_INET, "224.0.0.251", &group.sin_addr);

    Records records;
    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    auto nextQuery = begin;
    std::array<std::uint8_t, 4096> packet;
    while (!sockets.empty() && !cancel.load() && Clock::now() - begin < wait) {
        if (Clock::now() >= nextQuery) {
            const auto message = query(records);
            for (const auto s : sockets)
                sendto(s, reinterpret_cast<const char*>(message.data()),
                       static_cast<int>(message.size()), 0,
                       reinterpret_cast<const sockaddr*>(&group), sizeof group);
            nextQuery = Clock::now() + wait / 3;
        }
        if (pollSockets(fds.data(), fds.size(), 50) <= 0) continue;
        for (const auto& fd : fds) {
            if (!(fd.revents & POLLIN)) continue;
            sockaddr_in source{};
            socklen_t length = sizeof source;
            const auto read = recvfrom(fd.fd, reinterpret_cast<char*>(packet.data()),
                                       static_cast<int>(packet.size()), 0,
                                       reinterpret_cast<sockaddr*>(&source), &length);
            if (read > 12)
                parse(packet.data(), static_cast<std::size_t>(read), source.sin_addr, records);
        }
    }
    for (const auto s : sockets) closeSocket(s);
    auto found = results(records, local);
#ifdef _WIN32
    WSACleanup();
#endif
    return found;
}

} // namespace backstreet::audio::detail
