/*
 *  mqttconv.c
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  MQTT converters (table 'mqttconverters', called by dispatchOther()) - the WEBIF setup page
 *  'MQTT Konverter' (admin only, the scripts run as root):
 *
 *    topic    MQTT topic filter, '+' one level, '#' the rest (only as last level)
 *    kind     script   called with the MQTT url, topic, message, call count as arguments (no shell
 *                      in between, the topic and message can't inject anything)
 *             alias    uses the script of another converter (target)
 *             skip     the messages of the topic are dropped
 *    prio     several converters match a topic: the higher prio first, then the more specific
 *             topic (without placeholder, more fixed levels, '+' before '#')
 *
 *  The scripts are written to <mqttConverterScriptDir>/<id>.sh to be executed (their #! line
 *  counts, without one they run with /bin/sh).
 *
 *  The scripts of the former <confDir>/mqtt.d (<topic with '_' for '/'>.sh, symbolic links as alias,
 *  empty files as skip) are imported at the start, the dir is renamed to mqtt.d.imported then. The
 *  file name is ambiguous ('_') - the topic of an imported converter is corrected by the first
 *  message whose topic gives the file name (column FILE until then).
 *
 *  The topics received by dispatchOther() (subscribed by 'mqttSensorTopics') are noted with their
 *  last message, the page offers them for a new converter and shows the last message of a topic.
 *
 *  WEBIF event 'mqttconverters', object { "action": "list" | "store" | "delete" | "test", ... }:
 *    store:   { "id": 0 (new) | <id>, "topic": "stat/bbqlight/+", "kind": "script" | "alias" | "skip",
 *               "code": "...", "target": <id> (alias), "prio": 0, "active": true, "title": "..." }
 *    delete:  { "id": <id> }
 *    test:    { "topic": "...", "code": "...", "message": "...", "first": true }
 *             runs the code (also unsaved) with the message, a mosquitto_pub of the test dir in front of
 *             the PATH notes the messages instead of publishing them -> reply event 'mqttconvtest'
 *             { "published": [ "..." ], "output": "...", "status": 0 }
 *  reply (event 'mqttconverters'):
 *    { "converters": [ { "id", "topic", "kind", "code", "target", "prio", "active", "title", "file" } ],
 *      "subscriptions": [ "stat/bbqlight/+", ... ],
 *      "topics": [ { "topic", "message", "time", "converter": <id of the matching converter, 0 if none> } ] }
 */

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>

#include "daemon.h"

static constexpr size_t mqttSeenTopicsMax {200};       // noted topics (a '#' subscription may bring many)
static constexpr size_t mqttSeenMessageMax {2000};     // [bytes] of the noted last message
static constexpr size_t mqttConverterCodeMax {200000}; // [bytes] see table definition
static constexpr const char* mqttConverterScriptDir {"/var/cache/homectld/mqttconv"};
static constexpr int mqttConverterTimeout {10};        // [s] of a regular call

static std::string joinStrings(const std::vector<std::string>& strings, const char* delim)
{
   std::string result;

   for (const auto& s : strings)
      result += (result.empty() ? "" : delim) + s;

   return result;
}

//***************************************************************************
// MQTT Topic Filter
//***************************************************************************

static bool topicMatches(const std::string& filter, const std::string& topic)
{
   std::vector<std::string> f {split(filter, '/')};
   std::vector<std::string> t {split(topic, '/')};

   for (size_t i = 0; i < f.size(); i++)
   {
      if (f[i] == "#")
         return true;

      if (i >= t.size() || (f[i] != "+" && f[i] != t[i]))
         return false;
   }

   return f.size() == t.size();
}

// a valid filter: '+' and '#' only as a whole level, '#' only as the last one

static bool topicFilterValid(const std::string& filter, std::string& error)
{
   std::vector<std::string> levels {split(filter, '/')};

   for (size_t i = 0; i < levels.size(); i++)
   {
      const std::string& l {levels[i]};

      if (l.find_first_of("+#") == std::string::npos)
         continue;

      if (l != "+" && l != "#")
      {
         error = "Platzhalter (+ #) nur als ganze Ebene, z. B. 'tele/+/SENSOR'";
         return false;
      }

      if (l == "#" && i != levels.size() - 1)
      {
         error = "'#' nur als letzte Ebene, z. B. 'stat/mydevice/#'";
         return false;
      }
   }

   return true;
}

