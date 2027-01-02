//***************************************************************************
// Automation Control
// File daemon.h
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 2010-2026 Jörg Wendel
//***************************************************************************

#pragma once

#include <queue>
#include <deque>
#include <atomic>
#include <set>
#include <jansson.h>

#include "lib/common.h"
#include "lib/db.h"
#include "lib/mqtt.h"
#include "lib/lua.h"

#include "p4fill.h"


#include "service.h"

#include "websock.h"
#include "actors.h"
#include "deconz.h"
#include "freeathome.h"
#include "lmccom.h"
#include "lib/gpio.h"

#define confDirDefault "/etc/" TARGET

// development instance (make switch DEVEL_INSTANCE in Make.user) - option for the developers,
//   enables what is needed to develop the delivered parts, e.g. the delivered HTML widget
//   templates are editable and not overwritten at the start

#ifdef DEVEL_INSTANCE
   inline constexpr bool develInstance {true};
#else
   inline constexpr bool develInstance {false};
#endif

// openHASP touch panel (make switch HASP in Make.user): without it the setup page 'HASP Panel'
//   and its config items are not offered and the panel topics are not subscribed

#ifdef HASP_PANEL
   inline constexpr bool haspAvailable {true};
#else
   inline constexpr bool haspAvailable {false};
#endif

// deCONZ / Zigbee (make switch DECONZ in Make.user): without it the config items of deCONZ and the
//   setup page 'Zigbee' are not offered, there is no connection to deCONZ and its types (DZL, DZLG,
//   DZS) are no actors / sources of the light rules

#ifdef DECONZ_ZIGBEE
   inline constexpr bool deconzAvailable {true};
#else
   inline constexpr bool deconzAvailable {false};
#endif

// free@home (make switch FREEATHOME in Make.user): without it the config items of free@home are not
//   offered, there is no connection to the SysAP and its types (FHL, FHB, FHS) are no actors

#ifdef FREEATHOME_SYSAP
   inline constexpr bool freeAtHomeAvailable {true};
#else
   inline constexpr bool freeAtHomeAvailable {false};
#endif

extern char dbHost[];
extern int  dbPort;
extern char dbName[];
extern char dbUser[];
extern char dbPass[];

extern const char* confDir;
extern const char* daemonVersion;     // VERSION of HISTORY.h - defined in main.c, so a version bump rebuilds main.o only

//***************************************************************************
// Bar Chart Widget - unit of the bars
//***************************************************************************

enum BarUnit
{
   buHour,
   buDay,
   buWeek,
   buMonth,

   barUnitCount
};

BarUnit toBarUnit(const char* name);           // { hour | day | week | month }, default month
const char* barUnitExpression(BarUnit unit);   // SQL expression of the bar's start time
time_t barRangeStart(BarUnit unit, double range);

//***************************************************************************
// Class HomeCtl
//***************************************************************************

class HomeCtl : public cWebInterface, public Service
{
   public:

      HomeCtl();
      HomeCtl(const HomeCtl&) = delete;
      HomeCtl& operator=(const HomeCtl&) = delete;
      virtual ~HomeCtl() override;

      int loop();
      virtual int init();

      const char* myName() override  { return TARGET; }
      static const char* myTitle()          { return "HomeCtl"; }
      static void downF(int aSignal) { shutdown = true; }

      int addValueFact(int addr, const char* type, int factor, const char* name, const char* unit = "",
                       const char* title = nullptr, int rights = urNone, const char* choices = nullptr, SensorOptions options = soNone, const char* parameter = nullptr);
      int updateUnusedState(const char* type, uint address, bool unused);

   protected:

      static const char* widgetTypes[];
      static const char* toName(WidgetType type);
      static WidgetType toType(const char* name);

      enum IoType
      {
         iotSensor = 0,
         iotLight
      };

      enum OutputMode
      {
         omAuto = 0,
         omManual
      };

      enum OutputOptions
      {
         ooUser = 0x01,        // Output can contolled by user
         ooAuto = 0x02         // Output automatic contolled
      };

      enum Direction
      {
         dirOpen  = 1,
         dirClose = 2
      };

      struct SensorData        // Sensor Data
      {
         bool record {false};
         bool active {false};
         int unused {na};                  // not connected / configured, reported by the service (state 'U' of the value fact),
                                           //   na -> not reported yet

         std::string kind {"value"};       //    { value | status | text | trigger }
                                           // ->   value   state    text   state
         double value {0.0};
         bool state {false};
         std::string text;

         uint64_t lastInterruptMs {0};

         std::string lastJson;             // the last raw message (JSON) the value came from, if any
         std::string lastTopic;            //   .. and its (MQTT) topic
         time_t lastJsonAt {0};

         // time stamps and flags are private (below) - they are maintained by the setters,
         // the way values should enter: last, valid, unstored and changedAt (on a change, or
         // if never set); the setters return true when the value changed

         bool setValue(double v, time_t now = time(0))
         {
            bool changed {value != v || !_changedAt};
            if (changed) _changedAt = now;
            value = v;
            touch(now);
            return changed;
         }

         bool setState(bool s, time_t now = time(0))
         {
            bool changed {state != s || !_changedAt};
            if (changed) _changedAt = now;
            state = s;
            touch(now);
            return changed;
         }

         bool setText(const std::string& t, time_t now = time(0))
         {
            bool changed {text != t || !_changedAt};
            if (changed) _changedAt = now;
            text = t;
            touch(now);
            return changed;
         }

         void touch(time_t now = time(0))    // new (possibly unchanged) data: valid and to be stored
         {
            _last = now;
            _valid = true;
            _unstored = true;
         }

         void markChanged(time_t now = time(0))   // changed without a value (e.g. color, unknown kind)
         {
            _changedAt = now;
            touch(now);
         }

         void markValid()                          { _valid = true; }                  // e.g. outputs at init
         void invalidate(time_t now = 0)           { _valid = false; if (now) _last = now; }
         void restoreLast(time_t t)                { _last = t; }                      // from the DB at start
         void restoreChangedAt(time_t t)           { _changedAt = t; }                 // from the DB at start
         void markStored()                         { _unstored = false; }              // after store()

         time_t last() const                       { return _last; }                   // last data of value/state/..
         time_t changedAt() const                  { return _changedAt; }              // last change of value/state/..
         bool valid() const                        { return _valid; }                  // value, text or state is valid
         bool unstored() const                     { return _unstored; }               // new data since the last store()

         void setLastJson(const char* topic, const char* json, time_t now = time(0))
         {
            lastTopic = topic ? topic : "";
            lastJson = json ? json : "";
            lastJsonAt = now;
         }

      private:

         time_t _last {0};
         time_t _changedAt {0};
         bool _valid {false};
         bool _unstored {false};

      public:

         bool working {false};             // actually working/moving (eg for blinds or script running)
         Direction lastDir {dirOpen};
         std::string image;
         bool disabled {false};
         int battery {na};
         int maxAge {0};                   // MQTT sensors: seconds without data -> invalid ('maxage' of the message), 0 = none
         std::string color;
         int hue {0};                      // 0-360° hue
         int sat {0};                      // 0-100% saturation
         int ct {0};                       // color temperature [mired] (deCONZ lights with white mode)
         int ctMin {0};                    // range of the color temperature [mired], 0 -> no white mode
         int ctMax {0};
         std::string colorMode;            // deCONZ: 'hs', 'xy' (color) or 'ct' (white)

         // the last published on <INSTANCE>2mqtt/changes, for its 'changed' field

         bool published {false};
         double publishedValue {0.0};
         bool publishedState {false};
         std::string publishedText;

         // fact

         std::string type;
         uint address {0};
         std::string name;
         std::string title;
         std::string unit;
         int factor {1};
         int rights {cWebService::urView};
         int group {0};

         // specials

         bool invert {false};
         Gpio::PullUpDown pull {Gpio::pudOff};
         bool impulse {false};        // change output only for a short impulse
         bool interruptSet {false};
         std::string fct;             // GPIO pin functionm: 'off', 'in', 'out', ...
         std::string script;          // CV,DO  - LUA script
                                      // SC     - parameter for script (JSON object)
         std::string parameter;       // parameter for widged look
         std::string choices;
         OutputMode mode {omAuto};    // eingestellter output mode
         uint outputModes {ooUser};   // bitmask of available output modes (User,Auto,...)
         std::string feedbackInType;  // feedback input for impuls out
         uint feedbackInAddress {0};  // feedback input for impuls out
      };

      struct Range
      {
         uint from {};
         uint to {};
         bool inRange(uint t) const {
            if (from < to)
               return t >= from && t < to;
            if (from > to)
               return t >= from || t < to;
            return false;
         }
      };

      enum LogicalOperator
      {
         loAnd,
         loOr,
         loAndNot,
         loOrNot
      };

      enum ConfigItemType
      {
         ctInteger = 0,
         ctNum,
         ctString,
         ctBool,
         ctRange,
         ctChoice,
         ctMultiSelect,
         ctBitSelect,
         ctText,
         ctComboChoice,   // text input with the values stored before as suggestions (by label), see comboHistoryAdd()
         ctStringSet,     // list of strings, stored comma separated, see getConfigItem(name, std::vector<std::string>&)
         ctButton,        // no value, a button of the setup page which sends a message to the daemon: the value (taken
                          //   from the definition) is JSON {"event":"..","object":{..},"confirm":"..","progress":<s>}
         ctPassword       // string, masked input in the WEBIF
      };

