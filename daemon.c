//***************************************************************************
// Home Automation Control
// File daemon.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 2010 - 2026  Jörg Wendel
//***************************************************************************

#include <syslog.h>
#include <sys/wait.h>
#include <stdio.h>
#include <unistd.h>
#include <dirent.h>
#include <algorithm>
#include <cmath>
#include <libgen.h>

#include "lib/curl.h"
#include "lib/json.h"

#include "daemon.h"
#include "growatt.h"

bool HomeCtl::shutdown {false};

//***************************************************************************
// Widgets
//***************************************************************************

const char* HomeCtl::widgetTypes[] =
{
   "Symbol",
   "Chart",
   "Text",
   "Value",
   "Gauge",
   "Meter",
   "MeterLevel",
   "PlainText",
   "Choice",
   "SymbolValue",
   "Spacer",
   "Time",
   "SymbolText",
   "BarChart",
   "SpecialSymbol",
   "Level",
   "Balance",
   "Timer",
   "HTML",
   "Weather",
   0
};

const char* HomeCtl::toName(WidgetType type)
{
   if (type > wtUnknown && type < wtCount)
      return widgetTypes[type];

   return widgetTypes[wtText];
}

HomeCtl::WidgetType HomeCtl::toType(const char* name)
{
   if (!name)
      return wtUnknown;

   for (int t = wtUnknown+1; t < wtCount; t++)
      if (strcasecmp(name, widgetTypes[t]) == 0)
         return (WidgetType)t;

   return wtText;
}

//***************************************************************************
// Bar Chart Widget - unit of the bars
//***************************************************************************

BarUnit toBarUnit(const char* name)
{
   if (!isEmpty(name))
   {
      if (strcmp(name, "hour") == 0) return buHour;
      if (strcmp(name, "day") == 0)  return buDay;
      if (strcmp(name, "week") == 0) return buWeek;
   }

   return buMonth;
}

const char* barUnitExpression(BarUnit unit)
{
   switch (unit)
   {
      case buHour: return "date_format(time, '%Y-%m-%dT%H:00')";
      case buDay:  return "date_format(time, '%Y-%m-%d')";
      case buWeek: return "date_format(time - interval weekday(time) day, '%Y-%m-%d')";   // monday
      default:     return "date_format(time, '%Y-%m-01')";
   }
}

//***************************************************************************
// Bar Range Start
//   the range (days) as a whole number of bars, the current (running) unit is the last one,
//   e.g. 365 days in months -> the 1st of the month 11 months ago
//***************************************************************************

time_t barRangeStart(BarUnit unit, double range)
{
   static constexpr double unitDays[barUnitCount] {1.0/24, 1, 7, 365.25/12};

   int bars = std::max(1L, std::lround(range / unitDays[unit]));
   time_t now {time(0)};
   struct tm tm {};

   localtime_r(&now, &tm);
   tm.tm_sec = 0;
   tm.tm_min = 0;

   switch (unit)
   {
      case buHour:  tm.tm_hour -= bars-1; break;
      case buDay:   tm.tm_hour = 0; tm.tm_mday -= bars-1; break;
      case buWeek:  tm.tm_hour = 0; tm.tm_mday -= (tm.tm_wday + 6) % 7 + 7*(bars-1); break;
      default:      tm.tm_hour = 0; tm.tm_mday = 1; tm.tm_mon -= bars-1; break;
   }

   tm.tm_isdst = -1;   // DST auto detect

   return mktime(&tm);
}

//***************************************************************************
// Value Types
//   title and symbol of the sensor groups, 'valueTypes' of the widget defaults: the first entry
//   whose 'type' (regular expression) matches the sensor type wins
//***************************************************************************

json_t* HomeCtl::findValueType(const char* type)
{
   size_t index {0};
   json_t* jValueType {};

   json_array_foreach(getObjectFromJson(jWidgetDefaults, "valueTypes"), index, jValueType)
   {
      const char* expression {getStringFromJson(jValueType, "type")};

      if (!isEmpty(expression) && rep(type, expression) == success)
         return jValueType;
   }

   return nullptr;
}

const char* HomeCtl::getTitleOfType(const char* type)
{
   return getStringFromJson(findValueType(type), "title", type);
}

const char* HomeCtl::getSymbolOfType(const char* type)
{
   return getStringFromJson(findValueType(type), "symbol", "");
}

//***************************************************************************
// Widgets - Default Properties
//   the fallback of the widget properties (when the sensor brings none of its own), delivered
//   with homectld: <confDir>/widgetDefaults.json, format see the comment there
//   the user file <confDir>/widgetDefaults-usr.json (same format, not overwritten on install)
//   takes precedence: its 'properties', 'symbols' and 'valueTypes' are checked before the delivered ones,
//   the elements of its 'default' and 'unitWidgetTypes' replace those of the delivered ones
//***************************************************************************

json_t* HomeCtl::loadWidgetDefaultsFile(const char* file, bool user)
{
   char* path {};
   asprintf(&path, "%s/%s", confDir, file);

   if (!fileExists(path))
   {
      if (!user)
         tell(eloAlways, "Error: Widget defaults '%s' not found", path);

      free(path);
      return nullptr;
   }

   json_t* jData {jsonLoadFile(path)};

   // in the delivered file 'properties' and 'symbols' are required, in the user file optional

   const json_t* jProperties {getObjectFromJson(jData, "properties")};
   const json_t* jSymbols {getObjectFromJson(jData, "symbols")};
   json_t* jDefault {getObjectFromJson(jData, "default")};
   json_t* jUnitTypes {getObjectFromJson(jData, "unitWidgetTypes")};
   const json_t* jValueTypes {getObjectFromJson(jData, "valueTypes")};

   if (!json_is_object(jData)
       || ((jProperties || !user) && !json_is_array(jProperties))
       || ((jSymbols || !user) && !json_is_array(jSymbols))
       || (jDefault && !json_is_object(jDefault))
       || (jUnitTypes && !json_is_object(jUnitTypes))
       || (jValueTypes && !json_is_array(jValueTypes)))
   {
      tell(eloAlways, "Error: Invalid widget defaults in '%s', ignoring", path);
      json_decref(jData);
      free(path);
      return nullptr;
   }

   // check the widget type names

   auto checkType = [&](const char* name, const char* what)
   {
      for (int t = wtUnknown+1; name && t < wtCount; t++)
         if (strcasecmp(name, widgetTypes[t]) == 0)
            return;

      if (name)
         tell(eloAlways, "Warning: Unknown widget type '%s' for '%s' in '%s', using 'Text'", name, what, path);
   };

   size_t index {0};
   json_t* jProperty {};

   json_array_foreach(jProperties, index, jProperty)
   {
      std::string what {std::string(getStringFromJson(jProperty, "type", "")) + "/" + getStringFromJson(jProperty, "unit", "*")};
      checkType(getStringFromJson(jProperty, "widgettype"), what.c_str());
   }

   checkType(getStringFromJson(jDefault, "widgettype"), "default");

   const char* unit {};
   const json_t* jType {};

   json_object_foreach(jUnitTypes, unit, jType)
      checkType(json_string_value(jType), (std::string("unit ") + unit).c_str());

   tell(eloAlways, "Widget defaults '%s' loaded (%zu properties, %zu symbols, %zu value types)", path,
        json_array_size(jProperties), json_array_size(jSymbols), json_array_size(jValueTypes));

   free(path);
   return jData;
}

int HomeCtl::loadWidgetDefaults()
{
   json_decref(jWidgetDefaults);
   jWidgetDefaults = nullptr;

   json_t* jDelivered {loadWidgetDefaultsFile("widgetDefaults.json", false)};
   json_t* jUser {loadWidgetDefaultsFile("widgetDefaults-usr.json", true)};

   if (!jDelivered && !jUser)
   {
      tell(eloAlways, "Error: No widget defaults, using the built in fallback");
      return fail;
   }

   // merge: the user rules first (the first match wins), the user 'default' over the delivered one

   jWidgetDefaults = json_object();

   json_t* jDefault {json_object()};
   json_object_update(jDefault, getObjectFromJson(jDelivered, "default"));
   json_object_update(jDefault, getObjectFromJson(jUser, "default"));
   json_object_set_new(jWidgetDefaults, "default", jDefault);

   json_t* jUnitTypes {json_object()};
   json_object_update(jUnitTypes, getObjectFromJson(jDelivered, "unitWidgetTypes"));
   json_object_update(jUnitTypes, getObjectFromJson(jUser, "unitWidgetTypes"));
   json_object_set_new(jWidgetDefaults, "unitWidgetTypes", jUnitTypes);

   for (const char* name : { "properties", "symbols", "valueTypes" })
   {
      json_t* jList {json_array()};
      json_array_extend(jList, getObjectFromJson(jUser, name));
      json_array_extend(jList, getObjectFromJson(jDelivered, name));
      json_object_set_new(jWidgetDefaults, name, jList);
   }

   json_decref(jDelivered);
   json_decref(jUser);

   return success;
}

//***************************************************************************
// Find Widget Default Property
//   first entry of 'properties' matching type, unit ('*' = any) and address (missing = any),
//   none -> nullptr
//***************************************************************************

json_t* HomeCtl::findWidgetDefaultProperty(const char* type, const char* unit, int address)
{
   size_t index {0};
   json_t* jProperty {};

   json_array_foreach(getObjectFromJson(jWidgetDefaults, "properties"), index, jProperty)
   {
      const char* pType {getStringFromJson(jProperty, "type", "")};
      const char* pUnit {getStringFromJson(jProperty, "unit", "*")};
      int pAddress {getIntFromJson(jProperty, "address", na)};

      if (strcmp(pType, type) == 0
          && (strcmp(pUnit, "*") == 0 || strcmp(pUnit, unit) == 0)
          && (pAddress == na || pAddress == address))
         return jProperty;
   }

   return nullptr;
}

//***************************************************************************
// Find Widget Default Symbol
//   first rule of 'symbols' matching, all criteria given must match (AND), each list any of its
//   entries (OR), 'title' as case insensitive part of the title
//***************************************************************************

const char* HomeCtl::findWidgetDefaultSymbol(const char* type, const char* usrTitle, const char* unit, bool on)
{
   auto matches = [](json_t* jRule, const char* name, const char* value, bool part) -> bool
   {
      const json_t* jList {getObjectFromJson(jRule, name)};

      if (!jList)
         return true;                       // criterion not given

      if (json_is_string(jList))
         return part ? strcasestr(value, json_string_value(jList)) != nullptr : strcmp(value, json_string_value(jList)) == 0;

      size_t i {0};
      const json_t* jItem {};

      json_array_foreach(jList, i, jItem)
      {
         const char* s {json_string_value(jItem)};

         if (s && (part ? strcasestr(value, s) != nullptr : strcmp(value, s) == 0))
            return true;
      }

      return false;
   };

   size_t index {0};
   json_t* jRule {};

   json_array_foreach(getObjectFromJson(jWidgetDefaults, "symbols"), index, jRule)
   {
      if (!matches(jRule, "type", type, false) || !matches(jRule, "unit", unit, false)
          || !matches(jRule, "title", usrTitle, true))
         continue;

      const char* symbol {getStringFromJson(jRule, on ? "on" : "off", getStringFromJson(jRule, "symbol"))};

      if (!isEmpty(symbol))
      {
         tell(eloDebug, "Debug: Found default symbol for '%s/%s/%s/%d' [%s]", type, usrTitle, unit, on, symbol);
         return symbol;
      }
   }

   return on ? "mdi:mdi-toggle-switch-outline" : "mdi:mdi-toggle-switch-off-outline";
}

//***************************************************************************
// Widget Defaults 2 Json
//***************************************************************************

int HomeCtl::widgetDefaults2Json(json_t* jDefaults, const std::string& type, const std::string& unit, const char* usrTitle, int address)
{
   if (!usrTitle)
      usrTitle = "";

   json_t* jDefault {getObjectFromJson(jWidgetDefaults, "default")};
   json_t* jProperty {findWidgetDefaultProperty(type.c_str(), unit.c_str(), address)};

   bool isDefault {!jProperty};

   if (!jProperty)
      jProperty = jDefault;

   // the built in fallback for elements missing in 'default' (wtMeter, 0-45, step 10)
   // widget type missing -> by the unit ('unitWidgetTypes', '*' for all others)

   json_t* jUnitTypes {getObjectFromJson(jWidgetDefaults, "unitWidgetTypes")};
   const char* typeName {getStringFromJson(jProperty, "widgettype")};

   if (!typeName)
      typeName = getStringFromJson(jUnitTypes, unit.c_str(), getStringFromJson(jUnitTypes, "*"));

   WidgetType widgetType {typeName ? toType(typeName) : wtMeter};
   int scaleMin {getIntFromJson(jProperty, "scalemin", 0)};
   int scaleMax {getIntFromJson(jProperty, "scalemax", isDefault ? 45 : 0)};
   int scaleStep {getIntFromJson(jProperty, "scalestep", isDefault ? 10 : 0)};
   bool showPeak {getBoolFromJson(jProperty, "showpeak", false)};
   const char* color {getStringFromJson(jProperty, "color", getStringFromJson(jDefault, "color", "rgb(255, 255, 255)"))};
   const char* colorOn {getStringFromJson(jProperty, "colorOn", getStringFromJson(jDefault, "colorOn", "rgb(235, 197, 5)"))};

   json_object_set_new(jDefaults, "widgettype", json_integer(widgetType));
   json_object_set_new(jDefaults, "unit", json_string(unit.c_str()));
   json_object_set_new(jDefaults, "scalemax", json_integer(scaleMax));
   json_object_set_new(jDefaults, "scalemin", json_integer(scaleMin));
   json_object_set_new(jDefaults, "scalestep", json_integer(scaleStep));
   json_object_set_new(jDefaults, "showpeak", json_boolean(showPeak));
   json_object_set_new(jDefaults, "color", json_string(color));
   json_object_set_new(jDefaults, "colorOn", json_string(colorOn));

   const char* on {findWidgetDefaultSymbol(type.c_str(), usrTitle, unit.c_str(), true)};
   const char* off {findWidgetDefaultSymbol(type.c_str(), usrTitle, unit.c_str(), false)};

   if (strstr(off, "mdi:") == off)
      json_object_set_new(jDefaults, "symbol", json_string(off));
   else
      json_object_set_new(jDefaults, "imgoff", json_string(off));

   if (strstr(on, "mdi:") == on)
      json_object_set_new(jDefaults, "symbolOn", json_string(on));
   else
      json_object_set_new(jDefaults, "imgon", json_string(on));

   return done;
}

//***************************************************************************
// Object
//***************************************************************************

HomeCtl::HomeCtl()
   : nextRefreshAt(time(0) + 5),
     startedAt(time(0))
{
   cDbConnection::init();
   cDbConnection::setEncoding("utf8");
   cDbConnection::setHost(dbHost);
   cDbConnection::setPort(dbPort);
   cDbConnection::setName(dbName);
   cDbConnection::setUser(dbUser);
   cDbConnection::setPass(dbPass);

   cCurl::create();      // create global cCurl instance
   webSock = new cWebSock(this, httpPath);
}

HomeCtl::~HomeCtl()
{
   HomeCtl::exit();
   delete webSock;
   cCurl::destroy();
   cDbConnection::exit();
   free(mqttUrlPlain);
   json_decref(jWidgetDefaults);
}

//***************************************************************************
// Push In Message (from WS to daemon)
//***************************************************************************

int HomeCtl::pushInMessage(const char* data)
{
   cMyMutexLock lock(&messagesInMutex);

   messagesIn.push(data);

   return success;
}

//***************************************************************************
// Push Out Message (from daemon to WS)
//***************************************************************************

// realPrecision: significant digits of the reals; 4 fits the (float) sensor values,
//  coordinates need more (4 digits round 51.0579 to 51.06 - a grid of about 1 km)

int HomeCtl::pushOutMessage(json_t* oContents, const char* event, long client, bool keepJson, int realPrecision)
{
   json_t* obj {json_object()};

   addToJson(obj, "event", event);
   json_object_set_new(obj, "object", oContents);

   char* p {json_dumps(obj, JSON_REAL_PRECISION(realPrecision))};

   if (!keepJson)
      json_decref(obj);

   if (!p)
   {
      tell(eloAlways, "Error: Dumping json message for event '%s' failed", event);
      return fail;
   }

   webSock->pushOutMessage(p, (lws*)client);
   free(p);
   webSock->performData(cWebSock::mtData);

   return done;
}

int HomeCtl::pushDataUpdate(const char* event, long client)
{
   // push all in the jsonSensorList to the 'interested' clients

   if (client)
   {
      json_t* oJson {json_object()};

      for (auto& sj : jsonSensorList)
         json_object_set(oJson, sj.first.c_str(), sj.second);

      pushOutMessage(oJson, event, client);
   }
   else
   {
      for (const auto& cl : wsClients)
      {
         json_t* oJson {json_object()};

         for (auto& sj : jsonSensorList)
            json_object_set(oJson, sj.first.c_str(), sj.second);

         pushOutMessage(oJson, event, (long)cl.first);
      }
   }

   // cleanup

   // since we use the references more than once we have to do it
   //  by calling json_object_set instead of json_object_set_new
   //  therefore we have to free it by json_decref()

   for (const auto& sj : jsonSensorList)
      json_decref(sj.second);

   jsonSensorList.clear();

   return success;
}

//***************************************************************************
// Init / Exit
//***************************************************************************

