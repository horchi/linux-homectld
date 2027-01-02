/**
 *  websock.c
 *
 *  (c) 2017-2021 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 **/

#include <jansson.h>
#include <dirent.h>
#include <sys/stat.h>

#include "lib/json.h"
#include "lib/curl.h"

#include "websock.h"

 // #define LLL_ERR               1
 // #define LLL_WARN              2
 // #define LLL_NOTICE            4
 // #define LLL_INFO              8
 // #define LLL_DEBUG            16
 // #define LLL_PARSER           32
 // #define LLL_HEADER           64
 // #define LLL_EXT             128
 // #define LLL_CLIENT          265
 // #define LLL_LATENCY         512
 // #define LLL_USER           1024
 // #define LLL_THREAD         2048

// int cWebSock::wsLogLevel {LLL_ERR | LLL_WARN | LLL_NOTICE | LLL_INFO | LLL_DEBUG | LLL_PARSER };
int cWebSock::wsLogLevel {LLL_ERR | LLL_WARN};

lws_context* cWebSock::context {};
int cWebSock::timeout {0};
cWebSock::MsgType cWebSock::msgType {mtNone};
std::map<void*,cWebSock::Client> cWebSock::clients;
std::map<std::string, std::string> cWebSock::htmlTemplates;
cMyMutex cWebSock::clientsMutex;
char* cWebSock::httpPath {};
std::string cWebSock::lmsBaseUrl;
cMyMutex cWebSock::lmsMutex;
std::map<std::string,std::string> cWebSock::vdrUrls;
std::set<std::string> cWebSock::proxyTokens;
cMyMutex cWebSock::vdrMutex;

cWebInterface* cWebSock::singleton {};

//***************************************************************************
// Init
//***************************************************************************

cWebSock::cWebSock(cWebInterface* aProcess, const char* aHttpPath)
{
   cWebSock::singleton = aProcess;
   httpPath = strdup(aHttpPath);
}

cWebSock::~cWebSock()
{
   exit();
   free(certFile);
   free(certKeyFile);
   free(httpPath);
}

static const struct lws_extension extensions[]
{
   { "permessage-deflate", lws_extension_callback_pm_deflate, "permessage-deflate"
         "; client_no_context_takeover; client_max_window_bits" },
   { NULL, NULL, NULL }
};

int cWebSock::init(int aPort, int aTimeout, const char* confDir, bool ssl)
{
   lws_context_creation_info info {0};

   lws_set_log_level(wsLogLevel, writeLog);

   port = aPort;
   timeout = aTimeout;

   // setup websocket protocol

   protocols[0].name = "http";
   protocols[0].callback = callbackHttp;
   protocols[0].per_session_data_size = sizeof(SessionData);
   protocols[0].rx_buffer_size = 0;
   protocols[0].id = 0;
   protocols[0].user = nullptr;
   protocols[0].tx_packet_size = 0;

   protocols[1].name = singleton->myName();
   protocols[1].callback = callbackWs;
   protocols[1].per_session_data_size = 0;
   protocols[1].rx_buffer_size = 128*1024;  // 80*1024
   protocols[1].id = 0;
   protocols[1].user = nullptr;
   protocols[1].tx_packet_size = 0;

   // websocket of the VDR remote (vdr.js), tunneled to osd2web of the VDR (vdrproxy.c)

   protocols[2].name = "osd2vdr";
   protocols[2].callback = callbackVdr;
   protocols[2].per_session_data_size = sizeof(VdrSession);
   protocols[2].rx_buffer_size = 0;
   protocols[2].id = 0;
   protocols[2].user = nullptr;
   protocols[2].tx_packet_size = 0;

   protocols[3] = LWS_PROTOCOL_LIST_TERM;

   // setup websocket context info

   memset(&info, 0, sizeof(info));

   info.protocols = protocols;
   info.mounts = nullptr;
   info.options = 0;
   // info.options = LWS_SERVER_OPTION_HTTP_HEADERS_SECURITY_BEST_PRACTICES_ENFORCE; // 0;
   info.extensions = extensions;
   info.port = port;
   info.gid = -1;
   info.uid = -1;


#if defined (LWS_LIBRARY_VERSION_MAJOR) && (LWS_LIBRARY_VERSION_MAJOR < 4)
   info.iface = nullptr;
#endif
   info.ssl_cert_filepath = nullptr;
   info.ssl_private_key_filepath = nullptr;

   if (ssl)
   {
      free(certFile);
      free(certKeyFile);
      asprintf(&certFile, "%s/cert.pem", confDir);
      asprintf(&certKeyFile, "%s/cert.key", confDir);
      tell(eloAlways, "Starting SSL mode with '%s' / '%s'", certFile, certKeyFile);

      info.ssl_cert_filepath = certFile;
      info.ssl_private_key_filepath = certKeyFile;
      // info.options = LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT; // | LWS_SERVER_OPTION_HTTP_HEADERS_SECURITY_BEST_PRACTICES_ENFORCE;
      info.options = LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT | LWS_SERVER_OPTION_VH_H2_HALF_CLOSED_LONG_POLL;
   }

#if defined (LWS_LIBRARY_VERSION_MAJOR) && (LWS_LIBRARY_VERSION_MAJOR >= 4)
   retry.secs_since_valid_ping = timeout;
   retry.secs_since_valid_hangup = timeout + 10;
   info.retry_and_idle_policy = &retry;
#else
   info.ws_ping_pong_interval = timeout;
#endif

   // create libwebsocket context representing this server

   context = lws_create_context(&info);

   if (!context)
   {
      tell(eloAlways, "Error: libwebsocket init failed");
      return fail;
   }

   tell(eloAlways, "WebSocket Listener at port (%d) established", port);
   tell(eloDetail, "Using libwebsocket version '%s'", lws_get_library_version());

   threadCtl.webSock = this;
   threadCtl.timeout = timeout;

   if (pthread_create(&syncThread, NULL, syncFct, &threadCtl))
   {
      tell(eloAlways, "Error: Failed to start client daemon thread");
      return fail;
   }

   return success;
}

