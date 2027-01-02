//***************************************************************************
// Home Automation Control
// File wsactions.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 16.04.2020 - Jörg Wendel
//***************************************************************************

#include <dirent.h>
#include <algorithm>
#include <cmath>

#include "lib/json.h"
#include "lib/systemdctl.h"

#include "daemon.h"

//***************************************************************************
// Dispatch Client Requests
//***************************************************************************

int HomeCtl::dispatchClientRequest()
{
   int status {fail};
   json_t* oData {};

   cMyMutexLock lock(&messagesInMutex);

   while (!messagesIn.empty())
   {
      // dispatch message like
      //   => { "event" : "toggleio", "object" : { "address" : "122", "type" : "GPIO" } }

      tell(eloWebSock, "<= '%s'", messagesIn.front().c_str());
      oData = jsonLoad(messagesIn.front().c_str());

      // get the request

      Event event {cWebService::toEvent(getStringFromJson(oData, "event", "<null>"))};
      long client {getLongFromJson(oData, "client")};
      json_t* oObject {json_object_get(oData, "object")};

      // rights ...

      if (checkRights(client, event, oObject))
      {
         // dispatch client request

         switch (event)
         {
            case evLogin:
            {
               status = performLogin(oObject);
               long loginClient {getLongFromJson(oObject, "client")};
               json_t* oJson {json_object()};
               pushOutMessage(oJson, "ready", loginClient);
               break;
            }
            case evLogout:              status = performLogout(oObject);                 break;
            case evInit:
            case evPageChange:          status = performPageChange(oObject, client);     break;
            case evData:                status = performData(client);                    break;
            case evGetToken:            status = performTokenRequest(oObject, client);   break;
            case evToggleIo:            status = performToggleIo(oObject, client);       break;
            case evToggleMode:          status = toggleOutputMode(oObject, client);      break;
            case evStoreConfig:         status = storeConfig(oObject, client);           break;
            case evSetup:               status = performConfigDetails(client);           break;
            case evSystem:              status = performSystem(oObject, client);         break;
            case evSyslog:              status = performSyslog(oObject, client);         break;
            case evAlerts:              status = performAlerts(oObject, client);         break;
            case evStoreAlerts:         status = storeAlerts(oObject, client);           break;

            case evStoreIoSetup:        status = storeIoSetup(oObject, client);          break;
            case evChartData:           status = performChartData(oObject, client);      break;
            case evUserDetails:         status = performUserDetails(client);             break;
            case evStoreUserConfig:     status = storeUserConfig(oObject, client);       break;
            case evChangePasswd:        status = performPasswChange(oObject, client);    break;
            case evGroups:              status = performGroups(client);                  break;
            case evGroupConfig:         status = storeGroups(oObject, client);           break;
            case evStoreDashboards:     status = storeDashboards(oObject, client);       break;

            case evCommand:             status = performCommand(oObject, client);        break;
            case evForceRefresh:        status = performForceRefresh(oObject, client);   break;
            case evChartbookmarks:      status = performChartbookmarks(client);          break;
            case evImageConfig:         status = performImageConfig(oObject, client);    break;
            case evSchema:              status = performSchema(oObject, client);         break;
            case evStoreSchema:         status = storeSchema(oObject, client);           break;
            case evStoreChartbookmarks: status = storeChartbookmarks(oObject, client);   break;
            case evStoreSensorSetup:    status = storeSensorSetup(oObject, client);      break;
            case evLmcAction:           status = performLmcAction(oObject, client);      break;
            case evGpioData:            status = performGpioData(oObject, client);       break;
            case evCheckLuaScript:      status = checkLuaScript(oObject, client);        break;
            case evGpsLive:             status = gpsLive(oObject, client);               break;
            case evGpsTour:             status = performGpsTour(oObject, client);        break;
            case evActivities:          status = performActivities(oObject, client);     break;
            case evHaspPages:           status = performHaspPages(oObject, client);      break;
            case evHomeMatic:           status = performHomeMatic(oObject, client);      break;
            case evStoreHaspPages:      status = storeHaspPages(oObject, client);        break;
            case evStoreHtmlWidgets:    status = storeHtmlWidgets(oObject, client);      break;
            case evMqttConverters:      status = performMqttConverters(oObject, client); break;
            case evZigbee:              status = performZigbee(oObject, client);         break;
            case evDnsmasq:             status = performDnsmasq(oObject, client);        break;
            case evP4Menu:              status = performP4Menu(oObject, client);         break;
            case evP4Cmd:               status = performP4Cmd(oObject, client);          break;
            case evP4Raw:               status = performP4Raw(oObject, client);          break;
            case evP4Errors:            status = performP4Errors(oObject, client);       break;
            case evP4Pellets:           status = performP4Pellets(oObject, client);      break;
            case evP4PelletsAdd:        status = performP4PelletsAdd(oObject, client);   break;
            case evVdrWakeup:           status = performVdrWakeup(oObject, client);      break;
            case evShortcuts:           status = performShortcuts(oObject, client);      break;
            default:
            {
               if (dispatchSpecialRequest(event,oObject, client) == ignore)
                  tell(eloAlways, "Error: Received unexpected client request '%s' at [%s]",
                       cWebService::toName(event), messagesIn.front().c_str());
            }
         }
      }
      else
      {
         if (client == na)
            tell(eloAlways, "Insufficient rights to '%s', missing login", getStringFromJson(oData, "event", "<null>"));
         else
            tell(eloAlways, "Insufficient rights to '%s' for user '%s'", getStringFromJson(oData, "event", "<null>"), wsClients[(void*)client].user.c_str());
         // replyResult(fail, "Insufficient rights", client);
      }

      json_decref(oData);      // free the json object
      messagesIn.pop();
   }

   return status;
}

bool HomeCtl::checkRights(long client, Event event, json_t* oObject)
{
   uint rights {urNone};
   auto it {wsClients.find((void*)client)};

   if (it != wsClients.end())
      rights = wsClients[(void*)client].rights;

   switch (event)
   {
      case evLogin:               return true;
      case evLogout:              return true;
      case evGetToken:            return true;
      case evData:                return rights & urView;
      case evInit:                return rights & urView;
      case evPageChange:          return rights & urView;
      case evToggleMode:          return rights & urFullControl;
      case evStoreConfig:         return rights & urSettings;
      case evSetup:               return rights & urView;
      case evStoreIoSetup:        return rights & urSettings;
      case evGroupConfig:         return rights & urSettings;
      case evChartData:           return rights & urView;
      case evStoreUserConfig:     return rights & urAdmin;
      case evUserDetails:         return rights & urAdmin;
      case evChangePasswd:        return true;   // check will done in performPasswChange()
      case evCommand:
      {
         std::string what {getStringFromJson(oObject, "what", "")};
         return what == "sensorjson" || what == "nextactions" ? rights & urView : rights & urFullControl;
      }
      case evSyslog:              return rights & urAdmin;
      case evSystem:              return rights & urView;
      case evForceRefresh:        return rights & urView;

      case evChartbookmarks:      return rights & urView;
      case evStoreChartbookmarks: return rights & urSettings;
      case evAlerts:              return rights & urSettings;
      case evStoreAlerts:         return rights & urSettings;
      case evStoreDashboards:     return rights & urFullControl;
      case evHaspPages:           return rights & urSettings;
      case evHomeMatic:           return rights & urSettings;
      case evStoreHaspPages:      return rights & urFullControl;
      case evStoreHtmlWidgets:    return rights & urAdmin;     // the snippets run in the WEBIF of all users
      case evMqttConverters:      return rights & urAdmin;     // the scripts run as root
      case evZigbee:              return rights & urAdmin;     // pairing / removing of the deCONZ devices
      case evDnsmasq:             return rights & urAdmin;     // the devices of the DHCP server
      case evP4Menu:              return rights & urView;      // the service menu of the S 3200
      case evP4Pellets:           return rights & urControl;   // the pellet deliveries of the S 3200 (like the p4d)
      case evP4PelletsAdd:        return rights & urFullControl;
      case evVdrWakeup:           return rights & urControl;
      case evShortcuts:           return rights & urControl;   // the own list only
      case evP4Errors:            return rights & urView;      // the error list of the S 3200
      case evP4Raw:               return rights & urView;      // a command as JSON to the service p4mqttd, writing is checked in performP4Raw()
      case evP4Cmd:               return rights & urSettings;  // writes to the heating control (parameters, time programs), reads the menu again
      case evGroups:              return rights & urSettings;
      case evImageConfig:         return rights & urSettings;

      case evSchema:              return rights & urView;
      case evStoreSensorSetup:    return rights & urSettings;
      case evStoreSchema:         return rights & urSettings;
      case evLmcAction:           return rights & urControl;
      case evGpioData:            return rights & urView;
      case evCheckLuaScript:      return rights & urSettings;
      case evGpsLive:             return rights & urView;
      case evGpsTour:             return rights & urView;   // modifying actions are checked in performGpsTour()
      case evActivities:          return rights & urView;   // modifying actions are checked in performActivities()

      default: break;
   }

   if (onCheckRights(client, event, rights))
      return true;

   if (event == evToggleIo && rights & urControl)
   {
      const char* type {getStringFromJson(oObject, "type")};
      int addr {getIntFromJson(oObject, "address")};

      tell(eloDebug, "Debug: Check evToggleIo rights for '%s:0x%x'", type, addr);

      tableValueFacts->clear();
      tableValueFacts->setValue("ADDRESS", addr);
      tableValueFacts->setValue("TYPE", type);

      if (tableValueFacts->find())
      {
         tableValueFacts->reset();
         return rights & tableValueFacts->getIntValue("RIGHTS");
      }
   }

   return false;
}

//***************************************************************************
// Reply Result
//***************************************************************************

int HomeCtl::replyResult(int status, long client, const char* format, ...)
{
   if (!client)
      return status;

   char* message {};
   va_list ap;

   va_start(ap, format);
   vasprintf(&message, format, ap);
   va_end(ap);

   if (status != success)
      tell(eloAlways, "Error: Requested web action failed with '%s' (%d)", message, status);

   json_t* oJson {json_object()};
   json_object_set_new(oJson, "status", json_integer(status));
   json_object_set_new(oJson, "message", json_string(message));
   pushOutMessage(oJson, "result", client);

   free(message);

   return status;
}

//***************************************************************************
// Perform WS Client Login / Logout
//***************************************************************************

int HomeCtl::performLogin(json_t* oObject)
{
   long client = getLongFromJson(oObject, "client");
   const char* user = getStringFromJson(oObject, "user", "");
   const char* token = getStringFromJson(oObject, "token", "");
   const char* page = getStringFromJson(oObject, "page", "");

   tableUsers->clear();
   tableUsers->setValue("USER", user);

   wsClients[(void*)client].user = user;
   wsClients[(void*)client].page = page;

   tell(eloDebugWebSock, "Now %zu clients in list", wsClients.size());

   bool userExist {(bool)tableUsers->find()};

   if (userExist && tableUsers->hasValue("TOKEN", token))
   {
      wsClients[(void*)client].type = ctWithLogin;
      wsClients[(void*)client].rights = tableUsers->getIntValue("RIGHTS");
      cWebSock::setProxyToken(token, wsClients[(void*)client].rights & urControl);   // VDR remote (vdrproxy.c)
   }
   else
   {
      wsClients[(void*)client].type = ctActive;
      wsClients[(void*)client].rights = 0;  // allow view without login

      if (!userExist)
         tell(eloAlways, "Warning: Unknown user '%s' connected!", user);
      else
         tell(eloAlways, "Warning: Token mismatch for user '%s' at login!", user);

      json_t* oJson {json_object()};
      json_object_set_new(oJson, "user", json_string(user));
      json_object_set_new(oJson, "state", json_string("reject"));
      json_object_set_new(oJson, "value", json_string(""));
      return pushOutMessage(oJson, "token", client);
   }

   tell(eloWebSock, "Login of client 0x%x; user '%s'; type is %d; page %s", (unsigned int)client, user,
        wsClients[(void*)client].type, wsClients[(void*)client].page.c_str());
   webSock->setClientType((lws*)client, wsClients[(void*)client].type);

   //

   json_t* oJson {json_object()};
   config2Json(oJson);
   pushOutMessage(oJson, "config", client);

   oJson = json_object();
   environment2Json(oJson);
   pushOutMessage(oJson, "environment", client);

   oJson = json_object();
   widgetTypes2Json(oJson);
   pushOutMessage(oJson, "widgettypes", client);

   oJson = json_object();
   daemonState2Json(oJson);
   pushOutMessage(oJson, "daemonstate", client);

   oJson = json_array();
   valueTypes2Json(oJson);
   pushOutMessage(oJson, "valuetypes", client);

   oJson = json_object();
   valueFacts2Json(oJson, false);
   pushOutMessage(oJson, "valuefacts", client);

   oJson = json_object();
   dashboards2Json(oJson, client);
   pushOutMessage(oJson, "dashboards", client);

   oJson = json_object();
   htmlWidgets2Json(oJson);
   pushOutMessage(oJson, "htmlwidgets", client);

   oJson = json_array();
   images2Json(oJson);
   pushOutMessage(oJson, "images", client);

   oJson = json_array();
   groups2Json(oJson);
   pushOutMessage(oJson, "grouplist", client);

   oJson = json_array();
   commands2Json(oJson);
   pushOutMessage(oJson, "commands", client);

   oJson = json_array();
   syslogs2Json(oJson);
   pushOutMessage(oJson, "syslogs", client);

   lmcUpdates(client);

   performData(client, "init");

   return done;
}

//***************************************************************************
// Perform Data
//***************************************************************************

int HomeCtl::performData(long client, const char* event)
{
   for (const auto& sj : jsonSensorList)
      json_decref(sj.second);

   jsonSensorList.clear();

   for (const auto& typeSensorsIt : sensors)
   {
      for (const auto& sensorIt : typeSensorsIt.second)
      {
         const SensorData* sensor = &sensorIt.second;

         if (!sensor->type.length())
            continue;

         json_t* ojData {json_object()};
         char* key {};
         asprintf(&key, "%s:0x%02x", sensor->type.c_str(), sensor->address);
         jsonSensorList[key] = ojData;

         sensor2Json(ojData, sensor->type.c_str(), sensor->address);

         if (sensor->kind == "status")
         {
            json_object_set_new(ojData, "value", json_integer(sensor->state));
            json_object_set_new(ojData, "score", json_integer(sensor->value));
            json_object_set_new(ojData, "hue", json_integer(sensor->hue));
            json_object_set_new(ojData, "sat", json_integer(sensor->sat));
         }
         else if (sensor->kind == "value")
            json_object_set_new(ojData, "value", json_real(sensor->value));
         else if (!sensor->kind.length())
            tell(eloAlways, "Info: Missing 'kind' property for sensor '%s'", key);

         // send text/image if set, independent of 'kind'

         if (!sensor->color.empty())
            json_object_set_new(ojData, "color", json_string(sensor->color.c_str()));

         if (sensor->image != "")
            json_object_set_new(ojData, "image", json_string(sensor->image.c_str()));

         if (sensor->text != "")
         {
            json_object_set_new(ojData, "text", json_string(sensor->text.c_str()));
            const char* txtImage = getTextImage(key, sensor->text.c_str());

            if (sensor->image == "" && txtImage)
               json_object_set_new(ojData, "image", json_string(txtImage));
         }

         if (sensor->battery != na)
            json_object_set_new(ojData, "battery", json_integer(sensor->battery));

         if (sensor->disabled)
            json_object_set_new(ojData, "disabled", json_boolean(true));

         if (sensor->type ==  "GPIO" && sensor->fct == "out")    // special properties for 'out'
         {
            pin2Json(ojData, sensor->type.c_str(), sensor->address);
            // json_object_set_new(ojData, "mode", json_string(sensor->mode == omManual ? "manual" : "auto"));
            // json_object_set_new(ojData, "options", json_integer(sensor->opt));
         }

         free(key);
      }
   }

   pushDataUpdate(event ? event : "update", client);

   return done;
}

//***************************************************************************
// Perform Page Change
//***************************************************************************

int HomeCtl::performPageChange(json_t* oObject, long client)
{
   std::string page = getStringFromJson(oObject, "page", "");

   wsClients[(void*)client].page = page;

   if (page == "list")
   {
      json_t* oJson {json_object()};
      daemonState2Json(oJson);
      pushOutMessage(oJson, "daemonstate", client);
   }

   return done;
}

int HomeCtl::performLogout(json_t* oObject)
{
   long client = getLongFromJson(oObject, "client");
   tell(eloDebugWebSock, "Logout of client 0x%x", (unsigned int)client);
   wsClients.erase((void*)client);
   return done;
}

//***************************************************************************
// Perform WS Token Request
//***************************************************************************