static bool topicHasWildcard(const std::string& filter)
{
   return filter.find_first_of("+#") != std::string::npos;
}

// order of matching: prio, without placeholder, fixed levels, '+' before '#', levels, id

struct ConverterKey
{
   int prio;
   const std::string& topic;
   long id;
};

static bool converterBefore(const ConverterKey& a, const ConverterKey& b)
{
   auto fixedLevels = [](const std::string& filter) {
      int count {0};
      for (const auto& l : split(filter, '/'))
         count += l != "+" && l != "#";
      return count;
   };

   if (a.prio != b.prio)
      return a.prio > b.prio;

   bool wa {topicHasWildcard(a.topic)}, wb {topicHasWildcard(b.topic)};

   if (wa != wb)
      return !wa;

   int fa {fixedLevels(a.topic)}, fb {fixedLevels(b.topic)};

   if (fa != fb)
      return fa > fb;

   bool ha {a.topic.find('#') != std::string::npos}, hb {b.topic.find('#') != std::string::npos};

   if (ha != hb)
      return !ha;

   size_t la {split(a.topic, '/').size()}, lb {split(b.topic, '/').size()};

   if (la != lb)
      return la > lb;

   return a.id < b.id;
}

static std::string converterFileOf(const std::string& topic)
{
   return strReplace("/", "_", topic) + ".sh";
}

static std::string scriptPathOf(long id)
{
   return std::string(mqttConverterScriptDir) + "/" + std::to_string(id) + ".sh";
}

//***************************************************************************
// Run a Program
//   without a shell (the arguments are passed as they are), stdout and stderr
//   to 'output', killed (with its children) after 'timeout' seconds; a script
//   without '#!' line runs with /bin/sh
//***************************************************************************

static int runProgram(const std::vector<std::string>& args, const std::vector<std::string>& extraEnv,
                      const char* cwd, int timeout, std::string& output, int& exitStatus)
{
   extern char** environ;

   output.clear();
   exitStatus = -1;

   // prepare all before fork() - the daemon has threads

   std::vector<std::string> env;

   for (char** e = environ; e && *e; e++)
   {
      std::string var {*e};
      std::string name {var.substr(0, var.find('='))};
      bool overridden {false};

      for (const auto& x : extraEnv)
         overridden = overridden || x.substr(0, x.find('=')) == name;

      if (!overridden)
         env.push_back(var);
   }

   env.insert(env.end(), extraEnv.begin(), extraEnv.end());

   std::vector<char*> envp;
   for (const auto& e : env)
      envp.push_back(const_cast<char*>(e.c_str()));
   envp.push_back(nullptr);

   std::vector<char*> argv;
   for (const auto& a : args)
      argv.push_back(const_cast<char*>(a.c_str()));
   argv.push_back(nullptr);

   std::vector<std::string> shArgs {"/bin/sh"};
   shArgs.insert(shArgs.end(), args.begin(), args.end());
   std::vector<char*> shArgv;
   for (const auto& a : shArgs)
      shArgv.push_back(const_cast<char*>(a.c_str()));
   shArgv.push_back(nullptr);

   int fds[2];

   if (pipe2(fds, O_CLOEXEC) != 0)
   {
      output = "pipe() failed: " + std::string(strerror(errno));
      return fail;
   }

   pid_t pid {fork()};

   if (pid < 0)
   {
      close(fds[0]);
      close(fds[1]);
      output = "fork() failed: " + std::string(strerror(errno));
      return fail;
   }

   if (pid == 0)
   {
      // child - own process group, killed as a whole on timeout

      setpgid(0, 0);
      dup2(fds[1], STDOUT_FILENO);
      dup2(fds[1], STDERR_FILENO);

      int devNull {open("/dev/null", O_RDONLY)};

      if (devNull >= 0)
         dup2(devNull, STDIN_FILENO);

      if (cwd && chdir(cwd) != 0)
         _exit(126);

      execve(argv[0], argv.data(), envp.data());

      if (errno == ENOEXEC)
         execve(shArgv[0], shArgv.data(), envp.data());

      const char* msg {"execve() failed\n"};
      ssize_t r {write(STDERR_FILENO, msg, strlen(msg))};
      (void)r;
      _exit(127);
   }

   close(fds[1]);

   time_t until {time(0) + timeout};
   bool timedOut {false};
   char buf[1024];

   while (true)
   {
      if (time(0) >= until)
      {
         timedOut = true;
         kill(-pid, SIGKILL);
         break;
      }

      struct pollfd pfd {fds[0], POLLIN, 0};
      int r {poll(&pfd, 1, 200)};

      if (r < 0 && errno != EINTR)
         break;

      if (r > 0)
      {
         ssize_t n {read(fds[0], buf, sizeof(buf))};

         if (n <= 0)
            break;                   // EOF, the program and its children are finished

         if (output.length() < 100000)
            output.append(buf, n);
      }
   }

   close(fds[0]);

   int status {0};
   waitpid(pid, &status, 0);

   if (timedOut)
   {
      output += "\n[terminated after " + std::to_string(timeout) + " seconds]";
      return fail;
   }

   if (WIFEXITED(status))
      exitStatus = WEXITSTATUS(status);

   return success;
}