void cWebSock::writeLog(int level, const char* line)
{
   if (level == LLL_ERR && strstr(line, "lws_set_timeout") && strstr(line, "immortal"))
      return;

   std::string message = strReplace("\n", "", line);
   tell(eloAlways, "WS: (%d) %s", level, message.c_str());
}

int cWebSock::exit()
{
   if (syncThread)
   {
      threadCtl.close = true;
      lws_cancel_service(context);

      time_t endWait = time(0) + 2;  // 2 second for regular end

      while (threadCtl.active && time(0) < endWait)
         usleep(100);

      if (threadCtl.active)
         pthread_cancel(syncThread);
      else
         pthread_join(syncThread, 0);

      syncThread = 0;
   }

   lws_context_destroy(context);

   return success;
}

//***************************************************************************
// Sync
//***************************************************************************

void* cWebSock::syncFct(void* user)
{
   ThreadControl* threadCtl {static_cast<ThreadControl*>(user)};
   threadCtl->active = true;

   tell(eloDebugWebSock, " :: started syncThread");

   while (!threadCtl->close)
      service(threadCtl);

   threadCtl->active = false;
   // printf(" :: stopped syncThread regular\n");

   return nullptr;
}

//***************************************************************************
// Service
//***************************************************************************

int cWebSock::service(ThreadControl* threadCtl)
{
   static time_t nextWebSocketPing {0};

#if defined (LWS_LIBRARY_VERSION_MAJOR) && (LWS_LIBRARY_VERSION_MAJOR >= 4)
   lws_service(context, 0);   // timeout parameter is not supported by the lib anymore
#else
   lws_service(context, 100);
#endif

   apiService();
   threadCtl->webSock->performData(cWebSock::mtData);

   if (nextWebSocketPing < time(0))
   {
      threadCtl->webSock->performData(cWebSock::mtPing);
      nextWebSocketPing = time(0) + threadCtl->timeout-5;
   }

   return done;
}

//***************************************************************************
// Perform Data to the Clients
//***************************************************************************

int cWebSock::performData(MsgType type)
{
   int count {0};
   uint64_t now {cTimeMs::Now()};

   cMyMutexLock lock(&clientsMutex);

   msgType = type;

   // arm the writable callback only when a client has data and is not in the choke back-off;
   //  a client whose pipe stays choked would otherwise keep the service loop spinning

   for (auto it = clients.begin(); it != clients.end(); ++it)
   {
      // a leftover entry (no connection, e.g. created by a late callback of a closed connection) is never served,
      //  counting it would keep the service loop spinning at 100 % CPU for ever

      if (!it->second.wsi)
         continue;

      if ((it->second.msgBufferDataPending() || !it->second.messagesOut.empty()) && now >= it->second.chokedUntilMs)
      {
         count++;
         break;
      }
   }

   if (count || msgType == mtPing)
      lws_callback_on_writable_all_protocol(context, &protocols[1]);

   return done;
}

//***************************************************************************
// Get Client Information
//***************************************************************************

void getClientInfo(lws* wsi, std::string& clientInfo)
{
   char clientName[100+TB] {"unknown"};

   if (wsi)
   {
      // int fd {0};
      // lws_get_peer_addresses take up to 10 seconds on some environments !!
      // if ((fd = lws_get_socket_fd(wsi)))
      //    lws_get_peer_addresses(wsi, fd, clientName, sizeof(clientName), clientIp, sizeof(clientIp));

      // we can use lws_get_peer_simple instead

      lws_get_peer_simple(wsi, clientName, sizeof(clientName));
   }

   clientInfo = clientName; //  + std::string("/") + clientIp;
}

//***************************************************************************
// HTTP Callback
//***************************************************************************