int HomeCtl::init()
{
   int status {success};

   initLocale();
   registerActorTypes();           // capabilities / backends of the sensor types (actors.c), before any sensor

   // initialize the dictionary

   char* dictPath {};
   asprintf(&dictPath, "%s/database.dat", confDir);

   if (dbDict.in(dictPath) != success)
   {
      tell(eloAlways, "Fatal: Dictionary not loaded, aborting!");
      return 1;
   }

   tell(eloAlways, "Dictionary '%s' loaded", dictPath);
   free(dictPath);

   loadWidgetDefaults();

   while ((status = initDb()) != success && !doShutDown())
   {
      exitDb();
      tell(eloAlways, "Retrying in %d seconds", 10);
      doSleep(10);
   }

   deconz.init(this);
   freeAtHome.init(this);
   lightRuleTimersLoad();          // the off timers of the light rules before the stop / crash
   actorTimesLoad();               // the time control catches up the limits missed meanwhile

   // ---------------------------------
   // check users - add default user if empty

   int userCount {0};
   tableUsers->countWhere("", userCount);

   if (userCount <= 0)
   {
      tell(eloAlways, "Initially adding default user (" NAME "/" NAME ")");

      md5Buf defaultPwd;
      createMd5(NAME, defaultPwd);
      tableUsers->clear();
      tableUsers->setValue("USER", NAME);
      tableUsers->setValue("PASSWD", defaultPwd);
      tableUsers->setValue("TOKEN", "dein&&secret12login34token");
      tableUsers->setValue("RIGHTS", 0xff);  // all rights
      tableUsers->store();
   }

   // ---------------------------------
   // update the config table by the configuration definition

   initConfigTable();
   readConfiguration(true);
   mqttCheckConnection();
   gpsReceiverPublishConfig();   // the GPS script may run already

   // ---------------------------------
   // setup GPIO

   gpio = new Gpio(myName(), confDir);
   gpio->init();

   // -------------------
   // init values

   tableValueFacts->clear();

   for (bool f = selectActiveValueFacts->find(); f; f = selectActiveValueFacts->fetch())
      initSensorByFact(tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"));

   selectActiveValueFacts->freeResult();

   // ---------------------------------
   // apply configuration specials

   applyConfigurationSpecials();

   // resume a GPS tour which was active at the last shutdown

   gpsTourInit();

   // homeMaticInterface - the channels of the blinds known from the last run (table 'homematic'),
   //   the blinds can be switched even if the CCU / the service doesn't answer at the start

   if (homeMaticInterface)
   {
      tableHomeMatic->clear();

      for (bool f = selectAllHomeMatic->find(); f; f = selectAllHomeMatic->fetch())
      {
         if (tableHomeMatic->hasValue("TYPE", "HMB") && !tableHomeMatic->getValue("UUID")->isEmpty())
            homeMaticUuids[tableHomeMatic->getIntValueAsInt("ADDRESS")] = tableHomeMatic->getStrValue("UUID");
      }

      selectAllHomeMatic->freeResult();
      tell(eloAlways, "HomeMatic: %zu blind channel(s) known", homeMaticUuids.size());
   }

   if (homeMaticInterface && !homeMaticViaService())      // the service hmmqtt publishes its devices retained
   {
      if (mqttCheckConnection() == success && !mqttUrl.empty())
      {
         const char* request {"{ \"method\" : \"listDevices\" }"};
         mqttWriter->write(INSTANCE "2mqtt/homematic/rpccall", request);
         tell(eloHomeMatic, "-> (home-matic) '%s' to '%s'", INSTANCE "2mqtt/homematic/rpccall", request);
      }
      else
      {
         tell(eloAlways, "Error: Can't request home-matic data, MQTT connection failed");
      }
   }

   publishVictronInit("VIC");
   requestSensorInit("ALPICOOL");
   requestSensorInit("KENWOOD");
   requestSensorInit("TPMS");
   requestSensorInit("SAMTV");
   requestSensorInit("DENON");

   // init web socket ...

   while (webSock->init(webPort, webSocketPingTime, confDir, webSsl) != success)
   {
      tell(eloAlways, "Retrying in 2 seconds");
      sleep(2);
   }

   initArduino();
   performMqttRequests();
   initScripts();
   loadIoStates();           // load states of outputs on last exit
   lmcInit(true);

   if (!isEmpty(deconz.getHttpUrl()) && !isEmpty(deconz.getApiKey()))
      deconz.initWsClient();

   if (freeAtHome.configured())
      freeAtHome.initWsClient();      // the configuration of the SysAP is read when connected (dispatchFreeAtHome())
   // deconz.initDevices();

   if (!isEmpty(deconz.getHttpUrl()) && isEmpty(deconz.getApiKey()))
   {
      tell(eloAlways, "DECONZ: No API key for '%s' jet, try to query", deconz.getHttpUrl());
      std::string result;
      int keyStatus {deconz.queryApiKey(result)};

      if (keyStatus != success)
      {
         tell(eloAlways, "DECONZ: Key result was '%s' (%d)", result.c_str(), keyStatus);
         tell(eloAlways, "ACHTUNG: Initiale Registrierung bei deconz '%s' fehlgeschlagen! "   \
              "Unlock the deCONZ gateway and use 'API-Key holen' of the WEBIF page 'Setup -> Zigbee' "   \
              "(or restart homectld) within the 60 seconds", deconz.getHttpUrl());
      }
      else
      {
         setConfigItem("deconzApiKey", result.c_str());
         deconz.setApiKey(result.c_str());
         deconz.initDevices();
         deconz.initWsClient();     // the events of deCONZ at once, not only after the next start
      }
   }

   addValueFact(1, "CV", 1, "Calc Sensor 1", "", "");
   addValueFact(1, "SCN", 1, "Szene 1", "", "", urControl);

   if (haspAvailable)
      addValueFact(1, "HASP", 1, "Panel Display", "", "Panel Display", urControl);   // wake / switch off the openHASP panel (hasp.c)
   addValueFact(2, "WEA", 1, "Windy App by Spot ID", "", "");
   addValueFact(3, "WEA", 1, "Windy App Map", "", "");
   addValueFact(4, "WEA", 1, "Windy App by GPS", "", "");

   lua.configure([this](sol::state& s) {
      s.new_usertype<SensorData>("SensorData",
         "value",     sol::readonly(&SensorData::value),
         "state",     sol::readonly(&SensorData::state),
         "text",      sol::readonly(&SensorData::text),
         "last",      sol::property(&SensorData::last),         // getters -> read-only properties
         "changedAt", sol::property(&SensorData::changedAt),
         "kind",      sol::readonly(&SensorData::kind),
         "name",      sol::readonly(&SensorData::name),
         "title",     sol::readonly(&SensorData::title),
         "unit",      sol::readonly(&SensorData::unit),
         "valid",     sol::property(&SensorData::valid));

      s.set_function("watch", [this](const std::string& wType, int wAddr) {
         luaDeps[luaCurrentKey].insert({wType, wAddr});
      });

      s.set_function("every", [this](int seconds) {          // periodic run in the own interval of the script
         luaEvery[luaCurrentKey] = std::max(seconds, 1);
      });

      s.set_function("tell", [](int level, const std::string& msg) {
         tell(static_cast<Eloquence>(level), "%s", msg.c_str());
      });

      s["eloAlways"] = (int)eloAlways;
      s["eloInfo"]   = (int)eloInfo;
      s["eloDebug"]  = (int)eloDebug;
      s["eloLua"]    = (int)eloLua;

      // share config options

      sol::table configTable {s.create_table()};
      sol::table configMetatable {s.create_table()};

      // Hook für den Zugriff: config["optionFooBar"]

      configMetatable[sol::meta_function::index] = [this](const sol::table& t, const std::string& key) -> sol::object {
         sol::state_view luaState = t.lua_state();

         // Suche das Config-Item in der config Tabelle

         ConfigItemType type {ctString};

         // key existiert nicht in der Konfiguration

         if (!this->configItemExists(key.c_str(), &type))
            return sol::nil;

         // Type abhängiges Auslesen über die exakte Überladung

         switch (type)
         {
            case ConfigItemType::ctInteger:
            {
               int intVal {0};
               this->getConfigItem(key.c_str(), intVal);
               return sol::make_object(luaState, intVal);
            }
            case ConfigItemType::ctBitSelect:
            {
               long longVal {0};
               this->getConfigItem(key.c_str(), longVal);
               return sol::make_object(luaState, longVal);
            }
            case ConfigItemType::ctNum:
            {
               double doubleVal {0.0};
               this->getConfigItem(key.c_str(), doubleVal);
               return sol::make_object(luaState, doubleVal);
            }
            case ConfigItemType::ctBool:
            {
               bool boolVal {false};
               this->getConfigItem(key.c_str(), boolVal);
               return sol::make_object(luaState, boolVal);
            }

            // Alle textbasierten und restlichen Auswahllisten nutzen std::string

            case ConfigItemType::ctString:
            case ConfigItemType::ctPassword:
            case ConfigItemType::ctText:
            case ConfigItemType::ctChoice:
            case ConfigItemType::ctComboChoice:
            case ConfigItemType::ctStringSet:      // the comma separated string

            case ConfigItemType::ctMultiSelect:
            case ConfigItemType::ctRange:
            default:
            {
               std::string strVal;
               this->getConfigItem(key.c_str(), strVal);
               return sol::make_object(luaState, strVal);
            }
         }
      };

      configTable[sol::metatable_key] = configMetatable;
      s["config"] = configTable;
   });

   lua.push([&](sol::state& s) {
      s["sensors"] = &sensors;
   });

   initialized = true;
   triggerProcess = true;    // first evaluation of the LUA scripts (collects their watch() / every())

   return success;
}

int HomeCtl::initLocale()
{
   // setenv("TZ", "CET", 1);

   // Locale initialisieren (Liest die Umgebungsvariablen des Systems wie LANG oder LC_ALL)

   const char* locale {setlocale(LC_ALL, "")};

   if (!locale)
   {
      tell(eloDebug, "Debug: Detecting locale setting for LC_ALL failed");
      return fail;
   }

   tell(eloInfo, "Current locale is %s", locale);

   // Zeitzone des Systems einlesen - tzset() nach setlocale

   tzset();

   if ((strcasestr(locale, "UTF-8") != 0) || (strcasestr(locale, "UTF8") != 0))
      tell(eloInfo, "Detected UTF-8");

   time_t nun {time(nullptr)};
   const struct tm* tmTime {localtime(&nun)};
   char strTime[64] {};
   strftime(strTime, sizeof(strTime), "%a %d.%m.%Y %T", tmTime);

   tell(eloAlways, "Daylight (glob: %d, akt: %d); Timezone offset is (%ld) now it's %lld [%s]",
        daylight, tmTime->tm_isdst, timezone, (long long)nun, strTime);

   return done;
}

int HomeCtl::exit()
{
   for (const auto& sensor : sensors["GPIO"])
   {
      if (sensor.second.fct == "out" && !sensor.second.impulse)
         gpioWrite(sensor.first, false, false);
   }

   lightRuleTimersStore();         // complete, with the current off times
   actorTimesStore();
   lmcExit();
   deconz.exit();
   freeAtHome.exit();
   mqttDisconnect();
   exitDb();

   return success;
}

//***************************************************************************
// Init Sensor
//***************************************************************************

int HomeCtl::applyConfigurationSpecials()
{
   std::map<int,PinInfo> pinList;
   gpio->getPinList(pinList);

   for (const auto& [phys, pinInfo] : pinList)
   {
      if (!pinInfo.usable)  // is GPIO pin and not blocked by other process
         continue;

      initGpioLine(phys, pinInfo);
   }

   return done;
}

//***************************************************************************
// Init Sensor
//***************************************************************************

int HomeCtl::initSensorByFact(const myString& type, uint address)
{
   cDbRow* fact {valueFactRowOf(type.c_str(), address)};

   if (!fact)
   {
      tell(eloAlways, "Warning: valuefact for %s:0x%02x not found!", type.c_str(), address);
      return fail;
   }

   sensors[type][address].type = type;
   sensors[type][address].address = address;
   sensors[type][address].record = fact->hasValue("RECORD", "A");
   sensors[type][address].name = fact->getStrValue("NAME");
   sensors[type][address].unit = fact->getStrValue("UNIT");
   sensors[type][address].factor = fact->getIntValue("FACTOR");
   sensors[type][address].group = fact->getIntValue("GROUPID");
   sensors[type][address].active = fact->hasValue("STATE", "A");
   sensors[type][address].choices = fact->getStrValue("CHOICES");

   if (!fact->getValue("PARAMETER")->isEmpty())
      sensors[type][address].parameter = fact->getStrValue("PARAMETER");

   if (type == "GPIO" || isLight(type) || type == "SCN" || type == "HASP")
      sensors[type][address].kind = "status";

   if (type == "SCN")
   {
      sceneStateLoad(address, fact->getValue("SETTINGS")->isEmpty() ? "" : fact->getStrValue("SETTINGS"));

      if (!sensors[type][address].valid())
         sensors[type][address].setState(false);       // idle (the running scenes are not restored), sceneStateCheck() follows
   }

   if (sensors[type][address].unit == "txt")
      sensors[type][address].kind = "text";

   if (!fact->getValue("USRTITLE")->isEmpty())
      sensors[type][address].title = fact->getStrValue("USRTITLE");
   else if (!fact->getValue("TITLE")->isEmpty())
      sensors[type][address].title = fact->getStrValue("TITLE");
   else
      sensors[type][address].title = fact->getStrValue("NAME");

   if (type != "CV" && !fact->getValue("SETTINGS")->isEmpty())
   {
      json_t* jCal {jsonLoad(fact->getStrValue("SETTINGS"), 0, true)};

      if (!jCal)
         tell(eloAlways, "Ignoring invalid JSON in settings config of '%s:0x%x'", type.c_str(), address);

      if (jCal)
      {
         if (type == "GPIO")
            sensors[type][address].fct = getStringFromJson(jCal, "fct", "off");

         if (type == "AI" || type.starts_with("ADS"))
         {
            aiSensorConfig[type][address].calPointA = getDoubleFromJson(jCal, "pointA");
            aiSensorConfig[type][address].calPointB = getDoubleFromJson(jCal, "pointB");
            aiSensorConfig[type][address].calPointValueA = getDoubleFromJson(jCal, "valueA");
            aiSensorConfig[type][address].calPointValueB = getDoubleFromJson(jCal, "valueB");
            aiSensorConfig[type][address].round = getDoubleFromJson(jCal, "round");
            aiSensorConfig[type][address].cutBelow = getDoubleFromJson(jCal, "cutBelow", -10000.0);
         }
         else if (type.starts_with("MCPO") || (type == "GPIO" && sensors[type][address].fct == "out"))
         {
            sensors[type][address].outputModes = getIntFromJson(jCal, "outputModes", 1);
            sensors[type][address].invert = getBoolFromJson(jCal, "invert", true);
            sensors[type][address].impulse = getBoolFromJson(jCal, "impulse");
            sensors[type][address].feedbackInType = getStringFromJson(jCal, "feedbackInType", "");
            sensors[type][address].feedbackInAddress = getIntFromJson(jCal, "feedbackInAddress");
            sensors[type][address].script = getStringFromJson(jCal, "script", "");

            cfgOutput(type, address, jCal);
         }
         else if (type.starts_with("MCPI") || (type == "GPIO" && sensors[type][address].fct == "in"))
         {
            sensors[type][address].invert = getBoolFromJson(jCal, "invert", true);
            sensors[type][address].pull = (Gpio::PullUpDown)getIntFromJson(jCal, "pull", 0);

            cfgInput(type, address, jCal);
         }
         else if (type == "SC")
         {
            sensors[type][address].script = fact->getStrValue("SETTINGS");
         }

         json_decref(jCal);
      }
   }

   tell(eloDebug, "Debug: Init sensor %s/0x%02x - '%s' %s", type.c_str(), address,
        sensors[type][address].title.c_str(), sensors[type][address].active ? "active" : "not active");

   return success;
}

//***************************************************************************
// Init GPIO Line
//***************************************************************************

int HomeCtl::initGpioLine(uint physPin, const PinInfo& pinInfo)
{
   std::string name {std::to_string(physPin) + " - " + pinInfo.name + "\n" + pinInfo.description};
   addValueFact(physPin, "GPIO", 1, name.c_str(), "", "", urControl);

   if (sensors["GPIO"][physPin].active)
   {
      if (sensors["GPIO"][physPin].fct == "out")
      {
         gpio->pinMode(physPin, Gpio::dirOut);
         cfgOutput("GPIO", physPin);

         if (!sensors["GPIO"][physPin].impulse)
            gpioWrite(physPin, false, false);
      }
      else if (sensors["GPIO"][physPin].fct == "in")
      {
         gpio->pinMode(physPin, Gpio::dirIn);
         cfgInput("GPIO", physPin);
         gpioRead(physPin);
      }
   }

   return done;
}

//***************************************************************************
// Configure Output / Input
//***************************************************************************

int HomeCtl::cfgOutput(const myString& type, uint pin, json_t* jCal)
{
   if (type.starts_with("MCPO"))
   {
      publishI2CSensorConfig(type.c_str(), pin, jCal);
   }

   else if (type == "GPIO")
   {
      if (sensors[type][pin].impulse)
      {
         sensors[type][pin].markValid();
         sensors[type][pin].state = sensors[type][pin].invert ? true : false;
      }
   }

   return done;
}

int HomeCtl::cfgInput(const myString& type, uint pin, json_t* jCal)
{
   if (type.starts_with("MCPI"))
      publishI2CSensorConfig(type.c_str(), pin, jCal);

   else if (type == "GPIO" && sensors[type][pin].fct == "in")
   {
      if (sensors[type][pin].pull != Gpio::pudOff)
         gpio->pullUpDnControl(pin, sensors[type][pin].pull);

      if (sensors[type][pin].active) //
      {
         tell(eloDebugGpio, "Debug: GPIO: ISR(%d) (%s)", pin, gpio->pinToName(pin).c_str());

         if (!sensors[type][pin].interruptSet)
         {
            if (gpio->setIsr(pin, Gpio::edgeBoth, std::bind(&HomeCtl::onGpioChange, this, std::placeholders::_1, std::placeholders::_2)) != success)
               tell(eloAlways, "Error: Unable to setup ISR to pin %d (%s)", pin, gpio->pinToName(pin).c_str());
            else
               sensors[type][pin].interruptSet = true;
         }
      }
   }

   return done;
}

//***************************************************************************
// Init Scripts
//***************************************************************************

int HomeCtl::initScripts()
{
   // LogDuration ld("initScripts");
   int count {0};

   tableValueFacts->clear();
   tableValueFacts->setValue("TYPE", "SC");

   // cleanup valuefacts (delete all 'SC' sensors which not exist)

   for (bool f = selectValueFactsByType->find(); f; f = selectValueFactsByType->fetch())
   {
      char* path {};
      asprintf(&path, "%s/scripts.d/%s", confDir, tableValueFacts->getStrValue("NAME"));

      if (!fileExists(path))
      {
         char* stmt {};
         asprintf(&stmt, "%s = %ld and %s = 'SC'",
                  tableValueFacts->getField("ADDRESS")->getQuotedDbName(), tableValueFacts->getIntValue("ADDRESS"),
                  tableValueFacts->getField("TYPE")->getQuotedDbName());
         tell(eloScript, "Script: Removing value fact for script '%s'", path);
         tableValueFacts->deleteWhere("%s", stmt);
         free(stmt);
      }

      free(path);
   }

   tableValueFacts->reset();

   // check for new scripts

   FileList scripts;
   char* path {};
   asprintf(&path, "%s/scripts.d", confDir);
   int status {getFileList(path, DT_REG, "sh", false, &scripts, count)};

   if (status != success)
   {
      free(path);
      return status;
   }

   for (const auto& script : scripts)
   {
      long addr {0};

      tableValueFacts->clear();
      tableValueFacts->setValue("TYPE", "SC");
      tableValueFacts->setValue("NAME", script.name.c_str());

      if (selectValueFactsByTypeAndName->find())
         continue;

      if (selectMaxValueFactsByType->find() && !tableValueFacts->getValue("ADDRESS")->isNull())
         addr = tableValueFacts->getIntValue("ADDRESS") + 1;

      tableValueFacts->clear();
      tableValueFacts->setValue("TYPE", "SC");
      tableValueFacts->setValue("ADDRESS", addr);
      tableValueFacts->setValue("NAME", script.name.c_str());
      tell(eloScript, "Script: Added new script sensor '%s' with address %ld", script.name.c_str(), addr);
      tableValueFacts->store();
   }

   tableValueFacts->clear();
   tableValueFacts->setValue("TYPE", "SC");

   for (bool f = selectValueFactsByType->find(); f; f = selectValueFactsByType->fetch())
   {
      char* scriptPath {};
      asprintf(&scriptPath, "%s/%s", path, tableValueFacts->getStrValue("NAME"));
      long addr {tableValueFacts->getIntValue("ADDRESS")};
      std::string name {tableValueFacts->getStrValue("NAME")};

      // execute script

      sensors["SC"][addr].script = tableValueFacts->getStrValue("SETTINGS");

      const char* arguments {sensors["SC"][addr].script.c_str()};

      tell(eloScript, "Script: Calling %s %s %ld 'mqtt://%s/%s' '%s'", scriptPath, "init", addr, mqttUrlPlain, INSTANCE "2mqtt/scripts", arguments);
      std::string result {executeCommand(2 /*seconds timeout*/, "%s %s %ld 'mqtt://%s/%s' '%s'", scriptPath, "init", addr, mqttUrlPlain, INSTANCE "2mqtt/scripts", arguments)};

      json_t* oData {jsonLoad(result.c_str(), 0, true)};

      // #TODO add a duration check and warn if > 500ms !!
      // char* tmp {};
      // asprintf(&tmp,"Debug: init of script %s:0x%lx", name.c_str(), addr);
      // ld.show(tmp);
      // free(tmp);

      if (!oData)
      {
         if (result.starts_with("Error:"))
            tell(eloAlways, "Script: '%s' failed with [%s]", scriptPath, result.c_str());
         else
            tell(eloAlways, "Script: Error, got invalid JSON from script '%s' [%s]", scriptPath, result.c_str());

         free(scriptPath);
         continue;
      }

      // parsing result to initialize script sensor

      std::string kind {getStringFromJson(oData, "kind", "status")};
      const char* title {getStringFromJson(oData, "title")};
      const char* unit {getStringFromJson(oData, "unit")};
      const char* choices {getStringFromJson(oData, "choices")};
      double value {getDoubleFromJson(oData, "value")};
      const char* text {getStringFromJson(oData, "text")};
      bool valid {getBoolFromJson(oData, "valid", true)};
      const json_t* jParameter {getObjectFromJson(oData, "parameter")};

      if (isEmpty(unit))
      {
         if (kind == "text")
            unit = "";
         else if (kind == "status")
            unit = "zst";
      }

      sensors["SC"][addr].kind = kind;

      if (jParameter)
      {
         char* p = json_dumps(jParameter, 0);
         // don't free it's only a reference onto oData! // json_decref(jParameter);
         tell(eloScript, "Script: parameter: '%s'", p);
         sensors["SC"][addr].parameter = p;
         free(p);
      }

      if (kind == "status" || kind == "trigger")
         sensors["SC"][addr].setState((bool)value);
      else if (kind == "text")
         sensors["SC"][addr].setText(text);
      else
         sensors["SC"][addr].setValue(value);

      if (!valid)
         sensors["SC"][addr].invalidate();    // the script may report invalid data

      sensors["SC"][addr].markStored();       // the init result is only provisional (some scripts report 0 at init),
                                              //  stored is the first 'status' result (updateScriptSensors)

      // NAME is the script file (callScript() runs the script by it), TITLE the title reported
      // by the script or the file name without extension

      auto tuple {split(name, '.')};
      addValueFact(addr, "SC", 1, name.c_str(), unit, !isEmpty(title) ? title : tuple[0].c_str(), urControl, choices, soNone, sensors["SC"][addr].parameter.c_str());

      tell(eloScript, "Script: Found script '%s' addr (%ld), unit '%s'; title '%s', name '%s' result was [%s]", scriptPath, addr, unit, title, name.c_str(), result.c_str());
      free(scriptPath);
      json_decref(oData);
   }

   free(path);

   return success;
}

//***************************************************************************
// Call Script
//***************************************************************************

int HomeCtl::callScript(int addr, const char* command)
{
   if (commandThreads.find(addr) != commandThreads.end())
   {
      if (commandThreads[addr].active)
      {
         tell(eloAlways, "Info: Skipping call of script 'SC:0x%02x', already running, timing out in %lld seconds",
              addr, (long long)(commandThreads[addr].timeoutAt - time(0)));
         return done;
      }
   }

   tableValueFacts->clear();
   tableValueFacts->setValue("TYPE", "SC");
   tableValueFacts->setValue("ADDRESS", addr);

   if (!tableValueFacts->find())
   {
      tell(eloAlways, "Fatal: Script for 'SC:0x%02x' not found", addr);
      return fail;
   }

   char* cmd {};
   const char* arguments {sensors["SC"][addr].script.c_str()};

   asprintf(&cmd, "%s/scripts.d/%s %s %d 'mqtt://%s/%s' '%s'", confDir, tableValueFacts->getStrValue("NAME"),
            command, addr, mqttUrlPlain, INSTANCE "2mqtt/scripts", arguments);

   tell(eloScript, "Script: Calling '%s' ..", cmd);
   int result {executeCommandAsync(addr, cmd)};
   free(cmd);
   tell(eloScript, ".. done");

   tableValueFacts->reset();

   if (result == success && strstr("start|stop|toggle", command))
   {
      sensors["SC"][addr].working = true;

      json_t* ojData {json_object()};
      sensor2Json(ojData, "SC", addr);
      sensorValue2Json(ojData, "SC", addr);

      char* tuple {};
      asprintf(&tuple, "%s:0x%02x", "SC", addr);
      jsonSensorList[tuple] = ojData;
      free(tuple);

      pushDataUpdate("update", 0L);
   }

   return result;
}

//***************************************************************************
// Send Command via MQTT
//***************************************************************************

int HomeCtl::switchCommand(const std::string& type, int addr, const std::string& action, const char* topic, const char* value)
{
   // prepare command

   json_t* obj {json_object()};
   json_object_set_new(obj, "type", json_string(type.c_str()));
   json_object_set_new(obj, "address", json_integer(addr));

   const char* payload {};

   // TASMOTA devices expect the plain payload ON/OFF/TOGGLE on their command topic
   // (cmnd/<device>/POWERn), the type is chosen by the converter script (e.g. 'BBQ')

   bool tasmota {type == "TASMOTA" || strncmp(topic, "cmnd/", 5) == 0 || strstr(topic, "/cmnd/")};

   if (action == "switch")    // for 'choice' select (actually used at least for VICTRON)
      json_object_set_new(obj, "value", json_string(value ? value : ""));
   else if (tasmota)
      payload = !value ? "TOGGLE" : (atoi(value) ? "ON" : "OFF");
   else
      json_object_set_new(obj, "value", json_integer(value ? atoi(value) : 0));

   // send to command topic

   if (!payload)
   {
      char* message {json_dumps(obj, JSON_REAL_PRECISION(8))};

      tell(eloDebug, "Debug: Send '%s' for '%s:0x%x' to '%s' [%s]", action.c_str(), type.c_str(), addr, topic, message);
      mqttWriter->write(topic, message);
      free(message);
   }

   else
   {
      tell(eloDebug, "Debug: Send '%s' for '%s:0x%x' to '%s' [%s]", action.c_str(), type.c_str(), addr, topic, payload);
      mqttWriter->write(topic, payload);
   }

   json_decref(obj);

   return done;
}

//***************************************************************************
// Value Fact Of
//***************************************************************************

cDbRow* HomeCtl::valueFactRowOf(const std::string& type, uint addr)
{
   tableValueFacts->clear();
   tableValueFacts->setValue("ADDRESS", (long)addr);
   tableValueFacts->setValue("TYPE", type.c_str());

   if (!tableValueFacts->find())
      return nullptr;

   return tableValueFacts->getRow();
}

//***************************************************************************
// Get Sensor
//***************************************************************************

HomeCtl::SensorData* HomeCtl::getSensor(const char* type, int addr)
{
   if (isEmpty(type))
      return nullptr;

   auto itType = sensors.find(type);

   if (itType == sensors.end())
      return nullptr;

   auto itSensor = itType->second.find(addr);

   if (itSensor == itType->second.end())
      return nullptr;

   return &itSensor->second;
}

//***************************************************************************
// Init/Exit Database
//***************************************************************************

cDbFieldDef xmlTimeDef("XML_TIME", "xmltime", cDBS::ffAscii, 20, cDBS::ftData);
cDbFieldDef rangeFromDef("RANGE_FROM", "rfrom", cDBS::ffDateTime, 0, cDBS::ftData);
cDbFieldDef rangeToDef("RANGE_TO", "rto", cDBS::ffDateTime, 0, cDBS::ftData);
cDbFieldDef avgValueDef("AVG_VALUE", "avalue", cDBS::ffFloat, 122, cDBS::ftData);
cDbFieldDef minValueDef("MIN_VALUE", "nvalue", cDBS::ffFloat, 122, cDBS::ftData);
cDbFieldDef maxValueDef("MAX_VALUE", "mvalue", cDBS::ffFloat, 122, cDBS::ftData);
cDbFieldDef rangeEndDef("time", "time", cDBS::ffDateTime, 0, cDBS::ftData);
cDbFieldDef segStartDef("SEG_START", "segstart", cDBS::ffAscii, 20, cDBS::ftData);
cDbFieldDef segEndDef("SEG_END", "segend", cDBS::ffAscii, 20, cDBS::ftData);
cDbFieldDef segTextDef("SEG_TEXT", "segtext", cDBS::ffAscii, 200, cDBS::ftData);

int HomeCtl::initDb()
{
   static bool initial {true};
   int status {success};

   if (connection)
      exitDb();

   tell(eloAlways, "Try conneting to database");

   connection = new cDbConnection();

   if (initial)
   {
      // ------------------------------------------
      // initially create/alter tables and indices
      // ------------------------------------------

      initial = false;
      tell(eloDb, "Checking database connection ...");

      if (connection->attachConnection() != success)
      {
         tell(eloAlways, "Error: Initial database connect failed");
         return fail;
      }

      tell(eloDb, "Checking table structure and indices ...");

      for (auto t = dbDict.getFirstTableIterator(); t != dbDict.getTableEndIterator(); t++)
      {
         cDbTable* table {new cDbTable(connection, t->first.c_str())};

         if (strstr(table->TableName(), "information_schema"))
         {
            tell(eloAlways, "Skipping check of table '%s'", t->first.c_str());
            delete table;
            continue;
         }

         tell(eloDb, "Checking table '%s'", t->first.c_str());

         if (!table->exist())
         {
            if ((status += table->createTable()) != success)
            {
               delete table;
               continue;
            }
         }
         else
         {
            status += table->validateStructure();
         }

         status += table->createIndices();

         delete table;
      }

      connection->detachConnection();

      if (status != success)
         return abrt;

      tell(eloDb, "Checking table structure and indices succeeded");
   }

   // ------------------------
   // create/open tables
   // ------------------------

   if (deconz.initDb(connection) != success) return fail;
   if (freeAtHome.initDb(connection) != success) return fail;

   tableTableStatistics = new cDbTable(connection, "information_schema.TABLES", true /*read-only*/);
   if (tableTableStatistics->open() != success) return fail;

   tableValueFacts = new cDbTable(connection, "valuefacts");
   if (tableValueFacts->open() != success) return fail;


   tableSamples = new cDbTable(connection, "samples");
   if (tableSamples->open() != success) return fail;

   tablePeaks = new cDbTable(connection, "peaks");
   if (tablePeaks->open() != success) return fail;

   tableConfig = new cDbTable(connection, "config");
   if (tableConfig->open() != success) return fail;

   tableSensorAlert = new cDbTable(connection, "sensoralert");
   if (tableSensorAlert->open() != success) return fail;

   tableUsers = new cDbTable(connection, "users");
   if (tableUsers->open() != success) return fail;

   tableGroups = new cDbTable(connection, "groups");
   if (tableGroups->open() != success) return fail;

   tableDashboards = new cDbTable(connection, "dashboards");
   if (tableDashboards->open() != success) return fail;

   tableDashboardWidgets = new cDbTable(connection, "dashboardwidgets");
   if (tableDashboardWidgets->open() != success) return fail;

   tableHaspPages = new cDbTable(connection, "hasppages");
   if (tableHaspPages->open() != success) return fail;

   tableHaspPageWidgets = new cDbTable(connection, "hasppagewidgets");
   if (tableHaspPageWidgets->open() != success) return fail;

   tableHtmlWidgets = new cDbTable(connection, "htmlwidgets");
   if (tableHtmlWidgets->open() != success) return fail;

   tableGpsTours = new cDbTable(connection, "gpstours");
   if (tableGpsTours->open() != success) return fail;

   tableGpsTourEvents = new cDbTable(connection, "gpstourevents");
   if (tableGpsTourEvents->open() != success) return fail;

   tableActivities = new cDbTable(connection, "activities");
   if (tableActivities->open(1 /*allow alter*/) != success) return fail;

   tableActivityTracks = new cDbTable(connection, "activitytracks");
   if (tableActivityTracks->open() != success) return fail;

   tableSchemaConf = new cDbTable(connection, "schemaconf");
   if (tableSchemaConf->open() != success) return fail;

   tableHomeMatic = new cDbTable(connection, "homematic");
   if (tableHomeMatic->open() != success) return fail;

   tableP4Errors = new cDbTable(connection, "p4errors");
   if (tableP4Errors->open() != success) return fail;

   tableP4Pellets = new cDbTable(connection, "p4pellets");
   if (tableP4Pellets->open() != success) return fail;

   tableIoStates = new cDbTable(connection, "iostates");
   if (tableIoStates->open() != success) return fail;

   // prepare statements

   selectTableStatistic = new cDbStatement(tableTableStatistics);

   selectTableStatistic->build("select ");
   selectTableStatistic->bindAllOut();
   selectTableStatistic->build(" from %s where ", tableTableStatistics->quotedTableName());
   selectTableStatistic->bind("SCHEMA", cDBS::bndIn | cDBS::bndSet);
   selectTableStatistic->build(" order by (data_length + index_length) desc");

   status += selectTableStatistic->prepare();

   // ------------------

   selectActiveValueFacts = new cDbStatement(tableValueFacts);

   selectActiveValueFacts->build("select ");
   selectActiveValueFacts->bindAllOut();
   selectActiveValueFacts->build(" from %s where", tableValueFacts->quotedTableName());
   selectActiveValueFacts->build(" state = 'A' or record = 'A'");
   selectActiveValueFacts->build(" order by type, address");

   status += selectActiveValueFacts->prepare();

   // ------------------

   selectValueFactsByType = new cDbStatement(tableValueFacts);

   selectValueFactsByType->build("select ");
   selectValueFactsByType->bindAllOut();
   selectValueFactsByType->build(" from %s where ", tableValueFacts->quotedTableName());
   selectValueFactsByType->bind("TYPE", cDBS::bndIn | cDBS::bndSet);

   status += selectValueFactsByType->prepare();

   // ------------------

   selectValueFactsByTypeAndName = new cDbStatement(tableValueFacts);

   selectValueFactsByTypeAndName->build("select ");
   selectValueFactsByTypeAndName->bindAllOut();
   selectValueFactsByTypeAndName->build(" from %s where ", tableValueFacts->quotedTableName());
   selectValueFactsByTypeAndName->bind("TYPE", cDBS::bndIn | cDBS::bndSet);
   selectValueFactsByTypeAndName->bind("NAME", cDBS::bndIn | cDBS::bndSet, " and ");

   status += selectValueFactsByTypeAndName->prepare();

   // ------------------

   selectMaxValueFactsByType = new cDbStatement(tableValueFacts);

   selectMaxValueFactsByType->build("select ");
   selectMaxValueFactsByType->bind("ADDRESS", cDBS::bndOut, "max(");
   selectMaxValueFactsByType->build(") from %s where ", tableValueFacts->quotedTableName());
   selectMaxValueFactsByType->bind("TYPE", cDBS::bndIn | cDBS::bndSet);

   status += selectMaxValueFactsByType->prepare();

   // ------------------

   selectAllValueFacts = new cDbStatement(tableValueFacts);

   selectAllValueFacts->build("select ");
   selectAllValueFacts->bindAllOut();
   selectAllValueFacts->build(" from %s", tableValueFacts->quotedTableName());

   status += selectAllValueFacts->prepare();

   // ------------------
   // select all config items of this instance (in display order)

   selectAllConfig = new cDbStatement(tableConfig);

   selectAllConfig->build("select ");
   selectAllConfig->bindAllOut();
   selectAllConfig->build(" from %s where ", tableConfig->quotedTableName());
   selectAllConfig->bind("OWNER", cDBS::bndIn | cDBS::bndSet);
   selectAllConfig->build(" order by ord, category, name");

   status += selectAllConfig->prepare();

   // ------------------
   // select all users

   selectAllUser = new cDbStatement(tableUsers);

   selectAllUser->build("select ");
   selectAllUser->bindAllOut();
   selectAllUser->build(" from %s", tableUsers->quotedTableName());

   status += selectAllUser->prepare();

   // ------------------
   // Groups

   selectAllGroups = new cDbStatement(tableGroups);

   selectAllGroups->build("select ");
   selectAllGroups->bindAllOut();
   selectAllGroups->build(" from %s", tableGroups->quotedTableName());

   status += selectAllGroups->prepare();

   // ------------------
   // select max(time) from samples

   selectMaxTime = new cDbStatement(tableSamples);

   selectMaxTime->build("select ");
   selectMaxTime->bind("TIME", cDBS::bndOut, "max(");
   selectMaxTime->build(") from %s", tableSamples->quotedTableName());

   status += selectMaxTime->prepare();

   // ------------------
   // select max(time) of specific sensor from samples

   selectSensorMaxTime = new cDbStatement(tableSamples);

   selectSensorMaxTime->build("select ");
   selectSensorMaxTime->bind("TIME", cDBS::bndOut, "max(");
   selectSensorMaxTime->build(") from %s where ", tableSamples->quotedTableName());
   selectSensorMaxTime->bind("TYPE", cDBS::bndIn | cDBS::bndSet);
   selectSensorMaxTime->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet, " and ");
   selectSensorMaxTime->build(" having max(time) is not null");  // verhindert Rückgabe von NULL statt keiner row

   status += selectSensorMaxTime->prepare();

   // ------------------
   // select samples for chart data
   // ein sample avg / 5 Minuten

   rangeFrom.setField(&rangeFromDef);
   rangeTo.setField(&rangeToDef);
   xmlTime.setField(&xmlTimeDef);
   avgValue.setField(&avgValueDef);
   minValue.setField(&minValueDef);
   maxValue.setField(&maxValueDef);
   segStart.setField(&segStartDef);
   segEnd.setField(&segEndDef);
   segText.setField(&segTextDef);
   // the chart selects: 'aggregate in ('A', 'S')' (all there are) completes the primary key (address, type,
   //   aggregate, time) -> range access on it instead of an index merge (bar chart of a year 0.9 s -> 0.2 s)

   selectSamplesRange = new cDbStatement(tableSamples);

   selectSamplesRange->build("select ");
   selectSamplesRange->bind("ADDRESS", cDBS::bndOut);
   selectSamplesRange->bind("TYPE", cDBS::bndOut, ", ");
   selectSamplesRange->bindTextFree("date_format(time, '%Y-%m-%dT%H:%i')", &xmlTime, ", ", cDBS::bndOut);
   selectSamplesRange->bindTextFree("avg(value)", &avgValue, ", ", cDBS::bndOut);
   selectSamplesRange->bindTextFree("min(value)", &minValue, ", ", cDBS::bndOut);
   selectSamplesRange->bindTextFree("max(value)", &maxValue, ", ", cDBS::bndOut);
   selectSamplesRange->build(" from %s where aggregate in ('A', 'S') and ", tableSamples->quotedTableName());
   selectSamplesRange->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
   selectSamplesRange->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
   selectSamplesRange->bindCmp(0, "TIME", &rangeFrom, ">=", " and ");
   selectSamplesRange->bindCmp(0, "TIME", &rangeTo, "<=", " and ");
   selectSamplesRange->build(" group by date(time), ((60/5) * hour(time) + floor(minute(time)/5))");
   selectSamplesRange->build(" order by time");

   status += selectSamplesRange->prepare();

   // ------------------
   // select samples for chart data (for dashboard widget and rage > 15)
   // ein sample avg / Stunde

   selectSamplesRange60 = new cDbStatement(tableSamples);

   selectSamplesRange60->build("select ");
   selectSamplesRange60->bind("ADDRESS", cDBS::bndOut);
   selectSamplesRange60->bind("TYPE", cDBS::bndOut, ", ");
   selectSamplesRange60->bindTextFree("date_format(time, '%Y-%m-%dT%H:%i')", &xmlTime, ", ", cDBS::bndOut);
   selectSamplesRange60->bindTextFree("avg(value)", &avgValue, ", ", cDBS::bndOut);
   selectSamplesRange60->bindTextFree("min(value)", &minValue, ", ", cDBS::bndOut);
   selectSamplesRange60->bindTextFree("max(value)", &maxValue, ", ", cDBS::bndOut);
   selectSamplesRange60->build(" from %s where aggregate in ('A', 'S') and ", tableSamples->quotedTableName());
   selectSamplesRange60->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
   selectSamplesRange60->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
   selectSamplesRange60->bindCmp(0, "TIME", &rangeFrom, ">=", " and ");
   selectSamplesRange60->bindCmp(0, "TIME", &rangeTo, "<=", " and ");
   selectSamplesRange60->build(" group by date(time), ((60/60) * hour(time) + floor(minute(time)/60))");
   selectSamplesRange60->build(" order by time");

   status += selectSamplesRange60->prepare();

   // ------------------
   // select samples for chart data
   // ein sample avg / 360 Minuten (6 Stunden)

   selectSamplesRange360 = new cDbStatement(tableSamples);

   selectSamplesRange360->build("select ");
   selectSamplesRange360->bind("ADDRESS", cDBS::bndOut);
   selectSamplesRange360->bind("TYPE", cDBS::bndOut, ", ");
   selectSamplesRange360->bindTextFree("date_format(time, '%Y-%m-%dT%H:%i')", &xmlTime, ", ", cDBS::bndOut);
   selectSamplesRange360->bindTextFree("avg(value)", &avgValue, ", ", cDBS::bndOut);
   selectSamplesRange360->bindTextFree("min(value)", &minValue, ", ", cDBS::bndOut);
   selectSamplesRange360->bindTextFree("max(value)", &maxValue, ", ", cDBS::bndOut);
   selectSamplesRange360->build(" from %s where aggregate in ('A', 'S') and ", tableSamples->quotedTableName());
   selectSamplesRange360->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
   selectSamplesRange360->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
   selectSamplesRange360->bindCmp(0, "TIME", &rangeFrom, ">=", " and ");
   selectSamplesRange360->bindCmp(0, "TIME", &rangeTo, "<=", " and ");
   selectSamplesRange360->build(" group by date(time), floor(hour(time)/6)");
   selectSamplesRange360->build(" order by time");

   status += selectSamplesRange360->prepare();

   // ------------------
   // select samples of text sensors (e.g. the state of the heating) for chart data:
   //   the segments of the same state, no average (the value is a code, the mean of two states is none)
   //   - the state by the text, by the value if there is none (old aggregated samples have averaged values but the text)
   //   - a new segment at a change of the state and after a gap of more than 20 minutes (no data)
   //   -> start, end (time of the last sample), value, text

   selectSamplesSegments = new cDbStatement(tableSamples);

   const char* segState {"coalesce(nullif(text, ''), cast(round(value) as char))"};

   selectSamplesSegments->build("select ");
   selectSamplesSegments->bindTextFree("date_format(min(time), '%Y-%m-%dT%H:%i:%s')", &segStart, "", cDBS::bndOut);
   selectSamplesSegments->bindTextFree("date_format(max(time), '%Y-%m-%dT%H:%i:%s')", &segEnd, ", ", cDBS::bndOut);
   selectSamplesSegments->bindTextFree("round(max(value))", &maxValue, ", ", cDBS::bndOut);
   selectSamplesSegments->bindTextFree("max(state)", &segText, ", ", cDBS::bndOut);
   selectSamplesSegments->build(" from (select time, value, state, sum(chg) over (order by time) grp");
   selectSamplesSegments->build(" from (select time, value, %s state,", segState);
   selectSamplesSegments->build(" case when lag(%s) over (order by time) <=> %s", segState, segState);
   selectSamplesSegments->build(" and timestampdiff(second, lag(time) over (order by time), time) <= 1200 then 0 else 1 end chg");
   selectSamplesSegments->build(" from %s where aggregate in ('A', 'S') and ", tableSamples->quotedTableName());
   selectSamplesSegments->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
   selectSamplesSegments->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
   selectSamplesSegments->bindCmp(0, "TIME", &rangeFrom, ">=", " and ");
   selectSamplesSegments->bindCmp(0, "TIME", &rangeTo, "<=", " and ");
   selectSamplesSegments->build(") s) g group by grp order by min(time)");

   status += selectSamplesSegments->prepare();

   // ------------------
   // select samples for the bar chart widget, one bar per unit (hour, day, week, month)
   //  selectSamplesBar:       avg / max of all samples of the bar
   //  selectSamplesBarDayMax: sum of the day values for counters which grow over the day like
   //                          'Heizen / Tag' or the kWh of the day; the end value of the day is
   //                          its maximum - also if the counter of the device resets some minutes
   //                          before midnight (clock of the boiler), the last sample would be 0 then
   //
   // select address, type, date_format(time, '%Y-%m-01'), sum(value) from
   //   (select address, type, min(time) time, max(value) value from samples
   //      where address = ? and type = ? and time >= ? and time <= ? group by date(time)) t
   //   group by date_format(time, '%Y-%m-01') order by min(time);

   for (uint u = 0; u < barUnitCount; u++)
   {
      const char* expr = barUnitExpression((BarUnit)u);

      selectSamplesBar[u] = new cDbStatement(tableSamples);

      selectSamplesBar[u]->build("select ");
      selectSamplesBar[u]->bind("ADDRESS", cDBS::bndOut);
      selectSamplesBar[u]->bind("TYPE", cDBS::bndOut, ", ");
      selectSamplesBar[u]->bindTextFree(expr, &xmlTime, ", ", cDBS::bndOut);
      selectSamplesBar[u]->bindTextFree("avg(value)", &avgValue, ", ", cDBS::bndOut);
      selectSamplesBar[u]->bindTextFree("max(value)", &maxValue, ", ", cDBS::bndOut);
      selectSamplesBar[u]->build(" from %s where aggregate in ('A', 'S') and ", tableSamples->quotedTableName());
      selectSamplesBar[u]->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
      selectSamplesBar[u]->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
      selectSamplesBar[u]->bindCmp(0, "TIME", &rangeFrom, ">=", " and ");
      selectSamplesBar[u]->bindCmp(0, "TIME", &rangeTo, "<=", " and ");
      selectSamplesBar[u]->build(" group by %s", expr);
      selectSamplesBar[u]->build(" order by min(time)");

      status += selectSamplesBar[u]->prepare();

      if (u == buHour)
         continue;     // the sum of the day values needs at least days

      selectSamplesBarDayMax[u] = new cDbStatement(tableSamples);

      selectSamplesBarDayMax[u]->build("select ");
      selectSamplesBarDayMax[u]->bind("ADDRESS", cDBS::bndOut);
      selectSamplesBarDayMax[u]->bind("TYPE", cDBS::bndOut, ", ");
      selectSamplesBarDayMax[u]->bindTextFree(expr, &xmlTime, ", ", cDBS::bndOut);
      selectSamplesBarDayMax[u]->bindTextFree("sum(value)", &maxValue, ", ", cDBS::bndOut);
      selectSamplesBarDayMax[u]->build(" from (select address, type, min(time) time, max(value) value from %s where aggregate in ('A', 'S') and ",
                                       tableSamples->quotedTableName());
      selectSamplesBarDayMax[u]->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
      selectSamplesBarDayMax[u]->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
      selectSamplesBarDayMax[u]->bindCmp(0, "TIME", &rangeFrom, ">=", " and ");
      selectSamplesBarDayMax[u]->bindCmp(0, "TIME", &rangeTo, "<=", " and ");
      selectSamplesBarDayMax[u]->build(" group by date(time)) t");
      selectSamplesBarDayMax[u]->build(" group by %s", expr);
      selectSamplesBarDayMax[u]->build(" order by min(time)");

      status += selectSamplesBarDayMax[u]->prepare();
   }

   // ------------------

   selectAllIoStates = new cDbStatement(tableIoStates);

   selectAllIoStates->build("select ");
   selectAllIoStates->bindAllOut();
   selectAllIoStates->build(" from %s", tableIoStates->quotedTableName());

   status += selectAllIoStates->prepare();

   // ------------------

   // ------------------

   selectSensorAlerts = new cDbStatement(tableSensorAlert);

   selectSensorAlerts->build("select ");
   selectSensorAlerts->bindAllOut();
   selectSensorAlerts->build(" from %s where state = 'A'", tableSensorAlert->quotedTableName());
   selectSensorAlerts->bind("KIND", cDBS::bndIn | cDBS::bndSet, " and ");

   status += selectSensorAlerts->prepare();

   // ------------------

   selectAllSensorAlerts = new cDbStatement(tableSensorAlert);

   selectAllSensorAlerts->build("select ");
   selectAllSensorAlerts->bindAllOut();
   selectAllSensorAlerts->build(" from %s", tableSensorAlert->quotedTableName());

   status += selectAllSensorAlerts->prepare();

   // ------------------
   // select * from samples      (for alertCheck)
   //    where type = ? and address = ?
   //     and time <= ?
   //     and time > ?

   rangeEnd.setField(&rangeEndDef);

   selectSampleInRange = new cDbStatement(tableSamples);

   selectSampleInRange->build("select ");
   selectSampleInRange->bind("ADDRESS", cDBS::bndOut);
   selectSampleInRange->bind("TYPE", cDBS::bndOut, ", ");
   selectSampleInRange->bind("TIME", cDBS::bndOut, ", ");
   selectSampleInRange->bind("VALUE", cDBS::bndOut, ", ");
   selectSampleInRange->build(" from %s where ", tableSamples->quotedTableName());
   selectSampleInRange->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
   selectSampleInRange->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
   selectSampleInRange->bindCmp(0, &rangeEnd, "<=", " and ");
   selectSampleInRange->bindCmp(0, "TIME", 0, ">", " and ");
   selectSampleInRange->build(" order by time");

   status += selectSampleInRange->prepare();

   // ------------------

   selectDashboards = new cDbStatement(tableDashboards);

   selectDashboards->build("select ");
   selectDashboards->bindAllOut();
   selectDashboards->build(" from %s order by ord", tableDashboards->quotedTableName());

   status += selectDashboards->prepare();

   // ------------------

   selectDashboardById = new cDbStatement(tableDashboards);

   selectDashboardById->build("select ");
   selectDashboardById->bind("ID", cDBS::bndOut);
   selectDashboardById->build(" from %s where ", tableDashboards->quotedTableName());
   selectDashboardById->bind("TITLE", cDBS::bndIn | cDBS::bndSet);

   status += selectDashboardById->prepare();

   // ------------------

   selectDashboardWidgetsFor = new cDbStatement(tableDashboardWidgets);

   selectDashboardWidgetsFor->build("select ");
   selectDashboardWidgetsFor->bindAllOut();
   selectDashboardWidgetsFor->build(" from %s where ", tableDashboardWidgets->quotedTableName());
   selectDashboardWidgetsFor->bind("DASHBOARDID", cDBS::bndIn | cDBS::bndSet);
   selectDashboardWidgetsFor->build(" order by ord");

   status += selectDashboardWidgetsFor->prepare();

   // ------------------

   selectHaspPages = new cDbStatement(tableHaspPages);

   selectHaspPages->build("select ");
   selectHaspPages->bindAllOut();
   selectHaspPages->build(" from %s order by ord", tableHaspPages->quotedTableName());

   status += selectHaspPages->prepare();

   // ------------------

   selectAllHtmlWidgets = new cDbStatement(tableHtmlWidgets);

   selectAllHtmlWidgets->build("select ");
   selectAllHtmlWidgets->bindAllOut();
   selectAllHtmlWidgets->build(" from %s order by name", tableHtmlWidgets->quotedTableName());

   status += selectAllHtmlWidgets->prepare();

   // ------------------
   // all GPS tours, newest first

   selectGpsTours = new cDbStatement(tableGpsTours);

   selectGpsTours->build("select ");
   selectGpsTours->bindAllOut();
   selectGpsTours->build(" from %s order by starttime desc", tableGpsTours->quotedTableName());

   status += selectGpsTours->prepare();

   // the events (fuel, toll, ...) of one tour

   selectGpsTourEvents = new cDbStatement(tableGpsTourEvents);

   selectGpsTourEvents->build("select ");
   selectGpsTourEvents->bindAllOut();
   selectGpsTourEvents->build(" from %s where ", tableGpsTourEvents->quotedTableName());
   selectGpsTourEvents->bind("TOURID", cDBS::bndIn | cDBS::bndSet);
   selectGpsTourEvents->build(" order by time");

   status += selectGpsTourEvents->prepare();

   // all fuel stops (of all tours and the standalone ones) in time order

   selectGpsFuelEvents = new cDbStatement(tableGpsTourEvents);

   selectGpsFuelEvents->build("select ");
   selectGpsFuelEvents->bindAllOut();
   selectGpsFuelEvents->build(" from %s where type = 'fuel' order by time", tableGpsTourEvents->quotedTableName());

   status += selectGpsFuelEvents->prepare();

   // ------------------
   // Garmin activities, newest first

   selectActivities = new cDbStatement(tableActivities);

   selectActivities->build("select ");
   selectActivities->bindAllOut();
   selectActivities->build(" from %s order by starttime desc", tableActivities->quotedTableName());

   status += selectActivities->prepare();

   // the activities with a stored track (cache flag in the list)

   selectActivityTrackIds = new cDbStatement(tableActivityTracks);

   selectActivityTrackIds->build("select ");
   selectActivityTrackIds->bind("GARMINID", cDBS::bndOut);
   selectActivityTrackIds->build(" from %s where track is not null and track <> ''", tableActivityTracks->quotedTableName());

   status += selectActivityTrackIds->prepare();

   // ------------------
   // recorded GPS points (tour samples GPS:0x0a, aggregate 'T') of a time range

   gpsTourFrom.setField(tableSamples->getField("TIME"));
   gpsTourTo.setField(tableSamples->getField("TIME"));

   selectGpsTourSamples = new cDbStatement(tableSamples);

   selectGpsTourSamples->build("select ");
   selectGpsTourSamples->bind("TIME", cDBS::bndOut);
   selectGpsTourSamples->bind("TEXT", cDBS::bndOut, ", ");
   selectGpsTourSamples->build(" from %s where ", tableSamples->quotedTableName());
   selectGpsTourSamples->bind("ADDRESS", cDBS::bndIn | cDBS::bndSet);
   selectGpsTourSamples->bind("TYPE", cDBS::bndIn | cDBS::bndSet, " and ");
   selectGpsTourSamples->bind("AGGREGATE", cDBS::bndIn | cDBS::bndSet, " and ");
   selectGpsTourSamples->bindCmp(0, "TIME", &gpsTourFrom, ">=", " and ");
   selectGpsTourSamples->bindCmp(0, "TIME", &gpsTourTo, "<=", " and ");
   selectGpsTourSamples->build(" order by time");

   status += selectGpsTourSamples->prepare();

   // ------------------

   selectHaspPageWidgetsFor = new cDbStatement(tableHaspPageWidgets);

   selectHaspPageWidgetsFor->build("select ");
   selectHaspPageWidgetsFor->bindAllOut();
   selectHaspPageWidgetsFor->build(" from %s where ", tableHaspPageWidgets->quotedTableName());
   selectHaspPageWidgetsFor->bind("PAGEID", cDBS::bndIn | cDBS::bndSet);
   selectHaspPageWidgetsFor->build(" order by pos");

   status += selectHaspPageWidgetsFor->prepare();

   // ------------------

   selectSchemaConfByState = new cDbStatement(tableSchemaConf);

   selectSchemaConfByState->build("select ");
   selectSchemaConfByState->bindAllOut();
   selectSchemaConfByState->build(" from %s where ", tableSchemaConf->quotedTableName());
   selectSchemaConfByState->bind("STATE", cDBS::bndIn | cDBS::bndSet);

   status += selectSchemaConfByState->prepare();

   // ------------------

   selectAllSchemaConf = new cDbStatement(tableSchemaConf);

   selectAllSchemaConf->build("select ");
   selectAllSchemaConf->bindAllOut();
   selectAllSchemaConf->build(" from %s", tableSchemaConf->quotedTableName());

   status += selectAllSchemaConf->prepare();

   // ------------------

   if (status == success)
      tell(eloDb, "Connection to database established");

   int gCount {0};

   if (connection->query(gCount, "select * from `groups`") == success)
   {
      if (!gCount)
      {
         connection->query("insert into `groups` set name='Heizung'");
         connection->query("update valuefacts set groupid = 1 where groupid is null or groupid = 0");
      }
   }

   // ------------------

   selectHomeMaticByUuid = new cDbStatement(tableHomeMatic);

   selectHomeMaticByUuid->build("select ");
   selectHomeMaticByUuid->bindAllOut();
   selectHomeMaticByUuid->build(" from %s where ", tableHomeMatic->quotedTableName());
   selectHomeMaticByUuid->bind("UUID", cDBS::bndIn | cDBS::bndSet);

   status += selectHomeMaticByUuid->prepare();

   selectAllHomeMatic = new cDbStatement(tableHomeMatic);

   selectAllHomeMatic->build("select ");
   selectAllHomeMatic->bindAllOut();
   selectAllHomeMatic->build(" from %s", tableHomeMatic->quotedTableName());

   status += selectAllHomeMatic->prepare();

   // the error list of the S 3200 (p4service.c)

   selectP4ErrorByKey = new cDbStatement(tableP4Errors);

   selectP4ErrorByKey->build("select ");
   selectP4ErrorByKey->bindAllOut();
   selectP4ErrorByKey->build(" from %s where ", tableP4Errors->quotedTableName());
   selectP4ErrorByKey->bind("NUMBER", cDBS::bndIn | cDBS::bndSet);
   selectP4ErrorByKey->bind("TIME1", cDBS::bndIn | cDBS::bndSet, " and ");

   status += selectP4ErrorByKey->prepare();

   selectP4PendingErrors = new cDbStatement(tableP4Errors);

   selectP4PendingErrors->build("select ");
   selectP4PendingErrors->bindAllOut();
   selectP4PendingErrors->build(" from %s where %s <> 'quittiert' and (%s <= 0 or %s is null) order by %s",
                                tableP4Errors->quotedTableName(),
                                tableP4Errors->getField("STATE")->getQuotedDbName(),
                                tableP4Errors->getField("MAILCNT")->getQuotedDbName(),
                                tableP4Errors->getField("MAILCNT")->getQuotedDbName(),
                                tableP4Errors->getField("TIME1")->getQuotedDbName());

   status += selectP4PendingErrors->prepare();

   selectAllP4Errors = new cDbStatement(tableP4Errors);

   selectAllP4Errors->build("select ");
   selectAllP4Errors->bindAllOut();
   selectAllP4Errors->build(" from %s order by %s desc", tableP4Errors->quotedTableName(),
                            tableP4Errors->getField("TIME1")->getQuotedDbName());

   status += selectAllP4Errors->prepare();

   selectAllP4Pellets = new cDbStatement(tableP4Pellets);

   selectAllP4Pellets->build("select ");
   selectAllP4Pellets->bindAllOut();
   selectAllP4Pellets->build(" from %s order by %s", tableP4Pellets->quotedTableName(),
                             tableP4Pellets->getField("TIME")->getQuotedDbName());

   status += selectAllP4Pellets->prepare();

   // the state of the S 3200 of today (duration of the states, p4service.c)

   selectP4StateSamples = new cDbStatement(tableSamples);

   selectP4StateSamples->build("select ");
   selectP4StateSamples->bindAllOut();
   selectP4StateSamples->build(" from %s where %s = 'P4UD' and %s = 1 and %s is not null and date(%s) = curdate() order by %s",
                               tableSamples->quotedTableName(),
                               tableSamples->getField("TYPE")->getQuotedDbName(),
                               tableSamples->getField("ADDRESS")->getQuotedDbName(),
                               tableSamples->getField("TEXT")->getQuotedDbName(),
                               tableSamples->getField("TIME")->getQuotedDbName(),
                               tableSamples->getField("TIME")->getQuotedDbName());

   status += selectP4StateSamples->prepare();

   /*
   // patch dashboars widget options to default (once)
   tableDashboardWidgets->clear();
   tableDashboardWidgets->setValue("DASHBOARDID", 5);
   for (bool f = selectDashboardWidgetsFor->find(); f; f = selectDashboardWidgetsFor->fetch())
   {
      if (tableDashboardWidgets->hasValue("TYPE", "DZL"))
      {
         tableValueFacts->clear();
         tableValueFacts->setValue("TYPE", tableDashboardWidgets->getStrValue("TYPE"));
         tableValueFacts->setValue("ADDRESS", tableDashboardWidgets->getIntValue("ADDRESS"));

         if (tableValueFacts->find())
         {
            json_t* jDefaults {json_object()};
            widgetDefaults2Json(jDefaults, tableValueFacts->getStrValue("TYPE"),
                                tableValueFacts->getStrValue("UNIT"), "",
                                tableValueFacts->getIntValue("ADDRESS"));
            char* opts = json_dumps(jDefaults, JSON_REAL_PRECISION(4));
            tell(eloAlways, "PATCH: %s/%ld to '%s'", tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"), opts);
            tableDashboardWidgets->setValue("WIDGETOPTS", opts);
            tableDashboardWidgets->store();
            free(opts);
            json_decref(jDefaults);
         }
         tableValueFacts->reset();
      }
   }
   selectDashboardWidgetsFor->freeResult();
   */

   int count {0};

   // -------------------
   // HTML widget templates delivered with homectld (before the default dashboards, they reference them by name)

   importHtmlWidgetTemplates();

   // -------------------
   // create at least one dashboard

   count = 0;
   tableDashboards->countWhere("1=1", count);

   if (!count && loadDefaultDashboards() > 0)
      count = 1;

   if (!count)
   {
      tell(eloInfo, "Starting with empty dashboard");
      tableDashboards->setValue("TITLE", "");
      tableDashboards->setValue("SYMBOL", "mdi:mdi-home");
      tableDashboards->store();
   }

   return status;
}