//***************************************************************************
// Load the Converters (table -> mqttConverterList, scripts -> script dir)
//***************************************************************************

int HomeCtl::mqttConvertersLoad()
{
   mqttConverterList.clear();

   if (!selectAllMqttConverters)
      return fail;

   tableMqttConverters->clear();

   for (bool f = selectAllMqttConverters->find(); f; f = selectAllMqttConverters->fetch())
   {
      MqttConverter c;
      c.id = tableMqttConverters->getIntValue("ID");
      c.topic = tableMqttConverters->getStrValue("TOPIC");
      c.kind = tableMqttConverters->getStrValue("KIND");
      c.code = tableMqttConverters->getStrValue("CODE");
      c.target = tableMqttConverters->getIntValue("TARGET");
      c.prio = tableMqttConverters->getIntValue("PRIO");
      c.active = tableMqttConverters->getIntValue("ACTIVE") != 0;
      c.title = tableMqttConverters->getStrValue("TITLE");
      c.file = tableMqttConverters->getStrValue("FILE");
      mqttConverterList.push_back(c);
   }

   selectAllMqttConverters->freeResult();
   std::sort(mqttConverterList.begin(), mqttConverterList.end(), [](const MqttConverter& a, const MqttConverter& b) {
      return converterBefore({a.prio, a.topic, a.id}, {b.prio, b.topic, b.id});
   });

   // the scripts as files - remove the old ones, write the current ones

   mkdir("/var/cache/homectld", 0755);
   mkdir(mqttConverterScriptDir, 0700);

   if (DIR* d = opendir(mqttConverterScriptDir))
   {
      while (const struct dirent* entry = readdir(d))
      {
         std::string name {entry->d_name};

         if (name.length() > 3 && name.compare(name.length() - 3, 3, ".sh") == 0)
            unlink((std::string(mqttConverterScriptDir) + "/" + name).c_str());
      }

      closedir(d);
   }

   for (const auto& c : mqttConverterList)
   {
      if (c.kind != "script")
         continue;

      std::string path {scriptPathOf(c.id)};

      if (storeToFile(path.c_str(), c.code.c_str(), c.code.length()) != success)
         tell(eloAlways, "Error: MQTT converter: writing '%s' failed", path.c_str());

      chmod(path.c_str(), 0700);
   }

   tell(eloDetail, "Info: %zu MQTT converter(s) loaded", mqttConverterList.size());

   return success;
}

//***************************************************************************
// Import the Scripts of <confDir>/mqtt.d (the former place of the converters)
//***************************************************************************

