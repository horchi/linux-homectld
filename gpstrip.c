/*
 *  gpstrip.c
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  GPS trips - a journey over days or weeks
 *
 *  A trip brackets several tours and the events between them (fuel stops and costs entered
 *  outside of a tour) by its time range: a tour belongs to the trip if it starts within START -
 *  STOP, a standalone event (TOURID 0) if its time lies within. The trip is started and stopped
 *  in the WEBIF (Map -> Reisen), it can also be created afterwards (start / end in the past),
 *  its range can be corrected later. Trips do not overlap, only one is active at a time.
 *  Without an active trip tours and standalone fuel stops are recorded as before.
 *
 *  The trip itself records nothing, it is evaluated on request: tours with their GPS distance,
 *  driving time, costs; all costs and fuel stops of the trip (tours and standalone) in time
 *  order and the totals - costs by kind, liters, the fuel consumption from full tank to full tank
 *  by the odometer readings (the chain starts at the last full tank before the trip, without one
 *  at the odometer of the trip start) and the odometer distance (of the trip, else of its first
 *  and last tour).
 */

#include <climits>
#include <algorithm>
#include <set>
#include <vector>
#include <jansson.h>

#include "lib/json.h"
#include "daemon.h"

//***************************************************************************
// Init - the trip which is active (no stop time)
//***************************************************************************

int HomeCtl::gpsTripInit()
{
   gpsTrip = GpsTrip();
   tableGpsTrips->clear();

   for (bool f = selectGpsTrips->find(); f; f = selectGpsTrips->fetch())
   {
      if (!tableGpsTrips->getValue("STOP")->isNull() || gpsTrip.id)
         continue;                 // newest first, only one trip can be active

      gpsTrip.id = tableGpsTrips->getIntValue("ID");
      gpsTrip.name = tableGpsTrips->getStrValue("NAME");
      gpsTrip.start = tableGpsTrips->getTimeValue("START");
   }

   selectGpsTrips->freeResult();

   if (gpsTrip.id)
      tell(eloAlways, "GPS: Trip %ld '%s' is active (since %s)", gpsTrip.id, gpsTrip.name.c_str(), l2pTime(gpsTrip.start).c_str());

   return success;
}

//***************************************************************************
// Trip At / Overlaps
//***************************************************************************

// the trip whose range covers 't' (the active one up to the future), 0 -> none

long HomeCtl::gpsTripAt(time_t t, time_t* start, time_t* stop)
{
   long id {0};

   tableGpsTrips->clear();

   for (bool f = selectGpsTrips->find(); f && !id; f = selectGpsTrips->fetch())
   {
      time_t from {tableGpsTrips->getTimeValue("START")};
      time_t to {tableGpsTrips->getValue("STOP")->isNull() ? LONG_MAX : tableGpsTrips->getTimeValue("STOP")};

      if (t < from || t > to)
         continue;

      id = tableGpsTrips->getIntValue("ID");

      if (start) *start = from;
      if (stop) *stop = to;
   }

   selectGpsTrips->freeResult();

   return id;
}

// does the range 'start' - 'stop' overlap another trip than 'id'

bool HomeCtl::gpsTripOverlaps(long id, time_t start, time_t stop)
{
   bool overlaps {false};

   tableGpsTrips->clear();

   for (bool f = selectGpsTrips->find(); f && !overlaps; f = selectGpsTrips->fetch())
   {
      if (tableGpsTrips->getIntValue("ID") == id)
         continue;

      time_t from {tableGpsTrips->getTimeValue("START")};
      time_t to {tableGpsTrips->getValue("STOP")->isNull() ? LONG_MAX : tableGpsTrips->getTimeValue("STOP")};

      overlaps = from < stop && to > start;
   }

   selectGpsTrips->freeResult();

   return overlaps;
}

//***************************************************************************
// Start / Stop / Update / Delete
//***************************************************************************

// start 0 -> now; a tour active at the start belongs to the trip (the start moves to its begin)