      // ORD of config items created at runtime (sensor and user defined options),
      //   they are shown after the items of the configuration definition

      enum ConfigOrder
      {
         coDynamic = 10000
      };

      // the configuration definition, it's used to fill/update the config table
      //   at startup, all further access is done via the table!

      struct ConfigItemDef
      {
         std::string name;
         ConfigItemType type {};
         std::string def {};
         std::string kind {};
         bool internal {false};
         std::string category {};
         std::string title {};
         std::string description {};
         std::string help {};          // explanation on the help page '<file>#<anchor>' (the '?' of the setup page),
                                       //   not stored in the config table, see configDetails2Json()
      };

      json_t* jWidgetDefaults {};   // <confDir>/widgetDefaults.json + widgetDefaults-usr.json (merged)
      int loadWidgetDefaults();
      static json_t* loadWidgetDefaultsFile(const char* file, bool user);
      json_t* findWidgetDefaultProperty(const char* type, const char* unit, int address);
      const char* findWidgetDefaultSymbol(const char* type, const char* usrTitle, const char* unit, bool on);
      int widgetDefaults2Json(json_t* jDefaults, const std::string& type, const std::string& unit, const char* usrTitle, int address = 0);

      json_t* findValueType(const char* type);
      const char* getTitleOfType(const char* type);
      const char* getSymbolOfType(const char* type);

      virtual int exit();
      virtual int initLocale();
      virtual int initDb();
      virtual int exitDb();
      virtual int readConfiguration(bool initial);
      virtual int applyConfigurationSpecials();

      int initSensorByFact(const myString& type, uint address);
      int initGpioLine(uint physPin, const PinInfo& pinInfo);
      int cfgOutput(const myString& type, uint pin, json_t* jCal = nullptr);
      int cfgInput(const myString& type, uint pin, json_t* jCal = nullptr);

      int initScripts();

      static void doSleep(int t);
      int standby(int t);
      virtual int standbyUntil();
      int meanwhile();
      virtual int atMeanwhile() { return done; }

      virtual int updateInputs(bool check = true);
      virtual int updateSensors() { return done; }
      int storeSamples();
      void updateScriptSensors();
      virtual int doLoop()     { return done; }
      virtual void afterUpdate();

      void sensorAlertCheck(time_t now);
      int performAlertCheck(cDbRow* alertRow, time_t now, int recurse = 0, int force = no);
      int add2AlertMail(const cDbRow* alertRow, const char* title, double value, const char* unit);
      int sendAlertMail(const char* to);

      virtual int process(bool force = false, bool signal = false);
      virtual int processLua(bool force = false, bool signal = false);
      int initLua();                                       // the bindings of the LUA scripts (luabind.c)
      virtual int performJobs() { return done; }           // called every loop (1 second)
      int dispatchClientRequest();
      int dispatchApiRequests();                           // HTTP interface (webapi.c)

      struct ApiUser
      {
         std::string name;
         uint rights {0};
         std::string shortcuts;       // JSON
      };

      int performApiRequest(const cWebSock::ApiRequest& request, std::string& text);
      int performApiSwitch(const ApiUser& user, const std::string& sensor, const std::string& action, std::string& text);
      int performShortcuts(json_t* oObject, long client);
      bool isSwitchable(const std::string& type, uint addr);
      virtual int dispatchSpecialRequest(Event event, json_t* oObject, long client) { return ignore; }
      virtual int dispatchMqttHaCommandRequest(json_t* jData, const char* topic);
      virtual int dispatchNodeRedCommands(const char* topic, json_t* jObject);
      virtual int dispatchNodeRedCommand(json_t* jObject);
      virtual int dispatchDeconz();
      virtual int dispatchHomematicRpcResult(const char* message);
      virtual int dispatchHomematicEvents(const char* message);
      int homeMaticRequestNext();                            // getParamset() of the next blind
      int homeMaticCheckRequests();                          // timeout of an unanswered request
      int homeMaticParamset(const char* uuid, json_t* jValues);

      // HomeMatic via the service hmmqtt (hmservice.c)

      int homeMaticAddBlind(const char* uuid, int direction);
      int homeMaticBlindUpdate(uint address, double value, bool working, int direction, const char* jsonTopic, const char* message);
      int dispatchHmMqtt(const char* topic, const char* message);
      int deconzCheckOutdated();
      int mqttCheckOutdated();
      static constexpr time_t deconzMaxAge {3 * 60 * 60};      // [s] measuring sensors without data that long are invalid
      // measuring sensor of deCONZ: with unit, not the brightness (sent with a motion only), not the switches (button events)
      static bool isDeconzMeasuring(const std::string& unit) { return !unit.empty() && unit != "lx" && unit != "btn"; }
      int homeMaticServiceAction(const SensorData& sensor, double value, bool noStop);
      int homeMatic2Json(json_t* obj);
      int performHomeMatic(json_t* obj, long client);
      bool homeMaticViaService() { return homeMaticInterface && homeMaticBridge == "hmmqtt"; }

      // S 3200 via the service p4mqttd (p4service.c)

      bool p4ReadConfig();
      std::string p4Config2Json();
      int p4Check();
      int p4MergeErrors(json_t* jErrors);
      int p4SendErrorMail();
      int p4SendStateMail(const char* stateInfo, int state);
      std::string p4StateMailHtml(const char* stateInfo, int state);
      std::string p4ErrorMailHtml(std::vector<long>* ids);
      int p4SendTestMail(bool error, long client);
      std::string p4MailFrame(const struct P4StateLook& look, const std::string& top, const std::string& list, const char* footer);
      bool p4IsMailState(int state);
      int p4Errors2Json(json_t* obj);
      int performP4Errors(json_t* obj, long client);
      int p4CalcStateDuration();
      int p4Pellets2Json(json_t* obj);
      int performP4Pellets(json_t* obj, long client);
      int performP4PelletsAdd(json_t* obj, long client);
      int p4CheckPending();
      int dispatchP4Mqtt(const char* topic, const char* message);
      int performP4Menu(json_t* obj, long client);
      int performP4Cmd(json_t* obj, long client);
      int performP4Raw(json_t* obj, long client);
      int p4RawAnswer(long client, const char* tag, const char* error);
      int p4SendCommand(json_t* oCmd, long client, const char* what, int parent, int timeout, const char* rawTag = nullptr);
      std::string p4OfflineText();
      int p4Answer(long client, const char* error, const char* event = "p4menu");

      // dynamic pellet filling of the S 3200 (p4fill.c / p4fill.h)

      int p4FillReadConfig();
      int p4FillCheck();
      int p4FillSend(const char* cmd, int slot, int minutes, const std::string& reason);
      int p4FillReply(const std::string& cmd, int slot, const std::string& reason, json_t* jMsg);
      int p4FillAddLog(const std::string& text);
      int p4FillPersist();
      int p4Fill2Json(json_t* obj);
      virtual int dispatchGrowattEvents(const char* message);
      virtual int dispatchRtl433(const char* message);
      virtual int dispatchOther(const char* topic, const char* message);
      static int dispatchEspLog(const char* topic, const char* message);
      const char* lookupCommandTopic(const char* type, int address);
      bool checkRights(long client, Event event, json_t* oObject);
      virtual bool onCheckRights(long client, Event event, uint rights) { return false; }
      int callScript(int addr, const char* command, const char* value = nullptr);
      int switchCommand(const std::string& type, int addr, const std::string& action, const char* topic, const char* value = nullptr);

      static bool isInTimeRange(const std::vector<Range>* ranges, time_t t);

      int updateWeather();
      static int weather2json(json_t* jWeather, json_t* owmWeather);

      static int storable(const SensorData* sensor);
      int store(time_t now, const SensorData* sensor);
      int storePeaks(time_t now, const SensorData* sensor);

      cDbRow* valueFactRowOf(const std::string& type, uint addr);
      SensorData* getSensor(const char* type, int addr);

      int performMqttRequests();
      int mqttCheckConnection();
      int mqttDisconnect();
      int mqttHaPublish(SensorData& sensor, bool forceConfig = false);
      int mqttHaPublishSensor(SensorData& sensor, bool forceConfig = false);
      int mqttNodeRedPublishSensor(SensorData& sensor);
      int mqttNodeRedPublishAction(SensorData& sensor, double value, bool publishOnly = false, bool noStop = false);
      int mqttHaWrite(json_t* obj, uint groupid);
      int jsonAddValue(json_t* obj, SensorData& sensor, bool forceConfig = false);

      int scheduleAggregate();
      int aggregate();

      int sendMail(const char* receiver, const char* subject, const char* body, const char* mimeType);

      int initConfigTable();
      bool configItemExists(const char* name, ConfigItemType* type = nullptr);
      int addConfigItem(const char* name, ConfigItemType type, const char* value, const char* kind,
                        bool internal, const char* category, const char* title, const char* description,
                        int ord = coDynamic);