int HomeCtl::performTokenRequest(json_t* oObject, long client)
{
   json_t* oJson {json_object()};
   const char* user = getStringFromJson(oObject, "user", "");
   const char* passwd  = getStringFromJson(oObject, "password", "");

   tell(eloWebSock, "Token request of client 0x%x for user '%s'", (unsigned int)client, user);

   tableUsers->clear();
   tableUsers->setValue("USER", user);

   if (tableUsers->find())
   {
      if (tableUsers->hasValue("PASSWD", passwd))
      {
         tell(eloWebSock, "Token request for user '%s' succeeded", user);
         json_object_set_new(oJson, "user", json_string(user));
         json_object_set_new(oJson, "rights", json_integer(tableUsers->getIntValue("RIGHTS")));
         json_object_set_new(oJson, "state", json_string("confirm"));
         json_object_set_new(oJson, "value", json_string(tableUsers->getStrValue("TOKEN")));
         pushOutMessage(oJson, "token", client);
      }
      else
      {
         tell(eloAlways, "Warning: Token request for user '%s' failed, wrong password", user);
         json_object_set_new(oJson, "user", json_string(user));
         json_object_set_new(oJson, "rights", json_integer(0));
         json_object_set_new(oJson, "state", json_string("reject"));
         json_object_set_new(oJson, "value", json_string(""));
         pushOutMessage(oJson, "token", client);
      }
   }
   else
   {
      tell(eloAlways, "Warning: Token request for user '%s' failed, unknown user", user);
      json_object_set_new(oJson, "user", json_string(user));
      json_object_set_new(oJson, "rights", json_integer(0));
      json_object_set_new(oJson, "state", json_string("reject"));
      json_object_set_new(oJson, "value", json_string(""));
      pushOutMessage(oJson, "token", client);
   }

   tableUsers->reset();

   return done;
}

//***************************************************************************
// Perform Toggle IO
//    {"action": "toggle", "value": -1, "address": 0, "type": "MCPO27"}
//***************************************************************************

int HomeCtl::performToggleIo(json_t* oObject, long client)
{
   int addr {getIntFromJson(oObject, "address")};
   const char* type {getStringFromJson(oObject, "type")};
   std::string action {getStringFromJson(oObject, "action", "")};

   const char* topic {lookupCommandTopic(type, addr)};

   if (!isEmpty(topic))
   {
      if (getStringFromJson(oObject, "value"))
         return switchCommand(type, addr, action, topic, getStringFromJson(oObject, "value"));

      bool state {!sensors[type][addr].state};
      return switchCommand(type, addr, action, topic, state ? "1" : "0");
   }

   // selection of a 'Choice' widget of a script sensor

   if (action == "switch" && strcmp(type, "SC") == 0 && getStringFromJson(oObject, "value"))
      return callScript(addr, "switch", getStringFromJson(oObject, "value"));

   if (action == "toggle" || action == "switch")
      return toggleIo(addr, type);

   if (action == "dim")
   {
      int value {getIntFromJson(oObject, "value")};
      return toggleIo(addr, type, true, value);
   }

   if (action == "color")
   {
      int hue {getIntFromJson(oObject, "hue")};
      int sat {getIntFromJson(oObject, "saturation")};
      int bri {getIntFromJson(oObject, "bri", na)};      // missing -> brightness unchanged
      tell(eloAlways, "Changing color of %s:0x%02x to %d", type, addr, hue);
      return toggleColor(addr, type, hue, sat, bri);
   }

   if (action == "ct")       // white mode of a color light (color temperature [mired])
   {
      int ct {getIntFromJson(oObject, "ct")};
      int bri {getIntFromJson(oObject, "bri", na)};
      tell(eloAlways, "Changing color temperature of %s:0x%02x to %d mired", type, addr, ct);
      return toggleColorTemperature(addr, type, ct, bri);
   }

   return done;
}

//***************************************************************************
// Alert Test Mail
//***************************************************************************

int HomeCtl::performAlertTestMail(int id, long client)
{
   tell(eloDetail, "Test mail for alert (%d) requested", id);

   if (mailScript.empty())
      return replyResult(fail, client, "missing mail script");

   if (!fileExists(mailScript.c_str()))
      return replyResult(fail, client, "mail script not found");

   if (!selectMaxTime->find())
      tell(eloAlways, "Warning: Got no result by 'select max(time) from samples'");

   time_t last {tableSamples->getTimeValue("TIME")};
   selectMaxTime->freeResult();

   tableSensorAlert->clear();
   tableSensorAlert->setValue("ID", id);

   if (!tableSensorAlert->find())
      return replyResult(fail, client, "requested alert ID not found");

   alertMailBody = "";
   alertMailSubject = "";

   if (!performAlertCheck(tableSensorAlert->getRow(), last, 0, yes/*force*/))
      return replyResult(fail, client, "send failed");

   tableSensorAlert->reset();

   return replyResult(success, client, "mail sended");
}

//***************************************************************************
// Perform WS Sensor Alert Request
//***************************************************************************

int HomeCtl::performAlerts(json_t* oObject, long client)
{
   json_t* oArray {json_array()};

   tableSensorAlert->clear();

   for (bool f = selectAllSensorAlerts->find(); f; f = selectAllSensorAlerts->fetch())
   {
      json_t* oData {json_object()};
      json_array_append_new(oArray, oData);

      json_object_set_new(oData, "id", json_integer(tableSensorAlert->getIntValue("ID")));
      json_object_set_new(oData, "kind", json_string(tableSensorAlert->getStrValue("ID")));
      json_object_set_new(oData, "subid", json_integer(tableSensorAlert->getIntValue("SUBID")));
      json_object_set_new(oData, "lgop", json_integer(tableSensorAlert->getIntValue("LGOP")));
      json_object_set_new(oData, "type", json_string(tableSensorAlert->getStrValue("TYPE")));
      json_object_set_new(oData, "address", json_integer(tableSensorAlert->getIntValue("ADDRESS")));
      json_object_set_new(oData, "state", json_string(tableSensorAlert->getStrValue("STATE")));
      json_object_set_new(oData, "min", json_integer(tableSensorAlert->getIntValue("MIN")));
      json_object_set_new(oData, "max", json_integer(tableSensorAlert->getIntValue("MAX")));
      json_object_set_new(oData, "rangem", json_integer(tableSensorAlert->getIntValue("RANGEM")));
      json_object_set_new(oData, "delta", json_integer(tableSensorAlert->getIntValue("DELTA")));
      json_object_set_new(oData, "maddress", json_string(tableSensorAlert->getStrValue("MADDRESS")));
      json_object_set_new(oData, "msubject", json_string(tableSensorAlert->getStrValue("MSUBJECT")));
      json_object_set_new(oData, "mbody", json_string(tableSensorAlert->getStrValue("MBODY")));
      json_object_set_new(oData, "maxrepeat", json_integer(tableSensorAlert->getIntValue("MAXREPEAT")));

      //json_object_set_new(oData, "lastalert", json_integer(0));
   }

   selectAllSensorAlerts->freeResult();
   pushOutMessage(oArray, "alerts", client);

   // the attention of the setup may have changed (alerts with an unknown sensor, tab 'Setup' of the WEBIF)

   json_t* oState {json_object()};
   daemonState2Json(oState);
   pushOutMessage(oState, "daemonstate", client);

   return done;
}

//***************************************************************************
// Store Sensor Alerts
//***************************************************************************

int HomeCtl::storeAlerts(json_t* oObject, long client)
{
   const char* action {getStringFromJson(oObject, "action", "")};

   if (strcmp(action, "delete") == 0)
   {
      int alertid = getIntFromJson(oObject, "alertid", na);

      tableSensorAlert->deleteWhere("id = %d", alertid);

      performAlerts(0, client);
      replyResult(success, client, "Sensor Alert gelöscht");
   }

   else if (strcmp(action, "store") == 0)
   {
      const json_t* array {json_object_get(oObject, "alerts")};
      size_t index {0};
      json_t* jObj {};

      json_array_foreach(array, index, jObj)
      {
         int id = getIntFromJson(jObj, "id", na);
         tell(eloAlways, "Store alert %d", id);
         tableSensorAlert->clear();

         if (id != na)
         {
            tableSensorAlert->setValue("ID", id);

            if (!tableSensorAlert->find())
            {
               tell(eloAlways, "Warning: Alert id %d not found, aborting", id);
               continue;
            }
         }

         tableSensorAlert->clearChanged();
         tableSensorAlert->setValue("STATE", getStringFromJson(jObj, "state"));
         tableSensorAlert->setValue("MAXREPEAT", getIntFromJson(jObj, "maxrepeat"));

         tableSensorAlert->setValue("ADDRESS", getIntFromJson(jObj, "address"));
         tableSensorAlert->setValue("TYPE", getStringFromJson(jObj, "type"));
         tableSensorAlert->setValue("MIN", getIntFromJson(jObj, "min"));
         tableSensorAlert->setValue("MAX", getIntFromJson(jObj, "max"));
         tableSensorAlert->setValue("DELTA", getIntFromJson(jObj, "delta"));
         tableSensorAlert->setValue("RANGEM", getIntFromJson(jObj, "rangem"));
         tableSensorAlert->setValue("MADDRESS", getStringFromJson(jObj, "maddress"));
         tableSensorAlert->setValue("MSUBJECT", getStringFromJson(jObj, "msubject"));
         tableSensorAlert->setValue("MBODY", getStringFromJson(jObj, "mbody"));
         tableSensorAlert->setValue("KIND", "M");

         if (id == na)
            tableSensorAlert->insert();
         else if (tableSensorAlert->getChanges())
            tableSensorAlert->update();
      }

      performAlerts(0, client);
      replyResult(success, client, "Konfiguration gespeichert");
   }

   return success;
}

//***************************************************************************
// Service Default File (/etc/default/<service>, "" if the unit has none)
//***************************************************************************

static std::string serviceDefaultFile(const char* service)
{
   if (isEmpty(service) || strchr(service, '/') || strstr(service, ".."))
      return "";

   std::string name {service};

   if (name.ends_with(".service"))
      name.erase(name.size() - strlen(".service"));

   std::string path {"/etc/default/" + name};

   return fileExists(path.c_str()) ? path : "";
}

//***************************************************************************
// Perform System Data
//***************************************************************************

int HomeCtl::performSystem(json_t* oObject, long client)
{
   myString action {getStringFromJson(oObject, "action", "")};

   if (action == "database")
      return performDatabaseStatistic(oObject, client);

   if (action == "timezones-update")
   {
      if (!(wsClients[(void*)client].rights & urAdmin))
         return replyResult(fail, client, "Insufficient rights to update the time zones");

      return zoneUpdateFile(client);
   }

   if (action == "wifis")
      return performWifi(oObject, client);

   if (action.starts_with("wifi-"))
   {
      if (wsClients[(void*)client].rights & urAdmin)
         return performWifiCommand(oObject, client);

      return replyResult(fail, client, "Insufficient rights for network action");
   }

   if (action.starts_with("sys-service-"))
   {
      if (!(wsClients[(void*)client].rights & urAdmin))
         return replyResult(fail, client, "Insufficient rights for system service action");

      const char* service = getStringFromJson(oObject, "service");
      SysCtl ctl;

      std::vector<std::string> tuples;
      split(action, '-', &tuples);

      if (tuples.size() != 3)
         return replyResult(fail, client, "Unexpected action");

      if (ctl.unitAction(tuples[2].c_str(), service) == success)
         replyResult(success, client, "success");
      else
         replyResult(fail, client, "failed");

      sleep(1);
      json_t* oJson {json_array()};
      systemServices2Json(oJson);
      return pushOutMessage(oJson, "system-services", client);
   }

   if (action == "system-services")
   {
      json_t* oJson {json_array()};
      systemServices2Json(oJson);
      return pushOutMessage(oJson, "system-services", client);
   }

   if (action == "sys-default-read" || action == "sys-default-write")
   {
      if (!(wsClients[(void*)client].rights & urAdmin))
         return replyResult(fail, client, "Insufficient rights for system service action");

      const char* service {getStringFromJson(oObject, "service")};
      std::string path {serviceDefaultFile(service)};

      if (path.empty())
         return replyResult(fail, client, "Service has no /etc/default file");

      if (action == "sys-default-write")
      {
         const char* content {getStringFromJson(oObject, "content", "")};

         if (storeToFile(path.c_str(), content) != success)
            return replyResult(fail, client, "Writing '%s' failed", path.c_str());

         return replyResult(success, client, "%s", path.c_str());
      }

      MemoryStruct data;

      if (loadFromFile(path.c_str(), &data) != success)
         return replyResult(fail, client, "Reading '%s' failed", path.c_str());

      json_t* oContent {json_stringn(data.memory, data.size)};

      if (!oContent)
         return replyResult(fail, client, "'%s' is not valid UTF-8, can't be edited here", path.c_str());

      json_t* oJson {json_object()};
      json_object_set_new(oJson, "service", json_string(service));
      json_object_set_new(oJson, "path", json_string(path.c_str()));
      json_object_set_new(oJson, "content", oContent);

      return pushOutMessage(oJson, "system-default", client);
   }

   return replyResult(fail, client, "Unexpected action");
}

//***************************************************************************
// Perform Wifi
//***************************************************************************

int HomeCtl::performWifi(json_t* oObject, long client)
{
   std::string result {executeCommand("nmcli.asjson.sh wifi-con")};
   json_t* oConnections {jsonLoad(result.c_str())};

   result = executeCommand("nmcli.asjson.sh wifi-list");
   json_t* oWifis {jsonLoad(result.c_str())};

   if (!oWifis)
      return replyResult(fail, client, "Error: Got invalid JSON from script 'nmcli.asjson.sh wifi-list'");

   result = executeCommand("nmcli.asjson.sh wifi-dev");
   json_t* oDevices {jsonLoad(result.c_str())};

   json_t* oWifi {json_object()};

   json_object_set_new(oWifi, "reachable", oWifis);

   if (oConnections)
      json_object_set_new(oWifi, "known", oConnections);

   if (oDevices)
      json_object_set_new(oWifi, "devices", oDevices);

   return pushOutMessage(oWifi, "wifis", client);
}

//***************************************************************************
// Perform Wifi Command
//***************************************************************************

int HomeCtl::performWifiCommand(json_t* oObject, long client)
{
   std::string action {getStringFromJson(oObject, "action", "")};
   const char* ssid {getStringFromJson(oObject, "ssid")};

   if (action == "wifi-disconnect")
   {
      tell(eloDetail, "Detail: Calling 'nmcli connection down '%s''", ssid);

      std::string result;

      if (disconnectWifi(ssid, result) != success)
         tell(eloAlways, "Info: Wifi disconnect failed with '%s'", result.c_str());
      else
         tell(eloAlways, "Info: Wifi disconnect succeeded with '%s'", result.c_str());

      performWifi(oObject, client);

      return replyResult(done, client, "%s", result.c_str());
   }

   if (action == "wifi-forget")
   {
      std::string result;
      const char* uuid {getStringFromJson(oObject, "uuid", "")};

      if (forgetWifi(uuid, ssid, result) != success)
         tell(eloAlways, "Info: Wifi forget of '%s' (%s) failed with '%s'", ssid, uuid, result.c_str());
      else
         tell(eloAlways, "Info: Wifi forget of '%s' (%s) succeeded with '%s'", ssid, uuid, result.c_str());

      performWifi(oObject, client);

      return replyResult(done, client, "%s", result.c_str());
   }

   if (action == "wifi-connect")
   {
      std::string result;
      const char* pwd {getStringFromJson(oObject, "password")};

      if (connectWifi(ssid, result, pwd) != success)
         tell(eloAlways, "Info: Wifi connect failed with '%s'", result.c_str());
      else
         tell(eloAlways, "Info: Wifi connect succeeded with '%s'", result.c_str());

      performWifi(oObject, client);

      return replyResult(done, client, "%s", result.c_str());

      // if (!isEmpty(pwd))
      // {
      //    result = executeCommand("nmcli device wifi connect '%s' password '%s'", ssid, pwd);
      //    tell(eloAlways, "Info: Connect result was [%s]", result.c_str());
      // }
      // else
      // {
      //    result = executeCommand("nmcli connection up '%s'", ssid);
      //    tell(eloAlways, "Info: Connect result was [%s]", result.c_str());
      // }
   }

   return done;
}

//***************************************************************************
// Perform Database Statistic
//***************************************************************************

int HomeCtl::performDatabaseStatistic(json_t* oObject, long client)
{
   tableTableStatistics->clear();
   tableTableStatistics->setValue("SCHEMA", connection->getName());

   json_t* jObject {json_object()};
   json_t* jArray {json_array()};
   json_object_set_new(jObject, "tables", jArray);

   for (bool f = selectTableStatistic->find(); f; f = selectTableStatistic->fetch())
   {
      json_t* jItem {json_object()};
      json_array_append_new(jArray, jItem);

      json_object_set_new(jItem, "name", json_string(tableTableStatistics->getStrValue("NAME")));
      json_object_set_new(jItem, "tblsize", json_string(bytesPretty(tableTableStatistics->getBigintValue("DATASZ"), 2)));
      json_object_set_new(jItem, "idxsize", json_string(bytesPretty(tableTableStatistics->getBigintValue("INDEXSZ"), 2)));
      json_object_set_new(jItem, "rows", json_integer(tableTableStatistics->getBigintValue("ROWS")));
      json_object_set_new(jItem, "tblbytes", json_integer(tableTableStatistics->getBigintValue("DATASZ")));     // for bars and sums of the WEBIF
      json_object_set_new(jItem, "idxbytes", json_integer(tableTableStatistics->getBigintValue("INDEXSZ")));
   }

   selectTableStatistic->freeResult();

   FsStat stat;

   jArray = json_array();
   json_object_set_new(jObject, "filesystems", jArray);

   if (fsStat("/", &stat) == success)
   {
      json_t* jItem {json_object()};
      json_array_append_new(jArray, jItem);

      json_object_set_new(jItem, "name", json_string("/"));
      json_object_set_new(jItem, "total", json_string(bytesPretty(stat.total, 2)));
      json_object_set_new(jItem, "available", json_string(bytesPretty(stat.available, 2)));
      json_object_set_new(jItem, "totalbytes", json_integer((json_int_t)stat.total));
      json_object_set_new(jItem, "availablebytes", json_integer((json_int_t)stat.available));
   }

   pushOutMessage(jObject, "database", client);

   return done;
}