int cWebSock::callbackHttp(lws* wsi, lws_callback_reasons reason, void* user, void* in, size_t len)
{
   SessionData* sessionData = (SessionData*)user;
   std::string clientInfo = "unknown";

   getClientInfo(wsi, clientInfo);
   // tell(eloAlways, "DEBUG: (%s) 'callbackHttp' got (%d) from (%p)", clientInfo.c_str(), reason, (void*)wsi);

   switch (reason)
   {
      case LWS_CALLBACK_FILTER_HTTP_CONNECTION:  // 18
      {
         // printf("LWS_CALLBACK_FILTER_HTTP_CONNECTION\n");
         return 0;
      }

      case LWS_CALLBACK_HTTP:                    // 12
      {
         const char* url = (char*)in;
         *sessionData = {};

         tell(eloWebSock, "HTTP: Requested url (%ld) '%s'", (ulong)len, url);

         if (strcmp(url, "/") == 0)
            url = "index.html";

         // images of the music server (LMS) are proxied, the browser would block
         //   them as mixed content on a HTTPS page

         if (strncmp(url, "/lmsimage/", strlen("/lmsimage/")) == 0)
            return serveLmsImage(wsi, url + strlen("/lmsimage/")) == success ? 0 : -1;

         // remote control of osd2web (VDR page), same reason (vdrproxy.c)

         if (strncmp(url, "/osd2web/", strlen("/osd2web/")) == 0)
            return serveVdrFile(wsi, url) == success ? 0 : -1;

         // switch a sensor, e.g. by the iOS 'Shortcuts' (webapi.c)

         if (strncmp(url, "/api/", strlen("/api/")) == 0)
            return apiRequest(wsi, url) == success ? 0 : -1;

         // security, force httpPath path to inhibit access to the whole filesystem

         char* file {};
         asprintf(&file, "%s/%s", httpPath, url);

         // WORKAROUND (to be removed): old links / iOS home screen icons use 'index.html&kiosk=2' (the
         //   former docu), lws before 09/2026 cut the path at the '&', now it's part of the path (404)
         //   -> redirect a missing file with '&' to the URL with '?' instead of the first '&'

         struct stat st {};

         if (strchr(url, '&') && stat(file, &st) != 0)
         {
            std::string location {url};
            location[location.find('&')] = '?';

            if (location[0] != '/')
               location.insert(0, "/");

            free(file);
            tell(eloAlways, "HTTP: Redirecting '%s' to '%s' (workaround for the old links)", url, location.c_str());

            unsigned char headers[LWS_PRE + 512] {};
            unsigned char* p {headers + LWS_PRE};   // NOLINT(misc-const-correctness) - written by lws via &p
            unsigned char* end {headers + sizeof(headers) - 1};

            if (lws_http_redirect(wsi, HTTP_STATUS_FOUND, (const unsigned char*)location.c_str(),
                                  (int)location.length(), &p, end) < 0)
               return -1;

            return lws_http_transaction_completed(wsi) ? -1 : 0;
         }
         int res = serveFile(wsi, file);
         free(file);

         if (res < 0)
            return -1;

         tell(eloWebSock, "-> HTTP file '%s' served", url);

         break;
      }

      case LWS_CALLBACK_HTTP_BODY:     // 13 - incoming message body - POST
      {
         apiBody(wsi, (const char*)in, len);
         break;
      }

      case LWS_CALLBACK_HTTP_WRITEABLE:          // 16
      {
         /*
         tell(eloAlways, "HTTP: LWS_CALLBACK_HTTP_WRITEABLE");

         // data to write?

         if (!sessionData->dataPending)
         {
            tell(eloDebugWebSock, "Info: No more session data pending");
            return -1;
         }

         int m = lws_get_peer_write_allowance(wsi);

         if (!m)
            tell(eloDebugWebSock, "Right now, peer can't handle anything :o");
         else if (m != -1 && m < sessionData->payloadSize)
            tell(eloAlways, "Peer can't handle %d but %d is needed", m, sessionData->payloadSize);
         else if (m != -1)
            tell(eloDebugWebSock, "All fine, peer can handle %d bytes", m);

         int res = lws_write(wsi, (unsigned char*)sessionData->buffer+sizeLwsPreFrame,
                         sessionData->payloadSize, LWS_WRITE_HTTP);

         if (res < 0)
            tell(eloAlways, "Failed writing '%s'", sessionData->buffer+sizeLwsPreFrame);
         else
            tell(eloDebugWebSock, "WROTE '%s' (%d)", sessionData->buffer+sizeLwsPreFrame, res);

         free(sessionData->buffer);
         memset(sessionData, 0, sizeof(SessionData));

         if (lws_http_transaction_completed(wsi))
            return -1;
         */
         return apiWrite(wsi);
      }

      case LWS_CALLBACK_HTTP_FILE_COMPLETION:     // 15
      {
         if (lws_http_transaction_completed(wsi))
            return -1;

         // this result in file load problems
         // lws_return_http_status(wsi, HTTP_STATUS_OK, NULL);
         break;
      }

      case LWS_CALLBACK_HTTP_CONFIRM_UPGRADE: // 86
      {
         // tell(eloDetail, "DEBUG: LWS_CALLBACK_HTTP_CONFIRM_UPGRADE (%p)", (void*)wsi);
         break;
      }

      case LWS_CALLBACK_CLOSED_HTTP:              // 5
      {
         // tell(eloAlways, "LWS_CALLBACK_CLOSED_HTTP %p\n", (void*)wsi);
         apiClosed(wsi);
         break;
      }

      case LWS_CALLBACK_CLOSED:
      {
         // a connection closed without the close handshake (reset, timeout, mobile client vanished):
         //  remove the client, else its queue would grow with every broadcast and performData() would
         //  arm the writable callback on every service loop forever (100 % CPU of the service thread)

         tell(eloDebugWebSock, "DEBUG: Got LWS_CALLBACK_CLOSED for client '%s' (%p)", clientInfo.c_str(), (void*)wsi);
         atLogout(wsi, "Client connection closed", clientInfo.c_str());
         break;
      }

      case LWS_CALLBACK_HTTP_BODY_COMPLETION:
      {
         apiBodyComplete(wsi);
         break;
      }

      case LWS_CALLBACK_WSI_DESTROY:
      {
         apiClosed(wsi);
         break;
      }

      case LWS_CALLBACK_PROTOCOL_DESTROY:        // 28
      {
         // tell(eloDetail, "DEBUG: PROTOCOL_DESTROY (%p)", (void*)wsi);
         break;
      }

      case LWS_CALLBACK_PROTOCOL_INIT:
      case LWS_CALLBACK_SERVER_NEW_CLIENT_INSTANTIATED:
      case LWS_CALLBACK_WSI_CREATE:
      case LWS_CALLBACK_FILTER_NETWORK_CONNECTION:
      case LWS_CALLBACK_ADD_POLL_FD:
      case LWS_CALLBACK_DEL_POLL_FD:
      case LWS_CALLBACK_CHANGE_MODE_POLL_FD:
      case LWS_CALLBACK_LOCK_POLL:
      case LWS_CALLBACK_UNLOCK_POLL:
      case LWS_CALLBACK_GET_THREAD_ID:
      case LWS_CALLBACK_HTTP_BIND_PROTOCOL:       // 49
      case LWS_CALLBACK_HTTP_DROP_PROTOCOL:       // 50
      case LWS_CALLBACK_EVENT_WAIT_CANCELLED:
      case LWS_CALLBACK_VHOST_CERT_AGING:
         break;

      case LWS_CALLBACK_OPENSSL_LOAD_EXTRA_CLIENT_VERIFY_CERTS: // 21,
      case LWS_CALLBACK_OPENSSL_LOAD_EXTRA_SERVER_VERIFY_CERTS: // 22,
         break;

      default:
         tell(eloDetail, "DEBUG: Unhandled 'callbackHttp' got (%d)", reason);
         break;
   }

   return 0;
}