//***************************************************************************
// Import HTML Widget Templates
//   the templates delivered with homectld: <confDir>/htmlWidgetTemplates.json, the format of
//   the export of the WEBIF { "type": "homectld-htmlwidgets", "version": 1, "snippets": [...] }
//   matched by name: missing ones are created, changed ones updated, all of them read only
//   (READONLY = 1, only to duplicate in the WEBIF); a template removed from the file stays,
//   editable again; an editable one of the same name is taken over (its id and so its widgets
//   stay), the defaults which change are copied to the widgets relying on them
//   development instance (DEVEL_INSTANCE): the delivered templates are editable in the WEBIF,
//   changed ones are kept (not overwritten by the file)
//***************************************************************************

int HomeCtl::importHtmlWidgetTemplates()
{
   char* path {};
   asprintf(&path, "%s/htmlWidgetTemplates.json", confDir);

   if (!fileExists(path))
   {
      free(path);
      return done;
   }

   json_t* jData {jsonLoadFile(path)};
   const json_t* jList {!jData ? nullptr : json_is_array(jData) ? jData : getObjectFromJson(jData, "snippets")};

   if (!json_is_array(jList))
   {
      tell(eloAlways, "Error: No HTML widget templates found in '%s', ignoring", path);
      json_decref(jData);
      free(path);
      return fail;
   }

   // the existing snippets by name

   struct Snippet
   {
      long id {na};
      bool readonly {false};
      std::string kind;
      std::string code;
      std::string css;
      std::string parameters;
   };

   std::map<std::string,Snippet> existing;

   tableHtmlWidgets->clear();

   for (bool f = selectAllHtmlWidgets->find(); f; f = selectAllHtmlWidgets->fetch())
   {
      Snippet& snippet {existing[tableHtmlWidgets->getStrValue("NAME")]};

      snippet.id = tableHtmlWidgets->getIntValue("ID");
      snippet.readonly = tableHtmlWidgets->getIntValue("READONLY") == 1;
      snippet.kind = tableHtmlWidgets->getStrValue("KIND");
      snippet.code = tableHtmlWidgets->getStrValue("CODE");
      snippet.css = tableHtmlWidgets->getStrValue("CSS");
      snippet.parameters = tableHtmlWidgets->getStrValue("PARAMETERS");
   }

   selectAllHtmlWidgets->freeResult();

   std::set<std::string> names;
   int created {0};
   int updated {0};
   size_t index {0};
   json_t* jSnippet {};

   json_array_foreach(jList, index, jSnippet)
   {
      const char* name {getStringFromJson(jSnippet, "name", "")};

      if (isEmpty(name) || names.count(name))
         continue;

      names.insert(name);

      std::string kind {getStringFromJson(jSnippet, "kind", "html")};
      const char* code {getStringFromJson(jSnippet, "code", "")};
      const char* css {getStringFromJson(jSnippet, "css", "")};
      json_t* jParameters {getObjectFromJson(jSnippet, "parameters")};
      bool hasParameters {jParameters && json_is_object(jParameters) && json_object_size(jParameters)};
      char* parameters {hasParameters ? json_dumps(jParameters, JSON_COMPACT) : strdup("")};

      auto it {existing.find(name)};

      if (it != existing.end())
      {
         const Snippet& old {it->second};
         json_t* jOld {jsonLoad(old.parameters.c_str(), 0, true)};
         bool sameParameters {(!hasParameters && (!jOld || !json_object_size(jOld))) ||
                              (hasParameters && jOld && json_equal(jOld, jParameters))};

         if (old.readonly && old.kind == kind && old.code == code && old.css == css && sameParameters)
         {
            json_decref(jOld);
            free(parameters);
            continue;                    // unchanged
         }

         if (old.readonly && develInstance)
         {
            tell(eloAlways, "HTML widget template '%s' differs from '%s', kept (DEVEL_INSTANCE) - "
                 "'Export Auslieferung' writes the file for the repository", name, path);
            json_decref(jOld);
            free(parameters);
            continue;                    // edited in the WEBIF of the development instance
         }

         if (!sameParameters)
            htmlWidgetDefaultsToWidgets(old.id, jOld, hasParameters ? jParameters : nullptr);

         json_decref(jOld);

         tableHtmlWidgets->clear();
         tableHtmlWidgets->setValue("ID", old.id);
         tableHtmlWidgets->find();
         tell(eloAlways, "HTML widget template '%s' %s", name, old.readonly ? "updated" : "taken over as delivered template");
         updated++;
      }
      else
      {
         tableHtmlWidgets->clear();
         tell(eloAlways, "HTML widget template '%s' created", name);
         created++;
      }

      tableHtmlWidgets->setValue("NAME", name);
      tableHtmlWidgets->setValue("KIND", kind.c_str());
      tableHtmlWidgets->setValue("CODE", code);
      tableHtmlWidgets->setValue("CSS", css);
      tableHtmlWidgets->setValue("PARAMETERS", parameters);
      tableHtmlWidgets->setValue("READONLY", 1L);
      tableHtmlWidgets->store();
      tableHtmlWidgets->reset();

      free(parameters);
   }

   // removed from the file -> editable again

   for (const auto& [name, snippet] : existing)
   {
      if (!snippet.readonly || names.count(name))
         continue;

      tableHtmlWidgets->clear();
      tableHtmlWidgets->setValue("ID", snippet.id);

      if (tableHtmlWidgets->find())
      {
         tableHtmlWidgets->setValue("READONLY", 0L);
         tableHtmlWidgets->update();
         tell(eloAlways, "HTML widget template '%s' no longer delivered, editable now", name.c_str());
      }

      tableHtmlWidgets->reset();
   }

   tell(eloInfo, "HTML widget templates of '%s': %d created, %d updated", path, created, updated);

   json_decref(jData);
   free(path);

   return success;
}

//***************************************************************************
// HTML Widget Defaults To Widgets
//   defaults of a template which change (jOld -> jNew) are copied into the params of the
//   widgets using the template (widgettype 18, 'snippet') which don't set them themselves -
//   so these widgets keep their sensors / texts (e.g. host specific defaults replaced by
//   neutral ones of the delivered template)
//***************************************************************************

int HomeCtl::htmlWidgetDefaultsToWidgets(long snippetId, json_t* jOld, json_t* jNew)
{
   if (!jOld || !json_is_object(jOld) || !json_object_size(jOld))
      return done;

   struct Widget
   {
      long dashboardId {0};
      std::string type;
      long address {0};
      json_t* jOpts {};
   };

   std::vector<Widget> widgets;
   cDbStatement* select {new cDbStatement(tableDashboardWidgets)};

   select->build("select ");
   select->bindAllOut();
   select->build(" from %s", tableDashboardWidgets->quotedTableName());

   if (select->prepare() != success)
   {
      delete select;
      return fail;
   }

   tableDashboardWidgets->clear();

   for (bool f = select->find(); f; f = select->fetch())
   {
      json_t* jOpts {jsonLoad(tableDashboardWidgets->getStrValue("WIDGETOPTS"), 0, true)};

      if (jOpts && getIntFromJson(jOpts, "widgettype", na) == wtHtml && getIntFromJson(jOpts, "snippet", na) == snippetId)
         widgets.push_back({ tableDashboardWidgets->getIntValue("DASHBOARDID"), tableDashboardWidgets->getStrValue("TYPE"),
                             tableDashboardWidgets->getIntValue("ADDRESS"), jOpts });
      else
         json_decref(jOpts);
   }

   select->freeResult();
   delete select;

   for (auto& widget : widgets)
   {
      json_t* jParams {getObjectFromJson(widget.jOpts, "params")};
      int count {0};

      if (!jParams || !json_is_object(jParams))
      {
         jParams = json_object();
         json_object_set_new(widget.jOpts, "params", jParams);
      }

      const char* key {};
      json_t* jOldValue {};

      json_object_foreach(jOld, key, jOldValue)
      {
         const json_t* jNewValue {jNew ? json_object_get(jNew, key) : nullptr};

         if (!jNewValue || json_equal(jOldValue, jNewValue) || json_object_get(jParams, key))
            continue;                    // not used any more, unchanged or set by the widget

         json_object_set(jParams, key, jOldValue);
         count++;
      }

      if (count)
      {
         char* opts {json_dumps(widget.jOpts, JSON_REAL_PRECISION(4))};

         tableDashboardWidgets->clear();
         tableDashboardWidgets->setValue("DASHBOARDID", widget.dashboardId);
         tableDashboardWidgets->setValue("TYPE", widget.type.c_str());
         tableDashboardWidgets->setValue("ADDRESS", widget.address);

         if (tableDashboardWidgets->find())
         {
            tableDashboardWidgets->setValue("WIDGETOPTS", opts);
            tableDashboardWidgets->update();
            tell(eloAlways, "HTML widget %s:0x%02lx of dashboard %ld: %d default(s) of its template taken over",
                 widget.type.c_str(), widget.address, widget.dashboardId, count);
         }

         tableDashboardWidgets->reset();
         free(opts);
      }

      json_decref(widget.jOpts);
   }

   return done;
}

//***************************************************************************
// Load Default Dashboards
//   initially (no dashboard in the database) from <confDir>/defaultDashboards.json,
//   the format of the dashboard export of the WEBIF:
//   { "type": "homectld-dashboards", "version": 1,
//     "dashboards": [ { "title", "symbol", "group", "options": {...},
//                       "widgets": { "<type>:<address>": {...}, ... } }, ... ] }
//   HTML widgets: the snippet is assigned by 'snippetName' if a snippet with this name exists
//   returns the number of created dashboards
//***************************************************************************

int HomeCtl::loadDefaultDashboards()
{
   char* path {};
   asprintf(&path, "%s/defaultDashboards.json", confDir);

   if (!fileExists(path))
   {
      free(path);
      return 0;
   }

   json_t* jData {jsonLoadFile(path)};

   if (!jData)
   {
      free(path);
      return 0;
   }

   const json_t* jList {json_is_array(jData) ? jData : getObjectFromJson(jData, "dashboards")};

   if (!json_is_array(jList))
   {
      tell(eloAlways, "Error: No dashboards found in '%s', ignoring", path);
      json_decref(jData);
      free(path);
      return 0;
   }

   // snippets of HTML widgets by name

   std::map<std::string,long> snippetByName;
   tableHtmlWidgets->clear();

   for (bool f = selectAllHtmlWidgets->find(); f; f = selectAllHtmlWidgets->fetch())
      snippetByName[tableHtmlWidgets->getStrValue("NAME")] = tableHtmlWidgets->getIntValue("ID");

   selectAllHtmlWidgets->freeResult();

   int count {0};
   size_t index {0};
   json_t* jDashboard {};

   json_array_foreach(jList, index, jDashboard)
   {
      if (!json_is_object(jDashboard))
         continue;

      const char* title {getStringFromJson(jDashboard, "title", "")};
      const char* symbol {getStringFromJson(jDashboard, "symbol", "")};

      if (isEmpty(title) && isEmpty(symbol))
         continue;

      const json_t* jOptions {getObjectFromJson(jDashboard, "options")};
      char* options {json_is_object(jOptions) ? json_dumps(jOptions, JSON_REAL_PRECISION(4)) : nullptr};

      tableDashboards->clear();
      tableDashboards->setValue("TITLE", title);
      tableDashboards->setValue("SYMBOL", symbol);
      tableDashboards->setValue("GROUP", getIntFromJson(jDashboard, "group", 0));
      tableDashboards->setValue("ORDER", (long)index);
      tableDashboards->setValue("OPTS", !isEmpty(options) ? options : "{}");
      tableDashboards->store();
      free(options);

      long dashboardId {tableDashboards->getLastInsertId()};
      tableDashboards->reset();
      count++;

      // the widgets

      int ord {0};
      const char* key {};
      json_t* jWidgets {getObjectFromJson(jDashboard, "widgets")};

      if (json_is_object(jWidgets))
      {
         const json_t* jWidget {};

         json_object_foreach(jWidgets, key, jWidget)
         {
            auto tuple = split(key, ':');

            if (tuple.size() != 2)
            {
               tell(eloAlways, "Warning: Ignoring widget with invalid key '%s' of default dashboard '%s'", key, title);
               continue;
            }

            json_t* jOpts {json_is_object(jWidget) ? json_deep_copy(jWidget) : json_object()};
            const char* snippetName {getStringFromJson(jOpts, "snippetName")};

            if (snippetName)
            {
               auto it = snippetByName.find(snippetName);

               if (it != snippetByName.end())
                  json_object_set_new(jOpts, "snippet", json_integer(it->second));

               json_object_del(jOpts, "snippetName");
            }

            char* opts {json_dumps(jOpts, JSON_REAL_PRECISION(4))};

            tableDashboardWidgets->clear();
            tableDashboardWidgets->setValue("DASHBOARDID", dashboardId);
            tableDashboardWidgets->setValue("TYPE", tuple[0].c_str());
            tableDashboardWidgets->setValue("ADDRESS", strtoll(tuple[1].c_str(), nullptr, 0));
            tableDashboardWidgets->setValue("ORDER", ord++);
            tableDashboardWidgets->setValue("WIDGETOPTS", opts ? opts : "{}");
            tableDashboardWidgets->store();

            free(opts);
            json_decref(jOpts);
         }
      }

      tell(eloInfo, "Created default dashboard '%s' (%ld) with %d widgets", !isEmpty(title) ? title : symbol, dashboardId, ord);
   }

   tell(eloAlways, "Loaded %d default dashboard(s) from '%s'", count, path);

   json_decref(jData);
   free(path);

   return count;
}

int HomeCtl::exitDb()
{
   deconz.exitDb();
   freeAtHome.exitDb();

   delete tableTableStatistics;    tableTableStatistics = nullptr;
   delete tableSamples;            tableSamples = nullptr;
   delete tablePeaks;              tablePeaks = nullptr;
   delete tableValueFacts;         tableValueFacts = nullptr;
   delete tableConfig;             tableConfig = nullptr;
   delete tableUsers;              tableUsers = nullptr;
   delete tableGroups;             tableGroups = nullptr;
   delete tableSensorAlert;        tableSensorAlert = nullptr;
   delete tableDashboards;         tableDashboards = nullptr;
   delete tableDashboardWidgets;   tableDashboardWidgets = nullptr;
   delete tableHtmlWidgets;        tableHtmlWidgets = nullptr;
   delete tableSchemaConf;         tableSchemaConf = nullptr;
   delete tableHomeMatic;          tableHomeMatic = nullptr;
   delete tableP4Errors;           tableP4Errors = nullptr;
   delete tableP4Pellets;          tableP4Pellets = nullptr;
   delete tableIoStates;           tableIoStates = nullptr;

   delete selectTableStatistic;    selectTableStatistic = nullptr;
   delete selectAllGroups;         selectAllGroups = nullptr;
   delete selectActiveValueFacts;  selectActiveValueFacts = nullptr;
   delete selectValueFactsByType;  selectValueFactsByType = nullptr;
   delete selectMaxValueFactsByType;     selectMaxValueFactsByType = nullptr;
   delete selectValueFactsByTypeAndName; selectValueFactsByTypeAndName = nullptr;
   delete selectAllValueFacts;     selectAllValueFacts = nullptr;
   delete selectAllConfig;         selectAllConfig = nullptr;
   delete selectAllUser;           selectAllUser = nullptr;
   delete selectMaxTime;           selectMaxTime = nullptr;
   delete selectSensorMaxTime;     selectSensorMaxTime = nullptr;
   delete selectSamplesRange;      selectSamplesRange = nullptr;
   delete selectSamplesRange60;    selectSamplesRange60 = nullptr;
   delete selectSamplesRange360;   selectSamplesRange360 = nullptr;
   delete selectSamplesSegments;   selectSamplesSegments = nullptr;

   for (uint u = 0; u < barUnitCount; u++)
   {
      delete selectSamplesBar[u];        selectSamplesBar[u] = nullptr;
      delete selectSamplesBarDayMax[u]; selectSamplesBarDayMax[u] = nullptr;
   }

   delete selectSampleInRange;     selectSampleInRange = nullptr;
   delete selectSensorAlerts;      selectSensorAlerts = nullptr;
   delete selectAllIoStates;       selectAllIoStates = nullptr;
   delete selectAllSensorAlerts;   selectAllSensorAlerts = nullptr;
   delete selectDashboards;        selectDashboards = nullptr;
   delete selectDashboardById;     selectDashboardById = nullptr;
   delete selectSchemaConfByState; selectSchemaConfByState = nullptr;
   delete selectAllSchemaConf;     selectAllSchemaConf = nullptr;
   delete selectHomeMaticByUuid;   selectHomeMaticByUuid = nullptr;
   delete selectAllHomeMatic;      selectAllHomeMatic = nullptr;
   delete selectP4ErrorByKey;      selectP4ErrorByKey = nullptr;
   delete selectP4PendingErrors;   selectP4PendingErrors = nullptr;
   delete selectAllP4Errors;       selectAllP4Errors = nullptr;
   delete selectAllP4Pellets;      selectAllP4Pellets = nullptr;
   delete selectP4StateSamples;    selectP4StateSamples = nullptr;
   delete selectDashboardWidgetsFor; selectDashboardWidgetsFor = nullptr;
   delete selectHaspPages;         selectHaspPages = nullptr;
   delete selectAllHtmlWidgets;    selectAllHtmlWidgets = nullptr;
   delete selectHaspPageWidgetsFor; selectHaspPageWidgetsFor = nullptr;
   delete selectGpsTours;          selectGpsTours = nullptr;
   delete selectGpsTourEvents;     selectGpsTourEvents = nullptr;
   delete selectGpsFuelEvents;     selectGpsFuelEvents = nullptr;
   delete tableGpsTourEvents;      tableGpsTourEvents = nullptr;
   delete selectGpsTourSamples;    selectGpsTourSamples = nullptr;
   delete tableGpsTours;           tableGpsTours = nullptr;
   delete selectActivities;        selectActivities = nullptr;
   delete selectActivityTrackIds;  selectActivityTrackIds = nullptr;
   delete tableActivities;         tableActivities = nullptr;
   delete tableActivityTracks;     tableActivityTracks = nullptr;

   delete connection;              connection = nullptr;

   return done;
}