//***************************************************************************
// Perform Syslog Request
//***************************************************************************

int HomeCtl::performSyslog(json_t* oObject, long client)
{
   std::string name {"/var/log/"};

   if (!client)
      return done;

   const char* log {getStringFromJson(oObject, "log")};
   const char* filter {getStringFromJson(oObject, "filter")};
   json_t* oJson {json_object()};
   std::vector<std::string> lines;
   std::string result;

   if (!isEmpty(log))
   {
      name += std::string(log);
      json_object_set_new(oJson, "name", json_string(log));
   }
   else
   {
      name += std::string(TARGET) + ".log";
      json_object_set_new(oJson, "name", json_string((std::string(TARGET) + ".log").c_str()));
   }

   if (loadLinesFromFile(name.c_str(), lines, true, 500000, filter) == success)
   {
      size_t count {0};

      for (auto it = lines.rbegin(); count < 150 && it != lines.rend(); ++it)
      {
         result += *it + "\n";
         count++;
      }
   }

   result += "...\n...\n";

   json_object_set_new(oJson, "lines", json_string(result.c_str()));
   pushOutMessage(oJson, "syslog", client);

   return done;
}

//***************************************************************************
// Perform Config Data Request
//***************************************************************************

int HomeCtl::performConfigDetails(long client)
{
   if (!client)
      return done;

   json_t* oJson {json_array()};
   configDetails2Json(oJson);
   pushOutMessage(oJson, "configdetails", client);

   return done;
}

//***************************************************************************
// Perform WS User Data Request
//***************************************************************************

int HomeCtl::performUserDetails(long client)
{
   if (!client)
      return done;

   json_t* oJson {json_array()};
   userDetails2Json(oJson);
   pushOutMessage(oJson, "userdetails", client);

   return done;
}

//***************************************************************************
// Perform WS Groups Data Request
//***************************************************************************

int HomeCtl::performGroups(long client)
{
   if (!client)
      return done;

   json_t* oJson {json_array()};
   groups2Json(oJson);
   pushOutMessage(oJson, "groups", client);

   return done;
}

//***************************************************************************
// Perform Send Mail
//***************************************************************************

int HomeCtl::performTestMail(json_t* oObject, long client)
{
   int alertid = getIntFromJson(oObject, "alertid", na);

   if (alertid != na)
      return performAlertTestMail(alertid, client);

   const char* subject {"Test Mail"};
   const char* body {"Test"};

   tell(eloDebugWebSock, "Test mail requested with: '%s/%s'", subject, body);

   if (mailScript.empty())
      return replyResult(fail, client, "Missing mail script");

   if (!fileExists(mailScript.c_str()))
   {
      char* buf {};
      asprintf(&buf, "Mail script '%s' not found", mailScript.c_str());
      replyResult(fail, client, "%s", buf);
      free(buf);
      return fail;
   }

   if (stateMailTo.empty())
      return replyResult(fail, client, "Missing receiver");

   if (sendMail(stateMailTo.c_str(), subject, body, "text/plain") != success)
   {
      const char* message = "Sending mail failed\n"
         "Check your '/etc/msmtprc' and configure your mail account.\n\n"
         " For example 'gmx':\n"
         "defaults\n"
         "auth           on\n"
         "tls            on\n"
         "tls_trust_file /etc/ssl/certs/ca-certificates.crt\n"
         "logfile        /var/log/msmtp.log\n"
         "\n"
         "account        myaccount\n"
         "host           mail.gmx.net\n"
         "port           587\n"
         "\n"
         "from           you@gmx.de\n"
         "user           your-user@gmx.de\n"
         "password       your-passwd\n"
         "\n"
         "# Default\n"
         "account default : myaccount\n";

      return replyResult(fail, client, "%s", message);
   }

   return replyResult(success, client, "mail sended");
}

//***************************************************************************
// Perform WS ChartData request
//***************************************************************************