//***************************************************************************
// LMS Image Proxy
//   the browser requests '/lmsimage/<hex encoded path>', the image is fetched from
//   '<lmsBaseUrl><path>'. Hex since lws decodes the url, the paths of LMS contain
//   encoded urls (/imageproxy/https%3A%2F%2F...) and query parameters.
//   Only the path is taken from the browser, the host is always the configured LMS
//   and only image data is passed through.
//***************************************************************************

void cWebSock::setLmsBaseUrl(const std::string& url)
{
   cMyMutexLock lock(&lmsMutex);
   lmsBaseUrl = url;
}

int cWebSock::serveLmsImage(lws* wsi, const char* hexPath)
{
   std::string base;

   {
      cMyMutexLock lock(&lmsMutex);
      base = lmsBaseUrl;
   }

   std::string path;
   size_t len {strlen(hexPath)};

   for (size_t i = 0; i + 1 < len; i += 2)
   {
      if (!isxdigit(hexPath[i]) || !isxdigit(hexPath[i+1]))
         break;

      char hex[3] {hexPath[i], hexPath[i+1], 0};
      path += (char)strtol(hex, nullptr, 16);
   }

   if (base.empty() || path.empty() || path[0] != '/' || path.length() != len/2 || len % 2)
   {
      tell(eloAlways, "HTTP: Rejecting LMS image request '%s'", hexPath);
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;
   }

   std::string url {base + path};
   MemoryStruct data;
   int size {0};
   cCurl lmsCurl;

   // LMS runs in the LAN - short timeout, it blocks the web socket thread meanwhile

   if (lmsCurl.downloadFile(url.c_str(), size, &data, 3) != success || data.statusCode != 200 || !data.memory || size < 4)
   {
      lmsCurl.exit();
      tell(eloWebSock, "HTTP: LMS image '%s' not available", url.c_str());
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;
   }

   lmsCurl.exit();

   int status = serveImageData(wsi, data.memory, size, false, url.c_str());

   if (status == success)
      tell(eloWebSock, "-> HTTP LMS image '%s' served (%d bytes)", url.c_str(), size);

   return status;
}

//***************************************************************************
// Serve Image Data (of a proxied image)
//   only image data is passed through, the mime type by the magic bytes,
//   SVG only if allowed (channel logos of osd2web)
//***************************************************************************

int cWebSock::serveImageData(lws* wsi, const char* data, int size, bool allowSvg, const char* what)
{
   const unsigned char* m {(const unsigned char*)data};
   const char* mime {};

   if (!data || size < 4)
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;

   if (m[0] == 0xff && m[1] == 0xd8)
      mime = "image/jpeg";
   else if (memcmp(m, "\x89PNG", 4) == 0)
      mime = "image/png";
   else if (memcmp(m, "GIF8", 4) == 0)
      mime = "image/gif";
   else if (size >= 12 && memcmp(m, "RIFF", 4) == 0 && memcmp(m+8, "WEBP", 4) == 0)
      mime = "image/webp";
   else if (allowSvg)
   {
      std::string head(data, std::min(size, 1024));

      if (head.find("<svg") != std::string::npos)
         mime = "image/svg+xml";
   }

   if (!mime)
   {
      tell(eloAlways, "HTTP: '%s' answered with non image data, ignoring", what);
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;
   }

   char cacheControl[40] {};
   sprintf(cacheControl, "max-age=%d", tmoCacheMaxAge);

   // a SVG may contain scripts, they would run if the image is opened directly

   return serveData(wsi, data, size, mime, cacheControl,
                    strcmp(mime, "image/svg+xml") == 0 ? "script-src 'none'" : nullptr, what);
}

//***************************************************************************
// Serve Data (of a proxied request)
//   via a temporary file, lws then sends it in chunks as for any other file.
//   The file is opened by lws_serve_http_file() and can be removed directly after
//***************************************************************************

