/*
 *  lightrules.c
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  Light rules
 *
 *  Switches and motion sensors (acRuleSource, e.g. DZS) switch lights (acLight, e.g. DZL, DZLG),
 *  outputs, scenes (SCN) and the display of the HASP panel (HASP), configured without LUA in the setup dialog of the sensor, stored in
 *  its SETTINGS:
 *
 *  { "rules": [ { "trigger": "button",              button | motion
 *                 "button": 1002,                   button event (trigger 'button')
 *                 "action": "toggle",               toggle | on | off | follow | dim
 *                 "stopButton": 1003,               dim: button event ending the dimming (default 1003)
 *                 "targets": [ "DZL:0x03", ... ],
 *                 "bri": 80,                        brightness [%] on switching on (optional)
 *                 "transition": 15,                 transition time [s] (optional)
 *                 "offAfter": 180,                  off timer [s] (optional)
 *                 "condition": { "start": "dusk", "startOffset": -30,
 *                                "end": "sunrise", "endOffset": 0 },        switch on only inside (optional)
 *                 "dateFrom": "15.11", "dateTo": "06.01",   switch on only on these days, also over the turn of the year (optional)
 *                 "enabled": false } ] }            switched off, stays configured (optional, default true)
 *
 *  Each button event / motion of the sensor is an event, also the same value again
 *  (twice the same button toggles on and off, new motion retriggers the timer).
 *
 *  Scenes: 'on' starts, 'off' aborts, the state is 'running' (toggle aborts a running one, else
 *  starts it); 'dim' ignores them, an off timer aborts a scene still running.
 *
 *  toggle  if one of the targets is on, all off - else all on
 *  on      all on, off     all off
 *  follow  on with motion, off 'offAfter' s (without: lightFollowGrace s) after the sensor
 *          reports no motion anymore - a new motion meanwhile keeps the lights on
 *  dim     holding the button (e.g. 1001) dims the targets, its release ('stopButton', e.g. 1003)
 *          stops it; 'transition' is the time over the full range (default lightDimDefaultTime s);
 *          off targets are switched on with the lowest brightness and dimmed up, else down from
 *          50 % on, up below - holding again within lightDimReverseWithin s takes the other direction;
 *          still hold at the end (reported by the lights, latest after the full transition time) it
 *          dims back after a pause of lightDimEndPause ms, back and forth until the release, at most
 *          lightDimMaxTime s (a lost release)
 *
 *  Off timer: started / restarted by each event which switches on, at the end only the
 *  targets switched on by the rule are switched off (a light which was already on stays on),
 *  a target switched off by hand meanwhile is dropped. The timers are kept in memory only,
 *  they are stored in lightRuleTimersFile (on a new / ended timer or target, complete at
 *  the stop) and loaded at the start - lost, the lights switched on by the rule were
 *  taken as switched on by hand and stayed on. A restart (offAt) is not stored at once,
 *  after a crash the off time may be earlier.
 *  Motion rules: the timer doesn't elapse while the sensor still reports motion, the end of
 *  the motion restarts it - the lights go off 'offAfter' s after the last motion. The sensors
 *  report a continuous motion not continuously (Aqara: once, deCONZ resets the presence after
 *  its 'duration' of 60 s, the next motion is reported after the blind time of the sensor;
 *  IKEA: once, presence for 180 s), the timer started by the first motion elapsed during it.
 *
 *  Commands to lights with acChecked (DZL) of the rules and the time control are checked: a command
 *  lost on the air (deCONZ: APSDE-DATA.confirm 0xA7 / 0xE9) leaves the light in its state, the
 *  backend reports the real state (deCONZ latest after its next poll). Differs the state of the light 5 s
 *  (plus transition) to 80 s after the command, it is repeated, twice at most. The same
 *  command to the same light within 2 s is sent once (off timer and 'follow' at the same time).
 *  Switching by the WEBIF ends the check.
 */

#include <sys/stat.h>

