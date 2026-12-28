/*
 *  timezone.c
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  Time zone of the GPS position (config 'gpsTimezone')
 *
 *  On travel the time control, the light rules and the sun times use the time zone
 *  of the position, all other times (samples, log) stay in the one of the system: the
 *  database stores local times, they must not jump on a border. The tours and their
 *  events store the name of the zone additionally, to be shown in the local time.
 *
 *  The zone is looked up offline in the borders of 'timezones.dat' (Europe, accurate to
 *  ~100 m, countries with the same time are merged). The file isn't delivered: if
 *  it is missing (option on, GPS position known) it is built by homectld-update-timezones.py
 *  in /var/cache/homectld as soon as there is internet, 'Zeitzonen aktualisieren' of the setup
 *  page builds a new one. Outside of Europe and without GPS the last known zone stays, also
 *  over a restart.
 *
 *  Needs the time zone support of C++20 (GCC >= 14), else the zone of the system is used.
 */

#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <thread>

#include "daemon.h"

#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
#  define HAVE_TZDB
#endif

static constexpr const char* zoneFile {"/var/cache/homectld/timezones.dat"};
static constexpr double zoneMinDistance {1000.0};      // [m] moved for a new lookup
static constexpr time_t zoneFileRetryInterval {30 * tmeSecondsPerMinute};   // file missing: next try (no internet)

#ifdef HAVE_TZDB

static const std::chrono::time_zone* travelZone {nullptr};            // null: the zone of the system

static const std::chrono::time_zone* zoneByName(const std::string& name)
{
   try
   {
      return name.empty() ? nullptr : std::chrono::locate_zone(name);
   }
   catch (const std::exception& e)
   {
      tell(eloAlways, "Error: Time zone '%s' not available (%s)", name.c_str(), e.what());
   }

   return nullptr;
}

#endif

//***************************************************************************
// Local Time Functions
//   like localtime_r(), midnightOf(), l2hhmm() and l2pTime() but in the zone of the position
//***************************************************************************

void HomeCtl::zoneLocaltime(time_t t, struct tm& tm)
{
#ifdef HAVE_TZDB
   if (travelZone)
   {
      auto info {travelZone->get_info(std::chrono::sys_seconds{std::chrono::seconds{t}})};
      time_t local {t + (time_t)info.offset.count()};

      gmtime_r(&local, &tm);
      tm.tm_isdst = info.save.count() != 0;
      return;
   }
#endif

   localtime_r(&t, &tm);
}

time_t HomeCtl::zoneTimeOf(time_t day, uint hhmm)
{
   struct tm tm {};
   zoneLocaltime(day, tm);

   tm.tm_hour = hhmm / 100;
   tm.tm_min = hhmm % 100;
   tm.tm_sec = 0;

#ifdef HAVE_TZDB
   if (travelZone)
   {
      std::chrono::local_seconds local {std::chrono::seconds{timegm(&tm)}};
      return travelZone->to_sys(local, std::chrono::choose::earliest).time_since_epoch().count();
   }
#endif

   tm.tm_isdst = -1;

   return mktime(&tm);
}

time_t HomeCtl::zoneMidnightOf(time_t t)
{
   return zoneTimeOf(t, 0);
}

int HomeCtl::zoneHhmm(time_t t)
{
   struct tm tm {};
   zoneLocaltime(t, tm);

   return tm.tm_hour * 100 + tm.tm_min;
}

std::string HomeCtl::zoneHhmmText(time_t t)
{
   int hhmm {zoneHhmm(t)};
   char txt[20] {};

   snprintf(txt, sizeof(txt), "%02d:%02d", hhmm / 100, hhmm % 100);

   return txt;
}

//***************************************************************************
// Zone Name (of the position, empty: zone of the system)
//***************************************************************************

std::string HomeCtl::zoneName()
{
#ifdef HAVE_TZDB
   if (travelZone)
      return std::string(travelZone->name());
#endif

   return "";
}

//***************************************************************************
// Zone Set
//   an empty name switches back to the zone of the system, returns true if changed
//***************************************************************************

