/*
 *  scenes.c
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  Scenes (sensor type 'SCN')
 *
 *  A scene is a list of steps which are performed one after the other, e.g. a multi media
 *  automation: switch on the receiver, the TV, wait for the TV, select the inputs, ...
 *  It is a virtual actor 'SCN:0x01' - a symbol widget starts it by a click, a click on a
 *  running scene aborts it. 'working' (like the scripts, the widget is grayed) and the text
 *  show the state and progress. The steps are stored in the SETTINGS of the sensor:
 *
 *  { "steps": [ { "do": "set",     "key": "DENON:0x01", "value": 1 },
 *               { "do": "set",     "key": "SAMTV:0x04", "value": "Netflix" },
 *               { "do": "wait",    "sec": 2.5 },
 *               { "do": "waitfor", "key": "SAMTV:0x01", "op": "==", "value": 1,
 *                                  "timeout": 30, "continue": false },
 *               { "do": "set",     "key": "DZL:0x03", "value": 20, "if": { "key": "DZL:0x03", "op": ">", "value": 20 } },
 *               { "do": "scene",   "id": 2, "mode": "start" },
 *               { "do": "goto",    "step": 9, "if": { "key": "DENON:0x01", "op": "==", "value": true } },
 *               { "do": "stop" } ] }
 *
 *  do 'set'      set a sensor / actor ('key' = "<type>:<address>"), the 'value':
 *                  missing / "toggle" -> toggle,  true / false / "on" / "off" / 1 / 0 -> state
 *                  number -> level (brightness, volume, ...), text -> choice (input, app, ...)
 *                  'action': "color" (hue, saturation, bri) or "ct" (ct, bri) for color lights
 *                  'continue': true -> a failing step doesn't abort the scene
 *  do 'wait'     pause of 'sec' seconds
 *  do 'waitfor'  wait until the condition (key, op, value) is true, at most 'timeout' seconds
 *                  (default 30), then abort the scene (or go on with 'continue': true)
 *  do 'stop'     end the scene
 *  do 'goto'     go on with the step 'step' (number of the step, 1 = first, only forward), with
 *                  'if' a branch, e.g. "something on -> the steps switching off"
 *  do 'scene'    start (default) or stop ('mode') the scene 'id' (address of the SCN sensor)
 *  do 'shell'    run the command 'cmd' (e.g. "/usr/sbin/etherwake -i eno1 00:1e:06:43:48:8e") in the
 *                  background, the scene goes on at once; the output is logged. Not by a shell: the
 *                  line is split into arguments (quotes '..' ".." work, no pipes, ;, &&, $(), redirections),
 *                  the program (absolute path) must be in the whitelist
 *                  /etc/homectld/scene-commands-whitelist.conf:  [ "/usr/sbin/etherwake", "/usr/bin/ping" ]
 *
 *  Optional "state": { key, op, value } (a condition, next to "steps"): the state of the scene follows
 *  the condition, e.g. "TV on" -> the symbol widget switches its symbol / color. Without it the state
 *  is 'running'. The running is shown by 'working' anyway.
 *
 *  All steps: 'if': { key, op, value } - the step is skipped if the condition is not true
 *             'title' - text of the step for the state text
 *
 *  Condition: key, op ( == != < > <= >= ), value (number, text or bool), optional 'field'
 *             (value | state | text), default: text for text values, else state for a
 *             status sensor (or bool values), else value.
 *
 *  The steps run in meanwhile() - no blocking, no thread.
 */

#include <thread>
#include <spawn.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include "daemon.h"

//***************************************************************************
// Parse Key
//   "DENON:0x01" -> type, address
//***************************************************************************

static bool sceneParseKey(const char* key, std::string& type, uint& address)
{
   if (isEmpty(key))
      return false;

   const char* colon {strchr(key, ':')};

   if (!colon || colon == key || !*(colon+1))
      return false;

   char* end {};   // NOLINT(misc-const-correctness) - strtol() needs char**
   long a {strtol(colon+1, &end, 0)};

   if (*end || a < 0)
      return false;

   type.assign(key, colon - key);
   address = (uint)a;

   return true;
}