//***************************************************************************
// Read Configuration
//***************************************************************************

int HomeCtl::readConfiguration(bool initial)
{
   // init configuration

   if (argEloquence != eloAlways)
   {
      eloquence = argEloquence;
      argEloquence = eloAlways;
   }
   else
   {
      std::string elo;
      getConfigItem("eloquence", elo, "");
      eloquence = Elo::stringToEloquence(elo);
      tell(eloDetail, "Info: Eloquence configured to '%s' => 0x%04x", elo.c_str(), eloquence);
   }

   tell(eloAlways, "Info: Eloquence set to 0x%04x (%d)", eloquence, eloquence);

   getConfigItem("interval", interval, interval);
   getConfigItem("arduinoInterval", arduinoInterval, arduinoInterval);
   getConfigItem("webPort", webPort, webPort);
   getConfigItem("webUrl", webUrl);
   getConfigItem("webSSL", webSsl);
   getConfigItem("windyAppSpotID", windyAppSpotID, "5247411");
   getConfigItem("windyAppID", windyAppID, "");
   comboHistoryAdd("windyAppSpotID", windyAppSpotID.c_str());     // the current spot is a suggestion from the start

   std::string tmp;
   getConfigItem("schema", tmp);

   if (webUrl.empty() || webUrl.find(std::to_string(webPort)) == std::string::npos)
   {
      webUrl = std::string("http") + (webSsl ? "s" : "") + "://" + getFirstIp() + ":" + std::to_string(webPort);
      setConfigItem("webUrl", webUrl.c_str());
   }

   std::string addrs;
   getConfigItem("addrsDashboard", addrs, "");
   addrsDashboard = split(addrs, ',');

   vdrUpdateProxy();      // VDRs reachable by the proxy of the WEBIF (vdrproxy.c)

   getConfigItem("mail", sendMails, no);
   getConfigItem("mailScript", mailScript);
   getConfigItem("stateMailTo", stateMailTo);
   getConfigItem("errorMailTo", errorMailTo);

   getConfigItem("aggregateInterval", aggregateInterval);
   getConfigItem("aggregateHistory", aggregateHistory);

   getConfigItem("gpsTourMinDistance", gpsTourMinDistance, 25);
   getConfigItem("gpsTourPauseAfter", gpsTourPauseAfter, 5);
   getConfigItem("gpsTourPauseRadius", gpsTourPauseRadius, 200);
   getConfigItem("gpsTourEndTolerance", gpsTourEndTolerance, 200);
   getConfigItem("garminTrackDeviation", garminTrackDeviation, 50);

   {
      int staticHold {gpsUbloxStaticHold};
      bool automotive {gpsUbloxAutomotive};
      bool galileo {gpsUbloxGalileo};

      getConfigItem("gpsUbloxStaticHold", gpsUbloxStaticHold, 0);
      getConfigItem("gpsUbloxAutomotive", gpsUbloxAutomotive, false);
      getConfigItem("gpsUbloxGalileo", gpsUbloxGalileo, false);

      if (!initial && (staticHold != gpsUbloxStaticHold || automotive != gpsUbloxAutomotive || galileo != gpsUbloxGalileo))
         gpsReceiverPublishConfig();
   }

   // DECONZ - without the make switch DECONZ no URL -> no connection, no setup page 'Zigbee'

   std::string deconzUrl;
   getConfigItem("deconzHttpUrl", deconzUrl, "");

   if (deconzAvailable && !deconzUrl.empty())
   {
      deconz.setHttpUrl(deconzUrl.c_str());
      std::string deconzKey;
      getConfigItem("deconzApiKey", deconzKey, "");

      if (!deconzKey.empty())
         deconz.setApiKey(deconzKey.c_str());
   }

   // free@home - without the make switch FREEATHOME no access -> no connection

   if (freeAtHomeAvailable)
   {
      std::string fahHost, fahUser, fahPassword;
      getConfigItem("fahHost", fahHost, "");
      getConfigItem("fahUser", fahUser, "");
      getConfigItem("fahPassword", fahPassword, "");

      if (!freeAtHome.wsRunning())             // a change needs a restart (the websocket keeps its access)
         freeAtHome.setAccess(fahHost.c_str(), fahUser.c_str(), fahPassword.c_str());

      if (!initial && freeAtHome.configured() && !freeAtHome.wsRunning())
         freeAtHome.initWsClient();
   }

   getConfigItem("instanceName", instanceName);

   // location

   getConfigItem("latitude", latitude);
   getConfigItem("longitude", longitude);
   getConfigItem("gpsLocation", gpsLocation, false);

   if (!initial)
      sunUpdate(true);

   // OpenWeatherMap

   getConfigItem("weatherInterval", weatherInterval, weatherInterval);

   std::string apiKey {!openWeatherApiKey.empty() ? openWeatherApiKey : ""};
   getConfigItem("openWeatherApiKey", openWeatherApiKey);

   if (!openWeatherApiKey.empty() && openWeatherApiKey != apiKey)
      updateWeather();

   bool hmInterface {homeMaticInterface};
   std::string hmBridge {homeMaticBridge}, hmTopic {homeMaticTopic};
   getConfigItem("homeMaticBridge", homeMaticBridge, "Aus");
   getConfigItem("homeMaticTopic", homeMaticTopic, "homematic");
   homeMaticInterface = homeMaticBridge == "Node-RED" || homeMaticBridge == "hmmqtt";

   // MQTT

   getConfigItem("mqttUser", mqttUser, mqttUser.c_str());
   getConfigItem("mqttPassword", mqttPassword, mqttPassword.c_str());

   std::string url {mqttUrl};
   getConfigItem("mqttUrl", mqttUrl);
   free(mqttUrlPlain);
   mqttUrlPlain = strdup(strrchr(mqttUrl.c_str(), '/') ? strrchr(mqttUrl.c_str(), '/')+1 : mqttUrl.c_str());

   std::string sTopics {sensorTopics};
   std::string hTopic {haspMqttTopic};
   getConfigItem("mqttSensorTopics", sensorTopics, "+/w1/#");
   mqttSensorTopics = split(sensorTopics, ',');

   // the ESP sketches publish their log messages to '<topic-base>/log' -> /var/log/esp.log
   //   (a topic ending with a wildcard gets them anyway)

   for (size_t i = 0, n = mqttSensorTopics.size(); i < n; i++)
   {
      const std::string t {mqttSensorTopics[i]};

      if (t.rfind(INSTANCE "2mqtt/", 0) == 0 && t.back() != '#' && t.back() != '+' &&
          (t.length() < 4 || t.compare(t.length()-4, 4, "/log") != 0))
         mqttSensorTopics.push_back(t + "/log");
   }

   mqttSensorTopics.push_back(INSTANCE "2mqtt/ping/#");
   mqttSensorTopics.push_back(INSTANCE "2mqtt/light/+/set/#");
   mqttSensorTopics.push_back(INSTANCE "2mqtt/command/#");
   mqttSensorTopics.push_back(INSTANCE "2mqtt/nodered/#");
   mqttSensorTopics.push_back(INSTANCE "2mqtt/scripts/#");

   getConfigItem("haspMqttTopic", haspMqttTopic, "hasp/plates");

   if (!haspAvailable)           // make switch HASP not set -> no panel connection (all hasp* functions check the topic)
      haspMqttTopic.clear();

   if (!haspMqttTopic.empty())
   {
      mqttSensorTopics.push_back("hasp/+/LWT");       // openHASP panel online/offline -> resend pages
      mqttSensorTopics.push_back("hasp/+/state/+");   // touch events of the panel objects
   }

   if (homeMaticViaService())
   {
      tell(eloAlways, "Adding homematic topics of the service hmmqtt ('%s')", homeMaticTopic.c_str());

      for (const char* sub : { "/status", "/devices", "/state/#", "/pairing", "/event/#" })
         mqttSensorTopics.push_back(homeMaticTopic + sub);
   }
   else if (homeMaticInterface)
   {
      tell(eloAlways, "Adding homematic topics");
      mqttSensorTopics.push_back(INSTANCE "2mqtt/homematic/rpcresult");
      mqttSensorTopics.push_back(INSTANCE "2mqtt/homematic/events");
   }

   bool p4Changed {p4ReadConfig()};

   if (url != mqttUrl || sTopics != sensorTopics || hTopic != haspMqttTopic ||
       hmInterface != homeMaticInterface || hmBridge != homeMaticBridge || hmTopic != homeMaticTopic || p4Changed)
   {
      tell(eloAlways, "Config of MQTT url or subscribtions changed, reconnect");
      mqttDisconnect();
   }

   getConfigItem("arduinoTopic", arduinoTopic, "");

   if (!arduinoTopic.empty())
      mqttSensorTopics.push_back(std::string(arduinoTopic) + "/out");

   getConfigItem("lmcHost", lmcHost, "");
   getConfigItem("lmcPort", lmcPort, 9090);

   // Home Automation MQTT

   getConfigItem("mqttHaDataTopic", mqttHaDataTopic, INSTANCE "2mqtt/<TYPE>/<NAME>/state");
   getConfigItem("mqttHaHaveConfigTopic", mqttHaHaveConfigTopic, false);

   mqttHaInterfaceStyle = misNone;

   if (!mqttHaDataTopic.empty() && !mqttUrl.empty())
   {
      if (mqttHaDataTopic[mqttHaDataTopic.length()-1] == '/')
         mqttHaDataTopic[mqttHaDataTopic.length()-1] = '\0';

      if (strstr(mqttHaDataTopic.c_str(), "<NAME>"))
         mqttHaInterfaceStyle = misMultiTopic;
      else if (strstr(mqttHaDataTopic.c_str(), "<GROUP>"))
         mqttHaInterfaceStyle = misGroupedTopic;
      else
         mqttHaInterfaceStyle = misSingleTopic;

      std::string styleName = "None";

      if (mqttHaInterfaceStyle == misMultiTopic)
         styleName = "MultiTopic";
      else if (mqttHaInterfaceStyle == misGroupedTopic)
         styleName = "GroupedTopic";
      else if (mqttHaInterfaceStyle == misSingleTopic)
         styleName = "SingleTopic";

      tell(eloAlways, "MQTT interface style set to '%s' for [%s]", styleName.c_str(), mqttHaDataTopic.c_str());
   }

   for (bool f = selectAllGroups->find(); f; f = selectAllGroups->fetch())
      groups[tableGroups->getIntValue("ID")].name = tableGroups->getStrValue("NAME");

   selectAllGroups->freeResult();

   return done;
}

//***************************************************************************
// Do Sleep
//***************************************************************************

void HomeCtl::doSleep(int t)
{
   time_t end = time(0) + t;

   while (time(0) < end && !doShutDown())
      usleep(5000);
}

//***************************************************************************
// standby
//***************************************************************************

int HomeCtl::standby(int t)
{
   time_t end = time(0) + t;

   while (time(0) < end && !doShutDown())
   {
      meanwhile();
      usleep(5000);
   }

   return done;
}

int HomeCtl::standbyUntil()
{
   while (time(0) < nextRefreshAt && !doShutDown())
   {
      meanwhile();
      usleep(5000);
   }

   return done;
}

//***************************************************************************
// Meanwhile
//***************************************************************************

int HomeCtl::meanwhile()
{
   static time_t lastPingAt {0};
   static uint64_t nextProcessMs {0};

   if (!initialized)
      return done;

   if (!connection || !connection->isConnected())
      return fail;

   if (lastPingAt+2 <= time(0))
   {
      lastPingAt = time(0);
      json_t* oJson {json_object()};
      pushOutMessage(oJson, "ping", 0);
   }

   tell(eloDebug2, "loop ...");

   atMeanwhile();

   while (!triggerGpioPins.empty())
   {
      gpioRead(triggerGpioPins.front());
      triggerGpioPins.pop();
   }

   dispatchClientRequest();
   dispatchDeconz();
   dispatchFreeAtHome();
   zigbeeService();
   performLightRules();
   homeMaticCheckRequests();
   performMqttRequests();
   haspCheckUpload();        // openHASP panel: result of the upload thread, messages after sending the pages
   sceneProcess();
   performJobs();
   performLmcUpdates();
   // updateInputs();

   if (valueFactsChanged)
   {
      valueFactsChanged = false;

      // the types first - a new type (e.g. the first free@home channels) needs its section in the IO setup

      json_t* oJson {json_array()};
      valueTypes2Json(oJson);
      pushOutMessage(oJson, "valuetypes");

      oJson = json_object();
      valueFacts2Json(oJson, false);
      pushOutMessage(oJson, "valuefacts");
   }

   if ((triggerProcess || luaEveryDue()) && nextProcessMs <= cTimeMs::Now())
   {
      process();
      nextProcessMs = cTimeMs::Now() + 500;
   }

   return done;
}

//***************************************************************************
// Loop
//***************************************************************************

int HomeCtl::loop()
{
   tell(eloAlways, "%s started", TARGET);

   scheduleAggregate();

   while (!doShutDown())
   {
      // check db connection

      while (!doShutDown() && (!connection || !connection->isConnected()))
      {
         if (initDb() == success)
            break;

         exitDb();
         tell(eloAlways, "Retrying in 10 seconds");
         standby(10);
      }

      if (doShutDown())
         break;

      standbyUntil();

      if (doLoop() != success)
         continue;

      // refresh expected?

      if (time(0) < nextRefreshAt)
         continue;

      nextRefreshAt = time(0) + interval;
      uint64_t loopDuration {0};

      {
         LogDuration ldTotal {"loop total", eloLoopTimings};

         // aggregate

         if (aggregateHistory && nextAggregateAt <= time(0))
         {
            LogDuration ld("aggregate", eloLoopTimings);
            aggregate();
         }

         {
            LogDuration ld("updateWeather", eloLoopTimings);
            updateWeather();
         }

         sunUpdate();

         {
            LogDuration ld("updateSensors", eloLoopTimings);
            updateSensors();  // update some sensors for wich we get no trigger
         }

         performData(0L);
         haspPublishAllValues();   // openHASP panel: publish changed values (no-op without configured pages)
         gpsTourCheckPause(time(0));

         {
            LogDuration ld("updateScriptSensors", eloLoopTimings);
            updateScriptSensors();
         }

         {
            LogDuration ld("process", eloLoopTimings);
            process();     // time ranges of the GPIO sensors; the LUA scripts run by their watch() / every()
         }

         shadeUpdate();    // shading of the blinds

         {
            LogDuration ld("storeSamples", eloLoopTimings);
            storeSamples();
         }

         {
            LogDuration ld("updateInputs", eloLoopTimings);
            updateInputs();
         }

         {
            LogDuration ld("afterUpdate", eloLoopTimings);
            afterUpdate();
         }

         loopDuration = ldTotal.getDuration();
      }

      if (loopDuration > (uint)(interval*1000))
         tell(eloAlways, "Warning: The duration of the main loop takes %jxms longer than the configured "
              "interval of %d seconds, as a result, the web interface responds slowly or not at all.",
              loopDuration, interval);

      initialRun = false;
   }

   return success;
}

//***************************************************************************
// Update Inputs
//***************************************************************************

int HomeCtl::updateInputs(bool check)
{
   static time_t nextInputCheckAt {0};

   if (time(0) < nextInputCheckAt)
      return done;

   nextInputCheckAt = time(0) + 5;

   for (const auto& s : sensors["GPIO"])
   {
      if (s.second.fct == "in" && s.second.active)
      {
         bool state {gpioRead(s.first, check)};
         tell(eloDebugGpio, "Debug: GPIO: updateInputs(%d) GPIO 0x%x (%d)", check, s.first, state);
      }
   }

   return done;
}

//***************************************************************************
// Store Samples
//***************************************************************************

int HomeCtl::storeSamples()
{
   int count {0};
   int skipped {0};

   lastSampleTime = time(0);
   tell(eloDebug, "Debug: Store samples ..");
   connection->startTransaction();

   if (mqttHaInterfaceStyle == misSingleTopic)
       oHaJson = json_object();

   for (auto& typeSensorsIt : sensors)                   // cppcheck-suppress constVariableReference ; sensor->markStored() modifies the sensor
   {
      for (auto& sensorIt : typeSensorsIt.second)        // cppcheck-suppress constVariableReference ; sensor->markStored() modifies the sensor
      {
         SensorData* sensor {&sensorIt.second};

         if (sensor->type == "WEA" && sensor->address <= 4)      // forecast (JSON) and Windy
            continue;

         // the coordinates of an active GPS tour are stored by gpsTourUpdate() on movement

         if (gpsTour.id && sensor->type == "GPS" && sensor->address == gpsCoordinateAddress)
            continue;

         if (storable(sensor) != success)
         {
            if (sensor->record)
               skipped++;

            continue;
         }

         // the IO state (restore of the last data at start) and the peaks are maintained
         // for all sensors, the sample only with recording

         storeIoState(sensor->type.c_str(), sensor->address);
         storePeaks(lastSampleTime, sensor);

         if (sensor->record)
         {
            store(lastSampleTime, sensor);
            count++;
         }

         sensor->markStored();
      }
   }

   connection->commit();
   tell(eloInfo, "Stored %d samples, skipped %d", count, skipped);

   return success;
}

//***************************************************************************
// Storable - has the sensor new, valid data to be stored?
//***************************************************************************

int HomeCtl::storable(const SensorData* sensor)
{
   if (!sensor->type.length())
   {
      tell(eloDebug, "Debug: Missing type of '%s:0x%02x' (%s)",
           sensor->type.c_str(), sensor->address, sensor->name.c_str());
      return ignore;
   }

   if (sensor->disabled)
   {
      tell(eloDebug, "Debug: Sensor of '%s:0x%02x' (%s) disabled",
           sensor->type.c_str(), sensor->address, sensor->name.c_str());
      return ignore;
   }

   if (isNan(sensor->value))
   {
      tell(eloAlways, "Warning: Data of '%s:0x%02x' (%s) is NaN, skipping store",
           sensor->type.c_str(), sensor->address, sensor->name.c_str());
      return ignore;
   }

   if (!sensor->last())
   {
      tell(eloDebug, "Debug: Missing data stamp of '%s:0x%02x' (%s), skipping store",
           sensor->type.c_str(), sensor->address, sensor->name.c_str());
      return ignore;
   }

   if (!sensor->unstored())
   {
      tell(eloDebug, "Debug: No new data for '%s:0x%02x' (%s) since the last store, skipping store (%s)",
           sensor->type.c_str(), sensor->address, sensor->name.c_str(), l2pTime(sensor->last()).c_str());
      return ignore;
   }

   if (!sensor->valid())
   {
      tell(eloDebug, "Debug: Data of '%s:0x%02x' (%s) is invalid, skipping store",
           sensor->type.c_str(), sensor->address, sensor->name.c_str());
      return ignore;
   }

   return success;
}

//***************************************************************************
// Store - the sample (check storable() before, IO state and peaks are stored by the caller)
//***************************************************************************

int HomeCtl::store(time_t now, const SensorData* sensor)
{
   tableSamples->clear();

   tableSamples->setValue("TIME", now);
   tableSamples->setValue("ADDRESS", (long)sensor->address);
   tableSamples->setValue("TYPE", sensor->type.c_str());
   tableSamples->setValue("AGGREGATE", "S");
   tableSamples->setValue("SAMPLES", 1);

   if (sensor->kind == "status")
      tableSamples->setValue("VALUE", (double)sensor->state);
   else if (sensor->kind == "value")
      tableSamples->setValue("VALUE", sensor->value);
   else if (sensor->kind == "text" && sensor->type.rfind("P4", 0) == 0)
      tableSamples->setValue("VALUE", sensor->value);          // the number of the state of the S 3200 belongs to its text

   // send text if set, independent of 'kind'

   if (sensor->text != "")
      tableSamples->setValue("TEXT", sensor->text.c_str());

   tableSamples->store();

   return success;
}

//***************************************************************************
// Store Peaks
//***************************************************************************

int HomeCtl::storePeaks(time_t now, const SensorData* sensor)
{
   // no min / max for the text sensors (unit 'txt'), their value is e.g. a timestamp

   if (sensor->kind == "text")
      return done;

   tablePeaks->clear();

   tablePeaks->setValue("ADDRESS", (long)sensor->address);
   tablePeaks->setValue("TYPE", sensor->type.c_str());

   if (!tablePeaks->find())
   {
      tablePeaks->setValue("MIN", sensor->value);
      tablePeaks->setValue("MAX", sensor->value);
      tablePeaks->setValue("TIMEMIN", now);
      tablePeaks->setValue("TIMEMAX", now);
      tablePeaks->store();
   }
   else
   {
      tablePeaks->clearChanged();

      if (sensor->value > tablePeaks->getFloatValue("MAX"))
      {
         tablePeaks->setValue("MAX", sensor->value);
         tablePeaks->setValue("TIMEMAX", now);
      }

      if (sensor->value < tablePeaks->getFloatValue("MIN"))
      {
         tablePeaks->setValue("MIN", sensor->value);
         tablePeaks->setValue("TIMEMIN", now);
      }

      if (tablePeaks->getChanges())
         tablePeaks->store();
   }

   return success;
}

//***************************************************************************
// Process
//***************************************************************************

//***************************************************************************
// deCONZ Check Outdated
//   a measuring sensor (temperature, humidity, pressure) without data for deconzMaxAge is invalid
//   (the Xiaomi sensors report at least once an hour)
//***************************************************************************

int HomeCtl::deconzCheckOutdated()
{
   time_t now {time(0)};

   for (auto& [address, sensor] : sensors["DZS"])
   {
      // not the brightness - the motion sensors send it only with a motion

      if (!sensor.valid() || !isDeconzMeasuring(sensor.unit) || !sensor.last() || sensor.last() >= now - deconzMaxAge)
         continue;

      tell(eloAlways, "Info: deCONZ sensor 'DZS:0x%02x' (%s) without data since %s, invalid", address,
           sensor.title.c_str(), l2pTime(sensor.last()).c_str());

      sensor.invalidate();

      json_t* ojData {json_object()};
      sensor2Json(ojData, "DZS", address);
      sensorValue2Json(ojData, "DZS", address);

      char tuple[50];
      snprintf(tuple, sizeof(tuple), "DZS:0x%02x", address);
      jsonSensorList[tuple] = ojData;

      pushDataUpdate("update", 0L);
   }

   return done;
}

//***************************************************************************
// MQTT Check Outdated
//   a MQTT sensor with 'maxage' in its messages (e.g. tpms) without data for this time
//   is invalid (also if the device itself is gone), its last update stays
//***************************************************************************

int HomeCtl::mqttCheckOutdated()
{
   time_t now {time(0)};
   bool changed {false};

   for (auto& [type, list] : sensors)
   {
      for (auto& [address, sensor] : list)
      {
         if (sensor.maxAge <= 0 || !sensor.valid() || !sensor.last() || sensor.last() >= now - sensor.maxAge)
            continue;

         tell(eloAlways, "Info: Sensor '%s:0x%02x' (%s) without data since %s, invalid", type.c_str(), address,
              sensor.title.c_str(), l2pTime(sensor.last()).c_str());

         sensor.invalidate();

         json_t* ojData {json_object()};
         sensor2Json(ojData, type.c_str(), address);
         sensorValue2Json(ojData, type.c_str(), address);

         char tuple[100];
         snprintf(tuple, sizeof(tuple), "%s:0x%02x", type.c_str(), address);
         jsonSensorList[tuple] = ojData;
         changed = true;
      }
   }

   if (changed)
      pushDataUpdate("update", 0L);

   return done;
}

int HomeCtl::process(bool force, bool signal)
{
   // Zeitschaltuhr

   // actors (deCONZ lights, HomeMatic blinds) switch only at the limits of their time ranges,
   //  the actions are collected and done after the loop (toggleIo() uses tableValueFacts)

   time_t now {time(0)};
   time_t checkedAt {now};      // nothing to check as long as not ready (after the start)
   bool catchUp {false};

   deconzCheckOutdated();
   mqttCheckOutdated();
   std::vector<ActorTimeAction> actorActions;

   if (actorTimesReady(now))
   {
      checkedAt = actorTimesCheckedAt;
      catchUp = actorTimesCatchUp;
      actorTimesCheckedAt = now;
      actorTimesCatchUp = false;

      // after the start the limits since the stored time (stop / power off) up to actorTimesCatchUpMax,
      //  else (stalled for a long time) limits in the past are not caught up

      if (now - checkedAt > (catchUp ? actorTimesCatchUpMax : 15 * tmeSecondsPerMinute))
      {
         if (catchUp && checkedAt)
            tell(eloAlways, "Time control: Stopped since %s, too long to catch up the missed limits", l2pTime(checkedAt).c_str());

         checkedAt = now;
      }
      else if (catchUp && checkedAt < now)
         tell(eloAlways, "Time control: Catching up the limits since %s", l2pTime(checkedAt).c_str());

      if (now - actorTimesStoredAt >= tmeSecondsPerMinute)
         actorTimesStore();
   }

   for (bool f = selectActiveValueFacts->find(); f; f = selectActiveValueFacts->fetch())
   {
      std::string type {tableValueFacts->getStrValue("TYPE")};
      ulong address {(ulong)tableValueFacts->getIntValue("ADDRESS")};
      bool gpioOut {type == "GPIO" && sensors[type][address].fct == "out"};

      if (isActor(type))
      {
         if (sensors[type][address].active && checkedAt < now && !tableValueFacts->getValue("SETTINGS")->isEmpty())
         {
            json_t* o {jsonLoad(tableValueFacts->getStrValue("SETTINGS"), 0, true)};

            if (o)
            {
               actorTimesDue(type.c_str(), address, o, checkedAt, now, actorActions);
               json_decref(o);
            }
         }

         continue;
      }

      if (!sensors[type][address].active || sensors[type][address].mode != omAuto)
         continue;

      if (!gpioOut)
         continue;

      // output is 'pseudo validated' (stored every cycle)

      sensors[type][address].touch();

      bool activate {false};
      bool hasRanges {false}; // 1. Flag hinzufügen, um zu tracken ob wir schalten dürfen

      if (!tableValueFacts->getValue("SETTINGS")->isEmpty())
      {
         json_t* o {jsonLoad(tableValueFacts->getStrValue("SETTINGS"), 0, true)};

         if (!o)
            continue;

         const json_t* jTimes {getObjectFromJson(o, "times")};

         if (jTimes && json_is_array(jTimes))
         {
            std::vector<Range> currentRanges;
            size_t index {0};
            json_t* value {};

            json_array_foreach(jTimes, index, value)
            {
               // start / end: "HH:MM" or dawn|sunrise|sunset|dusk, each with an optional offset [minutes]

               Range r;

               if (!getBoolFromJson(value, "enabled", true))     // switched off range, stays configured
                  continue;

               if (sunResolve(getStringFromJson(value, "start"), getIntFromJson(value, "startOffset", 0), r.from) == success &&
                   sunResolve(getStringFromJson(value, "end"), getIntFromJson(value, "endOffset", 0), r.to) == success)
               {
                  // optional valid on some days only, the morning part of a range over midnight belongs to the day before

                  bool morningPart {r.from > r.to && (uint)l2hhmm(now) < r.to};

                  if (rangeDateValid(value, morningPart ? midnightOf(now) - 1 : now))
                     currentRanges.push_back(r);
               }
            }

            if (!currentRanges.empty())
            {
               activate = isInTimeRange(&currentRanges, time(0));
               hasRanges = true;
            }
         }

         json_decref(o);
      }

      // no times configured?

      if (!hasRanges)
         continue;

      // changed?

      if (sensors[type][address].state != activate)
         gpioWrite(address, activate);
   }

   // in the order of their limits, caught up (after the start) per actor only the last one
   //  (e.g. 'Zu' at 22:00 missed, no need to close a blind which opened again at 06:30)

   std::stable_sort(actorActions.begin(), actorActions.end(), [](const auto& a, const auto& b) { return a.at < b.at; });

   if (catchUp)
   {
      std::map<std::string,ActorTimeAction> last;

      for (const auto& action : actorActions)
         last[action.type + ":" + std::to_string(action.address)] = action;

      actorActions.clear();

      for (const auto& [key, action] : last)
      {
         tell(eloAlways, "Time control: '%s:0x%02x' caught up the limit of %s", action.type.c_str(), action.address, l2pTime(action.at).c_str());
         actorActions.push_back(action);
      }
   }

   for (const auto& action : actorActions)
      actorTimeAction(action);

   return processLua(force, signal);
}

//***************************************************************************
// Process LUA
//***************************************************************************

// is a periodic run requested by every() of a script due? (the main loop calls process() then)

bool HomeCtl::luaEveryDue()
{
   for (const auto& [key, seconds] : luaEvery)
      if (time(0) - luaLastRun[key] >= seconds)
         return true;

   return false;
}