      int getConfigItem(const char* name, std::string& value, const char* def = 0);
      int setConfigItem(const char* name, const char* value, const char* kind = "N");
      int getConfigItem(const char* name, std::vector<std::string>& value, const char* def = 0);
      int setConfigItem(const char* name, const std::vector<std::string>& value, const char* kind = "N");
      int getConfigItem(const char* name, int& value, int def = na);
      int getConfigItem(const char* name, long& value, long def = na);
      int setConfigItem(const char* name, long value, const char* kind = "N");
      int getConfigItem(const char* name, double& value, double def = na);
      int setConfigItem(const char* name, double value, const char* kind = "N");
      int getConfigItem(const char* name, bool& value, bool def = false);
      int setConfigItem(const char* name, bool value, const char* kind = "N");

      int getConfigTimeRangeItem(const char* name, std::vector<Range>& ranges);

      static bool doShutDown() { return shutdown; }

      void publishVictronInit(const char* type);
      void requestSensorInit(const char* type);
      void publishSensorInit(const char* type, const char* name);
      void publishI2CSensorConfig(const char* type, uint pin, json_t* jParameters);
      void publishPin(const char* type, uint pin);
      void gpioWrite(uint pin, bool state, bool saveIoState = true);
      bool gpioRead(uint pin, bool check = false);
      bool isActiveGpio(uint pin, const char* fct);
      virtual void logReport() { return ; }

      // web

      int pushOutMessage(json_t* obj, const char* event, long client = 0, bool keepJson = false, int realPrecision = 4);
      int pushDataUpdate(const char* event, long client);

      int pushInMessage(const char* data) override;
      std::queue<std::string> messagesIn;
      cMyMutex messagesInMutex;

      int replyResult(int status, long client, const char* format, ...) __attribute__ ((format (printf, 4, 5)));
      virtual int performLogin(json_t* oObject);
      int performLogout(json_t* oObject);
      int performTokenRequest(json_t* oObject, long client);
      int performPageChange(json_t* oObject, long client);
      int performToggleIo(json_t* oObject, long client);
      int performSystem(json_t* oObject, long client);
      int performGpioData(json_t* oObject, long client);
      int performDatabaseStatistic(json_t* oObject, long client);
      int performWifi(json_t* oObject, long client);
      int performWifiCommand(json_t* oObject, long client);
      int performSyslog(json_t* oObject, long client);
      int performConfigDetails(long client);
      int performGroups(long client);
      int performTestMail(json_t* oObject, long client);
      int storeAlerts(json_t* oObject, long client);
      int performAlerts(json_t* oObject, long client);
      int performAlertTestMail(int id, long client);

      int performData(long client, const char* event = nullptr);
      int performChartData(json_t* oObject, long client);
      int performUserDetails(long client);
      int storeUserConfig(json_t* oObject, long client);
      int performPasswChange(json_t* oObject, long client);
      int performForceRefresh(json_t* obj, long client);
      int storeConfig(json_t* obj, long client);
      int storeDashboards(json_t* obj, long client);
      int performHaspPages(json_t* obj, long client);
      int haspUploadFiles(long client);
      bool haspFontOutdated();
      std::vector<std::pair<std::string,std::string>> haspUploadFileList();
      void haspUploadThread(std::string ip, std::vector<std::pair<std::string,std::string>> files, std::set<uint32_t> codepoints);
      void haspCheckUpload();
      void haspCheckPageChange();
      void haspCheckSendResult();
      void haspStatus2Json(json_t* obj);
      int storeHaspPages(json_t* obj, long client);
      int htmlWidgets2Json(json_t* obj);
      int storeHtmlWidgets(json_t* obj, long client);

      // MQTT converter scripts (mqttconv.c, setup page 'MQTT Konverter')

      struct MqttSeenTopic
      {
         std::string message;     // last message
         time_t time {0};
      };

      struct MqttConverter
      {
         long id {0};
         std::string topic;       // MQTT topic filter ('+' one level, '#' the rest)
         std::string kind;        // script, alias, skip
         std::string code;
         long target {0};         // alias: id of the converter with the script
         int prio {0};
         bool active {true};
         std::string title;
         std::string file;        // imported from <confDir>/mqtt.d, until the topic is confirmed
      };

      int performMqttConverters(json_t* obj, long client);
      int mqttConverters2Json(json_t* obj);
      int mqttConverterStore(json_t* obj, std::string& error);
      int mqttConverterDelete(long id, std::string& error);
      int mqttConverterTest(json_t* obj, json_t* oJson);
      int mqttConvertersLoad();
      int mqttConvertersImport();
      int mqttConverterCall(const char* topic, const char* message);
      const MqttConverter* mqttConverterOf(const std::string& topic);
      void mqttConverterSeen(const char* topic, const char* message);
      std::map<std::string,MqttSeenTopic> mqttSeenTopics;      // topics received by dispatchOther()
      std::vector<MqttConverter> mqttConverterList;             // of the table, in the order of matching
      int storeHtmlWidget(json_t* obj, std::string& error);

      // devices of the DHCP server dnsmasq (dnsmasq.c, setup page 'dnsmasq')

      static bool dnsmasqAvailable();
      int performDnsmasq(json_t* obj, long client);
      int dnsmasq2Json(json_t* obj);
      int dnsmasqTrackLeases(bool force = false);  // stores when the devices were seen
      int dnsmasqDelete(json_t* obj, std::string& error);
      int dnsmasqFix(json_t* obj, std::string& error);
      int dnsmasqEdit(json_t* obj, std::string& error);
      int dnsmasqBlock(json_t* obj, std::string& error);
      int dnsmasqStoreSeen(const std::string& mac, const std::string& ip, const std::string& name, time_t at);
      int dnsmasqAliveCheck();                     // pings the addresses once a minute
      int dnsmasqPush();
      int presenceUpdate();                        // the sensors 'PRES' of the devices with a fixed address
      int dnsmasqService();                        // alive check, the delayed restart of dnsmasq

      struct DnsmasqAliveCheck
      {
         ~DnsmasqAliveCheck() { if (fd >= 0) ::close(fd); }

         int fd {na};                              // open while the check is running
         time_t nextAt {0};
         time_t endsAt {0};
         std::vector<uint32_t> addresses;          // host byte order
         size_t sent {0};
         std::set<uint32_t> replies;
      };

      DnsmasqAliveCheck dnsmasqCheck;
      std::map<std::string,std::string> dnsmasqAlive;   // IP -> MAC, result of the last check
      static constexpr int dnsmasqRestartDelay {5};   // [s]
      time_t dnsmasqRestartAt {0};

      // Zigbee / deCONZ: pairing, renaming, removing of devices (zigbee.c, setup page 'Zigbee')

      int performZigbee(json_t* obj, long client);
      int zigbee2Json(json_t* obj);
      int zigbeePush(long client = 0);             // to the client, 0 for all admins on the page 'zigbee'
      int zigbeeService();                         // events 'added' / 'deleted' of deCONZ, the running search
      int zigbeeEvent(json_t* oEvent);
      int zigbeeAdded(const char* resource, const char* id, json_t* jItem);
      int zigbeeCheckNew();                        // search: 'lights/new', 'sensors/new' (if an event got lost)
      int zigbeeDeviceMacs(std::set<std::string>& macs);   // MACs of all devices of deCONZ ('devices')
      int zigbeeStartSearch(std::string& message);
      int zigbeeRename(const char* resource, const char* id, const char* name, std::string& error);
      int zigbeeDelete(const char* mac, bool reset, std::string& error);
      int zigbeeApiKey(std::string& message);
      int zigbeeActivate(const char* type, uint address, bool active, const char* usrtitle);
      virtual int storeIoSetup(json_t* array, long client);
      int storeGroups(json_t* array, long client);
      int performChartbookmarks(long client);
      int storeChartbookmarks(json_t* array, long client);
      int performImageConfig(json_t* obj, long client);
      int performSchema(json_t* oObject, long client);
      int storeSchema(json_t* oObject, long client);
      int deleteValueFact(const char* type, long address, bool withData = false);
      bool isValidSensorType(const char* type);
      int storeSensorSetup(json_t* oObject, long client);
      int checkLuaScript(json_t* obj, long client);
      int gpsLive(json_t* obj, long client);
      int performGpsTour(json_t* obj, long client);
      int performGpsTrip(json_t* obj, long client);
      int performActivities(json_t* obj, long client);
      int storeCvSettings(json_t* oObject, long client);
      int storeAiSettings(json_t* oObject, long client);
      int storeIoSettings(json_t* oObject, long client);
      int performLmcAction(json_t* oObject, long client);
      int performVdrWakeup(json_t* obj, long client);
      int vdrLearnMacs(std::string& info);
      int vdrUpdateProxy();
      virtual int performCommand(json_t* obj, long client);
      virtual const char* getTextImage(const char* key, const char* text) { return nullptr; }

      static int widgetTypes2Json(json_t* obj);
      int config2Json(json_t* obj);
      int environment2Json(json_t* obj);
      int configDetails2Json(json_t* obj);
      int userDetails2Json(json_t* obj);
      virtual int configChoice2json(json_t* obj, const char* name);
      ConfigItemType configItemType(const char* name);
      std::string configItemKind(const char* name);
      json_t* comboHistory(const char* name);
      int comboHistoryStore(const char* name, json_t* jHistory);
      int comboHistoryAdd(const char* name, const char* value);
      int comboHistoryLabel(const char* name, const char* value, const char* label);
      int comboHistoryForget(const char* name, const char* value);