//***************************************************************************
// Split Command Line into Arguments (no shell: no expansion, pipes, ...)
//***************************************************************************

static bool sceneSplitArgs(const std::string& line, std::vector<std::string>& args, std::string& error)
{
   std::string cur;
   bool inToken {false};
   char quote {0};

   for (size_t i = 0; i < line.size(); i++)
   {
      char c {line[i]};

      if (quote)
      {
         if (c == quote)
            quote = 0;
         else if (c == '\\' && quote == '"' && i+1 < line.size() && (line[i+1] == '"' || line[i+1] == '\\'))
            cur += line[++i];
         else
            cur += c;
      }
      else if (c == '\'' || c == '"')
      {
         quote = c;
         inToken = true;
      }
      else if (isspace((unsigned char)c))
      {
         if (inToken)
            args.push_back(cur);

         cur.clear();
         inToken = false;
      }
      else
      {
         cur += c;
         inToken = true;
      }
   }

   if (quote)
   {
      error = "Anführungszeichen nicht geschlossen";
      return false;
   }

   if (inToken)
      args.push_back(cur);

   return true;
}

//***************************************************************************
// Whitelist of the programs
//***************************************************************************

bool HomeCtl::sceneShellAllowed(const std::string& program, std::string& error)
{
   std::string file {std::string(confDir) + "/scene-commands-whitelist.conf"};
   json_error_t jerr;
   json_t* list {json_load_file(file.c_str(), 0, &jerr)};

   if (!list)
   {
      error = "Whitelist " + file + " fehlt oder ist ungültig";
      return false;
   }

   bool allowed {false};

   if (!json_is_array(list))
      error = "Whitelist " + file + " muss eine Liste [ \"/pfad\", ... ] sein";
   else
   {
      size_t i {0};
      const json_t* e {};

      json_array_foreach(list, i, e)
         if (json_is_string(e) && program == json_string_value(e))
            allowed = true;

      if (!allowed)
         error = "'" + program + "' ist nicht in der Whitelist (" + file + ")";
   }

   json_decref(list);

   return allowed;
}

//***************************************************************************
// Run a Command in the Background (thread), log the output
//***************************************************************************

static void sceneRunCommand(std::vector<std::string> args)
{
   extern char** environ;

   std::vector<char*> argv;
   argv.reserve(args.size() + 1);

   for (auto& a : args)                 // cppcheck-suppress constVariableReference ; posix_spawn() needs char*, a.data() must be non-const
      argv.push_back(a.data());

   argv.push_back(nullptr);

   int fds[2];

   if (pipe(fds) != 0)
   {
      tell(eloAlways, "Error: Scene: pipe() failed for '%s'", args[0].c_str());
      return;
   }

   posix_spawn_file_actions_t fa;
   posix_spawn_file_actions_init(&fa);
   posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
   posix_spawn_file_actions_adddup2(&fa, fds[1], STDERR_FILENO);
   posix_spawn_file_actions_addclose(&fa, fds[0]);
   posix_spawn_file_actions_addclose(&fa, fds[1]);

   pid_t pid {};
   int res {posix_spawn(&pid, args[0].c_str(), &fa, nullptr, argv.data(), environ)};

   posix_spawn_file_actions_destroy(&fa);
   close(fds[1]);

   if (res != 0)
   {
      close(fds[0]);
      tell(eloAlways, "Error: Scene: starting '%s' failed: %s", args[0].c_str(), strerror(res));
      return;
   }

   std::string out;
   time_t until {time(0) + 15};
   bool timedOut {false};
   char buf[256];

   while (true)
   {
      if (time(0) >= until)
      {
         timedOut = true;
         kill(pid, SIGKILL);
         break;
      }

      struct pollfd pfd {fds[0], POLLIN, 0};
      int r {poll(&pfd, 1, 500)};

      if (r > 0)
      {
         ssize_t n {read(fds[0], buf, sizeof(buf)-1)};

         if (n <= 0)
            break;                   // EOF, the command is finished

         buf[n] = 0;
         out += buf;
      }
   }

   close(fds[0]);

   int status {};
   waitpid(pid, &status, 0);

   while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
      out.pop_back();

   if (timedOut)
      tell(eloAlways, "Warning: Scene: '%s' terminated after 15 seconds", args[0].c_str());
   else if (WIFEXITED(status) && WEXITSTATUS(status) != 0)
      tell(eloAlways, "Warning: Scene: '%s' exited with %d", args[0].c_str(), WEXITSTATUS(status));

   if (!out.empty())
      tell(eloAlways, "Scene: output of '%s': %s", args[0].c_str(), out.c_str());
}

