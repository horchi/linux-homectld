/*
 *  dnsmasq.c
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  Devices of the DHCP server dnsmasq - the WEBIF setup page 'dnsmasq' (admin only).
 *
 *  Sources are the entries 'dhcp-host' and 'dhcp-range' of the dnsmasq configuration and its lease
 *  file. dnsmasq removes expired leases, therefore the time a device was seen is stored in the
 *  table 'dnsmasqhosts' (by dnsmasqTrackLeases()), it is the last renewal: expiry - lease time.
 *
 *  All fixed addresses and the dynamic ranges are checked once a minute (dnsmasqAliveCheck()), a device
 *  which doesn't answer may sleep (e.g. a phone), it isn't necessarily off.
 *
 *  Deleting a device with a fixed address removes its 'dhcp-host' line and the 'cname' lines of its
 *  aliases, the previous file is kept as '<file>~' (ignored by dnsmasq). dnsmasq reads 'dhcp-host' lines only at its start, the restart is
 *  delayed to do it once for several changes - systemd refuses more than 5 starts within 10 s.
 *
 *  WEBIF event 'dnsmasq', object { "action": ..., ... }:
 *    list                                   the data below
 *    delete  { fixed, macs, name, ip }      removes the device, as it was sent by the list
 *    fix     { mac, name, ip, aliases: [] }   fixed address outside of the dynamic range for a device
 *    block   { macs, name, block }          the DHCP server ignores the device ('ignore'), block: false releases it
 *    edit    { macs, oldname, oldip, name, ip, aliases: [] }   change a device with a fixed address
 *  reply (event 'dnsmasq'):
 *    { "since": <start of the recording>, "now": <time of the server>, "state": <ActiveState of dnsmasq.service>,
 *      "ranges":  [ { "from", "to", "leasetime" } ],
 *      "free":    [ <ip> ],                free addresses outside of the dynamic ranges
 *      "devices": [ { "fixed", "blocked", "macs": [], "name", "aliases": [], "ip", "leaseip", "active",
 *                     "online", "onlineip", "othermac", "expires", "lastseen", "file", "line" } ] }
 *    expires: 0 without a lease resp. with an infinite one, lastseen: 0 if never seen,
 *    othermac: another device answers at the fixed address
 *
 *  Presence: each device with a fixed address and a name (matching 'presenceDevices') is offered as sensor
 *  'PRES' (inactive until it is activated in the IO setup), e.g. the phones of the residents - see presenceUpdate().
 */

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <regex>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/ip_icmp.h>
#include <sys/socket.h>

#include "lib/systemdctl.h"
#include "daemon.h"

//***************************************************************************
// Configuration
//***************************************************************************

static constexpr const char* defaultHostsFile {"/etc/dnsmasq.d/30-fixed.conf"};     // without any entry yet

struct DnsmasqRange
{
   std::string from;
   std::string to;                    // empty -> only fixed addresses ('static')
   long leaseTime {3600};             // [s] the default of dnsmasq
};

struct DnsmasqHost
{
   std::vector<std::string> macs;     // lower case
   std::string name;
   std::string ip;
   long leaseTime {na};               // [s] na -> the one of the range
   bool blocked {false};              // 'ignore'
   std::string file;
   int line {0};
};

struct DnsmasqAlias                   // 'cname'
{
   std::vector<std::string> names;
   std::string target;                // the name of the device, with or without the domain
   std::string ttl;
   std::string file;
   int line {0};
};

struct DnsmasqLease
{
   time_t expires {0};                // 0 -> infinite
   std::string mac;
   std::string ip;
   std::string name;
   std::string clientId;              // hex bytes, empty -> none
};

struct DnsmasqConfig
{
   std::vector<DnsmasqRange> ranges;
   std::vector<DnsmasqHost> hosts;
   std::vector<DnsmasqAlias> aliases;
   std::string domain;
   std::string leaseFile {"/var/lib/misc/dnsmasq.leases"};
};

static std::string lower(std::string s)
{
   std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
   return s;
}

static std::string trimmed(const std::string& s)
{
   constexpr const char* blanks {" \t\r\n"};
   size_t begin {s.find_first_not_of(blanks)};

   return begin == std::string::npos ? "" : s.substr(begin, s.find_last_not_of(blanks) - begin + 1);
}

static bool isIp(const std::string& s)
{
   in_addr addr {};
   return inet_pton(AF_INET, s.c_str(), &addr) == 1;
}

static bool isMac(const std::string& s)
{
   if (s.size() != 17)
      return false;

   for (size_t i = 0; i < s.size(); i++)
   {
      if (i % 3 == 2 ? s[i] != ':' : !isxdigit((unsigned char)s[i]))
         return false;
   }

   return true;
}

// '45m', '10h', '2d', '1w', '3600', 'infinite' -> [s], 0 for infinite, na if it is no lease time

static long leaseTimeOf(const std::string& s)
{
   constexpr long minLeaseTime {120};       // less is raised by dnsmasq

   if (s == "infinite")
      return 0;

   size_t digits {s.find_first_not_of("0123456789")};
   std::string unit {digits == std::string::npos ? "" : s.substr(digits)};

   if (s.empty() || digits == 0 || s.size() > 9 || unit.size() > 1)
      return na;

   long factor {1};

   if (unit == "m")
      factor = tmeSecondsPerMinute;
   else if (unit == "h")
      factor = tmeSecondsPerHour;
   else if (unit == "d")
      factor = tmeSecondsPerDay;
   else if (unit == "w")
      factor = 7 * tmeSecondsPerDay;
   else if (!unit.empty() && unit != "s")
      return na;

   return std::max(minLeaseTime, atol(s.c_str()) * factor);
}

static void parseRange(const std::string& value, DnsmasqConfig& config)
{
   DnsmasqRange range;
   size_t ips {0};

   for (const auto& part : split(value, ','))
   {
      std::string token {trimmed(part)};

      if (isIp(token))
      {
         if (ips == 0)
            range.from = token;
         else if (ips == 1 && !token.starts_with("255."))     // else the netmask
            range.to = token;

         ips++;
      }
      else if (long leaseTime {leaseTimeOf(token)}; leaseTime != na)
         range.leaseTime = leaseTime;
   }

   if (!range.from.empty())           // not for IPv6
      config.ranges.push_back(range);
}

static void parseHost(const std::string& value, const std::string& file, int line, DnsmasqConfig& config)
{
   DnsmasqHost host;
   host.file = file;
   host.line = line;

   for (const auto& part : split(value, ','))
   {
      std::string token {trimmed(part)};

      if (isMac(token))
         host.macs.push_back(lower(token));
      else if (isIp(token))
         host.ip = token;
      else if (token == "ignore")
         host.blocked = true;
      else if (token.empty() || token.find_first_of(":[*") != std::string::npos)
         continue;                    // 'id:', 'set:', 'tag:', IPv6 and MACs with wildcards
      else if (long leaseTime {leaseTimeOf(token)}; leaseTime != na)
         host.leaseTime = leaseTime;
      else
         host.name = token;
   }

   if (!host.macs.empty() || !host.ip.empty())
      config.hosts.push_back(host);
}

// 'cname=<alias>[,<alias>...],<target>[,<ttl>]'

static void parseAlias(const std::string& value, const std::string& file, int line, DnsmasqConfig& config)
{
   DnsmasqAlias alias;
   alias.file = file;
   alias.line = line;

   for (const auto& part : split(value, ','))
   {
      if (std::string token {trimmed(part)}; !token.empty())
         alias.names.push_back(token);
   }

   if (alias.names.size() > 2 && isNum(alias.names.back().c_str()))
   {
      alias.ttl = alias.names.back();
      alias.names.pop_back();
   }

   if (alias.names.size() < 2)
      return;

   alias.target = alias.names.back();
   alias.names.pop_back();
   config.aliases.push_back(alias);
}