int HomeCtl::performChartData(json_t* oObject, long client)
{
   if (!client)
      return done;

   double range {getDoubleFromJson(oObject, "range", 1)};       // Anzahl der Tage
   time_t rangeStart {getLongFromJson(oObject, "start", 0)};    // Start Datum (unix timestamp)
   const char* chartSensors {getStringFromJson(oObject, "sensors")};  // Kommata getrennte Liste der Sensoren
   const char* id {getStringFromJson(oObject, "id", "")};

   // the id is one of {"chart" "chartwidget" "chartwidgetbar" "chartdialog" "chartab"}
   //   "chartab": A/B-Vergleich und Trigger-Suche der Chart-Seite, ohne Sensorliste, Lesezeichen und
   //   ohne die Auswahl / den Zeitraum der Chart-Seite zu speichern

   bool widget {strcmp(id, "chart") != 0};

   // if (range > 50)
   //    range = 50;

   if (!widget)
      performChartbookmarks(client);

   if (strcmp(id, "chart") == 0)
   {
      setConfigItem("chartRange", range);

      if (!isEmpty(chartSensors))
      {
         tell(eloDebugWebSock, "Storing sensors '%s' for chart", chartSensors);
         setConfigItem("chartSensors", chartSensors);
      }
   }

   std::vector<std::string> sList;

   if (chartSensors)
      sList = split(chartSensors, ',');

   json_t* oMain {json_object()};
   json_t* oJson {json_array()};

   // bar chart widget: unit of the bars and the aggregation { avg | max | daymax }

   bool bar {strcmp(id, "chartwidgetbar") == 0};
   BarUnit barUnit {toBarUnit(getStringFromJson(oObject, "barunit", "month"))};
   std::string barAgg {getStringFromJson(oObject, "baragg", "avg")};

   if (barAgg == "daymax" && barUnit == buHour)
      barUnit = buDay;                       // the sum of the day values needs at least days

   if (bar)
   {
      rangeFrom.setValue(barRangeStart(barUnit, range));   // whole bars, the last one is the running unit
      rangeTo.setValue(time(0));
   }
   else
   {
      if (!rangeStart)
         rangeStart = time(0) - (range*(int)tmeSecondsPerDay);

      rangeFrom.setValue(rangeStart);
      rangeTo.setValue(rangeStart + (int)(range*(int)tmeSecondsPerDay));
   }

   tell(eloDb, "Db: Selecting chart '%s' data for sensors '%s' from (%lld) to (%lld) with range %.1f",
        id, chartSensors, (long long)rangeFrom.getTimeValue(), (long long)rangeTo.getTimeValue(), range);

   tableValueFacts->clear();

   json_t* aAvailableSensors {};

   if (!widget)
      aAvailableSensors = json_array();

   for (bool f = selectActiveValueFacts->find(); f; f = selectActiveValueFacts->fetch())
   {
      if (!tableValueFacts->hasValue("RECORD", "A"))
         continue;

      char* sid {};
      asprintf(&sid, "%s:0x%02lx", tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"));

      bool active = std::find(sList.begin(), sList.end(), sid) != sList.end();  // #PORT
      const char* usrtitle = tableValueFacts->getStrValue("USRTITLE");
      const char* title = tableValueFacts->getStrValue("TITLE");

      if (!isEmpty(usrtitle))
         title = usrtitle;

      if (!widget)
      {
         json_t* oSensor {json_object()};
         json_object_set_new(oSensor, "id", json_string(sid));
         json_object_set_new(oSensor, "title", json_string(title));
         json_object_set_new(oSensor, "active", json_integer(active));
         json_array_append_new(aAvailableSensors, oSensor);
      }

      free(sid);

      if (!active)
         continue;

      json_t* oSample {json_object()};
      json_array_append_new(oJson, oSample);

      char* sensor {};
      asprintf(&sensor, "%s%lu", tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"));
      json_object_set_new(oSample, "title", json_string(title));

      char* key {};
      asprintf(&key, "%s:0x%02lx", tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"));
      json_object_set_new(oSample, "key", json_string(key));
      free(key);

      json_object_set_new(oSample, "sensor", json_string(sensor));

      // logische Werte (an/aus) für Chart-Seite und Chart-Dialog als Statusband:
      //   bis 7 Tage 0/1 (an im Intervall), darüber die Einschaltdauer 0..1

      //   Text-Sensoren (z.B. Status der Heizung) als Band mit einem Abschnitt je Zustand, der Wert ist ein
      //   Code, ein Mittelwert ergäbe Zwischenwerte (7,5) die kein Zustand sind

      const SensorData* sd {getSensor(tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"))};
      bool compare {strcmp(id, "chartab") == 0};
      bool lanes {strcmp(id, "chart") == 0 || strcmp(id, "chartdialog") == 0 || strcmp(id, "chartwidget") == 0 || compare};
      bool text {lanes && sd && sd->kind == "text"};
      bool logical {lanes && !text && ((sd && sd->kind == "status") || tableValueFacts->hasValue("UNIT", "mov"))};
      bool duty {logical && range > 7};

      if (text)
         json_object_set_new(oSample, "logical", json_string("text"));
      else if (logical)
         json_object_set_new(oSample, "logical", json_string(duty ? "duty" : "state"));

      json_t* oData {json_array()};
      json_object_set_new(oSample, "data", oData);
      free(sensor);

      tableSamples->clear();
      tableSamples->setValue("TYPE", tableValueFacts->getStrValue("TYPE"));
      tableSamples->setValue("ADDRESS", tableValueFacts->getIntValue("ADDRESS"));

      tell(eloDebugWebSock, " selecting '%s - %s' for '%s:0x%02lx'",
           l2pTime(rangeFrom.getTimeValue()).c_str(),
           l2pTime(rangeTo.getTimeValue()).c_str(),
           tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"));

      // which select to be used ..

      cDbStatement* select = selectSamplesRange;

      if (text)
         select = selectSamplesSegments;
      else if (bar)
         select = barAgg == "daymax" ? selectSamplesBarDayMax[barUnit] : selectSamplesBar[barUnit];
      else if (strcmp(id, "chartwidget") == 0)
         select = selectSamplesRange60;
      else if (range > 20)
         select = selectSamplesRange360;
      else if (range > 3)
         select = selectSamplesRange60;

      tell(eloDb, "Sql: Using select [%s] for '%s'", select->asText(), id);

      uint count {0};

      for (bool fs = select->find(); fs; fs = select->fetch())
      {
         // tell(eloDebugWebSock, "0x%x: '%s' : %0.2f", (uint)tableSamples->getStrValue("ADDRESS"),
         //      xmlTime.getStrValue(), tableSamples->getFloatValue("VALUE"));

         json_t* oRow {json_object()};
         json_array_append_new(oData, oRow);

         if (text)
         {
            // ein Abschnitt: Beginn, Zeit des letzten Samples, Code und Text des Zustands

            json_object_set_new(oRow, "x", json_string(segStart.getStrValue()));
            json_object_set_new(oRow, "x2", json_string(segEnd.getStrValue()));
            json_object_set_new(oRow, "y", json_integer(std::lround(maxValue.getFloatValue())));
            json_object_set_new(oRow, "text", json_string(segText.getStrValue()));
            count++;
            continue;
         }

         json_object_set_new(oRow, "x", json_string(xmlTime.getStrValue()));

         if (duty)
            json_object_set_new(oRow, "y", json_real(std::clamp(avgValue.getFloatValue(), 0.0f, 1.0f)));
         else if (logical)
            json_object_set_new(oRow, "y", json_integer(maxValue.getFloatValue() > 0 ? 1 : 0));
         else if (tableValueFacts->hasValue("TYPE", "GPIO"))
            json_object_set_new(oRow, "y", json_integer(maxValue.getIntValue()*10));  // *10 for 'ditital' to better scale (bad workaround)
         else if (compare)
         {
            // Trigger-Suche: Minimum und Maximum im Intervall, der Mittelwert allein verfehlt kurze Zustände

            json_object_set_new(oRow, "y", json_real(avgValue.getFloatValue()));
            json_object_set_new(oRow, "min", json_real(minValue.getFloatValue()));
            json_object_set_new(oRow, "max", json_real(maxValue.getFloatValue()));
         }
         else if (bar)
         {
            double v = barAgg == "avg" ? avgValue.getFloatValue() : maxValue.getFloatValue();
            json_object_set_new(oRow, "y", json_real(std::round(v * 100) / 100));   // 2 decimals
         }
         else
         {
            // double avg = avgValue.getFloatValue();
            // avg = std::llround(avg*20) / 20.0;                  // round to .05
            json_object_set_new(oRow, "y", json_real(avgValue.getFloatValue()));
         }
         count++;
      }

      tell(eloDb, "Sql: collected %d samples for sensor '%s:0x%lx'", count, tableValueFacts->getStrValue("TYPE"), tableValueFacts->getIntValue("ADDRESS"));
      select->freeResult();
   }

   if (!widget)
      json_object_set_new(oMain, "sensors", aAvailableSensors);

   json_object_set_new(oMain, "rows", oJson);
   json_object_set_new(oMain, "id", json_string(id));
   selectActiveValueFacts->freeResult();
   tell(eloDebugWebSock, ".. done");
   pushOutMessage(oMain, "chartdata", client);

   return done;
}

//***************************************************************************
// Chart Bookmarks
//***************************************************************************

int HomeCtl::storeChartbookmarks(json_t* array, long client)
{
   char* bookmarks = json_dumps(array, JSON_REAL_PRECISION(4));
   setConfigItem("chartBookmarks", bookmarks);
   free(bookmarks);

   performChartbookmarks(client);

   return done; // replyResult(success, client, "Bookmarks gespeichert");
}

int HomeCtl::performChartbookmarks(long client)
{
   std::string bookmarks;
   getConfigItem("chartBookmarks", bookmarks, "[]");
   json_t* oJson = jsonLoad(bookmarks.c_str());
   pushOutMessage(oJson, "chartbookmarks", client);

   return done;
}

//***************************************************************************
// Store User Configuration
//***************************************************************************

int HomeCtl::storeUserConfig(json_t* oObject, long client)
{
   int count {0};

   if (!client)
      return done;

   int rights = getIntFromJson(oObject, "rights", na);
   const char* user = getStringFromJson(oObject, "user");
   const char* passwd = getStringFromJson(oObject, "passwd");
   const char* action = getStringFromJson(oObject, "action");

   tableUsers->clear();
   tableUsers->setValue("USER", user);
   bool exists {tableUsers->find()};

   if (strcmp(action, "add") == 0)
   {
      if (exists)
         replyResult(fail, client, "User alredy exists, ignoring 'add' request");
      else
      {
         char* token {};
         asprintf(&token, "%s_%s_%s", getUniqueId(), l2pTime(time(0)).c_str(), user);
         tell(eloWebSock, "Add user '%s' with token [%s]", user, token);
         tableUsers->setValue("PASSWD", passwd);
         tableUsers->setValue("TOKEN", token);
         tableUsers->setValue("RIGHTS", urView);
         tableUsers->store();
         count++;
         free(token);
      }
   }
   else if (strcmp(action, "store") == 0)
   {
      if (!exists)
         replyResult(fail, client, "User not exists, ignoring 'store' request");
      else
      {
         tell(eloWebSock, "Store settings for user '%s'", user);
         tableUsers->setValue("RIGHTS", rights);
         tableUsers->store();
         count++;
      }
   }
   else if (strcmp(action, "del") == 0)
   {
      if (!exists)
         replyResult(fail, client, "User not exists, ignoring 'del' request");
      else
      {
         tell(eloWebSock, "Delete user '%s'", user);
         tableUsers->deleteWhere(" user = '%s'", user);
         count++;
      }
   }
   else if (strcmp(action, "resetpwd") == 0)
   {
      if (!exists)
         replyResult(fail, client, "User not exists, ignoring 'resetpwd' request");
      else
      {
         tell(eloWebSock, "Reset password of user '%s'", user);
         tableUsers->setValue("PASSWD", passwd);
         tableUsers->store();
         replyResult(success, client, "Passwort gespeichert");
         count++;
      }
   }
   else if (strcmp(action, "resettoken") == 0)
   {
      if (!exists)
         replyResult(fail, client, "User not exists, ignoring 'resettoken' request");
      else
      {
         char* token {};
         asprintf(&token, "%s_%s_%s", getUniqueId(), l2pTime(time(0)).c_str(), user);
         tell(eloWebSock, "Reset token of user '%s' to '%s'", user, token);
         tableUsers->setValue("TOKEN", token);
         tableUsers->store();
         count++;
         free(token);
      }
   }

   if (count)
   {
      cWebSock::clearProxyTokens();    // rights / token changed, registered again at the next login
      replyResult(success, client, "Gespeichert");
   }

   tableUsers->reset();

   json_t* oJson {json_array()};
   userDetails2Json(oJson);
   pushOutMessage(oJson, "userdetails", client);

   return done;
}

//***************************************************************************
// Perform password Change
//***************************************************************************

int HomeCtl::performPasswChange(json_t* oObject, long client)
{
   if (!client)
      return done;

   const char* user = getStringFromJson(oObject, "user");
   const char* passwd = getStringFromJson(oObject, "passwd");

   if (strcmp(wsClients[(void*)client].user.c_str(), user) != 0)
   {
      tell(eloWebSock, "Warning: User '%s' tried to change password of '%s'",
           wsClients[(void*)client].user.c_str(), user);
      return done;
   }

   tableUsers->clear();
   tableUsers->setValue("USER", user);

   if (tableUsers->find())
   {
      tell(eloWebSock, "User '%s' changed password", user);
      tableUsers->setValue("PASSWD", passwd);
      tableUsers->store();
      replyResult(success, client, "Passwort gespeichert");
   }

   tableUsers->reset();

   return done;
}

//***************************************************************************
// Perform Schema Data
//***************************************************************************

int HomeCtl::performSchema(json_t* oObject, long client)
{
   if (!client)
      return done;

   json_t* oArray {json_array()};

   // 'p4' -> the schema of the heating (elements of the types P4...), else the one of the main menu without them

   std::string set {getStringFromJson(oObject, "set", "")};

   tableSchemaConf->clear();

   for (bool f = selectAllSchemaConf->find(); f; f = selectAllSchemaConf->fetch())
   {
      if ((set == "p4") != (strncmp(tableSchemaConf->getStrValue("TYPE"), "P4", 2) == 0))
         continue;

      tableValueFacts->clear();
      tableValueFacts->setValue("ADDRESS", tableSchemaConf->getIntValue("ADDRESS"));
      tableValueFacts->setValue("TYPE", tableSchemaConf->getStrValue("TYPE"));

      if (!tableSchemaConf->hasValue("TYPE", "UC") &&
          !tableSchemaConf->hasValue("TYPE", "CN") &&
          !tableSchemaConf->hasValue("TYPE", "P4UC") &&
          !tableSchemaConf->hasValue("TYPE", "P4CN") &&
          (!tableValueFacts->find() || !tableValueFacts->hasValue("STATE", "A")))
         continue;

      json_t* oData {json_object()};
      json_array_append_new(oArray, oData);

      addFieldToJson(oData, tableSchemaConf, "ADDRESS");
      addFieldToJson(oData, tableSchemaConf, "TYPE");
      addFieldToJson(oData, tableSchemaConf, "STATE");
      addFieldToJson(oData, tableSchemaConf, "KIND");
      addFieldToJson(oData, tableSchemaConf, "WIDTH");
      addFieldToJson(oData, tableSchemaConf, "HEIGHT");
      addFieldToJson(oData, tableSchemaConf, "SHOWUNIT");
      addFieldToJson(oData, tableSchemaConf, "SHOWTITLE");
      addFieldToJson(oData, tableSchemaConf, "USRTEXT");
      addFieldToJson(oData, tableSchemaConf, "FUNCTION", true, "fct");

      const char* properties = tableSchemaConf->getStrValue("PROPERTIES");
      if (isEmpty(properties))
         properties = "{}";
      json_t* o = jsonLoad(properties);
      json_object_set_new(oData, "properties", o);
   }

   selectAllSchemaConf->freeResult();

   pushOutMessage(oArray, set == "p4" ? "p4schema" : "schema", client);
   performData(client);

   return done;
}

//***************************************************************************
// Store Schema
//***************************************************************************

int HomeCtl::storeSchema(json_t* oObject, long client)
{
   if (!client)
      return done;

   size_t index {0};
   json_t* jObj {};

   json_array_foreach(oObject, index, jObj)
   {
      int address = getIntFromJson(jObj, "address");
      const char* type = getStringFromJson(jObj, "type");
      int deleted = getBoolFromJson(jObj, "deleted");

      tableSchemaConf->clear();
      tableSchemaConf->setValue("ADDRESS", address);
      tableSchemaConf->setValue("TYPE", type);

      bool found {tableSchemaConf->find()};

      if (deleted)
      {
         if (found)
            tableSchemaConf->deleteWhere("%s = '%s' and %s = %d",
                                         tableSchemaConf->getField("TYPE")->getName(), type,
                                         tableSchemaConf->getField("ADDRESS")->getName(), address);
         continue;
      }

      tableSchemaConf->setValue("FUNCTION", getStringFromJson(jObj, "fct"));
      tableSchemaConf->setValue("USRTEXT", getStringFromJson(jObj, "usrtext"));
      tableSchemaConf->setValue("KIND", getIntFromJson(jObj, "kind"));
      tableSchemaConf->setValue("WIDTH", getIntFromJson(jObj, "width"));
      tableSchemaConf->setValue("HEIGHT", getIntFromJson(jObj, "height"));
      tableSchemaConf->setValue("SHOWTITLE", getIntFromJson(jObj, "showtitle"));
      tableSchemaConf->setValue("SHOWUNIT", getIntFromJson(jObj, "showunit"));
      tableSchemaConf->setValue("STATE", getStringFromJson(jObj, "state"));

      const json_t* jProp {json_object_get(jObj, "properties")};
      char* p {json_dumps(jProp, JSON_REAL_PRECISION(4))};

      if (tableSchemaConf->getField("PROPERTIES")->getSize() < (int)strlen(p))
         tell(eloWebSock, "Warning, Ignoring properties of %s:0x%x due to field limit of %d bytes",
              type, address, tableSchemaConf->getField("PROPERTIES")->getSize());
      else
         tableSchemaConf->setValue("PROPERTIES", p);

      tableSchemaConf->store();
      free(p);
   }

   tableSchemaConf->reset();
   replyResult(success, client, "Konfiguration gespeichert");

   return done;
}

//***************************************************************************
// Store Configuration
//***************************************************************************

int HomeCtl::storeConfig(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "store")};

   if (action == "add" || action == "edit")
   {
      const char* key {getStringFromJson(obj, "name")};
      const char* value {getStringFromJson(obj, "value", "")};

      if (isEmpty(key))
         return replyResult(success, client, "Hinzufügen fehlgeschlagen, Name fehlt");

      if (action == "add" && configItemExists(key))
         return replyResult(success, client, "Option bereits vorhanden");

      addConfigItem(key,
                    (ConfigItemType)getIntFromJson(obj, "type"),
                    value,                                          // value
                    "U",                                            // kind
                    false,                                          // internal
                    getStringFromJson(obj, "category", "User Defined"),
                    getStringFromJson(obj, "title", key),
                    getStringFromJson(obj, "description", ""));

      readConfiguration(false);
      json_t* oJson {json_object()};
      config2Json(oJson);
      pushOutMessage(oJson, "config", client);
      performConfigDetails(client);
   }
   else if (action == "delete")
   {
      // only the user defined items (kind 'U'), the others are created again at the next start

      const char* key {getStringFromJson(obj, "name", "")};

      tableConfig->clear();
      tableConfig->setValue("OWNER", myName());
      tableConfig->setValue("NAME", key);

      if (isEmpty(key) || !tableConfig->find())
      {
         tableConfig->reset();
         return replyResult(fail, client, "Löschen fehlgeschlagen, Option '%s' nicht gefunden", key);
      }

      bool userDefined {tableConfig->hasValue("KIND", "U") != 0};
      tableConfig->reset();

      if (!userDefined)
         return replyResult(fail, client, "Nur selbst angelegte Optionen können gelöscht werden");

      tableConfig->deleteWhere("owner = '%s' and name = '%s'", myName(), connection->escapeSqlString(key).c_str());
      tell(eloAlways, "Info: Config item '%s' deleted", key);

      readConfiguration(false);
      json_t* oJson {json_object()};
      config2Json(oJson);
      pushOutMessage(oJson, "config", client);
      performConfigDetails(client);
   }
   else if (action == "label")
   {
      // ctComboChoice: the WEBIF resolved the label of a remembered value (silent, no config push)

      comboHistoryLabel(getStringFromJson(obj, "name", ""), getStringFromJson(obj, "value", ""), getStringFromJson(obj, "label", ""));
   }
   else if (action == "forget")
   {
      // ctComboChoice: drop one of the remembered values

      comboHistoryForget(getStringFromJson(obj, "name", ""), getStringFromJson(obj, "value", ""));

      json_t* oJson {json_object()};
      config2Json(oJson);
      pushOutMessage(oJson, "config", client);
      performConfigDetails(client);
   }
   else if (action == "store")
   {
      int oldWebPort {webPort};
      std::string oldStyle;
      int count {0};
      std::vector<std::string> sensorConfigs;   // changed configs of MQTT sensors (kind 'S', e.g. 'TPMS:<deviceid>')
      bool confirm {isElementSet(obj, "action")};   // the config page sends 'action' explicit -> confirm also a single item

      const char* key {};
      const json_t* jValue {};

      getConfigItem("style", oldStyle, "");

      json_object_foreach(obj, key, jValue)
      {
         if (strcmp(key, "action") == 0)
            continue;

         tell(eloDebugWebSock, "Debug: Storing config item '%s' with '%s'", key, json_string_value(jValue));
         std::string oldValue;
         getConfigItem(key, oldValue);
         setConfigItem(key, json_string_value(jValue));

         if (json_is_string(jValue) && configItemKind(key) == "S")
         {
            // JSON compared by content, the WEBIF stores it compact, homectld with blanks

            json_t* jOld {jsonLoad(oldValue.c_str(), 0, true)};
            json_t* jNew {jsonLoad(json_string_value(jValue), 0, true)};
            bool changed {jOld && jNew ? !json_equal(jOld, jNew) : oldValue != json_string_value(jValue)};

            json_decref(jOld);
            json_decref(jNew);

            if (changed)
               sensorConfigs.push_back(key);
         }

         if (configItemType(key) == ctComboChoice)
            comboHistoryAdd(key, json_string_value(jValue));      // remember it as suggestion

         count++;
      }

      // create link for the stylesheet

      const char* name {getStringFromJson(obj, "style")};

      if (!isEmpty(name) && name != oldStyle)
      {
         tell(eloWebSock, "Info: Creating link 'stylesheet.css' to '%s'", name);
         char* link {};
         char* target {};
         asprintf(&link, "%s/stylesheet.css", httpPath);
         asprintf(&target, "%s/stylesheet-%s.css", httpPath, name);
         createLink(link, target, true);
         free(link);
         free(target);
      }

      // VDR list: look up the missing MACs

      std::string vdrInfo;

      if (json_object_get(obj, "vdr"))
         vdrLearnMacs(vdrInfo);

      readConfiguration(false);

      // send the changed config to the sensor at once (else it gets it with its next init)

      for (const auto& cfgName : sensorConfigs)
      {
         tell(eloAlways, "Info: Sending changed config '%s' to the sensor", cfgName.c_str());
         publishSensorInit(getStringBefore(cfgName, ":").c_str(), cfgName.c_str());
      }

      json_t* oJson {json_object()};
      config2Json(oJson);
      pushOutMessage(oJson, "config", client);

      if (oldWebPort != webPort)
         replyResult(success, client, "Konfiguration gespeichert. Web Port geändert, bitte " TARGET " neu Starten!");
      else if (count > 1 || confirm)  // on drag&drop its only one parameter
         replyResult(success, client, "Konfiguration gespeichert%s", vdrInfo.c_str());
   }

   return done;
}

//***************************************************************************
// Check Lua Script Syntax
//***************************************************************************

int HomeCtl::checkLuaScript(json_t* obj, long client)
{
   const char* script {getStringFromJson(obj, "lua", "")};

   std::string error;
   Lua checker;
   int status {checker.syntaxCheck(script, error)};

   json_t* oJson {json_object()};
   json_object_set_new(oJson, "status", json_integer(status == success ? 0 : 1));
   json_object_set_new(oJson, "message", json_string(status == success ? "OK" : error.c_str()));
   pushOutMessage(oJson, "luacheckresult", client);

   return success;
}

//***************************************************************************
// GPS Live
//***************************************************************************

int HomeCtl::gpsLive(json_t* obj, long client)
{
   if (!gpsCoordinate.latitude || !gpsCoordinate.longitude)
      return done;

   // log the position on movement only, at most every 10 seconds

   static GpsCoordinate lastLogged;
   static time_t lastLoggedAt {0};

   if (time(0) - lastLoggedAt >= 10 && (gpsCoordinate.latitude != lastLogged.latitude || gpsCoordinate.longitude != lastLogged.longitude))
   {
      tell(eloGps, "GPS: %.6f / %.6f", gpsCoordinate.latitude, gpsCoordinate.longitude);
      lastLogged = gpsCoordinate;
      lastLoggedAt = time(0);
   }

   char latBuf[32];
   char lngBuf[32];
   const char* oldLocale {setlocale(LC_NUMERIC, nullptr)};
   std::string savedLocale {oldLocale ? oldLocale : "C"};

   setlocale(LC_NUMERIC, "C");
   snprintf(latBuf, sizeof(latBuf), "%.8f", gpsCoordinate.latitude);
   snprintf(lngBuf, sizeof(lngBuf), "%.8f", gpsCoordinate.longitude);
   json_t* oArray {json_pack("[s, s]", latBuf, lngBuf)};
   setlocale(LC_NUMERIC, savedLocale.c_str());

   return pushOutMessage(oArray, "gpslive", 0);
}

//***************************************************************************
// Store Sensor Settings
//***************************************************************************

int HomeCtl::storeSensorSetup(json_t* obj, long client)
{
   int status {success};
   myString type {getStringFromJson(obj, "type", "")};
   std::string action {getStringFromJson(obj, "action", "")};

   bool typeRemoved {false};   // the last sensor of the type deleted -> its category (button) is gone

   if (action == "delete")
   {
      long address {getLongFromJson(obj, "address", na)};
      status = deleteValueFact(type.c_str(), address, getBoolFromJson(obj, "withData", false));

      if (status == success)
      {
         tableValueFacts->clear();
         tableValueFacts->setValue("TYPE", type.c_str());
         typeRemoved = !selectValueFactsByType->find();
         selectValueFactsByType->freeResult();
      }
   }
   else if (type == "AI" || type.starts_with("ADS"))
      status = storeAiSettings(obj, client);
   else if (type == "CV")
      status = storeIoSettings(obj, client);
   else if (type.starts_with("MCPO"))
      status = storeIoSettings(obj, client);
   else if (type.starts_with("MCPI"))
      status = storeIoSettings(obj, client);
   else if (type == "GPIO")
      status = storeIoSettings(obj, client);
   else if (type == "SC")
      status = storeIoSettings(obj, client);
   else if (type == "SCN")
      status = storeIoSettings(obj, client);
   else if (isActor(type))                                          // time control (lights, blinds)
      status = storeIoSettings(obj, client);
   else if (isRuleSource(type))                                     // light rules
      status = storeIoSettings(obj, client);
   else
      return replyResult(fail, client, "Ignoring config request, only supported for 'AI', 'GPIO', 'W1', 'SC', 'SCN', 'CV' sensors, lights, blinds and sources of light rules");

   if (status == success)
   {
      // update web clients, the types first (the IO setup builds its categories from them)

      if (typeRemoved)
      {
         json_t* oJson {json_array()};
         valueTypes2Json(oJson);
         pushOutMessage(oJson, "valuetypes");
      }

      json_t* oJson {json_object()};
      valueFacts2Json(oJson, false);
      pushOutMessage(oJson, "valuefacts");

      return replyResult(success, client, "success");
   }

   return done;
}

//***************************************************************************
// Delete ValueFact
//***************************************************************************

//***************************************************************************
// Delete Value Fact
//   withData: also its samples, peaks, the last state, the alerts and the element of the schema
//   the type is escaped, not checked - older versions stored types with any character (e.g. 'Refoss S')
//***************************************************************************

int HomeCtl::deleteValueFact(const char* type, long address, bool withData)
{
   if (isEmpty(type))
   {
      tell(eloAlways, "Error: Missing sensor type, not deleted");
      return fail;
   }

   tell(eloAlways, "DELETE: type = '%s' and address = %ld%s", type, address, withData ? " with its data" : "");

   if (strcmp(type, "SCN") == 0)
      sceneStop(address, "gelöscht");

   std::string escType {connection->escapeSqlString(type)};

   tableValueFacts->deleteWhere("type = '%s' and address = %ld", escType.c_str(), address);

   if (withData)
   {
      for (cDbTable* table : { tableSamples, tablePeaks, tableIoStates, tableSensorAlert, tableSchemaConf })
         table->deleteWhere("type = '%s' and address = %ld", escType.c_str(), address);
   }

   return success;
}

int HomeCtl::storeIoSettings(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "")};
   const char* type {getStringFromJson(obj, "type")};
   int address {getIntFromJson(obj, "address", na)};

   if (action == "add")
   {
      uint newAddress {1};

      for (const auto& sensor : sensors[type])
         if (sensor.second.address >= newAddress)
            newAddress = sensor.second.address + 1;

      const char* name {getStringFromJson(obj, "name", "UNNAMED")};
      tell(eloAlways, "Add sensor '%s' - '%s:0x%x'", name, type, newAddress);
      std::string sensorName {std::string(name) + " " + std::to_string(newAddress)};
      addValueFact(newAddress, type, 1, sensorName.c_str(), "", "", strcmp(type, "SCN") == 0 ? urControl : urNone);   // scenes are started by a click
   }

   else if (action == "clone" && strcmp(type, "SC") == 0)
   {
      tell(eloAlways, "Clone sensor '%s/0x%02x", type, sensors[type][address].address);
      tableValueFacts->clear();
      tableValueFacts->setValue("TYPE", type);

      if (!selectMaxValueFactsByType->find() && tableValueFacts->getValue("ADDRESS")->isNull())
         return replyResult(fail, client, "Cloning sensor failed");

      int newAddress {(int)tableValueFacts->getIntValue("ADDRESS") + 1};
      tell(eloAlways, "Cloning sensor '%s:0x%02x' '%s' with address %d", type, address, sensors[type][address].name.c_str(), newAddress);
      auto tuple {split(sensors[type][address].name, '.')};
      addValueFact(newAddress, type, 1, sensors[type][address].name.c_str(),
                   sensors[type][address].unit.c_str(), tuple[0].c_str(),
                   urControl, "", soNone, sensors[type][address].parameter.c_str());
   }
   else
   {
      // store to valuefacts

      const json_t* settings {getObjectFromJson(obj, "settings")};

      if (!settings)
      {
         tell(eloAlways, "Error: Storing of config for %s:0x%x failed, missing 'settings'", type, address);
         return replyResult(fail, client, "Storing of config failed, missing 'settings'");
      }

      tableValueFacts->clear();
      tableValueFacts->setValue("TYPE", type);
      tableValueFacts->setValue("ADDRESS", (long)address);

      if (tableValueFacts->find())
      {
         char* p {json_dumps(settings, JSON_REAL_PRECISION(4))};

         if (p)
         {
            tableValueFacts->setValue("SETTINGS", p);
            tableValueFacts->store();
            free(p);
         }
      }

      initSensorByFact(type, address);

      // a changed script runs again at once and re-collects its watch() / every()

      char* key {};
      asprintf(&key, "%s:0x%02x", type, address);
      luaLastRun.erase(key);
      luaDeps.erase(key);
      luaEvery.erase(key);
      luaNoResult.erase(key);
      free(key);
   }

   return success;
}

int HomeCtl::storeAiSettings(json_t* obj, long client)
{
   std::string type {getStringFromJson(obj, "type", "")};
   long address {getIntFromJson(obj, "address", na)};
   json_t* settings {getObjectFromJson(obj, "settings")};

   if (!settings)
   {
      tell(eloAlways, "Error: Storing of config for %s:0x%lx failed, missing 'settings'", type.c_str(), address);
      return replyResult(fail, client, "Storing of config failed, missing 'settings'");
   }

   tell(eloAlways, "Storing calibration settings of %s:0x%lx", type.c_str(), address);

   // take changes to current sensor config

   aiSensorConfig[type][address].round = getDoubleFromJson(settings, "round");
   aiSensorConfig[type][address].cutBelow = getDoubleFromJson(settings, "cutBelow");
   aiSensorConfig[type][address].calPointA = getDoubleFromJson(settings, "pointA");
   aiSensorConfig[type][address].calPointValueA = getDoubleFromJson(settings, "valueA");
   aiSensorConfig[type][address].calPointB = getDoubleFromJson(settings, "pointB");
   aiSensorConfig[type][address].calPointValueB = getDoubleFromJson(settings, "valueB");

   // store to valuefacts

   tableValueFacts->clear();
   tableValueFacts->setValue("TYPE", type.c_str());
   tableValueFacts->setValue("ADDRESS", address);

   if (tableValueFacts->find())
   {
      char* p {json_dumps(settings, JSON_REAL_PRECISION(4))};

      if (p)
      {
         tableValueFacts->setValue("SETTINGS", p);
         tableValueFacts->store();
         free(p);
      }
   }

   return success;
}

//***************************************************************************
// Store Dashboards
//***************************************************************************

int HomeCtl::storeDashboards(json_t* obj, long client)
{
   const char* action = getStringFromJson(obj, "action", "");

   if (strcmp(action, "order") == 0)              // reorder dashboards
   {
      // {"action": "order", "order": ["16", "25", "14", "27"]},

      size_t index {0};
      const json_t* jId {};
      const json_t* array = getObjectFromJson(obj, "order");

      json_array_foreach(array, index, jId)
      {
         int dashboardId = json_integer_value(jId);
         tableDashboards->clear();
         tableDashboards->setValue("ID", dashboardId);

         if (tableDashboards->find())
         {
            tableDashboards->setValue("ORDER", (long)index);
            tableDashboards->store();
         }
      }
   }
   else if (strcmp(action, "move") == 0)          // move widget to other dashboard
   {
      const char* key = getStringFromJson(obj, "key");
      int fromId = getIntFromJson(obj, "from");
      int toId = getIntFromJson(obj, "to");
      auto tuple = split(key, ':');

      tell(eloAlways, "Move widget '%s' from dashboard %d to %d", key, fromId, toId);

      tableDashboardWidgets->clear();
      tableDashboardWidgets->setValue("DASHBOARDID", fromId);
      tableDashboardWidgets->setValue("TYPE", tuple[0].c_str());
      tableDashboardWidgets->setValue("ADDRESS", strtoll(tuple[1].c_str(), nullptr, 0));

      if (!tableDashboardWidgets->find())
         return done;

      std::string options = tableDashboardWidgets->getStrValue("WIDGETOPTS");

      tableDashboardWidgets->deleteWhere("dashboardid = %d and type = '%s' and address = %lld", fromId, tuple[0].c_str(), strtoll(tuple[1].c_str(), nullptr, 0));

      tableDashboardWidgets->clear();
      tableDashboardWidgets->setValue("DASHBOARDID", toId);
      tableDashboardWidgets->setValue("TYPE", tuple[0].c_str());
      tableDashboardWidgets->setValue("ADDRESS", strtoll(tuple[1].c_str(), nullptr, 0));
      tableDashboardWidgets->setValue("WIDGETOPTS", options.c_str());
      tableDashboardWidgets->insert();

      json_t* oJson {json_object()};
      dashboards2Json(oJson, client);
      pushOutMessage(oJson, "dashboards", client);
   }
   else
   {
      const char* dashboardIdStr {};
      json_t* jObj {};

      json_object_foreach(obj, dashboardIdStr, jObj)
      {
         long dashboardId {atol(dashboardIdStr)};
         const char* dashboardTitle {getStringFromJson(jObj, "title", "<new>")};
         const char* dashboardSymbol {getStringFromJson(jObj, "symbol")};
         int group {getIntFromJson(jObj, "group", 0)};
         const char* dashboardAction {getStringFromJson(jObj, "action", "store")};

         if (strcmp(dashboardAction, "delete") == 0)
         {
            tell(eloDebugWebSock, "Debug: Deleting dashboard '%ld'", dashboardId);

            tableDashboards->deleteWhere("%s = %ld", tableDashboards->getField("ID")->getQuotedDbName(), dashboardId);
            tableDashboardWidgets->deleteWhere("%s = %ld", tableDashboardWidgets->getField("DASHBOARDID")->getQuotedDbName(), dashboardId);
            return done;
         }

         if (dashboardId == -1)
         {
            // new dashboard

            tableDashboards->clear();
            tableDashboards->setValue("TITLE", dashboardTitle);
            if (dashboardSymbol)
               tableDashboards->setValue("SYMBOL", dashboardSymbol);
            tableDashboards->store();
            tell(eloWebSock, "Created new dashboard '%ld/%s'!", dashboardId, dashboardTitle);
            dashboardId = tableDashboards->getLastInsertId();
         }

         tableDashboards->clear();
         tableDashboards->setValue("ID", dashboardId);

         if (!tableDashboards->find())
         {
            tell(eloDebugWebSock, "Debug: Storing dashboard '%s' failed", dashboardTitle);
            return fail;
         }

         // dashboard settings

         const json_t* jOptions = getObjectFromJson(jObj, "options");
         char* options = json_dumps(jOptions, JSON_REAL_PRECISION(4));

         tableDashboards->setValue("TITLE", dashboardTitle);
         tableDashboards->setValue("GROUP", group);

         if (!isEmpty(options) || tableDashboards->getValue("OPTS")->isEmpty())
            tableDashboards->setValue("OPTS", !isEmpty(options) ? options : "{}");

         if (dashboardSymbol)
            tableDashboards->setValue("SYMBOL", dashboardSymbol);

         tableDashboards->store();
         tableDashboards->reset();
         free(options);

         // the widgets

         const char* id {};
         json_t* jWidgets = getObjectFromJson(jObj, "widgets");

         if (jWidgets)
         {
            const json_t* jData {};

            tell(eloDebugWebSock, "Debug: Storing widgets of dashboard '%s'", dashboardTitle);
            tableDashboardWidgets->deleteWhere("%s = %ld", tableDashboardWidgets->getField("DASHBOARDID")->getQuotedDbName(), dashboardId);

            int ord {0};

            json_object_foreach(jWidgets, id, jData)
            {
               auto tuple = split(id, ':');

               tableDashboardWidgets->clear();
               tableDashboardWidgets->setValue("DASHBOARDID", dashboardId);
               tableDashboardWidgets->setValue("ORDER", ord++);
               tableDashboardWidgets->setValue("TYPE", tuple[0].c_str());
               tell(eloDebug, "Debug: Storing widget '%s' -> '%s' -> (0x%llx)", id, tuple[1].c_str(), strtoll(tuple[1].c_str(), nullptr, 0));
               tableDashboardWidgets->setValue("ADDRESS", strtoll(tuple[1].c_str(), nullptr, 0));

               char* opts {json_dumps(jData, JSON_REAL_PRECISION(4))};

               if (isEmpty(opts))
               {
                  // seems to be a new widget

                  free(opts);

                  tableValueFacts->clear();
                  tableValueFacts->setValue("TYPE", tuple[0].c_str());
                  tableValueFacts->setValue("ADDRESS", strtoll(tuple[1].c_str(), nullptr, 0));

                  if (tableValueFacts->find())
                  {
                     const char* title {!tableValueFacts->getValue("USRTITLE")->isEmpty() ? tableValueFacts->getStrValue("USRTITLE") : tableValueFacts->getStrValue("NAME")};
                     json_t* jDefaults {json_object()};

                     widgetDefaults2Json(jDefaults, tableValueFacts->getStrValue("TYPE"),
                                         tableValueFacts->getStrValue("UNIT"), title,
                                         tableValueFacts->getIntValue("ADDRESS"));

                     // enrich with optional default settings of valuefacts 'parameter'
                     //  actually at least uses by script sensors (see ping.sh)

                     json_t* jParameters {jsonLoad(tableValueFacts->getStrValue("PARAMETER"), 0, true)};

                     if (jParameters)
                     {
                        const char* paramId {};
                        json_t* jParam {};

                        json_object_foreach(jParameters, paramId, jParam)
                        {
                           if (!json_is_null(jParam))
                              json_object_set_new(jDefaults, paramId, jParam);
                        }
                     }

                     //

                     opts = json_dumps(jDefaults, JSON_REAL_PRECISION(4));
                     json_decref(jDefaults);
                  }
                  else
                  {
                     if (strstr(id, "SPACER:"))
                        opts = strdup("{ \"widgettype\": 10}");
                     else if (strstr(id, "TIME:"))
                        opts = strdup("{ \"widgettype\": 11}");
                     else if (strstr(id, "HTML:"))
                        opts = strdup("{ \"widgettype\": 18}");
                     else
                        opts = strdup("{}");
                     tell(eloDetail, "Info: No valuefact for '%s' adding default options [%s]", id, opts);
                  }
               }

               tableDashboardWidgets->setValue("WIDGETOPTS", opts);
               tableDashboardWidgets->store();

               tell(eloDebugWebSock, "Debug: Dashboard widget '%s' with [%s]", id, opts);
               free(opts);
            }
         }
      }
   }

   return done;
}

//***************************************************************************
// Store HTML Widgets (snippets of the dashboard widget 'HTML')
//   { "action": "store", "id": <id, -1 for a new one>, "name", "kind", "code", "css", "parameters" }
//   { "action": "delete", "id": <id> }
//   { "action": "import", "snippets": [ { "id": <id to overwrite, -1 for a new one>, "name", ... }, ... ] }
//***************************************************************************

int HomeCtl::storeHtmlWidgets(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "store")};
   std::string message;

   if (action == "delete")
   {
      long id {getLongFromJson(obj, "id", na)};

      tableHtmlWidgets->clear();
      tableHtmlWidgets->setValue("ID", id);
      bool readonly {tableHtmlWidgets->find() && tableHtmlWidgets->getIntValue("READONLY") == 1};
      tableHtmlWidgets->reset();

      if (readonly)
         return replyResult(fail, client, "Mitgelieferte Templates können nicht gelöscht werden");

      tell(eloDetail, "Deleting HTML widget (%ld)", id);
      tableHtmlWidgets->deleteWhere("%s = %ld", tableHtmlWidgets->getField("ID")->getQuotedDbName(), id);
      message = "HTML Widget gelöscht";
   }
   else if (action == "store")
   {
      if (storeHtmlWidget(obj, message) != success)
         return replyResult(fail, client, "%s", message.c_str());

      message = "HTML Widget gespeichert";
   }
   else if (action == "import")
   {
      const json_t* jSnippets {getObjectFromJson(obj, "snippets")};
      size_t index {0};
      json_t* jSnippet {};
      int count {0};
      std::string errors;

      json_array_foreach(jSnippets, index, jSnippet)
      {
         std::string error;

         if (storeHtmlWidget(jSnippet, error) == success)
            count++;
         else
            errors += std::string("\n'") + getStringFromJson(jSnippet, "name", "?") + "': " + error;
      }

      tell(eloAlways, "Imported %d HTML widget(s)", count);
      message = std::to_string(count) + " HTML Widget(s) importiert" + (errors.empty() ? "" : ", Fehler:" + errors);
   }

   // all clients, the dashboards show the snippets

   json_t* oJson {json_object()};
   htmlWidgets2Json(oJson);
   pushOutMessage(oJson, "htmlwidgets");

   return replyResult(success, client, "%s", message.c_str());
}

