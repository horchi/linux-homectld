/*
 *  vdr.js
 *
 *  (c) 2020-2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 */

// VDR page: the remote control is the one of the osd2web plugin (fb.html), it exists
//   only once (in osd2web) and is shown in an iframe via the proxy of homectld (vdrproxy.c).
//   Here only what osd2web can't do: selection of the VDR and power (Wake-on-LAN)

var vdrCurrent = null;         // the selected VDR { name, url, mac, powerOff }
var vdrOnline = false;
var vdrWakingSince = 0;
var vdrStateTimer = null;

const vdrPowerIcon = '<svg class="vdrIcon" viewBox="0 0 24 24" aria-hidden="true">' +
      '<path d="M12 3v8"/><path d="M6.3 6.8a8 8 0 1 0 11.4 0"/></svg>';

// config 'vdr' (ctStringSet): 'Name;Host:Port;MAC,...', the fields are recognized by their
//   content (like vdr.c), name and MAC are optional, 'OFF' allows the power off by the remote

function vdrList()
{
   let list = [];

   for (let entry of (config.vdr || '').split(',')) {
      let vdr = { name: '', url: '', mac: '', powerOff: false };
      let rest = [];

      for (let p of entry.split(';').map(s => s.trim()).filter(s => s != '')) {
         if (p.toUpperCase() == 'OFF')
            vdr.powerOff = true;
         else if (vdr.mac == '' && /^[0-9a-f]{2}([:-][0-9a-f]{2}){5}$/i.test(p))
            vdr.mac = p;
         else if (vdr.url == '' && /^[^:]+:[0-9]+$/.test(p))
            vdr.url = p;
         else
            rest.push(p);
      }

      if (vdr.url == '' && rest.length)
         vdr.url = rest.shift();

      if (rest.length)
         vdr.name = rest[0];

      if (vdr.name == '')
         vdr.name = vdr.url.split(':')[0];

      if (vdr.url != '')
         list.push(vdr);
   }

   return list;
}

function initVdr()
{
   $('#container').removeClass('hidden');

   const vdrs = vdrList();
   let selected = null;

   try { selected = localStorage.getItem(storagePrefix + 'Vdr'); } catch (e) {}

   vdrCurrent = vdrs.find(v => v.name == selected) || vdrs[0] || null;

   let select = '';

   for (const v of vdrs)
      select += '<option value="' + v.name + '"' + (v == vdrCurrent ? ' selected' : '') + '>' + v.name + '</option>';

   document.getElementById("container").innerHTML =
      '<div class="vdrContent">' +
      '  <div id="vdrBar" class="vdrBar">' +
      '    <span class="vdrSelectWrap' + (vdrs.length > 1 ? '' : ' vdrSingle') + '">' +
      '      <span id="vdrState" class="vdrState"></span>' +
      '      <select class="vdrSelect" onchange="vdrSelect(this.value)"' + (vdrs.length > 1 ? '' : ' disabled') + '>' + select + '</select>' +
      '    </span>' +
      '    <button type="button" id="vdrPower" class="vdrKey vdrRound vdrPower" title="Power" onclick="vdrPower()">' + vdrPowerIcon + '</button>' +
      '  </div>' +
      '  <iframe id="vdrFrame" class="vdrFrame" title="Fernbedienung"></iframe>' +
      '</div>';

   vdrConnect();

   // calc container size

   $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - sab - 15);
   window.onresize = function() {
      $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - sab - 15);
   };
}

function vdrHaptic()
{
   if (navigator.vibrate)
      navigator.vibrate(8);
}

//***************************************************************************
// Remote control of the selected VDR
//   osd2web is plain http, on a https WEBIF the browser blocks it (mixed content), therefore
//   the iframe goes by the proxy of homectld (vdrproxy.c). It needs the token of a user with
//   control rights, as cookie the browser sends it with all requests of the iframe
//***************************************************************************

function vdrSelect(name)
{
   vdrCurrent = vdrList().find(v => v.name == name) || null;

   try { localStorage.setItem(storagePrefix + 'Vdr', name); } catch (e) {}

   vdrConnect();
}

function vdrConnect()
{
   vdrDisconnect();

   const frame = document.getElementById('vdrFrame');

   if (!vdrCurrent || !frame)
      return;

   let token = '';

   try { token = localStorage.getItem(storagePrefix + 'Token') || ''; } catch (e) {}

   document.cookie = 'homectldVdr=' + encodeURIComponent(token) + '; path=/osd2web; SameSite=Strict' +
      (window.location.protocol == 'https:' ? '; Secure' : '');

   console.log("VDR: connecting", vdrCurrent.name, vdrCurrent.url);

   frame.src = '/osd2web/' + encodeURIComponent(vdrCurrent.name) + '/fb.html?name=' + encodeURIComponent(vdrCurrent.name);

   // the connection state is the one of the remote control (same origin by the proxy)

   vdrStateTimer = setInterval(vdrUpdateState, 1000);
   vdrUpdateState();
}

function vdrDisconnect()
{
   if (vdrStateTimer) {
      clearInterval(vdrStateTimer);
      vdrStateTimer = null;
   }

   const frame = document.getElementById('vdrFrame');

   if (frame)
      frame.src = 'about:blank';

   vdrOnline = false;
}

function vdrFrameWindow()
{
   const frame = document.getElementById('vdrFrame');

   try {
      return frame && frame.contentWindow && frame.contentWindow.vdrKeyPress ? frame.contentWindow : null;
   }
   catch (e) {
      return null;
   }
}

function vdrUpdateState()
{
   const fb = vdrFrameWindow();
   const online = !!(fb && fb.vdrOnline);

   if (online)
      vdrWakingSince = 0;

   vdrOnline = online;

   const waking = !vdrOnline && vdrWakingSince && Date.now() - vdrWakingSince < 120000;
   const state = vdrOnline ? 'online' : waking ? 'waking' : 'offline';
   const offLocked = vdrOnline && vdrCurrent && !vdrCurrent.powerOff;

   $('#vdrBar').attr('data-state', state);
   $('#vdrState').attr('title', state == 'online' ? 'verbunden' : waking ? 'wird geweckt ...' : 'nicht erreichbar');

   $('#vdrPower')
      .toggleClass('vdrPowerLocked', !!offLocked)
      .attr('title', offLocked ? 'Ausschalten nicht freigegeben (Option OFF)'
            : vdrOnline ? 'VDR ausschalten' : 'VDR einschalten (Wake-on-LAN)');
}

// power: offline -> wakeup by homectld (Wake-on-LAN), online -> 'Power' key by the remote control

function vdrPower()
{
   if (!vdrCurrent)
      return;

   vdrHaptic();

   if (vdrOnline) {
      if (!vdrCurrent.powerOff)
         return;

      confirmDialog(function() {
         const fb = vdrFrameWindow();

         if (fb)
            fb.vdrKeyPress('Power');

         socket.send({ "event" : "vdrwakeup", "object" : { "name" : vdrCurrent.name, "action" : "poweroff" } });   // for the log
      }, "VDR '" + vdrCurrent.name + "' ausschalten?", 'Ausschalten', 'Abbrechen');
      return;
   }

   socket.send({ "event" : "vdrwakeup", "object" : { "name" : vdrCurrent.name } });
   vdrWakingSince = Date.now();
   vdrUpdateState();
}