bool HomeCtl::zoneSet(const std::string& name)
{
#ifdef HAVE_TZDB
   const std::chrono::time_zone* zone {zoneByName(name)};

   if (zone == travelZone || (!name.empty() && !zone))      // unchanged or unknown
      return false;

   auto offsetOf = [](time_t t) {
      struct tm tm {};
      zoneLocaltime(t, tm);
      return (long)(timegm(&tm) - t);
   };

   time_t now {time(0)};
   long offset {offsetOf(now)};

   travelZone = zone;

   // clock put forward: the fixed times in between would be skipped, the next check looks back this far

   actorTimesShift = std::max(0L, actorTimesShift + offsetOf(now) - offset);

   tell(eloAlways, "Time zone: Using %s for time control and sun times, local time is %s",
        name.empty() ? "the one of the system" : name.c_str(), zoneHhmmText(now).c_str());

   return true;
#else
   if (!name.empty())
      tell(eloAlways, "Warning: Time zone '%s' ignored, built without time zone support (needs GCC 14)", name.c_str());

   return false;
#endif
}

//***************************************************************************
// Zone Borders
//   the format is described in scripts/homectld-update-timezones.py
//***************************************************************************

bool HomeCtl::ZoneBorders::load(const std::string& file)
{
   constexpr uint32_t maxCount {5000000};

   std::ifstream in(file, std::ios::binary);

   auto read = [&in](void* p, size_t size) { return (bool)in.read((char*)p, size); };

   char magic[8] {};
   char text[41] {};
   uint32_t count {0};

   *this = {};

   if (!read(magic, sizeof(magic)) || memcmp(magic, "HCTZ0001", sizeof(magic)) != 0 || !read(text, 16))
      return false;

   std::string tag {text};

   if (!read(&west, 4) || !read(&south, 4) || !read(&east, 4) || !read(&north, 4) || !read(&count, 4) || count > 1000)
      return false;

   for (uint32_t i = 0; i < count; i++)
   {
      if (!read(text, 40))
         return false;

      names.push_back(text);
   }

   if (!read(&count, 4) || count > maxCount)
      return false;

   for (uint32_t i = 0; i < count; i++)
   {
      Ring ring;
      uint32_t points {0};

      if (!read(&ring.zone, 4) || !read(&points, 4) || ring.zone >= names.size() || points < 3 || points > maxCount)
         return false;

      ring.points.resize(points);

      if (!read(ring.points.data(), points * sizeof(Point)))
         return false;

      ring.min = ring.max = ring.points[0];

      for (const auto& p : ring.points)
      {
         ring.min = { std::min(ring.min.lon, p.lon), std::min(ring.min.lat, p.lat) };
         ring.max = { std::max(ring.max.lon, p.lon), std::max(ring.max.lat, p.lat) };
      }

      rings.push_back(std::move(ring));
   }

   release = tag;        // set: the file is complete

   return true;
}

// even-odd rule over all rings of a zone (outer ones and holes), empty if in none of them

std::string HomeCtl::ZoneBorders::zoneAt(const GpsCoordinate& pos) const
{
   double x {pos.longitude * 100000.0};
   double y {pos.latitude * 100000.0};

   std::vector<bool> inside(names.size(), false);

   for (const auto& ring : rings)
   {
      if (x < ring.min.lon || x > ring.max.lon || y < ring.min.lat || y > ring.max.lat)
         continue;

      Point p {ring.points.back()};

      for (const auto& q : ring.points)
      {
         if ((q.lat > y) != (p.lat > y) && x < ((double)p.lon - q.lon) * (y - q.lat) / ((double)p.lat - q.lat) + q.lon)
            inside[ring.zone] = !inside[ring.zone];

         p = q;
      }
   }

   for (size_t i = 0; i < names.size(); i++)
      if (inside[i])
         return names[i];

   return "";
}

//***************************************************************************
// Zone Load
//***************************************************************************

void HomeCtl::zoneLoad()
{
   if (zoneBorders.load(zoneFile))
      tell(eloInfo, "Time zone: Loaded the borders of release %s from '%s'", zoneBorders.release.c_str(), zoneFile);
   else
      tell(eloAlways, "Info: Time zone: No (valid) borders in '%s', loading them as soon as a GPS position is known", zoneFile);

   zonePosition = {};       // look up again
}