//***************************************************************************
// Store HTML Widget (one snippet, see storeHtmlWidgets())
//***************************************************************************

int HomeCtl::storeHtmlWidget(json_t* obj, std::string& error)
{
   long id {getLongFromJson(obj, "id", na)};
   const char* name {getStringFromJson(obj, "name", "")};
   std::string kind {getStringFromJson(obj, "kind", "html")};
   const char* parameters {getStringFromJson(obj, "parameters", "")};

   if (isEmpty(name))
   {
      error = "Der Name fehlt";
      return fail;
   }

   if (kind != "html" && kind != "iframe")
   {
      error = "Unbekannte Art '" + kind + "'";
      return fail;
   }

   if (!isEmpty(parameters))
   {
      json_t* jParameters {jsonLoad(parameters, 0, true)};
      bool isObject {jParameters && json_is_object(jParameters)};

      json_decref(jParameters);

      if (!isObject)
      {
         error = "Die Parameter sind kein JSON Objekt";
         return fail;
      }
   }

   tableHtmlWidgets->clear();

   if (id != na)
   {
      tableHtmlWidgets->setValue("ID", id);

      if (!tableHtmlWidgets->find())
      {
         error = "HTML Widget (" + std::to_string(id) + ") nicht gefunden";
         return fail;
      }

      if (tableHtmlWidgets->getIntValue("READONLY") == 1 && !develInstance)
      {
         error = std::string("'") + tableHtmlWidgets->getStrValue("NAME") + "' ist ein mitgeliefertes Template (nur lesen), zum Anpassen duplizieren";
         tableHtmlWidgets->reset();
         return fail;
      }
   }
   else
      tableHtmlWidgets->setValue("READONLY", 0L);

   tableHtmlWidgets->setValue("NAME", name);
   tableHtmlWidgets->setValue("KIND", kind.c_str());
   tableHtmlWidgets->setValue("CODE", getStringFromJson(obj, "code", ""));
   tableHtmlWidgets->setValue("CSS", getStringFromJson(obj, "css", ""));
   tableHtmlWidgets->setValue("PARAMETERS", parameters);
   tableHtmlWidgets->store();
   tableHtmlWidgets->reset();

   tell(eloDetail, "Stored HTML widget '%s'", name);

   return success;
}

//***************************************************************************
// Perform Force Refresh
//***************************************************************************

int HomeCtl::performForceRefresh(json_t* obj, long client)
{
   std::string action = getStringFromJson(obj, "action", "");

   if (action == "dashboards")
   {
      json_t* oJson {json_object()};
      dashboards2Json(oJson, client);
      pushOutMessage(oJson, "dashboards", client);
      performData(client, "init");
   }
   else if (action == "valuefacts")
   {
      if (getBoolFromJson(obj, "forceScripts", false))
         initScripts();

      json_t* oJson {json_object()};
      valueFacts2Json(oJson, false);
      pushOutMessage(oJson, "valuefacts");
   }

   return done;
}

//***************************************************************************
// Store IO Setup
//***************************************************************************