      int valueTypes2Json(json_t* obj);
      int valueFacts2Json(json_t* obj, bool filterActive);
      int dashboards2Json(json_t* obj, long client);
      int loadDefaultDashboards();
      int importHtmlWidgetTemplates();
      int htmlWidgetDefaultsToWidgets(long snippetId, json_t* jOld, json_t* jNew);
      int haspPages2Json(json_t* obj);

      // openHASP panel (hasp.c)

      enum HaspWidgetType
      {
         hwtUnknown = 0,
         hwtMeter,          // gauge with needle
         hwtMeterLevel,    // horizontal bar
         hwtValue,          // big value
         hwtText,           // text
         hwtSymbol,         // MDI symbol as toggle button
         hwtSymbolValue,    // MDI symbol plus value
         hwtTime,           // clock (rendered by the panel itself)
         hwtLevel,          // MDI symbol filled by percentage (tank, gas bottle, battery, ...)
         hwtChoice,         // the choices of the valuefact as button matrix (btnmatrix), touch selects
         hwtBalance,        // horizontal bar with zero in the middle (charge / discharge, feed in / consumption)
         hwtTimer,          // countdown running on the panel (firmware custom/timer), alarm by the board buzzer
         hwtWeather,        // current weather and the next days (forecast JSON of WEA:0x01)
         hwtCount
      };

      struct HaspObjRef            // where a sensor lives on the panel (for value updates)
      {
         int page {0};
         int objId {0};            // main object (gauge, bar, button, ...)
         int valueId {0};          // value label (0 if none)
         HaspWidgetType widgetType {hwtUnknown};
         std::string unit;
         std::string symbolOff;    // UTF-8 glyphs for state off/on (Symbol, SymbolValue)
         std::string symbolOn;
         std::string colorOff;     // colors for state off/on (SymbolValue)
         std::string colorOn;
         std::string colorCondition;   // option 'colorCondition' ("30<#ff0000,..."), see haspConditionColor()
         int extraId {0};          // additional label (Level: percent)
         int size {0};             // Level: glyph size
         int top {0};              // Level: glyph top (y inside the card)
         int inkTop {0};           // Level: drawn area of the glyph (from the font), the fill refers to it
         int inkBottom {0};
         bool rectFill {false};    // Level: option 'fillrect' - a rectangle behind the symbol is filled
         double scaleMin {0};      // Level: value range for the percentage
         double scaleMax {100};
         std::vector<std::string> choices;   // Choice: the button texts (index = btnmatrix val)
         int innerX {0};           // Balance: fill area inside the trough (x, width) and the x of zero
         int innerW {0};
         int zeroX {0};
         int spinnerId {0};        // Symbol: activity ring (spinner) around the symbol, visible while 'on' (option 'spin') resp. 'working'
         bool spin {false};        // Symbol: option 'spin' - the ring turns while 'on', without it only while 'working' (scene, script)
         bool showText {false};    // SymbolValue: widget Symbol-Text, the label shows the text of the sensor (e.g. progress of a scene)
         int patchId {0};          // Balance: square patch covering the rounding of the fill at zero
         int fillRadius {0};
         bool invert {false};      // Balance: mirror the direction (positive values to the left)
         std::string colorNeg;     // Balance: colors of the negative / positive side
         std::string colorPos;
         int infoId {0};           // Weather: label min / max / rain of today (0 if the card is too small)
         int dayId {0};            // Weather: first object of the day columns (3 per day: name, symbol, temperatures)
         int days {0};             // Weather: number of day columns
      };

      std::string haspPanelIp;     // from the panel's statusupdate (WEBIF: screenshot link)

      // upload of the panel files (scripts and MDI font) in a thread, see haspUploadFiles()

      struct HaspUpload
      {
         std::atomic<bool> active {false};
         std::atomic<bool> done {false};
         int status {success};
         std::string message;
         long client {0};
         std::set<uint32_t> codepoints;     // the MDI symbols of the uploaded font
      };

      HaspUpload haspUpload;

      // memory of the panel (statusupdate, psram* and heapMaxBlock with our firmware patch)

      struct HaspMemory
      {
         long heapFree {na};
         long heapFrag {na};
         long heapMaxBlock {na};
         long psramFree {na};
         long psramSize {na};
         long uptime {na};
         time_t at {0};
      };

      // warnings and errors of the panel (firmware patch: state topic 'log'), the last haspMaxLog

      struct HaspLogEntry
      {
         time_t time {0};
         std::string level;           // "error" / "warning"
         std::string tag;             // e.g. "ATTR", "MQTT RCV"
         std::string text;
      };

      static constexpr size_t haspMaxLog {50};
      HaspMemory haspMemory;
      std::deque<HaspLogEntry> haspLog;
      time_t haspPagesSentAt {0};      // collect the messages of the panel some seconds after sending the pages ..
      long haspPagesSentClient {0};    // .. and report them to this WEBIF client (0: none, e.g. resend on 'online')
      size_t haspLogTotal {0};         // number of messages received so far ..
      size_t haspLogAtSend {0};        // .. and at the time the pages were sent
      std::string haspCardColor;       // card color of the page currently built (option 'Kachelfarbe')
      time_t haspPageChangeAt {0};     // 'page 1' to the panel at this time (some seconds after the pages)
      uint64_t haspPageChangedAt {0};  // [ms] last page change reported by the panel (swipe detection)
      int haspOnline {na};             // LWT of the panel: 1 online, 0 offline, na not known yet (WEBIF: alive dot)
      time_t haspOnlineChangedAt {0};
      std::string haspIdleState;       // state/idle of the panel: off (display on), short (dimmed), long (display off)
      int haspCurrentPage {0};         // state/page of the panel, 0 = unknown
      time_t haspLastActivity {0};     // last touch / page change / wake (return to page 1, config 'haspHomeAfter')
      time_t haspWakeSentAt {0};       // last 'idle off' to the panel

      static const char* haspWidgetTypeNames[];
      static int haspWidgetTypes2Json(json_t* obj);
      int haspSendPages();
      int haspPublish(const char* command, const char* payload);
      int haspPublishJsonl(json_t* jObj);
      int haspBuildPage(int pageNo, const std::vector<int>& layout, json_t* jWidgets, int nextPage, int prevPage);
      int haspBuildWidget(int pageNo, int row, int col, int x, int y, int w, int h, const char* key, json_t* jOpts);
      static std::string haspCardColorOf(const char* opts);
      static std::vector<int> haspLayoutOf(const char* opts, int rows, int cols);
      static HaspWidgetType haspTypeOfDashboardType(int dashboardWidgetType);
      int haspLoadMdiCodepoints();
      int haspPublishSensor(const SensorData& sensor);      // value/state of one sensor -> panel
      bool haspControllable(const std::string& type, uint address);   // touch on the symbol switches the sensor
      int haspDispatchState(const char* topic, const char* message);   // touch events of the panel -> homectld
      int haspPublishAllValues();                            // all sensors on the panel
      void haspPublishWeather(const HaspObjRef& ref, const SensorData& sensor);   // card 'Weather'
      void haspCheckHomePage();
      void haspDispatchLwt(const char* message);             // online / offline of the panel                              // back to page 1 after 'haspHomeAfter' seconds without use
      void haspUpdateSensor();                               // the actor HASP:0x01 (display on / off, wake)
      int haspToggleDisplay(int state);                      // toggleIo() of HASP:0x01

      // GPS tour recording (gpstour.c)

      struct GpsCoordinate
      {
         double latitude {};
         double longitude {};
      };

      int gpsReceiverPublishConfig();                        // u-blox settings to gpsmqtt.py (command topic of type GPS)
      int gpsTourInit();                                     // resume an open tour after restart
      int gpsTourStart(const char* name, long odometer = 0);
      int gpsTourStop(time_t stopAt = 0, long odometer = 0);  // stopAt 0 -> now
      int gpsTourArrival(time_t& arrival, double& toleranceUsed);   // proposal for the end of the active tour
      int gpsTourDelete(long id);
      int gpsTourRename(long id, const char* name, json_t* obj = nullptr);   // obj: optional 'odometer' / 'odometerend'
      int gpsTourUpdate(time_t now);                         // called on every new GPS coordinate
      int gpsTourCheckPause(time_t now);                     // called from the main loop
      int gpsTourPauseStart(time_t at);                      // stores a 'halt' event
      int gpsTourPauseEnd(time_t at);                        // sums the pause time, closes the 'halt' event
      int gpsTourFerryStart(long eventId, time_t at);        // on the ferry (event 'ferry' stored by the WEBIF)
      int gpsTourFerryEnd(time_t at);                        // off the ferry, closes the 'ferry' event
      int gpsTourFerryClose(const GpsCoordinate& c);         // end position of a ferry ended without GPS fix
      bool gpsHasFix();                                      // the receiver delivers a current position
      int gpsTourStorePoint(time_t now, const GpsCoordinate& c, double distance = 0.0);
      int gpsTourStoreState();
      int gpsTourSetRecordFlag(bool on);
      int gpsTours2Json(json_t* obj);
      int gpsTourPoints2Json(json_t* obj, long id);
      int gpsTourPushState(long client = 0);
      int gpsTourEventStore(json_t* obj, std::string& error);   // insert / update from the WEBIF
      int gpsTourEventDelete(long id);
      int gpsTourEvents2Json(json_t* obj, long tourId, long odometerStart, long odometerEnd);   // 'events' and 'totals'
      int gpsFuel2Json(json_t* obj);                          // all fuel stops (tours and standalone) with the consumption chain

