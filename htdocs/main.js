/*
 *  main.js
 *
 *  (c) 2020-2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 */

var WebSocketClient = window.WebSocketClient
var pingTimeoutMs = 4000;
var colorStyle = null;
var isDaytime = false;
var daytimeCalcAt = null;
var schemaEditActive = false;

var onSmalDevice = false;
var isActive = null;
var socket = null;
var lastPingAt = 0;
var lastVisibleAt = 0;
var config = {};
var environment = {};
var commands = {};
var daemonState = {};

var widgetTypes = {};
var valueTypes = [];
var valueFacts = {};
var dashboards = {};
var allSensors = [];
var wifis = [];
var images = [];
var systemServices = [];
var syslogs = [];
var syslogFilter = "";
var sysSvcFilter = "";
var currentPage = "dashboard";
var startPage = null;
var loginRequested = false;      // gettoken sent by doLogin(), only its reject is a failed login
var actDashboard = -1;
var actDashboardIndex = -1;
var s3200State = {};
var widgetCharts = {};
var theChart = null;
var theChartRange = null;
var theChartStart = null;
var chartDialogSensor = "";
var chartDialogKey = "";        // key des Sensors im Chart Dialog
var chartDialogDayOffset = 0;   // Anzahl Tage die zurück geblättert wurde (0 = aktuell)
var chartBookmarks = {};
var infoDialogTimer = null;
var grouplist = {};

var lmcData = {};

var setupMode = false;
var dashboardGroup = 0;
var kioskBackTime = 0;
var kioskMode = null;    // 0 - with menu,    normal dash symbols, normal-widget-height
                         // 1 - without menu, big dash symbols,    kiosk-widget-height
                         // 2 - with menu,    big dash symbols,    kiosk-widget-height
                         // 3 - with menu,    big dash symbols,    normal-widget-height
                         // 4 - like 1 but without the dashboard bar

var heightFactor = null;
var sab = 0;             // env(safe-area-inset-bottom)

var controlContainerCollapsed = false;
var lastSetupPage = null;
var lastSetupAction = null;
var setupPages = ['setup', 'sensorsetup', 'userdetails', 'alerts', 'images', 'groups', 'syslog', 'system', 'commands', 'readme', 'hasp', 'homematic', 'htmlwidgets', 'mqttconverters', 'zigbee', 'dnsmasq'];

$('document').ready(function() {
   daemonState.state = -1;
   s3200State.state = -1;

   initFixedMenu();

   const urlParams = new URLSearchParams(window.location.search);
   kioskMode = urlParams.get('kiosk');
   heightFactor = urlParams.get('heightFactor');
   dashboardGroup = urlParams.get('group') != null ? urlParams.get('group') : 0;
   kioskBackTime = urlParams.get('backTime');
   console.log("kioskMode", kioskMode, "heightFactor", heightFactor);
   console.log("dashboardGroup" + " : " + dashboardGroup);
   startPage = urlParams.get('page') != null ? urlParams.get('page') : null;
   actDashboard = urlParams.get('dash') != null ? urlParams.get('dash') : -1;

   if (!startPage)
      startPage = localStorage.getItem(storagePrefix + 'startPage');

   if (actDashboard == -1) {
      actDashboard = localStorage.getItem(storagePrefix + 'actDashboard');
      actDashboardIndex = parseInt(localStorage.getItem(storagePrefix + 'actDashboardIndex')) || 0;
   }

   lastSetupPage = localStorage.getItem(storagePrefix + 'lastSetupPage');
   lastSetupAction = localStorage.getItem(storagePrefix + 'lastSetupAction');
   controlContainerCollapsed = localStorage.getItem(storagePrefix + 'controlContainerCollapsed') == 'true';
   console.log("actDashboard: " + actDashboard);
   console.log("currentPage: " + currentPage);
   console.log("startPage: " + startPage);

   let connectUrl = "";

   if (window.location.href.startsWith("https"))
      connectUrl = "wss://" + location.hostname + ":" + location.port;
   else
      connectUrl = "ws://" + location.hostname + ":" + location.port;

   let protocol = myProtocol;

   moment.locale('de');   // for the time axis labels of Chart.js

   // dialog default ENTER action always on the last button
   //   and focus ist at open

   $(document).on('keydown', '.ui-dialog-content', function(e) {
      if (e.key === 'Enter' && !$(e.target).is('textarea, button, select'))
         $(this).closest('.ui-dialog').find('.ui-button-primary').trigger('click');
   });

   $.ui.dialog.prototype._focusTabbable = function() {
      this.uiDialog.find('.ui-dialog-buttonset button:last')
         .addClass('ui-button-primary')
         .focus();
   };

   connectWebSocket(connectUrl, protocol);
   document.addEventListener('visibilitychange', onVisibilityChange);
   colorStyle = getComputedStyle(document.body);
   $('#socketState').click(function() { daemonStateDlg(); });
});

var socketStateInterval = null;

function onSocketConnect(protocol)
{
   let token = localStorage.getItem(storagePrefix + 'Token');
   let user = localStorage.getItem(storagePrefix + 'User');

   if (token == null) token = "";
   if (user == null)  user = "";

   socket.send({ "event" : "login", "object" :
                 { "type" : "active",
                   "user" : user,
                   "page" : currentPage,
                   "token" : token,
                   "url" : window.location.href }
               });

   if (socketStateInterval)
      clearInterval(socketStateInterval);

   socketStateInterval = setInterval(function() {
      updateSocketState();
   }, 1*1000);

   onSmalDevice = window.matchMedia("(max-width: 740px)").matches;
   // console.log("onSmalDevice : " + onSmalDevice);

   mainMenuSel(currentPage);
   sab = parseInt(getComputedStyle(document.documentElement).getPropertyValue("--sab"));
}

function connectWebSocket(useUrl, protocol)
{
   console.log("try opening socket " + protocol);

   socket = new WebSocketClient({
      url: useUrl,
      protocol: protocol,
      autoReconnectInterval: 1000,
      onopen: function () {
         console.log("socket opened " + socket.protocol);
         mainNavSetConn('online');
         if (isActive === null)     // wurde beim Schliessen auf null gesetzt
            onSocketConnect(protocol);

         // just back in the foreground: not in this moment, see the note at checkWebifUpdate()

         if (Date.now() - lastVisibleAt < 5000)
            setTimeout(function() { checkWebifUpdate('connect'); }, 2000);
         else
            checkWebifUpdate('connect');
      }, onclose: function () {
         isActive = null;           // auf null setzen, damit ein neues login aufgerufen wird
         mainNavSetConn('connecting');
      }, onmessage: function (msg) {
         dispatchMessage(msg.data)
      }.bind(this)
   });

   if (!socket)
      return !($el.innerHTML = "Your Browser will not support Websockets!");
}

//***************************************************************************
// Back in the foreground
//   iOS freezes a home screen app in the background and drops its connection, sometimes
//   without a close event. The daemon sends a ping every 2 seconds, browsers which keep
//   the connection in the background (PC, Android) receive them there too, so for them
//   the last ping is recent and nothing happens here.
//***************************************************************************

function onVisibilityChange()
{
   if (document.visibilityState != 'visible' || !socket || !socket.ws)
      return;

   lastVisibleAt = Date.now();

   let silent = lastVisibleAt - lastPingAt > 10000;

   socket.wakeUp();

   let ws = socket.ws;

   if (!silent || ws.readyState != WebSocket.OPEN)
      return;

   // open, but nothing received for a while: dead if the next ping is missing too

   setTimeout(function() {
      if (socket.ws === ws && ws.readyState == WebSocket.OPEN && lastPingAt < lastVisibleAt &&
          document.visibilityState == 'visible') {
         console.log("No ping since the page is visible again, reconnecting");
         socket.reopen();
      }
   }, 2500);
}

//***************************************************************************
// WEBIF update check
//   index.html is delivered 'no-store' and references the assets by content hash,
//   but iOS keeps the start page of a home screen app in its own cache: the old page
//   with the old asset URLs comes up, even after a force quit. So the page compares
//   its build (meta 'webif-build', set by htdocs/genindex.sh) with the current
//   index.html on every socket connect (page load, reconnect after a daemon restart
//   or a network change) and reloads itself on a difference. If the plain reload
//   delivers the old page again, the second attempt navigates to a fresh URL
//   (query 'r=<build>').
//   Note: no check on 'visibilitychange' / 'pageshow' - a reload in the moment iOS
//   reads the page for 'Add to Home Screen' left the icon without the logo.
//***************************************************************************

var webifBuild = $('meta[name="webif-build"]').attr('content') || '';
var webifCheckedAt = 0;

function checkWebifUpdate(reason)
{
   if (!webifBuild || !window.fetch)
      return;

   let now = Date.now();

   if (now - webifCheckedAt < 30000)     // not more often than every 30 seconds
      return;

   webifCheckedAt = now;

   fetch(window.location.pathname + '?_=' + now, { cache: 'no-store' })
      .then(response => response.ok ? response.text() : '')
      .then(html => {
         let match = html.match(/name="webif-build" content="([0-9a-f]+)"/);

         if (!match)
            return;

         if (match[1] != webifBuild)
            reloadWebif(match[1], reason);
         else {
            localStorage.removeItem(storagePrefix + 'webifReload');   // up to date, forget the attempts

            // drop the 'r' of a fallback reload from the URL (iOS stores the URL with a home screen icon)

            let url = new URL(window.location.href);

            if (url.searchParams.has('r')) {
               url.searchParams.delete('r');
               window.history.replaceState(null, '', url.toString());
            }
         }
      })
      .catch(() => {});
}

function reloadWebif(build, reason)
{
   let key = storagePrefix + 'webifReload';
   let state = JSON.parse(localStorage.getItem(key) || '{}');
   let attempts = state.build == build ? state.attempts : 0;

   if (attempts >= 2) {
      console.log("WEBIF update " + webifBuild + " -> " + build + " pending, the reload failed twice");
      return;
   }

   console.log("WEBIF update " + webifBuild + " -> " + build + " (" + reason + "), reloading, attempt " + (attempts + 1));
   localStorage.setItem(key, JSON.stringify({ build: build, attempts: attempts + 1 }));

   if (attempts == 0)
      window.location.reload();
   else {
      let url = new URL(window.location.href);
      url.searchParams.set('r', build);
      window.location.replace(url.toString());
   }
}

function daemonStateDlg()
{
   let isOnline = daemonState.state != null && daemonState.state == 0;
   let isConnected = socket && socket.ws.readyState == WebSocket.OPEN;
   let form = '<div id="daemonStateDlg">';

   form += ' <div class="dialog-content">';

   if (isOnline) {
      form += '  <div style="display:flex;padding:2px;"><span style="width:30%;display:inline-block;">Läuft seit:</span><span display="inline-block">' + daemonState.runningsince + '</span></div>\n';
      form += '  <div style="display:flex;padding:2px;"><span style="width:30%;display:inline-block;">Version:</span> <span display="inline-block">' + daemonState.version + '</span></div>\n';
      form += '  <div style="display:flex;padding:2px;"><span style="width:30%;display:inline-block;">CPU Last:</span><span display="inline-block">' + daemonState.average0 + ' / ' + daemonState.average1 + ' / '  + daemonState.average2 + '</span></div>\n';
      form += '  <div style="display:flex;padding:2px;"><span style="width:30%;display:inline-block;">Verbunden:</span><span display="inline-block">' + (isConnected ? 'JA' : 'NEIN') + '</span></div>\n';
   }

   form += ' </div>';
   form += '</div>';

   $(form).dialog({
      title: config.instanceName + (isOnline ? ' - ONLINE' : ' - OFFLINE'),
      width: "400px",
      modal: true,
      resizable: false,
      closeOnEscape: true,
      hide: "fade",
      open: function(event, ui) {
         $('.ui-widget-overlay').bind('click', function()
                                      { $("#daemonStateDlg").dialog('close'); });
      },
      close: function() {
         $("body").off("click");
         $(this).dialog('destroy').remove();
      }
   });

}

var socketStateTimeInterval = null;

function updateSocketState()
{
   if (!$('#socketState').length)
      return ;

   // VDR did not support ping

   if (currentPage != "vdr") {
      let now = new Date().getTime();
      if (false && lastPingAt + pingTimeoutMs <= now) {
         console.log("Warning: Reconnecting web socket due to timeout, last keep alive was ", now - lastPingAt, "ms ago");
         socket.reopen();
         lastPingAt = new Date().getTime();
      }
   }

   let now = new Date();
   $('#footerTime').html(now.toTimeLocal());
}

function sleep(ms) {
   return new Promise(resolve => setTimeout(resolve, ms));
}

// date/time formatting via Intl, so these don't need moment. Careful: moment itself
//   can't be dropped, Chart.js 2.x uses it as its date adapter

const dateLocale = 'de-DE';

// names of our own, browsers without the German locale data of Intl
//   (some kiosk / WebView browsers) would fall back to 'Thursday', 'November', ...

const fmtWeekdayNames = [ 'Sonntag', 'Montag', 'Dienstag', 'Mittwoch', 'Donnerstag', 'Freitag', 'Samstag' ];
const fmtMonthNames = [ 'Januar', 'Februar', 'März', 'April', 'Mai', 'Juni', 'Juli',
                     'August', 'September', 'Oktober', 'November', 'Dezember' ];

function fmtWeekdayShort(date) {          // 'Di.'
   return fmtWeekdayNames[date.getDay()].substring(0, 2) + '.';
}

function fmtWeekdayDay(date) {            // 'Dienstag 4.'
   return fmtWeekdayNames[date.getDay()] + ' ' + date.getDate() + '.';
}

function fmtWeekdayDayMonth(date) {       // 'Dienstag 4. August'
   return fmtWeekdayDay(date) + ' ' + fmtMonthNames[date.getMonth()];
}

function fmtMonthYear(date) {             // 'August 2026'
   return fmtMonthNames[date.getMonth()] + ' ' + date.getFullYear();
}

function fmtTime(date) {                  // '15:26:41'
   return date.toLocaleTimeString(dateLocale, { hour12: false, hour: '2-digit', minute: '2-digit', second: '2-digit' });
}

function fmtHour(date) {                  // '15:00'
   return String(date.getHours()).padStart(2, '0') + ':00';
}

// sun times of the daemon (sensor SUN:0x01, see sun.c)

const sunRefs = { 'dawn': 'Morgendämmerung', 'sunrise': 'Sonnenaufgang', 'sunset': 'Sonnenuntergang', 'dusk': 'Abenddämmerung' };

function sunTimes() {
   let sensor = allSensors['SUN:0x01'];
   return sensor && sensor.sun && sensor.sun.sunrise != null ? sensor.sun : null;
}

// position of the sun now (like sunPosition() of the daemon) at the position of the sun times -> { azimuth, elevation }

function sunPositionNow() {
   let sun = sunTimes();

   if (!sun)
      return null;

   const toRad = Math.PI / 180, toDeg = 180 / Math.PI;
   let n = Date.now() / 86400000 + 2440587.5 - 2451545.0;
   let L = (280.460 + 0.9856474 * n) % 360;
   let g = ((357.528 + 0.9856003 * n) % 360) * toRad;
   let lambda = (L + 1.915 * Math.sin(g) + 0.020 * Math.sin(2 * g)) * toRad;
   let eps = (23.439 - 0.0000004 * n) * toRad;
   let ra = Math.atan2(Math.cos(eps) * Math.sin(lambda), Math.cos(lambda));
   let dec = Math.asin(Math.sin(eps) * Math.sin(lambda));
   let gmst = (18.697374558 + 24.06570982441908 * n) % 24;
   let H = (gmst * 15 + sun.longitude) * toRad - ra;
   let phi = sun.latitude * toRad;

   return {
      'elevation': Math.asin(Math.sin(phi) * Math.sin(dec) + Math.cos(phi) * Math.cos(dec) * Math.cos(H)) * toDeg,
      'azimuth': ((Math.atan2(-Math.sin(H), Math.tan(dec) * Math.cos(phi) - Math.sin(phi) * Math.cos(H)) * toDeg) + 360) % 360
   };
}

// start / end of a time range ('HH:MM' or dawn|sunrise|sunset|dusk) plus offset [min] -> 'HH:MM',
//   like sunResolve() of the daemon; null if the sun times are not known (yet)

function resolveTimeRef(ref, offset) {
   offset = parseInt(offset) || 0;
   let minutes = 0;

   if (!ref)
      return null;

   if (!sunRefs[ref]) {
      let [h, m] = ref.split(':').map(Number);
      minutes = h * 60 + m;
   }
   else {
      let sun = sunTimes();

      if (!sun)
         return null;

      let t = ref == 'dawn' ? (sun.dawn || sun.sunrise) : ref == 'dusk' ? (sun.dusk || sun.sunset) : sun[ref];

      if (!t)    // midnight sun / polar night, offset ignored
         return ((ref == 'dawn' || ref == 'sunrise') == sun.sunUp) ? '00:00' : '24:00';

      let d = new Date(t * 1000);
      minutes = d.getHours() * 60 + d.getMinutes();
   }

   minutes = ((minutes + offset) % 1440 + 1440) % 1440;
   return String(Math.floor(minutes / 60)).padStart(2, '0') + ':' + String(minutes % 60).padStart(2, '0');
}