int HomeCtl::storeIoSetup(json_t* array, long client)
{
   size_t index {0};
   json_t* jObj {};

   json_array_foreach(array, index, jObj)
   {
      int addr = getIntFromJson(jObj, "address");
      const char* type = getStringFromJson(jObj, "type");
      bool state = getBoolFromJson(jObj, "state");
      bool record = getBoolFromJson(jObj, "record");

      tableValueFacts->clear();
      tableValueFacts->setValue("TYPE", type);
      tableValueFacts->setValue("ADDRESS", addr);

      if (!tableValueFacts->find())
         continue;

      tableValueFacts->clearChanged();

      // a deactivated sensor which isn't connected / configured gets 'U' (see updateUnusedState)

      if (isElementSet(jObj, "state"))
      {
         int known {sensors[type][addr].unused};
         bool unused {known == na ? (bool)tableValueFacts->hasValue("STATE", "U") : known == 1};
         tableValueFacts->setValue("STATE", state || record ? "A" : unused ? "U" : "D");
      }
      if (isElementSet(jObj, "record"))
         tableValueFacts->setValue("RECORD", record ? "A" : "D");
      if (isElementSet(jObj, "usrtitle"))
         tableValueFacts->setValue("USRTITLE", getStringFromJson(jObj, "usrtitle"));
      if (isElementSet(jObj, "unit"))
         tableValueFacts->setValue("UNIT", getStringFromJson(jObj, "unit"));
      if (isElementSet(jObj, "groupid"))
         tableValueFacts->setValue("GROUPID", getIntFromJson(jObj, "groupid"));

      if (isElementSet(jObj, "settings"))
         tableValueFacts->setValue("SETTINGS", getStringFromJson(jObj, "settings"));

      if (tableValueFacts->getChanges())
      {
         tableValueFacts->store();
         initSensorByFact(type, addr);
         tell(eloWebSock, "STORED valuefact for %s:%d", type, addr);
      }
   }

   json_t* oJson {json_object()};
   valueFacts2Json(oJson, false);
   pushOutMessage(oJson, "valuefacts", client);

   return replyResult(success, client, "Konfiguration gespeichert");
}

//***************************************************************************
// Store Groups
//***************************************************************************

int HomeCtl::storeGroups(json_t* oObject, long client)
{
   const char* action = getStringFromJson(oObject, "action");

   if (strcmp(action, "store") == 0)
   {
      const json_t* array {json_object_get(oObject, "groups")};
      json_t* jObj {};
      size_t index {0};

      if (!array)
         return fail;

      json_array_foreach(array, index, jObj)
      {
         int id = getIntFromJson(jObj, "id");
         const char* name = getStringFromJson(jObj, "name", "");

         tableGroups->clear();
         tableGroups->setValue("ID", id);

         if (!tableGroups->find())
         {
            tell(eloAlways, "Error: Group (%d) not found!", id);
            continue;
         }

         tableGroups->clearChanged();
         tableGroups->setValue("NAME", name);

         if (tableGroups->getChanges())
         {
            tableGroups->store();
            tell(eloDebugWebSock, "STORED %d - name '%s'", id, name);
         }
      }
   }
   else if (strcmp(action, "add") == 0)
   {
      const char* name = getStringFromJson(oObject, "group");
      tell(eloWebSock, "Add group '%s'", name);

      tableGroups->clear();
      tableGroups->setValue("NAME", name);
      tableGroups->insert();
   }
   else if (strcmp(action, "del") == 0)
   {
      int id = getIntFromJson(oObject, "id");
      tell(eloWebSock, "Delete group '%d'", id);

      tableGroups->clear();
      tableGroups->setValue("ID", id);

      if (!tableGroups->find())
         tell(eloWebSock, "Group not exists, ignoring 'del' request");
      else
      {
         tell(eloWebSock, "Delete group %d", id);
         tableGroups->deleteWhere(" id = '%d'", id);
      }
   }

   performGroups(client);

   return replyResult(success, client, "Konfiguration gespeichert");
}

//***************************************************************************
// Perform Image Config
//***************************************************************************

#include "lib/base64.h"

int HomeCtl::performImageConfig(json_t* obj, long client)
{
   const char* action {getStringFromJson(obj, "action")};

   if (strcmp(action, "delete") == 0)
   {
      const char* path = getStringFromJson(obj, "path");

      if (isEmpty(path) || strncmp(path, "img/", 4) != 0 || strstr(path, ".."))
         return replyResult(fail, client, "Ungültiger Bildpfad '%s'", path ? path : "");

      char* tmp {};
      asprintf(&tmp, "%s/%s", httpPath, path);
      tell(eloAlways, "Deleting image '%s'", tmp);
      removeFile(tmp);
      free(tmp);
   }
   else if (strcmp(action, "upload") == 0)
   {
      const char* name {getStringFromJson(obj, "name")};
      const char* data {getStringFromJson(obj, "data")};
      const char* p {data ? strchr(data, ',') : nullptr};

      if (isEmpty(name) || strchr(name, '/') || strstr(name, ".."))
         return replyResult(fail, client, "Ungültiger Bildname '%s'", name ? name : "");

      if (p)
      {
         // "data:image/png;base64,/9j/4AAQSkZJRg........."

         const char* mediaType {strchr(data, '/')};
         const char* semicolon {mediaType ? strchr(mediaType, ';') : nullptr};

         if (!mediaType || !semicolon || semicolon > p)
            return replyResult(fail, client, "Ungültiger Bild-Header");

         const std::string suffix(mediaType+1, semicolon);

         if (suffix.empty() || suffix.length() > 20 ||
             !std::all_of(suffix.begin(), suffix.end(), [](unsigned char c) { return isalnum(c) || c == '+' || c == '-'; }))
            return replyResult(fail, client, "Ungültiger Bildtyp '%s'", suffix.c_str());

         p++;

         std::string out;
         macaron::Base64::Decode(p, out);

         char* tmp {};
         asprintf(&tmp, "%s/img/user/%s.%s", httpPath, name, suffix.c_str());

         if (out.size())
         {
            storeToFile(tmp, out.c_str(), out.size());
            tell(eloWebSock, "Stored image to '%s' with %zu bytes", tmp, out.size());
         }

         free(tmp);
      }
   }
   else
   {
      return done;
   }

   json_t* oJson {json_array()};
   images2Json(oJson);
   pushOutMessage(oJson, "images", client);

   return done;
}

//***************************************************************************
// Environment 2 Json
//***************************************************************************

int HomeCtl::environment2Json(json_t* obj)
{
   json_object_set_new(obj, "boardType", json_string(gpio->getBoardType().c_str()));

   return done;
}

//***************************************************************************
// Config 2 Json
//***************************************************************************

int HomeCtl::config2Json(json_t* obj)
{
   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());

   for (bool f = selectAllConfig->find(); f; f = selectAllConfig->fetch())
   {
      if (!deconzAvailable && tableConfig->hasValue("CATEGORY", "DECONZ"))     // make switch DECONZ not set
         continue;

      if (!freeAtHomeAvailable && tableConfig->hasValue("CATEGORY", "free@home"))   // make switch FREEATHOME not set
         continue;

      json_object_set_new(obj, tableConfig->getStrValue("NAME"), json_string(tableConfig->getStrValue("VALUE")));
   }

   selectAllConfig->freeResult();

   // not a config item - language of the system (LANG), used by the help with 'helpLanguage' Automatisch

   const char* locale {setlocale(LC_MESSAGES, nullptr)};
   json_object_set_new(obj, "systemLanguage", json_string(locale && strncmp(locale, "de", 2) == 0 ? "de" : "en"));

   // not a config item - the tab 'Aktivitäten' is offered when the Garmin login exists

   json_object_set_new(obj, "garminAvailable", json_string(garminConfigured() ? "1" : "0"));

   // not a config item - the setup page 'HASP Panel' is offered with the make switch HASP

   json_object_set_new(obj, "haspAvailable", json_string(haspAvailable ? "1" : "0"));

   // not a config item - the setup page 'Zigbee' is offered with the make switch DECONZ

   json_object_set_new(obj, "deconzAvailable", json_string(deconzAvailable ? "1" : "0"));

   // not a config item - the setup page 'dnsmasq' is offered if its DHCP server is configured

   json_object_set_new(obj, "dnsmasqAvailable", json_string(dnsmasqAvailable() ? "1" : "0"));

   return done;
}

//***************************************************************************
// Config Details 2 Json
//***************************************************************************

int HomeCtl::configDetails2Json(json_t* obj)
{
   struct ConfigItem
   {
      std::string name;
      ConfigItemType type;
      std::string kind;
      std::string category;
      std::string title;
      std::string description;
      std::string value;
   };

   // first read the items, configChoice2json() below may use the tables again

   std::vector<ConfigItem> items;

   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());

   for (bool f = selectAllConfig->find(); f; f = selectAllConfig->fetch())
   {
      if (tableConfig->hasValue("INTERNAL", "Y"))
         continue;

      if (!haspAvailable && tableConfig->hasValue("CATEGORY", "HASP Panel"))   // make switch HASP not set
         continue;

      if (!deconzAvailable && tableConfig->hasValue("CATEGORY", "DECONZ"))     // make switch DECONZ not set
         continue;

      if (!freeAtHomeAvailable && tableConfig->hasValue("CATEGORY", "free@home"))   // make switch FREEATHOME not set
         continue;

      items.push_back({tableConfig->getStrValue("NAME"),
                       (ConfigItemType)tableConfig->getIntValue("TYPE"),
                       tableConfig->getStrValue("KIND"),
                       tableConfig->getStrValue("CATEGORY"),
                       tableConfig->getStrValue("TITLE"),
                       tableConfig->getStrValue("DESCRIPTION"),
                       tableConfig->getStrValue("VALUE")});
   }

   selectAllConfig->freeResult();

   for (const auto& it : items)
   {
      json_t* oDetail {json_object()};
      json_array_append_new(obj, oDetail);

      json_object_set_new(oDetail, "name", json_string(it.name.c_str()));
      json_object_set_new(oDetail, "type", json_integer(it.type));
      json_object_set_new(oDetail, "kind", json_string(it.kind.c_str()));
      json_object_set_new(oDetail, "category", json_string(it.category.c_str()));
      json_object_set_new(oDetail, "title", json_string(it.title.c_str()));
      json_object_set_new(oDetail, "description", json_string(it.description.c_str()));
      json_object_set_new(oDetail, "value", json_string(it.value.c_str()));

      // the link to the help page is taken from the definition (config.c)

      auto def = std::find_if(configuration.begin(), configuration.end(),
                              [&it](const ConfigItemDef& d) { return d.name == it.name; });

      if (def != configuration.end() && !def->help.empty())
         json_object_set_new(oDetail, "help", json_string(def->help.c_str()));

      if (it.type == ctChoice || it.type == ctMultiSelect || it.type == ctBitSelect)
         configChoice2json(oDetail, it.name.c_str());
      else if (it.type == ctComboChoice)
         json_object_set_new(oDetail, "options", comboHistory(it.name.c_str()));    // [{value, label}]
   }

   return done;
}

//***************************************************************************
// ComboChoice (ctComboChoice) - a text input with the values stored before as suggestions;
//   they are kept as [{"value": .., "label": ..}] in the internal config item '<name>History'.
//   The label is resolved by the WEBIF (setup.js, comboLabelResolvers - e.g. the Windy spot
//   name for its id) and reported with the action 'label', the daemon doesn't block for it
//***************************************************************************

HomeCtl::ConfigItemType HomeCtl::configItemType(const char* name)
{
   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());
   tableConfig->setValue("NAME", name);

   ConfigItemType type {tableConfig->find() ? (ConfigItemType)tableConfig->getIntValue("TYPE") : ctString};
   tableConfig->reset();

   return type;
}

std::string HomeCtl::configItemKind(const char* name)
{
   tableConfig->clear();
   tableConfig->setValue("OWNER", myName());
   tableConfig->setValue("NAME", name);

   std::string kind {tableConfig->find() ? tableConfig->getStrValue("KIND") : ""};
   tableConfig->reset();

   return kind;
}

json_t* HomeCtl::comboHistory(const char* name)
{
   std::string history;
   getConfigItem((std::string(name) + "History").c_str(), history, "");

   json_t* jHistory {history.empty() ? nullptr : jsonLoad(history.c_str(), 0, true)};

   if (!json_is_array(jHistory))
   {
      if (jHistory)
         json_decref(jHistory);

      jHistory = json_array();
   }

   return jHistory;
}

int HomeCtl::comboHistoryStore(const char* name, json_t* jHistory)
{
   std::string key {std::string(name) + "History"};
   char* dump {json_dumps(jHistory, JSON_COMPACT | JSON_ENSURE_ASCII)};

   // kind 'I' (internal): an item of kind 'N' which isn't part of the configuration definition (config.c)
   //   is removed as obsolete at the start, the suggestions were lost on every restart;
   //   the kind is also set on update to repair the items stored with 'N' before

   if (!configItemExists(key.c_str()))
      addConfigItem(key.c_str(), ctText, dump, "I", true /*internal*/, "", key.c_str(), "");
   else
      setConfigItem(key.c_str(), dump, "I");

   free(dump);

   return done;
}

int HomeCtl::comboHistoryAdd(const char* name, const char* value)
{
   if (isEmpty(value))
      return done;

   json_t* jHistory {comboHistory(name)};
   size_t i {0};
   json_t* jItem {};

   json_array_foreach(jHistory, i, jItem)
   {
      if (strcmp(getStringFromJson(jItem, "value", ""), value) == 0)
      {
         json_decref(jHistory);
         return done;                       // known
      }
   }

   json_t* jNew {json_object()};
   json_object_set_new(jNew, "value", json_string(value));
   json_object_set_new(jNew, "label", json_string(value));      // until the WEBIF reports a label
   json_array_append_new(jHistory, jNew);
   comboHistoryStore(name, jHistory);
   json_decref(jHistory);

   tell(eloAlways, "Info: Remembered '%s' for '%s'", value, name);

   return done;
}

int HomeCtl::comboHistoryLabel(const char* name, const char* value, const char* label)
{
   if (isEmpty(value) || isEmpty(label))
      return done;

   json_t* jHistory {comboHistory(name)};
   size_t i {0};
   json_t* jItem {};
   bool changed {false};

   json_array_foreach(jHistory, i, jItem)
   {
      if (strcmp(getStringFromJson(jItem, "value", ""), value) == 0 && strcmp(getStringFromJson(jItem, "label", ""), label) != 0)
      {
         json_object_set_new(jItem, "label", json_string(label));
         changed = true;
      }
   }

   if (changed)
   {
      comboHistoryStore(name, jHistory);
      tell(eloAlways, "Info: Label of '%s' for '%s' is '%s'", value, name, label);
   }

   json_decref(jHistory);

   return done;
}

int HomeCtl::comboHistoryForget(const char* name, const char* value)
{
   json_t* jHistory {comboHistory(name)};
   json_t* jKept {json_array()};
   size_t i {0};
   json_t* jItem {};

   json_array_foreach(jHistory, i, jItem)
      if (strcmp(getStringFromJson(jItem, "value", ""), value) != 0)
         json_array_append(jKept, jItem);

   comboHistoryStore(name, jKept);
   json_decref(jKept);
   json_decref(jHistory);

   return done;
}

//***************************************************************************
// Config Choice to Json
//***************************************************************************