int HomeCtl::processLua(bool force, bool signal)
{
   // calculate CV and GPIO(out) sensors by LUA

   if (!initialized)         // the GPIO setup triggers process() before the LUA bindings (watch, every, sensors) exist
      return done;

   for (bool f = selectActiveValueFacts->find(); f; f = selectActiveValueFacts->fetch())
   {
      std::string type {tableValueFacts->getStrValue("TYPE")};
      ulong address {(ulong)tableValueFacts->getIntValue("ADDRESS")};
      bool gpioOut {type == "GPIO" && sensors[type][address].fct == "out"};

      if (!sensors[type][address].active)
         continue;

      if (type != "CV" && !gpioOut)
         continue;

      if (gpioOut && sensors[type][address].mode != omAuto)
         continue;

      std::string expression;

      if (type == "CV")
      {
         if (!tableValueFacts->getValue("SETTINGS")->isEmpty())
         {
            json_t* o {jsonLoad(tableValueFacts->getStrValue("SETTINGS"), 0, true)};

            if (!o)
               continue;

            expression = getStringFromJson(o, "lua", "");
            json_decref(o);
         }
      }
      else
         expression = sensors[type][address].script;

      if (expression.empty())
         continue;

      char* key {};
      asprintf(&key, "%s:0x%02lx", type.c_str(), address);

      tell(eloLua, "LUA: Processing '%s'", key);

      if (!sensors[type][address].last())
         getConfigItem(key, sensors[type][address].value, 0);

      luaCurrentKey = key;

      bool update {false};

      // the first run collects the watch() / every() declarations

      if (!luaLastRun.count(key))
      {
         tell(eloLua, "LUA: '%s' first run, collecting watch() / every()", key);
         update = true;
      }

      // if deps is set check it

      if (!update && !luaDeps[luaCurrentKey].empty())
      {
         for (const auto& [wType, wAddr] : luaDeps[luaCurrentKey])
         {
            if (!sensors.count(wType) || !sensors.at(wType).count(wAddr))
               continue;

            // compare with the last run of the script, not with the last change of the result: a result
            // that does not change (e.g. a runtime counter in whole minutes) kept the script running on
            // every process() call (each MQTT value), which starved scripts accumulating time between calls

            if (sensors.at(wType).at(wAddr).changedAt() >= luaLastRun[luaCurrentKey])
            {
               tell(eloLua, "LUA: '%s:0x%02x' (%s) changed since the last run of '%s:0x%02lx' (%s)",
                    wType.c_str(), wAddr, l2pTime(sensors.at(wType).at(wAddr).changedAt()).c_str(),
                    type.c_str(), address, l2pTime(luaLastRun[luaCurrentKey]).c_str());

               update = true;
               break;
            }
         }
      }

      // every(seconds) of the script due?

      if (!update && luaEvery.count(key) && time(0) - luaLastRun[key] >= luaEvery[key])
      {
         tell(eloLua, "LUA: '%s' every(%d) is due", key, luaEvery[key]);
         update = true;
      }

      if (!update && !force)
      {
         tell(eloLua, "LUA: '%s' skipping call, no change of input parameters", key);
         free(key);
         continue;
      }

      // call LUA script

      std::vector<std::string> arguments;
      char luaRef[64];
      snprintf(luaRef, sizeof(luaRef), "%s:0x%02lx", type.c_str(), address);
      Lua::Result res;

      lua.push([&](sol::state& s) { s["signal"] = signal; });

      if (lua.executeExpression(expression.c_str(), arguments, res, luaRef) != success)
      {
         free(key);
         continue;                   // not counted as a run, the next call tries again (first run collects the declarations)
      }

      luaLastRun[key] = time(0);

      if (luaDeps[key].empty() && !luaEvery.count(key))        // nothing declared -> once a minute
      {
         tell(eloLua, "LUA: '%s' declares neither watch() nor every(), running it every 60 seconds", key);
         luaEvery[key] = 60;
      }

      if (res.type == Lua::tDouble)
      {
         tell(eloLua, "LUA '%s' result was double (%f)", key, res.dValue);
         sensors[type][address].setValue(res.dValue);
      }
      else if (res.type == Lua::tInteger)
      {
         tell(eloLua, "LUA '%s' result was integer (%d)", key, res.iValue);
         sensors[type][address].setValue(res.iValue);
      }
      else if (res.type == Lua::tBoolean)
      {
         tell(eloLua, "LUA '%s' result was bool (%s)", key, res.bValue ? "true" : "false");
         sensors[type][address].setState(res.bValue);
      }
      else if (res.type == Lua::tString)
      {
         tell(eloLua, "LUA '%s' result was text '%s'", key, res.sValue.c_str());
         sensors[type][address].setText(res.sValue);
      }
      else if (res.type == Lua::tNil)
      {
         tell(eloLua, "LUA: '%s' returned NIL", key);
         continue;
      }
      else
      {
         tell(eloAlways, "LUA: '%s' got unexpected type (%d)", key, res.type);
         sensors[type][address].touch();
      }

      setConfigItem(key, sensors[type][address].value, "I");
      // tell(eloAlways, "Set value of %s:0x%lx to %f; last is %ld", type.c_str(), address, sensors[type][address].value, sensors[type][address].last());

      // tell(eloLua, "LUA '%s' changed from %f to %f", key, oldValue, sensors[type][address].value);

      if (gpioOut)
      {
         tell(eloDebug, "Debug: Calling toggleio() to %d for '%s:0x%02lx'", sensors[type][address].state, type.c_str(), address);
         toggleIo(address, type.c_str(), sensors[type][address].state);
      }
      else // if (sensors[type][address].value != oldValue)
      {
         {
            // tell(eloLua, "LUA '%s' update WS to %f", key, sensors[type][address].value);

            json_t* ojData {json_object()};
            sensor2Json(ojData, type.c_str(), address);

            if (sensors[type][address].kind == "status")
               json_object_set_new(ojData, "value", json_integer(sensors[type][address].state));
            else
               json_object_set_new(ojData, "value", json_real(sensors[type][address].value));

            json_object_set_new(ojData, "text", json_string(sensors[type][address].text.c_str()));

            // if (sensors[type][address].image.length())
            //    json_object_set_new(ojData, "image", json_string(sensors[type][address].image.c_str()));

            jsonSensorList[key] = ojData;
            pushDataUpdate("update", 0L);
         }

         mqttHaPublish(sensors[type][address]);
         mqttNodeRedPublishSensor(sensors[type][address]);
      }

      free(key);
   }

   selectActiveValueFacts->freeResult();
   triggerProcess = false;

   return done;
}

//***************************************************************************
// Update Script Sensors
//***************************************************************************

void HomeCtl::updateScriptSensors()
{
   tableValueFacts->clear();

   tell(eloInfo, "Update script sensors");

   // for (const auto& cmdThreadCtl : commandThreads)
   // {
   //    if (!cmdThreadCtl.second.active)
   //       pthread_join(cmdThreadCtl.second.pThread, 0);
   // }

   for (auto it = commandThreads.begin(), itNext = it; it != commandThreads.end(); it = itNext)
   {
      ++itNext;

      if (!it->second.active)
      {
         tell(eloDebug, "Debug: Cleanup thread for '%s'", it->second.command.c_str());
         commandThreads.erase(it);
      }
   }

   for (bool f = selectActiveValueFacts->find(); f; f = selectActiveValueFacts->fetch())
   {
      if (!tableValueFacts->hasValue("TYPE", "SC"))
         continue;

      uint addr = tableValueFacts->getIntValue("ADDRESS");
      callScript(addr, "status");
   }

   selectActiveValueFacts->freeResult();
}

//***************************************************************************
// After Update
//***************************************************************************

void HomeCtl::afterUpdate()
{
   sensorAlertCheck(lastSampleTime);

   char* path {};
   asprintf(&path, "%s/after-update.sh", confDir);

   if (fileExists(path))
   {
      tell(eloDetail, "Detail: Calling '%s'", path);
      system(path);
   }

   free(path);
}

//***************************************************************************
// Sensor Alert Check
//***************************************************************************

void HomeCtl::sensorAlertCheck(time_t now)
{
   tableSensorAlert->clear();
   tableSensorAlert->setValue("KIND", "M");

   // iterate over all alert roules ..

   for (bool f = selectSensorAlerts->find(); f; f = selectSensorAlerts->fetch())
   {
      alertMailBody = "";
      alertMailSubject = "";
      performAlertCheck(tableSensorAlert->getRow(), now, 0);
   }

   selectSensorAlerts->freeResult();
}

//***************************************************************************
// Perform Alert Check
//***************************************************************************

int HomeCtl::performAlertCheck(cDbRow* alertRow, time_t now, int recurse, int force)
{
   int alert = 0;

   // data from alert row

   int addr = alertRow->getIntValue("ADDRESS");
   const char* type {alertRow->getStrValue("TYPE")};
   int id = alertRow->getIntValue("ID");
   int lgop = alertRow->getIntValue("LGOP");
   time_t lastAlert {alertRow->getIntValue("LASTALERT")};
   int maxRepeat = alertRow->getIntValue("MAXREPEAT");
   int minIsNull = alertRow->getValue("MIN")->isNull();
   int maxIsNull = alertRow->getValue("MAX")->isNull();
   int range = alertRow->getIntValue("RANGEM");
   int delta = alertRow->getIntValue("DELTA");

   // lookup value facts

   tableValueFacts->clear();
   tableValueFacts->setValue("ADDRESS", addr);
   tableValueFacts->setValue("TYPE", type);

   // lookup samples

   tableSamples->clear();
   tableSamples->setValue("ADDRESS", addr);
   tableSamples->setValue("TYPE", type);
   tableSamples->setValue("AGGREGATE", "S");
   tableSamples->setValue("TIME", now);

   if (!tableValueFacts->find())
   {
      tell(eloAlways, "Info: Can't perform sensor check for %s/%d '%s', missing value fact", type, addr, l2pTime(now).c_str());
      return 0;
   }

   if (!tableSamples->find())
   {
      // no sample of this store - normal as long as the sensor had no new data (e.g. after the start
      // the data of the interfaces arrives later), reported only when the data stays away

      constexpr int missingIntervals {5};
      const SensorData* sensor {getSensor(type, addr)};
      time_t last {sensor ? sensor->last() : 0};
      bool stale {(last ? last : startedAt) < now - missingIntervals * interval};

      if (stale && last)
         tell(eloAlways, "Info: Can't perform sensor check for %s/%d '%s', no data since '%s'",
              type, addr, l2pTime(now).c_str(), l2pTime(last).c_str());
      else if (stale)
         tell(eloAlways, "Info: Can't perform sensor check for %s/%d '%s', no data since the start",
              type, addr, l2pTime(now).c_str());
      else
         tell(eloDebug, "Debug: Skipping sensor check for %s/%d '%s', no sample of this store",
              type, addr, l2pTime(now).c_str());

      return 0;
   }

   // data from samples and value facts

   double value {tableSamples->getFloatValue("VALUE")};
   const char* title {tableValueFacts->getStrValue("TITLE")};
   const char* unit {tableValueFacts->getStrValue("UNIT")};

   // -------------------------------
   // check min / max threshold

   if (!minIsNull || !maxIsNull)
   {
      long alertMin {alertRow->getIntValue("MIN")};
      long alertMax {alertRow->getIntValue("MAX")};

      if (force || (!minIsNull && value < alertMin) || (!maxIsNull && value > alertMax))
      {
         tell(eloAlways, "%d) Alert for sensor %s/0x%x, value %.2f not in range (%ld - %ld)",
              id, type, addr, value, alertMin, alertMax);

         // max one alert mail per maxRepeat [minutes]

         if (force || !lastAlert || lastAlert < time(0)- maxRepeat * tmeSecondsPerMinute)
         {
            alert = 1;
            add2AlertMail(alertRow, title, value, unit);
         }
      }
   }

   // -------------------------------
   // check range delta

   if (range && delta)
   {
      // select value of this sensor around 'time = (now - range)'

      time_t rangeStartAt = time(0) - range*tmeSecondsPerMinute;
      time_t rangeEndAt = rangeStartAt + interval;

      tableSamples->clear();
      tableSamples->setValue("ADDRESS", addr);
      tableSamples->setValue("TYPE", type);
      tableSamples->setValue("AGGREGATE", "S");
      tableSamples->setValue("TIME", rangeStartAt);
      rangeEnd.setValue(rangeEndAt);

      if (selectSampleInRange->find())
      {
         double oldValue = tableSamples->getFloatValue("VALUE");

         if (force || labs(value - oldValue) > delta)
         {
            tell(eloAlways, "%d) Alert for sensor %s/0x%x , value %.2f changed more than %d in %d minutes",
                 id, type, addr, value, delta, range);

            // max one alert mail per maxRepeat [minutes]

            if (force || !lastAlert || lastAlert < time(0)- maxRepeat * tmeSecondsPerMinute)
            {
               alert = 1;
               add2AlertMail(alertRow, title, value, unit);
            }
         }
      }

      selectSampleInRange->freeResult();
      tableSamples->reset();
   }

   // ---------------------------
   // Check sub rules recursive

   if (alertRow->getIntValue("SUBID") > 0)
   {
      if (recurse > 50)
      {
         tell(eloAlways, "Info: Aborting recursion after 50 steps, seems to be a config error!");
      }
      else
      {
         tableSensorAlert->clear();
         tableSensorAlert->setValue("ID", alertRow->getIntValue("SUBID"));

         if (tableSensorAlert->find())
         {
            int sAlert = performAlertCheck(tableSensorAlert->getRow(), now, recurse+1);

            switch (lgop)
            {
               case loAnd:    alert = alert &&  sAlert; break;
               case loOr:     alert = alert ||  sAlert; break;
               case loAndNot: alert = alert && !sAlert; break;
               case loOrNot:  alert = alert || !sAlert; break;
               default: break;
            }
         }
      }
   }

   // ---------------------------------
   // update master row and send mail

   if (alert && !recurse)
   {
      tableSensorAlert->clear();
      tableSensorAlert->setValue("ID", id);

      if (tableSensorAlert->find())
      {
         if (!force)
         {
            tableSensorAlert->setValue("LASTALERT", time(0));
            tableSensorAlert->update();
         }

         // 'Mail Benachrichtigung' switches all mails, the test mail (force) is sent anyway

         if (sendMails || force)
            sendAlertMail(tableSensorAlert->getStrValue("MADDRESS"));
         else
            tell(eloInfo, "Info: Alert (%d) '%s' not mailed, mails are switched off (config 'mail')",
                 id, alertMailSubject.c_str());
      }
   }

   return alert;
}

//***************************************************************************
// Add To Alert Mail
//***************************************************************************

int HomeCtl::add2AlertMail(const cDbRow* alertRow, const char* title, double value, const char* unit)
{
   double minv {0};
   double maxv {0};

   tablePeaks->clear();
   tablePeaks->setValue("ADDRESS", alertRow->getIntValue("ADDRESS"));
   tablePeaks->setValue("TYPE", alertRow->getStrValue("TYPE"));

   if (tablePeaks->find())
   {
      minv = tablePeaks->getFloatValue("MIN");
      maxv = tablePeaks->getFloatValue("MAX");
   }

   tablePeaks->reset();

   char sensor[100] {};
   snprintf(sensor, sizeof(sensor), "%s/0x%lx", alertRow->getStrValue("TYPE"), alertRow->getIntValue("ADDRESS"));
   const std::string now {l2pTime(time(0))};

   // templating

   auto applyTemplate = [&](std::string text) -> std::string
   {
      text = strReplace("%sensorid%", sensor, text);
      text = strReplace("%value%", value, text);
      text = strReplace("%unit%", unit, text);
      text = strReplace("%title%", title, text);
      text = strReplace("%min%", alertRow->getIntValue("MIN"), text);
      text = strReplace("%max%", alertRow->getIntValue("MAX"), text);
      text = strReplace("%range%", alertRow->getIntValue("RANGEM"), text);
      text = strReplace("%delta%", alertRow->getIntValue("DELTA"), text);
      text = strReplace("%time%", now, text);
      text = strReplace("%repeat%", alertRow->getIntValue("MAXREPEAT"), text);
      text = strReplace("%weburl%", webUrl, text);
      text = strReplace("%minv%", minv, text);
      text = strReplace("%maxv%", maxv, text);

      return text;
   };

   const char* body {alertRow->getStrValue("MBODY")};

   alertMailSubject += " " + applyTemplate(alertRow->getStrValue("MSUBJECT"));
   alertMailBody += "\n" + applyTemplate(*body ? body : "- undefined -");

   return success;
}

//***************************************************************************
// Send Mail
//***************************************************************************

int HomeCtl::sendAlertMail(const char* to)
{
   // check

   if (isEmpty(to) || mailScript.empty())
      return done;

   if (alertMailBody.empty())
      alertMailBody = "- undefined -";

   char* html = 0;

   alertMailBody = strReplace("\n", "<br/>\n", alertMailBody);

   const char* htmlHead =
      "<head>\n"
      "  <style type=\"text/css\">\n"
      "    caption { background: #095BA6; font-family: Arial Narrow; color: #fff; font-size: 18px; }\n"
      "  </style>\n"
      "</head>\n";

   asprintf(&html,
            "<html>\n"
            " %s"
            " <body>\n"
            "  %s\n"
            " </body>\n"
            "</html>\n",
            htmlHead, alertMailBody.c_str());

   alertMailBody = html;
   free(html);

   // send mail

   return sendMail(to, alertMailSubject.c_str(), alertMailBody.c_str(), "text/html");
}

//***************************************************************************
// Is In Time Range
//***************************************************************************

bool HomeCtl::isInTimeRange(const std::vector<Range>* ranges, time_t t)
{
   for (auto it = ranges->begin(); it != ranges->end(); ++it)
   {
      if (it->inRange(l2hhmm(t)))
      {
         tell(eloDebug2, "Debug2: %d in time range '%d-%d'", l2hhmm(t), it->from, it->to);
         return true;
      }
   }

   return false;
}

//***************************************************************************
// Schedule Aggregate
//***************************************************************************

int HomeCtl::scheduleAggregate()
{
   struct tm tm = {0};
   time_t now {0};

   if (!aggregateHistory)
   {
      tell(eloInfo, "NO aggregateHistory configured!");
      return done;
   }

   // calc today at 01:00:00

   now = time(0);
   localtime_r(&now, &tm);

   tm.tm_sec = 0;
   tm.tm_min = 0;
   tm.tm_hour = 1;
   tm.tm_isdst = -1;               // force DST auto detect

   nextAggregateAt = mktime(&tm);

   // if in the past ... skip to next day ...

   if (nextAggregateAt <= time(0))
      nextAggregateAt += tmeSecondsPerDay;

   tell(eloAlways, "Scheduled aggregation for '%s' with interval of %d minutes",
        l2pTime(nextAggregateAt).c_str(), aggregateInterval);

   return success;
}

//***************************************************************************
// Aggregate
//***************************************************************************

int HomeCtl::aggregate()
{
   char* stmt {};
   time_t history {time(0) - (aggregateHistory * tmeSecondsPerDay)};
   int aggCount {0};
   int status {fail};

   tell(eloAlways, "Starting aggregation ..");
   asprintf(&stmt,
            "replace into samples "
            "  select address, type, 'A' as aggregate, "
            "    CONCAT(DATE(time), ' ', SEC_TO_TIME((TIME_TO_SEC(time) DIV %d) * %d)) + INTERVAL %d MINUTE time, "
            "    unix_timestamp(sysdate()) as inssp, unix_timestamp(sysdate()) as updsp, "
            "    round(sum(value)/count(*), 2) as value, text, count(*) samples "
            "  from "
            "    samples "
            "  where "
            "    aggregate = 'S' and "
            "    time <= from_unixtime(%lld) "
            "  group by "
            "    CONCAT(DATE(time), ' ', SEC_TO_TIME((TIME_TO_SEC(time) DIV %d) * %d)) + INTERVAL %d MINUTE, address, type;",
            aggregateInterval * tmeSecondsPerMinute, aggregateInterval * tmeSecondsPerMinute, aggregateInterval,
            (long long)history,
            aggregateInterval * tmeSecondsPerMinute, aggregateInterval * tmeSecondsPerMinute, aggregateInterval);

   tell(eloAlways, "Starting aggregation ...");

   if (connection->query(aggCount, "%s", stmt) == success)
   {
      tell(eloDebug, "Aggregation: [%s]", stmt);
      free(stmt);

      // Einzelmesspunkte löschen ... (die Samples der GPS Touren (aggregate 'T') bleiben erhalten)

      asprintf(&stmt, "aggregate = 'S' and time <= from_unixtime(%lld)", (long long)history);

      if ((status = tableSamples->deleteWhere("%s", stmt)) == success)
         tell(eloAlways, "Aggregation with interval of %d minutes done; Created %d aggregation rows", aggregateInterval, aggCount);
   }

   free(stmt);
   tell(eloAlways, ".. aggregation %s", status == success ? "done" : "failed");
   scheduleAggregate();      // schedule next aggregation even in case of error!

   return success;
}

int HomeCtl::sendMail(const char* receiver, const char* subject, const char* body, const char* mimeType)
{
   char* command {};
   int result {0};

   asprintf(&command, "%s '%s' '%s' '%s' '%s'", mailScript.c_str(), subject, body, mimeType, receiver);
   result = system(command);
   free(command);

   if (eloquence & eloDebug)
      tell(eloInfo, "Send mail '%s' with [%s] to '%s'", subject, body, receiver);
   else
      tell(eloInfo, "Send mail '%s' to '%s'", subject, receiver);

   return result;
}

// the types of the sensors delivered by p4mqttd (the others with the prefix P4 are the ones of the homectld)

static bool isP4MqttdType(const char* type)
{
   for (const char* t : { "P4VA", "P4DO", "P4DI", "P4AO", "P4UD" })
      if (strcmp(type, t) == 0)
         return true;

   return false;
}

//***************************************************************************
// Add Value Fact
//***************************************************************************

int HomeCtl::addValueFact(int addr, const char* type, int factor, const char* name, const char* unit,
                         const char* aTitle, int rights, const char* choices, SensorOptions options, const char* parameter)

{
   const char* title {!isEmpty(aTitle) ? aTitle : name};

   // check / add to valueFacts

   tableValueFacts->clear();
   tableValueFacts->setValue("TYPE", type);
   tableValueFacts->setValue("ADDRESS", addr);

   bool exist {tableValueFacts->find()};
   // tell(eloAlways, "addValueFact(%d, %s, %d, %s, %s, %s, ...) [%s/%d]", addr, type, factor, name, unit, title, aTitle, exist);

   if (!exist)
   {
      tell(eloAlways, "Add ValueFact '%u' '%s'", addr, type);

      tableValueFacts->setValue("NAME", name);
      tableValueFacts->setValue("TITLE", title);
      tableValueFacts->setValue("FACTOR", factor);
      tableValueFacts->setValue("RIGHTS", rights);
      tableValueFacts->setValue("STATE", "D");
      tableValueFacts->setValue("OPTIONS", options);

      if (!isEmpty(unit))
         tableValueFacts->setValue("UNIT", unit);

      if (!isEmpty(parameter))
         tableValueFacts->setValue("PARAMETER", parameter);

      if (!isEmpty(choices))
         tableValueFacts->setValue("CHOICES", choices);

      tableValueFacts->store();
      initSensorByFact(type, addr);

      if (initialized)
         valueFactsChanged = true;            // update web clients (done collected in meanwhile())

      return 1;                               // 1 for 'added'
   }

   tableValueFacts->clearChanged();

   // choices can change dynamic (by script response)

   if (!isEmpty(choices))
      tableValueFacts->setValue("CHOICES", choices);

   // the capabilities of the lights (switch / dim / color) are taken from deCONZ / free@home on every start

   if (isSingleLight(type))
      tableValueFacts->setValue("OPTIONS", options);

   // the names of the deCONZ devices (renamed in Phoscon), of the weather sensors (delivered by the daemon)
   //  and of the sensors of the S 3200 (p4mqttd, e.g. 'Heizkreis 02 Pumpe') - the own title (usrtitle) stays

   bool takeName {strncmp(type, "DZ", 2) == 0 || strncmp(type, "FH", 2) == 0 || strcmp(type, "WEA") == 0 || (isP4MqttdType(type) && !isEmpty(title))};

   if (takeName)
   {
      tableValueFacts->setValue("NAME", name);
      tableValueFacts->setValue("TITLE", title);
   }

   // the unit of the deCONZ / free@home sensors comes by the device type (e.g. 'btn' of the switches,
   //  added later) - taken only if the fact has none, the unit can be changed in the IO setup

   if ((strncmp(type, "DZ", 2) == 0 || strncmp(type, "FH", 2) == 0) && !isEmpty(unit)
       && isEmpty(tableValueFacts->getStrValue("UNIT")))
      tableValueFacts->setValue("UNIT", unit);

   // the default widget options of the sensors of the S 3200 (p4mqttd) follow the version of the service,
   //  the user changes the widgets, not the 'parameter'

   if (strncmp(type, "P4", 2) == 0 && !isEmpty(parameter))
      tableValueFacts->setValue("PARAMETER", parameter);

   if (strcmp(type, "SC") != 0)
   {
      if (tableValueFacts->getChanges())
      {
         tableValueFacts->store();

         if (takeName)
         {
            initSensorByFact(type, addr);

            if (initialized)
               valueFactsChanged = true;         // update web clients
         }

         return 2;                               // 2 for 'modified'
      }

      return done;
   }

   // für SC Sensoren wird der valuefact in initScripts erst 'roh' angelegt
   // um dann in der daruf folgenden Schleife aktualisiert zu werden, daher ist hier
   // ein update nötig!

   // already exist, update ...

   tableValueFacts->clearChanged();

   tableValueFacts->setValue("NAME", name);
   tableValueFacts->setValue("TITLE", title);
   tableValueFacts->setValue("FACTOR", factor);
   // tell(eloAlways, "Update right of '%s0x%x' to (%d)", type, addr, rights);

   tableValueFacts->setValue("RIGHTS", rights);
   tableValueFacts->setValue("OPTIONS", options);

   if (!tableValueFacts->hasValue("UNIT", unit))
      tableValueFacts->setValue("UNIT", unit);

   if (!isEmpty(parameter))
      tableValueFacts->setValue("PARAMETER", parameter);

   if (tableValueFacts->getChanges())
   {
      tableValueFacts->store();
      return 2;                                // 2 for 'modified'
   }

   return done;
}

//***************************************************************************
// Dispatch Mqtt Command Request
//   Format: {"state": "OFF", "brightness": 255}
//***************************************************************************

int HomeCtl::dispatchMqttHaCommandRequest(json_t* jData, const char* topic)
{
   auto it = hassCmdTopicMap.find(topic);

   if (it != hassCmdTopicMap.end())
   {
      const char* state = getStringFromJson(jData, "state", "");

      if (isEmpty(state))
         return fail;

      // #TODO only the deCONZ lights (DZL) get a command topic (see hass.c) - switch them here
      //  (state "ON" / "OFF", brightness), until then the commands are ignored
   }

   return success;
}

//***************************************************************************
// Dispatch Node-Red Command's Request
//   Format:  '[{ "command" : "set", "id" : 'SC:0x9', "value" : "on|off" }, ...]'
//***************************************************************************

int HomeCtl::dispatchNodeRedCommands(const char* topic, json_t* jObject)
{
   if (json_is_array(jObject))
   {
      size_t index {0};
      json_t* jCommand {};

      json_array_foreach(jObject, index, jCommand)
         dispatchNodeRedCommand(jCommand);
   }
   else
   {
      dispatchNodeRedCommand(jObject);
   }

   return success;
}

//***************************************************************************
// Dispatch Node-Red Command Request
//   Format:  '{ "command" : "set", "id" : 'SC:0x9', "value" : "on|off", "bri" : 100 }'
//***************************************************************************

int HomeCtl::dispatchNodeRedCommand(json_t* jObject)
{
   const char* command {getStringFromJson(jObject, "command", "set")};
   const char* key {getStringFromJson(jObject, "id")};

   if (!key)
   {
      tell(eloAlways, "Error: Node-Red: Got message without id from node-red, command was '%s'", command);
      return fail;
   }

   int bri = getIntFromJson(jObject, "bri", na);
   int transitiontime = getIntFromJson(jObject, "transitiontime", na);
   const char* sState = getStringFromJson(jObject, "state", "off");
   if (!sState) sState = "off";
   bool state = strcasecmp(sState, "on") == 0;

   auto tuple = split(key, ':');
   uint address = strtol(tuple[1].c_str(), nullptr, 0);
   tell(eloNodeRed, "Node-Red: switch %s to %d (%d/%d)", key, state, bri, transitiontime);
   toggleIo(address, tuple[0].c_str(), state, bri, transitiontime);

   return success;
}

//***************************************************************************
// Weather Sensors
//   the current weather (the first step of the forecast) as single sensors, the forecast
//   itself (city and the 3 hour steps) as JSON text of WEA:0x01 (dialog of the WEBIF,
//   see weatherForecast() of dashboard.js); WEA:0x02 - 0x04 are the Windy widgets
//***************************************************************************

// a coordinate for an URL, always with '.' (the daemon runs with the locale of the system, '%f'
//  would print '50,303' with a german one)

static std::string urlCoordinate(double value)
{
   char buf[32];
   snprintf(buf, sizeof(buf), "%.6f", value);

   for (char* p = buf; *p; p++)
      if (*p == ',')
         *p = '.';

   return buf;
}

struct WeatherSensor
{
   uint address;
   const char* name;
   const char* unit;
   const char* title;
   const char* path;          // path in the OpenWeatherMap JSON
   bool text;
};

static const WeatherSensor weatherSensors[] =
{
   {  1, "forecast",  "txt", "Wettervorhersage 5 Tage", nullptr,                true  },
   {  5, "temp",      "°C",  "Temperatur",           "main/temp",               false },
   {  6, "tempfeels", "°C",  "Gefühlte Temperatur",  "main/feels_like",         false },
   {  7, "humidity",  "%",   "Luftfeuchte",          "main/humidity",           false },
   {  8, "pressure",  "hPa", "Luftdruck",            "main/pressure",           false },
   {  9, "windspeed", "m/s", "Wind",                 "wind/speed",              false },
   { 10, "windgust",  "m/s", "Windböen",             "wind/gust",               false },
   { 11, "winddir",   "°",   "Windrichtung",         "wind/deg",                false },
   { 12, "detail",    "txt", "Wetterlage",           "weather[0]/description",  true  },
   { 13, "icon",      "txt", "Wettersymbol",         "weather[0]/icon",         true  },
   { 14, "city",      "txt", "Wetter Ort",           nullptr,                   true  }
};

//***************************************************************************
// Update Weather
//
// Format (one step of the forecast in 'list'):
//   { "dt":1640765212,
//     "main":{"temp":8.49,"feels_like":8.49,"temp_min":7.1,"temp_max":9.55,"pressure":1008,"humidity":89},
//     "weather":[{"id":804,"main":"Clouds","description":"Bedeckt","icon":"04d"}],
//     "clouds":{"all":100},
//     "wind":{"speed":0.89,"deg":238,"gust":3.58},
//     "visibility":10000, "pop":0.2 }
//
//  https://openweathermap.org/forecast5
//  Get the free API Key here: https://openweathermap.org/price
//***************************************************************************

int HomeCtl::updateWeather()
{
   static time_t nextWeatherAt {0};

   if (openWeatherApiKey.empty())
      return done;

   if (time(0) < nextWeatherAt)
      return done;

   nextWeatherAt = time(0) + weatherInterval*tmeSecondsPerMinute;

   // the sensors and their WS update (also to invalidate them on error)

   auto publish = [this]()
   {
      for (const auto& ws : weatherSensors)
      {
         if (sensors["WEA"][ws.address].type.empty())
            continue;

         json_t* ojData {json_object()};
         sensor2Json(ojData, "WEA", ws.address);
         sensorValue2Json(ojData, "WEA", ws.address);

         char* tuple {};
         asprintf(&tuple, "%s:0x%02x", "WEA", ws.address);
         jsonSensorList[tuple] = ojData;
         free(tuple);
      }

      pushDataUpdate("update", 0L);
   };

   auto invalidate = [this, &publish]()
   {
      for (const auto& ws : weatherSensors)
         sensors["WEA"][ws.address].invalidate();

      publish();
   };

   cCurl localCurl;
   localCurl.init();

   MemoryStruct data;
   int size {0};
   char* url {};

   GpsCoordinate pos {location()};

   asprintf(&url, "https://api.openweathermap.org/data/2.5/forecast?appid=%s&units=metric&lang=de&lat=%s&lon=%s",
            openWeatherApiKey.c_str(), urlCoordinate(pos.latitude).c_str(), urlCoordinate(pos.longitude).c_str());

   tell(eloWeather, "-> (openweathermap) [%s]", url);
   int status {localCurl.downloadFile(url, size, &data, 2)};

   if (status != success)
   {
      tell(eloAlways, "Error: Requesting weather at '%s' failed", url);
      free(url);
      localCurl.exit();
      invalidate();
      return fail;
   }

   free(url);
   localCurl.exit();
   tell(eloWeather, "<- (openweathermap) [%s]", data.memory);

   json_t* jData {jsonLoad(data.memory)};
   const json_t* jArray {jData ? getObjectFromJson(jData, "list") : nullptr};
   json_t* jCurrent {jArray ? json_array_get(jArray, 0) : nullptr};

   if (!jCurrent)
   {
      tell(eloAlways, "Error: Got unexpected weather data from openweathermap");
      json_decref(jData);
      invalidate();
      return fail;
   }

   // the place of OpenWeatherMap is the next bigger one of its list (e.g. 'Assenheim' for Bruchenbrücken),
   //  the name of OpenStreetMap is more exact, OWM only as fallback

   std::string city {placeName(pos)};

   if (city.empty())
      city = getStringByPath(jData, "city/name", "");

   // the forecast

   json_t* jWeather {json_object()};
   json_t* jForecasts {json_array()};

   json_object_set_new(jWeather, "city", json_string(city.c_str()));
   json_object_set_new(jWeather, "forecasts", jForecasts);

   size_t index {0};
   json_t* jObj {};

   json_array_foreach(jArray, index, jObj)
   {
      json_t* jFcItem {json_object()};
      json_array_append_new(jForecasts, jFcItem);
      weather2json(jFcItem, jObj);
   }

   char* forecast {json_dumps(jWeather, JSON_REAL_PRECISION(4))};
   json_decref(jWeather);

   // the sensors

   for (const auto& ws : weatherSensors)
   {
      addValueFact(ws.address, "WEA", 1, ws.name, ws.unit, ws.title);

      if (sensors["WEA"][ws.address].type.empty())
         initSensorByFact("WEA", ws.address);

      SensorData& sensor {sensors["WEA"][ws.address]};

      sensor.kind = ws.text ? "text" : "value";

      if (ws.address == 1)
         sensor.setText(forecast);
      else if (strcmp(ws.name, "city") == 0)
         sensor.setText(city);
      else if (ws.text)
         sensor.setText(getStringByPath(jCurrent, ws.path, ""));
      else
         sensor.setValue(getDoubleByPath(jCurrent, ws.path, 0.0));     // e.g. no gust at calm
   }

   free(forecast);
   json_decref(jData);
   publish();

   return done;
}

