//***************************************************************************
// Web Socket Interface
// File websock.h
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 16.04.2020 - Jörg Wendel
//***************************************************************************

#pragma once

#include <queue>
#include <deque>
#include <set>
#include <vector>
#include <jansson.h>
#include <libwebsockets.h>

#include "webservice.h"

//***************************************************************************
// Class Web Interface
//***************************************************************************

class cWebInterface : public cWebService
{
   public:

      virtual ~cWebInterface() = default;

      virtual const char* myName() = 0;
      virtual int pushInMessage(const char* data) = 0;
};

//***************************************************************************
// Class cWebSock
//***************************************************************************

class cWebSock : public cWebService
{
   public:

      enum MsgType
      {
         mtNone = na,
         mtPing,    // 0
         mtData     // 1
      };

      enum Protokoll
      {
         sizeLwsPreFrame  = LWS_SEND_BUFFER_PRE_PADDING,
         sizeLwsPostFrame = LWS_SEND_BUFFER_POST_PADDING,
         sizeLwsFrame     = sizeLwsPreFrame + sizeLwsPostFrame
      };

      enum Http
      {
         tmoCacheMaxAge = 600,                 // [s] browser cache lifetime of static files without version tag (images, ...),
                                               //     afterwards the browser asks with If-Modified-Since (-> 304)
         tmoCacheMaxAgeVersioned = 31536000    // [s] a year for files requested with ?v=<content hash> (see htdocs/genindex.sh)
      };

      struct SessionData
      {
         char* buffer {};
         int bufferSize {};
         int payloadSize {};
         int dataPending {};
      };

      struct Client
      {
         Client() = default;
         Client(const Client&) = delete;
         Client& operator=(const Client&) = delete;
         ~Client() { free(msgBuffer); }

         ClientType type {ctWithLogin};
         int tftprio {0};
         std::queue<std::string> messagesOut;
         cMyMutex messagesOutMutex;
         void* wsi {nullptr};              // set when the connection is established, an entry without it is a leftover

         // buffer to send the payload in chunks

         unsigned char* msgBuffer {};
         size_t msgBufferSize {0};
         size_t msgBufferPayloadSize {0};
         size_t msgBufferSendOffset {0};
         uint64_t chokedUntilMs {0};       // the pipe was choked, retry not before this time (ms)
         bool msgBufferDataPending() { return msgBufferSendOffset < msgBufferPayloadSize; }

         // push next message

         void pushMessage(const char* p)
         {
            cMyMutexLock lock(&messagesOutMutex);
            messagesOut.push(p);
         }

         void cleanupMessageQueue()
         {
            cMyMutexLock lock(&messagesOutMutex);

            // just in case client is not connected and wasted messages are pending

            tell(eloAlways, "Info: Flushing (%zu) old 'wasted' messages of client (%p)", messagesOut.size(), wsi);

            while (!messagesOut.empty())
               messagesOut.pop();
         }

         std::string buffer;   // for chunked messages
      };

      // request to '/api/...' (webapi.c)

      struct ApiRequest
      {
         lws* wsi {};
         bool list {false};            // '/api/shortcuts' - the list of the user, else '/api/switch'
         bool post {false};
         std::string token;
         std::string body;
         std::string sensor;
         std::string action;
         int status {0};               // HTTP status, set with the answer
         std::string text;
         bool waitForBody {false};
         bool dispatched {false};      // taken by the main loop
         bool triggered {false};       // writable callback requested
         bool headerSent {false};

         void answer(int s, const std::string& t) { status = s; text = t; }
      };

      cWebSock(cWebInterface* aProcess, const char* aHttpPath);
      cWebSock(const cWebSock&) = delete;
      cWebSock& operator=(const cWebSock&) = delete;
      virtual ~cWebSock();

      int init(int aPort, int aTimeout, const char* confDir, bool ssl = false);
      int exit();

      int performData(MsgType type);

      // static interface

      static void pushOutMessage(const char* p, lws* wsi = 0);
      static void setClientType(lws* wsi, ClientType type);
      static void setLmsBaseUrl(const std::string& url);
      static void setVdrUrls(const std::map<std::string,std::string>& urls);
      static void setProxyToken(const std::string& token, bool allowed);
      static void clearProxyTokens();
      static bool apiNextRequest(unsigned long& id, ApiRequest& request);
      static void apiAnswer(unsigned long id, int status, const std::string& text);

