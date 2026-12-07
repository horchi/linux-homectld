//***************************************************************************
// Automation Control
// File vdrproxy.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 02.12.2026 - Jörg Wendel
//***************************************************************************
//
// Proxy to the osd2web plugin of the VDRs, the VDR page (vdr.js) shows the remote
//   control of osd2web (fb.html) in an iframe, it exists only once (in osd2web)
//
//   https://<homectld>/osd2web/<vdr>/<path>?<args>
//        -> http://<host:port of the VDR>/<path>?<args>     (fb.html, fb.js, skins/..., data/...)
//   wss://<homectld>/osd2web/<vdr>/                          (protocol 'osd2vdr')
//        -> websocket tunnel to ws://<host:port of the VDR>
//
//   osd2web is plain http, on a https WEBIF the browser blocks it (mixed content),
//   by the proxy the remote has the origin (and the TLS) of the WEBIF (like epghttpd)
//
//   osd2web addresses its websocket ("ws://" + location.host) and its images ("/data/...")
//   absolute, both are rewritten in the javascript files to the proxy path of the VDR
//
//   only to the VDRs of the config 'vdr' and only with the token of a user with
//   control rights (registered at the login of the WEBIF, see performLogin), vdr.js
//   passes it as cookie 'homectldVdr' (path /osd2web), the browser sends it with all
//   requests of the iframe and with the websocket handshake
//
//   the frames are passed through one by one (fragments too), the browser gets
//   the connection at once, the one to osd2web follows
//***************************************************************************

#include "lib/curl.h"

#include "websock.h"

//***************************************************************************
// Settings (by the daemon)
//***************************************************************************

void cWebSock::setVdrUrls(const std::map<std::string,std::string>& urls)
{
   cMyMutexLock lock(&vdrMutex);
   vdrUrls = urls;
}

void cWebSock::setProxyToken(const std::string& token, bool allowed)
{
   cMyMutexLock lock(&vdrMutex);

   if (token.empty())
      return;

   if (allowed)
      proxyTokens.insert(token);
   else
      proxyTokens.erase(token);
}

// after a change of the users (rights, token, deleted), the clients register again with their next login

void cWebSock::clearProxyTokens()
{
   cMyMutexLock lock(&vdrMutex);
   proxyTokens.clear();
}

//***************************************************************************
// URL Encode / Decode
//***************************************************************************

static std::string urlEncode(const std::string& s)
{
   static const char* hex {"0123456789ABCDEF"};
   std::string res;

   for (const unsigned char c : s)
   {
      if (isalnum(c) || strchr("-_.~", c))
         res += (char)c;
      else
      {
         res += '%';
         res += hex[c >> 4];
         res += hex[c & 0x0f];
      }
   }

   return res;
}

static std::string urlDecode(const std::string& s)
{
   std::string res;

   for (size_t i = 0; i < s.size(); i++)
   {
      if (s[i] == '%' && i + 2 < s.size() && isxdigit(s[i+1]) && isxdigit(s[i+2]))
      {
         res += (char)strtol(s.substr(i+1, 2).c_str(), nullptr, 16);
         i += 2;
      }
      else
         res += s[i];
   }

   return res;
}

//***************************************************************************
// Split Path
//   '/osd2web/<vdr>/<path>' -> name of the VDR and path (without leading '/'),
//   lws passes the path decoded, the name is decoded again only if it is still encoded
//***************************************************************************

static bool vdrSplitPath(const std::string& uri, std::string& name, std::string& path)
{
   static const std::string prefix {"/osd2web/"};

   if (uri.compare(0, prefix.size(), prefix) != 0)
      return false;

   std::string rest {uri.substr(prefix.size())};
   rest = rest.substr(0, rest.find('?'));

   size_t slash {rest.find('/')};
   name = urlDecode(rest.substr(0, slash));
   path = slash == std::string::npos ? "" : rest.substr(slash + 1);

   return !name.empty();
}

//***************************************************************************
// Proxy Allowed
//   checks token (cookie) and VDR, returns 'host:port' of the VDR
//***************************************************************************

bool cWebSock::vdrProxyAllowed(lws* wsi, const std::string& name, std::string& url)
{
   char token[200+TB] {};
   size_t len {sizeof(token)};

   if (lws_http_cookie_get(wsi, "homectldVdr", token, &len) != 0)
      *token = '\0';

   cMyMutexLock lock(&vdrMutex);

   if (proxyTokens.find(urlDecode(token)) == proxyTokens.end())
   {
      tell(eloWebSock, "VDR proxy: Rejecting request for '%s', no valid token", name.c_str());
      return false;
   }

   auto it = vdrUrls.find(name);

   if (it == vdrUrls.end() || it->second.empty())
   {
      tell(eloAlways, "VDR proxy: VDR '%s' not configured", name.c_str());
      return false;
   }

   url = it->second;

   return true;
}