//***************************************************************************
// Place Name
//   the name of the place at 'pos' by the reverse geocoding of OpenStreetMap (Nominatim, as
//   gpsmqtt.py), requested again only if the position moved (~500m), empty on error
//   usage policy (https://operations.osmfoundation.org/policies/nominatim/): max 1 request/s,
//   an own user agent, cache the results
//***************************************************************************

std::string HomeCtl::placeName(const GpsCoordinate& pos)
{
   static GpsCoordinate lastPos {na, na};
   static std::string lastName;

   if (!lastName.empty() && fabs(pos.latitude - lastPos.latitude) < 0.005 && fabs(pos.longitude - lastPos.longitude) < 0.005)
      return lastName;

   cCurl localCurl;
   localCurl.init();

   MemoryStruct data;
   int size {0};
   char* url {};

   asprintf(&url, "https://nominatim.openstreetmap.org/reverse?format=jsonv2&zoom=14&accept-language=de&lat=%s&lon=%s",
            urlCoordinate(pos.latitude).c_str(), urlCoordinate(pos.longitude).c_str());

   tell(eloWeather, "-> (nominatim) [%s]", url);
   int status {localCurl.downloadFile(url, size, &data, 5, "homectld")};
   localCurl.exit();

   if (status != success)
   {
      tell(eloAlways, "Info: Requesting the place name at '%s' failed", url);
      free(url);
      return lastName;                            // the last known one (or empty)
   }

   free(url);
   tell(eloWeather, "<- (nominatim) [%s]", data.memory);

   json_t* jData {jsonLoad(data.memory)};
   json_t* jAddress {jData ? getObjectFromJson(jData, "address") : nullptr};
   std::string name;

   // the smallest part which is a place (a village / a district of a town before the town)

   for (const char* field : { "village", "hamlet", "suburb", "town", "city", "municipality", "county" })
   {
      const char* value {getStringFromJson(jAddress, field)};

      if (!isEmpty(value))
      {
         name = value;
         break;
      }
   }

   json_decref(jData);

   if (!name.empty())
   {
      lastPos = pos;
      lastName = name;
   }

   return name;
}

//***************************************************************************
// Weather 2 Json
//***************************************************************************

int HomeCtl::weather2json(json_t* jWeather, json_t* owmWeather)
{
   json_object_set_new(jWeather, "stime", json_string(l2pTime(getIntFromJson(owmWeather, "dt")).c_str()));
   json_object_set_new(jWeather, "time", json_integer(getIntFromJson(owmWeather, "dt")));
   json_object_set_new(jWeather, "detail", json_string(getStringByPath(owmWeather, "weather[0]/description")));
   json_object_set_new(jWeather, "icon", json_string(getStringByPath(owmWeather, "weather[0]/icon")));
   json_object_set_new(jWeather, "temp", json_real(getDoubleByPath(owmWeather, "main/temp")));
   json_object_set_new(jWeather, "tempfeels", json_real(getDoubleByPath(owmWeather, "main/feels_like")));
   json_object_set_new(jWeather, "tempmax", json_real(getDoubleByPath(owmWeather, "main/temp_max")));
   json_object_set_new(jWeather, "tempmin", json_real(getDoubleByPath(owmWeather, "main/temp_min")));
   json_object_set_new(jWeather, "humidity", json_real(getIntByPath(owmWeather, "main/humidity")));
   json_object_set_new(jWeather, "pressure", json_real(getIntByPath(owmWeather, "main/pressure")));
   json_object_set_new(jWeather, "windspeed", json_real(getDoubleByPath(owmWeather, "wind/speed")));
   json_object_set_new(jWeather, "windgust", json_real(getDoubleByPath(owmWeather, "wind/gust")));
   json_object_set_new(jWeather, "winddir", json_real(getIntByPath(owmWeather, "wind/deg")));
   json_object_set_new(jWeather, "clouds", json_integer(getIntByPath(owmWeather, "clouds/all", 0)));                 // [%]
   json_object_set_new(jWeather, "pop", json_integer(lround(getDoubleByPath(owmWeather, "pop", 0.0) * 100)));       // probability of precipitation [%]
   json_object_set_new(jWeather, "rain", json_real(getDoubleByPath(owmWeather, "rain/3h", 0.0)));                   // [mm / 3h]
   json_object_set_new(jWeather, "snow", json_real(getDoubleByPath(owmWeather, "snow/3h", 0.0)));                   // [mm / 3h]

   return done;
}

//***************************************************************************
// Dispatch Deconz
//   Format: {"type": "DZL", "address": 29, "state": false, "bri": 80}
//           {"type": "DZS", "address": 25, "btnevent": 1002}
//           {"type": "DZS", "address": 33, "presence": true}
//***************************************************************************

int HomeCtl::dispatchDeconz()
{
   cMyMutexLock lock(&Deconz::messagesInMutex);

   while (!Deconz::messagesIn.empty())
   {
      tell(eloDeconz, "<- (DECONZ) '%s'", Deconz::messagesIn.front().c_str());

      const char* msg{Deconz::messagesIn.front().c_str()};

      if (strcmp(msg, "WS CONNECTED") == 0)
      {
         Deconz::messagesIn.pop();
         tell(eloAlways, "DECONZ: Init devices on WS connected");
         int status = deconz.initDevices();
         deconzReady = deconzReady || status == success;    // the time control may catch up missed limits now

         // deCONZ (re)started: it creates the resources of devices found by a new DDF some seconds
         //  after the websocket is up and without 'added' event -> once more later (zigbeeService())

         deconzReinitAt = time(0) + deconzReinitDelay;
         return status;
      }

      json_t* oData {jsonLoad(msg)};

      // new / deleted devices - processed by zigbeeService() outside of the lock (REST calls of deCONZ)

      if (oData && json_object_get(oData, "dzevent"))
      {
         deconzEvents.push(msg);
         json_decref(oData);
         Deconz::messagesIn.pop();
         continue;
      }

      const char* type {getStringFromJson(oData, "type")};
      int address {getIntFromJson(oData, "address")};
      SensorData* sensor {getSensor(type, address)};

      if (!sensor)
      {
         json_decref(oData);      // free the json object
         Deconz::messagesIn.pop();
         return done;
      }

      bool state {getBoolFromJson(oData, "state")};
      double value {getDoubleFromJson(oData, "value")};
      time_t at {(time_t)getIntFromJson(oData, "lastupdated", 0)};   // init: last data at deCONZ
      time_t now {at > 0 ? at : time(0)};
      int bri {getIntFromJson(oData, "bri", na)};
      int hue {getIntFromJson(oData, "hue", 0)};
      int sat {getIntFromJson(oData, "sat", 0)};

      bool light {isLight(type)};
      if (getObjectFromJson(oData, "state"))
         sensor->setState(state, now);
      else if (getObjectFromJson(oData, "value"))
         sensor->setValue(value, now);
      else if (getObjectFromJson(oData, "btnevent"))
         sensor->setValue(getIntFromJson(oData, "btnevent"), now);
      else if (getObjectFromJson(oData, "presence"))
      {
         // the value too - the symbol widgets of the dashboard show 'value' (was always 0, an update
         //  without 'value' was shown as motion, the list of all sensors as none)

         sensor->setState(getBoolFromJson(oData, "presence"), now);
         sensor->value = (double)sensor->state;
      }


      // switches and motion sensors are events for the light rules - also the same value again
      //  (processed by performLightRules() outside of the lock)

      if (getObjectFromJson(oData, "btnevent"))
         lightRuleEvents.push_back({ type, (uint)address, getIntFromJson(oData, "btnevent"), na });
      else if (getObjectFromJson(oData, "presence"))
         lightRuleEvents.push_back({ type, (uint)address, na, getBoolFromJson(oData, "presence") });

      // the brightness of a light only while it is on - switched off with a transition it reports the
      //  brightness while dimming down (e.g. 249 -> 79), kept as its brightness (symbol, color dialog dark);
      //  taken anyway if none is known yet (start)

      if (getObjectFromJson(oData, "bri") && (!light || sensor->state || sensor->value <= 0))
         sensor->setValue(bri);

      if (getObjectFromJson(oData, "hue") && sensor->hue != hue)
      {
         sensor->hue = hue;
         sensor->markChanged();
      }

      if (getObjectFromJson(oData, "sat") && sensor->sat != sat)
      {
         sensor->sat = sat;
         sensor->markChanged();
      }

      // white mode of the color lights (color temperature), the range comes with the init only

      if (getObjectFromJson(oData, "ct") && sensor->ct != getIntFromJson(oData, "ct"))
      {
         sensor->ct = getIntFromJson(oData, "ct");
         sensor->markChanged();
      }

      if (getObjectFromJson(oData, "colormode") && sensor->colorMode != getStringFromJson(oData, "colormode", ""))
      {
         sensor->colorMode = getStringFromJson(oData, "colormode", "");
         sensor->markChanged();
      }

      if (getObjectFromJson(oData, "ctmin"))
      {
         sensor->ctMin = getIntFromJson(oData, "ctmin");
         sensor->ctMax = getIntFromJson(oData, "ctmax");
      }

      // also for messages without one of the above - not for a battery only (deCONZ reports it also
      //  for sensors without data, e.g. at its start)

      bool batteryOnly {getObjectFromJson(oData, "battery") && json_object_size(oData) == 3};   // type, address, battery

      if (!batteryOnly)
         sensor->touch(now);

      sensor->setLastJson("deconz", msg);

      // the battery comes with the init and its own events only, keep it for the other ones
      //  (no touch - it says nothing about the data of the sensor, the WS update follows anyway)

      if (getObjectFromJson(oData, "battery"))
         sensor->battery = getIntFromJson(oData, "battery");

      // data of a measuring sensor too old at the init -> invalid (e.g. empty battery)

      if (at > 0 && isDeconzMeasuring(sensor->unit) && at < time(0) - deconzMaxAge)
         sensor->invalidate(at);

      // send update to WS
      {
         json_t* ojData {json_object()};
         sensor2Json(ojData, type, address);

         if (getObjectFromJson(oData, "state"))
         {
            // always all of them (as by the 'all' update) - the WEBIF replaces the data of the sensor, an
            //  event without brightness / color (e.g. only 'on') lost them there (symbol and color dialog
            //  dark resp. without color)

            json_object_set_new(ojData, "value", json_integer(sensor->state));
            json_object_set_new(ojData, "score", json_integer(sensor->value));
            json_object_set_new(ojData, "hue", json_integer(sensor->hue));
            json_object_set_new(ojData, "sat", json_integer(sensor->sat));
         }
         else if (!light)
         {
            // switches: the button event; always the value - the WEBIF replaces the data of the sensor,
            //  without it (e.g. the init of a motion sensor, only 'lastupdated' / 'battery') the
            //  symbol was shown as 'on' until the next update

            json_object_set_new(ojData, "value", json_real(sensor->value));
         }

         if (sensor->battery != na)
            json_object_set_new(ojData, "battery", json_integer(sensor->battery));

         char* tuple {};
         asprintf(&tuple, "%s:0x%02x", type, address);
         jsonSensorList[tuple] = ojData;
         free(tuple);

         pushDataUpdate("update", 0L);
      }

      mqttHaPublish(sensors[type][address]);
      mqttNodeRedPublishSensor(sensors[type][address]);

      json_decref(oData);      // free the json object
      Deconz::messagesIn.pop();
   }

   return success;
}

//***************************************************************************
// Dispatch free@home
//   the messages of the websocket (FreeAtHome), the configuration is read after each connect
//   and when devices are added / removed
//***************************************************************************

int HomeCtl::dispatchFreeAtHome()
{
   if (!freeAtHomeAvailable)
      return done;

   std::vector<std::string> messages;

   {
      cMyMutexLock lock(&FreeAtHome::messagesInMutex);

      while (!FreeAtHome::messagesIn.empty())
      {
         messages.push_back(FreeAtHome::messagesIn.front());
         FreeAtHome::messagesIn.pop();
      }
   }

   for (const auto& msg : messages)
   {
      std::vector<FreeAtHome::Update> updates;

      if (msg == "WS CONNECTED")
      {
         int status {freeAtHome.readConfiguration(updates)};
         freeAtHomeReady = freeAtHomeReady || status == success;    // the time control may catch up missed limits now
      }
      else
      {
         bool reread {false};
         freeAtHome.processMessage(msg.c_str(), updates, reread);

         if (reread)
         {
            tell(eloAlways, "FREEATHOME: Devices added / removed, reading the configuration");
            freeAtHome.readConfiguration(updates);
         }
      }

      for (const auto& u : updates)
         freeAtHomeApply(u);
   }

   return done;
}

void HomeCtl::freeAtHomeApply(const FreeAtHome::Update& u)
{
   SensorData* sensor {getSensor(u.type.c_str(), u.address)};

   if (!sensor)
      return;

   time_t now {time(0)};
   bool light {isLight(u.type)};

   if (u.state != na)
   {
      sensor->setState(u.state, now);

      if (!light)
         sensor->value = (double)sensor->state;     // motion, rain - the symbol widgets show 'value'

      if (!light && !u.init && sensor->unit == "mov")
         lightRuleEvents.push_back({ u.type, u.address, na, u.state });
   }

   // the brightness of a light only while it is on (a dimmer may report 0 when off), keep it as its brightness

   if (u.bri != na && (sensor->state || sensor->value <= 0))
      sensor->setValue(u.bri, now);

   if (u.ct != na && sensor->ct != u.ct)
   {
      sensor->ct = u.ct;
      sensor->colorMode = "ct";
      sensor->markChanged(now);
   }

   if (u.ctMin != na)
   {
      sensor->ctMin = u.ctMin;
      sensor->ctMax = u.ctMax;
   }

   if (u.level != na)
   {
      sensor->setValue(u.level, now);
      sensor->state = u.level > 0;
   }

   if (u.moving != na)
   {
      sensor->working = u.moving > 0;

      if (u.moving == 1)
         sensor->lastDir = dirOpen;
      else if (u.moving == 2)
         sensor->lastDir = dirClose;

      sensor->markChanged(now);
   }

   if (u.btnevent != na)
   {
      sensor->setValue(u.btnevent, now);

      if (!u.init)
         lightRuleEvents.push_back({ u.type, u.address, u.btnevent, na });
   }

   if (u.hasValue)
      sensor->setValue(u.value, now);

   // update to the WEBIF - always the value (the WEBIF replaces the data of the sensor)

   json_t* ojData {json_object()};
   sensor2Json(ojData, u.type.c_str(), u.address);

   if (light)
   {
      json_object_set_new(ojData, "value", json_integer(sensor->state));
      json_object_set_new(ojData, "score", json_integer(sensor->value));
      json_object_set_new(ojData, "hue", json_integer(sensor->hue));
      json_object_set_new(ojData, "sat", json_integer(sensor->sat));
   }
   else
      json_object_set_new(ojData, "value", json_real(sensor->value));

   char* tuple {};
   asprintf(&tuple, "%s:0x%02x", u.type.c_str(), u.address);
   jsonSensorList[tuple] = ojData;
   free(tuple);

   pushDataUpdate("update", 0L);

   mqttHaPublish(*sensor);
   mqttNodeRedPublishSensor(*sensor);
}

//***************************************************************************
// Homematic Interface (via node-red)
//***************************************************************************

int HomeCtl::dispatchHomematicRpcResult(const char* message)
{
   json_t* jData {jsonLoad(message)};

   if (!jData)
   {
      tell(eloAlways, "Error: (home-matic) Can't parse json in '%s'", message);
      return fail;
   }

   if (!json_is_array(jData))
      tell(eloHomeMatic, "<- (home-matic) '%s'", message);

   // the answer of getParamset(uuid, "VALUES") - without the uuid, the requests are sent one by one

   if (json_is_object(jData))
   {
      if (!homeMaticValueRequests.empty())
      {
         homeMaticParamset(homeMaticValueRequests.front().c_str(), jData);
         homeMaticValueRequests.pop_front();
         homeMaticRequestNext();
      }

      json_decref(jData);
      return done;
   }

   size_t index {0};
   json_t* jItem {};
   bool blinds {false};

   json_array_foreach(jData, index, jItem)
   {
      std::string hmType = getStringFromJson(jItem, "TYPE", "");
      const char* uuid = getStringFromJson(jItem, "ADDRESS");

      if (!uuid || hmType != "BLIND")
         continue;

      if (eloquence & eloHomeMatic)
      {
         char* p = json_dumps(jItem, JSON_REAL_PRECISION(4));
         tell(eloHomeMatic, "<- (home-matic) '%s'", p);
         free(p);
      }

      tell(eloHomeMatic, "%zu) '%s', type '%s', direction %d", index, uuid, hmType.c_str(),
           getIntFromJson(jItem, "DIRECTION", na));

      // value fact HMB for the blind (table 'homematic': uuid -> address)

      homeMaticAddBlind(uuid, getIntFromJson(jItem, "DIRECTION", 0) == 2 ? 2 : 1);

      homeMaticValueRequests.push_back(uuid);
      blinds = true;
   }

   json_decref(jData);

   if (blinds)
      homeMaticRequestNext();

   return done;
}

//***************************************************************************
// HomeMatic - actual values of the blinds
//   getParamset(uuid, "VALUES") via the NR bridge (rpccall -> rpcresult), the answer carries
//   no uuid - therefore one request after the other, an unanswered one is dropped after 10 s
//***************************************************************************

int HomeCtl::homeMaticRequestNext()
{
   homeMaticRequestAt = 0;

   if (homeMaticValueRequests.empty() || mqttCheckConnection() != success)
      return done;

   char* request {};
   asprintf(&request, "{ \"method\" : \"getParamset\", \"parameters\" : [\"%s\", \"VALUES\"] }",
            homeMaticValueRequests.front().c_str());
   mqttWriter->write(INSTANCE "2mqtt/homematic/rpccall", request);
   tell(eloHomeMatic, "-> (home-matic) '%s' to '%s'", INSTANCE "2mqtt/homematic/rpccall", request);
   free(request);

   homeMaticRequestAt = time(0);

   return done;
}

int HomeCtl::homeMaticCheckRequests()
{
   if (homeMaticRequestAt && homeMaticRequestAt + 10 < time(0))
   {
      tell(eloAlways, "Warning: (home-matic) No answer for the values of '%s', skipping",
           homeMaticValueRequests.front().c_str());

      homeMaticValueRequests.pop_front();
      homeMaticRequestNext();
   }

   return done;
}

int HomeCtl::homeMaticParamset(const char* uuid, json_t* jValues)
{
   long address {na};

   for (const auto& [addr, u] : homeMaticUuids)
      if (u == uuid)
         address = addr;

   if (address == na || !getObjectFromJson(jValues, "LEVEL"))
      return fail;

   SensorData& sensor {sensors["HMB"][address]};
   double value {getDoubleFromJson(jValues, "LEVEL") * 100};    // to [%]

   tell(eloHomeMatic, "<- (home-matic) '%s' level %.0f%%", uuid, value);

   sensor.setState(value == 100);                               // on if completely open
   sensor.setValue(value);
   sensor.working = getBoolFromJson(jValues, "WORKING", false);

   if (getIntFromJson(jValues, "DIRECTION", 0) != 0)
      sensor.lastDir = getIntFromJson(jValues, "DIRECTION") == 2 ? dirClose : dirOpen;

   {
      json_t* ojData {json_object()};
      sensor2Json(ojData, "HMB", address);
      json_object_set_new(ojData, "value", json_real(value));

      char* tuple {};
      asprintf(&tuple, "%s:0x%02lx", "HMB", address);
      jsonSensorList[tuple] = ojData;
      free(tuple);

      pushDataUpdate("update", 0L);
   }

   mqttHaPublish(sensor);

   return done;
}

int HomeCtl::dispatchHomematicEvents(const char* message)
{
   // { "val" : 0.25,
   //   "hm" : { "device"      : "OEQ1853240",
   //            "channel"     : "OEQ1853240:1",
   //            "channelType" : "BLIND",
   //            "datapoint"   : "LEVEL",
   //            "valueStable" : 0.25 }

   tell(eloHomeMatic, "<- (home-matic) '%s'", message);

   json_t* jData = jsonLoad(message);

   if (!jData)
   {
      tell(eloAlways, "Error: (home-matic) Can't parse json in '%s'", message);
      return fail;
   }

   const char* uuid = getStringByPath(jData, "/hm/channel");
   std::string channelType = getStringByPath(jData, "/hm/channelType");
   std::string datapoint = getStringByPath(jData, "/hm/datapoint");

   if (!uuid || channelType != "BLIND")
      return done;

   tableHomeMatic->clear();
   tableHomeMatic->setValue("UUID", uuid);

   if (!selectHomeMaticByUuid->find())
   {
      json_decref(jData);
      return done;
   }

   const char* type {tableHomeMatic->getStrValue("TYPE")};
   long address {tableHomeMatic->getIntValue("ADDRESS")};
   double value {sensors[type][address].value};

   tell(eloDebug, "Debug: Got (home-matic) '%s' last value is %d", datapoint.c_str(), (int)sensors[type][address].value);
   selectHomeMaticByUuid->freeResult();

   sensors[type][address].touch();
   sensors[type][address].setLastJson("homematic/events", message);

   // for blinds:
   //  offen -> state true (on)
   //           100% (value 100)

   if (datapoint == "LEVEL")
   {
      value = getDoubleFromJson(jData, "val") * 100;     // to [%]
      sensors[type][address].setState(value == 100);     // on wenn ganz offen (offen entspricht=> 100%)
      sensors[type][address].setValue(value);
   }
   else if (datapoint == "WORKING")
      sensors[type][address].working = getBoolFromJson(jData, "val");
   else if (datapoint == "DIRECTION")
   {
      if (getIntFromJson(jData, "val") != 0)
         sensors[type][address].lastDir = getIntFromJson(jData, "val") == 2 ? dirClose : dirOpen;
   }
   else if (datapoint == "LEVEL_NOTWORKING")
   {
      value = getDoubleFromJson(jData, "val") * 100;    // to [%]
      sensors[type][address].working = false;
   }

   {
      json_t* ojData {json_object()};
      sensor2Json(ojData, type, address);
      json_object_set_new(ojData, "value", json_real(value));

      char* tuple {};
      asprintf(&tuple, "%s:0x%02lx", type, address);
      jsonSensorList[tuple] = ojData;
      free(tuple);

      pushDataUpdate("update", 0L);
   }

   mqttHaPublish(sensors[type][address]);
   mqttNodeRedPublishSensor(sensors[type][address]);
   json_decref(jData);

   return done;
}

// std::string buildStringFromCamelCase(std::string camelCaseStr)
// {
//    size_t n {0};

//    while (n+1 < camelCaseStr.length())
//    {
//       if ((islower(camelCaseStr[n]) || isdigit(camelCaseStr[n])) && isupper(camelCaseStr[n+1]))
//       {
//          camelCaseStr = camelCaseStr.substr(0,n+1) + " " + camelCaseStr.substr(n+1);
//          n++;
//       }

//       n++;
//    }

//    return camelCaseStr;
// }

//***************************************************************************
// GroWatt Interface
//
// Input:
// {
//   "meta": {
//     "mac": "C8:C9:A3:8B:0F:0C"
//   },
//   "data": {
//     "0": {
//       "name": "InverterStatus",
//       "unit": "",
//       "val": 1,
//       "text": "Normal Operation"
//     },
//     "1": {
//       "name": "InputPower",
//       "unit": "W",
//       "val": 684.6
//     },
//     "3": {
//       "name": "PV1Voltage",
//       "unit": "V",
//       "val": 97
//     },
//     "4": {
//       "name": "PV1InputCurrent",
//       "unit": "A",
//       "val": 7.6
//     },
//     ...
//***************************************************************************

int HomeCtl::dispatchGrowattEvents(const char* message)
{
   json_t* jData = jsonLoad(message);

   if (!jData)
   {
      tell(eloAlways, "Error: (GroWatt) Can't parse json in '%s'", message);
      return fail;
   }

   tell(eloGroWatt, "<- (GroWatt) '%s'", message);
   // json_t* jHoldingRegisters = getObjectFromJson(jData, "param");  // not used yet
   json_t* jInputRegisters = getObjectFromJson(jData, "data");

   if (jInputRegisters)
   {
      const char* key {};
      json_t* jObj {};

      json_object_foreach(jInputRegisters, key, jObj)
      {
         const char* type {"GROWATT"};
         std::string title = getStringFromJson(jObj, "name");
         const char* unit = getStringFromJson(jObj, "unit");
         int address = GroWatt::getAddressOf(title.c_str());  // get old address
         // int address = atoi(key);                          // the new address

         if (address < 0)
         {
            tell(eloAlways, "Warning: Failed to lookup address of Growatt sensor '%s'", key);
            continue;
         }

         std::string text = getStringFromJson(jObj, "text", "");
         const json_t* jValue  = getObjectFromJson(jObj, "val");
         double value = json_is_integer(jValue) ? json_integer_value(jValue) : json_real_value(jValue);

         sensors[type][address].kind = "value";
         sensors[type][address].setValue(value);
         sensors[type][address].setLastJson("growatt/solar", message);

         if (address == 51)                     // Laufzeit in Sekunden
         {
            char duration[100] {};
            toElapsed(value, duration);
            text = duration;
         }

         if (!text.empty())
         {
            sensors[type][address].kind = "text";
            sensors[type][address].setText(text);
         }

         // tell(eloAlways, "update samples set address = %s where address = %d and type = 'GROWATT'", key, address);
         // tell(eloAlways, "update valuefacts set address = %s where address = %d and type = 'GROWATT'", key, address);

         addValueFact(address, type, 1, title.c_str(), unit, title.c_str());

         // send update to WS
         {
            json_t* ojData {json_object()};
            sensor2Json(ojData, type, address);

            if (sensors[type][address].kind == "status")
               json_object_set_new(ojData, "value", json_integer(sensors[type][address].state));
            else
               json_object_set_new(ojData, "value", json_real(sensors[type][address].value));

            json_object_set_new(ojData, "text", json_string(sensors[type][address].text.c_str()));

            if (sensors[type][address].image.length())
               json_object_set_new(ojData, "image", json_string(sensors[type][address].image.c_str()));

            char* tuple {};
            asprintf(&tuple, "%s:0x%02x", type, address);
            jsonSensorList[tuple] = ojData;
            free(tuple);

            pushDataUpdate("update", 0L);
         }

         mqttHaPublish(sensors[type][address]);
         mqttNodeRedPublishSensor(sensors[type][address]);
      }
   }

   json_decref(jData);
   triggerProcess = true;  // growatt

   return done;
}

//***************************************************************************
// Dispatch RTL 433 MHz
//  (rtl_433)
//     { "time":"2023-07-14 20:45:32", "model":"Nexus-T", "id":60, "channel":1, "temperature_C":14.8}
//***************************************************************************

int HomeCtl::dispatchRtl433(const char* message)
{
   tell(eloMqtt, "(RTL433) <-'%s'", message);

   json_t* jData = jsonLoad(message);

   if (!jData)
   {
      tell(eloAlways, "Error: (RTL433) Can't parse json in '%s'", message);
      return fail;
   }

   const char* type {"RTL433"};
   int address = getIntFromJson(jData, "id");
   const char* unit = "°C";
   // const char* timeStr {getStringFromJson(jData, "time")};
   const char* title {getStringFromJson(jData, "model")};
   double value {getDoubleFromJson(jData, "temperature_C")};

   addValueFact(address, type, 1, title, unit, title);

   sensors[type][address].kind = "value";
   sensors[type][address].setValue(value);
   sensors[type][address].setLastJson("rtl_433", message);

   // send update to WS
   {
      json_t* ojData {json_object()};
      sensor2Json(ojData, type, address);

      json_object_set_new(ojData, "value", json_real(sensors[type][address].value));
      json_object_set_new(ojData, "text", json_string(sensors[type][address].text.c_str()));

      if (sensors[type][address].image.length())
         json_object_set_new(ojData, "image", json_string(sensors[type][address].image.c_str()));

      char* tuple {};
      asprintf(&tuple, "%s:0x%02x", type, address);
      jsonSensorList[tuple] = ojData;
      free(tuple);

      pushDataUpdate("update", 0L);
   }

   mqttHaPublish(sensors[type][address]);
   mqttNodeRedPublishSensor(sensors[type][address]);
   json_decref(jData);

   return done;
}

//***************************************************************************
// Lookup Command Topic
//***************************************************************************

const char* HomeCtl::lookupCommandTopic(const char* type, int address)
{
   std::string cmdTopicKey {type};

   if (address != na)
      cmdTopicKey = std::string(type) + ":" + std::to_string(address);

   if (commandTopicsMap.find(cmdTopicKey) == commandTopicsMap.end())
   {
      std::string topic {};
      getConfigItem(("mqttCmdTopic" + cmdTopicKey).c_str(), topic);

      if (topic.empty())
      {
         if (address == na)
            return nullptr;

         // try lookup by key like 'VIC' (without address)
         //  until some types (devices) use one topic for all addresses

         return lookupCommandTopic(type, na);
      }

      commandTopicsMap[cmdTopicKey] = topic;
   }

   if (commandTopicsMap.find(cmdTopicKey) != commandTopicsMap.end() && !commandTopicsMap[cmdTopicKey].empty())
      return commandTopicsMap[cmdTopicKey].c_str();

   return nullptr;
}

//***************************************************************************
// Dispatch ESP Log
//   log message of an ESP sketch published to '<topic-base>/log':
//   { "type": "tpms", "action": "log", "level": 1, "message": "...", "timestamp": 1234 }
//   written by syslog with facility LOCAL0 -> rsyslog puts it to /var/log/esp.log
//***************************************************************************

int HomeCtl::dispatchEspLog(const char* topic, const char* message)
{
   std::string name {topic};
   std::string text {message};

   // name by the topic: 'homectld2mqtt/tpms/log' -> 'tpms'

   if (name.length() >= strlen("/log"))
      name.resize(name.length() - strlen("/log"));

   if (name.rfind('/') != std::string::npos)
      name = name.substr(name.rfind('/') + 1);

   json_t* jData {jsonLoad(message)};

   if (jData)
   {
      name = getStringFromJson(jData, "type", name.c_str());
      text = getStringFromJson(jData, "message", message);
      json_decref(jData);
   }

   if (logstdout)
      tell(eloAlways, "ESP %s: %s", name.c_str(), text.c_str());
   else
      syslog(LOG_LOCAL0 | LOG_INFO, "%s: %s", name.c_str(), text.c_str());

   return done;
}

//***************************************************************************
// Update Unused State
//   a service reports a sensor as not connected / not configured ("unused" of the sensor
//   message, p4mqttd), the value fact gets the state 'U' - only instead of 'D', the
//   choice of the user ('A') is never changed
//***************************************************************************

int HomeCtl::updateUnusedState(const char* type, uint address, bool unused)
{
   SensorData& sensor {sensors[type][address]};

   if (sensor.unused == (int)unused)
      return done;

   sensor.unused = unused;                     // also of an active one, for its deactivation (storeIoSetup)

   if (sensor.active)
      return done;

   tableValueFacts->clear();
   tableValueFacts->setValue("TYPE", type);
   tableValueFacts->setValue("ADDRESS", (long)address);

   if (!tableValueFacts->find())
   {
      tableValueFacts->reset();
      return fail;
   }

   if (tableValueFacts->hasValue("STATE", unused ? "D" : "U"))
   {
      tell(eloDetail, "Info: Sensor %s:0x%02x '%s' is %s", type, address, tableValueFacts->getStrValue("TITLE"),
           unused ? "not connected / configured (unused)" : "used again");
      tableValueFacts->setValue("STATE", unused ? "U" : "D");
      tableValueFacts->store();

      if (initialized)
         valueFactsChanged = true;              // update web clients (done collected in meanwhile())
   }

   tableValueFacts->reset();

   return done;
}