      // GPS trips (gpstrip.c) - a journey brackets the tours and standalone events by its time range

      int gpsTripInit();                                     // the open trip after restart
      int gpsTripStart(const char* name, time_t start = 0, long odometer = 0, std::string* error = nullptr);
      int gpsTripStop(time_t stopAt = 0, long odometer = 0, std::string* error = nullptr);
      int gpsTripUpdate(json_t* obj, std::string& error);   // name, start, stop, odometer readings, comment
      int gpsTripDelete(long id);
      long gpsTripAt(time_t t, time_t* start = nullptr, time_t* stop = nullptr);   // the trip covering 't' (0 -> none)
      bool gpsTripOverlaps(long id, time_t start, time_t stop);
      int gpsTrips2Json(json_t* obj);
      int gpsTrip2Json(json_t* obj, long id);                // details: tours, costs / fuel stops, totals
      int gpsTripPushState(long client = 0);

      // sun times (sun.c)

      struct SunTimes
      {
         time_t day {0};                 // midnight of the calculated day
         GpsCoordinate position;         // position of the calculation
         bool gps {false};               // position of the GPS receiver
         time_t dawn {0};                // 0 -> no such event this day
         time_t sunrise {0};
         time_t sunset {0};
         time_t dusk {0};
         bool sunUp {false};             // without sunrise / sunset: midnight sun (true) or polar night (false)
         bool published {false};         // sensor SUN:0x01 updated with these times
      };

      bool gpsPosition(GpsCoordinate& c);                     // current or last known position of the receiver
      GpsCoordinate location(bool* fromGps = nullptr);        // position for sun times and weather (config or GPS)
      static std::string placeName(const GpsCoordinate& pos);       // name of the place (OpenStreetMap) for the weather
      bool sunCalc(bool force = false);                       // recalculate on a new day / moved position
      int sunUpdate(bool force = false);                      // sunCalc() and the sensor SUN:0x01
      int sun2Json(json_t* obj);
      static bool sunEvent(time_t day, double lat, double lng, double zenith, bool rising, time_t& at, bool& alwaysUp);
      static void sunTimesOf(time_t day, SunTimes& st);              // the sun times of a day at the position of 'st'
      int sunResolve(const char* ref, int offset, uint& hhmm, const SunTimes* times = nullptr);   // "HH:MM" or dawn|sunrise|sunset|dusk + offset -> HHMM (times of today or of 'times')
      static bool rangeDateValid(json_t* jRange, time_t t);          // time range valid on this day ("dateFrom" / "dateTo")

      static void sunPosition(time_t t, double lat, double lng, double& azimuth, double& elevation);

      // time zone of the GPS position (timezone.c)

      struct ZoneBorders
      {
         struct Point { int32_t lon {0}; int32_t lat {0}; };             // [1/100000 degree]
         struct Ring { uint32_t zone {0}; Point min; Point max; std::vector<Point> points; };

         std::string release;                                 // empty: not loaded
         int32_t west {0}, south {0}, east {0}, north {0};
         std::vector<std::string> names;
         std::vector<Ring> rings;

         bool load(const std::string& file);
         std::string zoneAt(const GpsCoordinate& pos) const;
      };

      struct ZoneFileUpdate
      {
         std::atomic<bool> active {false};
         std::atomic<bool> done {false};                      // set by the thread as last
         long client {0};
         std::string result;
      };

      static void zoneLocaltime(time_t t, struct tm& tm);
      static time_t zoneTimeOf(time_t day, uint hhmm);        // time HHMM of the day of 'day'
      static time_t zoneMidnightOf(time_t t);
      static int zoneHhmm(time_t t);
      static std::string zoneHhmmText(time_t t);              // "HH:MM"
      static std::string zoneName();                          // empty: zone of the system
      bool zoneSet(const std::string& name);
      void zoneLoad();
      int zoneUpdateFile(long client);                        // new borders by the script, in a thread
      void zoneCheckUpdateFile();                             // its result, called by the main loop
      static void zoneStore(cDbTable* table, const char* field);      // zoneName() if known (tours and their events)
      static json_t* zone2Json(cDbTable* table, const char* field);   // null if not known
      void zoneConfigure(bool initial);
      void zoneUpdate();

      // shading of the blinds (shade.c)

      enum ShadePhase { spIdle, spActive };

      struct ShadeState
      {
         ShadePhase phase {spIdle};
         time_t condSince {0};           // conditions met since (idle)
         time_t lostSince {0};           // conditions lost since (active)
         time_t movedAt {0};             // moved to the shading position
         int levelBefore {100};          // position before the shading
         time_t suspendedDay {0};        // moved by hand - no shading on this day
         std::string text;               // state for the info dialog
      };

      std::map<std::string,ShadeState> shadeStates;   // "HMB:0x02" -> state

      SensorData* sensorOfKey(const char* key);
      bool shadeConditions(json_t* jShade, std::string& text);
      int shadeMove(const char* type, uint address, int level, const char* why);
      int shadeUpdate();
      void shadeEnd(const char* type, uint address);
      const ShadeState* shadeStateOf(const char* type, uint address);

      // actor types (actors.h) - the capabilities and the backend of the sensor types

      class HomeMaticBlinds : public BlindBackend       // HMB via Node-RED (CCU) or hmmqtt (CUL)
      {
         public:
            explicit HomeMaticBlinds(HomeCtl* parent) : ctl(parent) {}
            int blindMove(const char* type, uint address, int level, bool noStop) override;
         private:
            HomeCtl* ctl {};
      };

      HomeMaticBlinds homeMaticBlinds {this};
      std::map<std::string,ActorType> actorTypes;

      void registerActorTypes();
      const ActorType* actorType(const char* type) const;
      const ActorType* actorType(const std::string& type) const { return actorType(type.c_str()); }
      bool hasCap(const char* type, uint caps) const;   // one of 'caps'
      bool hasCap(const std::string& type, uint caps) const { return hasCap(type.c_str(), caps); }
      bool isLight(const char* type) const              { return hasCap(type, acLight); }
      bool isBlind(const char* type) const              { return hasCap(type, acBlind); }
      bool isActor(const char* type) const              { return hasCap(type, acLight | acBlind); }   // time control
      bool isRuleSource(const char* type) const         { return hasCap(type, acRuleSource); }
      bool isSingleLight(const char* type) const        { return isLight(type) && !hasCap(type, acGroup); }
      bool isLight(const std::string& type) const       { return isLight(type.c_str()); }
      bool isBlind(const std::string& type) const       { return isBlind(type.c_str()); }
      bool isActor(const std::string& type) const       { return isActor(type.c_str()); }
      bool isRuleSource(const std::string& type) const  { return isRuleSource(type.c_str()); }
      bool isSingleLight(const std::string& type) const { return isSingleLight(type.c_str()); }

      // time control of actors (sun.c) - lights and blinds (acLight, acBlind) switch at the limits of their time ranges

      struct ActorTimeAction
      {
         std::string type;
         uint address {0};
         bool in {false};                // start of the range (on / close), else end (off / open)
         int bri {na};                   // DZL / DZLG: brightness [%] on switch on
         int level {na};                 // HMB: position [%]
         time_t at {0};                  // time of the limit
      };

      // light rules (lightrules.c) - switches / motion sensors (DZS) switch lights, optional off timer

      struct LightRuleEvent
      {
         std::string type;
         uint address {0};
         int button {na};                // button event (e.g. 1002), na for motion
         int presence {na};              // motion 1/0, na for buttons
      };

      struct LightRuleTimer
      {
         time_t offAt {0};
         std::map<std::string,bool> switchedOn;   // targets switched on by the rule -> seen 'on' since then
         int transition {na};
         int delay {0};                  // [s] off delay (offAfter of the rule, follow without: lightFollowGrace)
         std::string motionSensor;       // motion rules: the sensor ('DZS:0x23'), no off while it reports motion
      };

      static constexpr int lightFollowGrace {30};     // [s] follow without offAfter: off delay after the end of motion

      std::vector<LightRuleEvent> lightRuleEvents;
      std::map<std::string,LightRuleTimer> lightRuleTimers;   // "DZS:0x21#0" (sensor # rule index)
      bool lightRuleTimersDirty {false};                        // new / ended timer or targets -> store them

      // switching of the deCONZ lights by the rules / the time control, checked and repeated (lightrules.c)

      struct LightCommand
      {
         bool on {false};
         int bri {na};
         int transition {na};            // [1/10 s]
         time_t sentAt {0};
         int retries {0};
      };

      std::map<std::string,LightCommand> lightCommands;      // "DZL:0x1b" -> last command, until confirmed