int HomeCtl::gpsTripStart(const char* name, time_t start, long odometer, std::string* error)
{
   if (gpsTrip.id)
   {
      if (error) *error = "Es ist bereits eine Reise aktiv";
      return fail;
   }

   time_t now {time(0)};

   if (start <= 0 || start > now)
      start = now;

   if (gpsTour.id && gpsTour.start < start)
      start = gpsTour.start;

   if (gpsTripOverlaps(0, start, LONG_MAX))
   {
      if (error) *error = "Der Beginn liegt in einer anderen Reise";
      return fail;
   }

   std::string tripName {isEmpty(name) ? "Reise " + l2pTime(start, "%d.%m.%Y") : name};

   if (tripName.length() > 100)
      tripName.resize(100);

   tableGpsTrips->clear();
   tableGpsTrips->setValue("NAME", tripName.c_str());
   tableGpsTrips->setValue("START", (long)start);
   tableGpsTrips->setValue("ODOMETER", odometer > 0 ? odometer : 0L);
   tableGpsTrips->setValue("ODOMETEREND", 0L);
   tableGpsTrips->store();

   gpsTrip = GpsTrip();
   gpsTrip.id = tableGpsTrips->getLastInsertId();
   gpsTrip.name = tripName;
   gpsTrip.start = start;
   tableGpsTrips->reset();

   tell(eloAlways, "GPS: Started trip %ld '%s' at %s", gpsTrip.id, gpsTrip.name.c_str(), l2pTime(start).c_str());
   gpsTripPushState();

   return success;
}

// stopAt 0 -> now

int HomeCtl::gpsTripStop(time_t stopAt, long odometer, std::string* error)
{
   if (!gpsTrip.id)
   {
      if (error) *error = "Keine Reise aktiv";
      return fail;
   }

   time_t now {time(0)};

   if (stopAt <= 0 || stopAt > now)
      stopAt = now;

   if (stopAt <= gpsTrip.start)
   {
      if (error) *error = "Das Ende muss nach dem Beginn der Reise liegen";
      return fail;
   }

   tableGpsTrips->clear();
   tableGpsTrips->setValue("ID", gpsTrip.id);

   if (tableGpsTrips->find())
   {
      tableGpsTrips->setValue("STOP", (long)stopAt);

      if (odometer > 0)
         tableGpsTrips->setValue("ODOMETEREND", odometer);

      tableGpsTrips->store();
   }

   tableGpsTrips->reset();

   tell(eloAlways, "GPS: Stopped trip %ld '%s' at %s", gpsTrip.id, gpsTrip.name.c_str(), l2pTime(stopAt).c_str());

   gpsTrip = GpsTrip();
   gpsTripPushState();

   return success;
}

// { "id", "name", "start", "stop", "odometer", "odometerend", "comment" } - all but the id optional,
//   the stop only of a finished trip