int HomeCtl::configChoice2json(json_t* obj, const char* name)
{
   if (strcmp(name, "eloquence") == 0)
   {
      json_t* oArray {json_array()};

      for (int i = 0; Elo::eloquences[i]; i++)
         json_array_append_new(oArray, json_string(Elo::eloquences[i]));

      json_object_set_new(obj, "options", oArray);
   }
   else if (strcmp(name, "homeMaticBridge") == 0)
   {
      json_t* oArray {json_array()};
      json_array_append_new(oArray, json_string("Aus"));
      json_array_append_new(oArray, json_string("Node-RED"));
      json_array_append_new(oArray, json_string("hmmqtt"));
      json_object_set_new(obj, "options", oArray);
   }
   else if (strcmp(name, "helpLanguage") == 0)
   {
      json_t* oArray {json_array()};
      json_array_append_new(oArray, json_string("Automatisch"));
      json_array_append_new(oArray, json_string("Deutsch"));
      json_array_append_new(oArray, json_string("English"));
      json_object_set_new(obj, "options", oArray);
   }
   else if (strcmp(name, "style") == 0)
   {
      FileList options;
      int count {0};

      if (getFileList(httpPath, DT_REG, "css", false, &options, count) == success)
      {
         json_t* oArray {json_array()};

         for (const auto& opt : options)
         {
            if (strncmp(opt.name.c_str(), "stylesheet-", strlen("stylesheet-")) != 0)
               continue;

            char* p = strdup(strchr(opt.name.c_str(), '-'));

            if (!p)
            {
               tell(eloAlways, "Fatal: Out of memory");
               break;
            }

            *(strrchr(p, '.')) = '\0';
            json_array_append_new(oArray, json_string(p+1));
            free(p);
         }

         json_object_set_new(obj, "options", oArray);
      }
   }
   else if (strcmp(name, "schema") == 0)
   {
      FileList options;
      int count {0};
      char* path {};

      // the pictures of the schema: img/schema/schema-<name>.png or .svg, offered with the extension

      asprintf(&path, "%s/img/schema", httpPath);

      if (getFileList(path, DT_REG, "png svg", false, &options, count) == success)
      {
         json_t* oArray {json_array()};

         sortFileList(options);

         for (const auto& opt : options)
         {
            if (strncmp(opt.name.c_str(), "schema-", strlen("schema-")) != 0)
               continue;

            json_array_append_new(oArray, json_string(opt.name.c_str() + strlen("schema-")));
         }

         json_array_append_new(oArray, json_string(""));
         json_object_set_new(obj, "options", oArray);
      }

      free(path);
   }
   else if (strcmp(name, "instanceIcon") == 0)
   {
      FileList options;
      int count {0};
      char* path ;

      asprintf(&path, "%s/img", httpPath);

      if (getFileList(path, DT_REG, "png", false, &options, count) == success)
      {
         json_t* oArray {json_array()};

         for (const auto& opt : options)
            json_array_append_new(oArray, json_string(opt.name.c_str()));

         json_object_set_new(obj, "options", oArray);
      }

      free(path);
   }
   else if (strcmp(name, "background") == 0)
   {
      FileList options;
      int count {0};
      char* path {};

      json_array_append_new(obj, json_string(""));

      asprintf(&path, "%s/img/backgrounds", httpPath);

      if (getFileList(path, DT_REG, nullptr, true, &options, count) == success)
      {
         sortFileList(options);

         json_t* oArray {json_array()};
         json_object_set_new(obj, "options", oArray);
         json_array_append_new(oArray, json_string(""));

         for (const auto& img : options)
         {
            char* imgPath {};
            asprintf(&imgPath, "%s/%s", img.path.c_str()+strlen(httpPath)+1, img.name.c_str());
            json_array_append_new(oArray, json_string(imgPath));
            free(imgPath);
         }
      }

      free(path);
   }
   else if (strcmp(name, "p4Schema") == 0)
   {
      // the pictures of the schema of the heating: img/p4/schema/schema-<name>.png or .svg, offered with the extension

      FileList options;
      int count {0};
      char* path {};

      asprintf(&path, "%s/img/p4/schema", httpPath);

      if (getFileList(path, DT_REG, "png svg", false, &options, count) == success)
      {
         json_t* oArray {json_array()};

         sortFileList(options);

         for (const auto& opt : options)
         {
            std::string n {opt.name};

            if (n.rfind("schema-", 0) != 0 || n.length() < 12)
               continue;

            json_array_append_new(oArray, json_string(n.substr(7).c_str()));
         }

         json_object_set_new(obj, "options", oArray);
      }

      free(path);
   }
   else if (strcmp(name, "p4HeatingType") == 0)
   {
      // the pictures of the heating types: img/p4/type/heating-<type>.png

      FileList options;
      int count {0};
      char* path {};

      asprintf(&path, "%s/img/p4/type", httpPath);

      if (getFileList(path, DT_REG, "png", false, &options, count) == success)
      {
         json_t* oArray {json_array()};

         for (const auto& opt : options)
         {
            std::string n {opt.name};

            if (n.rfind("heating-", 0) != 0 || n.length() < 13)
               continue;

            json_array_append_new(oArray, json_string(n.substr(8, n.length() - 12).c_str()));
         }

         json_object_set_new(obj, "options", oArray);
      }

      free(path);
   }
   else if (strcmp(name, "hiddenCategories") == 0)
   {
      // the categories of the setup page which can be hidden, not 'Daemon' (holds this item)
      //   and not 'User Defined' (its '+' adds items)

      std::vector<std::string> categories;

      tableConfig->clear();
      tableConfig->setValue("OWNER", myName());

      for (bool f = selectAllConfig->find(); f; f = selectAllConfig->fetch())
      {
         std::string category {tableConfig->getStrValue("CATEGORY")};

         if (tableConfig->hasValue("INTERNAL", "Y") || category.empty() || category == "Daemon" || category == "User Defined")
            continue;

         if (!haspAvailable && category == "HASP Panel")
            continue;

         if (!deconzAvailable && category == "DECONZ")
            continue;

         if (!freeAtHomeAvailable && category == "free@home")
            continue;

         if (std::find(categories.begin(), categories.end(), category) == categories.end())
            categories.push_back(category);
      }

      selectAllConfig->freeResult();

      json_t* oArray {json_array()};

      for (const auto& category : categories)
         json_array_append_new(oArray, json_string(category.c_str()));

      json_object_set_new(obj, "options", oArray);
   }

   return done;
}

//***************************************************************************
// User Details 2 Json
//***************************************************************************

int HomeCtl::userDetails2Json(json_t* obj)
{
   for (bool f = selectAllUser->find(); f; f = selectAllUser->fetch())
   {
      json_t* oDetail {json_object()};
      json_array_append_new(obj, oDetail);

      json_object_set_new(oDetail, "user", json_string(tableUsers->getStrValue("USER")));
      json_object_set_new(oDetail, "rights", json_integer(tableUsers->getIntValue("RIGHTS")));
   }

   selectAllUser->freeResult();

   return done;
}

//***************************************************************************
// Value Types 2 Json
//   the types of the value facts (ordered by type, case insensitive), title and symbol by the
//   'valueTypes' of the widget defaults
//***************************************************************************

int HomeCtl::valueTypes2Json(json_t* obj)
{
   auto lessNoCase = [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; };
   std::set<std::string,decltype(lessNoCase)> types(lessNoCase);

   tableValueFacts->clear();

   for (bool f = selectAllValueFacts->find(); f; f = selectAllValueFacts->fetch())
      types.insert(tableValueFacts->getStrValue("TYPE"));

   selectAllValueFacts->freeResult();

   for (const auto& type : types)
   {
      json_t* oData {json_object()};
      json_array_append_new(obj, oData);

      json_object_set_new(oData, "type", json_string(type.c_str()));
      json_object_set_new(oData, "title", json_string(getTitleOfType(type.c_str())));
      json_object_set_new(oData, "symbol", json_string(getSymbolOfType(type.c_str())));
   }

   return done;
}

//***************************************************************************
// Value Facts 2 Json
//***************************************************************************

int HomeCtl::valueFacts2Json(json_t* obj, bool filterActive)
{
   tableValueFacts->clear();

   for (bool f = selectAllValueFacts->find(); f; f = selectAllValueFacts->fetch())
   {
      if (filterActive && !tableValueFacts->hasValue("STATE", "A"))
         continue;

      char* key {};
      myString type {tableValueFacts->getStrValue("TYPE")};
      long address {tableValueFacts->getIntValue("ADDRESS")};
      asprintf(&key, "%s:0x%02lx", type.c_str(), tableValueFacts->getIntValue("ADDRESS"));
      json_t* oData {json_object()};
      json_object_set_new(obj, key, oData);
      free(key);

      json_object_set_new(oData, "address", json_integer(address));
      json_object_set_new(oData, "type", json_string(type.c_str()));
      json_object_set_new(oData, "state", json_boolean(tableValueFacts->hasValue("STATE", "A")));
      json_object_set_new(oData, "unused", json_boolean(tableValueFacts->hasValue("STATE", "U")));   // not connected / configured
      json_object_set_new(oData, "record", json_boolean(tableValueFacts->hasValue("RECORD", "A")));
      json_object_set_new(oData, "name", json_string(tableValueFacts->getStrValue("NAME")));
      json_object_set_new(oData, "title", json_string(tableValueFacts->getStrValue("TITLE")));
      json_object_set_new(oData, "usrtitle", json_string(tableValueFacts->getStrValue("USRTITLE")));

      if (type == "DZL" || type == "DZS")
      {
         std::string mac {deconz.macOf(type.c_str(), address)};

         if (!mac.empty())
            json_object_set_new(oData, "mac", json_string(mac.c_str()));
      }
      json_object_set_new(oData, "unit", json_string(tableValueFacts->getStrValue("UNIT")));
      json_object_set_new(oData, "rights", json_integer(tableValueFacts->getIntValue("RIGHTS")));
      json_object_set_new(oData, "options", json_integer(tableValueFacts->getIntValue("OPTIONS")));

      if (!tableValueFacts->getValue("PARAMETER")->isEmpty())
      {
         json_t* o = jsonLoad(tableValueFacts->getStrValue("PARAMETER"));
         json_object_set_new(oData, "parameter", o);
      }

      if (sensors.find(type) != sensors.end())
      {
         // tell(eloAlways, "'%s0x%02lx': outputModes (%d)",type.c_str(), address, sensors[type][address].outputModes);
         json_object_set_new(oData, "outputModes", json_integer(sensors[type][address].outputModes));
         json_object_set_new(oData, "mode", json_integer(sensors[type][address].mode));
      }

      // capabilities of the type (actors.h) - the WEBIF asks them instead of the type

      json_object_set_new(oData, "dim", json_boolean(isSingleLight(type) || isBlind(type)));

      if (isLight(type))
         json_object_set_new(oData, "light", json_true());
      if (hasCap(type, acGroup))
         json_object_set_new(oData, "lightGroup", json_true());
      if (isBlind(type))
         json_object_set_new(oData, "blind", json_true());
      if (isRuleSource(type))
         json_object_set_new(oData, "ruleSource", json_true());
      if (tableValueFacts->getIntValue("RIGHTS") & urControl && isSwitchable(type, address))
         json_object_set_new(oData, "switchable", json_true());      // also by the HTTP interface (webapi.c)

      if (type == "AI" || type.starts_with("ADS"))
      {
         json_object_set_new(oData, "calPointA", json_real(aiSensorConfig[type][address].calPointA));
         json_object_set_new(oData, "calPointB", json_real(aiSensorConfig[type][address].calPointB));
         json_object_set_new(oData, "calPointValueA", json_real(aiSensorConfig[type][address].calPointValueA));
         json_object_set_new(oData, "calPointValueB", json_real(aiSensorConfig[type][address].calPointValueB));
         json_object_set_new(oData, "round", json_real(aiSensorConfig[type][address].round));
         json_object_set_new(oData, "cutBelow", json_real(aiSensorConfig[type][address].cutBelow));
      }
      else
      {
         if (!tableValueFacts->getValue("SETTINGS")->isEmpty())
         {
            json_t* o {jsonLoad(tableValueFacts->getStrValue("SETTINGS"), 0, true)};
            if (o)
               json_object_set_new(oData, "settings", o);
            else
               tell(eloAlways, "Ignoring invalid JSON in settings config of '%s:0x%lx'", type.c_str(), address);
         }
      }

      if (!tableValueFacts->getValue("CHOICES")->isNull())
         json_object_set_new(oData, "choices", json_string(tableValueFacts->getStrValue("CHOICES")));

      // widget in valuefacts only used for list view!
      //  until it don't access the dashboardwidgets
      //  -> #TODO get this data from dashboardwidgets.widgetopts by a own table ROW (e.g. with dashboardid = -1 for LIST)

      json_t* jDefaults {json_object()};
      json_object_set_new(oData, "widget", jDefaults);

      const char* title {!tableValueFacts->getValue("USRTITLE")->isEmpty() ? tableValueFacts->getStrValue("USRTITLE") : tableValueFacts->getStrValue("NAME")};

      widgetDefaults2Json(jDefaults, type.c_str(),
                          tableValueFacts->getStrValue("UNIT"),
                          title,
                          tableValueFacts->getIntValue("ADDRESS"));

      // tableGroups->clear();
      // tableGroups->setValue("ID", tableValueFacts->getIntValue("GROUPID"));

      // if (tableGroups->find())
      // {
      //    json_object_set_new(oData, "groupid", json_integer(tableGroups->getIntValue("ID")));
      //    json_object_set_new(oData, "group", json_string(tableGroups->getStrValue("NAME")));
      // }

      // tableGroups->reset();
   }

   selectAllValueFacts->freeResult();

   return done;
}

//***************************************************************************
// Dashboards 2 Json
//***************************************************************************

int HomeCtl::dashboards2Json(json_t* obj, long client)
{
   // only the dashboards the user has the right for (option 'rights', default urView)

   uint rights {urNone};

   if (auto it {wsClients.find((void*)client)}; it != wsClients.end())
      rights = it->second.rights;

   tableDashboards->clear();

   for (bool f = selectDashboards->find(); f; f = selectDashboards->fetch())
   {
      json_t* oOpts {!tableDashboards->getValue("OPTS")->isEmpty() ? jsonLoad(tableDashboards->getStrValue("OPTS")) : nullptr};
      uint required {(uint)getIntFromJson(oOpts, "rights", urView)};

      if (!(rights & (required ? required : (uint)urView)))
      {
         json_decref(oOpts);
         continue;
      }

      json_t* oDashboard {json_object()};
      char* tmp {};

      asprintf(&tmp, "%ld", tableDashboards->getIntValue("ID"));
      json_object_set_new(obj, tmp, oDashboard);
      free(tmp);
      json_object_set_new(oDashboard, "title", json_string(tableDashboards->getStrValue("TITLE")));
      json_object_set_new(oDashboard, "symbol", json_string(tableDashboards->getStrValue("SYMBOL")));
      json_object_set_new(oDashboard, "order", json_integer(tableDashboards->getIntValue("ORDER")));
      json_object_set_new(oDashboard, "group", json_integer(tableDashboards->getIntValue("GROUP")));

      if (oOpts)
         json_object_set_new(oDashboard, "options", oOpts);

      json_t* oWidgets {json_object()};
      json_object_set_new(oDashboard, "widgets", oWidgets);

      tableDashboardWidgets->clear();
      tableDashboardWidgets->setValue("DASHBOARDID", tableDashboards->getIntValue("ID"));

      for (bool w = selectDashboardWidgetsFor->find(); w; w = selectDashboardWidgetsFor->fetch())
      {
         char* key {};
         asprintf(&key, "%s:0x%02lx", tableDashboardWidgets->getStrValue("TYPE"), tableDashboardWidgets->getIntValue("ADDRESS"));
         json_t* oWidgetOpts = jsonLoad(tableDashboardWidgets->getStrValue("WIDGETOPTS"));
         json_object_set_new(oWidgets, key, oWidgetOpts);
         free(key);
      }

      selectDashboardWidgetsFor->freeResult();
   }

   selectDashboards->freeResult();

   return done;
}
//***************************************************************************
// HTML Widgets 2 Json
//   { "<id>": { "name", "kind", "code", "css", "readonly", "parameters": {...} }, ... }
//***************************************************************************

int HomeCtl::htmlWidgets2Json(json_t* obj)
{
   tableHtmlWidgets->clear();

   for (bool f = selectAllHtmlWidgets->find(); f; f = selectAllHtmlWidgets->fetch())
   {
      json_t* oSnippet {json_object()};
      char* tmp {};

      asprintf(&tmp, "%ld", tableHtmlWidgets->getIntValue("ID"));
      json_object_set_new(obj, tmp, oSnippet);
      free(tmp);

      json_object_set_new(oSnippet, "name", json_string(tableHtmlWidgets->getStrValue("NAME")));
      json_object_set_new(oSnippet, "kind", json_string(tableHtmlWidgets->getStrValue("KIND")));
      json_object_set_new(oSnippet, "code", json_string(tableHtmlWidgets->getStrValue("CODE")));
      json_object_set_new(oSnippet, "css", json_string(tableHtmlWidgets->getStrValue("CSS")));
      json_object_set_new(oSnippet, "readonly", json_boolean(tableHtmlWidgets->getIntValue("READONLY") == 1));

      json_t* oParameters {jsonLoad(tableHtmlWidgets->getStrValue("PARAMETERS"), 0, true)};
      json_object_set_new(oSnippet, "parameters", json_is_object(oParameters) ? oParameters : json_object());

      if (oParameters && !json_is_object(oParameters))
         json_decref(oParameters);
   }

   selectAllHtmlWidgets->freeResult();

   return done;
}

//***************************************************************************
// Groups 2 Json
//***************************************************************************

int HomeCtl::groups2Json(json_t* obj)
{
   tableGroups->clear();

   for (bool f = selectAllGroups->find(); f; f = selectAllGroups->fetch())
   {
      json_t* oData {json_object()};
      json_array_append_new(obj, oData);

      json_object_set_new(oData, "id", json_integer((ulong)tableGroups->getIntValue("ID")));
      json_object_set_new(oData, "name", json_string(tableGroups->getStrValue("NAME")));
   }

   selectAllGroups->freeResult();

   return done;
}

//***************************************************************************
// Commands 2 Json
//***************************************************************************

int HomeCtl::commands2Json(json_t* obj)
{
   // icon / groupIcon: Material Design Icons, style: optional accent of the card (Warn, Fire), see commands.js / commands.css

   auto add = [obj](const char* title, const char* cmd, const char* description, const char* icon,
                    const char* group, const char* groupIcon, const char* style = nullptr)
   {
      json_t* jCommand {json_object()};
      json_array_append_new(obj, jCommand);
      json_object_set_new(jCommand, "title", json_string(title));
      json_object_set_new(jCommand, "cmd", json_string(cmd));
      json_object_set_new(jCommand, "description", json_string(description));
      json_object_set_new(jCommand, "icon", json_string(icon));
      json_object_set_new(jCommand, "group", json_string(group));
      json_object_set_new(jCommand, "groupIcon", json_string(groupIcon));

      if (style)
         json_object_set_new(jCommand, "style", json_string(style));
   };

   add("Reset Peaks", "peaks", "Peaks zurücksetzen", "mdi-chart-bell-curve-cumulative", "Allgemein", "mdi-cog-outline");
   add("Test Mail", "testmail", "Test Mail an den Status Mail Empfänger senden", "mdi-email-fast-outline", "Allgemein", "mdi-cog-outline");

   if (p4Enabled)       // like the menu button of the S 3200
   {
      add("Test Status Mail", "p4statemail", "Status Mail der Heizung mit dem aktuellen Zustand an den Status Mail Empfänger senden",
          "mdi-fire", "Heizung S 3200", "mdi-fire-circle", "Fire");
      add("Test Störungs Mail", "p4errormail", "Störungs Mail der Heizung mit den letzten 5 Fehlern an den Fehler Mail Empfänger senden (zählt nicht als gemailt)",
          "mdi-alert-octagon-outline", "Heizung S 3200", "mdi-fire-circle", "Warn");
   }

   return done;
}