// light rules of the switches / motion sensors (DZS, see lightrules.c) as text

function factTitle(key) {
   let f = valueFacts[key];
   return f ? (f.usrtitle ? f.usrtitle : f.title) : key;
}

//   a rule as { title, rows: [ [label, value] ] }, shown as block in the tab 'Regeln' of the info dialog

function lightRuleItem(rule, source) {   // title 'Bewegung → Folgen', rows Geräte, Helligkeit, Übergang, Aus nach, Zeitraum
   const actions = { 'toggle': 'Umschalten', 'on': 'An', 'off': 'Aus', 'follow': 'Folgen' };
   let title = (rule.trigger == 'button' ? 'Taste ' + rule.button : 'Bewegung') + ' → ' + (actions[rule.action] || rule.action);

   if (rule.enabled === false)
      title += ' (ausgeschaltet)';
   let rows = [];

   if (source)
      rows.push(['Auslöser', source]);

   rows.push(['Geräte', (rule.targets || []).map(t => factTitle(t) + ' (' + t + ')').join(', ') || '–']);

   if (rule.bri)
      rows.push(['Helligkeit', rule.bri + ' %']);
   if (rule.transition)
      rows.push(['Übergang', rule.transition + ' s']);
   if (rule.offAfter)
      rows.push(['Aus nach', prettyDuration(rule.offAfter)]);
   if (rule.condition) {
      rows.push(['Zeitraum', 'von ' + timeRefText(rule.condition.start, rule.condition.startOffset)]);
      rows.push(['', 'bis ' + timeRefText(rule.condition.end, rule.condition.endOffset)]);
   }
   if (rule.dateFrom && rule.dateTo)
      rows.push(['Gültig', rule.dateFrom + '. – ' + rule.dateTo + '.']);

   return { 'title': title, 'rows': rows };
}

function timeRangeItem(t, fact) {        // time control: rows An / Aus (blind: Zu / Auf), Gültig, Helligkeit / Position
   let st = fact.settings;
   let blind = fact.blind == true;
   let rows = [];

   rows.push([blind ? 'Zu' : 'An', timeRefText(t.start, t.startOffset)]);
   rows.push([blind ? 'Auf' : 'Aus', timeRefText(t.end, t.endOffset)]);

   if (t.dateFrom && t.dateTo)
      rows.push(['Gültig', t.dateFrom + '. – ' + t.dateTo + '.']);

   if (blind)
      rows.push(['Position', 'Zu ' + (t.levelIn != null ? t.levelIn : st.levelIn != null ? st.levelIn : 0) + ' % / Auf ' +
                 (t.levelOut != null ? t.levelOut : st.levelOut != null ? st.levelOut : 100) + ' %']);
   else if (fact.light && st.bri)
      rows.push(['Helligkeit', st.bri + ' %']);

   return { 'title': 'Zeitsteuerung' + (st.timesEnabled === false || t.enabled === false ? ' (ausgeschaltet)' : ''), 'rows': rows };
}

function lightRulesFor(key) {         // rules of a sensor, or the rules switching a light / output -> [ item ]
   let fact = valueFacts[key];
   let items = [];

   if (!fact)
      return items;

   if (fact.blind && fact.settings && fact.settings.shade && fact.settings.shade.enabled) {
      let sh = fact.settings.shade;
      let rows = [];

      rows.push(['Position', sh.level + ' %']);
      rows.push(['Sonne', sh.azFrom + '° – ' + sh.azTo + '°, ab ' + sh.minElevation + '° Höhe']);

      if (sh.luxSensor)
         rows.push(['Helligkeit', factTitle(sh.luxSensor) + ' ≥ ' + sh.luxMin]);
      if (sh.tempSensor)
         rows.push(['Temperatur', factTitle(sh.tempSensor) + ' ≥ ' + sh.tempMin + ' °C']);

      rows.push(['Verzögerung', sh.delayOn + ' min / Ende ' + sh.delayOff + ' min']);
      items.push({ 'title': 'Beschattung', 'rows': rows });
   }

   if (fact.ruleSource)
      return (fact.settings && Array.isArray(fact.settings.rules) ? fact.settings.rules : []).map(r => lightRuleItem(r));

   for (const k in valueFacts) {
      let f = valueFacts[k];

      if (!f.ruleSource || !f.settings || !Array.isArray(f.settings.rules))
         continue;

      for (const r of f.settings.rules)
         if (Array.isArray(r.targets) && r.targets.includes(key))
            items.push(lightRuleItem(r, factTitle(k)));
   }

   return items;
}

function timeRefText(ref, offset) {       // 'Sonnenuntergang -30 (17:12)', '06:30'
   if (!ref)
      return '–';

   offset = parseInt(offset) || 0;
   let offsetText = offset ? ' ' + (offset > 0 ? '+' : '') + offset : '';

   if (!sunRefs[ref])
      return offset ? ref + offsetText + ' (' + resolveTimeRef(ref, offset) + ')' : ref;

   let resolved = resolveTimeRef(ref, offset);
   return sunRefs[ref] + offsetText + (resolved ? ' (' + resolved + ')' : '');
}

function prettyDuration(seconds, short = true)
{
   if (typeof seconds !== 'number' || isNaN(seconds) || seconds <= 0)
      return 'jetzt';

   const intervals = [
      { label: 'Woche', labels: 'Wochen', secs: 604800 },
      { label: 'Tag', labels: 'Tage', secs: 86400 },
      { label: 'Stunde', labels: 'Stunden', secs: 3600 },
      { label: 'Minute', labels: 'Minuten', secs: 60 },
      { label: 'Sekunde', labels: 'Sekunden', secs: 1 }
   ];

   const result = [];
   let remainingSeconds = seconds;

   for (const interval of intervals) {
      if (short && interval.secs === 1 && seconds >= 600)
         break;

      const value = Math.floor(remainingSeconds / interval.secs);
      if (value > 0) {
         result.push(`${value} ${short ? '' : ' '}${value === 1 ? interval.label : interval.labels}`);
         remainingSeconds %= interval.secs;
      }
   }

   if (short && result.length > 1)
      return result.slice(0, 2).join(' '); // Zeigt maximal die zwei größten Einheiten

   return result.join(', ');
}

function setActualDashboard(dashboard, index)
{
   actDashboard = dashboard;
   actDashboardIndex = index;

   localStorage.setItem(storagePrefix + 'actDashboard', actDashboard);
   localStorage.setItem(storagePrefix + 'actDashboardIndex', actDashboardIndex);
}

var infoDialog = null;

async function showInfoDialog(object)
{
   let message = object.message;
   let titleMsg = '';
   let msDuration = 2000;

   if (object.status == 0)
      msDuration = 4000;
   else if (object.status <= 1)
      msDuration = 10000;
   else if (object.status >= 10)
      msDuration = 5000;

   hideInfoDialog();

   if (object.status == 0) {
      $('#action-state').css('opacity', 0);
      $('#action-state').html(message + ' - success');
      $('#action-state').animate({'opacity': '1'}, 300);
   }

   if (object.status == 0) {
      titleMsg = '<a style="color:darkgreen;">Success</a>';
   }
   else if (object.status == -1) {
      titleMsg = "Error";
      titleMsg = '<a style="color:var(--red1);">Error</a>';
   }
   else if (object.status < -1) {
      titleMsg = '<a style="color:var(--red1);">Error (' + object.status + ')</a>';
   }
   else if (object.status == 1) {
      let array = message.split("#:#");
      titleMsg = array[0];
   }
   else if (object.status >= 10) {
      titleMsg = '<a style="color:yellow;">Note</a>';
   }

   let now = new Date();
   titleMsg = now.toDatetimeLocal() + '  ' + titleMsg;

   if ($('#infoBox').html() == '')
      $('#infoBox').append($('<div></div>')
                           .attr('id', 'infoBoxFirstElement')
                           .addClass('rounded-border')
                           .append($('<span></span>')
                                   .css('width', '-webkit-fill-available')
                                   .css('width', '-moz-available')
                                   .append($('<button></button>')
                                           .addClass('rounded-border tool-button-svg-smal')
                                           .html('<svg><use xlink:href="#close"></use></svg>')
                                           .click(function(event) { $('#infoBox').html(''); mainNavUpdateBell(); }))
                                   .append($('<span></span>')
                                           .html('Clear messages'))));

   let newDiv = $('<div></div>')
       .addClass('rounded-border')
       .css('background-color', 'rgb(173 169 87)')
       .append($('<span></span>')
               .css('width', '-webkit-fill-available')
               .css('width', '-moz-available')
               .append($('<button></button>')
                       .addClass('rounded-border tool-button-svg-smal')
                       .html('<svg><use xlink:href="#close"></use></svg>')
                       .click(function(event) { $(this).closest('div').remove(); mainNavUpdateBell(); }))
               .append($('<span></span>')
                       .css('font-weight', 'bold')
                       .html(titleMsg))
               .append($('<br></br>')
                       .addClass(titleMsg == '' ? 'hidden' : ''))
               .append($('<div></div>')
                       .css('white-space', 'pre')
                       .css('padding-left', '20px')
                       .text(message)));

   newDiv.insertAfter('#infoBoxFirstElement');
   newDiv.animate({backgroundColor: 'transparent'}, 2000);

   if (!$('#infoBox').hasClass('infoBox-active'))
      mainNavMessage(object.status);
   else
      mainNavUpdateBell();                // the bell now has messages (small displays)

   if (object.status != 0) {
      viewInfoDialog();
      $("#infoBox").scrollTop(0);
   }

   infoDialogTimer = setTimeout(function() {
      hideInfoDialog();
   }, msDuration);
}

function toggleInfoDialog()
{
   if (infoDialogTimer) {
      clearTimeout(infoDialogTimer);
      infoDialogTimer = null;
   }

   if ($("#infoBox").hasClass('infoBox-active'))
      hideInfoDialog();
   else
      viewInfoDialog();
}

function viewInfoDialog()
{
   $("#infoBox").css('top', $("#content").position().top);
   $('#infoBox').addClass('infoBox-active');
   $("#content").click(function() { hideInfoDialog(); });
   $("#toggleMsgBtn").addClass('mainNavBellOpen');
   mainNavUnread = { count: 0, error: false };          // read
   mainNavUpdateBell();
}

function hideInfoDialog()
{
   $("#content").off("click");

   if (infoDialogTimer) {
      clearTimeout(infoDialogTimer);
   infoDialogTimer = null;
   }

   $('#infoBox').removeClass('infoBox-active');
   $('#toggleMsgBtn').removeClass('mainNavBellOpen');
   $('#action-state').animate({'opacity': '0'}, 1000);
}

var progressDialog = null;

//***************************************************************************
// Scroll position of a page (charts, list)
//   #container is shared by all pages: without its own position a page takes the one of the
//   previous page (e.g. a scrolled dashboard), and a rebuild of its content (shorter for a
//   moment) clamps it. pageScrollTrack() when the page is built (selector: an element only
//   this page has), pageScrollHold() before a rebuild, pageScrollRestore() after it
//***************************************************************************

var pageScrollTops = {};                // { page: top }
var pageScrollRestoreUntil = 0;

function pageScrollTrack(page, selector)
{
   $('#container').off('scroll.page').on('scroll.page', function() {
      if (Date.now() >= pageScrollRestoreUntil && currentPage == page && $(selector).length)
         pageScrollTops[page] = $(this).scrollTop();
   });
}

function pageScrollHold()
{
   pageScrollRestoreUntil = Date.now() + 500;      // no scroll events of the rebuild / clamping
}

function pageScrollRestore(page)
{
   let restore = function() {
      if (currentPage == page)
         $('#container').scrollTop(pageScrollTops[page] || 0);
   };

   pageScrollHold();
   restore();
   requestAnimationFrame(restore);                 // the content may size itself after the first layout
   setTimeout(restore, 300);
}

async function hideProgressDialog()
{
   if (progressDialog != null) {
      // console.log("hide progress");
      progressDialog.dialog('destroy').remove();
      progressDialog = null;
   }
}

async function showProgressDialog(msDuration = 300000)   // closes itself after msDuration (default 5 minutes)
{
   while (progressDialog)
      await sleep(100);

   let form = document.createElement("div");
   form.style.overflow = "hidden";
   let div = document.createElement("div");
   form.appendChild(div);
   div.className = "progress";

   // console.log("show progress");

   $(form).dialog({
      dialogClass: "no-titlebar rounded-border",
      width: "auto",                // as wide as the spinner plus the content margin (a fixed 125px cut the spinner)
      title: "",
      modal: true,
      resizable: false,
      closeOnEscape: true,
      minHeight: "0px",
      hide: "fade",
      open: function() {
         let dlg = $(this);
         progressDialog = dlg;
         setTimeout(function() {
            if (progressDialog === dlg)      // only this one, not a later dialog (the old timer closed the bulk edit's dialog)
               dlg.dialog('close');
         }, msDuration);
      },
      close: function() {
         if (progressDialog && progressDialog[0] === this)    // a later dialog stays registered
            progressDialog = null;

         $(this).dialog('destroy').remove();
      }
   });
}