//***************************************************************************
// Running
//***************************************************************************

bool HomeCtl::sceneRunning(uint address)
{
   return sceneRuns.find(address) != sceneRuns.end();
}

//***************************************************************************
// Status (state, working and text of the sensor, push to the clients)
//***************************************************************************

void HomeCtl::sceneStatus(uint address, bool running, const std::string& text, int step, const char* result,
                          const std::string& message)
{
   SensorData& sensor {sensors["SCN"][address]};
   SceneInfo& info {sceneInfo[address]};

   info.step = step;
   info.result = result ? result : (running ? "running" : "ok");

   auto itRun {sceneRuns.find(address)};

   if (running && itRun != sceneRuns.end())
      info.warnings = itRun->second.warnings;

   sensor.working = running;
   sensor.setState(sceneState(address));
   sensor.setText(text);

   json_t* ojData {json_object()};
   sensor2Json(ojData, "SCN", address);
   sensorValue2Json(ojData, "SCN", address);

   if (text.empty())
      json_object_set_new(ojData, "text", json_string(""));   // clears the old text at the clients

   // progress for the setup dialog: { "step": 3, "result": "error", "warnings": [ { "step": 2, "message": ".." } ] }

   json_t* ojScene {json_object()};
   json_t* ojWarnings {json_array()};

   json_object_set_new(ojScene, "step", json_integer(info.step));
   json_object_set_new(ojScene, "result", json_string(info.result.c_str()));
   json_object_set_new(ojScene, "message", json_string(message.empty() ? text.c_str() : message.c_str()));

   for (const auto& [wStep, wMessage] : info.warnings)
   {
      json_t* ojWarning {json_object()};
      json_object_set_new(ojWarning, "step", json_integer(wStep));
      json_object_set_new(ojWarning, "message", json_string(wMessage.c_str()));
      json_array_append_new(ojWarnings, ojWarning);
   }

   json_object_set_new(ojScene, "warnings", ojWarnings);
   json_object_set_new(ojData, "scene", ojScene);

   if (!running)
      storeIoState("SCN", address);    // the state for the next start (loadIoStates())

   char* key {};
   asprintf(&key, "SCN:0x%02x", address);
   jsonSensorList[key] = ojData;
   free(key);

   pushDataUpdate("update", 0L);
   haspPublishSensor(sensor);          // openHASP panel (state, text, ring)
}

//***************************************************************************
// Describe a Step (for the state text)
//   brief: short for the widget (Symbol-Text), e.g. "TV", "2.5 s", "warte TV", "etherwake"
//***************************************************************************

