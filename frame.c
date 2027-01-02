//***************************************************************************
// Home Automation Control
// File frame.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 2010 - 2026  Jörg Wendel
//***************************************************************************
//
// The frame of the daemon: constructor / destructor, init / exit, database,
// configuration and the main loop (split off daemon.c, less memory for the compiler)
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

   // resume a GPS tour (and the trip) which was active at the last shutdown

   gpsTourInit();
   gpsTripInit();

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

   initLua();             // the bindings of the LUA scripts (luabind.c)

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

   tableGpsTrips = new cDbTable(connection, "gpstrips");
   if (tableGpsTrips->open() != success) return fail;

   tableDnsmasqHosts = new cDbTable(connection, "dnsmasqhosts");
   if (tableDnsmasqHosts->open() != success) return fail;

   tableMqttConverters = new cDbTable(connection, "mqttconverters");
   if (tableMqttConverters->open() != success) return fail;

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

   // the events outside of a tour (fuel, and costs during a trip) in time order

   selectGpsStandaloneEvents = new cDbStatement(tableGpsTourEvents);

   selectGpsStandaloneEvents->build("select ");
   selectGpsStandaloneEvents->bindAllOut();
   selectGpsStandaloneEvents->build(" from %s where tourid = 0 order by time", tableGpsTourEvents->quotedTableName());

   status += selectGpsStandaloneEvents->prepare();

   // all trips, newest first

   selectGpsTrips = new cDbStatement(tableGpsTrips);

   selectGpsTrips->build("select ");
   selectGpsTrips->bindAllOut();
   selectGpsTrips->build(" from %s order by starttime desc", tableGpsTrips->quotedTableName());

   status += selectGpsTrips->prepare();

   // all devices seen by the DHCP server dnsmasq

   selectDnsmasqHosts = new cDbStatement(tableDnsmasqHosts);

   selectDnsmasqHosts->build("select ");
   selectDnsmasqHosts->bindAllOut();
   selectDnsmasqHosts->bind("INSSP", cDBS::bndOut, ", ");     // meta field, not in bindAllOut()
   selectDnsmasqHosts->build(" from %s", tableDnsmasqHosts->quotedTableName());

   status += selectDnsmasqHosts->prepare();

   // the MQTT converters (mqttconv.c)

   selectAllMqttConverters = new cDbStatement(tableMqttConverters);

   selectAllMqttConverters->build("select ");
   selectAllMqttConverters->bindAllOut();
   selectAllMqttConverters->build(" from %s order by topic", tableMqttConverters->quotedTableName());

   status += selectAllMqttConverters->prepare();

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
   mqttConvertersImport();          // the scripts of <confDir>/mqtt.d (once)
   mqttConvertersLoad();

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
   delete selectGpsStandaloneEvents; selectGpsStandaloneEvents = nullptr;
   delete selectGpsTrips;          selectGpsTrips = nullptr;
   delete tableGpsTrips;           tableGpsTrips = nullptr;
   delete selectDnsmasqHosts;      selectDnsmasqHosts = nullptr;
   delete tableDnsmasqHosts;       tableDnsmasqHosts = nullptr;
   delete selectAllMqttConverters; selectAllMqttConverters = nullptr;
   delete tableMqttConverters;     tableMqttConverters = nullptr;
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

   getConfigItem("presenceTimeout", presenceTimeout, 15);
   getConfigItem("presenceDevices", presenceDevices, "");
   getConfigItem("dnsmasqFixedRange", dnsmasqFixedRange, "");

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

   zoneConfigure(initial);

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
   dispatchApiRequests();
   dispatchDeconz();
   dispatchFreeAtHome();
   zigbeeService();
   dnsmasqService();
   performLightRules();
   homeMaticCheckRequests();
   performMqttRequests();
   haspCheckUpload();        // openHASP panel: result of the upload thread, messages after sending the pages
   zoneCheckUpdateFile();    // result of the update of the time zone borders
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

         {
            LogDuration ld("zoneUpdate", eloLoopTimings);
            zoneUpdate();
         }

         sunUpdate();

         {
            LogDuration ld("updateSensors", eloLoopTimings);
            updateSensors();  // update some sensors for wich we get no trigger
         }

         performData(0L);
         haspPublishAllValues();   // openHASP panel: publish changed values (no-op without configured pages)
         gpsTourCheckPause(time(0));
         dnsmasqTrackLeases();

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