int cWebSock::serveData(lws* wsi, const char* data, int size, const char* mime, const char* cacheControl,
                        const char* csp, const char* what)
{
   char tmpFile[] {"/tmp/homectld-proxy-XXXXXX"};
   int fd {mkstemp(tmpFile)};

   if (fd < 0 || write(fd, data, size) != size)
   {
      tell(eloAlways, "Error: Can't write temporary file '%s'; %s", tmpFile, strerror(errno));

      if (fd >= 0)
      {
         close(fd);
         unlink(tmpFile);
      }

      return lws_return_http_status(wsi, HTTP_STATUS_INTERNAL_SERVER_ERROR, nullptr) ? fail : success;
   }

   close(fd);

   unsigned char headers[LWS_PRE + 256] {};
   unsigned char* p {headers + LWS_PRE};
   unsigned char* start {p};
   unsigned char* end {headers + sizeof(headers) - 1};

   if (lws_add_http_header_by_name(wsi, (const unsigned char*)"cache-control:",
                                   (const unsigned char*)cacheControl, (int)strlen(cacheControl), &p, end) != 0)
   {
      unlink(tmpFile);
      return fail;
   }

   if (csp && lws_add_http_header_by_name(wsi, (const unsigned char*)"content-security-policy:",
                                          (const unsigned char*)csp, (int)strlen(csp), &p, end) != 0)
   {
      unlink(tmpFile);
      return fail;
   }

   int res = lws_serve_http_file(wsi, tmpFile, mime, (const char*)start, lws_ptr_diff(p, start));
   unlink(tmpFile);

   if (res < 0)
   {
      tell(eloAlways, "HTTP: Failed to serve '%s' (%d)", what, res);
      return fail;
   }

   return success;
}

//***************************************************************************
// Serve File
//***************************************************************************

int cWebSock::serveFile(lws* wsi, const char* path)
{
   const char* suffix {suffixOf(path ? path : "")};
   const char* mime {"text/plain"};

   // choose mime type based on the file extension

   if (!isEmpty(suffix))
   {
      if      (strcmp(suffix, "png") == 0)   mime = "image/png";
      else if (strcmp(suffix, "jpg") == 0)   mime = "image/jpeg";
      else if (strcmp(suffix, "jpeg") == 0)  mime = "image/jpeg";
      else if (strcmp(suffix, "gif") == 0)   mime = "image/gif";
      else if (strcmp(suffix, "svg") == 0)   mime = "image/svg+xml";
      else if (strcmp(suffix, "html") == 0)  mime = "text/html";
      else if (strcmp(suffix, "css") == 0)   mime = "text/css";
      else if (strcmp(suffix, "js") == 0)    mime = "application/javascript";
      else if (strcmp(suffix, "map") == 0)   mime = "application/json";
      else if (strcmp(suffix, "json") == 0)  mime = "application/json";
      else if (strcmp(suffix, "woff2") == 0) mime = "font/woff2";
      else if (strcmp(suffix, "woff") == 0)  mime = "font/woff";
      else if (strcmp(suffix, "ttf") == 0)   mime = "font/ttf";
      else if (strcmp(suffix, "ico") == 0)   mime = "image/x-icon";
   }

   // printf("serve file '%s' with mime type '%s'\n", path, mime);

   // tell the browser to cache. Without an explicit cache-control lws sends neither
   //   a lifetime nor a validator, the browser then decides by heuristic and re-fetches
   //   all ~60 files of index.html far too often.
   //   - html is excluded (no-store), it references the versioned asset names
   //   - files requested with a version tag (?v=<content hash>, generated by htdocs/genindex.sh,
   //     the icon font brings its own) never change under this URL -> a year, 'immutable'
   //   - all other files (images, ...) get tmoCacheMaxAge and a Last-Modified, the browser
   //     asks with If-Modified-Since afterwards and gets a 304 if unchanged

   bool isHtml {strcmp(mime, "text/html") == 0};
   char args[64] {};
   bool versioned {lws_hdr_copy_fragment(wsi, args, sizeof(args), WSI_TOKEN_HTTP_URI_ARGS, 0) > 0 && strncmp(args, "v=", 2) == 0};

   unsigned char headers[LWS_PRE + 512] {};
   unsigned char* p {headers + LWS_PRE};
   unsigned char* start {p};
   unsigned char* end {headers + sizeof(headers) - 1};
   char cacheControl[40] {};

   if (isHtml)
      sprintf(cacheControl, "no-store");
   else if (versioned)
      sprintf(cacheControl, "max-age=%d, immutable", tmoCacheMaxAgeVersioned);
   else
      sprintf(cacheControl, "max-age=%d", tmoCacheMaxAge);

   struct stat st {};
   bool haveStat {stat(path, &st) == 0};

   // conditional request -> 304 without body if the file is unchanged

   if (haveStat && !isHtml && !versioned && lws_hdr_total_length(wsi, WSI_TOKEN_HTTP_IF_MODIFIED_SINCE) > 0)
   {
      char since[64] {};
      time_t tSince {0};

      if (lws_hdr_copy(wsi, since, sizeof(since), WSI_TOKEN_HTTP_IF_MODIFIED_SINCE) > 0
          && lws_http_date_parse_unix(since, strlen(since), &tSince) == 0 && st.st_mtime <= tSince)
      {
         if (lws_add_http_header_status(wsi, HTTP_STATUS_NOT_MODIFIED, &p, end)
             || lws_add_http_header_by_name(wsi, (const unsigned char*)"cache-control:",
                                            (const unsigned char*)cacheControl, (int)strlen(cacheControl), &p, end)
             || lws_add_http_header_content_length(wsi, 0, &p, end))
         {
            tell(eloAlways, "HTTP: Failed to build 304 header for '%s'", path);
            return fail;
         }

         // headers only: without STREAM_END the h2 / h3 stream is never closed, the
         //   browser waits forever for the image (iOS home screen app via HTTP/3, alt-svc)

         if (lws_finalize_write_http_header_flags(wsi, start, &p, end,
                                                  (lws_write_protocol)(LWS_WRITE_HTTP_HEADERS | LWS_WRITE_H2_STREAM_END)))
            return fail;

         tell(eloWebSock, "HTTP: '%s' not modified (304)", path);

         return lws_http_transaction_completed(wsi) ? fail : success;
      }
   }

   if (lws_add_http_header_by_name(wsi, (const unsigned char*)"cache-control:",
                                   (const unsigned char*)cacheControl, (int)strlen(cacheControl), &p, end) != 0)
   {
      tell(eloAlways, "HTTP: Failed to add cache-control header for '%s'", path);
      return fail;
   }

   if (haveStat && !isHtml && !versioned)
   {
      char date[64] {};

      if (lws_http_date_render_from_unix(date, sizeof(date), &st.st_mtime) == 0
          && lws_add_http_header_by_name(wsi, (const unsigned char*)"last-modified:",
                                         (const unsigned char*)date, (int)strlen(date), &p, end) != 0)
      {
         tell(eloAlways, "HTTP: Failed to add last-modified header for '%s'", path);
         return fail;
      }
   }

   // a pre-compressed twin '<file>.gz' (created by 'make install') is served instead if the
   //   browser accepts gzip and the twin is not older than the original

   std::string gzPath {std::string(path) + ".gz"};
   struct stat stGz {};
   char encoding[128] {};

   if (haveStat
       && lws_hdr_copy(wsi, encoding, sizeof(encoding), WSI_TOKEN_HTTP_ACCEPT_ENCODING) > 0 && strstr(encoding, "gzip")
       && stat(gzPath.c_str(), &stGz) == 0 && stGz.st_mtime >= st.st_mtime)
   {
      if (lws_add_http_header_by_token(wsi, WSI_TOKEN_HTTP_CONTENT_ENCODING, (const unsigned char*)"gzip", 4, &p, end)
          || lws_add_http_header_by_name(wsi, (const unsigned char*)"vary:", (const unsigned char*)"Accept-Encoding", 15, &p, end))
      {
         tell(eloAlways, "HTTP: Failed to add content-encoding header for '%s'", path);
         return fail;
      }

      path = gzPath.c_str();
   }

   int res = lws_serve_http_file(wsi, path, mime, (const char*)start, lws_ptr_diff(p, start));

   if (res < 0)
   {
      tell(eloAlways, "HTTP: Failed to serve url '%s' (%d)", path, res);
      return fail;
   }

   return success;
}