#include "daemon.h"

static const char* lightRuleTimersDir {"/var/cache/homectld"};
static const char* lightRuleTimersFile {"/var/cache/homectld/lightruletimers.json"};

//***************************************************************************
// Target 'TYPE:0xNN'
//***************************************************************************

static bool parseTarget(const std::string& target, std::string& type, uint& address)
{
   auto pos {target.find(':')};

   if (pos == std::string::npos)
      return false;

   type = target.substr(0, pos);
   address = strtoul(target.c_str() + pos + 1, nullptr, 0);

   return !type.empty();
}

bool HomeCtl::lightTargetState(const std::string& target)
{
   std::string type;
   uint address {0};

   if (!parseTarget(target, type, address))
      return false;

   // scenes: the state of the rules is 'running' (see above), the state of the sensor may
   //   follow its condition 'state' (e.g. TV on) - toggle sent 'off' then, a scene not running
   //   isn't aborted and nothing happened (the WEBIF starts it, the steps switch off by 'goto')

   if (type == "SCN")
      return sceneRunning(address);

   if (!sensors.count(type) || !sensors[type].count(address))
      return false;

   // a not reachable light keeps its last state (e.g. 'on') - it would turn every toggle into 'off'

   if (type == "DZL" && !deconz.isReachable(type.c_str(), address))
      return false;

   return sensors[type][address].state;
}

std::string HomeCtl::lightKey(const char* type, uint address)
{
   char key[50];
   snprintf(key, sizeof(key), "%s:0x%02x", type, address);
   return key;
}

//***************************************************************************
// Light Command (light backend, explicit state, transition in 1/10 s)
//***************************************************************************

int HomeCtl::lightCommand(const char* type, uint address, bool on, int bri, int transition)
{
   time_t now {time(0)};
   std::string key {lightKey(type, address)};
   const ActorType* at {actorType(type)};
   bool checked {hasCap(type, acChecked)};

   if (!at || !at->light)
      return fail;

   if (checked)
   {
      auto it {lightCommands.find(key)};

      if (it != lightCommands.end() && it->second.on == on && it->second.retries == 0 && now - it->second.sentAt < 2)
      {
         tell(eloDetail, "Light: '%s' %s just sent, skipping", key.c_str(), on ? "on" : "off");
         return done;
      }
   }

   int status {at->light->toggle(type, address, on, on ? bri : na, transition, true)};

   // only lights have a reliable state (a group is 'on' if any of its lights is on)

   if (checked)
   {
      if (status == success)
         lightCommands[key] = { on, bri, transition, now, 0 };
      else
         lightCommands.erase(key);      // e.g. not reachable
   }

   return status;
}

//***************************************************************************
// Light Check Commands
//***************************************************************************

int HomeCtl::lightCheckCommands()
{
   time_t now {time(0)};

   for (auto it = lightCommands.begin(); it != lightCommands.end(); )
   {
      LightCommand& cmd {it->second};
      std::string type;
      uint address {0};
      const ActorType* at {parseTarget(it->first, type, address) ? actorType(type) : nullptr};

      if (!at || !at->light)
      {
         it = lightCommands.erase(it);
         continue;
      }

      const SensorData& sensor {sensors[type][address]};
      time_t elapsed {now - cmd.sentAt};

      if (sensor.state == cmd.on)
      {
         if (elapsed >= 80)
            it = lightCommands.erase(it);        // confirmed
         else
            it++;

         continue;
      }

      if (elapsed < 5 + (cmd.transition > 0 ? cmd.transition / 10 : 0))
      {
         it++;
         continue;
      }

      if (cmd.retries >= 2)
      {
         tell(eloAlways, "Warning: Light '%s' (%s) did not switch %s, giving up", it->first.c_str(),
              sensor.title.c_str(), cmd.on ? "on" : "off");
         it = lightCommands.erase(it);
         continue;
      }

      cmd.retries++;
      cmd.sentAt = now;

      tell(eloAlways, "Light '%s' (%s) is still %s, repeating '%s' (%d)", it->first.c_str(), sensor.title.c_str(),
           sensor.state ? "on" : "off", cmd.on ? "on" : "off", cmd.retries);

      if (at->light->toggle(type.c_str(), address, cmd.on, cmd.on ? cmd.bri : na, cmd.transition, true) != success)
      {
         it = lightCommands.erase(it);
         continue;
      }

      it++;
   }

   return done;
}