//***************************************************************************
// Dispatch Other
//
// Data/State:
//   { "value": 77.0, "type": "P4VA", "address": 1, "unit": "°C", "title": "Abgas" }
//   { "state": 1, "address": 5, "type": "SMI260", "kind": "status", "title": "I Power On", "unit": "" }
//
// Script Trigger:
//   { "action": "trigger", "script": "lte.sh" }
//
// Registration of a topic to send "commands to the sensor:
//   { "action": "init", "type": "ALPICOOL", "topic": "homectld2mqtt/alpicool/in", "config" : true}
//   optional "restore": false - don't restore the last state of the 'status' sensors
//***************************************************************************

int HomeCtl::dispatchOther(const char* topic, const char* message)
{
   // tell(eloAlways, "Debug: Dispatch '%s'", message);

   mqttConverterSeen(topic, message);     // offered by the setup page 'MQTT Konverter'

   // check if we have a converter script - before parsing, the payload of foreign
   // devices (e.g. TASMOTA 'OFF') is usually no JSON, the script converts it

   char* converter {};
   asprintf(&converter, "%s/mqtt.d/%s.sh", confDir, strReplace("/", "_", topic).c_str());

   tell(eloDebug2, "Debug2: Checking for converter script for '%s [%s]", topic, converter);

   if (fileExists(converter))
   {
      FileStat fStat;
      fileStat(converter, fStat);

      // an empty converter script means skipping the message.

      if (!fStat.size)
      {
         free(converter);
         return done;
      }

      executeCommand("%s 'mqtt://%s/%s' '%s' '%s' %d", converter, mqttUrlPlain, INSTANCE "2mqtt/scripts", topic, message, ++mqttConverters[converter]);
      if (mqttConverters[converter] == 1)
         executeCommand("%s 'mqtt://%s/%s' '%s' '%s' %d", converter, mqttUrlPlain, INSTANCE "2mqtt/scripts", topic, message, ++mqttConverters[converter]);
      tell(eloScript, ".. '%s' done", converter);
      free(converter);
      return done;
   }

   free(converter);

   json_t* jData {jsonLoad(message)};

   if (!jData)
   {
      tell(eloAlways, "Error: (%s) Can't parse json in '%s'", topic, message);
      return fail;
   }

   std::string action {getStringFromJson(jData, "action", "update")};

   if (action == "trigger")
   {
      std::string script {getStringFromJson(jData, "script", "")};

      if (script.empty())
         return ignore;

      tell(eloScript, "Scripts: Got trigger for script '%s'", script.c_str());

      for (const auto& [address, sensor] : sensors["SC"])
      {
         if (sensor.name == script)
         {
            tell(eloAlways, "Script '%s' (%d) was triggered by MQTT", sensor.name.c_str(), address);
            callScript(address, "status");

            return done;
         }
      }

      return ignore;
   }

   // tell(eloAlways, "dispatch (%s) '%s'", topic, message);

   time_t newTime {time(0)};
   myString type = getStringFromJson(jData, "type", "");
   int address = getIntFromJson(jData, "address", na);

   // optional 'age' [s] - the data is that old (e.g. tpms resends the last reception of
   //   its caps after a restart of homectld), its time is the one of the reception

   if (int age {getIntFromJson(jData, "age", 0)}; age > 0 && age < 30 * tmeSecondsPerDay)
      newTime -= age;

   bool valid {getBoolFromJson(jData, "valid", true)};
   const char* unit {getStringFromJson(jData, "unit")};
   const char* title {getStringFromJson(jData, "title")};
   const char* color {getStringFromJson(jData, "color", "")};
   std::string kind {getStringFromJson(jData, "kind", "")};
   uint rights = getIntFromJson(jData, "rights", 0);
   const char* image {getStringFromJson(jData, "image", "")};
   const char* choices {getStringFromJson(jData, "choices", nullptr)};
   const json_t* jParameter {getObjectFromJson(jData, "parameter")};
   const char* cmdTopic {getStringFromJson(jData, "topic")};

   if (type.empty())
   {
      tell(eloAlways, "Error: Missing 'type' in '%s' (dispatchOther) [%s]", topic, message);
      json_decref(jData);
      return fail;
   }

   if (action == "init")
   {
      if (!isEmpty(cmdTopic))
      {
         std::string cmdTopicKey {type};

         if (address != na)
            cmdTopicKey = type + ":" + std::to_string(address);

         commandTopicsMap[cmdTopicKey] = cmdTopic;
         setConfigItem(("mqttCmdTopic" + cmdTopicKey).c_str(), commandTopicsMap[cmdTopicKey].c_str());
      }

      tableValueFacts->clear();

      // publish IO config of MCP sensors to i2c process via mqtt

      for (bool f = selectActiveValueFacts->find(); f; f = selectActiveValueFacts->fetch())
      {
         if (!myString(tableValueFacts->getStrValue("TYPE")).starts_with("MCP"))
            continue;

         if (!tableValueFacts->getValue("SETTINGS")->isEmpty())
         {
            json_t* jCal {jsonLoad(tableValueFacts->getStrValue("SETTINGS"), 0, true)};

            if (jCal)
            {
               publishI2CSensorConfig(tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"), jCal);
               json_decref(jCal);
            }
            else
            {
               tell(eloAlways, "Ignoring invalid JSON in settings config of '%s:0x%lx'",
                    tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"));
            }
         }
      }

      selectActiveValueFacts->freeResult();

      // restore last state - not for devices which shouldn't be switched by a restart
      //   of homectld (e.g. a TV), they send "restore": false with the init

      bool restore {getBoolFromJson(jData, "restore", true)};

      if (restore && sensors[type][address].kind == "status" && sensors[type][address].outputModes & ooUser)
      {
         bool state {false};
         OutputMode mode {omManual};

         if (loadIoState(type.c_str(), address, state, mode) == success)
         {
            if (sensors[type][address].outputModes & ooAuto)
               sensors[type][address].mode = mode;

            // set (restore) the stored state

            const char* restoreTopic {lookupCommandTopic(type.c_str(), address)};

            if (!isEmpty(restoreTopic))
               switchCommand(type, address, "toggle", restoreTopic, state ? "1" : "0");
         }
      }

      // sensor expect config?

      bool config {getBoolFromJson(jData, "config")};

      tell(eloAlways, "Info: Sensor '%s' %sexpect config, sensor topic is '%s'",
           type.c_str(), config ? "" : "don't ", cmdTopic);

      if (type == "GPS")
         gpsReceiverPublishConfig();   // the receiver settings to gpsmqtt.py

      if (config)
      {
         // store 'parameters' (with deviceId' as key) send from the device
         // and make them avalible in the configuration

         json_t* jParameters {getObjectFromJson(jData, "parameters")};
         const char* deviceid {getStringFromJson(jData, "deviceid")};

         if (!isEmpty(deviceid))
         {
            std::string name {type + ':' + deviceid};

            if (jParameters)
            {
               char* tmp {json_dumps(jParameters, JSON_REAL_PRECISION(4))};
               std::string parameters {tmp};
               bool changed {false};
               free(tmp);

               // read to avoid override, only parameters missing in the stored
               //  config (new firmware, caps learned by tpms) are added

               std::string p;
               getConfigItem(name.c_str(), p);

               if (!p.empty())
               {
                  json_t* jStored {jsonLoad(p.c_str())};

                  if (jStored && jsonAddMissing(jStored, jParameters))
                  {
                     char* merged {json_dumps(jStored, JSON_REAL_PRECISION(4))};
                     tell(eloAlways, "Info: Added new parameters of '%s' to its config", name.c_str());
                     parameters = merged;
                     changed = true;
                     free(merged);
                  }
                  else
                     parameters = p;

                  json_decref(jStored);
               }

               // check if the config item is already known

               bool exist {configItemExists(name.c_str())};

               // store/refresh the definition of the sensors config item

               addConfigItem(name.c_str(),
                             ctText,               // type
                             parameters.c_str(),   // value
                             "S",                  // kind
                             false,                // internal
                             "Sensors",            // category
                             name.c_str(),         // title
                             "after changing this setting restart homectld");  // description

               setConfigItem(name.c_str(), parameters.c_str(), "S");   // store

               if (!exist || changed)
               {
                  readConfiguration(false);

                  json_t* oJson {json_object()};
                  config2Json(oJson);
                  pushOutMessage(oJson, "config");

                  oJson = json_array();
                  configDetails2Json(oJson);
                  pushOutMessage(oJson, "configdetails");
               }
            }

            publishSensorInit(type.c_str(), name.c_str());
         }
      }

      json_decref(jData);
      return done;
   } // if (action == "init")

   if (type != "SC")
   {
      if (!title)
      {
         tell(eloAlways, "Error: Missing 'title' in '%s' (dispatchOther) [%s]", topic, message);
         json_decref(jData);
         return fail;
      }

      if (jParameter)
      {
         char* p {json_dumps(jParameter, 0)};  // don't free jParameter - only a reference to oData!

         tell(eloDebug, "Sensor parameter: '%s'", p);
         sensors[type][address].parameter = p;
         free(p);
      }

      if (type.starts_with("MCPO"))   // #TODO i2cmqtt sollte rights mit liefern!
         rights = urControl;

      if (!isEmpty(choices))          // #TODO alle mit steuerbaren choices (THEATFORD, VICTRON) sollten rights mit liefern!
         rights = urControl;

      addValueFact(address, type.c_str(), 1, title, unit, title, rights, choices, soNone, sensors[type][address].parameter.c_str());
   }

   if (type == "SC")    // SC - script sensor (send result async via MQTT)
   {
      newTime += 2;         // workaround due to async result of SC (if last is identical it's never stored)
      sensors[type][address].working = false;  // reset 'working' state (needed for SC sensors)
   }

   // the service knows if the sensor is connected / configured (p4mqttd), state 'U' of the value fact

   if (json_t* jUnused {json_object_get(jData, "unused")}; json_is_boolean(jUnused))
      updateUnusedState(type.c_str(), address, json_is_true(jUnused));

   // ignore data for not active sensors

   if (!sensors[type][address].active)
   {
      json_decref(jData);
      return done;
   }

   sensors[type][address].setLastJson(topic, message, newTime);
   sensors[type][address].maxAge = getIntFromJson(jData, "maxage", 0);   // also of invalid data (info dialog)

   // ignore invalid data - don't store, the WEBIF gets the invalid state

   if (!valid)
   {
      bool wasValid {sensors[type][address].valid()};

      sensors[type][address].invalidate(newTime);
      json_decref(jData);

      if (wasValid)
      {
         json_t* ojData {json_object()};
         sensor2Json(ojData, type.c_str(), address);
         sensorValue2Json(ojData, type.c_str(), address);

         char* tuple {};
         asprintf(&tuple, "%s:0x%02x", type.c_str(), address);
         jsonSensorList[tuple] = ojData;
         free(tuple);

         pushDataUpdate("update", 0L);
      }

      return done;
   }

   sensors[type][address].battery = getIntFromJson(jData, "battery", na);
   sensors[type][address].kind = getStringFromJson(jData, "kind", "value");

   // ignore data for impulse (outputs)

   if (sensors[type][address].impulse)
   {
      json_decref(jData);
      return done;
   }

   if (type.starts_with("ADS"))
   {
      bool changed {updateAnalogInput(address, type.c_str(), getDoubleFromJson(jData, "value"), newTime, unit)};
      json_decref(jData);

      if (changed)
         triggerProcess = true;  // ADS Sensor (an unchanged value must not clear a trigger of another sensor)

      return success;
   }

   sensors[type][address].image = image;
   sensors[type][address].color = color;

   bool changed {false};

   if (sensors[type][address].kind == "value")
   {
      changed = sensors[type][address].setValue(getDoubleFromJson(jData, "value"), newTime);
   }
   else if (sensors[type][address].kind == "status")
   {
      bool state {getBoolFromJson(jData, "state")};

      changed = sensors[type][address].setState(sensors[type][address].invert ? !state : state, newTime);
      sensors[type][address].setText(getStringFromJson(jData, "text", ""), newTime);

      if (changed && sensors[type][address].outputModes & ooUser)
         storeIoState(type.c_str(), address);
   }
   else if (sensors[type][address].kind == "text")
   {
      if (type == "P4UD" && address == 0x03)   // clock of the S 3200, p4mqttd sends the time_t only, formatted here
      {
         long t {getLongFromJson(jData, "value", 0)};   // line break between date and time for the widget
         changed = sensors[type][address].setText(t > 0 ? l2pTimeDe((time_t)t, "\n").c_str() : "", newTime);
      }
      else
         changed = sensors[type][address].setText(getStringFromJson(jData, "text", ""), newTime);
   }
   else // ??
   {
      sensors[type][address].markChanged(newTime);
      changed = true;
   }

   sensors[type][address].value = getDoubleFromJson(jData, "value"); // needed rere, retundant??

   // handle feedback inputs
   //   -> setup output state if we got a feedback input

   // #TODO for GPIO ...

   if (type.starts_with("MCPI"))
   {
      for (const auto& itType : sensors)
      {
         myString _type {itType.first};

         if (!_type.starts_with("MCPO"))
            continue;

         for (const auto& s : sensors[_type])
         {
            myString feedbackInType = s.second.feedbackInType;

            if (feedbackInType.starts_with("MCPI") && s.second.feedbackInAddress == (uint)address)
            {
               sensors[_type][s.first].setState(sensors[type][address].state);
               publishPin(_type.c_str(), s.first);
            }
         }
      }
   }

   if (changed)
   {
      // tell(eloAlways, "triggerProcess on '%s:0x%x' change to '%f' [%s]",
      //      type.c_str(), address, sensors[type][address].value, sensors[type][address].kind.c_str());

      triggerProcess = true; // dispatchOther
   }

   // the live position: also an unchanged one is taken over (after a restart the receiver may stand
   //  still for hours with 'static hold', the WEBIF asks for the position when the map page is opened);
   //  0/0 comes from a receiver without fix (e.g. right after the start of gpsmqtt.py), no position

   if (type == "GPS" && address == gpsCoordinateAddress)
   {
      GpsCoordinate c;

      if (parseGpsText(sensors[type][address].text.c_str(), c) && (c.latitude != 0.0 || c.longitude != 0.0))
      {
         bool first {!gpsCoordinate.latitude && !gpsCoordinate.longitude};

         gpsCoordinate = c;

         if (changed || first)
         {
            gpsLive(nullptr, 0);
            gpsTourUpdate(time(0));
         }
      }
   }

   // send update to WS
   {
      json_t* ojData {json_object()};
      sensor2Json(ojData, type.c_str(), address);

      if (kind == "status")
         json_object_set_new(ojData, "value", json_integer(sensors[type][address].state));
      else
         json_object_set_new(ojData, "value", json_real(sensors[type][address].value));

      json_object_set_new(ojData, "text", json_string(sensors[type][address].text.c_str()));

      if (sensors[type][address].battery != na)
         json_object_set_new(ojData, "battery", json_integer(sensors[type][address].battery));

      if (sensors[type][address].image.length())
         json_object_set_new(ojData, "image", json_string(sensors[type][address].image.c_str()));

      char* tuple {};
      asprintf(&tuple, "%s:0x%02x", type.c_str(), address);
      jsonSensorList[tuple] = ojData;
      free(tuple);

      pushDataUpdate("update", 0L);
   }

   mqttHaPublish(sensors[type][address]);
   mqttNodeRedPublishSensor(sensors[type][address]);
   json_decref(jData);

   return done;
}

//***************************************************************************
// Init Config Table
//   the configuration definition (config.c) is the source of the 'N' items,
//   they are written to the config table here. Beside this all further access
//   to the configuration is done via the config table!
//***************************************************************************

int HomeCtl::initConfigTable()
{
   std::set<std::string> known;
   int ord {0};

   // migration: 'homeMaticInterface' (on / off) is replaced by 'homeMaticBridge' (Aus | Node-RED | hmmqtt)

   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());
   tableConfig->setValue("NAME", "homeMaticInterface");

   if (tableConfig->find())
   {
      bool on {tableConfig->hasValue("VALUE", "1") || tableConfig->hasValue("VALUE", "true")};
      tableConfig->reset();

      std::string bridge;
      getConfigItem("homeMaticBridge", bridge);

      if (!on)
         bridge = "Aus";
      else if (bridge != "Node-RED" && bridge != "hmmqtt")
         bridge = "Node-RED";

      setConfigItem("homeMaticBridge", bridge.c_str());
      tell(eloAlways, "Info: Config 'homeMaticInterface' (%s) taken over by 'homeMaticBridge' = '%s'", on ? "on" : "off", bridge.c_str());
   }
   else
      tableConfig->reset();

   for (const auto& it : configuration)
   {
      known.insert(it.name);

      tableConfig->clear();
      tableConfig->setValue("OWNER", myName());
      tableConfig->setValue("NAME", it.name.c_str());

      bool insert {!tableConfig->find()};

      tableConfig->setValue("TYPE", it.type);
      tableConfig->setValue("TITLE", it.title.c_str());
      tableConfig->setValue("CATEGORY", it.category.c_str());
      tableConfig->setValue("DESCRIPTION", it.description.c_str());
      tableConfig->setValue("INTERNAL", it.internal ? "Y" : "N");
      tableConfig->setValue("KIND", it.kind.c_str());
      tableConfig->setValue("ORD", ord++);

      if (insert || it.type == ctButton)                // a button: its action comes always from the definition
         tableConfig->setValue("VALUE", it.def.c_str());

      tableConfig->store();
      tableConfig->reset();
   }

   // check the table for items no longer part of the configuration definition
   //   and for items implicitly created by setConfigItem() (they don't have a category)

   std::vector<std::string> obsolete;
   std::vector<std::string> internal;

   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());

   for (bool f = selectAllConfig->find(); f; f = selectAllConfig->fetch())
   {
      const char* name {tableConfig->getStrValue("NAME")};

      if (tableConfig->hasValue("KIND", "N"))
      {
         if (!known.count(name))
            obsolete.push_back(name);
      }
      else if (isEmpty(tableConfig->getStrValue("CATEGORY")) && !tableConfig->hasValue("INTERNAL", "Y"))
      {
         internal.push_back(name);
      }
   }

   selectAllConfig->freeResult();

   for (const auto& name : obsolete)
   {
      tell(eloAlways, "Info: Removing obsolete config item '%s'", name.c_str());
      tableConfig->deleteWhere("owner = '%s' and name = '%s'", myName(), name.c_str());
   }

   for (const auto& name : internal)
   {
      tell(eloAlways, "Info: Marking config item '%s' as internal", name.c_str());

      tableConfig->clear();
      tableConfig->setValue("OWNER", myName());
      tableConfig->setValue("NAME", name.c_str());

      if (tableConfig->find())
      {
         tableConfig->setValue("KIND", "I");
         tableConfig->setValue("INTERNAL", "Y");
         tableConfig->setValue("ORD", (long)coDynamic);
         tableConfig->store();
      }

      tableConfig->reset();
   }

   return success;
}

//***************************************************************************
// Config Item Exists
//***************************************************************************

bool HomeCtl::configItemExists(const char* name, ConfigItemType* type)
{
   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());
   tableConfig->setValue("NAME", name);

   bool exist {(bool)tableConfig->find()};

   if (exist && type)
      *type = (ConfigItemType)tableConfig->getIntValue("TYPE");

   tableConfig->reset();

   return exist;
}

//***************************************************************************
// Add Config Item
//   create/edit a config item at runtime (sensor or user defined options)
//***************************************************************************

int HomeCtl::addConfigItem(const char* name, ConfigItemType type, const char* value, const char* kind,
                          bool internal, const char* category, const char* title, const char* description,
                          int ord)
{
   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());
   tableConfig->setValue("NAME", name);

   bool insert {!tableConfig->find()};

   tableConfig->setValue("TYPE", type);
   tableConfig->setValue("TITLE", title);
   tableConfig->setValue("CATEGORY", category);
   tableConfig->setValue("DESCRIPTION", description);
   tableConfig->setValue("INTERNAL", internal ? "Y" : "N");
   tableConfig->setValue("KIND", kind);
   tableConfig->setValue("ORD", (long)ord);

   if (insert)
      tableConfig->setValue("VALUE", value);

   int status {tableConfig->store()};
   tableConfig->reset();

   return status;
}

//***************************************************************************
// Config Data
//***************************************************************************

int HomeCtl::getConfigItem(const char* name, std::string& value, const char* def)
{
   value.clear();

   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());
   tableConfig->setValue("NAME", name);

   if (tableConfig->find())
   {
      value = tableConfig->getStrValue("VALUE");
   }
   else if (!isEmpty(def))
   {
      value = def;
      setConfigItem(name, value.c_str());  // store the default
   }

   tableConfig->reset();

   return success;
}

int HomeCtl::setConfigItem(const char* name, const char* value, const char* kind)
{
   tell(eloDebug2, "Debug2: Storing config '%s' with value '%s'", name, value);
   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());
   tableConfig->setValue("NAME", name);

   // load the already stored row (if any), otherwise the update would
   //   clear all fields we don't set here (TYPE, TITLE, CATEGORY, ...)

   bool exist {(bool)tableConfig->find()};

   tableConfig->setValue("VALUE", value);

   // config option 'kind'

   // N - Normal                 - Page as described in config structure
   // U - User defined           - Page 'User Options'
   // I - Ingternal              - Page not shown
   // S - Special Sensor options - Page 'Sensors' (we get it direct from the Sensor by MQTT)
   //
   // if kind is set to the default 'N' check if we have to patch it
   // if kind is empty it's only a update of a already stores option - leave it

   if (*kind == 'N')
   {
      // the option is known if it's already stored in the config table,
      //   in this case leave its kind untouched. Otherwise it's a option
      //   created on the fly (a default of getConfigItem) -> internal

      if (exist)
      {
         kind = "";
      }
      else
      {
         kind = "I";
         tableConfig->setValue("INTERNAL", "Y");
         tableConfig->setValue("ORD", (long)coDynamic);
      }
   }

   if (!isEmpty(kind))
      tableConfig->setValue("KIND", kind);

   int status {tableConfig->store()};
   tableConfig->reset();

   return status;
}

//***************************************************************************
// Config Item as String Set (ctStringSet)
//   stored as comma separated string, elements are trimmed, empty ones dropped
//***************************************************************************

int HomeCtl::getConfigItem(const char* name, std::vector<std::string>& value, const char* def)
{
   std::string str;
   int status = getConfigItem(name, str, def);

   value = split(str, ',');
   value.erase(std::remove_if(value.begin(), value.end(), [](const std::string& s) { return s.empty(); }), value.end());

   return status;
}

int HomeCtl::setConfigItem(const char* name, const std::vector<std::string>& value, const char* kind)
{
   std::string str;

   for (const auto& s : value)
   {
      if (s.empty())
         continue;

      if (!str.empty())
         str += ",";

      str += s;
   }

   return setConfigItem(name, str.c_str(), kind);
}

int HomeCtl::getConfigItem(const char* name, int& value, int def)
{
   std::string txt;

   getConfigItem(name, txt);

   if (!txt.empty())
      value = atoi(txt.c_str());
   else if (def != na)
   {
      value = def;
      setConfigItem(name, (long)value);
   }
   else
      value = 0;

   return success;
}

int HomeCtl::getConfigItem(const char* name, long& value, long def)
{
   std::string txt;

   getConfigItem(name, txt);

   if (!txt.empty())
      value = atol(txt.c_str());
   else if (def != na)
   {
      value = def;
      setConfigItem(name, value);
   }
   else
      value = 0;

   return success;
}

int HomeCtl::setConfigItem(const char* name, long value, const char* kind)
{
   char txt[16] {};

   snprintf(txt, sizeof(txt), "%ld", value);

   return setConfigItem(name, txt, kind);
}

int HomeCtl::getConfigItem(const char* name, double& value, double def)
{
   std::string txt;

   getConfigItem(name, txt);

   if (!txt.empty())
      value = strtod(txt.c_str(), nullptr);
   else if (def != naf)
   {
      value = def;
      setConfigItem(name, value);
   }
   else
      value = 0.0;

   tell(eloDebug, "Debug: getConfigItem '%s' now %.2f [%s]", name, value, txt.c_str());

   return success;
}

int HomeCtl::setConfigItem(const char* name, double value, const char* kind)
{
   char txt[16+TB] {};
   snprintf(txt, sizeof(txt), "%.2f", value);
   return setConfigItem(name, txt, kind);
}

int HomeCtl::getConfigItem(const char* name, bool& value, bool def)
{
   std::string txt;

   getConfigItem(name, txt);

   if (!txt.empty())
      value = atoi(txt.c_str());
   else
   {
      value = def;
      setConfigItem(name, value);
   }

   return success;
}

int HomeCtl::setConfigItem(const char* name, bool value, const char* kind)
{
   char txt[16] {};

   snprintf(txt, sizeof(txt), "%d", value ? 1 : 0);

   return setConfigItem(name, txt, kind);
}

//***************************************************************************
// Get Config Time Range Item
//***************************************************************************

int HomeCtl::getConfigTimeRangeItem(const char* name, std::vector<Range>& ranges) // cppcheck-suppress unusedFunction
{
   std::string tmp;
   getConfigItem(name, tmp, "");
   ranges.clear();

   char* buf {};
   asprintf(&buf, "%s", tmp.c_str());

   for (const char* r = strtok(buf, ","); r; r = strtok(0, ","))
   {
      uint fromHH {0}, fromMM {0}, toHH {0}, toMM {0};

      if (sscanf(r, "%u:%u-%u:%u", &fromHH, &fromMM, &toHH, &toMM) == 4)
      {
         uint from {fromHH*100 + fromMM};
         uint to {toHH*100 + toMM};

         ranges.push_back({from, to});
         tell(eloDebug2, "Schedule range %d - %d for '%s'", from, to, name);
      }
      else
      {
         tell(eloAlways, "Error: Unexpected range '%s' for '%s'", r, name);
      }
   }

   free(buf);

   return success;
}

//***************************************************************************
// Toggle Color
//***************************************************************************

int HomeCtl::toggleColorTemperature(uint addr, const char* type, int ct, int bri)
{
   const ActorType* at {actorType(type)};

   if (!at || !at->light || !isSingleLight(type) || !valueFactRowOf(type, addr))
      return fail;

   const SensorData& sensor {sensors[type][addr]};

   if (sensor.ctMin > 0 && sensor.ctMax > sensor.ctMin)
      ct = std::max(sensor.ctMin, std::min(ct, sensor.ctMax));

   return at->light->colorTemperature(type, addr, ct, bri);
}

int HomeCtl::toggleColor(uint addr, const char* type, int hue, int sat, int bri)
{
   const cDbRow* fact {valueFactRowOf(type, addr)};

   if (!fact)
      return fail;

   const ActorType* at {actorType(type)};

   if (at && at->light && isSingleLight(type))
      at->light->color(type, addr, hue, sat, bri);

   return success;
}

//***************************************************************************
// Digital IO Stuff
//***************************************************************************

int HomeCtl::toggleIo(uint addr, const char* type, int state, int bri, int transitiontime)
{
   const cDbRow* fact {valueFactRowOf(type, addr)};

   if (!fact)
   {
      tell(eloAlways, "Warning: toggleio() fact for %s:0x%02x not found", type, addr);
      return fail;
   }

   int newState {state == na ? !sensors[type][addr].state : state};
   tell(eloDebugGpio, "Debug: GPIO: toggleio() '%s:0x%02x' to '%s'", type, addr, newState ? "true" : "false");

   if (strcmp(type, "GPIO") == 0)
      gpioWrite(addr, newState);
   else if (strcmp(type, "SC") == 0)
      callScript(addr, "toggle");
   else if (strcmp(type, "SCN") == 0)
      sceneToggle(addr, state);          // start, a click on a running scene aborts it
   else if (strcmp(type, "HASP") == 0)
      haspToggleDisplay(state);          // display of the openHASP panel: on wakes it, off switches it off
   else if (isLight(type))
   {
      const ActorType* at {actorType(type)};
      lightCommands.erase(lightKey(type, addr));   // by hand, no check

      tell(eloAlways, "Light '%s:0x%02x' (%s) switched %s by hand (was %s)%s", type, addr, sensors[type][addr].title.c_str(),
           newState ? "on" : "off", sensors[type][addr].state ? "on" : "off",
           newState && bri != na ? (", brightness " + std::to_string(bri) + "%").c_str() : "");

      // a light takes the new state at once (the event of the backend follows), a next toggle before
      //  this event (e.g. a fast second tap) sent the same state again and seemed not to react;
      //  a group is toggled by the backend itself ('toggle')

      if (at->light && at->light->toggle(type, addr, newState, bri, transitiontime) == success && isSingleLight(type))
         sensors[type][addr].state = newState && !(bri != na && bri < 5);
   }
   else if (isBlind(type))
   {
      double value {sensors[type][addr].value};
      tell(eloDebug, "Debug: toggleIo - last direction = '%s', level was %d",
           sensors[type][addr].lastDir == dirOpen ? "open" : "close", (int)sensors[type][addr].value);

      if (bri == na && (sensors[type][addr].lastDir == dirOpen || sensors[type][addr].value == 100))
         value = 0;
      else if (bri == na && (sensors[type][addr].lastDir == dirClose || sensors[type][addr].value == 0))
         value = 100;
      else
         value = bri;

      tell(eloDebug, "Debug: toggleIo - sending level %d", (int)sensors[type][addr].value);

      sensors[type][addr].state = newState;

      if (actorType(type)->blind)
         actorType(type)->blind->blindMove(type, addr, (int)value, false);
   }
   else if (!commandTopicsMap[type].empty())  //  if (myString(type).starts_with("MCPO"))
   {
      // {"type": "MCPO27", "address": 0, "state": false}'

      if (sensors[type][addr].active)
      {
         // newState is the logical state, the i2c process sets the level of the output pin
         //  -> invert here (the reported pin level is inverted back by the sensor update)

         bool pinLevel {sensors[type][addr].invert ? !newState : (bool)newState};
         tell(eloAlways, "Toggle %s:0x%02d to %d (pin level %d)", type, addr, newState, pinLevel);

         json_t* obj {json_object()};

         json_object_set_new(obj, "type", json_string(type));
         json_object_set_new(obj, "address", json_integer(addr));

         if (!sensors[type][addr].impulse)
            json_object_set_new(obj, "action", json_string(pinLevel ? "set" : "clear"));  // MCP special
         else
            json_object_set_new(obj, "action", json_string("impulse"));

         char* message {json_dumps(obj, JSON_REAL_PRECISION(8))};
         json_decref(obj);
         mqttWriter->write(commandTopicsMap[type].c_str(), message);
         free(message);
      }
   }

   return success;
}

void HomeCtl::pin2Json(json_t* ojData, const char* type, uint pin)
{
   json_object_set_new(ojData, "address", json_integer(pin));
   json_object_set_new(ojData, "type", json_string(type));
   json_object_set_new(ojData, "valid", json_boolean(sensors[type][pin].valid()));
   json_object_set_new(ojData, "mode", json_string(sensors[type][pin].mode == omManual ? "manual" : "auto"));

   // pin state -> value

   if (sensors[type][pin].feedbackInType.empty())
   {
      json_object_set_new(ojData, "value", json_integer(sensors[type][pin].state));
   }
   else
   {
      const char* fbType = sensors[type][pin].feedbackInType.c_str();
      uint fbAddr = sensors[type][pin].feedbackInAddress;
      json_object_set_new(ojData, "value", json_integer(sensors[fbType][fbAddr].state));
   }
}

int HomeCtl::toggleOutputMode(json_t* oObject, long client)
{
   int addr {getIntFromJson(oObject, "address")};
   const char* type {getStringFromJson(oObject, "type")};

   // allow mode toggle only if more than one option is given

   if (sensors[type][addr].outputModes & ooAuto && sensors[type][addr].outputModes & ooUser)
   {
      OutputMode mode = sensors[type][addr].mode == omAuto ? omManual : omAuto;
      // tell(eloDetail, "Info: Toggle output mode of 'GPIO:0x%x' to (%d)", addr, mode);
      sensors[type][addr].mode = mode;
      storeIoState(type, addr);
      publishPin(type, addr);
   }

   return success;
}

//***************************************************************************
// On GPIO Change
//  !Attention!
//    calles in thred dont use database access functions like gpioWrite(), ...
//***************************************************************************

void HomeCtl::onGpioChange(int physPin, bool value)
{
   tell(eloDebugGpio, "Debug: GPIO: Interrupt trigger for pin %d (%s)", physPin, value ? "ON" : "OFF");
   triggerGpioPins.push(physPin);
}