//***************************************************************************
// Zone Update File
//   button 'Zeitzonen aktualisieren' or file missing (client 0), the script runs in a thread (download of ~25 MB), the
//   result is reported by zoneCheckUpdateFile() called by the main loop
//***************************************************************************

int HomeCtl::zoneUpdateFile(long client)
{
   if (zoneFileUpdate.active)
      return replyResult(fail, client, "Die Aktualisierung der Zeitzonen läuft bereits");

   zoneFileUpdate.active = true;
   zoneFileUpdate.done = false;
   zoneFileUpdate.client = client;

   try
   {
      std::thread([this]() {
         zoneFileUpdate.result = executeCommand("timeout 850 homectld-update-timezones.py %s 2>&1", zoneFile);
         zoneFileUpdate.done = true;
      }).detach();
   }
   catch (const std::system_error& e)
   {
      zoneFileUpdate.active = false;
      return replyResult(fail, client, "Die Aktualisierung konnte nicht gestartet werden");
   }

   return success;
}

void HomeCtl::zoneCheckUpdateFile()
{
   if (!zoneFileUpdate.done)
      return;

   std::string result {zoneFileUpdate.result};

   zoneFileUpdate.done = false;
   zoneFileUpdate.active = false;

   while (!result.empty() && isspace((unsigned char)result.back()))
      result.pop_back();

   if (!result.starts_with("ok "))
   {
      tell(eloAlways, "Error: Time zone: Loading the borders failed: %s", result.empty() ? "timeout" : result.c_str());
      replyResult(fail, zoneFileUpdate.client, "Aktualisierung der Zeitzonen fehlgeschlagen: %s", result.empty() ? "Zeitüberschreitung" : result.c_str());
      return;
   }

   tell(eloAlways, "Time zone: Got the borders of release %s", result.c_str() + 3);

   if (gpsTimezone)
      zoneLoad();

   replyResult(success, zoneFileUpdate.client, "Zeitzonen aktualisiert, Stand %s", result.c_str() + 3);
}

//***************************************************************************
// Zone Store / Zone 2 Json
//   the tours and their events keep the zone of the place, the WEBIF shows them in this local time
//***************************************************************************

void HomeCtl::zoneStore(cDbTable* table, const char* field)
{
   std::string name {zoneName()};

   if (!name.empty())
      table->setValue(field, name.c_str());
}

json_t* HomeCtl::zone2Json(cDbTable* table, const char* field)
{
   const char* name {table->getStrValue(field)};

   return isEmpty(name) ? json_null() : json_string(name);
}

//***************************************************************************
// Zone Configure (after reading the configuration, the last known zone until the first lookup)
//***************************************************************************

void HomeCtl::zoneConfigure(bool initial)
{
   bool wasEnabled {gpsTimezone};
   std::string name;

   getConfigItem("gpsTimezone", gpsTimezone, false);

   if (!initial && gpsTimezone == wasEnabled)
      return;

   if (gpsTimezone)
   {
      getConfigItem("gpsTimezoneName", name, "");
      zoneLoad();
   }
   else
      zoneBorders = {};

   zoneSet(name);

   if (initial)
      actorTimesShift = 0;         // the time control catches up by itself after the start
}

//***************************************************************************
// Zone Update (called by the main loop)
//***************************************************************************

void HomeCtl::zoneUpdate()
{
   GpsCoordinate pos;

   if (!gpsTimezone || !gpsPosition(pos))
      return;

   if (zoneBorders.release.empty())       // file missing, zoneCheckUpdateFile() loads it
   {
      if (!zoneFileUpdate.active && time(0) >= zoneFileRetryAt)
      {
         zoneFileRetryAt = time(0) + zoneFileRetryInterval;
         zoneUpdateFile(0);
      }

      return;
   }

   if ((zonePosition.latitude || zonePosition.longitude) && gpsDistance(pos, zonePosition) < zoneMinDistance)
      return;

   zonePosition = pos;

   std::string name {zoneBorders.zoneAt(pos)};

   if (name.empty())
   {
      tell(eloDetail, "Time zone: No zone known for %.4f/%.4f, keeping '%s'", pos.latitude, pos.longitude, zoneName().c_str());
      return;
   }

   if (zoneSet(name))
   {
      setConfigItem("gpsTimezoneName", name.c_str());
      sunUpdate(true);
   }
}
