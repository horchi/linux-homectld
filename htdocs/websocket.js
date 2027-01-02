/* WebsocketClient, usage:
   wsClient = new WebSocketClient({
   url: "ws://" + location.host,
   protocol: "optional",
   autoReconnectInterval: 5000, // default is 0, without reconnect
   onopen: () => {  ...  },
   onmessage: (msg) => {  ...  },
   onclose: function () {  ...  },
   onerror: function (err) {  ...  }
   });
*/

// export default function WebSocketClient(opt)

window.WebSocketClient = function(opt)
{
   if (!window.WebSocket)
      return false;

   var client = this;
   var queue = [];
   var reconnectTimer = null;
   var fastRetryUntil = 0;

   this.onclose = function () {
      console.log("websocket connection closed");
   }
   this.onerror = function (err) {
      console.log("websocket error: ", err);
   }
   for (var key in opt)
      this[key] = opt[key];
   this.reconnect = function (e) {
      if (client.autoReconnectInterval) {
         let interval = Date.now() < fastRetryUntil ? 0 : client.autoReconnectInterval;
         fastRetryUntil = 0;          // only once, then with the normal interval
         console.log(`WebSocketClient: retry in ${interval}ms`, e);
         clearTimeout(reconnectTimer);
         reconnectTimer = setTimeout(function () {
            console.log("WebSocketClient: reconnecting...");
            client.open();
         }, interval);
      }
   }
   this.send = function (JSONobj) {
      if (queue)
         queue.push(JSONobj);
      else
         client.ws.send(JSON.stringify(JSONobj));
   }
   this.open = function () {
      clearTimeout(reconnectTimer);
      reconnectTimer = null;
      client.ws = new WebSocket(client.url, client.protocol);
      // showInfoDialog({'message' : 'XXDEB try opening socket'});
      // showInfoDialog({'message' : client.url});
      // showInfoDialog({'message' : client.protocol});
      client.ws.onopen = function(e){
         // showInfoDialog({'message' : 'XXDEB client.ws.onopen'});
         if (queue) {
            var JSONobj;
            while ((JSONobj=queue.shift()))
               client.ws.send(JSON.stringify(JSONobj));
            queue = null;
         }
         client.onopen && client.onopen(e);
      }
      client.ws.onmessage = client.onmessage;
      client.ws.onclose = function (e) {
         queue= [];
         switch (e) {
         case 1000:  // CLOSE_NORMAL
            console.log("WebSocket: closed");
            break;
         default:    // Abnormal closure
            client.reconnect(e);
            break;
         }
         client.onclose && client.onclose(e);
      };
      client.ws.onerror = function (e) {
         // showInfoDialog({'message' : 'XXDEB client.ws.onerror'});
         switch (e.code) {
         case 'ECONNREFUSED':
            client.reconnect(e);
            break;
         default:
            client.onerror || client.onerror(e);
            break;
         }
      };
   }
   this.close = function () {
      clearTimeout(reconnectTimer);
      reconnectTimer = null;
      client.ws.onerror = client.ws.onclose = client.ws.onmessage = null;
      client.ws.close();
   }
   this.reopen = function () {
      client.close();
      queue = queue || [];            // collect until the new socket is open
      client.onclose && client.onclose();
      client.open();
   }
   // the page is visible again: don't wait for the reconnect interval. An open socket isn't touched,
   //   but if its (delayed) close event arrives in the next seconds the reconnect follows at once
   this.wakeUp = function () {
      if (client.ws.readyState == WebSocket.CLOSING || client.ws.readyState == WebSocket.CLOSED)
         client.reopen();
      else
         fastRetryUntil = Date.now() + 3000;
   }
   this.open();
   return this;
}