// 'p4d.<domain>' -> 'p4d'

static std::string shortName(const std::string& name, const std::string& domain)
{
   if (!domain.empty() && lower(name).ends_with("." + lower(domain)))
      return name.substr(0, name.size() - domain.size() - 1);

   return name;
}

static bool isAliasOf(const DnsmasqAlias& alias, const std::string& name, const DnsmasqConfig& config)
{
   return !name.empty() && lower(shortName(alias.target, config.domain)) == lower(shortName(name, config.domain));
}

static void parseFile(const std::string& path, DnsmasqConfig& config)
{
   std::ifstream in {path};
   std::string line;

   for (int no = 1; std::getline(in, line); no++)
   {
      // a comment starts at the begin of the line or after a blank

      for (size_t pos = line.find('#'); pos != std::string::npos; pos = line.find('#', pos + 1))
      {
         if (pos == 0 || isspace((unsigned char)line[pos-1]))
         {
            line.erase(pos);
            break;
         }
      }

      size_t eq {line.find('=')};

      if (eq == std::string::npos)
         continue;

      std::string key {trimmed(line.substr(0, eq))};
      std::string value {trimmed(line.substr(eq + 1))};

      if (key == "dhcp-host")
         parseHost(value, path, no, config);
      else if (key == "dhcp-range")
         parseRange(value, config);
      else if (key == "cname")
         parseAlias(value, path, no, config);
      else if (key == "domain" && config.domain.empty())       // the one of the dnsmasq.conf wins
         config.domain = trimmed(value.substr(0, value.find(',')));
      else if (key == "dhcp-leasefile")
         config.leaseFile = value;
   }
}

static DnsmasqConfig readDnsmasqConfig()
{
   constexpr const char* configFile {"/etc/dnsmasq.conf"};
   constexpr const char* configDir {"/etc/dnsmasq.d"};

   DnsmasqConfig config;
   std::vector<std::string> files;
   std::error_code ec;

   for (const auto& entry : std::filesystem::directory_iterator(configDir, ec))
   {
      std::string name {entry.path().filename().string()};

      // the files skipped by dnsmasq itself resp. by the options of the Debian package

      if (name.starts_with(".") || name.starts_with("#") || name.ends_with("~") ||
          name.ends_with(".dpkg-dist") || name.ends_with(".dpkg-old") || name.ends_with(".dpkg-new"))
         continue;

      std::error_code fileEc;

      if (entry.is_regular_file(fileEc))     // follows links
         files.push_back(entry.path().string());
   }

   std::sort(files.begin(), files.end());

   parseFile(configFile, config);

   for (const auto& file : files)
      parseFile(file, config);

   return config;
}

// change the lines of a configuration file, keeps the previous content as '<file>~'
//   change(lines): lines without the line feed, index 0 is line 1

static int changeFile(const std::string& file, const std::function<void(std::vector<std::string>&)>& change, std::string& error)
{
   namespace fs = std::filesystem;

   std::error_code ec;
   fs::path path {fs::weakly_canonical(file, ec)};      // don't replace a link by a file
   bool exists {!ec && fs::exists(path, ec)};

   if (ec)
   {
      error = "Zugriff auf '" + file + "' fehlgeschlagen: " + ec.message();
      return fail;
   }

   std::vector<std::string> lines;

   if (exists)
   {
      std::ifstream in {path};
      std::string line;

      while (std::getline(in, line))
         lines.push_back(line);

      if (in.bad() || !in.eof())
      {
         error = "Lesen von '" + file + "' fehlgeschlagen";
         return fail;
      }
   }

   change(lines);

   // write a new file (the name with a leading '.' is ignored by dnsmasq) and replace the old one at once

   fs::path tmp {path.parent_path() / ("." + path.filename().string() + ".tmp")};

   if (exists)
   {
      fs::copy_file(path, path.string() + "~", fs::copy_options::overwrite_existing, ec);

      if (!ec)
         fs::copy_file(path, tmp, fs::copy_options::overwrite_existing, ec);     // takes the permissions
   }

   if (!ec)
   {
      std::ofstream out {tmp, std::ios::trunc};

      for (const auto& line : lines)
         out << line << '\n';

      out.close();

      if (!out)
         ec = std::make_error_code(std::errc::io_error);
   }

   if (!ec)
      fs::rename(tmp, path, ec);

   if (ec)
   {
      error = "Schreiben von '" + file + "' fehlgeschlagen: " + ec.message();
      fs::remove(tmp, ec);
      return fail;
   }

   return success;
}

static int removeLines(const std::string& file, const std::set<int>& numbers, std::string& error)
{
   return changeFile(file, [&](std::vector<std::string>& lines)
   {
      for (auto it = numbers.rbegin(); it != numbers.rend(); ++it)
      {
         if (*it >= 1 && (size_t)*it <= lines.size())
            lines.erase(lines.begin() + (*it - 1));
      }
   }, error);
}

// behind the line 'after' (0 -> at the end of the file)

static int insertLine(const std::string& file, int after, const std::string& text, std::string& error)
{
   return changeFile(file, [&](std::vector<std::string>& lines)
   {
      if (after >= 1 && (size_t)after <= lines.size())
         lines.insert(lines.begin() + after, text);
      else
         lines.push_back(text);
   }, error);
}

// the short names of the /etc/hosts, lower case

static std::set<std::string> readHostsNames(const std::string& domain)
{
   std::set<std::string> names;
   std::ifstream in {"/etc/hosts"};
   std::string line;

   while (std::getline(in, line))
   {
      std::istringstream fields {line.substr(0, line.find('#'))};
      std::string name;

      fields >> name;                 // the IP

      while (fields >> name)
         names.insert(lower(shortName(name, domain)));
   }

   return names;
}

// a host name without domain, not one of the words with a meaning in a 'dhcp-host' line

static bool isValidName(const std::string& name)
{
   constexpr size_t maxLength {63};

   if (name.empty() || name.size() > maxLength || name.front() == '-' || name.back() == '-')
      return false;

   if (!std::all_of(name.begin(), name.end(), [](unsigned char c) { return (c < 128 && isalnum(c)) || c == '-'; }))
      return false;

   return lower(name) != "ignore" && leaseTimeOf(lower(name)) == na && !isNum(name.c_str());
}

static uint32_t ipValue(const std::string& ip)         // host byte order
{
   in_addr addr {};
   inet_pton(AF_INET, ip.c_str(), &addr);
   return ntohl(addr.s_addr);
}

static std::vector<DnsmasqLease> readDnsmasqLeases(const std::string& path)
{
   // <expires> <mac> <ip> <name|*> <client id|*>

   std::vector<DnsmasqLease> leases;
   std::ifstream in {path};
   std::string line;

   while (std::getline(in, line))
   {
      std::istringstream fields {line};
      DnsmasqLease lease;

      if (!(fields >> lease.expires >> lease.mac >> lease.ip >> lease.name) || !isMac(lease.mac) || !isIp(lease.ip))
         continue;                    // e.g. the IPv6 part

      lease.mac = lower(lease.mac);

      if (lease.name == "*")
         lease.name.clear();

      if (fields >> lease.clientId && lease.clientId == "*")
         lease.clientId.clear();

      leases.push_back(lease);
   }

   return leases;
}

// IP -> MAC of the devices known by the kernel, without the ones which don't answer any more