int HomeCtl::mqttConvertersImport()
{
   std::string dir {std::string(confDir) + "/mqtt.d"};
   std::vector<std::string> files;

   DIR* d {opendir(dir.c_str())};

   if (!d)
      return done;

   while (const struct dirent* entry = readdir(d))
   {
      std::string name {entry->d_name};

      if (name[0] != '.' && name.length() > 3 && name.compare(name.length() - 3, 3, ".sh") == 0)
         files.push_back(name);
   }

   closedir(d);

   if (files.empty())
      return done;

   std::sort(files.begin(), files.end());

   // the topics already in the table

   std::set<std::string> topics;

   tableMqttConverters->clear();

   for (bool f = selectAllMqttConverters->find(); f; f = selectAllMqttConverters->fetch())
      topics.insert(tableMqttConverters->getStrValue("TOPIC"));

   selectAllMqttConverters->freeResult();

   auto insert = [&](const std::string& name, const char* kind, const std::string& code, long target) -> long {
      std::string topic {strReplace("_", "/", name.substr(0, name.length() - 3))};

      if (topics.count(topic))
      {
         tell(eloAlways, "MQTT converter: '%s' not imported, there is already a converter for '%s'", name.c_str(), topic.c_str());
         return 0;
      }

      tableMqttConverters->clear();
      tableMqttConverters->setValue("TOPIC", topic.c_str());
      tableMqttConverters->setValue("KIND", kind);
      tableMqttConverters->setValue("CODE", code.c_str());
      tableMqttConverters->setValue("TARGET", target);
      tableMqttConverters->setValue("PRIO", 0L);
      tableMqttConverters->setValue("ACTIVE", 1L);
      tableMqttConverters->setValue("FILE", name.c_str());
      tableMqttConverters->insert();

      long id {tableMqttConverters->getLastInsertId()};
      tableMqttConverters->reset();
      topics.insert(topic);
      tell(eloAlways, "MQTT converter '%s' imported from %s/%s as %s", topic.c_str(), dir.c_str(), name.c_str(), kind);

      return id;
   };

   // first the scripts and empty files, then the symbolic links (aliases) to the scripts

   std::map<std::string,long> idOfFile;
   int count {0};

   for (const auto& name : files)
   {
      std::string path {dir + "/" + name};
      struct stat st {};

      if (lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
         continue;

      std::string code;

      if (st.st_size > 0)
      {
         MemoryStruct data;

         if ((size_t)st.st_size > mqttConverterCodeMax || loadFromFile(path.c_str(), &data) != success || !data.memory)
         {
            tell(eloAlways, "Error: MQTT converter: '%s' not imported, can't read it or too large", path.c_str());
            continue;
         }

         code.assign(data.memory, data.size);
      }

      if (long id = insert(name, code.empty() ? "skip" : "script", code, 0))
      {
         idOfFile[name] = id;
         count++;
      }
   }

   for (const auto& name : files)
   {
      std::string path {dir + "/" + name};
      struct stat st {};

      if (lstat(path.c_str(), &st) != 0 || !S_ISLNK(st.st_mode))
         continue;

      char target[PATH_MAX+1] {};
      ssize_t len {readlink(path.c_str(), target, PATH_MAX)};
      std::string t {len > 0 ? std::string(target, len) : ""};

      if (t.find('/') != std::string::npos)
         t = t.substr(t.rfind('/') + 1);

      if (!idOfFile.count(t))
      {
         tell(eloAlways, "Error: MQTT converter: alias '%s' not imported, its script '%s' wasn't imported", name.c_str(), t.c_str());
         continue;
      }

      if (insert(name, "alias", "", idOfFile[t]))
         count++;
   }

   // done - rename the dir, the files aren't used any more

   std::string imported {dir + ".imported"};

   if (fileExists(imported.c_str()))
      imported += "-" + l2pTime(time(0), "%Y%m%d-%H%M%S");

   if (rename(dir.c_str(), imported.c_str()) != 0)
      tell(eloAlways, "Error: MQTT converter: renaming '%s' to '%s' failed: %s", dir.c_str(), imported.c_str(), strerror(errno));
   else
      tell(eloAlways, "MQTT converter: %d of %zu file(s) of '%s' imported, the dir is renamed to '%s'",
           count, files.size(), dir.c_str(), imported.c_str());

   return success;
}

//***************************************************************************
// Converter of a Topic (the first active one matching)
//***************************************************************************

const HomeCtl::MqttConverter* HomeCtl::mqttConverterOf(const std::string& topic)
{
   for (const auto& c : mqttConverterList)
      if (c.active && topicMatches(c.topic, topic))
         return &c;

   return nullptr;
}

//***************************************************************************
// Call the Converter of a Topic (dispatchOther)
//   done: the message is processed (converted or dropped), ignore: no converter
//***************************************************************************

int HomeCtl::mqttConverterCall(const char* topic, const char* message)
{
   // the topic of an imported converter - the file name of mqtt.d is ambiguous ('_' for '/')

   for (const auto& c : mqttConverterList)
   {
      if (c.file.empty() || (c.topic != topic && c.file != converterFileOf(topic)))
         continue;

      bool taken {false};

      for (const auto& o : mqttConverterList)
         taken = taken || (o.id != c.id && o.topic == topic);

      tableMqttConverters->clear();
      tableMqttConverters->setValue("ID", c.id);

      if (!taken && tableMqttConverters->find())
      {
         if (c.topic != topic)
            tell(eloAlways, "MQTT converter: topic of the imported '%s' corrected from '%s' to '%s'", c.file.c_str(), c.topic.c_str(), topic);

         tableMqttConverters->setValue("TOPIC", topic);
         tableMqttConverters->setValue("FILE", "");
         tableMqttConverters->update();
      }

      tableMqttConverters->reset();
      mqttConvertersLoad();
      break;
   }

   const MqttConverter* conv {mqttConverterOf(topic)};

   if (!conv)
      return ignore;

   tell(eloDebug2, "Debug2: MQTT converter %ld '%s' (%s) for '%s'", conv->id, conv->topic.c_str(), conv->kind.c_str(), topic);

   if (conv->kind == "skip")
      return done;

   const MqttConverter* script {conv};

   if (conv->kind == "alias")
   {
      script = nullptr;

      for (const auto& c : mqttConverterList)
         if (c.id == conv->target)
            script = &c;
   }

   if (!script || script->kind != "script")
   {
      tell(eloAlways, "Error: MQTT converter '%s' (alias) - its script %ld is missing, message of '%s' dropped",
           conv->topic.c_str(), conv->target, topic);
      return done;
   }

   // the first call twice: with call count 1 (init message of the sensors) and 2

   std::string key {std::to_string(conv->id) + ":" + topic};
   std::string path {scriptPathOf(script->id)};
   std::string url {std::string("mqtt://") + mqttUrlPlain + "/" INSTANCE "2mqtt/scripts"};
   long id {conv->id};                // conv may be invalid after a reload
   std::string filter {conv->topic};

   do
   {
      uint count {++mqttConverterCalls[key]};
      std::string output;
      int exitStatus {0};

      int status {runProgram({path, url, topic, message, std::to_string(count)}, {}, nullptr,
                             mqttConverterTimeout, output, exitStatus)};

      while (!output.empty() && (output.back() == '\n' || output.back() == '\r'))
         output.pop_back();

      if (status != success || exitStatus != 0)
         tell(eloAlways, "Warning: MQTT converter %ld '%s' for '%s' failed (exit %d) %s", id, filter.c_str(),
              topic, exitStatus, output.substr(0, 500).c_str());
      else if (!output.empty())
         tell(eloScript, "MQTT converter %ld '%s' for '%s': %s", id, filter.c_str(), topic, output.substr(0, 500).c_str());

   } while (mqttConverterCalls[key] == 1);

   tell(eloScript, ".. converter %ld for '%s' done", id, topic);

   return done;
}

//***************************************************************************
// Note a received Topic (dispatchOther)
//***************************************************************************

void HomeCtl::mqttConverterSeen(const char* topic, const char* message)
{
   if (strncmp(topic, INSTANCE "2mqtt/scripts", strlen(INSTANCE "2mqtt/scripts")) == 0)
      return;                     // the output of the converters (and script sensors)

   if (!mqttSeenTopics.count(topic) && mqttSeenTopics.size() >= mqttSeenTopicsMax)
      return;

   MqttSeenTopic& seen {mqttSeenTopics[topic]};
   seen.message = std::string(message).substr(0, mqttSeenMessageMax);
   seen.time = time(0);
}

//***************************************************************************
// Perform the Event 'mqttconverters'
//***************************************************************************

int HomeCtl::performMqttConverters(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "list")};

   if (action == "store")
   {
      std::string error;

      if (mqttConverterStore(obj, error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      replyResult(success, client, "Konverter für '%s' gespeichert", getStringFromJson(obj, "topic", ""));
   }
   else if (action == "delete")
   {
      std::string error;

      if (mqttConverterDelete(getIntFromJson(obj, "id", 0), error) != success)
         return replyResult(fail, client, "%s", error.c_str());

      replyResult(success, client, "Konverter gelöscht");
   }
   else if (action == "test")
   {
      json_t* oJson {json_object()};
      mqttConverterTest(obj, oJson);
      return pushOutMessage(oJson, "mqttconvtest", client);
   }
   else if (action != "list")
      return replyResult(fail, client, "Unbekannte Aktion '%s'", action.c_str());

   json_t* oJson {json_object()};
   mqttConverters2Json(oJson);

   // only to the asking client - the code of the scripts is for admins only

   return pushOutMessage(oJson, "mqttconverters", client);
}

//***************************************************************************
// Converters 2 Json
//***************************************************************************

int HomeCtl::mqttConverters2Json(json_t* obj)
{
   json_t* jConverters {json_array()};

   for (const auto& c : mqttConverterList)
   {
      json_t* jConv {json_object()};
      json_object_set_new(jConv, "id", json_integer(c.id));
      json_object_set_new(jConv, "topic", json_string(c.topic.c_str()));
      json_object_set_new(jConv, "kind", json_string(c.kind.c_str()));
      json_object_set_new(jConv, "code", json_string(c.code.c_str()));
      json_object_set_new(jConv, "target", json_integer(c.target));
      json_object_set_new(jConv, "prio", json_integer(c.prio));
      json_object_set_new(jConv, "active", json_boolean(c.active));
      json_object_set_new(jConv, "title", json_string(c.title.c_str()));
      json_object_set_new(jConv, "file", json_string(c.file.c_str()));
      json_array_append_new(jConverters, jConv);
   }

   json_object_set_new(obj, "converters", jConverters);

   // the subscribed topics of the configuration ('Zusätzliche sensor Topics')

   json_t* jSubscriptions {json_array()};

   for (const auto& t : split(sensorTopics, ','))
      if (!t.empty())
         json_array_append_new(jSubscriptions, json_string(t.c_str()));

   json_object_set_new(obj, "subscriptions", jSubscriptions);

   // the topics received (and not processed by an own dispatcher) and their converter

   json_t* jTopics {json_array()};

   for (const auto& [topic, seen] : mqttSeenTopics)
   {
      const MqttConverter* conv {mqttConverterOf(topic)};

      json_t* jTopic {json_object()};
      json_object_set_new(jTopic, "topic", json_string(topic.c_str()));
      json_object_set_new(jTopic, "message", json_string(seen.message.c_str()));
      json_object_set_new(jTopic, "time", json_integer(seen.time));
      json_object_set_new(jTopic, "converter", json_integer(conv ? conv->id : 0));
      json_array_append_new(jTopics, jTopic);
   }

   json_object_set_new(obj, "topics", jTopics);

   return done;
}

//***************************************************************************
// Store a Converter
//***************************************************************************

int HomeCtl::mqttConverterStore(json_t* obj, std::string& error)
{
   long id {getIntFromJson(obj, "id", 0)};
   std::string topic {getStringFromJson(obj, "topic", "")};
   std::string kind {getStringFromJson(obj, "kind", "script")};
   std::string code {strReplace("\r", "", getStringFromJson(obj, "code", ""))};
   long target {getIntFromJson(obj, "target", 0)};
   long prio {getIntFromJson(obj, "prio", 0)};
   bool active {getBoolFromJson(obj, "active", true)};
   std::string title {getStringFromJson(obj, "title", "")};

   if (topic.empty() || topic.length() > 200)
   {
      error = "Topic fehlt oder ist zu lang";
      return fail;
   }

   for (unsigned char c : topic)
   {
      if (c < 0x20 || c == 0x7f)
      {
         error = "Das Topic enthält Steuerzeichen";
         return fail;
      }
   }

   if (!topicFilterValid(topic, error))
      return fail;

   if (title.length() > 100)
      title.resize(100);

   const MqttConverter* old {};

   for (const auto& c : mqttConverterList)
   {
      if (c.id == id)
         old = &c;
      else if (c.topic == topic)
      {
         error = "Für das Topic '" + topic + "' gibt es schon einen Konverter";
         return fail;
      }
   }

   if (id && !old)
   {
      error = "Den Konverter " + std::to_string(id) + " gibt es nicht (mehr)";
      return fail;
   }

   std::vector<std::string> aliases;

   for (const auto& c : mqttConverterList)
      if (id && c.kind == "alias" && c.target == id)
         aliases.push_back(c.topic);

   if (kind == "script")
   {
      if (code.find_first_not_of(" \t\n") == std::string::npos)
      {
         error = "Das Skript ist leer (zum Verwerfen der Nachrichten die Art 'Verwerfen' wählen)";
         return fail;
      }

      if (code.length() > mqttConverterCodeMax)
      {
         error = "Das Skript ist zu groß";
         return fail;
      }

      if (code.back() != '\n')
         code += "\n";

      target = 0;
   }
   else if (kind == "alias")
   {
      const MqttConverter* t {};

      for (const auto& c : mqttConverterList)
         if (c.id == target)
            t = &c;

      if (!t || target == id || t->kind != "script")
      {
         error = "Alias: kein gültiges Skript gewählt (ein Alias kann nur auf ein Skript zeigen)";
         return fail;
      }

      code = "";
   }
   else if (kind == "skip")
   {
      code = "";
      target = 0;
   }
   else
   {
      error = "Unbekannte Art '" + kind + "'";
      return fail;
   }

   // a script with aliases may become an alias / skip -> the aliases would point to nothing

   if (kind != "script" && !aliases.empty())
   {
      error = "Auf das Skript zeigen noch Aliase: " + joinStrings(aliases, ", ");
      return fail;
   }

   tableMqttConverters->clear();

   if (id)
   {
      tableMqttConverters->setValue("ID", id);

      if (!tableMqttConverters->find())
      {
         tableMqttConverters->reset();
         error = "Den Konverter " + std::to_string(id) + " gibt es nicht (mehr)";
         return fail;
      }
   }

   tableMqttConverters->setValue("TOPIC", topic.c_str());
   tableMqttConverters->setValue("KIND", kind.c_str());
   tableMqttConverters->setValue("CODE", code.c_str());
   tableMqttConverters->setValue("TARGET", target);
   tableMqttConverters->setValue("PRIO", prio);
   tableMqttConverters->setValue("ACTIVE", active ? 1L : 0L);
   tableMqttConverters->setValue("TITLE", title.c_str());
   tableMqttConverters->setValue("FILE", "");          // the topic is confirmed now

   if (id)
      tableMqttConverters->update();
   else
   {
      tableMqttConverters->insert();
      id = tableMqttConverters->getLastInsertId();
   }

   tableMqttConverters->reset();

   // the next call is the first one again (CALL_COUNT 1 -> init message of the sensors), also for the aliases

   std::set<long> reset {id};

   for (const auto& c : mqttConverterList)
      if (c.kind == "alias" && c.target == id)
         reset.insert(c.id);

   for (auto it = mqttConverterCalls.begin(); it != mqttConverterCalls.end(); )
   {
      if (reset.count(atol(it->first.c_str())))
         it = mqttConverterCalls.erase(it);
      else
         ++it;
   }

   mqttConvertersLoad();
   tell(eloAlways, "MQTT converter %ld '%s' stored as %s", id, topic.c_str(), kind.c_str());

   return success;
}

//***************************************************************************
// Delete a Converter
//***************************************************************************

int HomeCtl::mqttConverterDelete(long id, std::string& error)
{
   const MqttConverter* conv {};
   std::vector<std::string> aliases;

   for (const auto& c : mqttConverterList)
   {
      if (c.id == id)
         conv = &c;
      else if (c.kind == "alias" && c.target == id)
         aliases.push_back(c.topic);
   }

   if (!conv)
   {
      error = "Den Konverter " + std::to_string(id) + " gibt es nicht";
      return fail;
   }

   if (!aliases.empty())
   {
      error = "Auf das Skript zeigen noch Aliase, diese zuerst löschen: " + joinStrings(aliases, ", ");
      return fail;
   }

   std::string topic {conv->topic};

   tableMqttConverters->deleteWhere("id = %ld", id);

   for (auto it = mqttConverterCalls.begin(); it != mqttConverterCalls.end(); )
   {
      if (atol(it->first.c_str()) == id)
         it = mqttConverterCalls.erase(it);
      else
         ++it;
   }

   mqttConvertersLoad();
   tell(eloAlways, "MQTT converter %ld '%s' deleted", id, topic.c_str());

   return success;
}

//***************************************************************************
// Test a Converter
//   the code of the editor with a message, the messages the script publishes are noted
//   by a mosquitto_pub of the test dir (first in the PATH) instead of being sent; a script
//   calling /usr/bin/mosquitto_pub with the full path would publish for real
//***************************************************************************

int HomeCtl::mqttConverterTest(json_t* obj, json_t* oJson)
{
   constexpr const char* testDir {"/var/cache/homectld/mqtttest"};  // cppcheck-suppress variableScope ; the scripts of the test
   constexpr const char* separator {"\x1e"};                        // cppcheck-suppress variableScope ; between the noted messages

   std::string topic {getStringFromJson(obj, "topic", "")};
   std::string message {getStringFromJson(obj, "message", "")};
   std::string code {strReplace("\r", "", getStringFromJson(obj, "code", ""))};
   bool first {getBoolFromJson(obj, "first", false)};

   std::string script {std::string(testDir) + "/converter.sh"};
   std::string publisher {std::string(testDir) + "/mosquitto_pub"};
   std::string outFile {std::string(testDir) + "/published"};

   json_t* jPublished {json_array()};
   json_object_set_new(oJson, "published", jPublished);

   mkdir("/var/cache/homectld", 0755);
   mkdir(testDir, 0700);
   unlink(outFile.c_str());

   // the stand-in of mosquitto_pub: notes the message (-m), the other options are ignored

   const char* stub {
      "#! /bin/bash\n"
      "# test of the MQTT converters (homectld, mqttconv.c) - notes the message instead of publishing it\n"
      "MSG=\"\"\n"
      "while [[ $# -gt 0 ]]; do\n"
      "   case \"$1\" in\n"
      "      -m) MSG=\"$2\"; shift 2;;\n"
      "      *) shift;;\n"
      "   esac\n"
      "done\n"
      "printf '%s\\x1e' \"${MSG}\" >> \"${MQTT_CONVERTER_TEST_OUT}\"\n"
   };

   if (storeToFile(publisher.c_str(), stub, strlen(stub)) != success ||
       storeToFile(script.c_str(), code.c_str(), code.length()) != success)
   {
      json_object_set_new(oJson, "status", json_integer(fail));
      json_object_set_new(oJson, "output", json_string("Schreiben der Testdateien fehlgeschlagen"));
      return fail;
   }

   chmod(publisher.c_str(), 0700);
   chmod(script.c_str(), 0700);

   std::string url {std::string("mqtt://") + mqttUrlPlain + "/" INSTANCE "2mqtt/scripts"};
   const char* path {getenv("PATH")};
   std::string output;
   int exitStatus {0};

   runProgram({script, url, topic, message, first ? "1" : "2"},
              {std::string("PATH=") + testDir + ":" + (path ? path : "/usr/bin:/bin"),
               "MQTT_CONVERTER_TEST_OUT=" + outFile},
              testDir, 5, output, exitStatus);

   output += "\n[exit " + std::to_string(exitStatus) + "]";

   MemoryStruct data;

   if (fileExists(outFile.c_str()) && loadFromFile(outFile.c_str(), &data) == success && data.memory)
   {
      std::string all(data.memory, data.size);
      size_t start {0}, end {0};

      while ((end = all.find(separator, start)) != std::string::npos)
      {
         json_array_append_new(jPublished, json_string(all.substr(start, end - start).c_str()));
         start = end + 1;
      }
   }

   unlink(outFile.c_str());
   unlink(script.c_str());

   json_object_set_new(oJson, "status", json_integer(success));
   json_object_set_new(oJson, "topic", json_string(topic.c_str()));
   json_object_set_new(oJson, "output", json_string(output.substr(0, 20000).c_str()));

   tell(eloAlways, "MQTT converter for '%s' tested, %zu message(s)", topic.c_str(), json_array_size(jPublished));

   return success;
}
