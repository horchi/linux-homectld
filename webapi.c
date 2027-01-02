/**
 *  webapi.c
 *
 *  (c) 2027 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 **/

//***************************************************************************
// HTTP interface to switch a sensor, e.g. for the iOS 'Shortcuts' (see doc/webif.md)
//
//   POST /api/switch?sensor=<type>:<address>&action=toggle|on|off
//   Authorization: Bearer <token of the user, url encoded>
//
//   GET  /api/shortcuts    the titles of the list of the user, one per line
//   POST /api/shortcuts    { "entry" : "<title>" } switches the entry of the list
//
//   The list is edited by the WEBIF and stored as JSON at the user:
//      [ { "title" : "Floor", "sensor" : "DZL:0x3b", "action" : "toggle" }, ... ]
//
//   The answer is a short plain text, it's shown as it is by the smartphone.
//   Switching by POST only, a link (GET) could be triggered by a preview or a reload of the browser.
//
//   The web socket thread collects the requests, the main loop performs them (database, sensors)
//   and the web socket thread sends the answers, only this thread touches the connections.
//***************************************************************************

#include <set>

#include "daemon.h"

std::map<unsigned long,cWebSock::ApiRequest> cWebSock::apiRequests;
unsigned long cWebSock::apiLastId {0};
cMyMutex cWebSock::apiMutex;

//***************************************************************************
// Api Request  (web socket thread)
//***************************************************************************

int cWebSock::apiRequest(lws* wsi, const char* url)
{
   constexpr size_t maxRequests {50};
   constexpr int timeoutSeconds {30};

   ApiRequest request;
   char buffer[1000+TB] {};
   char decoded[1000+TB] {};

   request.wsi = wsi;
   request.waitForBody = lws_hdr_copy(wsi, buffer, sizeof(buffer), WSI_TOKEN_HTTP_CONTENT_LENGTH) > 0 && atol(buffer) > 0;

   char* uri {};
   int uriLen {0};

   const int method {lws_http_get_uri_and_method(wsi, &uri, &uriLen)};
   request.list = strcmp(url, "/api/shortcuts") == 0;
   request.post = method == LWSHUMETH_POST;

   if (!request.list && strcmp(url, "/api/switch") != 0)
      request.answer(HTTP_STATUS_NOT_FOUND, "Unbekannte Funktion");
   else if (!request.post && !(request.list && method == LWSHUMETH_GET))
      request.answer(HTTP_STATUS_METHOD_NOT_ALLOWED, "Nur mit der Methode POST möglich");
   else
   {
      if (lws_hdr_copy(wsi, buffer, sizeof(buffer), WSI_TOKEN_HTTP_AUTHORIZATION) > 0)
      {
         const char* token {strncasecmp(buffer, "Bearer ", 7) == 0 ? buffer + 7 : buffer};

         while (*token == ' ')
            token++;

         if (lws_urldecode(decoded, token, sizeof(decoded)) == 0)
            request.token = decoded;
      }

      if (lws_get_urlarg_by_name_safe(wsi, "sensor=", buffer, sizeof(buffer)) > 0)
         request.sensor = buffer;

      if (lws_get_urlarg_by_name_safe(wsi, "action=", buffer, sizeof(buffer)) > 0)
         request.action = buffer;
   }

   cMyMutexLock lock(&apiMutex);

   if (!request.status && apiRequests.size() >= maxRequests)
      request.answer(HTTP_STATUS_SERVICE_UNAVAILABLE, "Zu viele Anfragen");

   lws_set_timeout(wsi, PENDING_TIMEOUT_HTTP_CONTENT, timeoutSeconds);
   apiRequests[++apiLastId] = request;

   return success;
}

// the body has to be received before the answer, also if it isn't used

void cWebSock::apiBody(const lws* wsi, const char* data, size_t len)
{
   constexpr size_t maxBody {4096};

   cMyMutexLock lock(&apiMutex);

   for (auto& [id, request] : apiRequests)
      if (request.wsi == wsi && request.body.length() + len <= maxBody)
         request.body.append(data, len);
}

void cWebSock::apiBodyComplete(const lws* wsi)
{
   cMyMutexLock lock(&apiMutex);

   for (auto& [id, request] : apiRequests)
      if (request.wsi == wsi)
         request.waitForBody = false;
}