std::string HomeCtl::sceneDescribe(json_t* step, bool brief)
{
   std::string title {getStringFromJson(step, "title", "")};

   if (!title.empty())
      return title;

   std::string what {getStringFromJson(step, "do", "")};
   std::string type;
   uint address {0};
   std::string key {getStringFromJson(step, "key", "")};

   if (sceneParseKey(key.c_str(), type, address))
   {
      const SensorData* sensor {getSensor(type.c_str(), address)};

      if (sensor && !sensor->title.empty())
         key = sensor->title;
   }

   char sec[32];
   snprintf(sec, sizeof(sec), "%g s", json_number_value(json_object_get(step, "sec")));

   if (brief)
   {
      if (what == "set")     return key;
      if (what == "waitfor") return "warte " + key;
      if (what == "wait")    return sec;

      if (what == "shell")
      {
         std::string cmd {getStringFromJson(step, "cmd", "")};
         cmd = cmd.substr(0, cmd.find(' '));
         size_t slash {cmd.rfind('/')};
         return slash != std::string::npos ? cmd.substr(slash+1) : cmd;
      }

      if (what == "scene")
      {
         const SensorData* sensor {getSensor("SCN", getIntFromJson(step, "id", na))};
         std::string name {sensor && !sensor->title.empty() ? sensor->title : "Szene"};
         return std::string(getStringFromJson(step, "mode", "start")) == "stop" ? name + " stop" : name;
      }
   }

   if (what == "set")     return "setze " + key;
   if (what == "waitfor") return "warte auf " + key;
   if (what == "wait")    return std::string("warte ") + sec;
   if (what == "scene")   return std::string(getStringFromJson(step, "mode", "start")) == "stop" ? "Szene beenden" : "Szene starten";
   if (what == "shell")   return std::string("Befehl ") + getStringFromJson(step, "cmd", "");
   if (what == "goto")    return "springe zu Schritt " + std::to_string(getIntFromJson(step, "step", 0));

   return what;
}

//***************************************************************************
// Condition
//***************************************************************************

bool HomeCtl::sceneCondition(json_t* cond)
{
   std::string type;
   uint address {0};

   if (!sceneParseKey(getStringFromJson(cond, "key", ""), type, address))
      return false;

   const SensorData* sensor {getSensor(type.c_str(), address)};

   if (!sensor || !sensor->valid())
      return false;

   std::string op {getStringFromJson(cond, "op", "==")};
   std::string field {getStringFromJson(cond, "field", "")};
   const json_t* jv {json_object_get(cond, "value")};

   if (!jv)
      return false;

   if (field.empty())
   {
      if (json_is_string(jv))
         field = "text";
      else if (sensor->kind == "status")
         field = "state";
      else
         field = "value";
   }

   // on / off (bool): the sensor is on if its state is set (status) or its value is not 0

   if (json_is_boolean(jv))
   {
      bool on {field == "state" ? sensor->state : sensor->value != 0};
      return op == "!=" ? on != json_is_true(jv) : on == json_is_true(jv);
   }

   if (field == "text")
   {
      std::string value {json_is_string(jv) ? json_string_value(jv) : ""};

      if (!json_is_string(jv))
         return false;

      std::string text {sensor->text};
      bool equal {strcasecmp(text.c_str(), value.c_str()) == 0};

      if (op == "!=")
         return !equal;

      return equal;
   }

   double current {field == "state" ? (double)sensor->state : sensor->value};
   double wanted {json_is_boolean(jv) ? (double)json_is_true(jv) : json_is_number(jv) ? json_number_value(jv) : 0.0};

   if (json_is_string(jv))       // "1" or "on" / "off" for a numeric field
   {
      const char* s {json_string_value(jv)};
      wanted = !strcasecmp(s, "on") ? 1 : !strcasecmp(s, "off") ? 0 : atof(s);
   }

   if (op == "!=") return current != wanted;
   if (op == "<")  return current <  wanted;
   if (op == ">")  return current >  wanted;
   if (op == "<=") return current <= wanted;
   if (op == ">=") return current >= wanted;

   return current == wanted;
}

//***************************************************************************
// State (optional condition 'state' of the SETTINGS, else running)
//***************************************************************************

void HomeCtl::sceneStateLoad(uint address, const char* settings)
{
   auto it {sceneStateConds.find(address)};

   if (it != sceneStateConds.end())
   {
      json_decref(it->second);
      sceneStateConds.erase(it);
   }

   json_t* jSettings {isEmpty(settings) ? nullptr : jsonLoad(settings, 0, true)};

   if (!jSettings)
      return;

   json_t* jState {json_object_get(jSettings, "state")};

   if (json_is_object(jState) && !isEmpty(getStringFromJson(jState, "key", "")))
      sceneStateConds[address] = json_incref(jState);

   json_decref(jSettings);
   sceneStateNextMs = 0;                  // check at once
}