//***************************************************************************
// Callback for my Protocol
//***************************************************************************

int cWebSock::callbackWs(lws* wsi, lws_callback_reasons reason, void* user, void* in, size_t len)
{
   std::string clientInfo = "unknown";

   tell(eloDebugWebSock, "DEBUG: 'callback' got (%d)", reason);

   switch (reason)
   {
      case LWS_CALLBACK_SERVER_WRITEABLE:
      case LWS_CALLBACK_RECEIVE:
      case LWS_CALLBACK_ESTABLISHED:
      case LWS_CALLBACK_CLOSED:
      case LWS_CALLBACK_WS_PEER_INITIATED_CLOSE:
      case LWS_CALLBACK_RECEIVE_PONG:
      {
         getClientInfo(wsi, clientInfo);
         break;
      }

      default: break;
   }

   switch (reason)
   {
      case LWS_CALLBACK_SERVER_WRITEABLE:                     // data to client
      {
         if (msgType == mtPing)
         {
            unsigned char buffer[sizeLwsFrame];
            tell(eloDebugWebSock, "DEBUG: Write 'PING' to '%s' (%p)", clientInfo.c_str(), (void*)wsi);
            lws_write(wsi, buffer + sizeLwsPreFrame, 0, LWS_WRITE_PING);
         }

         else if (msgType == mtData)
         {
            if (clients.find(wsi) == clients.end())          // don't create an entry for a connection we don't know
               return 0;

            if (!clients[wsi].msgBufferDataPending() && clients[wsi].messagesOut.empty())
               return 0;

            if (lws_send_pipe_choked(wsi))
            {
               clients[wsi].chokedUntilMs = cTimeMs::Now() + 200;   // retry in 200 ms, not with the next loop
               return 0;
            }

            if (!clients[wsi].msgBufferDataPending() && !clients[wsi].messagesOut.empty())
            {
               cMyMutexLock clock(&clientsMutex);
               cMyMutexLock lock(&clients[wsi].messagesOutMutex);

               const char* msg {clients[wsi].messagesOut.front().c_str()};
               size_t msgSize {clients[wsi].messagesOut.front().length()};
               size_t neededSize {sizeLwsFrame + msgSize};
               unsigned char* newBuffer {};

               if (neededSize > clients[wsi].msgBufferSize)
               {
                  // tell(eloDebugWebSock, "Debug: re-allocate buffer to %d bytes", neededSize);

                  if (!(newBuffer = (unsigned char*)realloc(clients[wsi].msgBuffer, neededSize)))
                  {
                     tell(eloDebugWebSock, "Fatal: Can't allocate memory!");
                     return -1;
                  }

                  clients[wsi].msgBuffer = newBuffer;
                  clients[wsi].msgBufferSize = neededSize;
               }

               strncpy((char*)clients[wsi].msgBuffer + sizeLwsPreFrame, msg, msgSize);
               clients[wsi].msgBufferPayloadSize = msgSize;
               clients[wsi].msgBufferSendOffset = 0;
               clients[wsi].messagesOut.pop();  // remove sent message

               tell(eloWebSock, "=> (%zu) %.*s -> to '%s' (%p)", msgSize, (int)msgSize,
                    clients[wsi].msgBuffer+sizeLwsPreFrame, clientInfo.c_str(), (void*)wsi);
            }

            // on WSS connections bigger chunk sizes seems result in slow performance and locking of paket transmissions

            constexpr size_t chunkSizeMax {10*1024};

            if (clients[wsi].msgBufferPayloadSize)
            {
               unsigned char* p {clients[wsi].msgBuffer + sizeLwsPreFrame + clients[wsi].msgBufferSendOffset};
               size_t pending {clients[wsi].msgBufferPayloadSize - clients[wsi].msgBufferSendOffset};
               size_t chunkSize {pending > chunkSizeMax ? chunkSizeMax : pending};
               int flags {lws_write_ws_flags(LWS_WRITE_TEXT, !clients[wsi].msgBufferSendOffset, pending <= chunkSizeMax)};

               int res {lws_write(wsi, p, chunkSize, (lws_write_protocol)flags)};

               if (res < 0 || (size_t)res < chunkSize)
               {
                  tell(eloAlways, "Error: lws_write chunk failed, wrote only %d instead of %zu bytes, client (%p) [%.*s]",
                       res, chunkSize, (void*)wsi, (int)chunkSize, p);
                  return -1;
               }

               clients[wsi].msgBufferSendOffset += chunkSize;

               if (clients[wsi].msgBufferSendOffset >= clients[wsi].msgBufferPayloadSize)
               {
                  clients[wsi].msgBufferPayloadSize = 0;
                  clients[wsi].msgBufferSendOffset = 0;
               }

               // more to send ?

               if (clients[wsi].msgBufferPayloadSize || !clients[wsi].messagesOut.empty())
                  lws_callback_on_writable(wsi);
            }
         }

         break;
      }

      case LWS_CALLBACK_RECEIVE:                           // 6 data from client
      {
         json_t *oData {}, *oObject {};
         json_error_t error;
         Event event;

         tell(eloDebugWebSock, "DEBUG: 'LWS_CALLBACK_RECEIVE' [%.*s]", (int)len, (const char*)in);

         {
            cMyMutexLock lock(&clientsMutex);

            if (lws_is_first_fragment(wsi))
               clients[wsi].buffer.clear();

            clients[wsi].buffer.append((const char*)in, len);

            if (!lws_is_final_fragment(wsi))
            {
               tell(eloDebugWebSock, "DEBUG: Got %zd bytes, have now %zd -> more to get", len, clients[wsi].buffer.length());
               break;
            }

            oData = json_loadb(clients[wsi].buffer.c_str(), clients[wsi].buffer.length(), 0, &error);

            if (!oData)
            {
               tell(eloAlways, "Error: Ignoring invalid jason request [%s]", clients[wsi].buffer.c_str());
               tell(eloAlways, "Error decoding json: %s (%s, line %d column %d, position %d)",
                    error.text, error.source, error.line, error.column, error.position);
               break;
            }

            clients[wsi].buffer.clear();
         }

         char* message = strndup((const char*)in, len);
         const char* strEvent = getStringFromJson(oData, "event", "<null>");
         event = cWebService::toEvent(strEvent);
         oObject = json_object_get(oData, "object");

         tell(eloDebugWebSock, "GOT '%s'", message);

         if (event == evLogin)                               // { "event" : "login", "object" : { "type" : "foo" } }
         {
            atLogin(wsi, message, clientInfo.c_str(), oObject);
         }
         else if (event == evLogout)                         // { "event" : "logout", "object" : { } }
         {
            clients[wsi].cleanupMessageQueue();
         }
         else if (event == evGetToken)                       // { "event" : "gettoken", "object" : { "user" : "" : "password" : md5 } }
         {
            addToJson(oData, "client", (long)wsi);
            char* p = json_dumps(oData, 0);
            singleton->pushInMessage(p);
            free(p);
         }
         else if (event == evLogMessage)                     // { "event" : "logmessage", "object" : { "message" : "....." } }
         {
            tell(eloAlways, "Browser message: '%s'", getStringFromJson(oObject, "message", "<null>"));
         }
         else //  if (clients[wsi].type == ctWithLogin)
         {
            addToJson(oData, "client", (long)wsi);
            char* p = json_dumps(oData, 0);
            singleton->pushInMessage(p);
            free(p);
         }
         // else
         // {
         //   tell(eloDebugWebSock, "Debug: Ignoring '%s' request of client (%p) without login [%s]", strEvent, (void*)wsi, message);
         // }

         json_decref(oData);
         free(message);

         break;
      }

      case LWS_CALLBACK_ESTABLISHED:                       // someone connecting
      {
         tell(eloAlways, "Client '%s' connected (%p), ping time set to (%d)", clientInfo.c_str(), (void*)wsi, timeout);
         clients[wsi].wsi = wsi;
         clients[wsi].type = ctActive;
         clients[wsi].tftprio = 100;

         break;
      }

      case LWS_CALLBACK_CLOSED:                            // someone dis-connecting
      {
         atLogout(wsi, "Client disconnected", clientInfo.c_str());
         break;
      }

      case LWS_CALLBACK_WS_PEER_INITIATED_CLOSE:
      {
         atLogout(wsi, "Client disconnected unsolicited", clientInfo.c_str());
         break;
      }

      case LWS_CALLBACK_RECEIVE_PONG:                      // ping / pong
      {
         tell(eloDebugWebSock, "DEBUG: Got 'PONG' from client '%s' (%p)", clientInfo.c_str(), (void*)wsi);
         break;
      }

      case LWS_CALLBACK_ADD_HEADERS:
      case LWS_CALLBACK_PROTOCOL_INIT:
      case LWS_CALLBACK_FILTER_PROTOCOL_CONNECTION:
#if LWS_LIBRARY_VERSION_MAJOR >= 3
      case LWS_CALLBACK_EVENT_WAIT_CANCELLED:
      case LWS_CALLBACK_HTTP_BIND_PROTOCOL:
#endif
         break;

      default:
         tell(eloDebugWebSock, "DEBUG: Unhandled 'callbackWs' got (%d)", reason);
         break;
   }

   return 0;
}