void cWebSock::apiClosed(const lws* wsi)
{
   cMyMutexLock lock(&apiMutex);
   std::erase_if(apiRequests, [wsi](const auto& it) { return it.second.wsi == wsi; });
}

// called with every loop of the web socket thread

void cWebSock::apiService()
{
   cMyMutexLock lock(&apiMutex);

   for (auto& [id, request] : apiRequests)
   {
      if (request.status && !request.waitForBody && !request.triggered)
      {
         request.triggered = true;
         lws_callback_on_writable(request.wsi);
      }
   }
}

// returns -1 to close the connection
//   header and text with separate callbacks, needed for h2

int cWebSock::apiWrite(lws* wsi)
{
   cMyMutexLock lock(&apiMutex);

   auto it {std::find_if(apiRequests.begin(), apiRequests.end(), [wsi](const auto& r) { return r.second.wsi == wsi; })};

   if (it == apiRequests.end() || !it->second.triggered)
      return 0;

   ApiRequest& request {it->second};

   if (!request.headerSent)
   {
      unsigned char headers[LWS_PRE + 512] {};
      unsigned char* start {headers + LWS_PRE};
      unsigned char* p {start};
      unsigned char* end {headers + sizeof(headers) - 1};

      if (lws_add_http_common_headers(wsi, request.status, "text/plain; charset=utf-8", request.text.length(), &p, end)
          || lws_add_http_header_by_name(wsi, (const unsigned char*)"cache-control:", (const unsigned char*)"no-store", 8, &p, end)
          || lws_finalize_write_http_header(wsi, start, &p, end))
         return -1;

      request.headerSent = true;
      lws_callback_on_writable(wsi);

      return 0;
   }

   std::vector<unsigned char> data(LWS_PRE + request.text.length());
   memcpy(data.data() + LWS_PRE, request.text.data(), request.text.length());

   const int size {(int)request.text.length()};
   const int res {lws_write(wsi, data.data() + LWS_PRE, size, LWS_WRITE_HTTP_FINAL)};

   apiRequests.erase(it);

   if (res < size)
      return -1;

   return lws_http_transaction_completed(wsi) ? -1 : 0;
}

//***************************************************************************
// Next Request / Answer  (main loop)
//***************************************************************************

bool cWebSock::apiNextRequest(unsigned long& id, ApiRequest& request)
{
   cMyMutexLock lock(&apiMutex);

   for (auto& [requestId, r] : apiRequests)
   {
      if (r.status || r.waitForBody || r.dispatched)
         continue;

      r.dispatched = true;
      id = requestId;
      request = r;

      return true;
   }

   return false;
}

void cWebSock::apiAnswer(unsigned long id, int status, const std::string& text)
{
   {
      cMyMutexLock lock(&apiMutex);
      auto it {apiRequests.find(id)};

      if (it == apiRequests.end())           // connection closed meanwhile
         return;

      it->second.answer(status, text);
   }

   if (context)
      lws_cancel_service(context);           // wake up the web socket thread
}

//***************************************************************************
// Dispatch Api Requests
//***************************************************************************

int HomeCtl::dispatchApiRequests()
{
   unsigned long id {0};
   cWebSock::ApiRequest request;

   while (cWebSock::apiNextRequest(id, request))
   {
      std::string text;
      int status {performApiRequest(request, text)};
      cWebSock::apiAnswer(id, status, text);
   }

   return done;
}

static std::string trimmed(const std::string& s)
{
   static const char* blanks {" \t\r\n"};
   const size_t first {s.find_first_not_of(blanks)};

   return first == std::string::npos ? "" : s.substr(first, s.find_last_not_of(blanks) - first + 1);
}

//***************************************************************************
// Perform Api Request
//***************************************************************************