//***************************************************************************
// Syslogs 2 Json
//***************************************************************************

int HomeCtl::syslogs2Json(json_t* obj)
{
   FileList syslogs;
   int count {0};

   if (getFileList("/var/log/", DT_REG_LNK, "log", false, &syslogs, count) == success)
   {
      for (const auto& opt : syslogs)
      {
         json_t* jLog {json_object()};
         json_array_append_new(obj, jLog);
         // json_object_set_new(jLog, "file", json_string(opt.path.c_str()));
         json_object_set_new(jLog, "name", json_string(opt.name.c_str()));
      }
   }

   return done;
}

//***************************************************************************
// Perform Command
//***************************************************************************

int HomeCtl::performCommand(json_t* obj, long client)
{
   std::string what = getStringFromJson(obj, "what");

   if (what == "peak")
   {
      const char* type = getStringFromJson(obj, "type");
      uint address = getIntFromJson(obj, "address");
      tell(eloAlways, "Reset peak of '%s:0x%02x", type, address);
      tablePeaks->deleteWhere("type = '%s' and address = 0x%02x", type, address);
   }
   else if (what == "peaks")
   {
      tablePeaks->truncate();
      setConfigItem("peakResetAt", l2pTime(time(0)).c_str());

      json_t* oJson {json_object()};
      config2Json(oJson);
      pushOutMessage(oJson, "config", client);
   }
   else if (what == "testmail")
      performTestMail(obj, client);
   else if (what == "p4statemail" || what == "p4errormail")
      return p4SendTestMail(what == "p4errormail", client);
   else if (what == "sensorjson")
   {
      // the last raw message (JSON) a sensor got its value from - for the info dialog

      const char* type {getStringFromJson(obj, "type", "")};
      uint address {(uint)getIntFromJson(obj, "address", 0)};
      json_t* oJson {json_object()};

      json_object_set_new(oJson, "type", json_string(type));
      json_object_set_new(oJson, "address", json_integer(address));

      if (sensors.count(type) && sensors[type].count(address))
      {
         json_object_set_new(oJson, "topic", json_string(sensors[type][address].lastTopic.c_str()));
         json_object_set_new(oJson, "time", json_integer(sensors[type][address].lastJsonAt));
         json_object_set_new(oJson, "json", json_string(sensors[type][address].lastJson.c_str()));
      }

      return pushOutMessage(oJson, "sensorjson", client);
   }
   else if (what == "nextactions")
   {
      // the next actions of the time control of an output / actor - for the info dialog (tab 'Regeln')

      json_t* oJson {json_object()};
      nextTimeActions2Json(getStringFromJson(obj, "type", ""), (uint)getIntFromJson(obj, "address", 0), oJson);

      return pushOutMessage(oJson, "nextactions", client);
   }
   else
      return fail;

   return replyResult(success, client, "success");
}

//***************************************************************************
// Widget Types 2 Json
//***************************************************************************

int HomeCtl::widgetTypes2Json(json_t* obj)
{
   for (int type = wtUnknown+1; type < wtCount; type++)
   {
      if (type == wtTimer || type == wtWeather)     // HASP only, see haspWidgetTypes2Json()
         continue;

      json_object_set_new(obj, toName((WidgetType)type), json_integer(type));
   }

   return done;
}

//***************************************************************************
// Daemon Status 2 Json
//***************************************************************************

int HomeCtl::daemonState2Json(json_t* obj)
{
   double averages[3] {0.0, 0.0, 0.0};
   char d[100];

   toElapsed(time(0)-startedAt, d);
   getloadavg(averages, 3);

   json_object_set_new(obj, "state", json_integer(success));
   json_object_set_new(obj, "systime", json_integer(time(0)));
   json_object_set_new(obj, "version", json_string(daemonVersion));
   json_object_set_new(obj, "devel", json_boolean(develInstance));     // development instance (DEVEL_INSTANCE)
   json_object_set_new(obj, "runningsince", json_string(d));
   json_object_set_new(obj, "average0", json_real(averages[0]));
   json_object_set_new(obj, "average1", json_real(averages[1]));
   json_object_set_new(obj, "average2", json_real(averages[2]));

   // things in the setup which need attention (the WEBIF marks the tab 'Setup'):
   //   active alerts with a sensor which doesn't exist (they are never checked)

   json_t* jAttention {json_array()};
   std::vector<std::pair<std::string,int>> alerts;

   tableSensorAlert->clear();

   for (bool f = selectAllSensorAlerts->find(); f; f = selectAllSensorAlerts->fetch())
      if (tableSensorAlert->hasValue("STATE", "A"))
         alerts.push_back({ tableSensorAlert->getStrValue("TYPE"), (int)tableSensorAlert->getIntValue("ADDRESS") });

   selectAllSensorAlerts->freeResult();

   for (const auto& [type, address] : alerts)
   {
      tableValueFacts->clear();
      tableValueFacts->setValue("TYPE", type.c_str());
      tableValueFacts->setValue("ADDRESS", address);

      if (!tableValueFacts->find())
      {
         json_t* jItem {json_object()};
         json_object_set_new(jItem, "page", json_string("alerts"));
         json_object_set_new(jItem, "text", json_string(("Alert für unbekannten Sensor " + type + ":" + std::to_string(address)).c_str()));
         json_array_append_new(jAttention, jItem);
      }

      tableValueFacts->reset();
   }

   json_object_set_new(obj, "attention", jAttention);

   return done;
}

//***************************************************************************
// Sensor Value 2 Json
//   the value fields (value, text, battery, image, color) for an 'update' of a single
//   sensor - the WEBIF replaces the whole sensor object, without them e.g. 'value' is undefined
//***************************************************************************

int HomeCtl::sensorValue2Json(json_t* obj, const char* type, uint address)
{
   const SensorData& sensor {sensors[type][address]};

   if (sensor.kind == "status")
      json_object_set_new(obj, "value", json_integer(sensor.state));
   else if (sensor.kind == "value")
      json_object_set_new(obj, "value", json_real(sensor.value));

   if (!sensor.text.empty())
      json_object_set_new(obj, "text", json_string(sensor.text.c_str()));

   if (sensor.battery != na)
      json_object_set_new(obj, "battery", json_integer(sensor.battery));

   if (!sensor.image.empty())
      json_object_set_new(obj, "image", json_string(sensor.image.c_str()));

   if (!sensor.color.empty())
      json_object_set_new(obj, "color", json_string(sensor.color.c_str()));

   return done;
}

//***************************************************************************
// Check Sensor Timeout
//   invalidate the sensor if it is without data for too long,
//   returns the seconds without data until it is invalid (0 = never)
//***************************************************************************

int HomeCtl::checkSensorTimeout(const char* type, uint address)
{
   // at least one update / 2 minutes!
   //  #TODO - sensoren sollten ihren intervall und/oder einen timeout anmelden
   //          Beispiel: sie liefern "nextUpdate" : "<time>"
   //                    diese wird dann hier zum valid check verwendet

   //  'timeout' - seconds without data until the sensor is invalid (0 = never), info dialog of the WEBIF

   int timeout {0};

   if (strcmp(type, "GPIO") == 0 && sensors[type][address].fct == "out")
      ;
   else if (strcmp(type, "SCN") == 0)
      ;                                  // scenes get data only when started / ended - always valid
   else if (strcmp(type, "HASP") == 0)
      ;                                  // valid while the panel is online (LWT, haspUpdateSensor())
   else if (strcmp(type, "WEA") == 0)
      ; // valid ist bereits korrekt gesetzt
   else if (strcmp(type, "SUN") == 0)
      ;                                  // updated only once a day
   else if (strcmp(type, "PRES") == 0)
   {
      timeout = 5*tmeSecondsPerMinute;   // updated once a minute by the alive check (presenceUpdate())

      if (sensors[type][address].last() < time(0) - timeout)
         sensors[type][address].invalidate();
   }
   else if (isBlind(type))
      ;
   else if (strncmp(type, "FH", 2) == 0)
      ;                                  // free@home: data by events only (websocket), always valid
   else if (strcmp(type, "DZS") == 0 || strncmp(type, "DZL", 3) == 0)
   {
      // measuring sensors - deconzCheckOutdated()

      const std::string& unit {sensors[type][address].unit};

      if (strcmp(type, "DZS") == 0 && isDeconzMeasuring(unit))
         timeout = deconzMaxAge;
   }
   else if (strncmp(type, "P4", 2) == 0)
   {
      timeout = 10*tmeSecondsPerMinute;

      if (sensors[type][address].last() < time(0) - timeout)
         sensors[type][address].invalidate();
   }
   else if (strcmp(type, "CV") == 0)
   {
      // a script with watch() runs only on changes - an old result stays valid as long as its sources are valid

      timeout = 2*tmeSecondsPerMinute;

      if (sensors[type][address].last() >= time(0) - timeout)
         ;
      else if (sensors[type][address].last() && luaSourcesValid(type, address))
         sensors[type][address].markValid();
      else
         sensors[type][address].invalidate();
   }
   else if (sensors[type][address].maxAge > 0)
      timeout = sensors[type][address].maxAge;   // MQTT sensors with 'maxage' (e.g. tpms) - mqttCheckOutdated()
   else
   {
      timeout = 2*tmeSecondsPerMinute;

      if (sensors[type][address].last() < time(0) - timeout)
         sensors[type][address].invalidate();
   }

   return timeout;
}

//***************************************************************************
// Sensor 2 Json
//***************************************************************************

int HomeCtl::sensor2Json(json_t* obj, const char* type, uint address)
{
   json_object_set_new(obj, "address", json_integer(address));
   json_object_set_new(obj, "type", json_string(type));
   json_object_set_new(obj, "working", json_boolean(sensors[type][address].working));
   json_object_set_new(obj, "last", json_integer(sensors[type][address].last()));
   json_object_set_new(obj, "changedAt", json_integer(sensors[type][address].changedAt()));
   json_object_set_new(obj, "hasjson", json_boolean(!sensors[type][address].lastJson.empty()));
   json_object_set_new(obj, "state", json_boolean(sensors[type][address].state));   // e.g. the presence of a motion sensor (its 'value' stays)

   // optional peak

   tablePeaks->clear();
   tablePeaks->setValue("TYPE", type); // table->getStrValue("TYPE"));
   tablePeaks->setValue("ADDRESS", (long)address); // table->getIntValue("ADDRESS"));

   if (tablePeaks->find())
   {
      json_object_set_new(obj, "peakmax", json_real(tablePeaks->getFloatValue("MAX")));

      if (!tablePeaks->isNull("TIMEMAX"))
         json_object_set_new(obj, "peakmaxtime", json_integer(tablePeaks->getTimeValue("TIMEMAX")));

      json_object_set_new(obj, "peakmin", json_real(tablePeaks->getFloatValue("MIN")));

      if (!tablePeaks->isNull("TIMEMIN"))
         json_object_set_new(obj, "peakmintime", json_integer(tablePeaks->getTimeValue("TIMEMIN")));
   }

   tablePeaks->reset();

   if (strcmp(type, "SUN") == 0)
      sun2Json(obj);   // updated only once a day

   int timeout {checkSensorTimeout(type, address)};

   json_object_set_new(obj, "valid", json_boolean(sensors[type][address].valid()));
   json_object_set_new(obj, "timeout", json_integer(timeout));

   // state of the shading of a blind (shade.c)

   const ShadeState* shade {isBlind(type) ? shadeStateOf(type, address) : nullptr};

   if (shade && !shade->text.empty())
   {
      json_object_set_new(obj, "shade", json_string(shade->text.c_str()));
      json_object_set_new(obj, "shadeActive", json_boolean(shade->phase != spIdle));
   }

   // running off timer of a light rule (lightrules.c) switching this sensor

   if (!lightRuleTimers.empty())
   {
      char* key {};
      asprintf(&key, "%s:0x%02x", type, address);
      time_t offAt {0};

      for (const auto& timer : lightRuleTimers)
         if (timer.second.switchedOn.count(key) && (!offAt || timer.second.offAt < offAt))
            offAt = timer.second.offAt;

      if (offAt)
         json_object_set_new(obj, "offAt", json_integer(offAt));

      free(key);
   }

   if (!sensors[type][address].color.empty())
      json_object_set_new(obj, "color", json_string(sensors[type][address].color.c_str()));

   // white mode of the color lights: color mode, color temperature and its range [mired]

   if (isSingleLight(type) && sensors[type][address].ctMin > 0)
   {
      json_object_set_new(obj, "ctmin", json_integer(sensors[type][address].ctMin));
      json_object_set_new(obj, "ctmax", json_integer(sensors[type][address].ctMax));
      json_object_set_new(obj, "ct", json_integer(sensors[type][address].ct));
      json_object_set_new(obj, "colormode", json_string(sensors[type][address].colorMode.c_str()));
   }

   return done;
}

//***************************************************************************
// System Services To Json
//***************************************************************************

int HomeCtl::systemServices2Json(json_t* obj)
{
   SysCtl ctl;
   SysCtl::Services services;

   ctl.unitList(services);

   for (const auto& s : services)
   {
      // not shown - units of the base system which can't be controlled here:
      //   'static'  no [Install] section (no enable / disable), started by systemd, timers or D-Bus
      //   'alias'   only a second name of another unit (mysql.service -> mariadb.service)
      //   templates 'name@.service', not startable without an instance name

      if (s.second.unitFileState == "static" || s.second.unitFileState == "alias" ||
          s.second.primaryName.find("@.") != std::string::npos)
         continue;

      json_t* jService {json_object()};

      json_object_set_new(jService, "service", json_string(s.second.primaryName.c_str()));
      json_object_set_new(jService, "title", json_string(s.second.humanName.c_str()));
      json_object_set_new(jService, "status", json_string(s.second.activeState.c_str()));
      json_object_set_new(jService, "subState", json_string(s.second.subState.c_str()));
      json_object_set_new(jService, "unitFileState", json_string(s.second.unitFileState.c_str()));
      json_object_set_new(jService, "defaultFile", json_boolean(!serviceDefaultFile(s.second.primaryName.c_str()).empty()));
      json_array_append_new(obj, jService);
   }

   return done;
}

//***************************************************************************
// Images 2 Json
//***************************************************************************

int HomeCtl::images2Json(json_t* obj)
{
   FileList images;
   int count {0};
   char* path {};

   json_array_append_new(obj, json_string(""));
   asprintf(&path, "%s/img", httpPath);

   if (getFileList(path, DT_REG, nullptr, true, &images, count) == success)
   {
      sortFileList(images);

      for (const auto& img : images)
      {
         char* imgPath {};
         asprintf(&imgPath, "%s/%s", img.path.c_str()+strlen(httpPath)+1, img.name.c_str());
         json_array_append_new(obj, json_string(imgPath));
         free(imgPath);
      }
   }

   free(path);

   return done;
}

//***************************************************************************
// Perform GPIO Data
//  just the GPIO pin description (no runtime data)
//***************************************************************************

int HomeCtl::performGpioData(json_t* /*oObject*/, long client)
{
   if (!gpio)
      return replyResult(fail, client, "GPIO not available");

   std::map<int,PinInfo> pinList;
   gpio->getPinList(pinList);

   json_t* oArray {json_array()};

   for (const auto& [phys, info] : pinList)
   {
      json_t* oPin {json_object()};
      json_object_set_new(oPin, "pin",         json_integer(phys));
      json_object_set_new(oPin, "name",        json_string(info.name.c_str()));
      json_object_set_new(oPin, "gpio",        json_boolean(info.gpio));
      json_object_set_new(oPin, "pull",        json_boolean(info.pull));
      json_object_set_new(oPin, "interrupt",   json_boolean(info.interrupt));
      json_object_set_new(oPin, "voltage",     json_string(info.voltage.c_str()));
      json_object_set_new(oPin, "description", json_string(info.description.c_str()));
      json_object_set_new(oPin, "blocked",     json_boolean(info.blocked));
      json_object_set_new(oPin, "usable",      json_boolean(info.usable));
      json_object_set_new(oPin, "chipLabel",   json_string(info.chipLabel.c_str()));
      json_object_set_new(oPin, "offset",      json_integer(info.offset));
      json_array_append_new(oArray, oPin);
   }

   pushOutMessage(oArray, "gpio-data", client);
   return done;
}

//***************************************************************************
// Web File Exists
//***************************************************************************

// bool HomeCtl::webFileExists(const char* file, const char* base)
// {
//    char* path {};
//    asprintf(&path, "%s/%s/%s", httpPath, base ? base : "", file);
//    bool exist {fileExists(path)};
//    free(path);

//    return exist;
// }