static std::map<std::string,std::string> readArpTable()
{
   // IP address   HW type   Flags   HW address   Mask   Device

   std::map<std::string,std::string> table;
   std::ifstream in {"/proc/net/arp"};
   std::string line;

   while (std::getline(in, line))
   {
      std::istringstream fields {line};
      std::string ip, type, flags, mac;

      if (fields >> ip >> type >> flags >> mac && isIp(ip) && isMac(mac) && flags != "0x0")
         table[ip] = lower(mac);
   }

   return table;
}

// lease time [s] of the device, 0 for infinite

static long leaseTimeFor(const DnsmasqConfig& config, const std::string& mac)
{
   for (const auto& host : config.hosts)
   {
      if (host.leaseTime != na && std::find(host.macs.begin(), host.macs.end(), mac) != host.macs.end())
         return host.leaseTime;
   }

   return config.ranges.empty() ? DnsmasqRange().leaseTime : config.ranges.front().leaseTime;
}

// a trailing comment of the line with the blanks before it

static std::string commentOf(const std::string& line)
{
   for (size_t pos = line.find('#'); pos != std::string::npos; pos = line.find('#', pos + 1))
   {
      if (pos == 0)
         return line;

      if (isspace((unsigned char)line[pos-1]))
      {
         size_t end {line.find_last_not_of(" \t", pos - 1)};
         return line.substr(end == std::string::npos ? 0 : end + 1);
      }
   }

   return "";
}

// replace name and IP, all other fields of the line are kept

static std::string changedHostLine(const std::string& line, const DnsmasqHost& host, const std::string& name, const std::string& ip)
{
   std::string comment {commentOf(line)};
   std::string value {line.substr(0, line.size() - comment.size())};
   std::string result;
   bool nameDone {false};
   bool ipDone {false};

   value = value.substr(value.find('=') + 1);

   for (const auto& part : split(value, ','))
   {
      std::string token {trimmed(part)};

      if (!ipDone && !host.ip.empty() && token == host.ip)
      {
         token = ip;
         ipDone = true;
      }
      else if (!nameDone && !host.name.empty() && token == host.name)
      {
         token = name;
         nameDone = true;
      }

      result += (result.empty() ? "" : ",") + token;
   }

   if (!nameDone)
      result += "," + name;

   if (!ipDone)
      result += "," + ip;

   return "dhcp-host=" + result + comment;
}

// add resp. remove the field 'ignore', all other fields of the line are kept

static std::string blockedHostLine(const std::string& line, bool block)
{
   std::string comment {commentOf(line)};
   std::string value {line.substr(0, line.size() - comment.size())};
   std::string result;

   value = value.substr(value.find('=') + 1);

   for (const auto& part : split(value, ','))
   {
      if (std::string token {trimmed(part)}; token != "ignore")
         result += (result.empty() ? "" : ",") + token;
   }

   return "dhcp-host=" + result + (block ? ",ignore" : "") + comment;
}

static std::vector<std::string> stringsFromJson(json_t* obj, const char* key)
{
   std::vector<std::string> values;
   size_t index {0};
   json_t* jValue {};

   json_array_foreach(json_object_get(obj, key), index, jValue)
      values.push_back(trimmed(json_is_string(jValue) ? json_string_value(jValue) : ""));

   return values;
}

// the aliases of the device, 'p4d' and 'p4d.<domain>' only once

static std::vector<std::string> aliasesOf(const DnsmasqConfig& config, const std::string& name)
{
   std::vector<std::string> aliases;
   std::set<std::string> known;

   for (const auto& alias : config.aliases)
   {
      if (!isAliasOf(alias, name, config))
         continue;

      for (const auto& aliasName : alias.names)
      {
         if (std::string s {shortName(aliasName, config.domain)}; known.insert(lower(s)).second)
            aliases.push_back(s);
      }
   }

   return aliases;
}

// names valid and not in use, own: the present names of the device (lower case)

static int checkNames(const DnsmasqConfig& config, const std::string& name, const std::vector<std::string>& aliases,
                      const std::set<std::string>& own, std::string& error)
{
   std::set<std::string> used {readHostsNames(config.domain)};

   for (const auto& host : config.hosts)
      used.insert(lower(shortName(host.name, config.domain)));

   for (const auto& alias : config.aliases)
   {
      for (const auto& aliasName : alias.names)
         used.insert(lower(shortName(aliasName, config.domain)));
   }

   for (const auto& n : own)
      used.erase(n);

   std::vector<std::string> names {aliases};
   names.insert(names.begin(), name);

   for (const auto& n : names)
   {
      if (n.empty() || (!own.contains(lower(n)) && !isValidName(n)))
      {
         error = "Ungültiger Name '" + n + "', erlaubt sind Buchstaben, Ziffern und '-'";
         return fail;
      }

      if (!used.insert(lower(n)).second)
      {
         error = "Der Name '" + n + "' ist bereits vergeben";
         return fail;
      }
   }

   return success;
}

// the network of the dynamic range, host byte order

struct DnsmasqNetwork
{
   uint32_t first {0};                // 0 -> unknown
   uint32_t last {0};
   std::set<uint32_t> own;            // the addresses of this server
   uint32_t address {0};              // the one in this network
   std::string interface;
};

static DnsmasqNetwork networkOf(const DnsmasqConfig& config)
{
   DnsmasqNetwork network;
   ifaddrs* interfaces {};

   if (config.ranges.empty() || getifaddrs(&interfaces) != 0)
      return network;

   uint32_t range {ipValue(config.ranges.front().from)};

   for (const ifaddrs* i = interfaces; i; i = i->ifa_next)
   {
      if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET)
         continue;

      uint32_t address {ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr)};
      uint32_t mask {ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr)};

      network.own.insert(address);

      if ((range & mask) == (address & mask) && ~mask > 2)
      {
         network.first = (address & mask) + 1;          // without the address of the network
         network.last = (address | ~mask) - 1;          // and the one for broadcasts
         network.address = address;
         network.interface = i->ifa_name;
      }
   }

   freeifaddrs(interfaces);

   return network;
}

// used addresses with the MACs of the devices: configured, by an active lease, by an answer to the alive
//   check or known by the kernel (devices with an address configured by themselves, which talked to us)

static std::multimap<std::string,std::string> usedAddresses(const DnsmasqConfig& config, const std::map<std::string,std::string>& alive)
{
   std::multimap<std::string,std::string> used;
   std::map<std::string,std::string> configured;         // MAC -> IP

   for (const auto& host : config.hosts)
   {
      for (const auto& mac : host.macs)
      {
         used.emplace(host.ip, mac);
         configured[mac] = host.ip;
      }

      if (host.macs.empty())
         used.emplace(host.ip, "");
   }

   for (const auto& lease : readDnsmasqLeases(config.leaseFile))
   {
      if (!lease.expires || lease.expires > time(0))
         used.emplace(lease.ip, lease.mac);
   }

   used.insert(alive.begin(), alive.end());

   // the kernel keeps old entries, ignore the former address of a device which has another one now

   for (const auto& [ip, mac] : readArpTable())
   {
      if (!configured.contains(mac))
         used.emplace(ip, mac);
   }

   return used;
}

static bool isUsedByOther(const DnsmasqConfig& config, const std::map<std::string,std::string>& alive,
                          const std::string& ip, const std::vector<std::string>& macs)
{
   std::multimap<std::string,std::string> used {usedAddresses(config, alive)};
   auto [begin, end] {used.equal_range(ip)};

   return std::any_of(begin, end, [&](const auto& entry) { return std::find(macs.begin(), macs.end(), entry.second) == macs.end(); });
}

// dnsmasq ignores a fixed address outside of the network of its range

