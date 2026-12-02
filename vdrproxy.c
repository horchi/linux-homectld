//***************************************************************************
// Automation Control
// File vdrproxy.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 02.12.2026 - Jörg Wendel
//***************************************************************************
//
// Proxy for the VDR remote (vdr.js) to the osd2web plugin of the VDRs
//
//   wss://<homectld>/osd2web?vdr=<name>&token=<token>         (protocol 'osd2vdr')
//        -> websocket tunnel to ws://<host:port of the VDR>
//   https://<homectld>/osd2web/data/channellogo?vdr=<name>&token=<token>&name=..&id=..
//        -> http://<host:port of the VDR>/data/channellogo?name=..&id=..
//
//   osd2web is plain http, on a https WEBIF the browser blocks it (mixed content),
//   by the proxy the remote has the origin (and the TLS) of the WEBIF (like epghttpd)
//
//   only to the VDRs of the config 'vdr' and only with the token of a user with
//   control rights (registered at the login of the WEBIF, see performLogin)
//
//   the frames are passed through one by one (fragments too), the browser gets
//   the connection at once, the one to osd2web follows; vdr.js takes the VDR as
//   online not before the first message of osd2web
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
// Proxy Allowed
//   checks token and VDR of the request, returns 'host:port' of the VDR
//***************************************************************************

bool cWebSock::vdrProxyAllowed(lws* wsi, std::string& url, std::string& name)
{
   char vdr[100+TB] {};
   char token[200+TB] {};

   if (lws_get_urlarg_by_name_safe(wsi, "vdr", vdr, sizeof(vdr)) <= 0)
      return false;

   if (lws_get_urlarg_by_name_safe(wsi, "token", token, sizeof(token)) <= 0)
      *token = '\0';

   name = vdr;

   cMyMutexLock lock(&vdrMutex);

   if (proxyTokens.find(token) == proxyTokens.end())
   {
      tell(eloWebSock, "VDR proxy: Rejecting request for '%s', no valid token", vdr);
      return false;
   }

   auto it = vdrUrls.find(name);

   if (it == vdrUrls.end() || it->second.empty())
   {
      tell(eloAlways, "VDR proxy: VDR '%s' not configured", vdr);
      return false;
   }

   url = it->second;

   return true;
}

//***************************************************************************
// Serve Channel Logo
//***************************************************************************

static std::string urlEncode(const char* s)
{
   static const char* hex {"0123456789ABCDEF"};
   std::string res;

   for (const unsigned char* p = (const unsigned char*)s; *p; p++)
   {
      if (isalnum(*p) || strchr("-_.~", *p))
         res += (char)*p;
      else
      {
         res += '%';
         res += hex[*p >> 4];
         res += hex[*p & 0x0f];
      }
   }

   return res;
}

int cWebSock::serveVdrLogo(lws* wsi)
{
   std::string vdrUrl, vdrName;

   if (!vdrProxyAllowed(wsi, vdrUrl, vdrName))
      return lws_return_http_status(wsi, HTTP_STATUS_FORBIDDEN, nullptr) ? fail : success;

   char name[200+TB] {};
   char id[100+TB] {};

   lws_get_urlarg_by_name_safe(wsi, "name", name, sizeof(name));
   lws_get_urlarg_by_name_safe(wsi, "id", id, sizeof(id));

   std::string url {"http://" + vdrUrl + "/data/channellogo?name=" + urlEncode(name) + "&id=" + urlEncode(id)};
   MemoryStruct data;
   int size {0};
   cCurl vdrCurl;

   // the VDR is in the LAN - short timeout, it blocks the web socket thread meanwhile

   if (vdrCurl.downloadFile(url.c_str(), size, &data, 3) != success || data.statusCode != 200 || !data.memory || size < 4)
   {
      vdrCurl.exit();
      tell(eloWebSock, "HTTP: Channel logo '%s' not available", url.c_str());
      return lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, nullptr) ? fail : success;
   }

   vdrCurl.exit();

   int status = serveImageData(wsi, data.memory, size, true, url.c_str());

   if (status == success)
      tell(eloWebSock, "-> HTTP channel logo '%s' served (%d bytes)", url.c_str(), size);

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
         std::string url, name;
         return vdrProxyAllowed(wsi, url, name) ? 0 : 1;     // != 0 -> rejected
      }

      case LWS_CALLBACK_ESTABLISHED:
      {
         std::string url, name;

         if (!session || !vdrProxyAllowed(wsi, url, name))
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