int HomeCtl::lightTargetSwitch(const std::string& target, bool on, int bri, int transition)
{
   std::string type;
   uint address {0};

   if (!parseTarget(target, type, address))
      return fail;

   tell(eloDetail, "Light rule: '%s' %s", target.c_str(), on ? "on" : "off");

   // lights with explicit state (a group would be toggled by toggleIo()), transition in 1/10 s

   if (isLight(type))
      return lightCommand(type.c_str(), address, on, bri > 0 ? std::min(bri, 100) : na,
                          transition > 0 ? transition * 10 : na);

   return toggleIo(address, type.c_str(), on);
}

//***************************************************************************
// Perform Light Rules
//   called by meanwhile(): the events collected by dispatchDeconz() and the timers
//***************************************************************************

int HomeCtl::performLightRules()
{
   lightRuleCheckDims();

   while (!lightRuleEvents.empty())
   {
      LightRuleEvent event {lightRuleEvents.front()};
      lightRuleEvents.erase(lightRuleEvents.begin());

      cDbRow* fact {valueFactRowOf(event.type, event.address)};

      if (!fact || !fact->hasValue("STATE", "A") || fact->getValue("SETTINGS")->isEmpty())
         continue;

      json_t* oSettings {jsonLoad(fact->getStrValue("SETTINGS"), 0, true)};

      if (!oSettings)
         continue;

      const json_t* jRules {getObjectFromJson(oSettings, "rules")};

      if (jRules && json_is_array(jRules))
      {
         size_t index {0};
         json_t* jRule {};

         json_array_foreach(jRules, index, jRule)
         {
            if (!getBoolFromJson(jRule, "enabled", true))     // switched off rule, stays configured
               continue;

            char* key {};
            asprintf(&key, "%s:0x%02x#%zu", event.type.c_str(), event.address, index);
            lightRuleApply(key, jRule, event);
            free(key);
         }
      }

      json_decref(oSettings);
   }

   static time_t lastCheckAt {0};

   if (lastCheckAt != time(0))
   {
      lastCheckAt = time(0);
      lightCheckCommands();
      lightRuleCheckTimers();

      if (lightRuleTimersDirty)
         lightRuleTimersStore();
   }

   return done;
}

//***************************************************************************
// Apply one Rule to an Event
//***************************************************************************