std::string HomeCtl::sceneStateText(uint address)
{
   if (!sceneStateConds.contains(address))
      return "";

   return sceneState(address) ? "gestartet" : "gestoppt";
}

// the sensor of the condition has data (after the start of the daemon not until it delivers)

bool HomeCtl::sceneStateKnown(uint address)
{
   auto it {sceneStateConds.find(address)};

   if (it == sceneStateConds.end())
      return true;

   std::string type;
   uint condAddress {0};

   if (!sceneParseKey(getStringFromJson(it->second, "key", ""), type, condAddress))
      return true;

   const SensorData* sensor {getSensor(type.c_str(), condAddress)};

   return !sensor || sensor->valid();
}

bool HomeCtl::sceneState(uint address)
{
   auto it {sceneStateConds.find(address)};

   if (it == sceneStateConds.end())
      return sceneRunning(address);

   if (!sceneStateKnown(address))
      return sensors["SCN"][address].state;      // no data of the sensor yet (start of the daemon), keep the state

   return sceneCondition(it->second);
}

//***************************************************************************
// State Check (called by meanwhile(), 2 times a second)
//   the state follows the condition, push to the clients on a change
//***************************************************************************

int HomeCtl::sceneStateCheck()
{
   uint64_t now {cTimeMs::Now()};

   if (now < sceneStateNextMs)
      return done;

   sceneStateNextMs = now + 500;

   auto itScn {sensors.find("SCN")};

   if (itScn == sensors.end())
      return done;

   bool changed {false};

   for (auto& [address, sensor] : itScn->second)
   {
      if (!sceneStateKnown(address))
         continue;                     // keep the state (restored by loadIoStates()) until the sensor has data

      bool on {sceneState(address)};
      bool running {sceneRunning(address)};
      std::string stateText {running ? "" : sceneStateText(address)};

      // the text follows the state while the scene is idle ('gestartet' / 'gestoppt'), at the start too

      if (sensor.state == on && (stateText.empty() || !sensor.text.empty()))
         continue;

      sensor.setState(on);

      if (!stateText.empty())
         sensor.setText(stateText);

      json_t* ojData {json_object()};
      sensor2Json(ojData, "SCN", address);
      sensorValue2Json(ojData, "SCN", address);

      char* key {};
      asprintf(&key, "SCN:0x%02x", address);

      if (jsonSensorList.contains(key))
         json_decref(jsonSensorList[key]);

      jsonSensorList[key] = ojData;
      free(key);
      haspPublishSensor(sensor);       // openHASP panel
      storeIoState("SCN", address);    // for the next start (loadIoStates())
      changed = true;
   }

   if (changed)
      pushDataUpdate("update", 0L);

   return done;
}

//***************************************************************************
// Set (step 'set')
//***************************************************************************