int HomeCtl::gpsTripUpdate(json_t* obj, std::string& error)
{
   long id {getLongFromJson(obj, "id", 0)};

   tableGpsTrips->clear();
   tableGpsTrips->setValue("ID", id);

   if (!tableGpsTrips->find())
   {
      tableGpsTrips->reset();
      error = "Reise nicht gefunden";
      return fail;
   }

   time_t now {time(0)};
   bool active {tableGpsTrips->getValue("STOP")->isNull() != 0};
   time_t start {tableGpsTrips->getTimeValue("START")};
   time_t stop {active ? LONG_MAX : tableGpsTrips->getTimeValue("STOP")};

   if (json_object_get(obj, "start"))
      start = getLongFromJson(obj, "start", start);

   if (json_object_get(obj, "stop") && !active)
      stop = getLongFromJson(obj, "stop", stop);

   std::string reason;

   if (start <= 0 || start > now)
      reason = "Der Beginn liegt in der Zukunft";
   else if (!active && stop > now)
      reason = "Das Ende liegt in der Zukunft";
   else if (stop <= start)
      reason = "Das Ende muss nach dem Beginn liegen";
   else if (active && gpsTour.id && gpsTour.start < start)
      reason = "Die aktive Tour beginnt vor der Reise";

   if (reason.empty())
   {
      tableGpsTrips->reset();         // gpsTripOverlaps() iterates the same table

      if (gpsTripOverlaps(id, start, stop))
         reason = "Der Zeitraum überschneidet sich mit einer anderen Reise";

      tableGpsTrips->clear();
      tableGpsTrips->setValue("ID", id);
      tableGpsTrips->find();
   }

   if (!reason.empty())
   {
      tableGpsTrips->reset();
      error = reason;
      return fail;
   }

   std::string name {getStringFromJson(obj, "name", "")};

   if (!name.empty())
   {
      if (name.length() > 100)
         name.resize(100);

      tableGpsTrips->setValue("NAME", name.c_str());
   }

   tableGpsTrips->setValue("START", (long)start);

   if (!active)
      tableGpsTrips->setValue("STOP", (long)stop);

   if (json_object_get(obj, "odometer"))
      tableGpsTrips->setValue("ODOMETER", getLongFromJson(obj, "odometer", 0));

   if (json_object_get(obj, "odometerend"))
      tableGpsTrips->setValue("ODOMETEREND", getLongFromJson(obj, "odometerend", 0));

   if (json_object_get(obj, "comment"))
      tableGpsTrips->setValue("COMMENT", getStringFromJson(obj, "comment", ""));

   tableGpsTrips->store();

   if (id == gpsTrip.id)
   {
      gpsTrip.name = tableGpsTrips->getStrValue("NAME");
      gpsTrip.start = start;
   }

   tableGpsTrips->reset();
   gpsTripPushState();

   return success;
}

// the tours and the fuel stops stay, the other standalone events of the trip (costs between the
//  tours, only possible within a trip) are deleted with it

int HomeCtl::gpsTripDelete(long id)
{
   if (id == gpsTrip.id)
   {
      tell(eloAlways, "GPS: Can't delete the active trip, stop it first");
      return fail;
   }

   tableGpsTrips->clear();
   tableGpsTrips->setValue("ID", id);

   if (!tableGpsTrips->find())
   {
      tableGpsTrips->reset();
      return fail;
   }

   time_t start {tableGpsTrips->getTimeValue("START")};
   time_t stop {tableGpsTrips->getTimeValue("STOP")};
   std::string name {tableGpsTrips->getStrValue("NAME")};
   tableGpsTrips->reset();

   tableGpsTourEvents->deleteWhere("tourid = 0 and type <> 'fuel' and time >= from_unixtime(%ld) and time <= from_unixtime(%ld)",
                                   (long)start, (long)stop);
   tableGpsTrips->deleteWhere("%s = %ld", tableGpsTrips->getField("ID")->getQuotedDbName(), id);

   tell(eloAlways, "GPS: Deleted trip %ld '%s'", id, name.c_str());
   gpsTripPushState();

   return success;
}

//***************************************************************************
// To JSON
//***************************************************************************

int HomeCtl::gpsTrips2Json(json_t* obj)
{
   if (gpsTrip.id)
   {
      json_t* oActive {json_object()};

      json_object_set_new(oActive, "id", json_integer(gpsTrip.id));
      json_object_set_new(oActive, "name", json_string(gpsTrip.name.c_str()));
      json_object_set_new(oActive, "start", json_integer(gpsTrip.start));
      json_object_set_new(obj, "active", oActive);
   }
   else
   {
      json_object_set_new(obj, "active", json_null());
   }

   json_t* oTrips {json_array()};
   tableGpsTrips->clear();

   for (bool f = selectGpsTrips->find(); f; f = selectGpsTrips->fetch())
   {
      json_t* oTrip {json_object()};

      json_object_set_new(oTrip, "id", json_integer(tableGpsTrips->getIntValue("ID")));
      json_object_set_new(oTrip, "name", json_string(tableGpsTrips->getStrValue("NAME")));
      json_object_set_new(oTrip, "start", json_integer(tableGpsTrips->getTimeValue("START")));
      json_object_set_new(oTrip, "stop", tableGpsTrips->getValue("STOP")->isNull() ? json_null() : json_integer(tableGpsTrips->getTimeValue("STOP")));
      json_object_set_new(oTrip, "odometer", json_integer(tableGpsTrips->getIntValue("ODOMETER")));
      json_object_set_new(oTrip, "odometerend", json_integer(tableGpsTrips->getIntValue("ODOMETEREND")));
      json_object_set_new(oTrip, "comment", json_string(tableGpsTrips->getStrValue("COMMENT")));
      json_array_append_new(oTrips, oTrip);
   }

   selectGpsTrips->freeResult();
   json_object_set_new(obj, "trips", oTrips);

   return success;
}