int HomeCtl::lightRuleApply(const char* key, json_t* jRule, const LightRuleEvent& event)
{
   std::string trigger {getStringFromJson(jRule, "trigger", "")};
   std::string action {getStringFromJson(jRule, "action", "")};

   bool dimStop {false};

   if (trigger == "button")
   {
      dimStop = action == "dim" && event.button != na && event.button == getIntFromJson(jRule, "stopButton", 1003);

      if (!dimStop && (event.button == na || getIntFromJson(jRule, "button", na) != event.button))
         return done;
   }
   else if (trigger == "motion")
   {
      if (event.presence == na)
         return done;

      // end of motion: the off timer of the rule counts from now

      if (!event.presence && action != "follow")
      {
         auto it {lightRuleTimers.find(key)};

         if (it != lightRuleTimers.end() && it->second.delay > 0)
         {
            it->second.offAt = time(0) + it->second.delay;
            tell(eloDetail, "Light rule '%s': end of motion, off at %s", key, l2pTime(it->second.offAt, "%H:%M:%S").c_str());
         }

         return done;
      }
   }
   else
      return done;

   std::vector<std::string> targets;
   const json_t* jTargets {getObjectFromJson(jRule, "targets")};

   if (jTargets && json_is_array(jTargets))
   {
      size_t index {0};
      const json_t* jTarget {};

      json_array_foreach(jTargets, index, jTarget)
         if (json_is_string(jTarget))
            targets.push_back(json_string_value(jTarget));
   }

   if (targets.empty())
      return done;

   if (action == "dim")
   {
      if (dimStop)
         return lightRuleDimStop(key, targets);

      return lightRuleDim(key, targets, getIntFromJson(jRule, "transition", 0));
   }

   bool on {false};

   if (action == "toggle")
   {
      bool anyOn {false};

      for (const auto& t : targets)
         anyOn = anyOn || lightTargetState(t);

      on = !anyOn;
   }
   else if (action == "on")
      on = true;
   else if (action == "off")
      on = false;
   else if (action == "follow")
      on = event.presence;
   else
      return done;

   // date range and condition (time range) - only for switching on

   if (on && !rangeDateValid(jRule, time(0)))
   {
      tell(eloDetail, "Light rule '%s': outside of the date range, ignored", key);
      return done;
   }

   json_t* jCond {getObjectFromJson(jRule, "condition")};

   if (on && jCond && json_is_object(jCond))
   {
      Range r;

      if (sunResolve(getStringFromJson(jCond, "start"), getIntFromJson(jCond, "startOffset", 0), r.from) == success &&
          sunResolve(getStringFromJson(jCond, "end"), getIntFromJson(jCond, "endOffset", 0), r.to) == success &&
          !r.inRange(zoneHhmm(time(0))))
      {
         tell(eloDetail, "Light rule '%s': outside of the time range, ignored", key);
         return done;
      }
   }

   int bri {getIntFromJson(jRule, "bri", 0)};
   int transition {getIntFromJson(jRule, "transition", 0)};
   int offAfter {getIntFromJson(jRule, "offAfter", 0)};
   std::string motionSensor {trigger == "motion" ? lightKey(event.type.c_str(), event.address) : ""};

   // follow, end of motion: not off at once - the sensors report a continuous motion not
   //   continuously (see above), the lights went off and on again at once;
   //   off by the timer 'offAfter' s (without: lightFollowGrace s) later, all targets on now

   if (action == "follow" && !on)
   {
      size_t count {lightRuleTimers.count(key) ? lightRuleTimers[key].switchedOn.size() : 0};
      LightRuleTimer& timer {lightRuleTimers[key]};    // new or the one of the motion

      timer.delay = offAfter > 0 ? offAfter : lightFollowGrace;
      timer.offAt = time(0) + timer.delay;
      timer.transition = transition;
      timer.motionSensor = motionSensor;

      for (const auto& t : targets)
         if (lightTargetState(t) || (lightCommands.count(t) && lightCommands[t].on))
            timer.switchedOn.emplace(t, false);

      tell(eloDetail, "Light rule '%s' (follow): end of motion, off at %s", key, l2pTime(timer.offAt, "%H:%M:%S").c_str());

      if (timer.switchedOn.empty())
         lightRuleTimers.erase(key);
      else if (timer.switchedOn.size() != count)
         lightRuleTimersDirty = true;

      return done;
   }

   tell(eloDetail, "Light rule '%s' (%s): %s", key, action.c_str(), on ? "on" : "off");

   // the targets switched on now (they were off) - for the off timer

   std::vector<std::string> switchedOn;

   for (const auto& t : targets)
   {
      if (on && !lightTargetState(t))
         switchedOn.push_back(t);

      lightTargetSwitch(t, on, bri, transition);
   }

   if (on && offAfter > 0)
   {
      size_t count {lightRuleTimers.count(key) ? lightRuleTimers[key].switchedOn.size() : 0};
      LightRuleTimer& timer {lightRuleTimers[key]};    // new or retriggered

      timer.offAt = time(0) + offAfter;
      timer.transition = transition;
      timer.delay = offAfter;
      timer.motionSensor = motionSensor;

      for (const auto& t : switchedOn)
         timer.switchedOn[t] = false;

      if (timer.switchedOn.size() != count)
         lightRuleTimersDirty = true;    // only new targets, not the later off time

      if (timer.switchedOn.empty())
         tell(eloDetail, "Light rule '%s': the targets were already on, no off timer", key);
      else
         tell(eloDetail, "Light rule '%s': off at %s", key, l2pTime(timer.offAt, "%H:%M:%S").c_str());
   }
   else if (!on || action == "follow")
   {
      if (lightRuleTimers.erase(key))      // follow without offAfter: motion again, the pending off is gone
         lightRuleTimersDirty = true;
   }

   return done;
}