int HomeCtl::sceneSet(json_t* step, std::string& error)
{
   std::string type;
   uint address {0};

   if (!sceneParseKey(getStringFromJson(step, "key", ""), type, address))
   {
      error = "ungültiger Sensor";
      return fail;
   }

   const SensorData* sensor {getSensor(type.c_str(), address)};

   if (!sensor)
   {
      error = std::string("Sensor ") + getStringFromJson(step, "key", "") + " nicht gefunden";
      return fail;
   }

   std::string action {getStringFromJson(step, "action", "")};
   const char* topic {lookupCommandTopic(type.c_str(), address)};

   // color lights: same as the dialog of the WEBIF

   if (action == "color" || action == "ct")
   {
      json_t* obj {json_object()};

      json_object_set_new(obj, "type", json_string(type.c_str()));
      json_object_set_new(obj, "address", json_integer(address));
      json_object_set_new(obj, "action", json_string(action.c_str()));

      for (const char* field : { "hue", "saturation", "bri", "ct" })
         if (json_t* j = json_object_get(step, field))
            json_object_set(obj, field, j);

      int status {performToggleIo(obj, 0)};
      json_decref(obj);

      return status == fail ? fail : success;
   }

   // kind of the value

   enum { vkToggle, vkState, vkNumber, vkText } kind {vkToggle};
   double number {0};
   std::string text;
   const json_t* jv {json_object_get(step, "value")};

   if (jv && json_is_boolean(jv))
   {
      kind = vkState;
      number = json_is_true(jv);
   }
   else if (jv && json_is_number(jv))
   {
      kind = vkNumber;
      number = json_number_value(jv);
   }
   else if (jv && json_is_string(jv))
   {
      text = json_string_value(jv);

      if (strcasecmp(text.c_str(), "toggle") == 0)
         kind = vkToggle;
      else if (sensor->choices.empty() && (strcasecmp(text.c_str(), "on") == 0 || strcasecmp(text.c_str(), "off") == 0))
      {
         kind = vkState;
         number = (double)(strcasecmp(text.c_str(), "on") == 0);
      }
      else
         kind = vkText;
   }

   tell(eloDetail, "Scene: set '%s:0x%02x' (%s)", type.c_str(), address, topic ? topic : "direct");

   // sensors with a command topic (MQTT: DENON, SAMTV, ...)

   if (!isEmpty(topic))
   {
      if (kind == vkToggle)
         switchCommand(type, address, "toggle", topic, sensor->state ? "0" : "1");
      else if (kind == vkText)
         switchCommand(type, address, "switch", topic, text.c_str());
      else
         switchCommand(type, address, kind == vkState ? "set" : "dim", topic, std::to_string((int)number).c_str());

      return success;
   }

   // the others by the function of the sensor

   if (kind == vkToggle)
      return toggleIo(address, type.c_str());

   if (kind == vkState)
      return toggleIo(address, type.c_str(), (int)number);

   if (kind == vkNumber)
   {
      if (number <= 0 && isLight(type))
         return toggleIo(address, type.c_str(), 0);

      return toggleIo(address, type.c_str(), true, (int)number);
   }

   error = "Text als Wert nur bei Sensoren mit Befehls-Topic möglich";
   return fail;
}

//***************************************************************************
// Start
//***************************************************************************

int HomeCtl::sceneStart(uint address)
{
   if (sceneRunning(address))
      return done;

   sceneInfo[address] = SceneInfo();

   cDbRow* fact {valueFactRowOf("SCN", address)};

   if (!fact)
   {
      tell(eloAlways, "Warning: Scene SCN:0x%02x not found", address);
      return fail;
   }

   std::string settings {fact->getValue("SETTINGS")->isEmpty() ? "" : fact->getStrValue("SETTINGS")};
   tableValueFacts->reset();

   json_t* jSettings {settings.empty() ? nullptr : jsonLoad(settings.c_str(), 0, true)};
   json_t* steps {jSettings ? json_object_get(jSettings, "steps") : nullptr};

   if (!json_is_array(steps) || !json_array_size(steps))
   {
      if (jSettings)
         json_decref(jSettings);

      tell(eloAlways, "Scene SCN:0x%02x has no steps", address);
      sceneStatus(address, false, "keine Schritte");
      return fail;
   }

   SceneRun& run {sceneRuns[address]};

   run.steps = json_incref(steps);
   run.index = 0;
   run.nextMs = 0;
   run.waitSince = 0;
   json_decref(jSettings);

   tell(eloAlways, "Scene: '%s' (SCN:0x%02x) started, %zu steps", sensors["SCN"][address].title.c_str(), address,
        json_array_size(run.steps));

   sceneStatus(address, true, "gestartet");

   return success;
}

//***************************************************************************
// Finish / Stop
//***************************************************************************