//***************************************************************************
// At Login / Logout
//***************************************************************************

void cWebSock::atLogin(lws* wsi, const char* message, const char* clientInfo, json_t* object)
{
   tell(eloWebSock, "Client login '%s' (%p) [%s], now %zu clients in list", clientInfo, (void*)wsi, message, clients.size());

   {
      cMyMutexLock lock(&clientsMutex);
      clients[wsi].type = ctActive;
   }

   json_t* obj = json_object();
   addToJson(obj, "event", "login");
   json_object_set(obj, "object", object);
   addToJson(object, "client", (long)wsi);

   char* p = json_dumps(obj, 0);
   json_decref(obj);
   singleton->pushInMessage(p);
   free(p);
}

void cWebSock::atLogout(lws* wsi, const char* message, const char* clientInfo)
{
   tell(eloDebugWebSock, "%s '%s' (%p)", clientInfo, message, (void*)wsi);

   auto it = clients.find(wsi);

   if (it == clients.end())
      return ;

   json_t* object = json_object();
   addToJson(object, "client", (long)wsi);

   json_t* obj = json_object();
   addToJson(obj, "event", "logout");
   json_object_set_new(obj, "object", object);

   char* p = json_dumps(obj, 0);
   json_decref(obj);
   singleton->pushInMessage(p);
   free(p);

   {
      cMyMutexLock lock(&clientsMutex);
      clients.erase(wsi);
      tell(eloWebSock, "Client logout, now %zu clients in list", clients.size());
   }
}