      static std::string lightKey(const char* type, uint address);   // "DZL:0x1b"
      int lightCommand(const char* type, uint address, bool on, int bri, int transition);
      int lightCheckCommands();

      int performLightRules();
      int lightRuleApply(const char* key, json_t* jRule, const LightRuleEvent& event);
      int lightRuleCheckTimers();
      int lightRuleTimersStore();
      int lightRuleTimersLoad();
      bool lightMotionPresent(const std::string& sensor);
      int lightTargetSwitch(const std::string& target, bool on, int bri, int transition);

      // scenes (scenes.c) - sensor type 'SCN', a list of steps (set, wait, waitfor, ...)

      struct SceneRun
      {
         json_t* steps {};               // array of the steps (owned)
         size_t index {0};               // next step
         uint64_t nextMs {0};            // pause until (step 'wait')
         uint64_t waitSince {0};         // start of the current 'waitfor', 0 = not waiting
         std::vector<std::pair<int,std::string>> warnings;   // steps failed but continued ('continue'): step, reason
      };

      struct SceneInfo                 // progress / result of the last run, sent to the WEBIF (setup dialog)
      {
         int step {0};                   // current step resp. the step which ended the scene (1..), 0 = none
         std::string result;             // running, ok, error, timeout, stopped, aborted
         std::vector<std::pair<int,std::string>> warnings;
      };

      std::map<uint,SceneRun> sceneRuns;   // running scenes by address
      std::map<uint,SceneInfo> sceneInfo;
      std::map<uint,json_t*> sceneStateConds;   // optional condition 'state' of the scenes (owned), the state follows it
      uint64_t sceneStateNextMs {0};

      bool sceneRunning(uint address);
      int sceneStart(uint address);
      int sceneStop(uint address, const char* text);
      int sceneToggle(uint address, int state = na);
      int sceneProcess();
      void sceneRunSteps(uint address);
      void sceneFinish(uint address, const std::string& text, const char* result = "ok", int step = 0, const std::string& message = "");
      void sceneStatus(uint address, bool running, const std::string& text, int step = 0, const char* result = nullptr,
                       const std::string& message = "");   // text: short for the widget, message: long for the setup dialog
      std::string sceneDescribe(json_t* step, bool brief = false);
      bool sceneCondition(json_t* cond);
      void sceneStateLoad(uint address, const char* settings);
      bool sceneState(uint address);
      std::string sceneStateText(uint address);
      bool sceneStateKnown(uint address);
      int sceneStateCheck();
      int sceneSet(json_t* step, std::string& error);
      static bool sceneShellAllowed(const std::string& program, std::string& error);
      int lightRuleDim(const char* key, const std::vector<std::string>& targets, int transition);
      int lightRuleDimStop(const char* key, const std::vector<std::string>& targets);
      int lightRuleDimSend(const std::vector<std::string>& targets, int dir, int transitionTime, bool switchOn);
      bool lightRuleDimAtEnd(const std::vector<std::string>& targets, int dir, time_t since);
      int lightRuleCheckDims();

      // dimming by holding a button (action 'dim'), per rule "DZS:0x1f#2"

      struct LightDim
      {
         int dir {0};                    // +1 up, -1 down
         bool active {false};            // started, no stop button yet
         time_t stoppedAt {0};
         std::vector<std::string> targets;
         int transitionTime {0};         // [1/10 s] over the full range
         uint64_t holdSince {0};         // [ms] button pressed
         uint64_t startedAt {0};         // [ms] start of the current direction
         uint64_t endAt {0};             // [ms] the end is reached latest (full range)
         uint64_t endSeenAt {0};         // [ms] the end reported by the lights
      };

      std::map<std::string,LightDim> lightDims;
      static constexpr int lightDimReverseWithin {5};   // [s] holding again within -> the other direction
      static constexpr int lightDimDefaultTime {4};     // [s] dimming over the full range (rule without 'transition')
      static constexpr int lightDimEndPause {1000};     // [ms] pause at the end before dimming back (button still hold)
      static constexpr int lightDimMaxTime {60};        // [s] dimming without stop button at most (release lost)
      bool lightTargetState(const std::string& target);

      int nextTimeActions2Json(const char* type, uint address, json_t* obj);   // next actions of the time control (info dialog)
      int actorTimesDue(const char* type, uint address, json_t* oSettings, time_t from, time_t to, std::vector<ActorTimeAction>& actions);
      int actorTimeAction(const ActorTimeAction& action);
      time_t actorTimesCheckedAt {0};
      long actorTimesShift {0};                             // [s] clock put forward by a new time zone, fixed times to look back

      // catch up the limits missed during a stop / power off (sun.c): the time up to which the limits are
      //  checked is stored once a minute, at the start the limits since then are done (up to 2 h back,
      //  per actor only the last one), as soon as deCONZ and MQTT are ready (at most 2 min after the start)

      int actorTimesStore();
      int actorTimesLoad();
      bool actorTimesReady(time_t now);
      bool actorTimesCatchUp {false};
      time_t actorTimesStartedAt {0};
      time_t actorTimesStoredAt {0};
      bool deconzReady {false};                                                // devices read after the websocket connected
      static constexpr time_t actorTimesCatchUpMax {2 * tmeSecondsPerHour};   // [s] older limits are not caught up
      static constexpr time_t actorTimesReadyWait {2 * tmeSecondsPerMinute};  // [s] longest wait for deCONZ / MQTT

      // Garmin activities (activities.c)

      static json_t* garminCall(const char* args, int timeout, std::string& error, const char* input = nullptr);
      static bool garminConfigured();
      int activityStore(json_t* jAct);
      int activitiesSync(const char* since, std::string& message);
      int activities2Json(json_t* obj);
      int activitiesPush(long client = 0);
      json_t* activityDetails(long id, bool force, std::string& error);
      json_t* activityTrack(long id, bool force, std::string& error);
      void activityDetailsPatch(long id, const char* key, const char* value);
      static bool activityDetailsFull(const char* details);              // full details cached, not the preliminary ones of the list
      static double activityTrackDistance(json_t* jPoints);              // [m] sum of the segments
      double activityStoreTrackDistance(long id, json_t* jPoints);       // -> activities.TRACKDISTANCE
      void activitiesFillTrackDistance(const std::set<long>& ids);       // once for tracks stored before the column existed
      bool activityUseTrackDistance(double garminDistance, double trackDistance);
      int activitiesEdit(json_t* jIds, const char* type, const char* name, const char* location, std::string& message);
      static bool parseGpsText(const char* text, GpsCoordinate& c);
      static std::string gpsCoordinateText(const GpsCoordinate& c);
      static double gpsDistance(const GpsCoordinate& a, const GpsCoordinate& b);
      void haspQueueCommand(const std::string& objAttr, const std::string& value);
      int haspFlushCommands();
      std::string haspMdiChar(const char* symbol);
      bool haspMdiExists(const std::string& name);
      static std::string haspMdiName(const char* symbol);   // "mdi:mdi-water-outline" -> "water-outline"
      json_t* haspWidgetDefaults(const char* type, long address);

      std::string haspMqttTopic;                          // base topic, e.g. hasp/plates
      std::map<std::string,uint32_t> mdiCodepoints;       // "fridge-outline" -> 0xF028F
      std::set<uint32_t> haspUsedCodepoints;              // MDI symbols of the sent pages (subset font for the panel)
      std::map<std::string,std::vector<HaspObjRef>> haspObjects;   // "TYPE:0xADDR" -> panel objects
      std::map<std::string,std::string> haspLastSent;             // "p1b12.val" -> last value sent (avoid repeats)
      std::vector<std::string> haspPending;                        // batched "p1b12.val=23" commands
      std::vector<std::pair<int,int>> haspDateLabels;             // (page, id) of date labels (Time widget), text set by us (weekday in german)
      int groups2Json(json_t* obj);
      virtual int commands2Json(json_t* obj);
      static int syslogs2Json(json_t* obj);
      int daemonState2Json(json_t* obj);
      int checkSensorTimeout(const char* type, uint address);
      int sensor2Json(json_t* obj, const char* type, uint address);
      int sensorValue2Json(json_t* obj, const char* type, uint address);
      static int systemServices2Json(json_t* obj);
      int images2Json(json_t* obj);
      void pin2Json(json_t* ojData, const char* type, uint pin);
      // bool webFileExists(const char* file, const char* base = nullptr);

      int lmcTrack2Json(json_t* obj, TrackInfo* track);
      int lmcPlayerState2Json(json_t* obj);
      int lmcPlayers2Json(json_t* obj);
      int lmcPlaylist2Json(json_t* obj);
      static int lmcMainMenu2Json(json_t* obj);
      static std::string lmcCollectionFilter(const std::string& type, const std::string& id);

      int toggleIo(uint addr, const char* type, int state = na, int bri = na, int transitiontime = na);
      int toggleColor(uint addr, const char* type, int color, int sat, int bri);
      int toggleColorTemperature(uint addr, const char* type, int ct, int bri);   // white mode of a color light, ct [mired]
      int toggleOutputMode(json_t* oObject, long client);

      virtual int loadIoState(const char* type, uint address, bool& state, OutputMode& mode);
      virtual int loadIoStates();
      virtual int storeIoState(const char* type, uint address);