int HomeCtl::performApiRequest(const cWebSock::ApiRequest& request, std::string& text)
{
   ApiUser user;
   bool found {false};

   for (bool f = !request.token.empty() && selectAllUser->find(); f; f = selectAllUser->fetch())
   {
      if (!found && request.token == tableUsers->getStrValue("TOKEN"))
      {
         found = true;
         user.name = tableUsers->getStrValue("USER");
         user.rights = tableUsers->getIntValue("RIGHTS");
         user.shortcuts = tableUsers->getStrValue("SHORTCUTS");
      }
   }

   selectAllUser->freeResult();

   if (!found)
   {
      tell(eloAlways, "API: Rejecting request, unknown token");
      text = "Token unbekannt";
      return HTTP_STATUS_UNAUTHORIZED;
   }

   if (!request.list)
      return performApiSwitch(user, request.sensor, request.action, text);

   // the list of the user

   std::string wanted;

   if (request.post)
   {
      json_t* jBody {jsonLoad(request.body.c_str(), 0, true)};
      wanted = trimmed(getStringFromJson(jBody, "entry", ""));
      json_decref(jBody);

      if (wanted.empty())
      {
         text = "Eintrag fehlt (Feld 'entry')";
         return HTTP_STATUS_BAD_REQUEST;
      }
   }

   json_t* jList {jsonLoad(user.shortcuts.empty() ? "[]" : user.shortcuts.c_str(), 0, true)};
   std::string sensor;
   std::string action;
   size_t index {0};
   json_t* jEntry {};

   json_array_foreach(jList, index, jEntry)
   {
      const std::string title {getStringFromJson(jEntry, "title", "")};

      if (!request.post)
         text += (text.empty() ? "" : "\n") + title;
      else if (title == wanted)
      {
         sensor = getStringFromJson(jEntry, "sensor", "");
         action = getStringFromJson(jEntry, "action", "");
         break;
      }
   }

   json_decref(jList);

   if (!request.post)
   {
      if (text.empty())
         text = "Die Liste ist leer";

      return HTTP_STATUS_OK;
   }

   if (sensor.empty())
   {
      text = "'" + wanted + "' ist nicht in der Liste";
      return HTTP_STATUS_NOT_FOUND;
   }

   return performApiSwitch(user, sensor, action, text);
}

//***************************************************************************
// Perform Shortcuts  (WEBIF)
//   { "event" : "shortcuts", "object" : { "action" : "load" } }
//   { "event" : "shortcuts", "object" : { "action" : "store", "entries" : [ ... ] } }
//   always for the logged in user, answers with the actual list
//***************************************************************************

int HomeCtl::performShortcuts(json_t* oObject, long client)
{
   constexpr size_t maxEntries {50};
   constexpr size_t maxTitle {200};

   if (!client)
      return done;

   tableUsers->clear();
   tableUsers->setValue("USER", wsClients[(void*)client].user.c_str());

   if (!tableUsers->find())
      return fail;

   if (strcmp(getStringFromJson(oObject, "action", ""), "store") == 0)
   {
      json_t* jEntries {json_object_get(oObject, "entries")};
      json_t* jList {json_array()};
      std::set<std::string> titles;
      size_t index {0};
      json_t* jEntry {};

      json_array_foreach(jEntries, index, jEntry)
      {
         const std::string sensor {getStringFromJson(jEntry, "sensor", "")};
         const std::string action {getStringFromJson(jEntry, "action", "")};
         const std::string title {trimmed(strReplace("\n", " ", getStringFromJson(jEntry, "title", "")))};

         if (json_array_size(jList) >= maxEntries || sensor.empty() || title.empty() || title.length() > maxTitle)
            continue;

         // the entry is selected by its title -> has to be unique

         std::string unique {title};

         for (int n = 2; !titles.insert(unique).second; n++)
            unique = title + " " + std::to_string(n);

         json_t* jNew {json_object()};
         json_object_set_new(jNew, "title", json_string(unique.c_str()));
         json_object_set_new(jNew, "sensor", json_string(sensor.c_str()));
         json_object_set_new(jNew, "action", json_string(action.c_str()));
         json_array_append_new(jList, jNew);
      }

      // pure ASCII, the table can't store emojis (utf8mb3)

      char* p {json_dumps(jList, JSON_ENSURE_ASCII | JSON_COMPACT)};
      json_decref(jList);

      if (!p || strlen(p) >= (size_t)tableUsers->getField("SHORTCUTS")->getSize())
      {
         free(p);
         tableUsers->reset();
         return replyResult(fail, client, "Die Liste ist zu lang");
      }

      tableUsers->setValue("SHORTCUTS", p);
      tableUsers->store();
      free(p);
   }

   json_t* oJson {json_object()};
   json_t* jList {tableUsers->getValue("SHORTCUTS")->isEmpty() ? nullptr : jsonLoad(tableUsers->getStrValue("SHORTCUTS"), 0, true)};
   json_object_set_new(oJson, "entries", jList ? jList : json_array());
   tableUsers->reset();

   return pushOutMessage(oJson, "shortcuts", client);
}