function dispatchMessage(message)
{
   let jMessage = JSON.parse(message);
   let event = jMessage.event;

   // if (event != "chartdata" && event != "ping")
   //    console.log("got event: " + event);

   lastPingAt = new Date().getTime();

   if (event == "result") {
      hideProgressDialog();
      showInfoDialog(jMessage.object);
   }
   else if (event == "ping") {
      // console.log("Got ping");
   }
   else if (event == "init") {
      // console.log("init " + JSON.stringify(jMessage.object, undefined, 4));
      allSensors = jMessage.object;
      if (currentPage == 'dashboard')
         initDashboard();
      else if (currentPage == 'schema' || (currentPage == 'p4menu' && p4Tab == 'schema'))
         updateSchema();
      else if (currentPage == 'list')
         initList();
   }
   else if (event == "update" || event == "all") {
      // console.log("update " + JSON.stringify(jMessage.object, undefined, 4));
      if (event == "all") {
         allSensors = jMessage.object;
      }
      else {
         for (let key in jMessage.object)
            allSensors[key] = jMessage.object[key];
      }
      if (currentPage == 'dashboard')
         updateDashboard(jMessage.object, event == "all");
      else if (currentPage == 'schema' || (currentPage == 'p4menu' && p4Tab == 'schema'))
         updateSchema();
      else if (currentPage == 'list')
         updateList();
      else if (currentPage == 'htmlwidgets')
         htmlWidgetPreview();
      else if (currentPage == 'zigbee')
         zigbeeUpdateValues();
      else if (currentPage == 'sensorsetup')
         updateSensorSetupValue();
      else if (currentPage == 'gpslive')
         gpsSensorUpdate(jMessage.object, event == "all");

      mainNavUpdateP4();
   }
   else if (event == "p4schema") {
      p4SchemaReceived(jMessage.object);
   }
   else if (event == "schema") {
      schemaSet = '';
      initSchema(jMessage.object);
      // console.log("schema " + JSON.stringify(jMessage.object, undefined, 4));
   }
   else if (event == "chartbookmarks") {
      chartBookmarks = jMessage.object;
      updateChartBookmarks();
   }
   else if (event == "commands") {
      commands = jMessage.object;
      // console.log("commands " + JSON.stringify(commands, undefined, 4));
   }
   else if (event == "environment") {
      environment = jMessage.object;
   }
   else if (event == "config") {
      config = jMessage.object;
      applyTheme(config.style);
      // console.log("config " + JSON.stringify(config, undefined, 4));
      if (config.background != '') {
         $(document.body).css('background', 'transparent url(' + config.background + ') no-repeat 50% 0 fixed');
         $(document.body).css('background-size', 'cover');
      }
      changeFavicon(config.instanceIcon);
      prepareMenu();
      if (currentPage == 'setup')
         initConfig();
      else if (currentPage == 'dashboard' && dashboards[actDashboard] != null)
         initDashboard();                       // e.g. 'bigDashSymbols' changed
   }
   else if (event == "configdetails" && currentPage == 'setup') {
      initConfig(jMessage.object)
   }
   else if (event == "userdetails" && currentPage == 'userdetails') {
      initUserConfig(jMessage.object);
   }
   else if (event == "daemonstate") {
      daemonState = jMessage.object;
      let now = new Date();
      daemonState.timeOffset = Math.round(now/1000 - daemonState.systime);
      // console.log("timeOffset", daemonState.timeOffset, "s");
      updateFooter();
      mainNavUpdateSetup();
   }
   else if (event == "widgettypes") {
      widgetTypes = jMessage.object;
   }
   else if (event == "syslogs") {
      syslogs = jMessage.object;
   }
   else if (event == "syslog") {
      showSyslog(jMessage.object);
   }
   else if (event == "gpio-data") {
      initGpioHeader(jMessage.object);
   }
   else if (event == "database") {
      showDatabaseStatistic(jMessage.object);
      hideProgressDialog();
   }
   else if (event == "wifis") {
      pingTimeoutMs = 4000;
      wifis = jMessage.object;
      showWifiList();
      hideProgressDialog();
   }
   else if (event == "shortcuts") {
      shortcutList = jMessage.object.entries;
      $(document).trigger('shortcutlist');
   }
   else if (event == "token") {
      let wasLoginRequest = loginRequested;
      loginRequested = false;

      localStorage.setItem(storagePrefix + 'Token', jMessage.object.value);
      localStorage.setItem(storagePrefix + 'User', jMessage.object.user);
      localStorage.setItem(storagePrefix + 'Rights', jMessage.object.rights);

      if (jMessage.object.state == "confirm") {
         localStorage.setItem(storagePrefix + 'startPage', 'dashboard');   // after a login always start at the dashboard
         window.location.replace("index.html");
      }
      else {
         startPage = null;          // the following 'ready' must not switch away from the login page
         currentPage = 'login';
         initLogin();
         if (wasLoginRequest)
            showLoginError(jMessage.object.user);
      }
   }
   else if (event == "dashboards") {
      dashboards = jMessage.object;
      // console.log("dashboards " + JSON.stringify(dashboards, undefined, 4));
   }

   else if (event == "valuetypes") {
      valueTypes = jMessage.object;
      // console.log("valueTypes " + JSON.stringify(valueTypes, undefined, 4));
   }

   else if (event == "homematic") {
      homeMatic = jMessage.object;

      if (currentPage == "homematic")
         initHomeMatic();
   }
   else if (event == "htmlwidgets") {
      htmlWidgetsReceived(jMessage.object);
   }
   else if (event == "p4menu") {
      p4MenuReceived(jMessage.object);
   }
   else if (event == "p4raw") {
      p4RawReceived(jMessage.object);
   }
   else if (event == "p4errors") {
      p4ErrorsReceived(jMessage.object);
   }
   else if (event == "p4pellets") {
      p4PelletsReceived(jMessage.object);
   }
   else if (event == "mqttconverters") {
      mqttConvReceived(jMessage.object);
   }
   else if (event == "zigbee") {
      zigbeeReceived(jMessage.object);
   }
   else if (event == "dnsmasq") {
      dnsmasqReceived(jMessage.object);
   }
   else if (event == "mqttconvtest") {
      mqttConvTestResult(jMessage.object);
   }
   else if (event == "hasppages") {
      haspPages = jMessage.object;

      if (currentPage == "hasp")
         initHaspSetup();
   }
   else if (event == "haspstatus") {           // memory and messages of the panel (no rebuild of the page)
      haspPages.memory = jMessage.object.memory;
      haspPages.log = jMessage.object.log;
      haspPages.online = jMessage.object.online;       // alive (LWT), missing = not known yet
      haspPages.onlineChangedAt = jMessage.object.onlineChangedAt;
      haspPages.idle = jMessage.object.idle;

      if (currentPage == "hasp")
         haspRenderStatus();
   }
   else if (event == "valuefacts") {
      let hadGps = gpsAvailable();
      valueFacts = jMessage.object;
      // console.log("valueFacts " + JSON.stringify(valueFacts, undefined, 4));

      if (hadGps != gpsAvailable())     // the 'Map' tab depends on the GPS sensor
         prepareMenu();

      if (currentPage == "sensorsetup") {
         // the page is built again (e.g. after deleting a sensor), keep the position in the list

         let scrollTop = $('#container').scrollTop();
         initSensorSetup();
         $('#container').scrollTop(scrollTop);
      }
   }
   else if (event == "images") {
      images = jMessage.object;
      if (currentPage == 'images')
         initImages();
      // console.log("images " + JSON.stringify(images, undefined, 4));
   }
   else if (event == "gpslive") {
      processLiveGpsMessage(jMessage.object);
   }
   else if (event == "gpstours") {
      processGpsTours(jMessage.object);
   }
   else if (event == "gpstourpoints") {
      processGpsTourPoints(jMessage.object);
   }
   else if (event == "gpstourpoint") {
      processGpsTourPoint(jMessage.object);
   }
   else if (event == "gpstourevents") {
      processGpsTourEvents(jMessage.object);
   }
   else if (event == "gpstrips") {
      processGpsTrips(jMessage.object);
   }
   else if (event == "gpstrip") {
      processGpsTrip(jMessage.object);
   }
   else if (event == "gpsfuellist") {
      processGpsFuelList(jMessage.object);
   }
   else if (event == "gpstourstopinfo") {
      gpsStopDialog(jMessage.object);
   }
   else if (event == "activities") {
      processActivities(jMessage.object);
   }
   else if (event == "activitytypes") {
      processActivityTypes(jMessage.object);
   }
   else if (event == "activitydetails") {
      showActivityDetails(jMessage.object);
   }
   else if (event == "activitytrack") {
      showActivityTrack(jMessage.object);
   }
   else if (event == "sensorjson") {
      showSensorJson(jMessage.object);
   }
   else if (event == "nextactions") {
      showNextActions(jMessage.object);
   }
   else if (event == "chartdata") {
      hideProgressDialog();
      let id = jMessage.object.id;

      if (currentPage == 'chart' && id == "chart") {                     // the charts page (a late answer of a dashboard widget has no 'sensors')
         drawCharts(jMessage.object);
      }
      else if (currentPage == 'chart' && id == "chartab") {             // A/B comparison and trigger search of the charts page
         abHandleData(jMessage.object);
      }
      else if (currentPage == 'dashboard' && id == "chartwidget") {      // the dashboard widget
         drawChartWidget(jMessage.object);
      }
      else if (currentPage == 'dashboard' && id == "chartwidgetbar") {   // the dashboard bar chart widget
         drawBarChartWidget(jMessage.object);
      }
      else if (currentPage == 'dashboard' && id == "chartdialog") {      // the dashboard chart dialog
         drawChartDialog(jMessage.object);
      }
   }
   else if (event == "groups") {
      initGroupSetup(jMessage.object);
   }
   else if (event == "system-services") {
      // console.log("systemServices", jMessage.object);
      hideProgressDialog();
      systemServices = jMessage.object;
      showSystemServicesList();
   }
   else if (event == "system-default") {
      hideProgressDialog();
      showSystemDefaultEditor(jMessage.object);
   }
   else if (event == "grouplist") {
      grouplist = jMessage.object;
   }
   else if (event == "alerts") {
      initAlerts(jMessage.object);
   }
   else if (event == "lmcdata") {
      lmcData = jMessage.object;
      if (currentPage == 'lmc')
         updateLmc();
   }
   else if (event == "lmcmenu") {
      lmcMenu(jMessage.object);
   }
   else if (event == "s3200-state") {
      s3200State = jMessage.object;
   }
   /* else if (event == "errors") {
      initErrors(jMessage.object);
   }
   else if (event == "menu") {
      initMenu(jMessage.object);
      hideProgressDialog();
   }
   else if (event == "pareditrequest") {
      editMenuParameter(jMessage.object);
   }
   else if (event == "pellets") {
      hideProgressDialog();
      initPellets(jMessage.object);
   } */
   else if (event == "ready") {
      if (startPage) {
         mainMenuSel(startPage);
         startPage = null;
      }
   }
   else if (event == "luacheckresult") {
      showLuaCheckResult(jMessage.object);
   }

   // console.log("event: " + event + " dispatched");
}

function storeSetupPage(page, action)
{
   if (setupPages.indexOf(page) < 0)
      return;

   lastSetupPage = page;
   lastSetupAction = action;

   localStorage.setItem(storagePrefix + 'lastSetupPage', lastSetupPage);

   if (lastSetupAction)
      localStorage.setItem(storagePrefix + 'lastSetupAction', lastSetupAction);
   else
      localStorage.removeItem(storagePrefix + 'lastSetupAction');
}

// open the README viewer at the given target: '<file>#<anchor>' (e.g. 'doc/gps.md#gps-tours'), '<file>' or an anchor of README.md

function showHelp(anchor)
{
   mainMenuSel('readme', anchor, false);
}

// the setup menu at its position before it was built again, the active button visible
//   (the selection of a button scrolled off to the left jumped back to the start)

function restoreSetupMenuScroll()
{
   let strip = document.getElementById('setupMenu');

   if (!strip)
      return;

   if (setupMenuScroll != null)
      strip.scrollLeft = setupMenuScroll;

   let active = strip.querySelector('button.active');

   if (active) {
      let a = active.getBoundingClientRect();
      let r = strip.getBoundingClientRect();
      let arrow = 30;                                          // room for the arrows of the strip

      if (a.left < r.left + arrow)
         strip.scrollLeft -= r.left + arrow - a.left;
      else if (a.right > r.right - arrow)
         strip.scrollLeft += a.right - (r.right - arrow);
   }

   updateScrollStrip(strip);
}

// a tab of the setup menu: icon and title (on small displays the inactive ones show the icon only), styles in setupnav.css

function addSetupMenuButton(title, page, action = null, icon = null)
{
   $("#setupMenu")
      .append($('<button></button>')
              .attr('type', 'button')
              .attr('title', title)
              .addClass('setupNavTab' + (page == currentPage && action == lastSetupAction ? ' active' : ''))
              .append(icon ? $('<span></span>').addClass('setupNavIcon mdi ' + icon) : null)
              .append($('<span></span>').addClass('setupNavText').text(title))
              .click(function() {
                 mainMenuSel(page, action, false);    // explizite Auswahl -> kein Recover
              }));
}

// a separator between the groups of the setup menu (not as first element, not twice)

function addSetupMenuSeparator()
{
   let last = $("#setupMenu").children().last();

   if (last.length && !last.hasClass('setupNavSep'))
      $("#setupMenu").append($('<span></span>').addClass('setupNavSep'));
}

// the page 'Map' is only offered with a GPS receiver (sensor GPS:0x0a 'Coordinate')

function gpsAvailable()
{
   return valueFacts != null && valueFacts['GPS:0x0a'] != null;
}

// a tab of the main menu: icon and title (small displays: the inactive ones show the icon only), styles in mainnav.css;
//   'tabButton' stays for the states of other modules (e.g. tabRecording of gps.js)

// the tab of the main menu for the current page - all setup pages belong to 'Setup'

function mainTabPage()
{
   return setupPages.includes(currentPage) ? 'setup' : currentPage;
}

function addMainMenuButton(title, page, condition = true, icon = null)
{
   if (!condition)
      return;

   $("#mainTabs")
      .append($('<button></button>')
              .attr('id', 'mainmenu_' + page)
              .attr('title', title)
              .addClass('rounded-border tabButton mainNavTab ' + (page == mainTabPage() ? 'active' : ''))
              .append(icon ? $('<span></span>').addClass('mainNavIcon mdi ' + icon) : null)
              .append($('<span></span>').addClass('mainNavText').text(title))
              .click(function() { mainMenuSel(page); }));
}

//***************************************************************************
// Main menu - live states
//   the connection to the daemon (dot), the clock, the unread messages (bell),
//   the state of the S 3200 (tab) and things in the setup which need attention (tab)
//***************************************************************************

var mainNavConn = 'connecting';         // online | connecting | offline
var mainNavConnTimer = null;
var mainNavUnread = { count: 0, error: false };
var mainNavClockTimer = null;

function mainNavSetConn(state)
{
   if (mainNavConnTimer) {
      clearTimeout(mainNavConnTimer);
      mainNavConnTimer = null;
   }

   mainNavConn = state;

   if (state == 'connecting')            // the client reconnects every second, offline if it takes longer
      mainNavConnTimer = setTimeout(function() { mainNavSetConn('offline'); }, 10000);

   let titles = { online: 'Verbunden mit homectld', connecting: 'Verbindung wird aufgebaut ...', offline: 'Keine Verbindung zu homectld' };

   $('#mainNavConn').removeClass('online connecting offline').addClass(state).attr('title', titles[state]);
   $('#socketState').removeClass('online connecting offline').addClass(state).attr('title', titles[state]);
}

function mainNavUpdateClock()
{
   let now = new Date();
   $('#mainNavClock').text(now.toLocaleTimeString(dateLocale, { hour: '2-digit', minute: '2-digit' }));
}

function mainNavMessage(status)
{
   if (status != 0) {                     // success messages aren't counted (but shown by the bell on small displays)
      mainNavUnread.count++;
      mainNavUnread.error = mainNavUnread.error || status < 0;
   }

   mainNavUpdateBell();
}

function mainNavUpdateBell()
{
   let badge = $('#mainNavBadge');

   badge.text(mainNavUnread.count > 99 ? '99+' : mainNavUnread.count)
      .toggleClass('hidden', !mainNavUnread.count)
      .toggleClass('mainNavBadgeError', mainNavUnread.error);

   let haveMessages = $('#infoBox > div').not('#infoBoxFirstElement').length > 0;

   $('#toggleMsgBtn').toggleClass('mainNavBellUnread', !!mainNavUnread.count)     // orange, red on errors (mainnav.css)
      .toggleClass('mainNavBellError', !!mainNavUnread.count && mainNavUnread.error)
      .toggleClass('mainNavBellEmpty', !haveMessages);                            // small displays: hidden without messages
   $('#toggleMsgBtn .mdi').toggleClass('mdi-bell-outline', !mainNavUnread.count).toggleClass('mdi-bell-ring', !!mainNavUnread.count);
}

// the tab of the S 3200: fire while heating, red on a fault (the state of P4UD:0x01, see p4mqttd stateImage)

function mainNavUpdateP4()
{
   let tab = $('#mainmenu_p4menu');

   if (!tab.length)
      return;

   let sensor = allSensors ? allSensors['P4UD:0x01'] : null;
   let state = sensor && sensor.value != null ? parseInt(sensor.value) : null;
   let fire = [2, 3, 4, 8, 9, 60, 61, 71, 72].includes(state);

   tab.toggleClass('mainNavFire', fire)
      .toggleClass('mainNavFault', state === 0)
      .attr('title', (config.p4PageTitle || 'S3200') + (sensor && sensor.text ? ': ' + sensor.text : ''));
}

// the tab 'Setup': a dot if something needs attention (daemonstate.attention)

function mainNavUpdateSetup()
{
   let items = daemonState && daemonState.attention ? daemonState.attention : [];
   let tab = $('#mainmenu_setup');

   tab.toggleClass('mainNavAttention', items.length > 0)
      .attr('title', items.length ? 'Setup - ' + items.map(function(i) { return i.text; }).join(', ') : 'Setup');
}

function mainNavApplyStates()
{
   mainNavSetConn(mainNavConn);
   mainNavUpdateClock();
   mainNavUpdateBell();
   mainNavUpdateP4();
   mainNavUpdateSetup();

   if (!mainNavClockTimer)
      mainNavClockTimer = setInterval(mainNavUpdateClock, 15000);
}

function prepareMenu()
{
   if (kioskMode == 1 || kioskMode == 4) {
      $('#menu').css('height', '0px');
      $('#menu').css('padding', '0px');
      $('#dashboardMenu').css('margin', '2px');
      return ;
   }

   document.title = config.instanceName;
   console.log("---- prepareMenu: " + currentPage);

   // the tabs are a horizontally scrollable strip (swipe on phones), burger and
   // message toggle stay at the right end of the same line

   $("#navMenu").empty()
      .append($('<div></div>')
              .attr('id', 'mainMenu')
              .addClass('mainMenu mainNav')
              .append($('<div></div>')
                      .attr('id', 'mainTabs')
                      .addClass('mainTabs')));

   addMainMenuButton('Dash', 'dashboard', true, 'mdi-view-dashboard-outline');
   addMainMenuButton('List', 'list', config.showList == '1', 'mdi-format-list-bulleted');
   addMainMenuButton('Map', 'gpslive', gpsAvailable(), 'mdi-map-marker-radius-outline');
   addMainMenuButton('Garmin', 'activities', config.garminAvailable == '1', 'mdi-run');

   if (gpsAvailable()) {              // the recording state colors the 'Map' tab
      if (gpsTours)
         gpsUpdateTabState();
      else
         socket.send({ "event" : "gpstour", "object" : { "action" : "list" } });
   }

   addMainMenuButton('Schema', 'schema', config.schema, 'mdi-sitemap-outline');
   addMainMenuButton('Music', 'lmc', config.lmcHost != '', 'mdi-music');
   addMainMenuButton('VDR', 'vdr', config.vdr != '', 'mdi-television-classic');
   addMainMenuButton('Charts', 'chart', true, 'mdi-chart-line');

   addMainMenuButton(config.p4PageTitle || 'S3200', 'p4menu', config.p4Enabled == '1', 'mdi-fire');     // the service menu of the S 3200 (p4/menu.js)
   addMainMenuButton('Setup', 'setup', localStorage.getItem(storagePrefix + 'Rights') & 0x08 || localStorage.getItem(storagePrefix + 'Rights') & 0x10, 'mdi-cog');

   // burger menu

   $("#mainMenu")
      .append($('<div></div>')
              .addClass('mainMenuTools mainNavTools')
              .append($('<span></span>')
                      .attr('id', 'mainNavConn')
                      .addClass('mainNavConn'))
              .append($('<span></span>')
                      .attr('id', 'mainNavClock')
                      .addClass('mainNavClock'))
              .append($('<button></button>')
                      .attr('id', 'toggleMsgBtn')
                      .attr('type', 'button')
                      .addClass('mainNavBell')
                      .attr('title', 'Meldungen')
                      .append($('<span></span>').addClass('mdi mdi-bell-outline'))
                      .append($('<span></span>').attr('id', 'mainNavBadge').addClass('mainNavBadge hidden'))
                      .click(function() { toggleInfoDialog(); } ))
              .append($('<button></button>')
                      .attr('id', 'burgerMenu')
                      .addClass('rounded-border button1 burgerMenu')
                      .click(function() { openMenuBurger(); } )
                      .append($('<div></div>'))
                      .append($('<div></div>'))
                      .append($('<div></div>'))));

   // scroll arrows, scroll the active tab into view (matters on phones only)

   initScrollStrip('mainTabs');
   mainNavApplyStates();

   let active = document.getElementById('mainmenu_' + mainTabPage());

   if (active && active.scrollIntoView)
      active.scrollIntoView({ inline: 'nearest', block: 'nearest' });

   // the sub menus (setup, S 3200 tabs, edit mode of the schema) are gone with the empty() above,
   //  build them again, e.g. the config is pushed again after each 'storeconfig'

   prepareSetupMenu();
}

