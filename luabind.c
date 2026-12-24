//***************************************************************************
// Home Automation Control
// File luabind.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 2010 - 2026  Jörg Wendel
//***************************************************************************
//
// The LUA bindings (sol3) and the processing of the LUA scripts. The only file of the
// daemon which includes sol.hpp (large, needs a lot of memory and time to compile)
//***************************************************************************

#include <algorithm>

#include "daemon.h"

#ifndef __CPPCHECK__
#  include "lib/thirdparty/sol/sol.hpp"    // after daemon.h (lua.h of the Lua version first)
#else
   namespace sol { class state; }         // cppcheck can't preprocess sol3, see lib/lua.c
#endif

//***************************************************************************
// Init LUA
//   the bindings for the scripts: SensorData, watch(), every(), tell(), config[], sensors
//***************************************************************************

int HomeCtl::initLua()
{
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

   return success;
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

// is the last result of the script still up to date? (all sensors declared by watch() are valid)

bool HomeCtl::luaSourcesValid(const char* type, uint address)
{
   char key[100];
   snprintf(key, sizeof(key), "%s:0x%02x", type, address);

   const auto itDeps = luaDeps.find(key);

   if (itDeps == luaDeps.end() || itDeps->second.empty() || luaNoResult.count(key))
      return false;

   for (const auto& [wType, wAddr] : itDeps->second)
   {
      const auto itType = sensors.find(wType);

      if (itType == sensors.end() || !itType->second.count(wAddr))
         return false;

      if (wType != "CV")                                // CV: by its flag only, scripts may watch each other
         checkSensorTimeout(wType.c_str(), wAddr);

      if (!itType->second.at(wAddr).valid())
         return false;
   }

   return true;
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

      // CV without result (e.g. a source was invalid): try again, the source may be back with an unchanged value

      if (!update && type == "CV" && luaNoResult.count(key) && time(0) - luaLastRun[key] >= tmeSecondsPerMinute)
      {
         tell(eloLua, "LUA: '%s' had no result, trying again", key);
         update = true;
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
         luaNoResult.insert(key);
         free(key);
         continue;                   // not counted as a run, the next call tries again (first run collects the declarations)
      }

      luaLastRun[key] = time(0);
      luaNoResult.erase(key);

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
         luaNoResult.insert(key);
         free(key);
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
