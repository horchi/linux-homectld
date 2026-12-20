//***************************************************************************
// Automation Control
// File hass.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 04.11.2010 - 25.04.2020  Jörg Wendel
//***************************************************************************

#include <jansson.h>
#include <algorithm>

#include "lib/json.h"
#include "daemon.h"

//***************************************************************************
// Push Value to MQTT for Home Automation Systems
//***************************************************************************

int HomeCtl::mqttHaPublish(SensorData& sensor, bool forceConfig)
{
   haspPublishSensor(sensor);   // openHASP panel (independent of the home automation interface)

   if (mqttUrl.empty() || mqttHaInterfaceStyle == misNone)
      return done;

   if (mqttCheckConnection() != success)
      return fail;

   if (mqttHaInterfaceStyle == misSingleTopic)
   {
      if (!oHaJson)
         oHaJson = json_object();
   }
   else if (mqttHaInterfaceStyle == misGroupedTopic)
   {
      if (!groups[sensor.group].oHaJson)
         groups[sensor.group].oHaJson = json_object();
   }

   if (mqttHaInterfaceStyle == misSingleTopic || mqttHaInterfaceStyle == misGroupedTopic)
      jsonAddValue(mqttHaInterfaceStyle == misSingleTopic ? oHaJson : groups[sensor.group].oHaJson, sensor, forceConfig);
   else if (mqttHaInterfaceStyle == misMultiTopic)
      mqttHaPublishSensor(sensor, forceConfig);

   // write

   if (mqttHaInterfaceStyle == misSingleTopic)
   {
      mqttHaWrite(oHaJson, 0);
      json_decref(oHaJson);
      oHaJson = nullptr;
   }

   else if (mqttHaInterfaceStyle == misGroupedTopic)
   {
      tell(eloDebug2, "Debug: Writing MQTT for %zu groups", groups.size());

      for (const auto& it : groups)
      {
         if (it.second.oHaJson)
         {
            mqttHaWrite(it.second.oHaJson, it.first);
            json_decref(groups[it.first].oHaJson);
            groups[it.first].oHaJson = nullptr;
         }
      }
   }

   return done;
}

//***************************************************************************
// Push Value to MQTT for Home Automation Systems
//***************************************************************************

int HomeCtl::mqttHaPublishSensor(SensorData& sensor, bool forceConfig)
{
   if (sensor.type == "")
      return done;

   // publish actual value

   if (!mqttWriter->isConnected())
   {
      tell(eloAlways, "Aborting MQTT publish, not connected!");
      return fail;
   }

   // check if state topic already exists

   MemoryStruct message;
   std::string sName {sensor.name};
   IoType iot {isSingleLight(sensor.type) ? iotLight : iotSensor};

   sName = strReplace("ß", "ss", sName);
   sName = strReplace("ü", "ue", sName);
   sName = strReplace("ö", "oe", sName);
   sName = strReplace("ä", "ae", sName);
   sName = strReplace(" ", "_", sName);

   // mqttHaDataTopic like "XXX2mqtt/<TYPE>/<NAME>/state"

   std::string sDataTopic = mqttHaDataTopic;
   sDataTopic = strReplace("<NAME>", sName, sDataTopic);
   sDataTopic = strReplace("<TYPE>", iot == iotLight ? "light" : "sensor", sDataTopic);

   // mqttHaDataTopic like "XXX2mqtt/<TYPE>/<NAME>/state"

   if (mqttHaHaveConfigTopic && sensor.title.length())
   {
      // Interface description:
      //   https://www.home-assistant.io/docs/mqtt/discovery/

      bool exists = std::find(configTopicsFor.begin(), configTopicsFor.end(), sDataTopic) != configTopicsFor.end();

      if (forceConfig || !exists)
      {
         char* configTopic {};
         char* configJson {};

         // topic don't exists -> create sensor

         if (strcmp(sensor.unit.c_str(), "°") == 0)
            sensor.unit = "°C";
         else if (sensor.unit == "Heizungsstatus" ||
                  sensor.unit == "zst" ||
                  sensor.unit == "btn" ||
                  sensor.unit == "txt")
            sensor.unit = "";

         asprintf(&configTopic, "homeassistant/%s/%s/%s/config",
                  iot == iotLight ? "light" : "sensor", myTitle(), sName.c_str());

         tell(eloMqtt, "Info: Sensor '%s' not found at home assistants MQTT, "
              "sendig config message to '%s'", sName.c_str(), configTopic);

         if (iot == iotLight)
         {
            char* cmdTopic {};
            asprintf(&cmdTopic, INSTANCE "2mqtt/light/%s/set", sName.c_str());

            asprintf(&configJson, "{"
                     "\"state_topic\"         : \"%s\","
                     "\"command_topic\"       : \"%s\","
                     "\"name\"                : \"%s %s\","
                     "\"unique_id\"           : \"%s_" INSTANCE "2mqtt\","
                     "\"schema\"              : \"json\","
                     "\"brightness\"          : \"false\""
                     "}",
                     sDataTopic.c_str(), cmdTopic, myTitle(), sensor.title.c_str(), sName.c_str());

            hassCmdTopicMap[cmdTopic] = sensor.name;
            free(cmdTopic);
         }
         else
         {
            asprintf(&configJson, "{"
                     "\"state_topic\"         : \"%s\","
                     "\"unit_of_measurement\" : \"%s\","
                     "\"value_template\"      : \"{{ value_json.value }}\","
                     "\"name\"                : \"%s %s\","
                     "\"unique_id\"           : \"%s_" INSTANCE "2mqtt\""
                     "}",
                     sDataTopic.c_str(), sensor.unit.c_str(), sensor.title.c_str(), myTitle(), sName.c_str());
         }

         mqttWriter->writeRetained(configTopic, configJson);
         configTopicsFor.push_back(sDataTopic);

         free(configTopic);
         free(configJson);
      }
   }

   json_t* oValue = json_object();

   if (sensor.kind == "status")
   {
      json_object_set_new(oValue, "state", json_string(sensor.value ? "ON" :"OFF"));
      json_object_set_new(oValue, "brightness", json_integer(255));
   }
   else if (sensor.text.length())
      json_object_set_new(oValue, "value", json_string(sensor.text.c_str()));
   else if (sensor.kind == "value")
      json_object_set_new(oValue, "value", json_real(sensor.value));

   char* j = json_dumps(oValue, JSON_PRESERVE_ORDER); // |JSON_REAL_PRECISION(5));
   mqttWriter->writeRetained(sDataTopic.c_str(), j);
   free(j);
   json_decref(oValue);

   return success;
}