// height of the container (viewport - menu - footer) and its resize handler,
//  each page has to set it - else the one of the previous page stays until a resize

function setupContainerHeight(offset = 10)
{
   let resize = function() {
      $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('footer') - sab - offset);
   };

   resize();
   window.onresize = resize;
}

// the scroll position of the setup menu, it's built again for each page (prepareSetupMenu)

var setupMenuScroll = null;

function prepareSetupMenu()
{
   // sub menu for setup

   if ($('#setupMenu').length)
      setupMenuScroll = $('#setupMenu')[0].scrollLeft;

   $('#confirmDiv').remove();
   $('#setupMenu').remove();
   $('#p4SubMenu').remove();
   $('#schemaEditMenu').remove();

   if (currentPage == 'p4menu' && typeof p4PrepareSubMenu == 'function')
      p4PrepareSubMenu();                 // the tabs of the page of the S 3200 (p4/page.js)

   if (schemaEditActive && typeof schemaEditMenu == 'function')
      schemaEditMenu();                   // still in the edit mode of the schema, e.g. the config came again after 'storeconfig'

   if (setupPages.includes(currentPage)) {
      if (localStorage.getItem(storagePrefix + 'Rights') & 0x08 || localStorage.getItem(storagePrefix + 'Rights') & 0x10) {

         $("#navMenu").append($('<div></div>')
                              .attr('id', 'setupMenu')
                              .addClass('setupMenu setupNav'));

         // Einrichtung

         addSetupMenuButton('Konfiguration', 'setup', null, 'mdi-cog-outline');
         addSetupMenuButton('Sensor Setup', 'sensorsetup', null, 'mdi-thermometer-lines');
         addSetupMenuButton('User', 'userdetails', null, 'mdi-account-group-outline');
         addSetupMenuButton('Alerts', 'alerts', null, 'mdi-bell-ring-outline');
         addSetupMenuButton('Images', 'images', null, 'mdi-image-multiple-outline');

         // Integration

         addSetupMenuSeparator();

         if (config.haspAvailable == '1')         // make switch HASP (Make.user)
            addSetupMenuButton('HASP Panel', 'hasp', null, 'mdi-tablet-dashboard');

         if (localStorage.getItem(storagePrefix + 'Rights') & 0x10) {
            addSetupMenuButton('HTML Widgets', 'htmlwidgets', null, 'mdi-code-tags');
            addSetupMenuButton('MQTT Konverter', 'mqttconverters', null, 'mdi-swap-horizontal');

            if (config.deconzAvailable == '1' && !isEmpty(config.deconzHttpUrl))   // make switch DECONZ (Make.user)
               addSetupMenuButton('Zigbee', 'zigbee', null, 'mdi-zigbee');
         }

         if (config.homeMaticBridge == 'hmmqtt')
            addSetupMenuButton('HomeMatic', 'homematic', null, 'mdi-home-automation');
         // addSetupMenuButton('Baugruppen', 'groups');

         // System

         addSetupMenuSeparator();
         addSetupMenuButton('Syslog', 'syslog', null, 'mdi-text-box-search-outline');
         addSetupMenuButton('Database', 'system', 'database', 'mdi-database');
         addSetupMenuButton('Commands', 'commands', null, 'mdi-console-line');
         addSetupMenuButton('Wifi', 'system', 'wifis', 'mdi-wifi');

         if (config.dnsmasqAvailable == '1' && localStorage.getItem(storagePrefix + 'Rights') & 0x10)
            addSetupMenuButton('dnsmasq', 'dnsmasq', null, 'mdi-ip-network-outline');

         addSetupMenuButton('System Services', 'system', 'system-services', 'mdi-cogs');
         addSetupMenuButton('README', 'readme', null, 'mdi-book-open-variant');

         initScrollStrip('setupMenu');
         restoreSetupMenuScroll();
      }
   }

   applyControlContainerState();
}

function updateFooter()
{
   $("#version").html(daemonState.version);
}

function openMenuBurger()
{
   let haveToken = localStorage.getItem(storagePrefix + 'Token') && localStorage.getItem(storagePrefix + 'Token') != "";
   let form = '<div id="burgerPopup" style="padding:0px;">';

   if (haveToken)
      form += '<button style="width:120px;margin:2px;" class="rounded-border button1" onclick="mainMenuSel(\'user\')">[' + localStorage.getItem(storagePrefix + 'User') + ']</button>';
   else
      form += '<button style="width:120px;margin:2px;" class="rounded-border button1" onclick="mainMenuSel(\'login\')">Login</button>';

   if (currentPage == 'dashboard' && localStorage.getItem(storagePrefix + 'Rights') & 0x10)
      form += '  <br/><div><button style="width:120px;margin:2px;color" class="rounded-border button1 mdi mdi-lead-pencil" onclick=" setupDashboard()">' + (setupMode ? ' Stop Setup' : ' Setup Dashboard') + '</button></div>';

   if (currentPage == 'dashboard' && localStorage.getItem(storagePrefix + 'Rights') & 0x10) {
      form += '  <div><button style="width:120px;margin:2px;" class="rounded-border button1 mdi mdi-export" title="Dashboards als JSON Datei exportieren" onclick="$(\'#burgerPopup\').dialog(\'close\'); dashboardExportSelect()"> Export</button></div>';
      form += '  <div><button style="width:120px;margin:2px;" class="rounded-border button1 mdi mdi-import" title="Dashboards aus einer JSON Datei (Export) importieren" onclick="$(\'#burgerPopup\').dialog(\'close\'); dashboardImportSelect()"> Import</button></div>';
   }

   if ((currentPage == 'schema' || (currentPage == 'p4menu' && p4Tab == 'schema')) && (localStorage.getItem(storagePrefix + 'Rights') & 0x08 || localStorage.getItem(storagePrefix + 'Rights') & 0x10))
      form += '  <br/><div><button style="width:120px;margin:2px;color" class="rounded-border button1 mdi mdi-lead-pencil" onclick=" setupSchema()">' + (schemaEditActive ? ' Stop Setup' : ' Setup Schema') + '</button></div>';

   form += '</div>';

   $(form).dialog({
      position: { my: "right top", at: "right bottom", of: document.getElementById("burgerMenu") },
      minHeight: "auto",
      width: "auto",
      dialogClass: "no-titlebar rounded-border",
      modal: true,
      resizable: false,
      closeOnEscape: true,
      hide: "fade",
      open: function(event, ui) {
         $(event.target).parent().css('background-color', 'var(--light1)');
         $('.ui-widget-overlay').bind('click', function()
                                      { $("#burgerPopup").dialog('close'); });
      },
      close: function() {
         $("body").off("click");
         $(this).dialog('destroy').remove();
      }
   });
}

function mainMenuSel(what, action = null, recoverSetupPage = true)
{
   $("#burgerPopup").dialog("close");

   let lastPage = currentPage;

   // beim Wechsel ins Setup (Hauptmenü) bzw. beim Wiederherstellen nach einem
   //   Reload die zuletzt besuchte Setup Seite inkl. deren Action einsetzen

   if (recoverSetupPage && lastSetupPage && setupPages.indexOf(what) > -1 &&
       (what == 'setup' || what == lastSetupPage)) {
      what = lastSetupPage;
      action = lastSetupAction;
   }

   currentPage = what;
   storeSetupPage(currentPage, action);
   stopChartRefresh();             // the chart page starts it again with its data (if the refresh is checked)

   if (currentPage != 'login')     // never come back to the login page after a reload
      localStorage.setItem(storagePrefix + 'startPage', currentPage);
   hideAllContainer();
   schemaEditActive = false;

   prepareSetupMenu();

   console.log("---- switch to " + currentPage);

   if (document.getElementById('mainTabs')) {
      let children = document.getElementById('mainTabs').children;     // the tab buttons

      for (let i = 0; i < children.length; i++)
         children[i].className = children[i].className.replace(" active", "");

      $('#mainmenu_' + mainTabPage()).addClass('active');

      let active = document.getElementById('mainmenu_' + mainTabPage());

      if (active && active.scrollIntoView)
         active.scrollIntoView({ inline: 'nearest', block: 'nearest' });
   }

   // the VDR remote (iframe of osd2web, vdr.js) has its own socket, the one to homectld stays

   if (lastPage == "vdr" && currentPage != "vdr")
      vdrDisconnect();

   socket.send({ "event" : "pagechange", "object" : { "page"  : currentPage }});

   // dispatch

   let event = null;
   let jsonRequest = {};

   if (currentPage == "setup")
      event = "setup";
   else if (currentPage == "sensorsetup") {
      showProgressDialog();
      socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'valuefacts' } });
   }
   else if (currentPage == "commands")
      initCommands();
   else if (currentPage == "user")
      initUser();
   else if (currentPage == "userdetails")
      event = "userdetails";
   else if (currentPage == "images")
      initImages();
   else if (currentPage == "hasp")
      event = "hasppages";
   else if (currentPage == "homematic")
      event = "homematic";
   else if (currentPage == "htmlwidgets")
      initHtmlWidgetsPage();
   else if (currentPage == "mqttconverters") {
      initMqttConvPage();
      event = "mqttconverters";       // the daemon sends the list (event 'mqttconverters')
   }
   else if (currentPage == "zigbee") {
      zigbee = null;                  // 'wird geladen ...' until the daemon sends the devices (event 'zigbee')
      initZigbeePage();
      event = "zigbee";
   }
   else if (currentPage == "dnsmasq") {
      dnsmasq = null;                 // 'wird geladen ...' until the daemon sends the devices (event 'dnsmasq')
      initDnsmasqPage();
      event = "dnsmasq";
   }
   else if (currentPage == "syslog") {
      updateSyslog();
      return;
   }
   else if (currentPage == "system") {
      event = "system";
      showProgressDialog();
      if (action == "wifis")
         pingTimeoutMs = 20000;
   }
   else if (currentPage == "list")
      initList();
   else if (currentPage == "dashboard")
      initDashboard();
   else if (currentPage == "vdr")
      initVdr();
   else if (currentPage == "lmc")
      initLmc();
   else if (currentPage == "readme")
      return initReadme(action);
   if (currentPage == "gpslive") {
      initGpsPage();
      event = "gpslive";
   }
   else if (currentPage == "activities")
      initActivitiesPage();
   else if (currentPage == "chart") {
      event = "chartdata";
      // console.log("config.chartSensors: " + config.chartSensors);
      // console.log("1 config.chartRange " + config.chartRange.replace(',', '.') + " :" + parseFloat(config.chartRange.replace(',', '.')));
      if (!theChartRange) {
         theChartRange = parseFloat(config.chartRange.replace(',', '.'));
         theChartStart = new Date().subHours(theChartRange * 24);
      }
      else if (!theChartStart)
         theChartStart = new Date().subHours(theChartRange * 24);

      prepareChartRequest(jsonRequest, config.chartSensors, theChartStart, theChartRange, "chart");
      currentRequest = jsonRequest;
   }
   else if (currentPage == "groups")
      event = "groups";
   else if (currentPage == "alerts")
      event = "alerts";
   else if (currentPage == "schema")
      event = "schema";
   else if (currentPage == "p4menu")
      initP4Page();
   // else if (currentPage == "menu")
   //    event = "menu";
   // else if (currentPage == "errors")
   //    event = "errors";
   // else if (currentPage == "pellets") {
   //    showProgressDialog();
   //    event = "pellets";
   // }

   if (currentPage != 'vdr' && currentPage != 'sensorsetup') {
      if (!isObjectEmpty(jsonRequest) && event != null)
         socket.send({ 'event' : event, 'object' : jsonRequest });
      else if (event != null && action != null)
         socket.send({ 'event' : event, 'object' : { 'action' : action } });
      else if (event != null)
         socket.send({ 'event' : event, 'object' : { } });

      if (currentPage == 'login')
         initLogin();
   }
}

function setupDashboard()
{
   $("#burgerPopup").dialog("close");
   setupMode = !setupMode;
   initDashboard();
}

function initLogin()
{
   $('#container').removeClass('hidden');

   // a form: enter in one of the fields submits (the button is the default button),
   // and the browser's password manager recognises the fields

   document.getElementById("container").innerHTML =
      '<form id="loginContainer" class="rounded-border inputTableConfig" onsubmit="doLogin(); return false;">' +
      '  <table>' +
      '    <tr>' +
      '      <td>User:</td>' +
      '      <td><input id="user" name="username" class="rounded-border input" type="text" autocomplete="username" value=""></input></td>' +
      '    </tr>' +
      '    <tr>' +
      '      <td>Passwort:</td>' +
      '      <td><input id="password" name="password" class="rounded-border input" type="password" autocomplete="current-password" value=""></input></td>' +
      '    </tr>' +
      '  </table>' +
      '  <button class="rounded-border button1" type="submit">Anmelden</button>' +
      '  <div id="confirm"></div>' +
      '</form>';

   document.getElementById("user").focus();
}

//***************************************************************************
// Login Error
//   keep the user, clear and mark the password, shake the form; the hint
//   disappears as soon as the password is edited again
//***************************************************************************

function showLoginError(user)
{
   let form = document.getElementById("loginContainer");
   let password = document.getElementById("password");

   if (!form || !password)
      return;

   document.getElementById("user").value = user ? user : "";
   password.value = "";
   password.classList.add("loginInvalid");
   password.focus();

   document.getElementById("confirm").innerHTML =
      '<div class="loginError" role="alert">' +
      '  <span class="loginErrorIcon">!</span>' +
      '  <span><b>Anmeldung fehlgeschlagen</b><br>Benutzer oder Passwort falsch</span>' +
      '</div>';

   form.classList.remove("loginShake");
   void form.offsetWidth;             // restart the animation
   form.classList.add("loginShake");

   password.addEventListener("input", function() {
      password.classList.remove("loginInvalid");
      document.getElementById("confirm").innerHTML = "";
   }, { once: true });
}