// active GPIO with this function ('in' / 'out') - find, don't create a sensor for an unknown pin

bool HomeCtl::isActiveGpio(uint pin, const char* fct)
{
   auto it = sensors.find("GPIO");

   if (it == sensors.end())
      return false;

   auto itSensor = it->second.find(pin);

   return itSensor != it->second.end() && itSensor->second.active && itSensor->second.fct == fct;
}

void HomeCtl::gpioWrite(uint pin, bool state, bool saveIoState)
{
   const std::string type {"GPIO"};

   if (!isActiveGpio(pin, "out"))
   {
      tell(eloDebugGpio, "Debug: GPIO: gpioWrite(0x%x) ignored, not an active output", pin);
      return;
   }

   if (sensors[type][pin].impulse)
   {
      tell(eloDebug, "Debug: Trigger impulse for %s:0x%02x", type.c_str(), pin);
      gpio->digitalWrite(pin, false);
      usleep(50000); // 50 ms
      gpio->digitalWrite(pin, true);

      sensors[type][pin].setState(true);
   }
   else
   {
      // invert the state on 'invert' - most relay board are active at 'false'

      sensors[type][pin].setState(state);
      bool invState {sensors[type][pin].invert ? !state : state};

      tell(eloDebugGpio, "Debug: GPIO: calling digitalWrite(%s:0x%x, %d), invert was %s",
           type.c_str(), pin, invState, sensors[type][pin].invert ? "true" : "false");

      gpio->digitalWrite(pin, invState);
   }

   if (saveIoState)
      storeIoState(type.c_str(), pin);

   performJobs();

   publishPin(type.c_str(), pin); // send update to WS
   mqttHaPublish(sensors[type][pin]);
   mqttNodeRedPublishSensor(sensors[type][pin]);
}

//***************************************************************************
// GPIO Read
//***************************************************************************

bool HomeCtl::gpioRead(uint pin, bool check)
{
   const std::string type {"GPIO"};

   // only active inputs - the ISR stays after deactivating / changing to 'out' (until restart)

   if (!isActiveGpio(pin, "in"))
   {
      tell(eloDebugGpio, "Debug: GPIO: gpioRead(0x%x) ignored, not an active input", pin);
      return false;
   }

   int state {gpio->digitalRead(pin)};
   bool changed {false};

   tell(eloDebugGpio, "Debug: GPIO: gpioRead(%s:0x%x) got '%s' (%sinverted)",
        type.c_str(), pin, state ? "true" : "false", sensors[type][pin].invert ? "" : "not ");

   if (sensors[type][pin].invert)
      state = !state;

   // tell(eloAlways, "Pin %d %d / %d", pin, sensors[type][pin].state, state);

   sensors[type][pin].touch();

   if (check && sensors[type][pin].state == state)
      return state;

   changed = sensors[type][pin].setState(state);

   // check 'linked' output(s)

   for (const auto& itType : sensors)
   {
      myString _type {itType.first};

      // #TODO for GPIO

      if (!_type.starts_with("MCPO"))
          continue;

      for (const auto& s : sensors[_type])
      {
         if (s.second.feedbackInType == type && s.second.feedbackInAddress == pin)
         {
            sensors[_type][s.first].setState(state);
            publishPin(_type.c_str(), s.first);
         }
      }
   }

   publishPin(type.c_str(), pin);
   mqttHaPublish(sensors[type][pin]);
   mqttNodeRedPublishSensor(sensors[type][pin]);

   if (changed)
      process(false, true);

   return sensors[type][pin].state;
}

//***************************************************************************
// Publish Victron Init
//***************************************************************************

void HomeCtl::publishVictronInit(const char* type)
{
   if (commandTopicsMap.find(type) == commandTopicsMap.end())
   {
      std::string topic;
      getConfigItem((std::string("mqttCmdTopic") + type).c_str(), topic);

      if (!topic.empty())
         commandTopicsMap[type] = topic;
   }

   if (commandTopicsMap.find(type) == commandTopicsMap.end() || commandTopicsMap[type].empty())
   {
      tell(eloAlways, "Info: Skip init victron '%s', missing topic", type);
      return;
   }

   mqttCheckConnection();

   if (!mqttWriter)
   {
      tell(eloAlways, "Error: Can't init victron for '%s', missing broker at '%s'", type, mqttUrl.c_str());
      return;
   }

   json_t* jConfig {json_object()};

   json_object_set_new(jConfig, "action", json_string("init"));
   json_object_set_new(jConfig, "type", json_string(type));

   char* message {json_dumps(jConfig, JSON_REAL_PRECISION(8))};
   json_decref(jConfig);
   mqttWriter->write(commandTopicsMap[type].c_str(), message);
   free(message);
}

//***************************************************************************
// Publish/Request Sensor Init
//   for MQTT sensors (ESP32 sketches like alpicool, kenwood) which accept a
//   config packet: request their init message / send them their config
//
//    #TODO
//     - collect publish????Init methods
//***************************************************************************

void HomeCtl::requestSensorInit(const char* type)
{
   if (!lookupCommandTopic(type, na))
   {
      tell(eloAlways, "Info: Skip request-init from '%s', missing topic", type);
      return;
   }

   json_t* jInit {json_object()};
   json_object_set_new(jInit, "type", json_string(type));
   json_object_set_new(jInit, "action", json_string("requestinit"));

   char* message {json_dumps(jInit, JSON_REAL_PRECISION(8))};
   json_decref(jInit);
   mqttWriter->write(commandTopicsMap[type].c_str(), message);
   free(message);
}

void HomeCtl::publishSensorInit(const char* type, const char* name)
{
   if (!lookupCommandTopic(type, na))
   {
      tell(eloAlways, "Info: Skip init '%s', missing topic", type);
      return;
   }

   mqttCheckConnection();

   if (!mqttWriter)
   {
      tell(eloAlways, "Error: Can't init for '%s', missing broker at '%s'", type, mqttUrl.c_str());
      return;
   }

   // {"type": "ALPICOOL", "action": "init", "config": {"eloquence": 3, "interval": 20} }

   std::string message;
   getConfigItem(name, message);

   if (!message.empty())
   {
      json_t* jSetup {json_object()};
      json_object_set_new(jSetup, "type", json_string(type));
      json_object_set_new(jSetup, "action", json_string("init"));

      json_t* jConfig {jsonLoad(message.c_str())};
      json_object_set_new(jSetup, "config", jConfig);

      char* tmp = json_dumps(jSetup, JSON_REAL_PRECISION(8));
      json_decref(jSetup);
      // tell(eloAlways, "DEBUG: SEND '%s'", tmp);
      mqttWriter->write(commandTopicsMap[type].c_str(), tmp);
      free(tmp);
   }
}

//***************************************************************************
// Publish I2C Sensor Config
//***************************************************************************

void HomeCtl::publishI2CSensorConfig(const char* type, uint pin, json_t* jParameters)
{
   if (commandTopicsMap.find(type) == commandTopicsMap.end())
   {
      std::string topic;
      getConfigItem((std::string("mqttCmdTopic") + type).c_str(), topic);

      if (!topic.empty())
         commandTopicsMap[type] = topic;
   }

   if (commandTopicsMap.find(type) == commandTopicsMap.end() || commandTopicsMap[type].empty())
   {
      tell(eloAlways, "Error: Can't init victron for '%s', missing topic", type);
      return;
   }

   json_t* jConfig {json_object()};

   json_object_set_new(jConfig, "action", json_string("init"));
   json_object_set_new(jConfig, "type", json_string(type));
   json_object_set_new(jConfig, "address", json_integer(pin));
   json_object_set(jConfig, "config", jParameters);  // not json_object_set_new until calller free jCal!

   char* message = json_dumps(jConfig, JSON_REAL_PRECISION(8));
   mqttWriter->write(commandTopicsMap[type].c_str(), message);
   free(message);
   json_decref(jConfig);
}

//***************************************************************************
// Publish Pin State
//***************************************************************************

void HomeCtl::publishPin(const char* type, uint pin)
{
   json_t* ojData {json_object()};
   pin2Json(ojData, type, pin);

   char* key {};
   asprintf(&key, "%s:0x%02x", type, pin);
   jsonSensorList[key] = ojData;
   free(key);

   pushDataUpdate("update", 0L);
}

//***************************************************************************
// Store/Load Output State
//***************************************************************************

int HomeCtl::storeIoState(const char* type, uint address)
{
   tell(eloDebug, "Debug: Store IO state of '%s:0x%x' [%d]", type, address, sensors[type][address].state);

   tableIoStates->clear();
   tableIoStates->setValue("TYPE", type);
   tableIoStates->setValue("ADDRESS", (int)address);

   tableIoStates->setValue("TIME", sensors[type][address].changedAt());
   tableIoStates->setValue("LAST", sensors[type][address].last());
   tableIoStates->setValue("KIND", sensors[type][address].kind.c_str());
   tableIoStates->setValue("STATE", sensors[type][address].state);
   tableIoStates->setValue("VALUE", sensors[type][address].value);
   tableIoStates->setValue("TEXT", sensors[type][address].text.c_str());
   tableIoStates->setValue("MODE", sensors[type][address].mode);
   tableIoStates->store();

   return done;
}

int HomeCtl::loadIoState(const char* type, uint address, bool& state, OutputMode& mode)
{
   tableIoStates->clear();
   tableIoStates->setValue("TYPE", type);
   tableIoStates->setValue("ADDRESS", (int)address);

   if (!tableIoStates->find())
      return fail;

   // changedAt = tableIoStates->getTimeValue("TIME");
   // value = tableIoStates->getIntValue("VALUE");
   state = tableIoStates->getIntValue("STATE") == 1;
   mode = (OutputMode)tableIoStates->getIntValue("MODE");

   return success;
}

int HomeCtl::loadIoStates()
{
   tableIoStates->clear();

   for (bool f = selectAllIoStates->find(); f; f = selectAllIoStates->fetch())
   {
      std::string type {tableIoStates->getStrValue("TYPE")};
      uint address {(uint)tableIoStates->getIntValue("ADDRESS")};
      bool state {(bool)tableIoStates->getIntValue("STATE")};

      if (!sensors[type][address].active)
         continue;

      // scenes with a condition 'state': state and text of the last exit until the sensors of the condition
      //   deliver data again (sceneStateCheck()), the running scenes are not restored

      bool sceneWithState {type == "SCN" && sceneStateConds.contains(address)};

      if (!sceneWithState && (sensors[type][address].impulse || !(sensors[type][address].outputModes & ooUser)))
         continue;

      if (sceneWithState)
      {
         sensors[type][address].setState(state);
         sensors[type][address].setText(state ? "gestartet" : "gestoppt");
         tell(eloDetail, "Info: State of scene 'SCN:0x%02x' recovered to '%s'", address, state ? "on" : "off");
         continue;
      }

      tell(eloDebug2, "Debug2: Recover IO state of '%s:0x%x' to '%s', mode to (%ld)",
           type.c_str(), address, state ? "true" : "false", tableIoStates->getIntValue("MODE"));

      sensors[type][address].restoreChangedAt(tableIoStates->getTimeValue("TIME"));

      // the row exists for every stored sensor (store() -> storeIoState()) - restore the last
      // stored value only for sensors without current data, data received during the init
      // (MQTT, script init, ..) must not be overwritten (it counts as unstored and would be stored as 0)

      if (!sensors[type][address].valid())
      {
         sensors[type][address].value = tableIoStates->getFloatValue("VALUE");   // VALUE is a float column, getIntValue() returned 0
         sensors[type][address].text = tableIoStates->getStrValue("TEXT");
         sensors[type][address].state = state;

         // the restored data is valid (the WEBIF shows invalid sensors dimmed until new data
         // arrives) but not unstored, store() won't write it as a new sample

         if (time_t last {tableIoStates->getTimeValue("LAST")}; last)
            sensors[type][address].restoreLast(last);

         // the kind (status / value / text) is only known from the sensor's data, without it a
         // restored status sensor is published as 'value' (e.g. -1 -> shown as 'on' by the WEBIF)

         if (!isEmpty(tableIoStates->getStrValue("KIND")))
            sensors[type][address].kind = tableIoStates->getStrValue("KIND");

         sensors[type][address].markValid();
      }

      if (sensors[type][address].outputModes & ooAuto)
         sensors[type][address].mode = (OutputMode)tableIoStates->getIntValue("MODE");

      if (type == "GPIO" && sensors[type][address].fct == "out")
      {
         gpioWrite(address, state, false);
         tell(eloDetail, "Info: IO state of '%s:0x%02x' recovered to '%s'", type.c_str(), address, state ? "true" : "false");
      }
      else
      {
         // MCPO and other IOs connected via MQTT are restored
         // as part of the MQTT/INIT message.
      }
   }

   selectAllIoStates->freeResult();
   ioStatesLoaded = true;

   // init sensors last info

   tableValueFacts->clear();

   for (bool f = selectAllValueFacts->find(); f; f = selectAllValueFacts->fetch())
   {
      const char* type {tableValueFacts->getStrValue("TYPE")};
      long address {tableValueFacts->getIntValue("ADDRESS")};

      if (!sensors[type][address].active)
         continue;

      tableSamples->clear();
      tableSamples->setValue("TYPE", type);
      tableSamples->setValue("ADDRESS", address);

      if (!selectSensorMaxTime->find())
         continue;

      if (tableSamples->getTimeValue("TIME") > sensors[type][address].last())   // iostates LAST may be newer
         sensors[type][address].restoreLast(tableSamples->getTimeValue("TIME"));

      tell(eloDebug, "Debug: Init 'last' of '%s:0x%02lx' to '%s'", type, address, l2pTime(sensors[type][address].last()).c_str());
   }

   selectAllValueFacts->freeResult();

   // nothing is unstored at start - store() writes a sensor only after it got
   // new data (before: the first store wrote 0 for all sensors not reported yet)

   return done;
}

//***************************************************************************
// Arduino Stuff ...
//***************************************************************************

int HomeCtl::dispatchArduinoMsg(const char* message)
{
   json_t* jObject {jsonLoad(message)};

   if (!jObject)
   {
      tell(eloAlways, "Error: Can't parse json in '%s'", message);
      return fail;
   }

   const char* event = getStringFromJson(jObject, "event", "<null>");

   if (strcmp(event, "update") == 0)
   {
      bool changed {false};
      const json_t* jArray = getObjectFromJson(jObject, "analog");
      size_t index {0};
      json_t* jValue {};

      json_array_foreach(jArray, index, jValue)
      {
         const char* name = getStringFromJson(jValue, "name");
         std::string unit = getStringFromJson(jValue, "unit", "");
         double value = getDoubleFromJson(jValue, "value");
         time_t stamp = getIntFromJson(jValue, "time", 0);
         const char* type = "AI";
         uint addr = atoi(name+1);

         if (!stamp)
            stamp = time(0);

         if (stamp < time(0)-300)
         {
            tell(eloInfo, "Skipping old (%lld seconds) arduino value", (long long)(time(0)-stamp));
            continue;
         }

         if (unit == "dig")
            unit = "%";

         if (unit == "")
            unit = addr <= 7 ? "%" : "mV";

         std::string title {"Analog Input (Arduino) " + std::to_string(addr)};

         if (sensors[type][addr].active) // don't override unit if sensor already exist
            unit.clear();

         addValueFact(addr, type, 1, title.c_str(), unit.c_str());
         changed |= updateAnalogInput(addr, type, value, stamp, unit.c_str());

         char* raw {json_dumps(jValue, JSON_COMPACT)};
         sensors[type][addr].setLastJson("arduino/out", raw, stamp);
         free(raw);
      }

      if (changed)
      {
         // tell(eloAlways, "triggerProcess on AI change");
         triggerProcess = true;  // arduino message
      }
   }
   else if (strcmp(event, "init") == 0)
      initArduino();
   else
      tell(eloAlways, "Got unexpected event '%s' from arduino", event);

   json_decref(jObject);

   return success;
}

//***************************************************************************
// Init Arduino
//***************************************************************************

int HomeCtl::initArduino()
{
   tell(eloAlways, "initArduino(%s); connected %d", mqttUrl.c_str(), mqttReader->isConnected());

   mqttCheckConnection();

   if (mqttUrl.empty() || !mqttReader->isConnected())
      return fail;

   json_t* oJson {json_object()};

   json_object_set_new(oJson, "event", json_string("setUpdateInterval"));
   json_object_set_new(oJson, "parameter", json_integer(arduinoInterval));

   char* p = json_dumps(oJson, JSON_REAL_PRECISION(4));
   json_decref(oJson);

   if (!p)
   {
      tell(eloAlways, "Error: Dumping json message failed");
      return fail;
   }

   if (mqttReader->isConnected())
   {
      std::string topic = std::string(arduinoTopic) + "/in";
      mqttReader->write(topic.c_str(), p);
      tell(eloAlways, "Debug: [ARDUINO] PushMessage to arduino topic '%s' [%s]", topic.c_str(), p);
   }

   free(p);

   return success;
}

//***************************************************************************
// Update Analog Input
//***************************************************************************

bool HomeCtl::updateAnalogInput(uint addr, const char* type, double value, time_t stamp, const char* unit)
{
   // the Ardoino read the analog inputs with a resolution of 12 bits (3.3V => 4095)
   // the MCP read the analog inputs with a resolution of ... bits ...

   if (!sensors[type][addr].active)
      return false;

   double dValue {value};

   if (aiSensorConfig[type][addr].calPointValueA || aiSensorConfig[type][addr].calPointValueB)
   {
      double m = (aiSensorConfig[type][addr].calPointB - aiSensorConfig[type][addr].calPointA) / (aiSensorConfig[type][addr].calPointValueB - aiSensorConfig[type][addr].calPointValueA);
      double b = aiSensorConfig[type][addr].calPointB - m * aiSensorConfig[type][addr].calPointValueB;
      dValue = m * value + b;
   }

   if (aiSensorConfig[type][addr].round)
   {
      double oValue {dValue};
      dValue = std::llround(dValue*aiSensorConfig[type][addr].round) / aiSensorConfig[type][addr].round;
      tell(eloDebug, "Debug: Rounded %.2f to %.2f", oValue, dValue);
   }

   if (dValue < aiSensorConfig[type][addr].cutBelow)
      dValue = 0.0;

   bool changed {sensors[type][addr].setValue(dValue, stamp)};

   if (changed)
      tell(eloDebug, "Debug: %s:0x%02x changed to %f", type, addr, dValue);

   tell(eloDebug, "Debug: Input A%d (%s:0x%02x): %.3f%s [%.2f] from '%s'", addr,
        sensors[type][addr].type.c_str(), sensors[type][addr].address,
        sensors[type][addr].value, sensors[type][addr].unit.c_str(),
        value, l2pTime(sensors[type][addr].last()).c_str());

   // ----------------------------------

   json_t* ojData {json_object()};

   sensor2Json(ojData, type, addr);

   json_object_set_new(ojData, "value", json_real(sensors[type][addr].value));
   json_object_set_new(ojData, "plain", json_real(value)); // plain sensor value (without user settings)

   char* tuple {};
   asprintf(&tuple, "%s:0x%02x", type, addr);
   jsonSensorList[tuple] = ojData;
   free(tuple);

   pushDataUpdate("update", 0L);

   return changed;
}

//***************************************************************************
// W1 Stuff ...
//***************************************************************************

int HomeCtl::dispatchW1Msg(const char* message)
{
   json_t* jArray = jsonLoad(message);

   if (!jArray)
   {
      tell(eloAlways, "Error: Can't parse json in '%s'", message);
      return fail;
   }

   bool changed {false};
   size_t index {0};
   json_t* jValue {};

   json_array_foreach(jArray, index, jValue)
   {
      const char* name {getStringFromJson(jValue, "name")};
      double value {getDoubleFromJson(jValue, "value")};
      time_t stamp {getIntFromJson(jValue, "time")};

      changed |= updateW1(name, value, stamp);

      char* raw {json_dumps(jValue, JSON_COMPACT)};
      sensors["W1"][toW1Id(name)].setLastJson("w1", raw, stamp ? stamp : time(0));
      free(raw);
   }

   json_decref(jArray);
   cleanupW1();

   if (changed)
   {
      // tell(eloAlways, "triggerProcess on W1 changed");
      triggerProcess = true;   // w1
   }

   return success;
}

bool HomeCtl::updateW1(const char* id, double value, time_t stamp)
{
   uint address = toW1Id(id);

   tableValueFacts->clear();
   tableValueFacts->setValue("ADDRESS", (int)address);
   tableValueFacts->setValue("TYPE", "W1");

   if (!tableValueFacts->find())
      addValueFact(address, "W1", 1, id, "°C");

   tableValueFacts->clear();
   tableValueFacts->setValue("ADDRESS", (int)address);
   tableValueFacts->setValue("TYPE", "W1");

   if (!tableValueFacts->find() || !tableValueFacts->hasValue("STATE", "A"))
      return false;

   if (stamp < time(0)-300)
   {
      tell(eloInfo, "Skipping old (%lld seconds) value of 'W1:%d'", (long long)(time(0)-stamp), address);
      return false;
   }

   bool changed {sensors["W1"][address].setValue(value, stamp)};

   json_t* ojData {json_object()};

   sensor2Json(ojData, "W1", address);
   json_object_set_new(ojData, "value", json_real(value));

   char* tuple {};
   asprintf(&tuple, "W1:0x%02x", address);
   jsonSensorList[tuple] = ojData;
   free(tuple);

   pushDataUpdate("update", 0L);

   if (changed)
   {
      mqttHaPublish(sensors["W1"][address]);
      mqttNodeRedPublishSensor(sensors["W1"][address]);
   }

   tableValueFacts->reset();

   return changed;
}

void HomeCtl::cleanupW1()
{
   uint detached {0};

   for (auto& it : sensors["W1"])
   {
      if (it.second.valid() && it.second.last() < time(0) - 5*tmeSecondsPerMinute)
      {
         tell(eloAlways, "Info: Missing w1 sensor '%x', removing it from list", it.first);
         it.second.invalidate();
         detached++;
      }
   }
}

uint HomeCtl::toW1Id(const char* name)
{
   const char* p;
   int len = strlen(name);

   // use 4 minor bytes as id

   if (len <= 2)
      return na;

   if (len <= 8)
      p = name;
   else
      p = name + (len - 8);

   return strtoull(p, 0, 16);
}

//***************************************************************************
// Execute Command Async
//  mit 15 Sekunden Timeout
//***************************************************************************

#include <poll.h>
#include <unistd.h>

void HomeCtl::cmdThread(ThreadControl* threadCtl)
{
   if (!threadCtl)
      return;

   threadCtl->timeoutAt = time(nullptr) + 15;
   threadCtl->active = true;
   threadCtl->result.clear();

   FILE* pipe {popen(threadCtl->command.c_str(), "r")};

   if (!pipe)
   {
      threadCtl->active = false;
      return;
   }

   // Holen des zugrundeliegenden Datei-Deskriptors für poll()

   int fd {fileno(pipe)};
   char buffer[128] {};

   while (time(nullptr) < threadCtl->timeoutAt && !threadCtl->cancel)
   {
      struct pollfd pfd;
      pfd.fd = fd;
      pfd.events = POLLIN; // Wir wollen wissen, ob Daten zum Lesen da sind

      // Wartet maximal 1000 Millisekunden (1 Sekunde) auf Daten

      int ret {poll(&pfd, 1, 1000)};

      if (ret > 0)
      {
         // Daten sind da oder die Pipe wurde geschlossen

         if (pfd.revents & POLLIN)
         {
            if (fgets(buffer, sizeof(buffer), pipe))
               threadCtl->result += buffer;
            else
               break; // EOF (Skript ist fertig)
         }

         if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
            break; // Fehler oder Pipe geschlossen
      }
      else if (ret == 0)
      {
         // Timeout von poll() erreicht (1 Sekunde vorbei, keine Daten).
         // Die Schleife läuft weiter und prüft oben das Gesamt-Timeout!

         continue;
      }
      else
      {
         // poll() Fehler (z.B. durch Signal unterbrochen)

         if (errno == EINTR)
            continue;
         break;
      }
   }

   // Wenn abgebrochen/Timeout: Sicherstellen, dass der Prozess wirklich stirbt
   // Prüfen, ob wir wegen eines Timeouts oder Cancels abgebrochen haben

   if (time(nullptr) >= threadCtl->timeoutAt || threadCtl->cancel)
   {
      // Das Skript läuft noch! Wir müssen es hart beenden.
      // pkill -P tötet alle Kindprozesse, die von dieser Pipe geöffnet wurden

      std::string killCmd = "pkill -9 -P " + std::to_string(getpid()) + " -f \"" + threadCtl->command + "\"";
      system(killCmd.c_str());
   }

   // Jetzt blockiert pclose nicht mehr, da der Prozess tot ist

   pclose(pipe);
   threadCtl->active = false;
}

int HomeCtl::executeCommandAsync(uint address, const char* cmd)
{
   auto& tControl {commandThreads[address]};
   tControl.command = cmd;
   tControl.cancel = false;

   try
   {
      // Erstellt einen std::thread und lagert ihn sofort aus (detach)
      // Dadurch entfällt das manuelle pthread_join

      std::thread(&HomeCtl::cmdThread, &tControl).detach();
   }
   catch (const std::system_error& e)
   {
      tell(eloAlways, "Error: Failed to start command thread");
      return fail;
   }

   return success;
}

//***************************************************************************
// Wifi Commands
//***************************************************************************

bool HomeCtl::wifiDeviceExists(const char* iface)
{
   if (isEmpty(iface))
      return true;                       // profile not bound to an interface

   std::string out {executeCommand("nmcli.asjson.sh wifi-dev")};
   json_t* jDevs {jsonLoad(out.c_str())};
   bool exists {false};
   size_t i {0};
   json_t* jDev {};

   json_array_foreach(jDevs, i, jDev)
   {
      if (strcmp(getStringFromJson(jDev, "device", ""), iface) == 0)
         exists = true;
   }

   json_decref(jDevs);

   return exists;
}

int HomeCtl::connectWifi(const char* ssid, std::string& result, const char* pwd)
{
   // prefer a stored profile of this SSID. A profile is bound to the interface it was
   // created on (USB sticks got names like wlx74da38732900), after a change of the stick
   // it can't be activated any more -> unbind it first, then it works on any wifi device

   std::string out {executeCommand("nmcli.asjson.sh wifi-con")};
   json_t* jCons {jsonLoad(out.c_str())};
   std::string uuid;
   std::string iface;
   bool usable {false};
   size_t i {0};
   json_t* jCon {};

   json_array_foreach(jCons, i, jCon)
   {
      if (strcmp(getStringFromJson(jCon, "ssid", ""), ssid) != 0)
         continue;

      const char* boundTo {getStringFromJson(jCon, "iface", "")};
      bool exists {wifiDeviceExists(boundTo)};

      if (uuid.empty() || exists)
      {
         uuid = getStringFromJson(jCon, "uuid", "");
         iface = boundTo;
         usable = exists;
      }

      if (usable)
         break;
   }

   json_decref(jCons);

   if (uuid.empty())
   {
      // no profile yet - let nmcli create one

      std::vector<std::string> args {"nmcli", "device", "wifi", "connect", ssid};

      if (!isEmpty(pwd))
      {
         args.push_back("password");
         args.push_back(pwd);
      }

      return executeNmcli(args, result);
   }

   if (!usable)
   {
      tell(eloAlways, "Info: Wifi profile of '%s' is bound to the missing interface '%s', unbinding it", ssid, iface.c_str());
      executeNmcli({"nmcli", "connection", "modify", "uuid", uuid, "connection.interface-name", ""}, result);
   }

   if (!isEmpty(pwd))
      executeNmcli({"nmcli", "connection", "modify", "uuid", uuid, "802-11-wireless-security.psk", pwd}, result);

   return executeNmcli({"nmcli", "connection", "up", "uuid", uuid}, result);
}

int HomeCtl::disconnectWifi(const char* ssid, std::string& result)
{
   std::vector<std::string> args = {"nmcli", "connection", "down", ssid};

   // or dsconnect total without aut reconnect:
   // std::vector<std::string> args = {"nmcli", "device", "disconnect", "<wlan0>"};

   return executeNmcli(args, result);
}

int HomeCtl::forgetWifi(const char* uuid, const char* ssid, std::string& result)
{
   // delete the stored connection profile(s), the network needs a new setup (password) afterwards
   //  - by uuid: exactly this profile
   //  - by ssid: all profiles of the network

   if (!isEmpty(uuid))
   {
      int status {executeNmcli({"nmcli", "connection", "delete", "uuid", uuid}, result)};

      if (status == success && !isEmpty(ssid))
         tidyWifiProfileName(ssid);

      return status;
   }

   if (isEmpty(ssid))
      return fail;

   std::string out {executeCommand("nmcli.asjson.sh wifi-con")};
   json_t* jCons {jsonLoad(out.c_str())};
   int status {success};
   size_t i {0};
   json_t* jCon {};

   json_array_foreach(jCons, i, jCon)
   {
      if (strcmp(getStringFromJson(jCon, "ssid", ""), ssid) != 0)
         continue;

      std::string res;

      if (executeNmcli({"nmcli", "connection", "delete", "uuid", getStringFromJson(jCon, "uuid", "")}, res) != success)
         status = fail;

      result += res;
   }

   json_decref(jCons);

   return status;
}

void HomeCtl::tidyWifiProfileName(const char* ssid)
{
   // nmcli names duplicates 'SSID 1', 'SSID 2', ... - if only one profile of the SSID
   // is left, name it like the SSID again

   std::string out {executeCommand("nmcli.asjson.sh wifi-con")};
   json_t* jCons {jsonLoad(out.c_str())};
   std::string uuid;
   std::string name;
   int count {0};
   size_t i {0};
   json_t* jCon {};

   json_array_foreach(jCons, i, jCon)
   {
      if (strcmp(getStringFromJson(jCon, "ssid", ""), ssid) != 0)
         continue;

      count++;
      uuid = getStringFromJson(jCon, "uuid", "");
      name = getStringFromJson(jCon, "network", "");
   }

   json_decref(jCons);

   if (count == 1 && name != ssid)
   {
      std::string result;
      tell(eloAlways, "Info: Renaming wifi profile '%s' to '%s'", name.c_str(), ssid);
      executeNmcli({"nmcli", "connection", "modify", "uuid", uuid, "connection.id", ssid}, result);
   }
}

int HomeCtl::executeNmcli(const std::vector<std::string>& cmdArgs, std::string& result)
{
   result.clear();
   int pipeFd[2] {};

   if (pipe(pipeFd) == -1)
   {
      tell(eloAlways, "Error: Creating pipe failed");
      return fail;
   }

   pid_t pid {fork()};

   if (pid < 0)
   {
      close(pipeFd[0]);
      close(pipeFd[1]);
      tell(eloAlways, "Error: fork(I) failed");
      return fail;
   }

   if (pid == 0)
   {
      // Child

      close(pipeFd[0]);
      dup2(pipeFd[1], STDOUT_FILENO);
      dup2(pipeFd[1], STDERR_FILENO);
      close(pipeFd[1]);

      // Vektor von std::string in das von execvp erwartete char* Array konvertieren

      std::vector<char*> cArgs;
      cArgs.reserve(cmdArgs.size() + 1);

      for (const auto& arg : cmdArgs)
         cArgs.push_back(const_cast<char*>(arg.c_str()));

      cArgs.push_back(nullptr);

      execvp("nmcli", cArgs.data());

      tell(eloAlways, "Error: Calling nmcli failed");
      _exit(127);     // Exit-Code for 'command not found'
   }
   else
   {
      close(pipeFd[1]);

      // read error text from pipe (is any)

      ssize_t bytesRead {0};
      char buffer[256];

      while ((bytesRead = read(pipeFd[0], buffer, sizeof(buffer))) > 0)
         result.append(buffer, bytesRead);

      close(pipeFd[0]);

      int status {0};

      if (waitpid(pid, &status, 0) == -1)
      {
         tell(eloAlways, "Error: Failed waiting for child");
         return fail;
      }

      // remove linfeed and trailing whitspaces

      while (!result.empty() && (result.back() == '\n' || result.back() == '\r' || result.back() == ' '))
         result.pop_back();

      if (WIFEXITED(status))
         return WEXITSTATUS(status);     // 0 on success

      return fail;
   }

   return success;
}