static bool isDynamicIp(const DnsmasqConfig& config, uint32_t value)
{
   return std::any_of(config.ranges.begin(), config.ranges.end(), [&](const DnsmasqRange& range)
                      { return !range.to.empty() && value >= ipValue(range.from) && value <= ipValue(range.to); });
}

static bool isUsableIp(const DnsmasqConfig& config, const std::string& ip, std::string& error)
{
   DnsmasqNetwork network {networkOf(config)};
   uint32_t value {ipValue(ip)};

   if (network.own.contains(value))
      error = "Die Adresse " + ip + " ist die des Servers";
   else if (!network.first || value < network.first || value > network.last)
      error = "Die Adresse " + ip + " liegt nicht im Netz des DHCP-Servers";
   else if (isDynamicIp(config, value))
      error = "Die Adresse " + ip + " liegt im dynamischen Bereich";
   else
      return true;

   return false;
}

// addresses to offer for a device: not used, not of the /etc/hosts and outside of the dynamic ranges
//   offered: '<from>-<to>' limits them, empty or invalid: the whole network

static std::vector<std::string> freeAddresses(const DnsmasqConfig& config, const std::map<std::string,std::string>& alive,
                                              const std::string& offered)
{
   constexpr size_t maxAddresses {512};

   std::vector<std::string> addresses;
   DnsmasqNetwork network {networkOf(config)};
   std::set<uint32_t> used {network.own};
   std::ifstream in {"/etc/hosts"};
   std::string line;

   if (!network.first)
      return addresses;

   for (const auto& [ip, mac] : usedAddresses(config, alive))
   {
      if (isIp(ip))
         used.insert(ipValue(ip));
   }

   while (std::getline(in, line))
   {
      if (std::string ip {trimmed(line).substr(0, trimmed(line).find_first_of(" \t"))}; isIp(ip))
         used.insert(ipValue(ip));
   }

   uint32_t first {network.first};
   uint32_t last {network.last};

   if (size_t dash {offered.find('-')}; dash != std::string::npos)
   {
      std::string from {trimmed(offered.substr(0, dash))};
      std::string to {trimmed(offered.substr(dash+1))};
      static std::string reported;

      if (isIp(from) && isIp(to) && ipValue(from) <= ipValue(to))
      {
         first = std::max(first, ipValue(from));
         last = std::min(last, ipValue(to));
      }
      else if (reported != offered)
         tell(eloAlways, "Error: DNSMASQ: Invalid range '%s' of 'dnsmasqFixedRange', ignoring", offered.c_str());

      reported = offered;
   }

   for (uint32_t value = first; value && value <= last && addresses.size() < maxAddresses; value++)
   {
      if (isDynamicIp(config, value) || used.contains(value))
         continue;

      in_addr addr {htonl(value)};
      char buffer[INET_ADDRSTRLEN] {};

      if (inet_ntop(AF_INET, &addr, buffer, sizeof(buffer)))
         addresses.emplace_back(buffer);
   }

   return addresses;
}

//***************************************************************************
// Release Lease - in the name of the device (DHCPRELEASE), this works without
//   'enable-dbus' in the configuration of dnsmasq
//***************************************************************************

static int releaseLease(const DnsmasqConfig& config, const DnsmasqLease& lease, std::string& error)
{
   constexpr size_t fixedSize {236};            // BOOTP header up to the options
   constexpr int maxChecks {20};
   constexpr int checkInterval {50 * 1000};     // [us]

   DnsmasqNetwork network {networkOf(config)};
   std::vector<uint8_t> packet(fixedSize, 0);
   std::vector<uint8_t> clientId;

   error = "Die Lease von " + lease.ip + " konnte nicht freigegeben werden";

   if (!network.address)
      return fail;

   auto bytesOf {[](const std::string& hex)
   {
      std::vector<uint8_t> bytes;
      std::istringstream in {hex};
      std::string token;

      while (std::getline(in, token, ':'))
         bytes.push_back(strtoul(token.c_str(), nullptr, 16));

      return bytes;
   }};

   auto append {[&](uint8_t option, const void* data, size_t size)
   {
      const uint8_t* bytes {static_cast<const uint8_t*>(data)};

      packet.push_back(option);
      packet.push_back(size);
      packet.insert(packet.end(), bytes, bytes + size);
   }};

   std::vector<uint8_t> mac {bytesOf(lease.mac)};
   uint32_t ip {htonl(ipValue(lease.ip))};
   uint32_t server {htonl(network.address)};
   uint8_t release {7};

   packet[0] = 1;                               // request
   packet[1] = 1;                               // ethernet
   packet[2] = mac.size();
   memcpy(&packet[12], &ip, sizeof(ip));        // ciaddr
   memcpy(&packet[28], mac.data(), mac.size()); // chaddr

   packet.insert(packet.end(), {0x63, 0x82, 0x53, 0x63});
   append(53, &release, sizeof(release));
   append(54, &server, sizeof(server));

   if (clientId = bytesOf(lease.clientId); !clientId.empty() && clientId.size() <= 255)
      append(61, clientId.data(), clientId.size());

   packet.push_back(255);
   packet.resize(std::max(packet.size(), (size_t)300), 0);

   int fd {socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_UDP)};

   if (fd < 0)
      return fail;

   sockaddr_in to {};
   to.sin_family = AF_INET;
   to.sin_port = htons(67);
   to.sin_addr.s_addr = server;

   // dnsmasq checks the interface at which it arrives

   bool sent {setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, network.interface.c_str(), network.interface.length()+1) == 0
              && sendto(fd, packet.data(), packet.size(), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == (ssize_t)packet.size()};

   if (!sent)
      tell(eloAlways, "Error: DNSMASQ: Sending the release of '%s' failed, %s", lease.ip.c_str(), strerror(errno));

   ::close(fd);

   // there is no answer, dnsmasq removes it from its file

   for (int i = 0; sent && i < maxChecks; i++)
   {
      usleep(checkInterval);

      std::vector<DnsmasqLease> leases {readDnsmasqLeases(config.leaseFile)};

      if (std::none_of(leases.begin(), leases.end(), [&](const DnsmasqLease& l) { return l.mac == lease.mac && l.ip == lease.ip; }))
      {
         tell(eloAlways, "DNSMASQ: Released the lease of '%s' (%s, %s)", lease.name.c_str(), lease.ip.c_str(), lease.mac.c_str());
         error.clear();
         return success;
      }
   }

   return fail;
}

// write the aliases of the device to its first 'cname' line and remove the other ones
//   oldName: the target of the present lines, empty for a new device

static int storeAliases(const DnsmasqConfig& config, const std::string& oldName, const std::string& name,
                        const std::vector<std::string>& aliases, std::string& error)
{
   constexpr const char* defaultFile {"/etc/dnsmasq.d/40-alias.conf"};

   std::map<std::string,std::set<int>> present;      // lines by file
   const DnsmasqAlias* first {};

   for (const auto& alias : config.aliases)
   {
      if (isAliasOf(alias, oldName, config))
      {
         present[alias.file].insert(alias.line);
         first = first ? first : &alias;
      }
   }

   if (!first && aliases.empty())
      return success;

   // dnsmasq doesn't add the domain to the names of a 'cname'

   std::string text {"cname="};

   auto withDomain = [&](const std::string& n)
   {
      return config.domain.empty() || n.find('.') != std::string::npos ? n : n + "." + config.domain;
   };

   for (const auto& alias : aliases)
      text += alias + "," + (withDomain(alias) == alias ? "" : withDomain(alias) + ",");

   text += withDomain(name);

   if (first && !first->ttl.empty())
      text += "," + first->ttl;

   std::string file {first ? first->file : config.aliases.empty() ? defaultFile : config.aliases.back().file};

   if (!first)
   {
      if (insertLine(file, 0, text, error) != success)
         return fail;
   }

   for (const auto& [aliasFile, numbers] : present)
   {
      if (changeFile(aliasFile, [&](std::vector<std::string>& lines)
      {
         for (auto it = numbers.rbegin(); it != numbers.rend(); ++it)
         {
            if (*it < 1 || (size_t)*it > lines.size())
               continue;

            auto line {lines.begin() + (*it - 1)};

            if (!aliases.empty() && aliasFile == first->file && *it == first->line)
               *line = text + commentOf(*line);
            else
               lines.erase(line);
         }
      }, error) != success)
         return fail;
   }

   tell(eloAlways, "DNSMASQ: Stored %zu alias(es) of '%s' to '%s'", aliases.size(), name.c_str(), file.c_str());

   return success;
}