      // LMC

      int lmcInit(bool force = false);
      int lmcExit();
      int lmcSelectPlayer();
      int lmcUpdates(long client = 0);
      int performLmcUpdates();

      // arduino

      int dispatchArduinoMsg(const char* message);
      int initArduino();
      bool updateAnalogInput(uint addr, const char* type, double value, time_t stamp, const char* unit);

      // W1

      int dispatchW1Msg(const char* message);
      static uint toW1Id(const char* name);
      bool updateW1(const char* id, double value, time_t stamp);
      void cleanupW1();

      // data

      bool initialized {false};
      cDbConnection* connection {};

      cDbTable* tableTableStatistics {};
      cDbTable* tableSamples {};
      cDbTable* tablePeaks {};
      cDbTable* tableValueFacts {};
      cDbTable* tableConfig {};
      cDbTable* tableSensorAlert {};
      cDbTable* tableUsers {};
      cDbTable* tableGroups {};
      cDbTable* tableDashboards {};
      cDbTable* tableDashboardWidgets {};
      cDbTable* tableHaspPages {};
      cDbTable* tableHaspPageWidgets {};
      cDbTable* tableHtmlWidgets {};
      cDbTable* tableGpsTours {};
      cDbTable* tableGpsTourEvents {};
      cDbTable* tableGpsTrips {};
      cDbTable* tableDnsmasqHosts {};
      cDbTable* tableMqttConverters {};
      cDbTable* tableActivities {};
      cDbTable* tableActivityTracks {};
      cDbTable* tableSchemaConf {};
      cDbTable* tableP4Errors {};
      cDbTable* tableP4Pellets {};
      cDbTable* tableHomeMatic {};
      cDbTable* tableIoStates {};

      cDbStatement* selectTableStatistic {};
      cDbStatement* selectAllGroups {};
      cDbStatement* selectActiveValueFacts {};
      cDbStatement* selectValueFactsByType {};
      cDbStatement* selectMaxValueFactsByType {};
      cDbStatement* selectValueFactsByTypeAndName {};
      cDbStatement* selectAllValueFacts {};
      cDbStatement* selectAllConfig {};
      cDbStatement* selectAllUser {};
      cDbStatement* selectMaxTime {};
      cDbStatement* selectSensorMaxTime {};
      cDbStatement* selectSamplesRange {};              // for chart
      cDbStatement* selectSamplesRange60 {};            // for chart
      cDbStatement* selectSamplesRange360 {};           // for chart
      cDbStatement* selectSamplesSegments {};           // for chart, text sensors (state) as segments
      cDbStatement* selectSamplesBar[barUnitCount] {};        // for the bar chart widget
      cDbStatement* selectSamplesBarDayMax[barUnitCount] {}; //   .. sum of the day values (max of the day)
      cDbStatement* selectAllIoStates {};
      cDbStatement* selectSensorAlerts {};
      cDbStatement* selectAllSensorAlerts {};
      cDbStatement* selectSampleInRange {};        // for alert check

      cDbStatement* selectDashboards {};
      cDbStatement* selectDashboardById {};
      cDbStatement* selectDashboardWidgetsFor {};
      cDbStatement* selectHaspPages {};
      cDbStatement* selectAllHtmlWidgets {};
      cDbStatement* selectGpsTours {};
      cDbStatement* selectGpsTourEvents {};
      cDbStatement* selectGpsFuelEvents {};
      cDbStatement* selectGpsStandaloneEvents {};
      cDbStatement* selectGpsTrips {};
      cDbStatement* selectDnsmasqHosts {};
      cDbStatement* selectAllMqttConverters {};
      cDbStatement* selectGpsTourSamples {};
      cDbStatement* selectActivities {};
      cDbStatement* selectActivityTrackIds {};
      cDbStatement* selectHaspPageWidgetsFor {};
      cDbStatement* selectSchemaConfByState {};
      cDbStatement* selectAllSchemaConf {};
      cDbStatement* selectHomeMaticByUuid {};
      cDbStatement* selectAllHomeMatic {};
      cDbStatement* selectP4ErrorByKey {};
      cDbStatement* selectP4PendingErrors {};
      cDbStatement* selectAllP4Errors {};
      cDbStatement* selectAllP4Pellets {};
      cDbStatement* selectP4StateSamples {};

      cDbValue xmlTime;
      cDbValue rangeFrom;
      cDbValue rangeTo;
      cDbValue gpsTourFrom;
      cDbValue gpsTourTo;
      cDbValue avgValue;
      cDbValue minValue;
      cDbValue maxValue;
      cDbValue rangeEnd;
      cDbValue segStart;
      cDbValue segEnd;
      cDbValue segText;

      time_t nextRefreshAt {0};
      time_t startedAt {0};
      time_t nextAggregateAt {0};
      time_t lastSampleTime {0};

      std::vector<std::string> addrsDashboard;
      std::vector<std::string> addrsList;

      bool initialRun {true};

      // WS Interface stuff

      cWebSock* webSock {};
      time_t nextWebSocketPing {0};
      int webSocketPingTime {60};
      const char* httpPath {"/var/lib/" TARGET};

      struct WsClient    // Web Socket Client
      {
         std::string user;
         uint rights {};                  // rights mask
         std::string page;
         ClientType type {ctActive};
      };

      std::map<void*,WsClient> wsClients;

      // MQTT stuff

      enum MqttInterfaceStyle
      {
         misNone,
         misSingleTopic,     // one topic for all sensors
         misMultiTopic,      // separate topic for each sensors
         misGroupedTopic     // one topic for each group (Baugruppe)
      };

      struct Group
      {
         std::string name;
         json_t* oHaJson {};
      };

      std::string mqttUrl;          // like tcp://192.168.300.101:1883
      char* mqttUrlPlain {};        // like 192.168.300.101:1883
      std::string sensorTopics;
      std::string mqttUser;
      std::string mqttPassword;

      std::string mqttHaDataTopic;                       // for home automation interface
      bool mqttHaHaveConfigTopic {false};                // for home automation interface
      MqttInterfaceStyle mqttHaInterfaceStyle {misNone}; // for home automation interface

      Mqtt* mqttReader {};
      Mqtt* mqttWriter {};
      std::vector<std::string> mqttSensorTopics;
      std::vector<std::string> configTopicsFor;

      time_t lastMqttConnectAt {0};
      std::map<std::string,std::string> hassCmdTopicMap; // 'topic' to 'name' map

      json_t* oHaJson {};
      std::map<int,Group> groups;

      bool ioStatesLoaded {false};

      // config

      std::string instanceName;
      int interval {60};
      double latitude {50.30};
      double longitude {8.79};
      std::string openWeatherApiKey;
      std::string windyAppSpotID;
      std::string windyAppID;
      int weatherInterval {15};           // minutes
      int arduinoInterval {10};
      std::string arduinoTopic;

      std::map<std::string,std::string> commandTopicsMap; // like "VIC":"homectld2mqtt/victron/in"
      std::map<std::string,uint> mqttConverterCalls;          // '<id>:<topic>' -> call count

      // Zigbee (zigbee.c)

      std::queue<std::string> deconzEvents;        // 'added' / 'deleted' / 'reachable' of deCONZ, see dispatchDeconz()
      time_t zigbeeSearchUntil {0};                // end of the running search (permit join), 0 if none
      int zigbeeSearchDuration {180};              // [s] of the running search (reported by deCONZ)
      time_t deconzReinitAt {0};                   // read the devices again (deCONZ creates some late after its start)
      static constexpr int deconzReinitDelay {60}; // [s] after the websocket connected
      time_t zigbeeSearchNextCheck {0};
      std::set<std::string> zigbeeKnownIds;        // '<resource>/<id>' known by homectld (at the start of the search + added)
      std::map<std::string,time_t> zigbeeFound;    // MACs of the devices found by the last search, when (end of the search)
      std::set<std::string> zigbeeKnownMacs;       // MACs of 'devices' of deCONZ at the start of the search (joined ones without DDF)
      time_t zigbeeNewUntil {0};                   // push the page again when the 'new' mark of a device expires
      static constexpr int zigbeeCheckInterval {5};   // [s] query of 'lights/new' / 'sensors/new' while searching
      static constexpr int zigbeeNewFor {15 * 60};    // [s] a device first seen within is marked as new on the page

      int webPort {61109};
      std::string webUrl;
      bool webSsl {false};
      int aggregateInterval {15};         // aggregate interval in minutes
      int aggregateHistory {0};           // history in days

      bool sendMails {false};
      std::string mailScript;
      std::string stateMailTo;
      std::string errorMailTo;
      std::string htmlHeader;

      bool triggerProcess {false};
      bool valueFactsChanged {false};   // new sensors added at runtime -> push valuefacts to WEBIF
      std::queue<int> triggerGpioPins;
      LmcCom* lmc {};