//***************************************************************************
// Light Rule Dim / Dim Stop
//***************************************************************************

int HomeCtl::lightRuleDim(const char* key, const std::vector<std::string>& targets, int transition)
{
   LightDim& dim {lightDims[key]};
   bool anyOn {false};
   int bri {na};

   for (const auto& t : targets)
   {
      std::string type;
      uint address {0};

      if (!lightTargetState(t) || !parseTarget(t, type, address))
         continue;

      anyOn = true;

      if (bri == na)
         bri = sensors[type][address].value;     // brightness [%] of the first one on
   }

   int dir {1};

   if (!anyOn)
      dir = 1;
   else if (dim.dir && time(0) - dim.stoppedAt <= lightDimReverseWithin)
      dir = -dim.dir;
   else
      dir = bri >= 50 ? -1 : 1;

   int transitionTime {(transition > 0 ? transition : lightDimDefaultTime) * 10};

   tell(eloDetail, "Light rule '%s' (dim): %s%s", key, dir > 0 ? "up" : "down", anyOn ? "" : ", switching on");

   lightRuleDimSend(targets, dir, transitionTime, !anyOn);

   dim.dir = dir;
   dim.active = true;
   dim.targets = targets;
   dim.transitionTime = transitionTime;
   dim.startedAt = cTimeMs::Now();
   dim.holdSince = dim.startedAt;
   dim.endAt = dim.startedAt + transitionTime * 100;
   dim.endSeenAt = 0;

   return done;
}

int HomeCtl::lightRuleDimSend(const std::vector<std::string>& targets, int dir, int transitionTime, bool switchOn)
{
   for (const auto& t : targets)
   {
      std::string type;
      uint address {0};

      const ActorType* at {parseTarget(t, type, address) ? actorType(type) : nullptr};

      if (at && at->light)
         at->light->dim(type.c_str(), address, dir * 254, transitionTime, switchOn);
   }

   return done;
}

//***************************************************************************
// Light Rule Dim At End
//   all lights (acLight) of the targets which are on report the end of the direction
//   (down: lowest brightness, up: 100 %) - only the end itself, the values while dimming
//   come delayed / not at all; only values reported after 'since' (an older one is the
//   brightness before, e.g. 100 % of a light switched on with the lowest one)
//***************************************************************************

bool HomeCtl::lightRuleDimAtEnd(const std::vector<std::string>& targets, int dir, time_t since)
{
   int count {0};

   for (const auto& t : targets)
   {
      std::string type;
      uint address {0};

      if (!parseTarget(t, type, address) || !isLight(type) || !lightTargetState(t))
         continue;

      const auto& sensor {sensors[type][address]};
      double bri {sensor.value};

      if (sensor.last() <= since || (dir < 0 && bri > 1) || (dir > 0 && bri < 99))
         return false;

      count++;
   }

   return count > 0;
}

//***************************************************************************
// Light Rule Check Dims
//   button still hold at the end of the range -> after a pause back in the other direction
//***************************************************************************