//***************************************************************************
// Is the DHCP server of dnsmasq configured
//***************************************************************************

// a property of the unit 'dnsmasq.service', empty if unknown (e.g. not installed)

static std::string dnsmasqUnitProperty(const char* property)
{
   SysCtl ctl;
   std::string path;
   std::string value;

   if (ctl.loadUnit("dnsmasq.service", path) != success || ctl.getProperty(path.c_str(), property, value) != success)
      value.clear();

   return value;
}

// configured as DHCP server and enabled, also while it is stopped

bool HomeCtl::dnsmasqAvailable()
{
   return !readDnsmasqConfig().ranges.empty() && dnsmasqUnitProperty("UnitFileState").starts_with("enabled");
}

//***************************************************************************
// Track Leases - stores when the devices were seen
//***************************************************************************

int HomeCtl::dnsmasqTrackLeases(bool force)
{
   constexpr int trackInterval {5 * tmeSecondsPerMinute};
   static time_t nextTrackAt {0};

   time_t now {time(0)};

   if (!force && now < nextTrackAt)
      return done;

   nextTrackAt = now + trackInterval;

   DnsmasqConfig config {readDnsmasqConfig()};

   if (config.ranges.empty())
      return done;

   for (const auto& lease : readDnsmasqLeases(config.leaseFile))
   {
      long leaseTime {leaseTimeFor(config, lease.mac)};
      dnsmasqStoreSeen(lease.mac, lease.ip, lease.name, lease.expires && leaseTime ? std::min(now, lease.expires - leaseTime) : now);
   }

   return done;
}

int HomeCtl::dnsmasqStoreSeen(const std::string& mac, const std::string& ip, const std::string& name, time_t at)
{
   tableDnsmasqHosts->clear();
   tableDnsmasqHosts->setValue("MAC", mac.c_str());

   bool known {tableDnsmasqHosts->find() != 0};
   time_t lastSeen {known ? tableDnsmasqHosts->getTimeValue("LASTSEEN") : 0};

   // the name comes only with the lease, its renewal may be older than the last answer of the alive check

   bool newName {!name.empty() && name != tableDnsmasqHosts->getStrValue("NAME")};

   if (lastSeen < at || newName)
   {
      if (lastSeen < at)
      {
         tableDnsmasqHosts->setValue("LASTSEEN", (long)at);
         tableDnsmasqHosts->setValue("IP", ip.c_str());
      }

      if (newName)
         tableDnsmasqHosts->setValue("NAME", name.c_str());

      tableDnsmasqHosts->store();
   }

   tableDnsmasqHosts->reset();

   return done;
}

//***************************************************************************
// Alive Check
//  Pings all fixed addresses and the dynamic ranges without waiting for the answers, they are
//  collected by the next calls. At the end the ARP table tells the MACs and the devices which
//  ignore pings, the kernel needs up to 8 s to detect that a known one is gone.
//***************************************************************************

int HomeCtl::dnsmasqAliveCheck()
{
   constexpr int checkInterval {tmeSecondsPerMinute};
   constexpr int checkDuration {10};                  // [s]
   constexpr size_t maxAddresses {1024};
   constexpr size_t sendAtOnce {64};

   DnsmasqAliveCheck& check {dnsmasqCheck};
   time_t now {time(0)};
   const uint16_t id {htons((uint16_t)getpid())};

   if (check.fd < 0)
   {
      if (now < check.nextAt)
         return done;

      check.nextAt = now + checkInterval;
      DnsmasqConfig config {readDnsmasqConfig()};

      if (config.ranges.empty())
         return done;

      std::set<uint32_t> addresses;                   // host byte order

      for (const auto& host : config.hosts)
      {
         if (!host.ip.empty())
            addresses.insert(ipValue(host.ip));
      }

      for (const auto& range : config.ranges)
      {
         if (range.to.empty())
            continue;

         uint32_t to {ipValue(range.to)};

         for (uint32_t address = ipValue(range.from); address <= to && addresses.size() < maxAddresses; address++)
            addresses.insert(address);
      }

      check.fd = socket(AF_INET, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_ICMP);

      if (check.fd < 0)
      {
         tell(eloAlways, "Error: DNSMASQ: Can't open the socket for the alive check, %s", strerror(errno));
         return fail;
      }

      check.addresses.assign(addresses.begin(), addresses.end());
      check.sent = 0;
      check.replies.clear();
      check.endsAt = now + checkDuration;
   }

   // send, some of them with each call

   for (size_t n = 0; n < sendAtOnce && check.sent < check.addresses.size(); n++, check.sent++)
   {
      icmphdr request {};
      request.type = ICMP_ECHO;
      request.un.echo.id = id;

      // checksum, all other fields are 0

      uint32_t sum {(uint32_t)htons(ICMP_ECHO << 8) + id};
      request.checksum = (uint16_t)~((sum & 0xffff) + (sum >> 16));

      sockaddr_in to {};
      to.sin_family = AF_INET;
      to.sin_addr.s_addr = htonl(check.addresses[check.sent]);

      if (sendto(check.fd, &request, sizeof(request), 0, (sockaddr*)&to, sizeof(to)) < 0 && (errno == EAGAIN || errno == ENOBUFS))
         break;                                       // go on with the next call
   }

   // receive

   unsigned char buffer[1500];
   sockaddr_in from {};
   socklen_t fromLen {sizeof(from)};
   ssize_t size {0};

   while ((size = recvfrom(check.fd, buffer, sizeof(buffer), 0, (sockaddr*)&from, &fromLen)) >= 0)
   {
      size_t ipHeader {size ? (size_t)(buffer[0] & 0x0f) * 4 : 0};
      icmphdr reply {};
      fromLen = sizeof(from);

      if ((size_t)size < ipHeader + sizeof(reply))
         continue;

      memcpy(&reply, buffer + ipHeader, sizeof(reply));

      if (reply.type == ICMP_ECHOREPLY && reply.un.echo.id == id)
         check.replies.insert(ntohl(from.sin_addr.s_addr));
   }

   if (now < check.endsAt)
      return done;

   close(check.fd);
   check.fd = na;

   // the result: IP -> MAC ("" if it answers from another network)

   std::map<std::string,std::string> arp {readArpTable()};
   dnsmasqAlive.clear();

   for (uint32_t address : check.addresses)
   {
      in_addr addr {htonl(address)};
      char ip[INET_ADDRSTRLEN] {};
      inet_ntop(AF_INET, &addr, ip, sizeof(ip));

      if (auto it {arp.find(ip)}; it != arp.end())
         dnsmasqAlive[ip] = it->second;
      else if (check.replies.contains(address))
         dnsmasqAlive[ip] = "";
   }

   for (const auto& [ip, mac] : dnsmasqAlive)
   {
      if (!mac.empty())
         dnsmasqStoreSeen(mac, ip, "", now);
   }

   presenceUpdate();

   return dnsmasqPush();
}