      Deconz deconz;
      FreeAtHome freeAtHome;
      bool freeAtHomeReady {false};                         // configuration read after the websocket connected
      int dispatchFreeAtHome();
      void freeAtHomeApply(const FreeAtHome::Update& u);
      bool homeMaticInterface {false};                      // homeMaticBridge != 'Aus'
      std::string homeMaticBridge {"Aus"};                  // Aus | Node-RED (CCU) | hmmqtt (CUL)
      std::string homeMaticTopic {"homematic"};             // MQTT base topic of hmmqtt
      json_t* homeMaticServiceStatus {};                    // last messages of hmmqtt (WEBIF page 'HomeMatic')
      json_t* homeMaticServiceDevices {};
      json_t* homeMaticServicePairing {};
      json_t* homeMaticServiceEvent {};
      std::map<uint,std::string> homeMaticUuids;
      std::deque<std::string> homeMaticValueRequests;        // uuids of the blinds waiting for getParamset()
      time_t homeMaticRequestAt {0};                         // request sent (0 -> none pending)

      bool p4Enabled {false};                               // S 3200 via p4mqttd
      std::string p4Topic {"p4"};                           // MQTT base topic of p4mqttd
      int p4PollInterval {60};                              // [s] values
      int p4StateInterval {10};                             // [s] state
      bool p4TimeSync {false};                              // set the clock of the control
      int p4MaxTimeLeak {10};                               // [s] drift from which it is set
      std::string p4ConfigSent;                             // last config published to the service
      double p4ConsumptionPerHour {0.0};                    // [kg] pellets per stoker hour (0 -> calculated from the deliveries)
      time_t p4StateDurationAt {0};
      bool p4Mail {false};                                  // mails for the errors and the state of the S 3200
      std::string p4StateMailStates {"0,1,3,19"};           // states which are mailed (empty -> every change)
      int p4LastState {-1};
      std::string p4StateInfo;                              // text of the state of the control
      std::string p4HeatingType {"P4"};                     // picture of the heating (img/p4/type)
      std::string p4PageTitle {"S3200"};                    // name of the page in the main menu
      bool p4Online {false};                                // p4mqttd is running and talks to the control
      bool p4ServiceSeen {false};                           // a status of p4mqttd arrived (it ran at least once)
      bool p4ServiceRunning {false};                        //   and it is running ('online' of the status)
      std::string p4Comm;                                   //   the state of its line ('ok', 'lost', 'closed')
      std::string p4Reason;                                 //   why there is no communication / it can't execute commands now
      time_t p4LastOk {0};                                  //   the last successful contact to the control

      struct P4Pending                                      // requests to p4mqttd waiting for the answer
      {
         long client {0};
         time_t at {0};
         std::string cmd;
         int parent {1};                                    // the menu level to show again after a change
         int timeout {30};                                  // [s]
         bool raw {false};                                  // request of the tab 'Kommandos', answered as it is (event 'p4raw')
         std::string tag;                                   //   its tag, returned with the answer
         std::string request;                               //   the message which was sent to the service
         std::string user;
         bool fill {false};                                 // request of the pellet filling (p4fill.c), no WEBIF client
         int slot {-1};                                     //   0 / 1 -> 1. / 2. filling
         std::string reason;                                //   why the time is set
      };

      std::map<std::string,P4Pending> p4Pending;            // rid -> request

      P4Fill::Config p4FillConfig;                          // dynamic pellet filling (p4fill.c)
      P4Fill::State p4FillState;
      int p4FillLevelAddress {0x71};                        // P4VA 'Füllstand im Pelletsbehälter'
      int p4FillTimes[2] {-1, -1};                          // times of the control [min of the day], -1 unknown
      time_t p4FillTimesAt {0};                             // .. read at
      time_t p4FillCheckAt {0};
      bool p4FillNoLevel {false};                           // the missing level is told once
      std::string p4FillLog;                                // JSON array of the last changes (hidden config item)
      uint p4Rid {0};

      std::string lmcHost {};
      int lmcPort {9090};
      std::string lmcPlayerMac {};

      struct AiSensorConfig
      {
         double calPointA {0.0};
         double calPointB {10.0};
         double calPointValueA {0.0};
         double calPointValueB {10.0};
         double cutBelow {-10000.0};
         double round {20.0};                // e.g. 50.0 -> 0.02; 20.0 -> 0.05; 10.0 -> 0.1;
      };

      std::map<std::string,std::map<int,AiSensorConfig>> aiSensorConfig;
      std::map<std::string,std::map<int,SensorData>> sensors;

      GpsCoordinate gpsCoordinate;
      bool gpsLocation {false};                             // config: position for sun times / weather from GPS
      bool gpsTimezone {false};                             // config: time control and sun times in the time zone of the GPS position
      GpsCoordinate zonePosition;                           // position of the last time zone lookup
      ZoneBorders zoneBorders;                              // only loaded with gpsTimezone
      ZoneFileUpdate zoneFileUpdate;
      time_t zoneFileRetryAt {0};
      SunTimes sunTimes;
      static constexpr uint gpsCoordinateAddress {0x0a};    // GPS sensor 'Coordinate' (text 'lat/lng')
      static constexpr uint gpsFixAddress {0x00};           // GPS sensor 'Sat State' (state: fix)
      static constexpr uint gpsSpeedAddress {0x03};         // GPS sensor 'Speed' [km/h]
      static constexpr uint gpsAltitudeAddress {0x05};      // GPS sensor 'Altitude' [m]
      static constexpr const char* gpsTourAggregate {"T"};  // AGGREGATE of the tour samples (never aggregated)

      struct GpsTour                     // the active tour (id == 0 -> no tour active)
      {
         long id {0};
         std::string name;
         time_t start {0};
         bool paused {false};
         bool hasLastPoint {false};
         GpsCoordinate lastPoint;        // last recorded point
         GpsCoordinate anchor;           // position of the last real movement (reference of the pause radius)
         time_t lastMoveAt {0};          // time of the last real movement (position left the pause radius around 'anchor')
         time_t pausedAt {0};
         long pauseEventId {0};          // the 'halt' event of the running pause
         double distance {0.0};          // [m]
         long points {0};
         long pauseTime {0};             // [s]
         long odometer {0};              // [km] at start
         long ferryEventId {0};          // the open 'ferry' event (on the ferry), 0 -> not on a ferry
         time_t ferryStart {0};
         long ferryClosingId {0};        // ferry ended without GPS fix: the next point is its end position
         time_t ferryEnd {0};            //   .. and the end of that ferry
      };

      GpsTour gpsTour;

      struct GpsTrip                     // the active trip (id == 0 -> no trip active)
      {
         long id {0};
         std::string name;
         time_t start {0};
      };

      GpsTrip gpsTrip;
      int presenceTimeout {15};          // [min] a device not seen for this time is absent (sensors PRES)
      std::string dnsmasqFixedRange;     // <from>-<to>, the free addresses offered for fixed ones, empty: the whole network
      std::string presenceDevices;       // regular expression on the name of the devices offered as sensor PRES, empty: all
      int gpsTourMinDistance {25};       // [m] record a point if moved at least this distance
      int gpsTourPauseAfter {5};         // [min] pause the tour after this time without movement
      int gpsTourPauseRadius {200};      // [m] movement for the pause: the position left this radius (the GPS drifts at standstill)
      int gpsTourEndTolerance {200};     // [m] on stop: the arrival within this distance of the final position is proposed as end
      int gpsUbloxStaticHold {0};        // [km/h] u-blox receiver: freeze the position below this speed (0 = off)
      bool gpsUbloxAutomotive {false};   // u-blox receiver: dynamic platform model 'automotive'
      bool gpsUbloxGalileo {false};      // u-blox 8 receiver: enable Galileo (GPS + Galileo + GLONASS)
      int garminTrackDeviation {50};     // [%] Garmin's distance deviates more than this from the track -> the track's distance is shown (0 = never)

      static std::list<ConfigItemDef> configuration;   // config.c

      std::string alertMailBody;
      std::string alertMailSubject;

      std::map<std::string,json_t*> jsonSensorList;

      LuaSol lua;
      std::map<std::string, std::set<std::pair<std::string,int>>> luaDeps;
      std::map<std::string, time_t> luaLastRun;   // last run of the script per sensor, the dependency check compares against it
      std::map<std::string, int> luaEvery;        // every(seconds) of the script: periodic run in its own interval
      std::set<std::string> luaNoResult;          // scripts whose last run failed or returned nil
      bool luaEveryDue();
      bool luaSourcesValid(const char* type, uint address);
      std::string luaCurrentKey;

      // GPIO

      Gpio* gpio {};

      // scripts command thread handling

      struct ThreadControl
      {
         std::string command;
         std::string result;
         std::atomic<long> timeoutAt{0};
         std::atomic<bool> active{false};
         std::atomic<bool> cancel{false};
      };

      static int connectWifi(const char* ssid, std::string& result, const char* pwd = nullptr);
      static int disconnectWifi(const char* ssid, std::string& result);
      static int forgetWifi(const char* uuid, const char* ssid, std::string& result);
      static bool wifiDeviceExists(const char* iface);
      static void tidyWifiProfileName(const char* ssid);
      static int executeNmcli(const std::vector<std::string>& cmdArgs, std::string& result);

      int executeCommandAsync(uint address, const char* cmd);
      std::map<uint,ThreadControl> commandThreads;
      virtual void onGpioChange(int physPin, bool value);

      // statics

      static void cmdThread(ThreadControl* threadCtl);
      static bool shutdown;
};