// the details of a trip: 'tours' (in time order, with their totals), 'costs' (all fuel stops and
//  the events with a price of the tours and standalone, in time order) and 'totals'

int HomeCtl::gpsTrip2Json(json_t* obj, long id)
{
   tableGpsTrips->clear();
   tableGpsTrips->setValue("ID", id);

   if (!tableGpsTrips->find())
   {
      tableGpsTrips->reset();
      return fail;
   }

   time_t now {time(0)};
   bool active {tableGpsTrips->getValue("STOP")->isNull() != 0};
   time_t tripStart {tableGpsTrips->getTimeValue("START")};
   time_t tripStop {active ? now : tableGpsTrips->getTimeValue("STOP")};
   long odometerStart {tableGpsTrips->getIntValue("ODOMETER")};
   long odometerEnd {tableGpsTrips->getIntValue("ODOMETEREND")};

   json_object_set_new(obj, "id", json_integer(id));
   json_object_set_new(obj, "name", json_string(tableGpsTrips->getStrValue("NAME")));
   json_object_set_new(obj, "start", json_integer(tripStart));
   json_object_set_new(obj, "stop", active ? json_null() : json_integer(tripStop));
   json_object_set_new(obj, "odometer", json_integer(odometerStart));
   json_object_set_new(obj, "odometerend", json_integer(odometerEnd));
   json_object_set_new(obj, "comment", json_string(tableGpsTrips->getStrValue("COMMENT")));
   tableGpsTrips->reset();

   auto inRange = [&](time_t t) { return t >= tripStart && (active || t <= tripStop); };

   // the tours starting within the trip

   struct Tour
   {
      long id;
      std::string name;
      time_t start;
      time_t stop;
      bool active;
      double distance;
      long pauseTime;
      long points;
      long odometer;
      long odometerEnd;
      std::string tz;               // time zone at the start, empty if not known
   };

   std::vector<Tour> tours;

   tableGpsTours->clear();

   for (bool f = selectGpsTours->find(); f; f = selectGpsTours->fetch())
   {
      time_t start {tableGpsTours->getTimeValue("START")};

      if (!inRange(start))
         continue;

      long tourId {tableGpsTours->getIntValue("ID")};
      bool isActive {tourId == gpsTour.id};

      tours.push_back({ tourId, tableGpsTours->getStrValue("NAME"), start,
                        tableGpsTours->getValue("STOP")->isNull() ? now : tableGpsTours->getTimeValue("STOP"), isActive,
                        isActive ? gpsTour.distance : tableGpsTours->getFloatValue("DISTANCE"),
                        isActive ? gpsTour.pauseTime + (gpsTour.paused ? now - gpsTour.pausedAt : 0) : tableGpsTours->getIntValue("PAUSETIME"),
                        isActive ? gpsTour.points : tableGpsTours->getIntValue("POINTS"),
                        tableGpsTours->getIntValue("ODOMETER"), tableGpsTours->getIntValue("ODOMETEREND"),
                        tableGpsTours->getStrValue("TZ") });
   }

   selectGpsTours->freeResult();
   std::reverse(tours.begin(), tours.end());     // oldest first

   double fuelCosts {0.0};
   double tollCosts {0.0};
   double nightCosts {0.0};
   double campingCosts {0.0};
   double ferryCosts {0.0};
   double otherCosts {0.0};
   double liters {0.0};
   double distance {0.0};          // [m] GPS, driven (without the ferries)
   double ferryDistance {0.0};     // [m]
   long driveTime {0};             // [s]
   long ferryTime {0};
   long pauseTime {0};
   int fuelStops {0};
   int ferries {0};
   int nights {0};
   bool tripOdometerEnd {odometerEnd > 0};   // else the one of the last tour
   std::set<long> tourIds;
   std::vector<json_t*> costs;

   json_t* oTours {json_array()};

   for (const auto& tour : tours)
   {
      json_t* oEvents {json_object()};
      gpsTourEvents2Json(oEvents, tour.id, tour.odometer, tour.odometerEnd);

      json_t* oTotals {json_object_get(oEvents, "totals")};
      double tourFerryDistance {getDoubleFromJson(oTotals, "ferryDistance", 0.0)};
      long tourFerryTime {getLongFromJson(oTotals, "ferryTime", 0)};
      long tourDriveTime {std::max(0L, (long)(tour.stop - tour.start) - tour.pauseTime - tourFerryTime)};

      tourIds.insert(tour.id);
      fuelCosts += getDoubleFromJson(oTotals, "fuelCosts", 0.0);
      tollCosts += getDoubleFromJson(oTotals, "tollCosts", 0.0);
      nightCosts += getDoubleFromJson(oTotals, "nightCosts", 0.0);
      campingCosts += getDoubleFromJson(oTotals, "campingCosts", 0.0);
      ferryCosts += getDoubleFromJson(oTotals, "ferryCosts", 0.0);
      otherCosts += getDoubleFromJson(oTotals, "otherCosts", 0.0);
      liters += getDoubleFromJson(oTotals, "liters", 0.0);
      fuelStops += getIntFromJson(oTotals, "fuelStops", 0);
      ferries += getIntFromJson(oTotals, "ferries", 0);
      ferryDistance += tourFerryDistance;
      ferryTime += tourFerryTime;
      distance += std::max(0.0, tour.distance - tourFerryDistance);
      driveTime += tourDriveTime;
      pauseTime += tour.pauseTime;

      // the costs of the tour (the fuel stops come with the consumption chain below)

      size_t i {0};
      json_t* oEvent {};

      json_array_foreach(json_object_get(oEvents, "events"), i, oEvent)
      {
         std::string type {getStringFromJson(oEvent, "type", "")};

         if (type == "night")
            nights++;

         if (type == "fuel" || getDoubleFromJson(oEvent, "price", 0.0) <= 0.0)
            continue;

         json_t* oCost {json_deep_copy(oEvent)};
         json_object_set_new(oCost, "tourid", json_integer(tour.id));
         json_object_set_new(oCost, "tour", json_string(tour.name.c_str()));
         costs.push_back(oCost);
      }

      // odometer of the trip: else from the first / last tour with a reading

      if (!odometerStart && tour.odometer > 0)
         odometerStart = tour.odometer;

      if (!tripOdometerEnd && tour.odometerEnd > 0)
         odometerEnd = tour.odometerEnd;

      json_t* oTour {json_object()};

      json_object_set_new(oTour, "id", json_integer(tour.id));
      json_object_set_new(oTour, "name", json_string(tour.name.c_str()));
      json_object_set_new(oTour, "start", json_integer(tour.start));
      json_object_set_new(oTour, "tz", tour.tz.empty() ? json_null() : json_string(tour.tz.c_str()));
      json_object_set_new(oTour, "stop", tour.active ? json_null() : json_integer(tour.stop));
      json_object_set_new(oTour, "distance", json_real(tour.distance));
      json_object_set_new(oTour, "ferryDistance", json_real(tourFerryDistance));
      json_object_set_new(oTour, "pausetime", json_integer(tour.pauseTime));
      json_object_set_new(oTour, "driveTime", json_integer(tourDriveTime));
      json_object_set_new(oTour, "points", json_integer(tour.points));
      json_object_set_new(oTour, "odometer", json_integer(tour.odometer));
      json_object_set_new(oTour, "odometerend", json_integer(tour.odometerEnd));
      json_object_set(oTour, "totals", oTotals);
      json_array_append_new(oTours, oTour);
      json_decref(oEvents);
   }

   // the standalone events of the trip (fuel stops and costs between the tours)

   tableGpsTourEvents->clear();

   for (bool f = selectGpsStandaloneEvents->find(); f; f = selectGpsStandaloneEvents->fetch())
   {
      time_t t {tableGpsTourEvents->getTimeValue("TIME")};
      std::string type {tableGpsTourEvents->getStrValue("TYPE")};
      double price {tableGpsTourEvents->getFloatValue("PRICE")};

      if (!inRange(t))
         continue;

      if (type == "night")
         nights++;

      if (type == "fuel")
      {
         fuelStops++;
         fuelCosts += price;
         liters += tableGpsTourEvents->getFloatValue("AMOUNT");
         continue;                   // with the consumption chain below
      }

      if (type == "toll")
         tollCosts += price;
      else if (type == "night")
         nightCosts += price;
      else if (type == "camping")
         campingCosts += price;
      else
         otherCosts += price;

      json_t* oCost {json_object()};

      json_object_set_new(oCost, "id", json_integer(tableGpsTourEvents->getIntValue("ID")));
      json_object_set_new(oCost, "time", json_integer(t));
      json_object_set_new(oCost, "type", json_string(type.c_str()));
      json_object_set_new(oCost, "tourid", json_integer(0));
      json_object_set_new(oCost, "tour", json_null());
      json_object_set_new(oCost, "lat", json_real(tableGpsTourEvents->getFloatValue("LAT")));
      json_object_set_new(oCost, "lon", json_real(tableGpsTourEvents->getFloatValue("LON")));
      json_object_set_new(oCost, "odometer", json_integer(tableGpsTourEvents->getIntValue("ODOMETER")));
      json_object_set_new(oCost, "amount", json_real(0.0));
      json_object_set_new(oCost, "price", json_real(price));
      json_object_set_new(oCost, "note", json_string(tableGpsTourEvents->getStrValue("NOTE")));
      json_object_set_new(oCost, "tz", zone2Json(tableGpsTourEvents, "TZ"));
      costs.push_back(oCost);
   }

   selectGpsStandaloneEvents->freeResult();

   // the fuel stops of the trip with the consumption from full tank to full tank by the odometer
   //  readings; the chain runs over all fuel stops, so the first one of the trip refers to the
   //  last full tank before the trip (without one to the odometer at the trip start)

   std::map<long,std::string> tourNames;
   double litersCounted {0.0};
   double pendingLiters {0.0};
   long kmCounted {0};
   long previousOdometer {0};
   time_t previousFullAt {0};
   long previousFullOdometer {0};
   bool firstFull {true};
   bool chainStarted {false};
   bool sinceStart {false};
   int counted {0};

   for (const auto& tour : tours)
      tourNames[tour.id] = tour.name;

   tableGpsTourEvents->clear();

   for (bool f = selectGpsFuelEvents->find(); f; f = selectGpsFuelEvents->fetch())
   {
      long tourId {tableGpsTourEvents->getIntValue("TOURID")};
      time_t t {tableGpsTourEvents->getTimeValue("TIME")};
      long odometer {tableGpsTourEvents->getIntValue("ODOMETER")};
      double amount {tableGpsTourEvents->getFloatValue("AMOUNT")};
      bool full {tableGpsTourEvents->getValue("FULL")->isNull() || tableGpsTourEvents->getIntValue("FULL") != 0};
      bool member {tourId ? tourIds.count(tourId) > 0 : inRange(t)};

      if (!member)
      {
         if (t >= tripStart)
            continue;               // after the trip, or of a tour started before it

         // before the trip: the chain up to the trip

         if (!full)
            pendingLiters += amount;
         else
         {
            pendingLiters = 0.0;

            if (odometer > 0)
            {
               previousOdometer = previousFullOdometer = odometer;
               previousFullAt = t;
            }
         }

         continue;
      }

      json_t* oStop {json_object()};

      json_object_set_new(oStop, "id", json_integer(tableGpsTourEvents->getIntValue("ID")));
      json_object_set_new(oStop, "time", json_integer(t));
      json_object_set_new(oStop, "type", json_string("fuel"));
      json_object_set_new(oStop, "tourid", json_integer(tourId));
      json_object_set_new(oStop, "tour", tourId ? json_string(tourNames[tourId].c_str()) : json_null());
      json_object_set_new(oStop, "lat", json_real(tableGpsTourEvents->getFloatValue("LAT")));
      json_object_set_new(oStop, "lon", json_real(tableGpsTourEvents->getFloatValue("LON")));
      json_object_set_new(oStop, "odometer", json_integer(odometer));
      json_object_set_new(oStop, "amount", json_real(amount));
      json_object_set_new(oStop, "full", json_boolean(full));
      json_object_set_new(oStop, "price", json_real(tableGpsTourEvents->getFloatValue("PRICE")));
      json_object_set_new(oStop, "note", json_string(tableGpsTourEvents->getStrValue("NOTE")));
      json_object_set_new(oStop, "tz", zone2Json(tableGpsTourEvents, "TZ"));
      costs.push_back(oStop);

      if (!chainStarted)            // the first fuel stop of the trip
      {
         chainStarted = true;

         if (!previousOdometer)
         {
            sinceStart = true;      // no full tank before the trip known -> from the odometer at the start
            previousOdometer = odometerStart;
            pendingLiters = 0.0;
         }
      }

      if (!full)
      {
         pendingLiters += amount;
         continue;
      }

      if (odometer > 0 && previousOdometer > 0 && odometer > previousOdometer && amount + pendingLiters > 0)
      {
         long km {odometer - previousOdometer};

         json_object_set_new(oStop, "km", json_integer(km));
         json_object_set_new(oStop, "consumption", json_real((amount + pendingLiters) / km * 100.0));

         if (pendingLiters > 0)
            json_object_set_new(oStop, "pendingLiters", json_real(pendingLiters));

         if (firstFull)
            json_object_set_new(oStop, "since", sinceStart ? json_string("start") : json_integer(previousFullAt));

         litersCounted += amount + pendingLiters;
         kmCounted += km;
         counted++;
      }

      firstFull = false;
      pendingLiters = 0.0;

      if (odometer > 0)
         previousOdometer = odometer;
   }

   selectGpsFuelEvents->freeResult();
   tableGpsTourEvents->reset();

   // the costs in time order

   std::stable_sort(costs.begin(), costs.end(), [](json_t* a, json_t* b)
                    { return getLongFromJson(a, "time", 0) < getLongFromJson(b, "time", 0); });

   json_t* oCosts {json_array()};

   for (auto oCost : costs)
      json_array_append_new(oCosts, oCost);

   double totalCosts {fuelCosts + tollCosts + nightCosts + campingCosts + ferryCosts + otherCosts};
   json_t* oTotals {json_object()};

   json_object_set_new(oTotals, "tours", json_integer(tours.size()));
   json_object_set_new(oTotals, "duration", json_integer(tripStop - tripStart));
   json_object_set_new(oTotals, "distance", json_real(distance));
   json_object_set_new(oTotals, "ferryDistance", json_real(ferryDistance));
   json_object_set_new(oTotals, "driveTime", json_integer(driveTime));
   json_object_set_new(oTotals, "pauseTime", json_integer(pauseTime));
   json_object_set_new(oTotals, "ferries", json_integer(ferries));
   json_object_set_new(oTotals, "ferryTime", json_integer(ferryTime));
   json_object_set_new(oTotals, "nights", json_integer(nights));
   json_object_set_new(oTotals, "fuelStops", json_integer(fuelStops));
   json_object_set_new(oTotals, "liters", json_real(liters));
   json_object_set_new(oTotals, "pricePerLiter", liters > 0 && fuelCosts > 0 ? json_real(fuelCosts / liters) : json_null());
   json_object_set_new(oTotals, "fuelCosts", json_real(fuelCosts));
   json_object_set_new(oTotals, "tollCosts", json_real(tollCosts));
   json_object_set_new(oTotals, "nightCosts", json_real(nightCosts));
   json_object_set_new(oTotals, "campingCosts", json_real(campingCosts));
   json_object_set_new(oTotals, "ferryCosts", json_real(ferryCosts));
   json_object_set_new(oTotals, "otherCosts", json_real(otherCosts));
   json_object_set_new(oTotals, "totalCosts", json_real(totalCosts));
   json_object_set_new(oTotals, "odometerStart", json_integer(odometerStart));
   json_object_set_new(oTotals, "odometerEnd", json_integer(odometerEnd));
   json_object_set_new(oTotals, "odometerKm", odometerStart && odometerEnd > odometerStart ? json_integer(odometerEnd - odometerStart) : json_null());
   json_object_set_new(oTotals, "consumption", kmCounted ? json_real(litersCounted / kmCounted * 100.0) : json_null());
   json_object_set_new(oTotals, "consumptionKm", json_integer(kmCounted));
   json_object_set_new(oTotals, "counted", json_integer(counted));
   json_object_set_new(oTotals, "sinceStart", json_boolean(sinceStart));
   json_object_set_new(oTotals, "previousFullAt", previousFullAt && !sinceStart ? json_integer(previousFullAt) : json_null());
   json_object_set_new(oTotals, "previousFullOdometer", previousFullAt && !sinceStart ? json_integer(previousFullOdometer) : json_null());

   json_object_set_new(obj, "tours", oTours);
   json_object_set_new(obj, "costs", oCosts);
   json_object_set_new(obj, "totals", oTotals);

   return success;
}