// to all admins on the page

int HomeCtl::dnsmasqPush()
{
   for (const auto& [wsi, cl] : wsClients)
   {
      if (cl.page == "dnsmasq" && cl.rights & urAdmin)
      {
         json_t* oJson {json_object()};
         dnsmasq2Json(oJson);
         pushOutMessage(oJson, "dnsmasq", (long)wsi);
      }
   }

   return done;
}

//***************************************************************************
// Presence Update
//  The state of the sensors 'PRES', called at the end of each alive check. The address is built of
//  the last 3 bytes of the (first) MAC, so it stays the same if the IP or the name is changed.
//  A sleeping phone doesn't answer each check - it is absent if not seen for 'presenceTimeout'
//  minutes, the time of the change is the one it was seen last.
//***************************************************************************

int HomeCtl::presenceUpdate()
{
   time_t now {time(0)};
   std::map<std::string,time_t> seen;              // by MAC

   tableDnsmasqHosts->clear();

   for (bool f = selectDnsmasqHosts->find(); f; f = selectDnsmasqHosts->fetch())
      seen[tableDnsmasqHosts->getStrValue("MAC")] = tableDnsmasqHosts->getTimeValue("LASTSEEN");

   selectDnsmasqHosts->freeResult();

   // the devices to be offered, an invalid expression is reported once and matches none

   static std::string reported;
   std::regex pattern;
   bool valid {true};

   try
   {
      pattern = std::regex(presenceDevices, std::regex::ECMAScript | std::regex::icase);
   }
   catch (const std::regex_error& e)
   {
      valid = false;

      if (reported != presenceDevices)
         tell(eloAlways, "Error: Presence: Invalid expression '%s' (%s), no device is offered", presenceDevices.c_str(), e.what());
   }

   reported = valid ? "" : presenceDevices;

   bool update {false};

   for (const auto& host : readDnsmasqConfig().hosts)
   {
      if (host.macs.empty() || host.name.empty() || host.ip.empty() || host.blocked)
         continue;

      if (!presenceDevices.empty() && (!valid || !std::regex_search(host.name, pattern)))
         continue;

      const std::string& mac {host.macs.front()};
      uint address {(uint)strtoul((mac.substr(9, 2) + mac.substr(12, 2) + mac.substr(15, 2)).c_str(), nullptr, 16)};

      addValueFact(address, "PRES", 1, host.name.c_str(), "", host.name.c_str());

      SensorData& sensor {sensors["PRES"][address]};

      if (sensor.type.empty())
         initSensorByFact("PRES", address);

      if (!sensor.active)
         continue;

      time_t lastSeen {0};

      for (const auto& m : host.macs)
      {
         if (auto it {seen.find(m)}; it != seen.end())
            lastSeen = std::max(lastSeen, it->second);
      }

      bool present {lastSeen && lastSeen >= now - presenceTimeout * tmeSecondsPerMinute};
      bool changed {sensor.setState(present, present || !lastSeen ? now : lastSeen)};

      sensor.touch(now);

      json_t* ojData {json_object()};
      sensor2Json(ojData, "PRES", address);
      sensorValue2Json(ojData, "PRES", address);

      char* tuple {};
      asprintf(&tuple, "%s:0x%02x", "PRES", address);
      jsonSensorList[tuple] = ojData;
      free(tuple);

      update = true;

      if (changed)
      {
         tell(eloAlways, "Presence: '%s' is %s", sensor.title.c_str(), present ? "present" : "absent");
         mqttHaPublish(sensor);
         mqttNodeRedPublishSensor(sensor);
         triggerProcess = true;
      }
   }

   if (update)
      pushDataUpdate("update", 0L);

   return done;
}

//***************************************************************************
// Perform Dnsmasq
//***************************************************************************

