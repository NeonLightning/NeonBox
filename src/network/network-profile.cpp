// No Qt, plugins or user-selected output paths in the administrative helper.
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using std::string;
constexpr char mark[] = "# NeonBox v1 ";
void require(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
using Bytes = std::array<unsigned char, 16>;
Bytes parse(const string &value, bool v6) {
    Bytes bytes{};
    require(inet_pton(v6 ? AF_INET6 : AF_INET, value.c_str(), bytes.data()) == 1, "Invalid IP address");
    if (v6) {
        in6_addr addr;
        memcpy(&addr, bytes.data(), 16);
        require(!IN6_IS_ADDR_MULTICAST(&addr) && !IN6_IS_ADDR_UNSPECIFIED(&addr) &&
                !IN6_IS_ADDR_LOOPBACK(&addr) && !IN6_IS_ADDR_V4MAPPED(&addr), "Expected unicast IPv6");
    } else {
        require(bytes[0] && bytes[0] < 224 && bytes[0] != 127, "Expected unicast IPv4");
    }
    return bytes;
}
void validate(const string &value, const string &gateway, bool v6) {
    if (value.empty()) {
        require(gateway.empty(), "A gateway needs a static address");
        return;
    }
    auto slash = value.find('/');
    require(slash != string::npos, "Include a prefix length, for example /24 or /64");
    auto suffix = value.substr(slash + 1);
    require(!suffix.empty() && suffix.size() <= 3 && suffix.find_first_not_of("0123456789") == string::npos,
            "Invalid prefix length");
    int prefix = std::stoi(suffix);
    require(prefix >= 1 && prefix <= (v6 ? 128 : 32), "Prefix length out of range");
    auto address = parse(value.substr(0, slash), v6);
    auto bit = [](const Bytes &b, int i) { return (b[i/8] >> (7 - i%8)) & 1; };
    auto usable = [&](const Bytes &b) {
        if (v6 || prefix >= 31) return;
        int ones = 0;
        for (int i = prefix; i < 32; ++i) ones += bit(b, i);
        require(ones && ones != 32 - prefix, "Network or broadcast address");
    };
    usable(address);
    if (!gateway.empty()) {
        auto gw = parse(gateway, v6);
        require(gw != address, "Use a different gateway");
        usable(gw);
        if (v6 && gw[0] == 0xfe && (gw[1] & 0xc0) == 0x80) return;
        for (int i = 0; i < prefix; ++i)
            require(bit(address, i) == bit(gw, i), "Gateway outside subnet");
    }
}
string render(const string &op, const string &name, const string &ip, const string &gw, const string &dns,
              const string &ip6, const string &gw6) {
    validate(ip, gw, false);
    validate(ip6, gw6, true);
    require(dns.size() <= 256, "DNS list too long");
    std::istringstream input(dns);
    string value, servers, yaml, entries;
    while (input >> value) {
        parse(value, value.find(':') != string::npos);
        if (!servers.empty()) { servers += " "; yaml += ", "; }
        servers += value;
        yaml += "\"" + value + "\"";
        entries += "DNS=" + value + "\n";
    }
    if (op == "interfaces") {
        string out = "auto " + name + "\niface " + name + " inet ";
        out += ip.empty() ? "dhcp\n" : "static\n    address " + ip + "\n";
        if (!gw.empty()) out += "    gateway " + gw + "\n";
        if (!servers.empty()) out += "    dns-nameservers " + servers + "\n";
        out += "\niface " + name + " inet6 ";
        out += ip6.empty() ? "auto\n" : "static\n    address " + ip6 + "\n";
        if (!gw6.empty()) out += "    gateway " + gw6 + "\n";
        return out;
    }
    if (op == "netplan") {
        string out = "network:\n  version: 2\n  ethernets:\n    \"" + name + "\":\n      renderer: networkd\n";
        out += ip.empty() ? "      dhcp4: true\n" : "      dhcp4: false\n";
        out += ip6.empty() ? "      accept-ra: true\n" : "      accept-ra: false\n";
        if (!ip.empty() || !ip6.empty()) {
            out += "      addresses:\n";
            for (auto &a : {ip, ip6}) if (!a.empty()) out += "        - \"" + a + "\"\n";
        }
        if (!gw.empty() || !gw6.empty()) {
            out += "      routes:\n";
            for (auto &g : {gw, gw6}) if (!g.empty()) out += "        - to: default\n          via: \"" + g + "\"\n";
        }
        if (!servers.empty()) {
            out += "      nameservers:\n        addresses: [" + yaml + "]\n";
            if (ip.empty()) out += "      dhcp4-overrides:\n        use-dns: false\n";
        }
        return out;
    }
    string out = string(mark) + "[\"" + ip + "\",\"" + gw + "\",\"" + servers + "\",\"" + ip6 + "\",\"" + gw6 +
                 "\"]\n[Match]\nName=" + name + "\n\n[Network]\n";
    out += ip.empty() ? "DHCP=ipv4\n" : "DHCP=no\nAddress=" + ip + "\n";
    out += ip6.empty() ? "IPv6AcceptRA=yes\n" : "IPv6AcceptRA=no\nAddress=" + ip6 + "\n";
    for (auto &g : {gw, gw6}) if (!g.empty()) out += "Gateway=" + g + "\n";
    out += entries;
    if (!servers.empty() && ip.empty()) out += "\n[DHCPv4]\nUseDNS=no\n";
    return out;
}
void update(const string &name, const string &text, const string &format) {
    char self[4096]{};
    require(geteuid() == 0 && readlink("/proc/self/exe", self, sizeof(self)-1) > 0 &&
            (string(self) == "/usr/local/libexec/neonbox-network-profile" ||
             string(self) == "/opt/neonbox/build/neonbox-network-profile"), "Use the installed administrator helper");
    bool yaml = format == "netplan", interfaces = format == "interfaces";
    auto directory = yaml ? "/etc/netplan" : interfaces ? "/etc/network/interfaces.d" : "/etc/systemd/network";
    require(!interfaces || name.find('.') == string::npos, "ifupdown directory names cannot contain dots");
    require(mkdir(directory, 0755) == 0 || errno == EEXIST, "Cannot create network directory");
    int dir = open(directory, O_DIRECTORY | O_NOFOLLOW | O_RDONLY);
    struct stat st{};
    require(dir >= 0 && fstat(dir, &st) == 0 && st.st_uid == 0 && !(st.st_mode & 0022), "Unsafe network directory");
    auto file = yaml ? "90-neonbox-" + name + ".yaml" : interfaces ? "neonbox-" + name : "00-neonbox-" + name + ".network";
    int old = openat(dir, file.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (old >= 0) {
        char head[sizeof(mark)]{};
        require(fstat(old, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0 &&
                read(old, head, sizeof(mark)-1) == sizeof(mark)-1 && !strcmp(head, mark),
                "Refusing to replace a foreign profile");
        close(old);
    } else require(errno == ENOENT, "Cannot inspect existing profile");
    if (text.empty()) {
        require(unlinkat(dir, file.c_str(), 0) == 0, "Cannot remove profile");
    } else {
        auto temp = ".neonbox-" + std::to_string(getpid());
        int fd = openat(dir, temp.c_str(), O_WRONLY | O_CREAT | O_EXCL, yaml ? 0600 : 0644);
        require(fd >= 0, "Cannot create profile");
        bool ok = write(fd, text.data(), text.size()) == ssize_t(text.size()) && fsync(fd) == 0;
        if (close(fd) || !ok || renameat(dir, temp.c_str(), dir, file.c_str())) {
            unlinkat(dir, temp.c_str(), 0);
            throw std::runtime_error("Cannot save profile");
        }
    }
    fsync(dir);
    close(dir);
}
}
int main(int argc, char **argv) try {
    require(argc >= 3, "Missing action or interface");
    string op = argv[1], name = argv[2];
    require(!name.empty() && name.size() <= 15 && name != "lo" && isalnum((unsigned char)name.front()) &&
        std::all_of(name.begin(), name.end(), [](unsigned char c) { return isalnum(c) || c == '_' || c == '.' || c == '-'; }),
        "Invalid interface name");
    string format = "networkd";
    for (auto suffix : {string("netplan"), string("interfaces")}) {
        if (op == "save-" + suffix || op == "remove-" + suffix) {
            format = suffix;
            op = op.substr(0, op.find('-'));
        }
    }
    if (op == "remove" && argc == 3) { update(name, {}, format); return 0; }
    require(argc == 6 || argc == 8, "Missing profile fields");
    auto result = render(op, name, argv[3], argv[4], argv[5], argc == 8 ? argv[6] : "", argc == 8 ? argv[7] : "");
    if (op == "save") {
        if (format != "networkd") result = result.substr(0, result.find('\n') + 1) +
            render(format, name, argv[3], argv[4], argv[5], argc == 8 ? argv[6] : "", argc == 8 ? argv[7] : "");
        update(name, result, format);
    }
    else if (op == "networkd" || op == "netplan" || op == "interfaces") std::cout << result;
    else throw std::runtime_error("Invalid operation");
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