//***************************************************************************
// Client Count
//***************************************************************************

int cWebSock::getClientCount() // cppcheck-suppress unusedFunction
{
   int count = 0;

   cMyMutexLock lock(&clientsMutex);

   for (auto it = clients.begin(); it != clients.end(); ++it)
      count++;

   return count;
}

//***************************************************************************
// Set Client Type
//***************************************************************************

void cWebSock::setClientType(lws* wsi, ClientType type)
{
   cMyMutexLock lock(&clientsMutex);
   clients[wsi].type = type;
}

//***************************************************************************
// Push Message
//***************************************************************************

void cWebSock::pushOutMessage(const char* message, lws* wsi)
{
   cMyMutexLock lock(&clientsMutex);

   if (wsi)
   {
      if (clients.find(wsi) != clients.end())
         clients[wsi].pushMessage(message);
      else if ((ulong)wsi != (ulong)-1)
         tell(eloAlways, "client %ld not found!", (ulong)wsi);
   }
   else
   {
      for (auto it = clients.begin(); it != clients.end(); ++it)
         if (it->second.wsi)                                 // only the established connections
            it->second.pushMessage(message);
   }
}

//***************************************************************************
// Get Integer Parameter
//***************************************************************************

int cWebSock::getIntParameter(lws* wsi, const char* name, int def) // cppcheck-suppress unusedFunction
{
   char buf[100] {};
   const char* arg = lws_get_urlarg_by_name(wsi, name, buf, 100);

   return arg ? atoi(arg) : def;
}

//***************************************************************************
// Get String Parameter
//***************************************************************************

const char* cWebSock::getStrParameter(lws* wsi, const char* name, const char* def) // cppcheck-suppress unusedFunction
{
   static char buf[512+TB] {};
   const char* arg = lws_get_urlarg_by_name(wsi, name, buf, 512);

   return arg ? arg : def;
}

//***************************************************************************
// Method Of
//***************************************************************************

const char* cWebSock::methodOf(const char* url) // cppcheck-suppress unusedFunction
{
   const char* p {};

   if (url && (p = strchr(url+1, '/')))
      return p+1;

   return "";
}

//***************************************************************************
// Dispatch Data Request
//***************************************************************************

int cWebSock::dispatchDataRequest(const lws* wsi, const SessionData* sessionData, const char* url) // cppcheck-suppress unusedFunction
{
   int statusCode = HTTP_STATUS_NOT_FOUND;

   // const char* method = methodOf(url);

   // if (strcmp(method, "getenv") == 0)
   //    statusCode = doEnvironment(wsi, sessionData);

   return statusCode;
}