int HomeCtl::performDnsmasq(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "list")};

   if (action == "delete")
   {
      std::string error;

      if (dnsmasqDelete(obj, error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      replyResult(success, client, "Gerät gelöscht");
   }
   else if (action == "fix")
   {
      std::string error;

      if (dnsmasqFix(obj, error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      replyResult(success, client, "Feste Adresse gespeichert");
   }
   else if (action == "block")
   {
      std::string error;

      if (dnsmasqBlock(obj, error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      replyResult(success, client, getBoolFromJson(obj, "block") ? "Gerät gesperrt" : "Gerät freigegeben");
   }
   else if (action == "edit")
   {
      std::string error;

      if (dnsmasqEdit(obj, error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      replyResult(success, client, "Gerät gespeichert");
   }
   else if (action != "list")
      return replyResult(fail, client, "Unexpected action '%s'", action.c_str());

   dnsmasqTrackLeases(true);

   // check at once, the result is pushed at its end

   if (action == "list")
      dnsmasqCheck.nextAt = 0;

   json_t* oJson {json_object()};
   dnsmasq2Json(oJson);

   return pushOutMessage(oJson, "dnsmasq", client);
}

//***************************************************************************
// Delete Device
//***************************************************************************

int HomeCtl::dnsmasqDelete(json_t* obj, std::string& error)
{
   bool fixed {getBoolFromJson(obj, "fixed")};
   std::string name {getStringFromJson(obj, "name", "")};
   std::string ip {getStringFromJson(obj, "ip", "")};
   std::vector<std::string> macs;
   size_t index {0};
   json_t* jMac {};

   json_array_foreach(json_object_get(obj, "macs"), index, jMac)
   {
      std::string mac {json_is_string(jMac) ? json_string_value(jMac) : ""};

      if (!isMac(mac))
      {
         error = "Ungültige MAC '" + mac + "'";
         return fail;
      }

      macs.push_back(lower(mac));
   }

   DnsmasqConfig config {readDnsmasqConfig()};

   if (fixed)
   {
      // search it in the present configuration, the file may have been changed since the page was loaded

      auto it {std::find_if(config.hosts.begin(), config.hosts.end(), [&](const DnsmasqHost& host)
      {
         return host.macs == macs && host.name == name && host.ip == ip;
      })};

      if (it == config.hosts.end())
      {
         error = "Eintrag nicht gefunden, die Konfiguration wurde inzwischen geändert";
         return fail;
      }

      if (it->blocked)                // without its line it would get an address again
      {
         error = "Das Gerät ist gesperrt und muss vor dem Löschen freigegeben werden";
         return fail;
      }

      std::map<std::string,std::set<int>> lines;      // by file
      lines[it->file].insert(it->line);

      // its aliases, but not if there is another device with this name

      if (std::count_if(config.hosts.begin(), config.hosts.end(), [&](const DnsmasqHost& host)
                        { return lower(host.name) == lower(name); }) == 1)
      {
         for (const auto& alias : config.aliases)
         {
            if (isAliasOf(alias, name, config))
               lines[alias.file].insert(alias.line);
         }
      }

      for (const auto& [file, numbers] : lines)
      {
         if (removeLines(file, numbers, error) != success)
            return fail;

         tell(eloAlways, "DNSMASQ: Removed '%s' (%s), %zu line(s) of '%s'", name.c_str(), ip.c_str(), numbers.size(), file.c_str());
         dnsmasqRestartAt = time(0) + dnsmasqRestartDelay;
      }
   }
   else
   {
      // its record has the name of a blocked device

      if (std::any_of(config.hosts.begin(), config.hosts.end(), [&](const DnsmasqHost& host) { return host.blocked && host.macs == macs; }))
      {
         error = "Das Gerät ist gesperrt und muss vor dem Löschen freigegeben werden";
         return fail;
      }

      for (const auto& [aliveIp, mac] : dnsmasqAlive)
      {
         if (std::find(macs.begin(), macs.end(), mac) != macs.end())
         {
            error = "Das Gerät ist gerade im Netz (" + aliveIp + ") und kann nicht gelöscht werden";
            return fail;
         }
      }

      // with its lease it would come back at once

      for (const auto& lease : readDnsmasqLeases(config.leaseFile))
      {
         if (std::find(macs.begin(), macs.end(), lease.mac) != macs.end() && releaseLease(config, lease, error) != success)
            return fail;
      }
   }

   for (const auto& mac : macs)
      tableDnsmasqHosts->deleteWhere("mac = '%s'", mac.c_str());      // checked by isMac()

   return success;
}

//***************************************************************************
// Fix Device - a fixed address for a device of the dynamic range
//***************************************************************************

int HomeCtl::dnsmasqFix(json_t* obj, std::string& error)
{
   std::string mac {lower(getStringFromJson(obj, "mac", ""))};
   std::string name {trimmed(getStringFromJson(obj, "name", ""))};
   std::string ip {trimmed(getStringFromJson(obj, "ip", ""))};
   std::vector<std::string> aliases {stringsFromJson(obj, "aliases")};

   if (!isMac(mac))
   {
      error = "Ungültige MAC '" + mac + "'";
      return fail;
   }

   DnsmasqConfig config {readDnsmasqConfig()};

   for (const auto& host : config.hosts)
   {
      if (std::find(host.macs.begin(), host.macs.end(), mac) != host.macs.end())
      {
         error = host.blocked ? "Das Gerät ist gesperrt" : "Das Gerät hat bereits eine feste Adresse (" + host.name + ", " + host.ip + ")";
         return fail;
      }
   }

   if (checkNames(config, name, aliases, {}, error) != success)
      return fail;

   if (!isIp(ip))
   {
      error = "Ungültige IP '" + ip + "'";
      return fail;
   }

   if (!isUsableIp(config, ip, error))
      return fail;

   if (isUsedByOther(config, dnsmasqAlive, ip, {mac}))
   {
      error = "Die Adresse " + ip + " wird bereits von einem anderen Gerät benutzt";
      return fail;
   }

   // sorted by the IP into the file with the other ones

   std::string file {config.hosts.empty() ? defaultHostsFile : config.hosts.back().file};
   uint32_t lowerIp {0};
   int after {0};

   for (const auto& host : config.hosts)
   {
      if (host.file != file || host.ip.empty())
         continue;

      if (uint32_t value {ipValue(host.ip)}; value < ipValue(ip) && value >= lowerIp)
      {
         lowerIp = value;
         after = host.line;
      }
   }

   if (insertLine(file, after, "dhcp-host=" + mac + "," + name + "," + ip, error) != success)
      return fail;

   tell(eloAlways, "DNSMASQ: Added '%s' (%s, %s) to '%s'", name.c_str(), ip.c_str(), mac.c_str(), file.c_str());
   dnsmasqRestartAt = time(0) + dnsmasqRestartDelay;

   return storeAliases(config, "", name, aliases, error);
}

//***************************************************************************
// Edit Device - name, address and aliases of a device with a fixed address
//***************************************************************************

int HomeCtl::dnsmasqEdit(json_t* obj, std::string& error)
{
   std::string oldName {getStringFromJson(obj, "oldname", "")};
   std::string oldIp {getStringFromJson(obj, "oldip", "")};
   std::string name {trimmed(getStringFromJson(obj, "name", ""))};
   std::string ip {trimmed(getStringFromJson(obj, "ip", ""))};
   std::vector<std::string> aliases {stringsFromJson(obj, "aliases")};
   std::vector<std::string> macs {stringsFromJson(obj, "macs")};

   // search it in the present configuration, the file may have been changed since the page was loaded

   DnsmasqConfig config {readDnsmasqConfig()};

   auto it {std::find_if(config.hosts.begin(), config.hosts.end(), [&](const DnsmasqHost& host)
   {
      return host.macs == macs && host.name == oldName && host.ip == oldIp;
   })};

   if (it == config.hosts.end())
   {
      error = "Eintrag nicht gefunden, die Konfiguration wurde inzwischen geändert";
      return fail;
   }

   // its present names may be kept and exchanged

   std::vector<std::string> oldAliases {aliasesOf(config, oldName)};
   std::set<std::string> own {lower(shortName(oldName, config.domain))};

   for (const auto& alias : oldAliases)
      own.insert(lower(alias));

   if (checkNames(config, name, aliases, own, error) != success)
      return fail;

   if (!isIp(ip))
   {
      error = "Ungültige IP '" + ip + "'";
      return fail;
   }

   if (ip != oldIp)
   {
      if (!isUsableIp(config, ip, error))
         return fail;

      if (isUsedByOther(config, dnsmasqAlive, ip, macs))
      {
         error = "Die Adresse " + ip + " wird bereits von einem anderen Gerät benutzt";
         return fail;
      }
   }

   if (name != oldName || ip != oldIp)
   {
      // at its place, the comments of the file belong to the lines below

      if (changeFile(it->file, [&](std::vector<std::string>& lines)
      {
         if (it->line >= 1 && (size_t)it->line <= lines.size())
            lines[it->line-1] = changedHostLine(lines[it->line-1], *it, name, ip);
      }, error) != success)
         return fail;

      tell(eloAlways, "DNSMASQ: Changed '%s' (%s) to '%s' (%s) in '%s'", oldName.c_str(), oldIp.c_str(),
           name.c_str(), ip.c_str(), it->file.c_str());
      dnsmasqRestartAt = time(0) + dnsmasqRestartDelay;
   }

   if (name != oldName || aliases != oldAliases)
   {
      dnsmasqRestartAt = time(0) + dnsmasqRestartDelay;
      return storeAliases(config, oldName, name, aliases, error);
   }

   return success;
}

//***************************************************************************
// Block Device - dnsmasq ignores its requests
//   a device with a fixed address keeps its line, name and address are used again when it is released,
//   for the other ones a line is added, their names are stored in the table
//***************************************************************************

int HomeCtl::dnsmasqBlock(json_t* obj, std::string& error)
{
   bool block {getBoolFromJson(obj, "block")};
   std::string name {getStringFromJson(obj, "name", "")};
   std::vector<std::string> macs {stringsFromJson(obj, "macs")};

   if (macs.empty() || !std::all_of(macs.begin(), macs.end(), isMac))
   {
      error = "Ungültige MAC";
      return fail;
   }

   // the name was sent by the device, only harmless characters into the comment

   std::erase_if(name, [](unsigned char c) { return c >= 128 || (!isalnum(c) && c != '-' && c != '_' && c != '.'); });

   DnsmasqConfig config {readDnsmasqConfig()};
   std::string file;
   auto it {std::find_if(config.hosts.begin(), config.hosts.end(), [&](const DnsmasqHost& host) { return host.macs == macs; })};

   if (it != config.hosts.end())
   {
      file = it->file;

      if (it->blocked == block)
         return success;

      if (changeFile(file, [&](std::vector<std::string>& lines)
      {
         if (it->line < 1 || (size_t)it->line > lines.size())
            return;

         if (!block && it->name.empty() && it->ip.empty())
            lines.erase(lines.begin() + (it->line - 1));
         else
            lines[it->line-1] = blockedHostLine(lines[it->line-1], block);
      }, error) != success)
         return fail;
   }
   else if (block)
   {
      std::string line {"dhcp-host="};

      for (const auto& mac : macs)
         line += lower(mac) + ",";

      file = config.hosts.empty() ? defaultHostsFile : config.hosts.back().file;

      if (insertLine(file, 0, line + "ignore   # gesperrt" + (name.empty() ? "" : ": " + name), error) != success)
         return fail;
   }
   else
   {
      error = "Eintrag nicht gefunden, die Konfiguration wurde inzwischen geändert";
      return fail;
   }

   tell(eloAlways, "DNSMASQ: %s '%s' (%s) in '%s'", block ? "Blocked" : "Released", name.c_str(), macs.front().c_str(), file.c_str());
   dnsmasqRestartAt = time(0) + dnsmasqRestartDelay;

   return success;
}

//***************************************************************************
// Dnsmasq Service - alive check and the delayed restart after changes of the configuration
//***************************************************************************

int HomeCtl::dnsmasqService()
{
   dnsmasqAliveCheck();

   if (!dnsmasqRestartAt || time(0) < dnsmasqRestartAt)
      return done;

   dnsmasqRestartAt = 0;

   // never stop the running server for a configuration it can't start with

   std::string result {executeCommand("LC_ALL=C dnsmasq --test -C /etc/dnsmasq.conf"
                                      " --conf-dir=/etc/dnsmasq.d,.dpkg-dist,.dpkg-old,.dpkg-new 2>&1")};

   if (result.find("syntax check OK") == std::string::npos)
   {
      tell(eloAlways, "Error: DNSMASQ: Invalid configuration, restart skipped: '%s'", result.c_str());
      return fail;
   }

   SysCtl ctl;

   if (ctl.unitAction("Restart", "dnsmasq.service") != success)
   {
      tell(eloAlways, "Error: DNSMASQ: Restart of dnsmasq.service failed");
      return fail;
   }

   tell(eloAlways, "DNSMASQ: Restarted dnsmasq.service to take over the changed configuration");

   return success;
}

//***************************************************************************
// Dnsmasq 2 Json
//***************************************************************************

int HomeCtl::dnsmasq2Json(json_t* obj)
{
   struct Seen
   {
      time_t at {0};
      std::string ip;
      std::string name;
   };

   time_t now {time(0)};
   time_t since {now};
   DnsmasqConfig config {readDnsmasqConfig()};
   std::map<std::string,Seen> seen;                // by MAC
   std::map<std::string,DnsmasqLease> leases;      // by MAC

   for (const auto& lease : readDnsmasqLeases(config.leaseFile))
   {
      if (!lease.expires || lease.expires > now)
         leases[lease.mac] = lease;
   }

   tableDnsmasqHosts->clear();

   for (bool f = selectDnsmasqHosts->find(); f; f = selectDnsmasqHosts->fetch())
   {
      Seen entry;
      entry.at = tableDnsmasqHosts->getTimeValue("LASTSEEN");
      entry.ip = tableDnsmasqHosts->getStrValue("IP");
      entry.name = tableDnsmasqHosts->getStrValue("NAME");
      since = std::min({since, entry.at, (time_t)tableDnsmasqHosts->getIntValue("INSSP")});
      seen[tableDnsmasqHosts->getStrValue("MAC")] = entry;
   }

   selectDnsmasqHosts->freeResult();

   json_object_set_new(obj, "now", json_integer(now));
   json_object_set_new(obj, "since", json_integer(since));
   json_object_set_new(obj, "state", json_string(dnsmasqUnitProperty("ActiveState").c_str()));

   json_t* oRanges {json_array()};
   json_object_set_new(obj, "ranges", oRanges);

   for (const auto& range : config.ranges)
   {
      json_t* oRange {json_object()};
      json_array_append_new(oRanges, oRange);
      json_object_set_new(oRange, "from", json_string(range.from.c_str()));
      json_object_set_new(oRange, "to", json_string(range.to.c_str()));
      json_object_set_new(oRange, "leasetime", json_integer(range.leaseTime));
   }

   json_t* oFree {json_array()};
   json_object_set_new(obj, "free", oFree);

   for (const auto& ip : freeAddresses(config, dnsmasqAlive, dnsmasqFixedRange))
      json_array_append_new(oFree, json_string(ip.c_str()));

   json_t* oDevices {json_array()};
   json_object_set_new(obj, "devices", oDevices);

   auto addDevice = [&](bool fixed, bool blocked, const std::vector<std::string>& macs, const std::string& name, const std::string& ip,
                        const std::string& file, int line)
   {
      const DnsmasqLease* lease {};
      time_t lastSeen {0};
      std::string onlineIp;
      std::string otherMac;

      for (const auto& mac : macs)
      {
         if (auto it {leases.find(mac)}; it != leases.end())
            lease = &it->second;

         if (auto it {seen.find(mac)}; it != seen.end())
            lastSeen = std::max(lastSeen, it->second.at);
      }

      for (const auto& [aliveIp, mac] : dnsmasqAlive)
      {
         if (std::find(macs.begin(), macs.end(), mac) != macs.end() || (mac.empty() && aliveIp == ip))
         {
            if (onlineIp.empty() || aliveIp == ip)
               onlineIp = aliveIp;
         }
         else if (fixed && aliveIp == ip)
            otherMac = mac;
      }

      json_t* oDevice {json_object()};
      json_array_append_new(oDevices, oDevice);

      json_t* oMacs {json_array()};
      json_object_set_new(oDevice, "macs", oMacs);

      for (const auto& mac : macs)
         json_array_append_new(oMacs, json_string(mac.c_str()));

      json_object_set_new(oDevice, "fixed", json_boolean(fixed));
      json_object_set_new(oDevice, "blocked", json_boolean(blocked));
      json_object_set_new(oDevice, "name", json_string(name.c_str()));
      json_object_set_new(oDevice, "ip", json_string(ip.c_str()));

      json_t* oAliases {json_array()};
      json_object_set_new(oDevice, "aliases", oAliases);

      for (const auto& alias : aliasesOf(config, name))
         json_array_append_new(oAliases, json_string(alias.c_str()));

      json_object_set_new(oDevice, "leaseip", json_string(lease ? lease->ip.c_str() : ""));
      json_object_set_new(oDevice, "active", json_boolean(lease != nullptr));
      json_object_set_new(oDevice, "online", json_boolean(!onlineIp.empty()));
      json_object_set_new(oDevice, "onlineip", json_string(onlineIp.c_str()));
      json_object_set_new(oDevice, "othermac", json_string(otherMac.c_str()));
      json_object_set_new(oDevice, "expires", json_integer(lease ? lease->expires : 0));
      json_object_set_new(oDevice, "lastseen", json_integer(lastSeen));
      json_object_set_new(oDevice, "file", json_string(file.c_str()));
      json_object_set_new(oDevice, "line", json_integer(line));
   };

   std::set<std::string> fixedMacs;

   for (const auto& host : config.hosts)
   {
      fixedMacs.insert(host.macs.begin(), host.macs.end());

      // a blocked device without an address is one of the dynamic range, show its last name and address

      bool dynamic {host.blocked && host.ip.empty()};
      Seen last;

      if (auto it {host.macs.empty() ? seen.end() : seen.find(host.macs.front())}; dynamic && it != seen.end())
         last = it->second;

      addDevice(!dynamic, host.blocked, host.macs, host.name.empty() ? last.name : host.name,
                dynamic ? last.ip : host.ip, host.file, host.line);
   }

   // the other ones, with an address of the dynamic range (all leases and answering devices are stored)

   for (const auto& [mac, entry] : seen)
   {
      if (!fixedMacs.contains(mac))
         addDevice(false, false, { mac }, entry.name, entry.ip, "", 0);
   }

   return done;
}