//***************************************************************************
// MQTT Write (to Home Automation Systems)
//***************************************************************************

int HomeCtl::mqttHaWrite(json_t* obj, uint groupid)
{
   std::string sDataTopic = mqttHaDataTopic;

   // check/prepare connection

   if (mqttCheckConnection() != success)
      return fail;

   char* message = json_dumps(obj, JSON_REAL_PRECISION(4));

   if (mqttHaInterfaceStyle == misGroupedTopic)
      sDataTopic = strReplace("<GROUP>", groups[groupid].name, sDataTopic);

   int status = mqttWriter->write(sDataTopic.c_str(), message);
   free(message);

   return status;
}

//***************************************************************************
// Perform MQTT Requests
//   - check 'mqttHassCommandReader' for commands of a home automation
//   - check 'mqttReader' for data from the W1 service and the arduino, etc ...
//      -> w1mqtt (W1 service) is running localy and provide data of the W1 sensors
//      -> the arduino provide the values of his analog inputs
//***************************************************************************

int HomeCtl::performMqttRequests()
{
   static time_t lastMqttRead {0};
   static time_t lastMqttRecover {0};

   if (mqttUrl.empty())
      return done;

   if (!lastMqttRead)
      lastMqttRead = time(0);

   mqttCheckConnection();
   p4Check();

   if (!mqttReader->isConnected())
      return done;

   MemoryStruct message;

   // tell(eloMqtt, "Try reading topic '%s'", mqttReader->getTopic());

   while (mqttReader->read(&message, 10) == success)
   {
      if (isEmpty(message.memory))
         continue;

      lastMqttRead = time(0);

      std::string tp = mqttReader->getLastReadTopic();
      tell(eloMqtt, "<- (%s) [%s] retained %d", tp.c_str(), message.memory, mqttReader->isRetained());

      if (strstr(tp.c_str(), "2mqtt/ping"))
         ;
      else if (p4Enabled && tp.rfind(p4Topic + "/", 0) == 0 && tp != p4Topic + "/sensor")
         dispatchP4Mqtt(tp.c_str(), message.memory);
      else if (homeMaticViaService() && tp.rfind(homeMaticTopic + "/", 0) == 0)
         dispatchHmMqtt(tp.c_str(), message.memory);
      else if (strstr(tp.c_str(), "2mqtt/w1"))
         dispatchW1Msg(message.memory);
      else if (strstr(tp.c_str(), "2mqtt/arduino/out"))
         dispatchArduinoMsg(message.memory);
      else if (strstr(tp.c_str(), "2mqtt/homematic/rpcresult"))
         dispatchHomematicRpcResult(message.memory);
      else if (strstr(tp.c_str(), "2mqtt/homematic/events"))
         dispatchHomematicEvents(message.memory);
      else if (strstr(tp.c_str(), "growatt/solar"))
         dispatchGrowattEvents(message.memory);
      else if (strstr(tp.c_str(), "rtl_433"))
         dispatchRtl433(message.memory);
      else if (strstr(tp.c_str(), "2mqtt/light/"))
      {
         json_t* jData = jsonLoad(message.memory);

         if (jData)
         {
            dispatchMqttHaCommandRequest(jData, tp.c_str());
            json_decref(jData);
         }
      }

      else if (strstr(tp.c_str(), "hasp/") && strstr(tp.c_str(), "/state/"))
         haspDispatchState(tp.c_str(), message.memory);
      else if (strstr(tp.c_str(), "hasp/") && strstr(tp.c_str(), "/LWT"))
         haspDispatchLwt(message.memory);          // online -> send the pages again
      else if (strstr(tp.c_str(), "2mqtt/command") || strstr(tp.c_str(), "2mqtt/nodered"))
      {
         json_t* jData = jsonLoad(message.memory);

         if (jData)
         {
            dispatchNodeRedCommands(tp.c_str(), jData);
            json_decref(jData);
         }
      }
      else if (tp.length() > 4 && tp.compare(tp.length()-4, 4, "/log") == 0)
         dispatchEspLog(tp.c_str(), message.memory);
      else
      {
         dispatchOther(tp.c_str(), message.memory);
      }
   }

   // last successful MQTT read at least in last 5 minutes?

   if (lastMqttRead < time(0)-300 && lastMqttRecover < time(0)-60)
   {
      lastMqttRecover = time(0);
      tell(eloAlways, "No update from MQTT since '%s', disconnect from MQTT to force recover", l2pTime(lastMqttRead).c_str());
      mqttDisconnect();
   }

   return success;
}