int HomeCtl::lightRuleCheckDims()
{
   uint64_t now {cTimeMs::Now()};

   for (auto& it : lightDims)
   {
      LightDim& dim {it.second};

      if (!dim.active)
         continue;

      if (!dim.endSeenAt && (now >= dim.endAt || lightRuleDimAtEnd(dim.targets, dim.dir, dim.startedAt / 1000)))
         dim.endSeenAt = now;

      if (!dim.endSeenAt || now < dim.endSeenAt + lightDimEndPause)
         continue;

      if (now - dim.holdSince > lightDimMaxTime * 1000ULL)
      {
         tell(eloAlways, "Light rule '%s' (dim): no release after %d s, stopped", it.first.c_str(), lightDimMaxTime);
         lightRuleDimStop(it.first.c_str(), dim.targets);
         continue;
      }

      dim.dir = -dim.dir;
      tell(eloDetail, "Light rule '%s' (dim): end reached, back %s", it.first.c_str(), dim.dir > 0 ? "up" : "down");
      lightRuleDimSend(dim.targets, dim.dir, dim.transitionTime, false);

      dim.startedAt = now;
      dim.endAt = now + dim.transitionTime * 100;
      dim.endSeenAt = 0;
   }

   return done;
}

int HomeCtl::lightRuleDimStop(const char* key, const std::vector<std::string>& targets)
{
   auto it {lightDims.find(key)};

   if (it == lightDims.end() || !it->second.active)
      return done;

   tell(eloDetail, "Light rule '%s' (dim): stop", key);

   for (const auto& t : targets)
   {
      std::string type;
      uint address {0};

      const ActorType* at {parseTarget(t, type, address) ? actorType(type) : nullptr};

      if (at && at->light)
         at->light->dim(type.c_str(), address, 0, na);
   }

   it->second.active = false;
   it->second.stoppedAt = time(0);

   return done;
}

//***************************************************************************
// Motion Present
//   the sensor ('DZS:0x23') still reports motion - not if it is silent for an hour
//   (a lost end of the motion would keep the lights on for ever)
//***************************************************************************

bool HomeCtl::lightMotionPresent(const std::string& sensor)
{
   std::string type;
   uint address {0};

   if (sensor.empty() || !parseTarget(sensor, type, address) || !sensors.count(type) || !sensors[type].count(address))
      return false;

   const SensorData& s {sensors[type][address]};

   return s.state && s.valid() && time(0) - s.last() < 3600;
}

//***************************************************************************
// Check the Off Timers (once per second)
//***************************************************************************

int HomeCtl::lightRuleCheckTimers()
{
   time_t now {time(0)};

   for (auto it = lightRuleTimers.begin(); it != lightRuleTimers.end(); )
   {
      LightRuleTimer& timer {it->second};

      // a target switched off by hand (seen 'on' before, the state follows the switching delayed) is dropped

      for (auto t = timer.switchedOn.begin(); t != timer.switchedOn.end(); )
      {
         if (lightTargetState(t->first))
            t->second = true;
         else if (t->second && !(lightCommands.count(t->first) && lightCommands[t->first].on))   // not while repeating 'on'
         {
            tell(eloDetail, "Light rule '%s': '%s' switched off meanwhile", it->first.c_str(), t->first.c_str());
            t = timer.switchedOn.erase(t);
            lightRuleTimersDirty = true;
            continue;
         }

         t++;
      }

      if (timer.switchedOn.empty())
      {
         it = lightRuleTimers.erase(it);      // nothing to switch off
         lightRuleTimersDirty = true;
         continue;
      }

      if (now >= timer.offAt && lightMotionPresent(timer.motionSensor))
      {
         timer.offAt = now + std::max(timer.delay, 10);     // the end of the motion restarts it anyway
         tell(eloDetail, "Light rule '%s': still motion, off at %s", it->first.c_str(), l2pTime(timer.offAt, "%H:%M:%S").c_str());
      }

      if (now >= timer.offAt)
      {
         tell(eloAlways, "Light rule '%s': off timer elapsed", it->first.c_str());

         for (const auto& t : timer.switchedOn)
            lightTargetSwitch(t.first, false, na, timer.transition);

         it = lightRuleTimers.erase(it);
         lightRuleTimersDirty = true;
         continue;
      }

      it++;
   }

   return done;
}