// send the trip list including the active trip (client 0 -> all clients)

int HomeCtl::gpsTripPushState(long client)
{
   json_t* oJson {json_object()};
   gpsTrips2Json(oJson);

   return pushOutMessage(oJson, "gpstrips", client);
}

//***************************************************************************
// Perform GPS Trip (WEBIF request, event 'gpstour')
//   { "action": "triplist" }                     -> 'gpstrips'
//   { "action": "trip", "id": <id> }             -> 'gpstrip' (details: tours, costs, totals)
//   { "action": "tripstart", "name": "<name>", "start": <time>, "odometer": <km> }   (all optional, start default now)
//   { "action": "tripstop", "stop": <time>, "odometer": <km> }                      (all optional, stop default now)
//   { "action": "tripupdate", "id": <id>, "name": "<name>", "start": <time>, "stop": <time>,
//                             "odometer": <km>, "odometerend": <km>, "comment": "<text>" }   (all but the id optional)
//   { "action": "tripdelete", "id": <id> }
//***************************************************************************

int HomeCtl::performGpsTrip(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "")};

   if (action == "triplist")
      return gpsTripPushState(client);

   if (action == "trip")
   {
      json_t* oJson {json_object()};

      if (gpsTrip2Json(oJson, getLongFromJson(obj, "id", 0)) != success)
      {
         json_decref(oJson);
         return replyResult(fail, client, "Reise nicht gefunden");
      }

      return pushOutMessage(oJson, "gpstrip", client);
   }

   // modifying actions need control rights

   auto itClient {wsClients.find((void*)client)};

   if (itClient == wsClients.end() || !(itClient->second.rights & urControl))
      return replyResult(fail, client, "Keine Berechtigung");

   std::string error;

   if (action == "tripstart")
   {
      if (gpsTripStart(getStringFromJson(obj, "name", ""), getLongFromJson(obj, "start", 0), getLongFromJson(obj, "odometer", 0), &error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      return replyResult(success, client, "Reise gestartet");
   }

   if (action == "tripstop")
   {
      if (gpsTripStop(getLongFromJson(obj, "stop", 0), getLongFromJson(obj, "odometer", 0), &error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      return replyResult(success, client, "Reise beendet");
   }

   if (action == "tripupdate")
   {
      if (gpsTripUpdate(obj, error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      return replyResult(success, client, "Reise gespeichert");
   }

   if (action == "tripdelete")
   {
      if (gpsTripDelete(getLongFromJson(obj, "id", 0)) != success)
         return replyResult(fail, client, "Reise kann nicht gelöscht werden (aktiv oder nicht gefunden)");

      return replyResult(success, client, "Reise gelöscht");
   }

   return replyResult(fail, client, "Unbekannte Aktion");
}