function showSyslog(log)
{
   showControlContainer();
   $('#container').removeClass('hidden');

   prepareSetupMenu();

   $("#controlContainer")
      .empty()
      .append($('<div></div>')
              .addClass('labelB1')
              .html('System Log'))
      .append($('<select></select>')
              .attr('id', 'selectSyslog')
              .addClass('input rounded-border syslogControl')
              .on('input', function() { updateSyslog(); }))

      .append($('<div></div>')
              .addClass('button-group-spacing'))

      .append($('<div></div>')
              .addClass('labelB1')
              .html('Filter'))
      .append($('<input></input>')
              .attr('id', 'syslogFilter')
              .attr('placeholder', 'expression... (Enter)')
              .attr('type', 'search')
              .addClass('input rounded-border clearableOD syslogControl')
              .val(syslogFilter)
              .on('keydown', function(e) { if (e.key == 'Enter') updateSyslog(); }))

      .append($('<div></div>')
              .addClass('button-group-spacing'))

      .append($('<div></div>')
              .append($('<button></button>')
                      .addClass('rounded-border tool-button')
                      .html('Refresh')
                      .click(function() { updateSyslog(); })));

   for (let i = 0; i < syslogs.length; ++i) {
      $('#selectSyslog').append($('<option></option>')
                                .attr('selected', syslogs[i].name == log.name)
                                .text(syslogs[i].name));
   }

   // the lines (newest first) as text - not as HTML, a line may contain markup; colored by
   //   their level, time and source of the syslog line separated (styles in syslog.css)

   let lines = (log.lines || '').split(/\r\n|\r|\n/).filter(function(l) { return l != '' && l != '...'; });
   let list = $('<div></div>').addClass('syslogLines');
   let counts = { error: 0, warn: 0 };

   for (let line of lines) {
      let level = /\b(fatal|error|fehler|failed|failure|abort)/i.test(line) ? 'error'
          : /\bwarn(ing)?\b/i.test(line) ? 'warn'
          : /\bdebug\b/i.test(line) ? 'debug' : '';

      if (counts[level] != null)
         counts[level]++;

      // 'Nov 13 15:02:19 gate homectld[123]: text' or ISO '2026-11-13T15:02:19.123+01:00 gate homectld[123]: text'

      let m = line.match(/^(\w{3} +\d+ [\d:]{8}|\d{4}-\d\d-\d\dT[\d:.]+(?:[+-][\d:]+|Z)?) +(\S+) +([^:]+?):\s?(.*)$/);
      let row = $('<div></div>').addClass('syslogLine').toggleClass('syslog-' + level, level != '');

      if (m) {
         let time = m[1].replace(/^(\d{4}-\d\d-\d\d)T([\d:]{8}).*$/, '$1 $2');
         row.append($('<span></span>').addClass('syslogTime').text(time))
            .append($('<span></span>').addClass('syslogSource').attr('title', m[2]).text(m[3]))
            .append($('<span></span>').addClass('syslogText').text(m[4]));
      }
      else
         row.append($('<span></span>').addClass('syslogText').text(line));

      list.append(row);
   }

   let head = $('<div></div>').addClass('syslogHead')
       .append($('<span></span>').addClass('mdi mdi-text-box-search-outline'))
       .append($('<span></span>').text(log.name || 'Syslog'))
       .append($('<span></span>').addClass('syslogCount').text(lines.length + ' Zeilen, neueste zuerst'));

   if (counts.error)
      head.append($('<span></span>').addClass('syslogBadge syslog-error').text(counts.error + ' Fehler'));
   if (counts.warn)
      head.append($('<span></span>').addClass('syslogBadge syslog-warn').text(counts.warn + ' Warnungen'));
   if (syslogFilter)
      head.append($('<span></span>').addClass('syslogBadge').text('Filter: ' + syslogFilter));

   $('#container').empty()
      .append($('<div></div>').attr('id', 'syslogContainer').addClass('syslogPage')
              .append(head)
              .append(lines.length ? list : $('<div></div>').addClass('syslogEmpty').text('Keine Zeilen')));

   hideProgressDialog();

   // calc container size

   $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('footer') - sab - 10);
   window.onresize = function() {
      $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('footer') - sab - 10);
   };
}

function updateSyslog()
{
   syslogFilter = $('#syslogFilter').val();
   showProgressDialog();
   socket.send({ "event" : "syslog", "object" :
                 { 'log' : $('#selectSyslog').val(), 'filter' : syslogFilter } });
}

// bytes as text (like bytesPretty of the daemon)

function bytesPretty(bytes, digits = 1)
{
   let units = ['B', 'KB', 'MB', 'GB', 'TB'];
   let i = 0;

   while (bytes >= 1024 && i < units.length - 1) {
      bytes /= 1024;
      i++;
   }

   return bytes.toFixed(i ? digits : 0).replace('.', ',') + ' ' + units[i];
}

// the page 'Database': sums, the file system and the tables (biggest first) with bars, styles in system.css

function showDatabaseStatistic(statistic)
{
   // console.log("DatabaseStatistic: " + JSON.stringify(statistic, undefined, 2));

   $('#container').removeClass('hidden');
   $('#container').empty();

   prepareSetupMenu();
   setupContainerHeight();

   let tables = (statistic.tables || []).slice();
   let sum = { data: 0, index: 0, rows: 0 };

   for (let t of tables) {
      sum.data += t.tblbytes || 0;
      sum.index += t.idxbytes || 0;
      sum.rows += t.rows || 0;
   }

   tables.sort(function(a, b) { return ((b.tblbytes || 0) + (b.idxbytes || 0)) - ((a.tblbytes || 0) + (a.idxbytes || 0)); });

   let max = tables.length ? (tables[0].tblbytes || 0) + (tables[0].idxbytes || 0) : 0;

   let tile = function(icon, value, label, extra = null) {
      return $('<div></div>').addClass('sysTile')
         .append($('<span></span>').addClass('sysTileIcon mdi ' + icon))
         .append($('<div></div>').addClass('sysTileText')
                 .append($('<div></div>').addClass('sysTileValue').text(value))
                 .append($('<div></div>').addClass('sysTileLabel').text(label))
                 .append(extra));
   };

   let tiles = $('<div></div>').addClass('sysTiles')
       .append(tile('mdi-table-multiple', tables.length, 'Tabellen'))
       .append(tile('mdi-database-outline', bytesPretty(sum.data + sum.index), 'Daten + Index',
                    $('<div></div>').addClass('sysTileSub').text(bytesPretty(sum.data) + ' / ' + bytesPretty(sum.index))))
       .append(tile('mdi-format-list-numbered', sum.rows.toLocaleString(dateLocale), 'Zeilen'));

   for (let fs of (statistic.filesystems || [])) {
      let used = fs.totalbytes ? (fs.totalbytes - fs.availablebytes) / fs.totalbytes * 100 : null;
      let cls = used == null ? '' : used > 90 ? 'sysBarCrit' : used > 75 ? 'sysBarWarn' : '';

      tiles.append(tile('mdi-harddisk', fs.available + ' frei', 'Dateisystem ' + fs.name + ' (' + fs.total + ')',
                        used == null ? null : $('<div></div>').addClass('sysBar ' + cls).attr('title', Math.round(used) + ' % belegt')
                        .append($('<span></span>').css('width', used + '%'))));
   }

   let tbody = $('<tbody></tbody>');

   for (let t of tables) {
      let size = (t.tblbytes || 0) + (t.idxbytes || 0);
      let pData = max ? (t.tblbytes || 0) / max * 100 : 0;
      let pIndex = max ? (t.idxbytes || 0) / max * 100 : 0;

      tbody.append($('<tr></tr>')
                   .append($('<td></td>').addClass('sysName').text(t.name))
                   .append($('<td></td>').addClass('sysNum').text(t.tblsize))
                   .append($('<td></td>').addClass('sysNum').text(t.idxsize))
                   .append($('<td></td>').addClass('sysNum').text((t.rows || 0).toLocaleString(dateLocale)))
                   .append($('<td></td>').addClass('sysSizeCell')
                           .append($('<div></div>').addClass('sysSizeBar').attr('title', bytesPretty(size))
                                   .append($('<span></span>').addClass('sysSizeData').css('width', pData + '%'))
                                   .append($('<span></span>').addClass('sysSizeIndex').css('width', pIndex + '%')))));
   }

   $('#container').append($('<div></div>')
                          .attr('id', 'systemContainer')
                          .addClass('sysPage')
                          .append($('<div></div>').addClass('sysPageHead')
                                  .append($('<span></span>').addClass('mdi mdi-database'))
                                  .append($('<span></span>').text('Database'))
                                  .append($('<span></span>').addClass('sysCount').text(tables.length + ' Tabellen')))
                          .append(tiles)
                          .append($('<div></div>').addClass('sysTableWrap')
                                  .append($('<table></table>').addClass('tableMultiCol sysTable')
                                          .append($('<thead></thead>').append($('<tr></tr>')
                                                                              .append($('<td></td>').text('Tabelle'))
                                                                              .append($('<td></td>').addClass('sysNum').text('Daten'))
                                                                              .append($('<td></td>').addClass('sysNum').text('Index'))
                                                                              .append($('<td></td>').addClass('sysNum').text('Zeilen'))
                                                                              .append($('<td></td>')
                                                                                      .append($('<span></span>').addClass('sysLegend sysSizeData'))
                                                                                      .append(' Daten ')
                                                                                      .append($('<span></span>').addClass('sysLegend sysSizeIndex'))
                                                                                      .append(' Index'))))
                                          .append(tbody))));
}

var lastWifiStrengthFilter = localStorage.getItem(storagePrefix + 'wifiBarsFilter');   // the level filter survives the session

function showWifiList()
{
   // console.log("WifiList: " + JSON.stringify(wifis, undefined, 2));

   showControlContainer();
   $('#container').removeClass('hidden');
   $('#container').empty().append($('<div></div>').attr('id', 'systemContainer').addClass('sysPage'));

   prepareSetupMenu();
   setupContainerHeight();

   $("#controlContainer")
      .empty()
      .append($('<div></div>')
              .addClass('labelB1')
              .html('Minimum Signal Strength'))
      .append($('<select></select>')
              .attr('id', 'wifiBarsFilter')
              .addClass('input rounded-border sysControl')
              .append($('<option></option>').val('all').html('All'))
              .append($('<option></option>').val('4').html('Excellent'))
              .append($('<option></option>').val('3').html('Good'))
              .append($('<option></option>').val('2').html('Fair'))
              .append($('<option></option>').val('1').html('Weak'))
              .append($('<option></option>').val('0').html('Very Weak'))
              .on('change', function() { updateWifiList(); }))
      .append($('<div></div>')
              .addClass('button-group-spacing'))
      .append($('<button></button>')
              .addClass('rounded-border tool-button')
              .html('Refresh')
              .click(function() { mainMenuSel('system', 'wifis'); }));

   if (lastWifiStrengthFilter)
      $('#wifiBarsFilter').val(lastWifiStrengthFilter);

   updateWifiList();
}

function getBarCount(barString)
{
   // Entferne alle Unterstriche und Leerzeichen
   //   die verbleibenden Zeichen sind die Balken

   return (barString || '').replace(/[ _]/g, '').length;
}

function wifiDeviceExists(iface)
{
   if (isEmpty(iface))
      return true;                          // profile not bound to an interface

   return (wifis.devices || []).some(function(d) { return d.device == iface; });
}

// the page 'Wifi': the devices, the networks in range and the stored connections (styles in system.css);
//   all texts (SSIDs!) are set as text, not as HTML

function updateWifiList()
{
   let devices = wifis.devices || [];
   let reachable = wifis.reachable || [];
   let known = wifis.known || [];

   lastWifiStrengthFilter = $('#wifiBarsFilter').val();

   try { localStorage.setItem(storagePrefix + 'wifiBarsFilter', lastWifiStrengthFilter); } catch (e) {}

   let pill = function(text, cls = '') {
      return $('<span></span>').addClass('sysPill ' + cls).text(text);
   };

   let section = function(icon, title, count) {
      return $('<div></div>').addClass('sysSectionHead')
         .append($('<span></span>').addClass('mdi ' + icon))
         .append($('<span></span>').text(title))
         .append($('<span></span>').addClass('sysCount').text(count));
   };

   let table = function(columns, tbody) {
      let tr = $('<tr></tr>');

      for (let c of columns)
         tr.append($('<td></td>').addClass(c.cls || '').text(c.title || ''));

      return $('<div></div>').addClass('sysTableWrap')
         .append($('<table></table>').addClass('tableMultiCol sysTable wifiTable')
                 .append($('<thead></thead>').append(tr))
                 .append(tbody));
   };

   let empty = function(tbody, colspan, text) {
      tbody.append($('<tr></tr>').append($('<td></td>').attr('colspan', colspan).addClass('sysEmpty').text(text)));
   };

   // head with the present wifi device(s) - USB sticks are all 'wlan0', the MAC tells which one it is

   let head = $('<div></div>').addClass('sysPageHead')
       .append($('<span></span>').addClass('mdi ' + (devices.length ? 'mdi-wifi' : 'mdi-wifi-off')))
       .append($('<span></span>').text('Wifi'));

   if (!devices.length)
      head.append(pill('kein Wifi-Gerät vorhanden', 'sysFail'));

   let deviceRow = $('<div></div>').addClass('wifiDevices');

   for (let d of devices)
      deviceRow.append($('<div></div>').addClass('wifiDevice')
                       .append($('<span></span>').addClass('mdi mdi-usb'))
                       .append($('<span></span>').addClass('sysName').text(d.device))
                       .append($('<span></span>').addClass('sysSub').text([d.vendor, d.product].filter(Boolean).join(' ')))
                       .append($('<span></span>').addClass('wifiMac').text(d.mac))
                       .append(pill(d.state, d.state == 'connected' ? 'sysOk' : '')));

   // networks in range

   let tbody = $('<tbody></tbody>');
   let shown = 0;

   for (let wifi of reachable) {
      let barCount = getBarCount(wifi.bars);

      if (lastWifiStrengthFilter && lastWifiStrengthFilter !== 'all' && barCount < parseInt(lastWifiStrengthFilter))
         continue;

      shown++;

      let isKnown = isWifiKnown(wifi.network);
      let active = wifi.active == 'yes';
      let signal = parseInt(wifi.signal) || 0;
      let level = signal >= 50 ? 'sysOk' : signal >= 20 ? 'wifiFair' : 'sysFail';
      let secured = !isEmpty(wifi.security) && wifi.security != '--';
      let strength = Math.max(0, Math.min(4, barCount));

      let name = $('<td></td>')
          .append($('<div></div>').addClass('sysName').text(wifi.network || '(verborgen)'));

      if (active)
         name.append(pill('verbunden', 'sysOk'));
      else if (isKnown)
         name.append(pill('gespeichert', 'sysEnabled'));

      let actions = $('<td></td>').addClass('wifiActions')
          .append($('<button></button>').attr('type', 'button')
                  .addClass('rounded-border buttonOptions wifiBtn ' + (active ? 'wifiBtnOff' : isKnown ? 'wifiBtnOn' : 'wifiBtnSetup'))
                  .append($('<span></span>').addClass('mdi ' + (active ? 'mdi-link-variant-off' : isKnown ? 'mdi-link-variant' : 'mdi-cog-outline')))
                  .append($('<span></span>').text(active ? 'Disconnect' : isKnown ? 'Connect' : 'Setup'))
                  .click(function() { wifiAction(wifi.id); }));

      if (isKnown)
         actions.append($('<button></button>').attr('type', 'button').addClass('iconButton iconRed')
                        .attr('title', 'Delete all stored profiles of this network (password)')
                        .append($('<span></span>').addClass('mdi mdi-trash-can-outline'))
                        .click(function() { wifiForget('', wifi.network); }));

      tbody.append($('<tr></tr>')
                   .toggleClass('wifiActive', active)
                   .append($('<td></td>').addClass('wifiIconCell ' + level)
                           .append($('<span></span>').addClass('mdi ' + (strength ? 'mdi-wifi-strength-' + strength : 'mdi-wifi-strength-outline')))
                           .attr('title', wifi.bars))
                   .append(name)
                   .append($('<td></td>').addClass('wifiSignal')
                           .append($('<span></span>').addClass('sysBar wifiBar ' + (level == 'sysOk' ? '' : level == 'wifiFair' ? 'sysBarWarn' : 'sysBarCrit'))
                                   .append($('<span></span>').css('width', Math.min(100, signal) + '%')))
                           .append($('<span></span>').addClass('sysNum').text(signal + ' %')))
                   .append($('<td></td>').addClass('wifiHideSmall')
                           .append($('<span></span>').addClass('mdi ' + (secured ? 'mdi-lock-outline' : 'mdi-lock-open-variant-outline')))
                           .append(' ' + (secured ? wifi.security : 'offen')))
                   .append($('<td></td>').addClass('wifiHideSmall sysSub').text(wifi.rate))
                   .append(actions));
   }

   if (!shown)
      empty(tbody, 6, reachable.length ? 'Keine Netze für den Filter' : 'Keine Netze in Reichweite');

   let page = $('#systemContainer').empty()
       .append(head)
       .append(devices.length ? deviceRow : null)
       .append(section('mdi-access-point-network', 'In Reichweite', shown + ' / ' + reachable.length))
       .append(table([ { cls: 'wifiIconCell' }, { title: 'Netzwerk' }, { title: 'Signal' },
                       { title: 'Sicherheit', cls: 'wifiHideSmall' }, { title: 'Rate', cls: 'wifiHideSmall' },
                       { cls: 'wifiActionsCol' } ], tbody));

   // all stored profiles (also duplicates of one SSID and networks not in range)

   if (known.length) {
      let kbody = $('<tbody></tbody>');

      for (let k of known) {
         let ssid = k.ssid || k.network;
         let inRange = reachable.some(function(r) { return r.network == ssid; });
         let active = k.active == 'yes';

         let name = $('<td></td>').append($('<div></div>').addClass('sysName').text(ssid));

         if (k.ssid && k.ssid != k.network)
            name.append($('<div></div>').addClass('sysSub').text('Profil: ' + k.network));

         let device = $('<td></td>');

         if (!wifiDeviceExists(k.iface))
            device.append(pill(k.iface + ' (fehlt)', 'sysFail')
                          .attr('title', 'bound to an interface which is not present, will be unbound on connect'));
         else
            device.text(isEmpty(k.iface) ? 'alle' : k.iface);

         kbody.append($('<tr></tr>')
                      .toggleClass('wifiActive', active)
                      .append(name)
                      .append(device)
                      .append($('<td></td>').append(pill(k.autoconnect == 'yes' ? 'auto' : 'manuell', k.autoconnect == 'yes' ? 'sysEnabled' : '')))
                      .append($('<td></td>').addClass('sysNum wifiHideSmall').text(k.priority))
                      .append($('<td></td>').append(active ? pill('verbunden', 'sysOk') : inRange ? pill('in Reichweite') : null))
                      .append($('<td></td>').addClass('wifiActions')
                              .append($('<button></button>').attr('type', 'button').addClass('iconButton iconRed')
                                      .attr('title', 'Delete this stored profile (password)')
                                      .append($('<span></span>').addClass('mdi mdi-trash-can-outline'))
                                      .click(function() { wifiForget(k.uuid, ssid); }))));
      }

      page.append(section('mdi-content-save-outline', 'Gespeicherte Verbindungen', known.length))
         .append(table([ { title: 'Netzwerk' }, { title: 'Gerät' }, { title: 'Verbinden' },
                         { title: 'Priorität', cls: 'sysNum wifiHideSmall' }, { title: 'Status' }, { cls: 'wifiActionsColSmall' } ], kbody));
   }
}