//***************************************************************************
// Check MQTT Disconnect
//***************************************************************************

int HomeCtl::mqttDisconnect()
{
   if (mqttReader) mqttReader->disconnect();
   if (mqttWriter) mqttWriter->disconnect();

   delete mqttReader; mqttReader = nullptr;
   delete mqttWriter; mqttWriter = nullptr;
   p4ConfigSent.clear();                    // (retained, but the service may be started with a new broker)

   tell(eloMqtt, "Disconnected from MQTT");

   return done;
}

//***************************************************************************
// Check MQTT Connection and Connect
//***************************************************************************

int HomeCtl::mqttCheckConnection()
{
   if (mqttUrl.empty())
      return done;

   if (!mqttReader)
      mqttReader = new Mqtt();

   if (!mqttWriter)
      mqttWriter = new Mqtt();

   if (mqttReader->isConnected() && mqttWriter->isConnected())
   {
      static time_t lastMqttPing {0};

      if (lastMqttPing < time(0)-30)
      {
         const char* mqttPingTopic {INSTANCE "2mqtt/ping"};
         lastMqttPing = time(0);
         mqttWriter->write(mqttPingTopic, "{\"ping\" : true, \"sender\" : \"" INSTANCE "\"}");
      }

      return success;
   }

   // retry connect all 20 seconds

   if (lastMqttConnectAt >= time(0) - 20)
      return fail;

   if (lastMqttConnectAt)
      tell(eloAlways, "Error: MQTT connection broken, trying reconnect");

   lastMqttConnectAt = time(0);

   // connect reader

   if (!mqttWriter->isConnected())
   {
      // #TODO - we need a connect timeout (for all mqtt->connect calls)!

      if (mqttWriter->connect(mqttUrl.c_str(), mqttUser.c_str(), mqttPassword.c_str()) != success)
      {
         tell(eloAlways, "Error: MQTT: Connecting publisher to '%s' failed", mqttUrl.c_str());
         return fail;
      }

      tell(eloMqtt, "MQTT: Connecting publisher to '%s' succeeded", mqttUrl.c_str());
   }

   // connect writer

   if (!mqttReader->isConnected())
   {
      if (mqttReader->connect(mqttUrl.c_str(), mqttUser.c_str(), mqttPassword.c_str()) != success)
      {
         tell(eloAlways, "Error: MQTT: Connecting subscriber to '%s' failed", mqttUrl.c_str());
         return fail;
      }

      tell(eloMqtt, "MQTT: Connecting subscriber to '%s' succeeded", mqttUrl.c_str());

      for (const auto& t : mqttSensorTopics)
      {
         mqttReader->subscribe(t.c_str());
         tell(eloMqtt, "MQTT: Connecting subscriber to '%s' - '%s' succeeded", mqttUrl.c_str(), t.c_str());
      }
   }

   return success;
}

//***************************************************************************
// Publish to Node-Red (on change)
//***************************************************************************

int HomeCtl::mqttNodeRedPublishSensor(SensorData& sensor)
{
   return mqttNodeRedPublishAction(sensor, sensor.value, true);
}