// the websocket request: path by GET (http/1.1) or ':path' (h2)

static std::string vdrRequestUri(lws* wsi)
{
   char uri[512+TB] {};

   if (lws_hdr_copy(wsi, uri, sizeof(uri), WSI_TOKEN_GET_URI) <= 0
       && lws_hdr_copy(wsi, uri, sizeof(uri), WSI_TOKEN_HTTP_COLON_PATH) <= 0)
      *uri = '\0';

   return uri;
}

//***************************************************************************
// Serve VDR File
//   files of osd2web (fb.html, fb.js, skins, ...) and its images (data/...)
//***************************************************************************

static void replaceAll(std::string& s, const std::string& from, const std::string& to)
{
   for (size_t pos = s.find(from); pos != std::string::npos; pos = s.find(from, pos + to.size()))
      s.replace(pos, from.size(), to);
}

int cWebSock::serveVdrFile(lws* wsi, const char* uri)
{
   std::string name, path, vdrUrl;

   if (!vdrSplitPath(uri, name, path) || !vdrProxyAllowed(wsi, name, vdrUrl))
      return lws_return_http_status(wsi, HTTP_STATUS_FORBIDDEN, nullptr) ? fail : success;

   if (path.empty())
      path = "fb.html";

   if (path.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-/") != std::string::npos
       || path.find("..") != std::string::npos || path.find("//") != std::string::npos || path[0] == '/')
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;

   // the arguments are passed decoded by lws, one fragment per argument

   std::string args;
   char arg[512+TB] {};

   for (int i = 0; lws_hdr_copy_fragment(wsi, arg, sizeof(arg), WSI_TOKEN_HTTP_URI_ARGS, i) > 0; i++)
   {
      const char* eq {strchr(arg, '=')};
      args += args.empty() ? "?" : "&";

      if (eq)
         args += urlEncode(std::string(arg, eq - arg)) + "=" + urlEncode(eq + 1);
      else
         args += urlEncode(arg);
   }

   std::string url {"http://" + vdrUrl + "/" + path + args};
   MemoryStruct data;
   int size {0};
   cCurl vdrCurl;

   // the VDR is in the LAN - short timeout, it blocks the web socket thread meanwhile

   if (vdrCurl.downloadFile(url.c_str(), size, &data, 3) != success || data.statusCode != 200 || !data.memory || !size)
   {
      vdrCurl.exit();
      tell(eloWebSock, "HTTP: '%s' not available", url.c_str());
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;
   }

   vdrCurl.exit();

   if (data.memory[size-1] == '\0')       // the terminator of curl may be counted in size
      size--;

   // images (channel logos, event and recording images)

   if (path.compare(0, 5, "data/") == 0)
      return serveImageData(wsi, data.memory, size, true, url.c_str());

   const char* suffix {suffixOf(path.c_str())};
   const char* mime {};

   if      (strcmp(suffix, "html") == 0)  mime = "text/html";
   else if (strcmp(suffix, "css") == 0)   mime = "text/css";
   else if (strcmp(suffix, "js") == 0)    mime = "application/javascript";
   else if (strcmp(suffix, "map") == 0)   mime = "application/json";
   else if (strcmp(suffix, "json") == 0)  mime = "application/json";
   else if (strcmp(suffix, "png") == 0)   mime = "image/png";
   else if (strcmp(suffix, "jpg") == 0)   mime = "image/jpeg";
   else if (strcmp(suffix, "gif") == 0)   mime = "image/gif";
   else if (strcmp(suffix, "ico") == 0)   mime = "image/x-icon";
   else if (strcmp(suffix, "woff2") == 0) mime = "font/woff2";
   else if (strcmp(suffix, "woff") == 0)  mime = "font/woff";
   else if (strcmp(suffix, "ttf") == 0)   mime = "font/ttf";

   if (!mime)
   {
      tell(eloAlways, "HTTP: '%s' not served by the VDR proxy (type)", url.c_str());
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;
   }

   std::string body(data.memory, size);

   if (strcmp(suffix, "js") == 0)
   {
      // websocket and images of osd2web are absolute -> to the proxy path of this VDR

      const std::string base {"/osd2web/" + urlEncode(name) + "/"};
      const std::string wsUrl {"(location.protocol == \"https:\" ? \"wss://\" : \"ws://\") + location.host + \"" + base + "\""};

      replaceAll(body, "\"ws://\" + location.hostname + \":\" + location.port", wsUrl);
      replaceAll(body, "\"ws://\" + location.host", wsUrl);
      replaceAll(body, "\"ws://\"+location.host", wsUrl);
      replaceAll(body, "\"/data/", "\"" + base + "data/");
      replaceAll(body, "'/data/", "'" + base + "data/");
   }

   // no-cache: the files change with an update of osd2web

   int status = serveData(wsi, body.data(), (int)body.size(), mime, "no-cache", nullptr, url.c_str());

   if (status == success)
      tell(eloWebSock, "-> HTTP '%s' served (%zu bytes)", url.c_str(), body.size());

   return status;
}