void HomeCtl::sceneFinish(uint address, const std::string& text, const char* result, int step, const std::string& message)
{
   auto it {sceneRuns.find(address)};

   if (it == sceneRuns.end())
      return;

   sceneInfo[address].warnings = it->second.warnings;
   json_decref(it->second.steps);
   sceneRuns.erase(it);

   tell(eloAlways, "Scene: '%s' (SCN:0x%02x) %s", sensors["SCN"][address].title.c_str(), address,
        message.empty() ? text.c_str() : message.c_str());

   // with a condition 'state' a regular end shows the state ('gestartet' / 'gestoppt') instead of 'fertig' / 'beendet'

   std::string stateText {sceneStateText(address)};
   bool regular {!strcmp(result, "ok") || !strcmp(result, "stopped")};

   sceneStatus(address, false, regular && !stateText.empty() ? stateText : text, step, result,
               message.empty() ? text : message);
}

int HomeCtl::sceneStop(uint address, const char* text)
{
   if (!sceneRunning(address))
      return done;

   sceneFinish(address, text, "aborted");

   return success;
}

//***************************************************************************
// Toggle (click at the widget): running -> abort, else start
//***************************************************************************

int HomeCtl::sceneToggle(uint address, int state)
{
   bool running {sceneRunning(address)};
   bool wanted {state == na ? !running : state != 0};

   if (wanted && !running)
      return sceneStart(address);

   if (!wanted && running)
      return sceneStop(address, "abgebrochen");

   return done;
}

//***************************************************************************
// Run the steps of a scene until a pause
//***************************************************************************