int HomeCtl::mqttNodeRedPublishAction(SensorData& sensor, double value, bool publishOnly, bool noStop)
{
   if (!mqttWriter || !mqttWriter->isConnected())
       return done;

   // blinds via the service hmmqtt (no CCU, no Node-RED)

   if (!publishOnly && sensor.type == "HMB" && homeMaticViaService())
      return homeMaticServiceAction(sensor, value, noStop);

   if (publishOnly)
   {
      // only changes: value, state or text differ from the last publish (this is called on
      //   every, possibly unchanged, update of the sensor)

      bool changed {!sensor.published || sensor.publishedValue != value
                    || sensor.publishedState != sensor.state || sensor.publishedText != sensor.text};

      if (!changed)
         return done;

      sensor.published = true;
      sensor.publishedValue = value;
      sensor.publishedState = sensor.state;
      sensor.publishedText = sensor.text;
   }

   json_t* oJson = json_object();
   char* key {};

   asprintf(&key, "%s:0x%02x", sensor.type.c_str(), sensor.address);
   json_object_set_new(oJson, "id", json_string(key));
   free(key);
   json_object_set_new(oJson, "type", json_string(sensor.type.c_str()));
   json_object_set_new(oJson, "name", json_string(sensor.title.c_str()));
   json_object_set_new(oJson, "unit", json_string(sensor.unit.c_str()));
   json_object_set_new(oJson, "state", json_string(sensor.state ? "on" : "off"));
   json_object_set_new(oJson, "value", json_real(value));

   if (!publishOnly)
   {
      // an action is to be triggered

      if (sensor.type == "HMB")
      {
         json_object_set_new(oJson, "action", json_string(sensor.working && !noStop ? "STOP" : "LEVEL"));
         json_object_set_new(oJson, "uuid", json_string(homeMaticUuids[sensor.address].c_str()));
      }
      else
         json_object_set_new(oJson, "action", json_string("ACTION"));
   }
   else
   {
      json_object_set_new(oJson, "action", json_string("CHANGE"));
   }

   char* message = json_dumps(oJson, JSON_REAL_PRECISION(4));
   json_decref(oJson);
   tell(eloNodeRed, "-> (node-red) (%s) [%s]", INSTANCE "2mqtt/changes", message);

   int status = mqttWriter->write(INSTANCE "2mqtt/changes", message);
   free(message);

   return status;
}

//***************************************************************************
// Json Add Value
//***************************************************************************

int HomeCtl::jsonAddValue(json_t* obj, SensorData& sensor, bool forceConfig)
{
   std::string sName = sensor.name;
   bool newGroup {false};
   json_t* oGroup {};
   json_t* oSensor = json_object();

   if (mqttHaInterfaceStyle == misSingleTopic)
   {
      oGroup = json_object_get(obj, groups[sensor.group].name.c_str());

      if (!oGroup)
      {
         oGroup = json_object();
         newGroup = true;
      }
   }

   sName = strReplace("ß", "ss", sName);
   sName = strReplace("ü", "ue", sName);
   sName = strReplace("ö", "oe", sName);
   sName = strReplace("ä", "ae", sName);

   // create json

   json_object_set_new(oSensor, "type", json_string(sensor.type.c_str()));
   json_object_set_new(oSensor, "address", json_integer(sensor.address));
   json_object_set_new(oSensor, "unit", json_string(sensor.unit.c_str()));
   json_object_set_new(oSensor, "title", json_string(sensor.title.c_str()));
   json_object_set_new(oSensor, "kind", json_string(sensor.kind.c_str()));

   if (sensor.kind == "status")
   {
      json_object_set_new(oSensor, "state", json_boolean(sensor.state));
      json_object_set_new(oSensor, "brightness", json_integer(sensor.value));
   }
   else if (sensor.text.length())
      json_object_set_new(oSensor, "text", json_string(sensor.text.c_str()));
   else if (sensor.kind == "value")
      json_object_set_new(oSensor, "value", json_real(sensor.value));

   char* key {};
   asprintf(&key, "%s:0x%02x", sensor.type.c_str(), sensor.address);
   const char* image = getTextImage(key, sensor.text.c_str());
   if (!isEmpty(image))
      json_object_set_new(oSensor, "image", json_string(image));
   free(key);

   if (mqttHaInterfaceStyle == misSingleTopic)
   {
      json_object_set_new(oGroup, sName.c_str(), oSensor);

      if (newGroup)
         json_object_set_new(obj, groups[sensor.group].name.c_str(), oGroup);
   }
   else    // misGroupedTopic
   {
      json_object_set_new(obj, sName.c_str(), oSensor);
   }

   return success;
}