//***************************************************************************
// Store / Load the Off Timers
//   { "DZS:0x21#0": { "offAt": 1793599067, "transition": 8, "delay": 180,
//                     "motionSensor": "DZS:0x21", "switchedOn": { "DZL:0x03": true } } }
//***************************************************************************

int HomeCtl::lightRuleTimersStore()
{
   lightRuleTimersDirty = false;

   if (lightRuleTimers.empty())
   {
      if (fileExists(lightRuleTimersFile))
         unlink(lightRuleTimersFile);

      return done;
   }

   json_t* oTimers {json_object()};

   for (const auto& [key, timer] : lightRuleTimers)
   {
      json_t* oTimer {json_object()};
      json_t* oTargets {json_object()};

      for (const auto& [target, seen] : timer.switchedOn)
         json_object_set_new(oTargets, target.c_str(), json_boolean(seen));

      json_object_set_new(oTimer, "offAt", json_integer(timer.offAt));
      json_object_set_new(oTimer, "transition", json_integer(timer.transition));
      json_object_set_new(oTimer, "delay", json_integer(timer.delay));
      json_object_set_new(oTimer, "motionSensor", json_string(timer.motionSensor.c_str()));
      json_object_set_new(oTimer, "switchedOn", oTargets);
      json_object_set_new(oTimers, key.c_str(), oTimer);
   }

   char* p {json_dumps(oTimers, JSON_INDENT(2))};
   json_decref(oTimers);

   std::string tmp {std::string(lightRuleTimersFile) + ".tmp"};

   mkdir(lightRuleTimersDir, 0755);

   if (!p || storeToFile(tmp.c_str(), p, strlen(p)) != success || rename(tmp.c_str(), lightRuleTimersFile) != 0)
   {
      tell(eloAlways, "Error: Can't store the light rule timers to '%s'", lightRuleTimersFile);
      free(p);
      return fail;
   }

   free(p);

   return success;
}

int HomeCtl::lightRuleTimersLoad()
{
   if (!fileExists(lightRuleTimersFile))
      return done;

   json_error_t error;
   json_t* oTimers {json_load_file(lightRuleTimersFile, 0, &error)};

   if (!oTimers || !json_is_object(oTimers))
   {
      tell(eloAlways, "Error: Can't load the light rule timers from '%s' (%s)", lightRuleTimersFile, error.text);
      json_decref(oTimers);
      return fail;
   }

   const char* key {};
   json_t* oTimer {};

   json_object_foreach(oTimers, key, oTimer)
   {
      LightRuleTimer timer;
      json_t* oTargets {getObjectFromJson(oTimer, "switchedOn")};

      timer.offAt = getIntFromJson(oTimer, "offAt", 0);
      timer.transition = getIntFromJson(oTimer, "transition", na);
      timer.delay = getIntFromJson(oTimer, "delay", 0);
      timer.motionSensor = getStringFromJson(oTimer, "motionSensor", "");

      // 'seen on' anew - the states of the lights come with the init of deCONZ, before they are
      //  'off' and the targets would be dropped as switched off by hand; elapsed meanwhile:
      //  off shortly after the start (deCONZ ready)

      if (oTargets && json_is_object(oTargets))
      {
         const char* target {};
         const json_t* jSeen {};

         json_object_foreach(oTargets, target, jSeen)
            timer.switchedOn[target] = false;
      }

      timer.offAt = std::max(timer.offAt, time(0) + 15);

      if (timer.switchedOn.empty())
         continue;

      lightRuleTimers[key] = timer;
      tell(eloAlways, "Light rule '%s': off timer restored, off at %s", key, l2pTime(timer.offAt, "%H:%M:%S").c_str());
   }

   json_decref(oTimers);

   return done;
}