//***************************************************************************
// Frame Queue
//***************************************************************************

void cWebSock::vdrQueueFrame(lws* wsi, std::deque<VdrFrame>& queue, const void* in, size_t len)
{
   VdrFrame frame;

   frame.buffer.resize(LWS_PRE + len);
   memcpy(frame.buffer.data() + LWS_PRE, in, len);
   frame.binary = lws_frame_is_binary(wsi);
   frame.first = lws_is_first_fragment(wsi);
   frame.final = lws_is_final_fragment(wsi);

   queue.push_back(std::move(frame));
}

int cWebSock::vdrWriteFrame(lws* wsi, std::deque<VdrFrame>& queue)
{
   if (queue.empty())
      return 0;

   VdrFrame& frame {queue.front()};
   size_t len {frame.buffer.size() - LWS_PRE};
   int flags {lws_write_ws_flags(frame.binary ? LWS_WRITE_BINARY : LWS_WRITE_TEXT, frame.first, frame.final)};

   if (lws_write(wsi, frame.buffer.data() + LWS_PRE, len, (lws_write_protocol)flags) < (int)len)
      return -1;

   queue.pop_front();

   if (!queue.empty())
      lws_callback_on_writable(wsi);

   return 0;
}

//***************************************************************************
// Detach - one side of the tunnel is gone, the other is closed too
//***************************************************************************

void cWebSock::vdrDetach(VdrTunnel* tunnel, lws* wsi)
{
   if (!tunnel)
      return;

   if (tunnel->browser == wsi)
   {
      tunnel->browser = nullptr;

      if (tunnel->vdr)
         lws_set_timeout(tunnel->vdr, PENDING_TIMEOUT_KILLED_BY_PARENT, LWS_TO_KILL_ASYNC);
   }
   else if (tunnel->vdr == wsi)
   {
      lws_set_opaque_user_data(wsi, nullptr);
      tunnel->vdr = nullptr;

      if (tunnel->browser)
         lws_set_timeout(tunnel->browser, PENDING_TIMEOUT_KILLED_BY_PARENT, LWS_TO_KILL_ASYNC);
   }

   if (!tunnel->browser && !tunnel->vdr)
   {
      tell(eloWebSock, "VDR proxy: Tunnel to '%s' closed", tunnel->name.c_str());
      delete tunnel;
   }
}

//***************************************************************************
// Callback of the Protocol 'osd2vdr'
//   server side: connection of the browser, client side: connection to osd2web
//***************************************************************************