//***************************************************************************
// Perform Api Switch
//   the rights are checked like the 'toggleio' of the WEBIF (see checkRights())
//***************************************************************************

int HomeCtl::performApiSwitch(const ApiUser& user, const std::string& sensor, const std::string& action, std::string& text)
{
   const size_t colon {sensor.find(':')};
   const std::string type {sensor.substr(0, colon)};
   char* end {};
   const uint addr {colon == std::string::npos ? 0 : (uint)strtoul(sensor.c_str() + colon + 1, &end, 0)};

   if (!end || *end || end == sensor.c_str() + colon + 1)
   {
      text = "Sensor fehlt oder ist ungültig";
      return HTTP_STATUS_BAD_REQUEST;
   }

   if (action != "toggle" && action != "on" && action != "off")
   {
      text = "Aktion fehlt oder ist ungültig (toggle, on, off)";
      return HTTP_STATUS_BAD_REQUEST;
   }

   const cDbRow* fact {valueFactRowOf(type, addr)};
   const uint sensorRights {fact ? (uint)fact->getIntValue("RIGHTS") : (uint)urNone};
   tableValueFacts->reset();

   if (!fact)
   {
      text = "Sensor " + sensor + " unbekannt";
      return HTTP_STATUS_NOT_FOUND;
   }

   if (!(user.rights & urControl) || !(user.rights & sensorRights))
   {
      tell(eloAlways, "API: Insufficient rights of user '%s' to switch '%s'", user.name.c_str(), sensor.c_str());
      text = "Keine Berechtigung";
      return HTTP_STATUS_FORBIDDEN;
   }

   if (!isSwitchable(type, addr))
   {
      text = "Sensor " + sensor + " ist nicht schaltbar";
      return HTTP_STATUS_BAD_REQUEST;
   }

   const std::string title {sensors[type][addr].title.empty() ? sensor : sensors[type][addr].title};
   const bool newState {action == "toggle" ? !sensors[type][addr].state : action == "on"};
   const char* topic {lookupCommandTopic(type.c_str(), addr)};
   int status {success};

   tell(eloAlways, "API: '%s' (%s) %s by user '%s'", sensor.c_str(), title.c_str(), action.c_str(), user.name.c_str());

   text = title + (newState ? ": ein" : ": aus");

   if (!isEmpty(topic))
      status = switchCommand(type, addr, "toggle", topic, newState ? "1" : "0");

   else if (type == "SC")
   {
      // the scripts know 'toggle' only

      if (newState != sensors[type][addr].state)
         status = callScript(addr, "toggle");
   }
   else if (type == "SCN")
   {
      const bool start {action == "toggle" ? !sceneRunning(addr) : action == "on"};
      status = sceneToggle(addr, start);
      text = title + (start ? ": gestartet" : ": beendet");
   }
   else if (isBlind(type))
   {
      if (action == "toggle")
         status = toggleIo(addr, type.c_str());
      else
         status = toggleIo(addr, type.c_str(), newState, newState ? 100 : 0);

      text = title + (action == "toggle" ? ": fährt" : newState ? ": auf" : ": zu");
   }
   else
      status = toggleIo(addr, type.c_str(), action == "toggle" ? na : (int)newState);

   if (status == fail)
   {
      text = title + ": Schalten fehlgeschlagen";
      return HTTP_STATUS_INTERNAL_SERVER_ERROR;
   }

   return HTTP_STATUS_OK;
}

//***************************************************************************
// Is Switchable
//   the types handled by toggleIo() resp. performToggleIo()
//***************************************************************************

bool HomeCtl::isSwitchable(const std::string& type, uint addr)
{
   if (type == "SC" || type == "SCN" || type == "HASP" || isLight(type) || isBlind(type))
      return true;

   if (type == "GPIO")
      return isActiveGpio(addr, "out");

   return !isEmpty(lookupCommandTopic(type.c_str(), addr));
}