function isWifiKnown(network)
{
   for (let i = 0; i < (wifis.known || []).length; i++) {
      if ((wifis.known[i].ssid || wifis.known[i].network) == network)
         return true;
   }
   return false;
}

function wifiAction(id)
{
   let i = 0;

   for (i = 0; i < wifis.reachable.length; i++) {
      if (wifis.reachable[i].id == id)
         break;
   }

   if (wifis.reachable[i].id != id)
      return ;

   let active = wifis.reachable[i].active == 'yes';

   function doWifiAction(password = '') {
      pingTimeoutMs = 30000;
      showProgressDialog();
      console.log('wifiAction', wifis.reachable[i].network, wifis.reachable[i].active);
      socket.send({ "event": "system", "object":
                    {
                       'action': active ? 'wifi-disconnect' : 'wifi-connect',
                       'ssid': wifis.reachable[i].network,
                       'password': password
                    }
                  });
   }

   let wifi = wifis.reachable[i];
   let secured = !isEmpty(wifi.security) && wifi.security != '--';

   if (!active && secured && !isWifiKnown(wifi.network))
      inputDialog(doWifiAction, 'WLAN verbinden', 'Schlüssel für \'' + wifi.network + '\'', '',
                  'Verbinden', 'Abbrechen', 'password');
   else
      doWifiAction();
}

function wifiForget(uuid, network)
{
   // uuid set: exactly this profile, otherwise all profiles of the network

   confirmDialog(function() {
      pingTimeoutMs = 30000;
      showProgressDialog();
      socket.send({ "event": "system", "object": { 'action': 'wifi-forget', 'uuid': uuid, 'ssid': network } });
   }, 'Delete the stored ' + (uuid ? 'profile' : 'profiles') + ' of \'' + $('<div></div>').text(network).html() +      // the SSID as text
      '\'?<br/>The network has to be set up again with its password.', 'Forget');
}

function showSystemServicesList()
{
   // console.log("SystemServices: " + JSON.stringify(systemServices, undefined, 2));

   showControlContainer();
   $('#container').removeClass('hidden');
   $('#container').empty();

   prepareSetupMenu();
   setupContainerHeight();

   let statusFilter = $('#sysSvcStatusFilter').val() || 'all';

   $("#controlContainer")
      .empty()
      .append($('<div></div>')
              .addClass('labelB1')
              .html('Filter'))
      .append($('<input></input>')
              .attr('id', 'sysSvcFilter')
              .attr('placeholder', 'expression...')
              .attr('type', 'search')
              .addClass('input rounded-border clearableOD sysControl')
              .val(sysSvcFilter)
              .on('input', function() { updateSystemServiceList(); }))

      .append($('<div></div>')
              .addClass('button-group-spacing'))

      .append($('<div></div>')
              .addClass('labelB1')
              .html('Status'))
      .append($('<select></select>')
              .attr('id', 'sysSvcStatusFilter')
              .addClass('input rounded-border sysControl')
              .append($('<option></option>').val('all').html('All'))
              .append($('<option></option>').val('active').html('Aktiv'))
              .append($('<option></option>').val('failed').html('Failed'))
              .append($('<option></option>').val('enabled').html('Enabled'))
              .append($('<option></option>').val('disabled').html('Disabled'))
              .append($('<option></option>').val('masked').html('Masked (Blocked)'))
              .append($('<option></option>').val('inactive').html('Inactive'))
              .val(statusFilter)
              .on('change', function() { updateSystemServiceList(); }));

   $('#container').append($('<div></div>').attr('id', 'systemContainer').addClass('sysPage'));

   updateSystemServiceList();
}

var sysSvcFilterExpression = null;

// the list of the services, a row per service with its states as labels and the actions as icons (styles in system.css)

function updateSystemServiceList()
{
   sysSvcFilterExpression = null;
   sysSvcFilter = $('#sysSvcFilter').val();

   try {
      if (sysSvcFilter != '')
         sysSvcFilterExpression = new RegExp(sysSvcFilter, 'i');
   }
   catch (e) {
      sysSvcFilterExpression = null;              // incomplete expression while typing
   }

   let statusFilter = $('#sysSvcStatusFilter').val();        // 'all', 'active', ...
   const fileStates = ['enabled', 'disabled', 'generated', 'static', 'masked'];
   let counts = { active: 0, failed: 0 };
   let tbody = $('<tbody></tbody>');
   let shown = 0;

   for (let svc of systemServices) {
      if (counts[svc.status] != null)
         counts[svc.status]++;

      if (fileStates.includes(statusFilter)) {        // installation state
         if (svc.unitFileState != statusFilter)
            continue;
      }
      else if (statusFilter != 'all') {               // runtime state
         if (svc.status != statusFilter)
            continue;
      }

      if (sysSvcFilterExpression &&
          !sysSvcFilterExpression.test(svc.service) &&
          !sysSvcFilterExpression.test(svc.title))
         continue;

      shown++;

      let active = svc.status == 'active';
      let enabled = svc.unitFileState == 'enabled';
      let actions = $('<td></td>').addClass('iconButtons sysActions');

      let icon = function(show, mdi, color, title, action, confirmText = null) {
         let btn = $('<button></button>').attr('type', 'button').addClass('iconButton ' + color).attr('title', title)
             .append($('<span></span>').addClass('mdi ' + mdi));

         if (!show)
            return actions.append(btn.addClass('iconButtonSpace').attr('tabindex', -1));

         btn.click(function() {
            if (confirmText)
               confirmDialog(function() { systemServiceAction(svc.service, action); }, confirmText, title, 'Abbrechen');
            else
               systemServiceAction(svc.service, action);
         });

         actions.append(btn);
      };

      icon(true, active ? 'mdi-stop-circle-outline' : 'mdi-play-circle-outline', active ? 'iconRed' : 'iconGreen',
           active ? 'Stop' : 'Start', active ? 'sys-service-Stop' : 'sys-service-Start');
      icon(active, 'mdi-restart', 'iconBlue', 'Restart', 'sys-service-Restart');
      icon(svc.unitFileState == 'enabled' || svc.unitFileState == 'disabled',
           enabled ? 'mdi-toggle-switch' : 'mdi-toggle-switch-off-outline', enabled ? 'iconGreen' : 'iconGray',
           enabled ? 'Disable' : 'Enable', enabled ? 'sys-service-Disable' : 'sys-service-Enable',
           enabled ? '\'' + svc.service + '\' deaktivieren (startet nicht mehr beim Booten)?' : null);
      icon(svc.defaultFile, 'mdi-file-cog-outline', 'iconGray', 'Options (/etc/default)', 'sys-default-read');
      icon(active, 'mdi-skull-outline', 'iconRed', 'Kill', 'sys-service-Kill', '\'' + svc.service + '\' wirklich killen?');

      let state = svc.status == 'active' ? 'sysOk' : svc.status == 'failed' ? 'sysFail' : '';
      let file = svc.unitFileState == 'enabled' ? 'sysEnabled' : svc.unitFileState == 'masked' ? 'sysFail' : '';

      tbody.append($('<tr></tr>')
                   .toggleClass('sysOff', svc.unitFileState == 'disabled' || svc.unitFileState == 'masked')
                   .append($('<td></td>').addClass('sysDotCell').append($('<span></span>').addClass('sysDot ' + state)))
                   .append($('<td></td>')
                           .append($('<div></div>').addClass('sysName').text(svc.service))
                           .append($('<div></div>').addClass('sysSub').text(svc.title)))
                   .append($('<td></td>').addClass('sysStates')
                           .append($('<span></span>').addClass('sysPill ' + state).text(svc.status))
                           .append($('<span></span>').addClass('sysPill sysSubState').text(svc.subState))
                           .append($('<span></span>').addClass('sysPill ' + file).text(svc.unitFileState)))
                   .append(actions));
   }

   if (!shown)
      tbody.append($('<tr></tr>').append($('<td></td>').attr('colspan', 4).addClass('sysEmpty').text('Keine Dienste für den Filter')));

   let head = $('<div></div>').addClass('sysPageHead')
       .append($('<span></span>').addClass('mdi mdi-cogs'))
       .append($('<span></span>').text('System Services'))
       .append($('<span></span>').addClass('sysCount').text(shown + ' / ' + systemServices.length))
       .append($('<span></span>').addClass('sysPill sysOk').text(counts.active + ' aktiv'));

   if (counts.failed)
      head.append($('<span></span>').addClass('sysPill sysFail').text(counts.failed + ' failed'));

   $('#systemContainer').empty()
      .append(head)
      .append($('<div></div>').addClass('sysTableWrap')
              .append($('<table></table>').addClass('tableMultiCol sysTable sysServices')
                      .append($('<thead></thead>').append($('<tr></tr>')
                                                          .append($('<td></td>'))
                                                          .append($('<td></td>').text('Service'))
                                                          .append($('<td></td>').text('Status'))
                                                          .append($('<td></td>').addClass('sysActionsCol'))))
                      .append(tbody)));
}

function systemServiceAction(service, action)
{
   socket.send({ "event": "system", "object":
                 {
                    'action': action,
                    'service': service
                 }
               });
}

//***************************************************************************
// Editor for the /etc/default/<service> file of a system service
//***************************************************************************

function defineShellMode()
{
   if (CodeMirror.modes.shell)
      return;

   CodeMirror.defineSimpleMode('shell', {
      start: [
         {regex: /#.*$/,                                  token: 'comment'},
         {regex: /"(?:[^\\"]|\\.)*"?/,                    token: 'string'},
         {regex: /'[^']*'?/,                              token: 'string'},
         {regex: /(?:export\s+)?[A-Za-z_][A-Za-z0-9_]*(?==)/, token: 'variable'},
         {regex: /\$\{?[A-Za-z_][A-Za-z0-9_]*\}?/,          token: 'keyword'},
         {regex: /\b\d+\b/,                                token: 'number'},
         {regex: /[=]/,                                   token: 'operator'}
      ]
   });
}

async function showSystemDefaultEditor(obj)
{
   if (!await loadCodeMirror())
      return;

   defineShellMode();

   let editor = null;
   let form = document.createElement("div");

   $(form).append($('<div></div>')
                  .addClass('settingsDialogContent')
                  .append($('<div></div>')
                          .addClass('textarea-row')
                          .append($('<span></span>').html('Datei'))
                          .append($('<span></span>')
                                  .append($('<div></div>').addClass('lua-cm-editor'))))
                  .append($('<div></div>')
                          .css('margin-top', '8px')
                          .css('color', 'var(--light4)')
                          .html('Änderungen wirken erst nach einem Neustart des Dienstes'))
                 );

   let save = function(restart) {
      socket.send({ "event": "system", "object": {
         'action': 'sys-default-write',
         'service': obj.service,
         'content': editor.getValue()
      }});

      if (restart) {
         showProgressDialog();
         systemServiceAction(obj.service, 'sys-service-Restart');
      }
   };

   $(form).dialog({
      modal: true,
      resizable: true,
      closeOnEscape: true,
      hide: "fade",
      width: Math.round($(window).width() * 0.8),
      height: Math.round($(window).height() * 0.6),
      title: obj.path + " (" + obj.service + ")",
      open: function() {
         editor = CodeMirror($(form).find('.lua-cm-editor')[0], {
            value:          obj.content,
            mode:           'shell',
            lineNumbers:    true,
            indentUnit:     3,
            tabSize:        3,
            indentWithTabs: false,
            lineWrapping:   false,
            autofocus:      true,
            extraKeys:      { 'Esc': () => $(form).dialog('close') },
         });
         editor.setSize('100%', '100%');
         setTimeout(() => editor.refresh(), 50);
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Speichern': function () {
            save(false);
            $(this).dialog('close');
         },
         'Speichern & Neustart': function () {
            save(true);
            $(this).dialog('close');
         }
      },
      close: function() {
         $(this).dialog('destroy').remove();
      }
   });
}

window.toggleMode = function(address, type)
{
   socket.send({ "event": "togglemode", "object":
                 { "address": address,
                   "type": type }
               });
}

function toggleIo(address, type, scale = -1)
{
   socket.send({ "event": "toggleio", "object":
                 {
                    'action': scale == -1 ? 'toggle' : 'dim',
                    'value': scale,
                    'address': address,
                    'type': type }
               });
}

// copy a text to the clipboard, 'parent' - the open dialog (the focus can't leave a modal dialog)

function copyText(text, what, parent)
{
   let show = ok => showInfoDialog({ 'status': ok ? 0 : -1, 'message': what + (ok ? ' kopiert' : ' konnte nicht kopiert werden') });

   let fallback = function() {            // without https the browser has no clipboard API
      let area = $('<textarea></textarea>').val(text).attr('readonly', true)
          .css({ 'position': 'fixed', 'top': 0, 'opacity': 0, 'font-size': '16px' }).appendTo(parent || 'body');
      area[0].focus();
      area[0].setSelectionRange(0, text.length);
      let ok = false;
      try { ok = document.execCommand('copy'); } catch (e) {}
      area.remove();
      show(ok);
   };

   if (navigator.clipboard && window.isSecureContext)
      navigator.clipboard.writeText(text).then(() => show(true), fallback);
   else
      fallback();
}

// the list of the user for the smartphone (webapi.c): [ { 'title', 'sensor', 'action' }, ... ], null if not loaded
//   a change is stored at once, the daemon answers with the actual list -> document event 'shortcutlist'

var shortcutList = null;

function loadShortcutList()
{
   shortcutList = null;
   socket.send({ "event" : "shortcuts", "object" : { "action" : "load" } });
}

function storeShortcutList()
{
   socket.send({ "event" : "shortcuts", "object" : { "action" : "store", "entries" : shortcutList } });
}

// value of the HTTP header 'Authorization' for the HTTP interface of the daemon (webapi.c)

function copyApiToken(parent)
{
   copyText('Bearer ' + encodeURIComponent(localStorage.getItem(storagePrefix + 'Token') || ''), 'Token', parent);
}

function doLogin()
{
   // console.log("login: " + $("#user").val() + " : " + $.md5($("#password").val()));
   loginRequested = true;
   socket.send({ "event": "gettoken", "object":
                 { "user": $("#user").val(),
                   "password": $.md5($("#password").val()) }
               });
}

function doLogout()
{
   localStorage.removeItem(storagePrefix + 'Token');
   localStorage.removeItem(storagePrefix + 'User');
   localStorage.removeItem(storagePrefix + 'Rights');
   console.log("logout");
   mainMenuSel('login');
}

function hideAllContainer()
{
   $('#dashboardMenu').addClass('hidden');
   $('#controlContainer').addClass('hidden');    // ctrl-collapsed bleibt, sonst geht der Zustand verloren
   $('#controlToggle').addClass('hidden');
   $('#container').addClass('hidden');
   $('#mapcontainer').addClass('hidden');

   if (typeof dashSwipe !== "undefined")
      dashSwipe.enabled = false;
   $("#mapcontainer").swipe("disable");
}

// das Control Panel (inkl. Toggle) einblenden und den gemerkten Zustand anwenden

function showControlContainer()
{
   $('#controlContainer').removeClass('hidden');
   $('#controlToggle').removeClass('hidden');
   applyControlContainerState();
}

function applyControlContainerState()
{
   $('#controlContainer').toggleClass('ctrl-collapsed', controlContainerCollapsed);
}

function toggleControlPanel()
{
   controlContainerCollapsed = !controlContainerCollapsed;
   localStorage.setItem(storagePrefix + 'controlContainerCollapsed', controlContainerCollapsed);
   applyControlContainerState();
}

// ---------------------------------
// charts