int cWebSock::callbackVdr(lws* wsi, lws_callback_reasons reason, void* user, void* in, size_t len)
{
   constexpr size_t queueHigh {200};      // frames, stop reading the other side
   constexpr size_t queueLow {50};        // frames, continue reading

   VdrSession* session {(VdrSession*)user};

   switch (reason)
   {
      // -----------------------------
      // browser

      case LWS_CALLBACK_FILTER_PROTOCOL_CONNECTION:
      {
         std::string url, name, path;
         return vdrSplitPath(vdrRequestUri(wsi), name, path) && vdrProxyAllowed(wsi, name, url) ? 0 : 1;   // != 0 -> rejected
      }

      case LWS_CALLBACK_ESTABLISHED:
      {
         std::string url, name, path;

         if (!session || !vdrSplitPath(vdrRequestUri(wsi), name, path) || !vdrProxyAllowed(wsi, name, url))
            return -1;

         size_t pos = url.rfind(':');
         std::string host {url.substr(0, pos)};
         int port {pos != std::string::npos ? atoi(url.c_str() + pos + 1) : 80};

         VdrTunnel* tunnel = new VdrTunnel;
         tunnel->browser = wsi;
         tunnel->name = name;
         session->tunnel = tunnel;

         std::string origin {"http://" + url};
         lws_client_connect_info info {};

         info.context = lws_get_context(wsi);
         info.vhost = lws_get_vhost(wsi);
         info.address = host.c_str();
         info.port = port;
         info.path = "/";
         info.host = url.c_str();
         info.origin = origin.c_str();
         info.protocol = "osd2vdr";
         info.local_protocol_name = "osd2vdr";
         info.opaque_user_data = tunnel;

         tell(eloWebSock, "VDR proxy: Connecting '%s' at '%s'", name.c_str(), url.c_str());

         lws* vdr {lws_client_connect_via_info(&info)};

         if (!vdr)
         {
            // the connect failed at once (the error callback may have detached the VDR side already)

            tell(eloWebSock, "VDR proxy: Connect to '%s' at '%s' failed", name.c_str(), url.c_str());
            session->tunnel = nullptr;
            delete tunnel;
            return -1;
         }

         tunnel->vdr = vdr;

         break;
      }

      case LWS_CALLBACK_RECEIVE:
      {
         VdrTunnel* tunnel {session ? session->tunnel : nullptr};

         if (!tunnel || !tunnel->vdr)
            return -1;

         vdrQueueFrame(wsi, tunnel->toVdr, in, len);

         if (tunnel->vdrConnected)
            lws_callback_on_writable(tunnel->vdr);

         if (tunnel->toVdr.size() > queueHigh && !tunnel->browserBlocked)
         {
            tunnel->browserBlocked = true;
            lws_rx_flow_control(wsi, 0);
         }

         break;
      }

      case LWS_CALLBACK_SERVER_WRITEABLE:
      {
         VdrTunnel* tunnel {session ? session->tunnel : nullptr};

         if (!tunnel)
            return -1;

         if (vdrWriteFrame(wsi, tunnel->toBrowser) < 0)
            return -1;

         if (tunnel->vdrBlocked && tunnel->vdr && tunnel->toBrowser.size() < queueLow)
         {
            tunnel->vdrBlocked = false;
            lws_rx_flow_control(tunnel->vdr, 1);
         }

         break;
      }

      case LWS_CALLBACK_CLOSED:
      {
         if (session && session->tunnel)
         {
            VdrTunnel* tunnel {session->tunnel};
            session->tunnel = nullptr;
            vdrDetach(tunnel, wsi);
         }

         break;
      }

      // -----------------------------
      // osd2web

      case LWS_CALLBACK_CLIENT_ESTABLISHED:
      {
         VdrTunnel* tunnel {(VdrTunnel*)lws_get_opaque_user_data(wsi)};

         if (!tunnel)
            return -1;

         tell(eloWebSock, "VDR proxy: Tunnel to '%s' opened", tunnel->name.c_str());
         tunnel->vdrConnected = true;

         if (!tunnel->toVdr.empty())
            lws_callback_on_writable(wsi);

         break;
      }

      case LWS_CALLBACK_CLIENT_RECEIVE:
      {
         VdrTunnel* tunnel {(VdrTunnel*)lws_get_opaque_user_data(wsi)};

         if (!tunnel || !tunnel->browser)
            return -1;

         vdrQueueFrame(wsi, tunnel->toBrowser, in, len);
         lws_callback_on_writable(tunnel->browser);

         if (tunnel->toBrowser.size() > queueHigh && !tunnel->vdrBlocked)
         {
            tunnel->vdrBlocked = true;
            lws_rx_flow_control(wsi, 0);
         }

         break;
      }

      case LWS_CALLBACK_CLIENT_WRITEABLE:
      {
         VdrTunnel* tunnel {(VdrTunnel*)lws_get_opaque_user_data(wsi)};

         if (!tunnel)
            return -1;

         if (vdrWriteFrame(wsi, tunnel->toVdr) < 0)
            return -1;

         if (tunnel->browserBlocked && tunnel->browser && tunnel->toVdr.size() < queueLow)
         {
            tunnel->browserBlocked = false;
            lws_rx_flow_control(tunnel->browser, 1);
         }

         break;
      }

      case LWS_CALLBACK_CLIENT_CONNECTION_ERROR:
      {
         VdrTunnel* tunnel {(VdrTunnel*)lws_get_opaque_user_data(wsi)};

         if (tunnel)
         {
            tell(eloWebSock, "VDR proxy: Connection to '%s' failed (%s)", tunnel->name.c_str(),
                 in ? (const char*)in : "-");

            if (!tunnel->vdr)            // failed within lws_client_connect_via_info()
               tunnel->vdr = wsi;

            vdrDetach(tunnel, wsi);
         }

         break;
      }

      case LWS_CALLBACK_CLIENT_CLOSED:
      case LWS_CALLBACK_WSI_DESTROY:
      {
         VdrTunnel* tunnel {(VdrTunnel*)lws_get_opaque_user_data(wsi)};

         if (tunnel && tunnel->vdr == wsi)
            vdrDetach(tunnel, wsi);

         break;
      }

      default:
         break;
   }

   return 0;
}