   private:

      // proxy to the osd2web plugin of the VDRs (see vdrproxy.c)

      struct VdrFrame
      {
         std::vector<unsigned char> buffer;    // LWS_PRE + payload
         bool binary {false};
         bool first {true};
         bool final {true};
      };

      struct VdrTunnel
      {
         lws* browser {};                      // server side connection of the browser
         lws* vdr {};                          // client connection to osd2web
         bool vdrConnected {false};
         bool browserBlocked {false};          // rx flow of the browser stopped (queue to the VDR full)
         bool vdrBlocked {false};              // rx flow of osd2web stopped (queue to the browser full)
         std::deque<VdrFrame> toVdr;
         std::deque<VdrFrame> toBrowser;
         std::string name;
      };

      struct VdrSession
      {
         VdrTunnel* tunnel {};
      };

      static int callbackVdr(lws* wsi, lws_callback_reasons reason, void* user, void* in, size_t len);
      static int serveVdrFile(lws* wsi, const char* uri);
      static bool vdrProxyAllowed(lws* wsi, const std::string& name, std::string& url);
      static void vdrDetach(VdrTunnel* tunnel, lws* wsi);
      static int vdrWriteFrame(lws* wsi, std::deque<VdrFrame>& queue);
      static void vdrQueueFrame(lws* wsi, std::deque<VdrFrame>& queue, const void* in, size_t len);
      static int serveImageData(lws* wsi, const char* data, int size, bool allowSvg, const char* what);
      static int serveData(lws* wsi, const char* data, int size, const char* mime, const char* cacheControl,
                           const char* csp, const char* what);

      // HTTP interface to switch a sensor (see webapi.c)

      static int apiRequest(lws* wsi, const char* url);
      static void apiBody(const lws* wsi, const char* data, size_t len);
      static void apiBodyComplete(const lws* wsi);
      static void apiClosed(const lws* wsi);
      static void apiService();
      static int apiWrite(lws* wsi);

      // callback methods

      static int wsLogLevel;
      static int callbackHttp(lws* wsi, lws_callback_reasons reason, void* user, void* in, size_t len);
      static int callbackWs(lws* wsi, lws_callback_reasons reason, void* user, void* in, size_t len);

      // static interface for callbacks

      static void atLogin(lws* wsi, const char* message, const char* clientInfo, json_t* object);
      static void atLogout(lws* wsi, const char* message, const char* clientInfo);
      static int getClientCount();
      static void writeLog(int level, const char* line);

      static int serveFile(lws* wsi, const char* path);
      static int serveLmsImage(lws* wsi, const char* hexPath);
   static int dispatchDataRequest(const lws* wsi, const SessionData* sessionData, const char* url);

      static const char* methodOf(const char* url);
      static const char* getStrParameter(lws* wsi, const char* name, const char* def = 0);
      static int getIntParameter(lws* wsi, const char* name, int def = na);

      //

      int port {na};
      char* certFile {};
      char* certKeyFile {};
      lws_protocols protocols[4];
#if defined (LWS_LIBRARY_VERSION_MAJOR) && (LWS_LIBRARY_VERSION_MAJOR >= 4)
      lws_retry_bo_t retry;
#endif

      // sync thread stuff

      struct ThreadControl
      {
         bool active {false};
         bool close {false};
         cWebSock* webSock {};
         int timeout {60};
      };

      pthread_t syncThread {0};
      ThreadControl threadCtl;

      static void* syncFct(void* user);
      static int service(ThreadControl* threadCtl);

      // statics

      static lws_context* context;
      static cWebInterface* singleton;
      static char* httpPath;
      static char* epgImagePath;
      static int timeout;
      static std::map<void*,Client> clients;
      static cMyMutex clientsMutex;
      static MsgType msgType;
      static std::map<std::string, std::string> htmlTemplates;
      static std::string lmsBaseUrl;           // 'http://<lms>:9000', images of LMS are proxied (see serveLmsImage)
      static cMyMutex lmsMutex;
      static std::map<std::string,std::string> vdrUrls;   // name -> 'host:port' of osd2web (config 'vdr')
      static std::set<std::string> proxyTokens;           // tokens of users with control rights (VDR proxy)
      static cMyMutex vdrMutex;
      static std::map<unsigned long,ApiRequest> apiRequests;
      static unsigned long apiLastId;
      static cMyMutex apiMutex;
};