function prepareChartRequest(jRequest, sensors, start, range, id)
{
   let gaugeSelected = false;

   if (!$.browser.safari || $.browser.versionNumber > 9)
   {
      const urlParams = new URLSearchParams(window.location.search);
      if (urlParams.has("sensors"))
      {
         gaugeSelected = true;
         sensors = urlParams.get("sensors");
      }
   }

   jRequest["id"] = id;
   jRequest["name"] = "chartdata";

   if (gaugeSelected) {
      // console.log("requesting gauge chart for '" + start + "' range " + range);
      jRequest["start"] = 0;   // default (use today-range)
      jRequest["range"] = 1;
      jRequest["sensors"] = sensors;
   }
   else {
      // console.log("requesting chart for '" + start + "' range " + range);
      jRequest["start"] = start == 0 ? 0 : Math.floor(start.getTime()/1000);  // calc unix timestamp
      jRequest["range"] = range;
      jRequest["sensors"] = sensors;
   }
}

//***************************************************************************
// Chart Widget
//***************************************************************************

// labels of the axes of the chart widgets (darkgray on the dark themes, like --widgetFontColor on the light ones)

function chartWidgetScaleColor()
{
   let v = getComputedStyle(document.documentElement).getPropertyValue('--chartScaleText').trim();
   return v != '' ? v : 'darkgray';
}

const chartWidgetLaneHeight = 20;    // [px] Band der Text- und logischen Werte im Chart-Widget
var chartWidgetLogical = {};  // Art der Chart-Widgets laut Server ('text', 'state', 'duty'), für die Wertanzeige (dashboard.js)

function drawChartWidget(dataObject)
{
   let root = document.getElementById("container");
   let id = "widget" + dataObject.rows[0].sensor;

   if (widgetCharts[id] != null) {
      widgetCharts[id].destroy();
      widgetCharts[id] = null;
   }

   const config = {
      type: "line",
      data: {
         datasets: []
      },
      options: {
         legend: {
            display: false
         },
         responsive: true,
         maintainAspectRatio: false,
         aspectRatio: false,
         scales: {
            xAxes: [{
               type: "time",
               time: {
                  unit: 'hour',
                  unitStepSize: 1,
                  displayFormats: {
                     hour: 'HH:mm',
                     day: 'HH:mm'
                  }},
               distribution: "linear",
               display: true,
               gridLines: {
                  color: "gray"
               },
               ticks: {
                  padding: 0,
                  maxTicksLimit: 6,
                  maxRotation: 0,
                  fontColor: chartWidgetScaleColor()
               }

            }],
            yAxes: [{
               display: true,
               gridLines: {
                  color: "darkgray",
                  zeroLineColor: 'darkgray'
               },
               ticks: {
                  padding: 5,
                  maxTicksLimit: 5,
                  fontColor: chartWidgetScaleColor()
               }
            }]
         }
      }
   };

   // Text-Sensor (z.B. Status der Heizung): Abschnitte je Zustand statt Linie, wie im Chart-Dialog

   if (dataObject.rows.length && dataObject.rows[0].logical == 'text') {
      let segments = textLaneSegments(dataObject.rows[0].data || []);
      let sensor = allSensors[dataObject.rows[0].key];

      chartWidgetLogical[dataObject.rows[0].key] = 'text';

      if (sensor && sensor.text)
         $('#value' + dataObject.rows[0].sensor).text(sensor.text);

      config.data.datasets.push({ data: textSegmentPoints(segments), showLine: false, fill: false,
                                  pointRadius: 0, pointHoverRadius: 0 });
      config.options.scales.yAxes[0].display = false;
      config.options.scales.yAxes[0].ticks.min = 0;
      config.options.scales.yAxes[0].ticks.max = 1;
      config.options.hover = { mode: 'nearest', axis: 'x', intersect: false };
      config.options.tooltips = { mode: 'nearest', axis: 'x', intersect: false, displayColors: false,
                                  callbacks: textSegmentTooltipCallbacks };
      config.plugins = [textSegmentsPlugin(segments, 11, chartWidgetLaneHeight)];
   }

   // logischer Wert (an / aus, Einschaltdauer): ein flaches Band statt der gefüllten Fläche

   else if (dataObject.rows.length && (dataObject.rows[0].logical == 'state' || dataObject.rows[0].logical == 'duty')) {
      let ds = { data: dataObject.rows[0].data || [], logical: dataObject.rows[0].logical, borderColor: '#3498db',
                 showLine: false, fill: false, pointRadius: 0, pointHoverRadius: 0 };
      let sensor = allSensors[dataObject.rows[0].key];

      chartWidgetLogical[dataObject.rows[0].key] = dataObject.rows[0].logical;

      if (sensor && typeof sensor.value === 'number')
         $('#value' + dataObject.rows[0].sensor).text(sensor.value > 0 ? 'An' : 'Aus');

      config.data.datasets.push(ds);
      config.options.scales.yAxes[0].display = false;
      config.options.scales.yAxes[0].ticks.min = 0;
      config.options.scales.yAxes[0].ticks.max = 1;
      config.options.hover = { mode: 'index', intersect: false };
      config.options.tooltips = { mode: 'index', intersect: false, displayColors: false, callbacks: {
         label: function(item) { return ds.logical == 'duty' ? Math.round(item.yLabel * 100) + ' % an' : (item.yLabel > 0 ? 'An' : 'Aus'); }
      } };
      config.plugins = [stateLanePlugin(ds, chartWidgetLaneHeight, 'rgba(128, 128, 128, 0.25)')];
   }

   for (let i = 0; i < dataObject.rows.length && !config.plugins; i++) {
      let dataset = {};

      // console.log("draw chart row with", dataObject.rows[i].data.length, "points");

      dataset["data"] = dataObject.rows[i].data;
      dataset["backgroundColor"] = "#3498db33";  // fill color
      dataset["borderColor"] = "#3498db";        // line color
      dataset["borderWidth"] = 1;
      dataset["fill"] = true;
      dataset["pointRadius"] = 1.5;
      config.data.datasets.push(dataset);
   }

   // console.log("draw chart widget to", id, $('#'+id).innerHeight());

   let canvas = document.getElementById(id);
   widgetCharts[id] = new Chart(canvas, config);
}

//***************************************************************************
// Bar Chart Widget
//***************************************************************************

function drawBarChartWidget(dataObject)
{
   // one bar per unit (widget.barunit: hour, day, week, month), the value (widget.baragg) is the
   // average, the maximum or the sum of the day values - selected by the daemon

   let root = document.getElementById("container");
   let id = "widget" + dataObject.rows[0].sensor;
   let widget = dashboards[actDashboard] ? dashboards[actDashboard].widgets[dataObject.rows[0].key] : null;
   let unit = (widget && widget.barunit) || 'month';
   let valueUnit = widget && widget.unit ? ' ' + widget.unit : '';

   if (widget && widget.baragg == 'daymax' && unit == 'hour')
      unit = 'day';

   const timeFormats = {
      hour:  { display: 'HH:mm',  tooltip: 'dd DD.MM.YYYY HH:mm' },
      day:   { display: 'DD.MM.', tooltip: 'dd DD.MM.YYYY' },
      week:  { display: 'DD.MM.', tooltip: '[KW] W, [ab] DD.MM.YYYY' },
      month: { display: 'MMMM',   tooltip: 'MMMM YYYY' }
   };

   if (widgetCharts[id] != null) {
      widgetCharts[id].destroy();
      widgetCharts[id] = null;
   }

   const config = {
      type: "bar",
      data: {
         datasets: []
      },
      options: {
         legend: {
            display: false
         },
         responsive: true,
         maintainAspectRatio: false,
         aspectRatio: false,
         tooltips: {
            callbacks: {
               label: function(item) {
                  return Number(item.yLabel).toLocaleString('de-DE', { maximumFractionDigits: 2 }) + valueUnit;
               }
            }
         },
         scales: {
            xAxes: [{
               type: "time",
               offset: true,
               time: {
                  unit: unit,
                  unitStepSize: 1,
                  isoWeekday: true,
                  tooltipFormat: timeFormats[unit].tooltip,
                  displayFormats: {
                     [unit]: timeFormats[unit].display
                  }},
               gridLines: {
                  display: false,
                  color: "gray"
               },
               ticks: {
                  padding: 0,
                  fontColor: chartWidgetScaleColor()
               }
            }],
            yAxes: [{
               display: true,
               gridLines: {
                  color: "darkgray",
                  zeroLineColor: 'darkgray'
               },
               ticks: {
                  padding: 5,
                  maxTicksLimit: 5,
                  fontColor: chartWidgetScaleColor()
               }
            }]
         }
      }
   };

   for (let i = 0; i < dataObject.rows.length; i++) {
      let dataset = {};

      // console.log("draw bar chart row with", dataObject.rows[i].data.length, "points");
      // console.log(dataObject.rows[i].data);
      dataset["data"] = dataObject.rows[i].data;
      dataset["backgroundColor"] = "#3498db33";
      dataset["borderColor"] = "#3498db";        // line color
      dataset["borderWidth"] = 1;
      dataset["fill"] = true;
      dataset["pointRadius"] = 1.5;
      config.data.datasets.push(dataset);
   }

   let canvas = document.getElementById(id);
   widgetCharts[id] = new Chart(canvas, config);
}

//***************************************************************************
// Chart Dialog
//***************************************************************************

// Chart.js plugin: vertical line at the position of the tooltip (mouse over) - charts page and chart
//   dialog; extraHeight: the line goes this far below the plot (status lanes of the charts page)

function chartCrosshairPlugin(color, extraHeight = 0)
{
   return {
      afterDraw: function(chart) {
         let active = chart.tooltip && chart.tooltip._active;

         if (!active || !active.length)
            return;

         let c = chart.ctx;
         let area = chart.chartArea;
         let x = active[0]._view.x;

         c.save();
         c.beginPath();
         c.moveTo(x, area.top);
         c.lineTo(x, area.bottom + extraHeight);
         c.lineWidth = 1;
         c.strokeStyle = color;
         c.setLineDash([4, 3]);
         c.stroke();
         c.restore();
      }
   };
}

function drawChartDialog(dataObject)
{
   let root = document.querySelector('dialog')

   if (!dataObject.rows || !dataObject.rows.length)   // z.B. Zeitraum ohne Daten
      return ;

   if (dataObject.rows[0].sensor != chartDialogSensor)
      return ;

   if (theChart != null) {
      theChart.destroy();
      theChart = null;
   }

   // Farben aus dem aktiven Theme

   let style = getComputedStyle(document.documentElement);
   let cssVar = function(name, def) { let v = style.getPropertyValue(name).trim(); return v != '' ? v : def; };
   let fontColor = cssVar('--fontColor', 'white');
   let gridColor = cssVar('--neutral2', '#545454');
   let mutedColor = cssVar('--neutral4', '#a3a3a3');
   let tipBackground = cssVar('--neutral1', '#454545');
   let lineColor = '#3498db';

   let canvas = root.querySelector("#chartDialog");

   let row = dataObject.rows[0];       // der Dialog zeigt genau einen Sensor
   let key = row.key;
   let fact = valueFacts[key] || {};
   let logical = row.logical || '';    // 'state' (0/1), 'duty' (Einschaltdauer 0..1) oder 'text' (Abschnitte), siehe wsactions.c
   let unit = logical == 'duty' ? '%' : logical ? '' : (fact.unit || '');
   let points = row.data || [];

   if (logical == 'text') {
      drawChartDialogText(canvas, row, fact, key, { fontColor: fontColor, gridColor: gridColor, mutedColor: mutedColor,
                                                    tipBackground: tipBackground });
      return;
   }

   if (logical == 'duty')
      points = points.map(function(p) { return { x: p.x, y: Math.round(p.y * 1000) / 10 }; });

   let data = {
      type: "line",
      data: {
         datasets: []
      },
      options: {
         animation: { duration: 300 },
         tooltips: {
            mode: "index",
            intersect: false,
            backgroundColor: tipBackground,
            titleFontColor: fontColor,
            bodyFontColor: fontColor,
            borderColor: gridColor,
            borderWidth: 1,
            xPadding: 10,
            yPadding: 8,
            caretPadding: 6,
            cornerRadius: 6,
            displayColors: false,
            callbacks: {
               title: function(items, d) { return items.length ? moment(d.datasets[items[0].datasetIndex].data[items[0].index].x).format('dd DD.MM. HH:mm') : ''; },
               label: function(item) {
                  if (logical == 'state')
                     return item.yLabel > 0 ? 'An' : 'Aus';
                  if (logical == 'duty')
                     return item.yLabel.toLocaleString(undefined, { maximumFractionDigits: 1 }) + ' % an';
                  return item.yLabel.toLocaleString(undefined, { maximumFractionDigits: 2 }) + (unit != '' ? ' ' + unit : '');
               }
            }
         },
         legend: {
            display: false        // der Titel steht im Dialog-Kopf
         },
         hover: {
            mode: "index",
            intersect: false
         },
         layout: {
            padding: { right: 8 }
         },
         responsive: true,
         maintainAspectRatio: false,
         aspectRatio: false,
         scales: {
            xAxes: [{
               type: "time",
               time: {
                  unit: 'hour',
                  unitStepSize: 1,
                  displayFormats: {
                     hour: 'HH:mm',
                     day: 'DD.MM.',
                  }},
               distribution: "linear",
               display: true,
               ticks: {
                  autoSkip: true,          // Anzahl aus Breite / Labelgröße, auch nach Drehen
                  autoSkipPadding: 30,
                  padding: 6,
                  maxRotation: 0,
                  fontColor: mutedColor
               },
               gridLines: {
                  color: gridColor,
                  drawBorder: false,
                  drawTicks: false,
                  borderDash: [3,4]
               }
            }],
            yAxes: [{
               display: true,
               ticks: {
                  padding: 8,
                  maxTicksLimit: 10,
                  fontColor: mutedColor
               },
               gridLines: {
                  color: gridColor,
                  zeroLineColor: mutedColor,
                  drawBorder: false,
                  drawTicks: false,
                  borderDash: [3,4]
               },
               scaleLabel: {
                  display: unit != '',
                  fontColor: mutedColor,
                  labelString: unit
               }
            }]
         }
      }
   };

   // logische Werte: An / Aus bzw. Einschaltdauer in %

   if (logical) {
      let y = data.options.scales.yAxes[0];
      y.ticks.min = 0;
      y.ticks.max = logical == 'state' ? 1 : 100;
      y.ticks.stepSize = logical == 'state' ? 1 : 25;

      if (logical == 'state')
         y.ticks.callback = function(v) { return v == 1 ? 'An' : v == 0 ? 'Aus' : ''; };
      else
         y.scaleLabel.labelString = 'Einschaltdauer [%]';
   }

   // bei mehr als zwei Tagen ein Tick pro Tag

   if (points.length > 1) {
      let span = new Date(points[points.length-1].x) - new Date(points[0].x);
      if (span > 2*24*60*60*1000)
         data.options.scales.xAxes[0].time.unit = 'day';
   }

   // Verlauf als Füllung

   let height = canvas.parentNode.clientHeight || 400;
   let gradient = canvas.getContext('2d').createLinearGradient(0, 0, 0, height);
   gradient.addColorStop(0, lineColor + '66');
   gradient.addColorStop(1, lineColor + '05');

   data.data.datasets.push({
      data: points,
      label: row.title,
      backgroundColor: gradient,
      borderColor: lineColor,
      borderWidth: 2,
      fill: true,
      lineTension: logical ? 0 : 0.2,
      steppedLine: logical ? 'after' : false,   // Wert gilt bis zum nächsten Sample
      pointRadius: 0,
      pointHoverRadius: 5,
      pointHoverBackgroundColor: lineColor,
      pointHoverBorderColor: fontColor,
      pointHoverBorderWidth: 2
   });

   // Kopf: Titel + aktueller Wert, Fuß: Min / Max / Durchschnitt

   let fmt = function(v) { return v.toLocaleString(undefined, { maximumFractionDigits: 2 }) + (unit != '' ? '&nbsp;' + unit : ''); };
   let title = fact.usrtitle ? fact.usrtitle : (fact.title || row.title);

   $('#chartDialogTitle').text(title);
   let sensor = allSensors[key];
   let current = sensor && sensor.value != null && !isNaN(sensor.value) ? Number(sensor.value) : null;

   if (logical)
      $('#chartDialogCurrent').html(current != null ? (current > 0 ? 'An' : 'Aus') : '');
   else
      $('#chartDialogCurrent').html(current != null ? fmt(current) : '');

   $('#chartDialogStats').html('');

   let values = points.map(function(p) { return p.y; }).filter(function(v) { return typeof v === 'number'; });
   let pct = function(v) { return v.toLocaleString(undefined, { maximumFractionDigits: 1 }) + '&nbsp;%'; };

   if (values.length && logical == 'state') {
      let on = values.filter(function(v) { return v > 0; }).length;
      let switches = values.filter(function(v, i) { return i > 0 && v > 0 && !(values[i-1] > 0); }).length;
      $('#chartDialogStats').html('<span>An <b>' + pct(on * 100 / values.length) + '</b> der Zeit</span>'
                                  + '<span>Einschaltungen <b>' + switches + '</b></span>');
   }
   else if (values.length && logical == 'duty') {
      let max = Math.max.apply(null, values);
      let avg = values.reduce(function(s, v) { return s + v; }, 0) / values.length;
      $('#chartDialogStats').html('<span>&Oslash; Einschaltdauer <b>' + pct(avg) + '</b></span>'
                                  + '<span>Max <b>' + pct(max) + '</b></span>');
   }
   else if (values.length) {
      let min = Math.min.apply(null, values);
      let max = Math.max.apply(null, values);
      let avg = values.reduce(function(s, v) { return s + v; }, 0) / values.length;
      $('#chartDialogStats').html('<span>Min <b>' + fmt(min) + '</b></span>'
                                  + '<span>Max <b>' + fmt(max) + '</b></span>'
                                  + '<span>&Oslash; <b>' + fmt(avg) + '</b></span>');
   }

   data.plugins = (data.plugins || []).concat([chartCrosshairPlugin(mutedColor)]);
   theChart = new Chart(canvas, data);
}