void HomeCtl::sceneRunSteps(uint address)
{
   while (true)
   {
      auto it {sceneRuns.find(address)};

      if (it == sceneRuns.end())
         return;

      SceneRun& run {it->second};
      uint64_t now {cTimeMs::Now()};

      if (run.nextMs > now)
         return;

      size_t count {json_array_size(run.steps)};

      if (run.index >= count)
      {
         sceneFinish(address, "fertig");
         return;
      }

      json_t* step {json_array_get(run.steps, run.index)};
      std::string what {getStringFromJson(step, "do", "")};
      int stepNo {(int)run.index + 1};
      std::string progress {"Schritt " + std::to_string(run.index+1) + "/" + std::to_string(count) + ": "};
      std::string pos {std::to_string(run.index+1) + "/" + std::to_string(count)};    // short for the widget

      // condition of the step

      json_t* jIf {json_object_get(step, "if")};

      if (jIf && !sceneCondition(jIf))
      {
         tell(eloDetail, "Scene: SCN:0x%02x step %zu (%s) skipped, condition not met", address, run.index+1, what.c_str());
         run.waitSince = 0;
         run.index++;
         continue;
      }

      if (what == "set")
      {
         std::string error;

         if (sceneSet(step, error) != success)
         {
            if (error.empty())
               error = "fehlgeschlagen";

            if (!getBoolFromJson(step, "continue", false))
            {
               sceneFinish(address, "Fehler " + pos, "error", stepNo, "Fehler bei " + progress + error);
               return;
            }

            tell(eloAlways, "Scene: SCN:0x%02x step %d failed (%s), going on", address, stepNo, error.c_str());
            run.warnings.push_back({stepNo, error});
         }

         run.index++;
      }
      else if (what == "wait")
      {
         double sec {json_number_value(json_object_get(step, "sec"))};
         run.index++;

         if (sec > 0)
         {
            run.nextMs = now + (uint64_t)(sec * 1000);
            sceneStatus(address, true, pos + " " + sceneDescribe(step, true), stepNo, nullptr, progress + sceneDescribe(step));
            return;
         }
      }
      else if (what == "waitfor")
      {
         if (sceneCondition(step))
         {
            run.waitSince = 0;
            run.index++;
            continue;
         }

         if (!run.waitSince)
         {
            run.waitSince = now;
            sceneStatus(address, true, pos + " " + sceneDescribe(step, true), stepNo, nullptr, progress + sceneDescribe(step));
         }

         double timeout {getDoubleFromJson(step, "timeout", 30)};

         if (now - run.waitSince >= (uint64_t)(timeout * 1000))
         {
            tell(eloAlways, "Scene: SCN:0x%02x step %zu, timeout waiting for '%s'", address, run.index+1,
                 getStringFromJson(step, "key", ""));

            if (!getBoolFromJson(step, "continue", false))
            {
               sceneFinish(address, "Timeout " + pos, "timeout", stepNo, "Timeout bei " + progress + sceneDescribe(step));
               return;
            }

            tell(eloAlways, "Scene: SCN:0x%02x step %d, timeout, going on", address, stepNo);
            run.warnings.push_back({stepNo, "Timeout"});
            run.waitSince = 0;
            run.index++;
            continue;
         }

         return;     // check again with the next call
      }
      else if (what == "shell")
      {
         std::string cmd {getStringFromJson(step, "cmd", "")};
         std::vector<std::string> args;
         std::string error;
         run.index++;

         if (cmd.empty())
            error = "Befehl fehlt";
         else if (!sceneSplitArgs(cmd, args, error))
            ;
         else if (args.empty() || args[0].empty() || args[0][0] != '/')
            error = "Programm ohne absoluten Pfad";
         else
            sceneShellAllowed(args[0], error);

         if (!error.empty())
         {
            tell(eloAlways, "Scene: SCN:0x%02x step %zu, command '%s' rejected: %s", address, run.index, cmd.c_str(), error.c_str());

            if (!getBoolFromJson(step, "continue", false))
            {
               sceneFinish(address, "Fehler " + pos, "error", stepNo, "Fehler bei " + progress + error);
               return;
            }

            run.warnings.push_back({stepNo, error});
         }
         else
         {
            tell(eloAlways, "Scene: SCN:0x%02x step %zu, run '%s'", address, run.index, cmd.c_str());

            try
            {
               std::thread(sceneRunCommand, args).detach();
            }
            catch (const std::system_error& e)
            {
               tell(eloAlways, "Error: Scene: failed to start the thread for '%s'", cmd.c_str());
            }
         }
      }
      else if (what == "stop")
      {
         sceneFinish(address, "beendet", "stopped", stepNo, "beendet bei Schritt " + std::to_string(run.index+1));
         return;
      }
      else if (what == "goto")
      {
         // only forward - a jump back could loop without a pause and block the daemon

         int target {getIntFromJson(step, "step", na)};

         if (target == na || target <= stepNo || target > (int)count)
         {
            sceneFinish(address, "Fehler " + pos, "error", stepNo, "Fehler bei " + progress + "ungültiges Sprungziel (nur ein späterer Schritt)");
            return;
         }

         tell(eloDetail, "Scene: SCN:0x%02x step %d, go on with step %d", address, stepNo, target);
         run.waitSince = 0;
         run.index = target - 1;
      }
      else if (what == "scene")
      {
         int other {getIntFromJson(step, "id", na)};
         std::string mode {getStringFromJson(step, "mode", "start")};

         run.index++;

         if (other == na)
         {
            sceneFinish(address, "Fehler " + pos, "error", stepNo, "Fehler bei " + progress + "Szene ohne 'id'");
            return;
         }

         if ((uint)other == address)
         {
            if (mode == "stop")        // stops itself
            {
               sceneFinish(address, "beendet", "stopped", stepNo, "beendet bei Schritt " + std::to_string(run.index));
               return;
            }

            tell(eloAlways, "Scene: SCN:0x%02x step %zu, a scene doesn't start itself", address, run.index);
         }
         else if (mode == "stop")
            sceneStop(other, "abgebrochen");
         else
            sceneStart(other);         // a running scene is not started again, no recursion
      }
      else
      {
         sceneFinish(address, "Fehler " + pos, "error", stepNo, "Fehler bei " + progress + "unbekannter Schritt '" + what + "'");
         return;
      }
   }
}

//***************************************************************************
// Process (called by meanwhile())
//***************************************************************************

int HomeCtl::sceneProcess()
{
   sceneStateCheck();

   if (sceneRuns.empty())
      return done;

   // copy, a step can start or stop other scenes

   std::vector<uint> addresses;
   addresses.reserve(sceneRuns.size());

   for (const auto& [address, run] : sceneRuns)
      addresses.push_back(address);

   for (uint address : addresses)
      sceneRunSteps(address);

   return done;
}