//***************************************************************************
// Chart Dialog eines Text-Sensors (z.B. Status der Heizung)
//   die Abschnitte als farbiges Band über die ganze Höhe, Text im Abschnitt (textLaneSegments() /
//   drawTextLane() aus chart.js), Tooltip: Zustand mit Zeitraum, Fuß: Dauer je Zustand
//***************************************************************************

function drawChartDialogText(canvas, row, fact, key, colors)
{
   let segments = textLaneSegments(row.data || []);
   let sensor = allSensors[key];

   $('#chartDialogTitle').text(fact.usrtitle ? fact.usrtitle : (fact.title || row.title));
   $('#chartDialogCurrent').text(sensor && sensor.text ? sensor.text : '');

   let points = textSegmentPoints(segments);
   let span = points.length > 1 ? points[points.length-1].x - points[0].x : 0;

   let data = {
      type: 'line',
      data: {
         datasets: [{
            data: points,
            label: row.title,
            showLine: false,
            fill: false,
            pointRadius: 0,
            pointHoverRadius: 0
         }]
      },
      options: {
         animation: { duration: 0 },
         responsive: true,
         maintainAspectRatio: false,
         legend: { display: false },
         layout: { padding: { right: 8 } },
         hover: { mode: 'nearest', axis: 'x', intersect: false },
         tooltips: {
            mode: 'nearest',
            axis: 'x',
            intersect: false,
            backgroundColor: colors.tipBackground,
            titleFontColor: colors.fontColor,
            bodyFontColor: colors.fontColor,
            borderColor: colors.gridColor,
            borderWidth: 1,
            xPadding: 10,
            yPadding: 8,
            cornerRadius: 6,
            displayColors: false,
            callbacks: textSegmentTooltipCallbacks
         },
         scales: {
            xAxes: [{
               type: 'time',
               distribution: 'linear',
               time: {
                  unit: span > 2*24*60*60*1000 ? 'day' : 'hour',
                  displayFormats: { hour: 'HH:mm', day: 'DD.MM.' }
               },
               ticks: { autoSkip: true, autoSkipPadding: 30, padding: 6, maxRotation: 0, fontColor: colors.mutedColor },
               gridLines: { color: colors.gridColor, drawBorder: false, drawTicks: false, borderDash: [3,4] }
            }],
            yAxes: [{
               display: false,
               ticks: { min: 0, max: 1 }
            }]
         }
      },
      plugins: [textSegmentsPlugin(segments, 12)]
   };

   // Fuß: Dauer je Zustand im Zeitraum, die längste zuerst

   let states = {};

   segments.forEach(function(seg) {
      if (!states[seg.text])
         states[seg.text] = { text: seg.text, color: seg.color, ms: 0 };
      states[seg.text].ms += seg.t1 - seg.t0;
   });

   let html = Object.values(states).sort(function(a, b) { return b.ms - a.ms; }).map(function(st) {
      return '<span><i class="chartDialogDot" style="background-color:' + st.color + '"></i>'
         + $('<span></span>').text(st.text).html() + ' <b>' + textDurationShort(st.ms) + '</b></span>';
   }).join('');

   $('#chartDialogStats').html(html);

   theChart = new Chart(canvas, data);
}

function toKey(type, address)
{
   return type + ":0x" + address.toString(16).padStart(2, '0');
}

function parseBool(val)
{
   if ((typeof val === 'string' && (val.toLowerCase() === 'true' || val.toLowerCase() === 'yes' || val.toLowerCase() === 'ja')) || val === 1)
      return true;
   else if ((typeof val === 'string' && (val.toLowerCase() === 'false' || val.toLowerCase() === 'no' || val.toLowerCase() === 'nein')) || val === 0)
      return false;

   return null;
}

Number.prototype.pad = function(size)
{
  let s = String(this);
  while (s.length < (size || 2)) {s = "0" + s;}
  return s;
}

Date.prototype.toDatetimeLocal = function toDatetimeLocal()
{
   let date = this,
       ten = function (i) {
          return (i < 10 ? '0' : '') + i;
       },
       YYYY = date.getFullYear(),
       MM = ten(date.getMonth() + 1),
       DD = ten(date.getDate()),
       HH = ten(date.getHours()),
       II = ten(date.getMinutes()),
       SS = ten(date.getSeconds()),
       MS = date.getMilliseconds()
   ;

   return YYYY + '-' + MM + '-' + DD + 'T' +
      HH + ':' + II + ':' + SS; //  + ',' + MS;
};

Date.prototype.toDateLocal = function toDateLocal()
{
   let date = this,
       ten = function (i) {
          return (i < 10 ? '0' : '') + i;
       },
       YYYY = date.getFullYear(),
       MM = ten(date.getMonth() + 1),
       DD = ten(date.getDate())
   ;

   return YYYY + '-' + MM + '-' + DD;
};

Date.prototype.toTimeLocal = function toTimeLocal()
{
   let date = this,
       ten = function (i) {
          return (i < 10 ? '0' : '') + i;
       },
       HH = ten(date.getHours()),
       II = ten(date.getMinutes()),
       SS = ten(date.getSeconds())
   ;

   return HH + ':' + II; //  + ':' + SS;
};


function fileExist(url)
{
   let xhr = new XMLHttpRequest();
   xhr.open('HEAD', url, false);
   xhr.send();
   return xhr.status != "404";
}

function getTotalHeightOf(id)
{
   return $('#' + id).outerHeight();
}

// iOS home screen app: the menu is fixed (see base.css), the body padding follows its height
//  (infoBox, header, rebuilds); the container height calculations subtract the menu height anyway

function initFixedMenu()
{
   // navigator.standalone is the iOS specific flag, the media query the standard one

   if (!(navigator.standalone === true || window.matchMedia('(display-mode: standalone)').matches))
      return;

   document.body.classList.add('standalone');

   let menu = document.getElementById('menu');
   let apply = function() { document.body.style.paddingTop = $(menu).outerHeight(true) + 'px'; };

   new ResizeObserver(apply).observe(menu);
   apply();
}

function lNow()
{
   let currentDateTime = new Date();
   return currentDateTime.getTime() / 1000;
}

function changeFavicon(src)
{
   src = 'img/' + src;
   $('link[rel="shortcut icon"]').attr('href', src)
   $('link[rel="icon"]').attr('href', src)
   $('link[rel="apple-touch-icon"]').attr('href', src)
   $('link[rel="apple-touch-icon-precomposed"]').attr('href', src)
}

function isObjectEmpty(object)
{
   return Object.keys(object).length === 0 && object.constructor === Object;
}

function trim()
{
   return this.replace(/^\s\s*/, '').replace(/\s\s*$/, '');
}

function alterColor(rgb, type, percent)
{
   rgb = rgb.replace('rgb(', '').replace(')', '').split(',');

   let red = trim.call(rgb[0]);
   let green = trim.call(rgb[1]);
   let blue = trim.call(rgb[2]);

   if (type === "darken") {
      red = parseInt(red * (100 - percent) / 100, 10);
      green = parseInt(green * (100 - percent) / 100, 10);
      blue = parseInt(blue * (100 - percent) / 100, 10);
   }
   else {
      red = parseInt(red * (100 + percent) / 100, 10);
      green = parseInt(green * (100 + percent) / 100, 10);
      blue = parseInt(blue * (100 + percent) / 100, 10);
   }

   return 'rgb(' + red + ', ' + green + ', ' + blue + ')';
}

function confirmDialog(onConfirm, message, okBtn = 'Continue', cancelBtn = 'Cancel', input = null, okDefault = false)
{
   // the last button is the default one (ENTER, set at the start of main.js), okDefault: the okBtn

   let buttons = [
      { text: okBtn,
        click: function() {
           let value = $('#confirmInputValue').val();
           $(this).dialog('close');
           if (onConfirm) {
              if (!input)
                 onConfirm();
              else
                 onConfirm(value);
           }
        }
      },
      { text: cancelBtn,
        click: function() { $(this).dialog('close'); }
      }
   ];

   if (okDefault)
      buttons.reverse();

   var form = '<div>';

   if (!input) {
      form += '  <div class="dialog-content">' + message + '</div>';
   }
   else {
      form += '  <div class="dialog-content">' +
         '  <div>' + message + '<br/><br/>' +
         '  <div class="labelB1">' + input + '</div>' +
         '  <input id="confirmInputValue" class="rounded-border input"></input>' +
         '</div>'
   }

   form += '</div>';

   $(form).dialog({
      hide: "fade",
      width : "auto",
      modal: true,
      title: "CONFIRM",
      buttons: buttons,
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

//***************************************************************************
// Input Dialog - replacement of prompt(), onOk(value) only with a value
//   (trimmed, except for passwords), ENTER in the field is the ok button
//***************************************************************************

function inputDialog(onOk, title, label, value = '', okBtn = 'Ok', cancelBtn = 'Abbrechen', type = 'text')
{
   let input = $('<input></input>')
       .addClass('rounded-border input')
       .attr('type', type)
       .attr('autocomplete', type == 'password' ? 'new-password' : 'off')
       .css('width', '100%')
       .val(value);

   let form = $('<div></div>')
       .append($('<div></div>')
               .addClass('dialog-content')
               .append($('<div></div>')
                       .addClass('labelB1')
                       .text(label))
               .append(input));

   form.dialog({
      hide: 'fade',
      width: Math.min(400, $(window).width() - 20),
      modal: true,
      title: title,
      buttons: [
         { text: cancelBtn, click: function() { $(this).dialog('close'); } },
         { text: okBtn,
           click: function() {
              let v = input.val();
              if (type != 'password')
                 v = v.trim();
              $(this).dialog('close');
              if (v != '' && onOk)
                 onOk(v);
           }
         }
      ],
      focus: function() { input.focus().select(); },   // after the default focus on the last button
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

function isEmpty(s)
{
   return !s || s == '';
}

//***************************************************************************
// isNil - true for null and undefined only ("no value"), 0, '' and false
//  count as values. The loose == is intended, it treats null and undefined
//  as equal but does NOT convert numbers or strings to them:
//
//    0 == null           false
//    0 == undefined      false
//    null == undefined   true
//    0 == ''             true    (that's why isNil doesn't use !v)
//    0 === null          false
//    null === undefined  false
//
//  use isEmpty() for strings (not set or ''), isNil() for numbers/objects
//***************************************************************************

function isNil(v)
{
   return v == null;
}

//***************************************************************************
// Dialogs on phones
//   jQuery UI sizes and centers a dialog by the layout viewport ($(window).height()), on
//   iOS Safari this is higher than the visible area (tool bars), the button pane then ends
//   below the screen. Limit width / height to the visible viewport and center inside it.
//***************************************************************************

$.widget('ui.dialog', $.ui.dialog, {
   _size: function() {
      let vw = window.innerWidth - 8;
      let vh = window.innerHeight - 8;

      if (typeof this.options.width == 'number' && this.options.width > vw)
         this.options.width = vw;

      if (this.options.height == 'auto') {
         if (typeof this.options.maxHeight != 'number' || this.options.maxHeight > vh)
            this.options.maxHeight = vh;
      }
      else if (typeof this.options.height == 'number' && this.options.height > vh)
         this.options.height = vh;

      this._super();
   },

   _position: function() {
      this._super();

      // the default position (centered in the window) is corrected to the visible area,
      // dialogs with an own position (popup at a button, ...) are left alone

      if (!this.options.position || this.options.position.of !== window)
         return;

      let height = this.uiDialog.outerHeight();
      let top = $(window).scrollTop() + Math.max(2, Math.round((window.innerHeight - height) / 2));

      this.uiDialog.css('top', top + 'px');
   }
});

//***************************************************************************
// Load scripts / style sheets on demand (libraries needed rarely, e.g. the LUA editor)
//   each URL is loaded once, the scripts of one call in order
//***************************************************************************

//***************************************************************************
// Theme
//   the style sheet of config 'style' (stylesheet-<style>.css), switched without a
//   page reload; the new one is added and the old one removed after it is loaded
//   (no flash). The URL carries the content hash of the theme (meta 'webif-themes',
//   genindex.sh), a changed theme is loaded at once. index.html starts with
//   'stylesheet.css' (link of homectld), which may come from the browser cache
//   with the theme before a change.
//***************************************************************************

function applyTheme(style)
{
   let current = $('link.themeCss').last();

   if (!style || current.attr('data-theme') == style)
      return;

   let initial = !current.attr('data-theme');     // first config after the page load
   let link = document.createElement('link');

   link.rel = 'stylesheet';
   link.type = 'text/css';
   link.className = 'themeCss';
   let version = (($('meta[name="webif-themes"]').attr('content') || '').match(new RegExp('(?:^|,)' + style + ':([0-9a-f]+)')) || [])[1];

   link.href = 'stylesheet-' + style + '.css' + (version ? '?v=' + version : '');
   link.setAttribute('data-theme', style);

   link.onload = function() {
      $('link.themeCss').not(link).remove();

      // the gauges of the dashboard took their colors at creation

      if (!initial && currentPage == 'dashboard' && dashboards[actDashboard] != null)
         initDashboard();
   };

   current.after(link);
}

var loadedAssets = {};

function loadAssets(urls)
{
   let chain = Promise.resolve();

   urls.forEach(function(url) {
      chain = chain.then(function() {
         if (!loadedAssets[url]) {
            loadedAssets[url] = new Promise(function(resolve, reject) {
               let el = null;

               if (url.endsWith('.css')) {
                  el = document.createElement('link');
                  el.rel = 'stylesheet';
                  el.href = url;
               }
               else {
                  el = document.createElement('script');
                  el.src = url;
               }

               el.onload = resolve;
               el.onerror = function() {
                  delete loadedAssets[url];
                  reject(new Error(url));
               };

               document.head.appendChild(el);
            });
         }

         return loadedAssets[url];
      });
   });

   return chain;
}

//***************************************************************************
// Horizontal button strips (main tabs, dashboard tabs, setup menu)
//   the scrollbar is hidden, arrows at the edges show that there is more:
//   click scrolls, on touch devices swiping works anyway
//***************************************************************************

function initScrollStrip(id)
{
   let strip = document.getElementById(id);

   if (!strip)
      return;

   let right = strip.querySelector('.stripArrowRight');

   if (!right) {
      let left = $('<div></div>')
          .addClass('stripArrow stripArrowLeft mdi mdi-chevron-left')
          .click(function() { strip.scrollBy({ left: -Math.round(strip.clientWidth * 0.6), behavior: 'smooth' }); });

      right = $('<div></div>')
          .addClass('stripArrow stripArrowRight mdi mdi-chevron-right')
          .click(function() { strip.scrollBy({ left: Math.round(strip.clientWidth * 0.6), behavior: 'smooth' }); });

      $(strip).addClass('scrollStrip').prepend(left).append(right);
      strip.addEventListener('scroll', function() { updateScrollStrip(strip); }, { passive: true });

      if (window.ResizeObserver)
         new ResizeObserver(function() { updateScrollStrip(strip); }).observe(strip);
   }
   else
      strip.appendChild(right);       // buttons appended later -> the arrow stays the last

   updateScrollStrip(strip);
   setTimeout(function() { updateScrollStrip(strip); }, 300);    // once more after fonts / icons
}

function updateScrollStrip(strip)
{
   let max = strip.scrollWidth - strip.clientWidth;

   // the arrows take space (both or none, hidden ones stay invisible) - show them only if
   //   the strip scrolls, the decision is made with the current space, so it can't flap

   if (!strip.classList.contains('stripScrolls')) {
      if (max > 4) {
         strip.classList.add('stripScrolls');
         max = strip.scrollWidth - strip.clientWidth;
      }
   }
   else if (max <= 4)
      strip.classList.remove('stripScrolls');

   strip.classList.toggle('stripMoreLeft', strip.scrollLeft > 4);
   strip.classList.toggle('stripMoreRight', max > 4 && strip.scrollLeft < max - 4);
}
