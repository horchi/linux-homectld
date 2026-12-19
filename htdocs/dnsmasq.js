/*
 *  dnsmasq.js
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  Setup page 'dnsmasq' (admin only): the devices of the DHCP server dnsmasq, with fixed and dynamic
 *  addresses and when they were seen (styles in system.css); see dnsmasq.c
 */

var dnsmasq = null;                 // { now, since, ranges: [ ... ], devices: [ ... ] }
var dnsmasqFilter = '';
var dnsmasqShow = localStorage.getItem(storagePrefix + 'dnsmasqShow') || 'all';   // all, online, active, dynamic, blocked, old
var dnsmasqSort = localStorage.getItem(storagePrefix + 'dnsmasqSort') || 'ip';    // ip, name, lastseen

const dnsmasqOldDays = 14;          // not seen for this time -> 'lange nicht gesehen'

// event 'dnsmasq'

function dnsmasqReceived(obj)
{
   let first = !dnsmasq;
   dnsmasq = obj;

   if (currentPage != 'dnsmasq')
      return;

   if (first) {
      initDnsmasqPage();
      return;
   }

   // pushed once a minute after the alive check, keep the controls and the position

   let top = $('#container').scrollTop();
   updateDnsmasqList();
   $('#container').scrollTop(top);
}

// 10.0.0.9 < 10.0.0.10

function dnsmasqIpValue(ip)
{
   return (ip || '').split('.').reduce((value, part) => value * 256 + (parseInt(part) || 0), 0);
}

// a device never seen is old when the recording itself runs long enough

function dnsmasqIsOld(device)
{
   return !device.blocked && !device.active && !device.online && (device.lastseen || dnsmasq.since) < dnsmasq.now - dnsmasqOldDays * 86400;
}

function dnsmasqAge(time)
{
   let seconds = Math.max(0, dnsmasq.now - time);

   if (seconds < 3600)
      return 'vor ' + Math.round(seconds / 60) + ' min';

   if (seconds < 86400)
      return 'vor ' + Math.round(seconds / 3600) + ' h';

   let days = Math.round(seconds / 86400);

   return 'vor ' + days + (days == 1 ? ' Tag' : ' Tagen');
}

function dnsmasqTime(time)
{
   return new Date(time * 1000).toLocaleString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric', hour: '2-digit', minute: '2-digit' });
}

//***************************************************************************
// Page
//***************************************************************************

function initDnsmasqPage()
{
   showControlContainer();
   $('#container').removeClass('hidden');
   $('#container').empty().append($('<div></div>').attr('id', 'systemContainer').addClass('sysPage'));

   prepareSetupMenu();
   setupContainerHeight();

   let select = function(id, value, options, onChange) {
      let $select = $('<select></select>').attr('id', id).addClass('input rounded-border sysControl');

      for (let key in options)
         $select.append($('<option></option>').val(key).text(options[key]));

      return $select.val(value).on('change', function() { onChange($(this).val()); updateDnsmasqList(); });
   };

   $('#controlContainer')
      .empty()
      .append($('<div></div>').addClass('labelB1').text('Filter'))
      .append($('<input></input>')
              .attr('id', 'dnsmasqFilter')
              .attr('type', 'search')
              .attr('placeholder', 'Name, Alias, IP, MAC')
              .addClass('input rounded-border sysControl')
              .val(dnsmasqFilter)
              .on('input', function() { dnsmasqFilter = $(this).val(); updateDnsmasqList(); }))
      .append($('<div></div>').addClass('labelB1').text('Anzeigen'))
      .append(select('dnsmasqShow', dnsmasqShow,
                     { all: 'Alle', online: 'Online', active: 'Aktive Lease', dynamic: 'Dynamische', blocked: 'Gesperrte', old: 'Lange nicht gesehen' },
                     function(value) { dnsmasqShow = value; localStorage.setItem(storagePrefix + 'dnsmasqShow', value); }))
      .append($('<div></div>').addClass('labelB1').text('Sortierung'))
      .append(select('dnsmasqSort', dnsmasqSort,
                     { ip: 'IP', name: 'Name', lastseen: 'Zuletzt gesehen' },
                     function(value) { dnsmasqSort = value; localStorage.setItem(storagePrefix + 'dnsmasqSort', value); }))
      .append($('<div></div>').addClass('button-group-spacing'))
      .append($('<button></button>')
              .addClass('rounded-border tool-button mdi mdi-plus')
              .attr('title', 'Gerät mit fester Adresse anlegen')
              .text(' Hinzufügen')
              .click(function() { dnsmasqEdit({ add: true, fixed: false, macs: [], name: '', aliases: [] }); }))
      .append($('<button></button>')
              .addClass('rounded-border tool-button mdi mdi-refresh')
              .text(' Refresh')
              .click(function() { mainMenuSel('dnsmasq'); }));

   updateDnsmasqList();
}

// delete: the line of the configuration (fixed) resp. the record and the lease of a device with a dynamic address

function dnsmasqDelete(device)
{
   let title = $('<div></div>').text((device.name || '(ohne Name)') + ' (' + device.ip + ')').html();     // the name as text
   let hint = '';

   if (device.fixed)
      hint = '<br/><br/>Der Eintrag wird aus ' + $('<div></div>').text(device.file).html() + ' entfernt und dnsmasq neu gestartet.' +
         (device.aliases.length ? '<br/>Ebenfalls entfernt, Alias: ' + $('<div></div>').text(device.aliases.join(', ')).html() : '') +
         (device.active ? '<br/>Das Gerät ist gerade im Netz, es bekommt danach eine dynamische Adresse.' :
          device.online ? '<br/>Das Gerät antwortet gerade im Netz.' : '');
   else if (device.active)
      hint = '<br/><br/>Seine Lease wird freigegeben. Schläft das Gerät nur, erscheint es wieder, sobald es sich neu anmeldet.';

   confirmDialog(function() {
      socket.send({ 'event': 'dnsmasq', 'object': { 'action': 'delete', 'fixed': device.fixed, 'macs': device.macs,
                                                    'name': device.name, 'ip': device.ip } });
   }, 'Gerät \'' + title + '\' löschen?' + hint, 'Löschen', 'Abbrechen', null, true);
}

// block: the DHCP server ignores the device, its name and a fixed address are kept for the release

function dnsmasqBlock(device)
{
   let title = $('<div></div>').text((device.name || '(ohne Name)') + ' (' + device.macs.join(', ') + ')').html();     // the name as text
   let send = function() {
      socket.send({ 'event': 'dnsmasq', 'object': { 'action': 'block', 'block': !device.blocked, 'macs': device.macs, 'name': device.name } });
   };

   if (device.blocked) {
      confirmDialog(send, 'Gerät \'' + title + '\' freigeben?' +
                    (device.fixed ? '<br/><br/>Es bekommt wieder seine feste Adresse ' + $('<div></div>').text(device.ip).html() + '.' : ''),
                    'Freigeben', 'Abbrechen', null, true);
      return;
   }

   let randomMac = device.macs.some(function(mac) { return '26ae'.includes(mac.charAt(1)); });        // locally administered

   confirmDialog(send, 'Gerät \'' + title + '\' sperren?<br/><br/>Es bekommt keine Adresse mehr.' +
                 (device.active ? '<br/>Die jetzige behält es ' + (device.expires ? 'längstens bis ' + dnsmasqTime(device.expires) : 'bis zur nächsten Anmeldung') + '.' : '') +
                 '<br/>Das WLAN und Geräte mit selbst eingestellter IP sind damit nicht gesperrt.' +
                 (randomMac ? '<br/>Das Gerät benutzt eine zufällige MAC, ändert es sie, gilt die Sperre nicht mehr.' : ''),
                 'Sperren', 'Abbrechen', null, true);
}

function dnsmasqIpValue(ip)
{
   return ip.split('.').reduce(function(value, part) { return value * 256 + Number(part); }, 0);
}

function dnsmasqIsDynamicIp(ip)
{
   let value = dnsmasqIpValue(ip);

   return dnsmasq.ranges.some(function(r) { return r.to && value >= dnsmasqIpValue(r.from) && value <= dnsmasqIpValue(r.to); });
}

// suggestion for a device of the dynamic range: the first free address behind it

function dnsmasqNextFreeIp()
{
   let end = Math.max(0, ...dnsmasq.ranges.filter(function(r) { return r.to; }).map(function(r) { return dnsmasqIpValue(r.to); }));

   return dnsmasq.free.find(function(ip) { return dnsmasqIpValue(ip) > end; }) || dnsmasq.free[0] || '';
}

// dialog for the name, the IP and the aliases of a device
//   with a dynamic address: makes it a fixed one outside of the dynamic range
//   add: a new device, its MAC is entered

function dnsmasqEdit(device)
{
   let ip = device.add ? '' : device.fixed ? device.ip : device.leaseip || device.onlineip || device.ip;
   let randomMac = device.macs.some(function(mac) { return '26ae'.includes(mac.charAt(1)); });        // locally administered
   let suggestion = device.fixed ? device.name : device.name.replace(/[^A-Za-z0-9-]+/g, '-').replace(/^-+|-+$/g, '');

   let field = function(id, label, value, placeholder) {
      return $('<div></div>')
         .append($('<div></div>').addClass('labelB1').text(label))
         .append($('<input></input>').attr('id', id).attr('type', 'text').attr('autocomplete', 'off').attr('placeholder', placeholder)
                 .addClass('rounded-border input dnsmasqInput').val(value));
   };

   let $ip = field('dnsmasqEditIp', 'IP', device.fixed || (ip && !dnsmasqIsDynamicIp(ip)) ? ip : dnsmasqNextFreeIp(), '');
   let $input = $ip.find('input');
   $('<div></div>').addClass('dnsmasqIpRow').insertAfter($input).append($input).append(dnsmasqIpPicker($input));

   let hint = function(text) { return $('<div></div>').addClass('dnsmasqHint').text(text); };
   let $error = $('<div></div>').addClass('dnsmasqConflict');

   let $form = $('<div></div>')
       .append($('<div></div>').addClass('dialog-content')
               .append(device.add ? field('dnsmasqEditMac', 'MAC', '', 'z.B. 12:34:56:78:9a:bc') :
                       $('<div></div>').text((device.fixed ? '' : ip + ' - ') + device.macs.join(', ')))
               .append(field('dnsmasqEditName', 'Name', suggestion, 'z.B. wohnzimmer-tv'))
               .append($ip)
               .append(field('dnsmasqEditAliases', 'Aliase (optional)', device.aliases.join(', '), 'durch Komma getrennt'))
               .append(device.active || device.online ?
                       hint('Eine neue IP übernimmt das Gerät erst, wenn es seine Lease erneuert oder sich neu verbindet.') : null)
               .append(randomMac ?
                       hint('Das Gerät benutzt eine zufällige MAC (Private WLAN-Adresse). Ändert es sie, gilt die feste Adresse nicht mehr.') : null)
               .append($error));

   $form.dialog({
      hide: 'fade',
      width: 'auto',
      modal: true,
      title: device.add ? 'Gerät hinzufügen' : device.fixed ? 'Gerät bearbeiten' : 'Feste Adresse',
      open: function() { $(device.add ? '#dnsmasqEditMac' : '#dnsmasqEditName').focus().select(); },
      buttons: {                                   // the last one is the default
         'Abbrechen': function() { $(this).dialog('close'); },
         'Speichern': function() {
            let name = $('#dnsmasqEditName').val().trim();
            let newIp = $('#dnsmasqEditIp').val().trim();
            let aliases = $('#dnsmasqEditAliases').val().split(/[\s,]+/).filter(Boolean);
            let error = '';

            if (device.add) {
               let mac = $('#dnsmasqEditMac').val().trim().toLowerCase().replace(/-/g, ':');
               let known = dnsmasq.devices.find(function(d) { return (d.fixed || d.blocked) && d.macs.includes(mac); });

               device.macs = [ mac ];

               if (!/^([0-9a-f]{2}:){5}[0-9a-f]{2}$/.test(mac))
                  error = 'Bitte eine gültige MAC eingeben, z.B. 12:34:56:78:9a:bc';
               else if (known)
                  error = 'Die MAC gehört bereits zu \'' + (known.name || known.ip) + '\'' + (known.blocked ? ' (gesperrt)' : '');
            }

            error = error || dnsmasqNameError(device, [ name ].concat(aliases)) || dnsmasqIpError(device, newIp);

            $error.text(error);

            if (error)
               return;

            if (!device.fixed)
               socket.send({ 'event': 'dnsmasq', 'object': { 'action': 'fix', 'mac': device.macs[0], 'name': name, 'ip': newIp, 'aliases': aliases } });
            else if (name != device.name || newIp != device.ip || aliases.join() != device.aliases.join())
               socket.send({ 'event': 'dnsmasq', 'object': { 'action': 'edit', 'macs': device.macs, 'oldname': device.name, 'oldip': device.ip,
                                                             'name': name, 'ip': newIp, 'aliases': aliases } });
            $(this).dialog('close');
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

// button beside the IP with a native select over it, like the sensor picker of the HTML widgets

function dnsmasqIpPicker($input)
{
   let $sel = $('<select></select>')
       .addClass('htmlParamPickerSelect')
       .attr('title', 'Freie Adresse auswählen')
       .append($('<option></option>').val('').text('- ' + dnsmasq.free.length + ' freie Adressen -'));

   for (let ip of dnsmasq.free)
      $sel.append($('<option></option>').val(ip).text(ip));

   $sel.on('change', function() {
      if ($(this).val() != '')
         $input.val($(this).val());
      $(this).val('');
   });

   return $('<span></span>')
      .addClass('htmlParamPicker mdi mdi-format-list-bulleted rounded-border')
      .append($sel);
}

// the daemon checks it too (and the names of the /etc/hosts), here to keep the dialog open

function dnsmasqNameError(device, names)
{
   let namesOf = function(d) { return d.fixed ? [ d.name ].concat(d.aliases).map(function(n) { return n.toLowerCase(); }) : []; };
   let own = namesOf(device);
   let used = [];

   // the page may have been updated since the dialog was opened, therefore compare the names instead of the object

   for (let d of dnsmasq.devices)
      used = used.concat(namesOf(d).filter(function(n) { return !own.includes(n); }));

   for (let name of names) {
      if (!name)
         return 'Bitte einen Namen eingeben';

      if (!own.includes(name.toLowerCase()) && !/^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$/i.test(name))
         return '\'' + name + '\' ist ungültig, erlaubt sind Buchstaben, Ziffern und \'-\'';

      if (used.includes(name.toLowerCase()))
         return '\'' + name + '\' ist bereits vergeben';

      used.push(name.toLowerCase());
   }

   return '';
}

function dnsmasqIpError(device, ip)
{
   if (device.fixed && ip == device.ip)
      return '';

   if (!/^(\d{1,3}\.){3}\d{1,3}$/.test(ip) || ip.split('.').some(function(part) { return part > 255 || part != String(Number(part)); }))
      return '\'' + ip + '\' ist keine gültige IP';

   if (dnsmasqIsDynamicIp(ip))
      return ip + ' liegt im dynamischen Bereich';

   let other = dnsmasq.devices.find(function(d) { return d.macs.join() != device.macs.join() && ((d.fixed && d.ip == ip) || (d.active && d.leaseip == ip)); });

   return other ? ip + ' gehört bereits zu \'' + (other.name || other.macs[0]) + '\'' : '';
}

function updateDnsmasqList()
{
   let $page = $('#systemContainer').empty();

   if (!dnsmasq) {
      $page.text('wird geladen ...');
      return;
   }

   let pill = function(text, cls = '') {
      return $('<span></span>').addClass('sysPill ' + cls).text(text);
   };

   let tile = function(icon, value, label, sub) {
      return $('<div></div>').addClass('sysTile')
         .append($('<div></div>').addClass('sysTileIcon mdi ' + icon))
         .append($('<div></div>').addClass('sysTileText')
                 .append($('<div></div>').addClass('sysTileValue').text(value))
                 .append($('<div></div>').addClass('sysTileLabel').text(label))
                 .append(sub ? $('<div></div>').addClass('sysTileSub').text(sub) : null));
   };

   // a missing one as placeholder, keeps the icons in columns

   let button = function(show, icon, color, title, action) {
      let $button = $('<button></button>').attr('type', 'button').addClass('iconButton ' + color)
          .append($('<span></span>').addClass('mdi ' + icon));

      return show ? $button.attr('title', title).click(action) : $button.addClass('iconButtonSpace').attr('tabindex', -1);
   };

   let devices = dnsmasq.devices;
   let filter = dnsmasqFilter.trim().toLowerCase();

   let shown = devices.filter(function(d) {
      if ((dnsmasqShow == 'online' && !d.online) || (dnsmasqShow == 'active' && !d.active) || (dnsmasqShow == 'dynamic' && (d.fixed || d.blocked)) ||
          (dnsmasqShow == 'blocked' && !d.blocked) || (dnsmasqShow == 'old' && !dnsmasqIsOld(d)))
         return false;

      return [ d.name, d.ip, d.leaseip ].concat(d.macs, d.aliases).some(function(text) { return text.toLowerCase().includes(filter); });
   });

   shown.sort(function(a, b) {
      if (dnsmasqSort == 'name' && a.name != b.name)
         return !a.name - !b.name || a.name.localeCompare(b.name, 'de', { sensitivity: 'base' });     // without a name at the end

      if (dnsmasqSort == 'lastseen' && a.online != b.online)
         return b.online - a.online;

      if (dnsmasqSort == 'lastseen' && !a.online && a.lastseen != b.lastseen)
         return b.lastseen - a.lastseen;

      return dnsmasqIpValue(a.ip) - dnsmasqIpValue(b.ip);
   });

   // the dynamic ranges: addresses in use

   let ranges = dnsmasq.ranges.filter(function(r) { return r.to; });
   let used = 0, size = 0;

   for (let r of ranges) {
      let from = dnsmasqIpValue(r.from), to = dnsmasqIpValue(r.to);
      size += to - from + 1;
      used += devices.filter(function(d) { return d.active && dnsmasqIpValue(d.leaseip) >= from && dnsmasqIpValue(d.leaseip) <= to; }).length;
   }

   let $tiles = $('<div></div>').addClass('sysTiles')
       .append(dnsmasq.state != 'active' ?
               tile('mdi-alert-outline', 'dnsmasq läuft nicht', 'DHCP und DNS ausgefallen',
                    'Zustand: ' + (dnsmasq.state || 'unbekannt')).addClass('sysTileAlert') : null)
       .append(tile('mdi-pin-outline', devices.filter(function(d) { return d.fixed; }).length, 'Geräte mit fester IP'))
       .append(tile('mdi-lan-connect', devices.filter(function(d) { return d.online; }).length, 'Geräte online',
                    devices.filter(function(d) { return d.active; }).length + ' aktive Leases'))
       .append(tile('mdi-ip-network-outline', ranges.length ? used + ' / ' + size : 'aus', 'dynamischer Bereich belegt',
                    ranges.map(function(r) { return r.from + ' - ' + r.to; }).join(', ')))
       .append(tile('mdi-clock-alert-outline', devices.filter(dnsmasqIsOld).length, 'lange nicht gesehen',
                    'über ' + dnsmasqOldDays + ' Tage, Aufzeichnung seit ' + new Date(dnsmasq.since * 1000).toLocaleDateString('de-DE')));

   // all texts (names sent by the devices!) are set as text, not as HTML

   let $tbody = $('<tbody></tbody>');

   for (let d of shown) {
      let $ip = $('<td></td>').addClass('dnsmasqIp').text(d.ip || d.leaseip);
      let current = d.onlineip || d.leaseip;

      if (d.ip && current && d.ip != current)
         $ip.append($('<div></div>').addClass('sysSub').text('aktuell ' + current));

      if (d.othermac)
         $ip.append($('<div></div>').addClass('sysSub dnsmasqConflict').text('belegt von ' + d.othermac)
                    .attr('title', 'Unter dieser Adresse antwortet ein anderes Gerät'));

      let $seen = $('<td></td>').addClass('dnsmasqSeen');

      if (d.online)
         $seen.append($('<div></div>').text('online'));
      else if (d.lastseen)
         $seen.append($('<div></div>').text(dnsmasqAge(d.lastseen)))
              .append($('<div></div>').addClass('sysSub').text(dnsmasqTime(d.lastseen)));
      else
         $seen.append($('<div></div>').addClass('sysSub').text('noch nie'));

      $tbody.append($('<tr></tr>')
                    .toggleClass('sysOff', !d.active && !d.online)
                    .append($('<td></td>').addClass('sysDotCell')
                            .append($('<span></span>').addClass('sysDot ' + (d.online ? 'sysOk' : d.active ? 'dnsmasqLease' : ''))
                                    .attr('title', d.online ? 'online' : d.active ? 'aktive Lease, antwortet nicht (z.B. im Ruhezustand)' : 'antwortet nicht, keine Lease')))
                    .append($('<td></td>')
                            .append($('<div></div>').addClass('sysName').text(d.name || '(ohne Name)'))
                            .append(d.aliases.length ? $('<div></div>').addClass('sysSub').attr('title', 'Alias').text(d.aliases.join(', ')) : null))
                    .append($ip)
                    .append($('<td></td>').addClass('wifiMac wifiHideSmall').append(d.macs.map(function(mac) { return $('<div></div>').text(mac); })))
                    .append($('<td></td>').addClass('wifiHideSmall')
                            .append(pill(d.blocked ? 'gesperrt' : d.fixed ? 'fest' : 'dynamisch', d.blocked ? 'sysFail' : d.fixed ? 'sysEnabled' : '')
                                    .attr('title', d.file ? d.file + ', Zeile ' + d.line : '')))
                    .append($seen)
                    .append($('<td></td>').addClass('wifiHideSmall dnsmasqSeen')
                            .text(d.active ? (d.expires ? dnsmasqTime(d.expires) : 'unbegrenzt') : ''))
                    .append($('<td></td>').addClass('wifiActions')
                            .append(button(!d.blocked, d.fixed ? 'mdi-lead-pencil' : 'mdi-pin-outline', d.fixed ? '' : 'iconBlue',
                                           d.fixed ? 'Gerät bearbeiten' : 'Feste Adresse vergeben', function() { dnsmasqEdit(d); }))
                            .append(button(d.macs.length, d.blocked ? 'mdi-lock-outline' : 'mdi-lock-open-variant-outline', d.blocked ? 'iconRed' : '',
                                           d.blocked ? 'Gesperrt - Gerät freigeben' : 'Gerät sperren', function() { dnsmasqBlock(d); }))
                            .append(button(!d.blocked && (d.fixed || !d.online),                  // a present dynamic one would come back at once
                                           'mdi-trash-can-outline', 'iconRed', 'Gerät löschen', function() { dnsmasqDelete(d); }))));
   }

   if (!shown.length)
      $tbody.append($('<tr></tr>').append($('<td></td>').attr('colspan', 8).addClass('sysEmpty').text('Keine Geräte für den Filter')));

   let $head = $('<tr></tr>').append($('<td></td>').addClass('sysDotCell'));

   for (let c of [ [ 'Name' ], [ 'IP' ], [ 'MAC', 'wifiHideSmall' ], [ 'Adresse', 'wifiHideSmall' ], [ 'Zuletzt gesehen' ], [ 'Lease bis', 'wifiHideSmall' ], [ '', 'dnsmasqActionsCol' ] ])
      $head.append($('<td></td>').addClass(c[1] || '').text(c[0]));

   $page.append($('<div></div>').addClass('sysPageHead')
                .append($('<span></span>').addClass('mdi mdi-ip-network-outline'))
                .append($('<span></span>').text('dnsmasq'))
                .append($('<span></span>').addClass('sysCount').text(shown.length + ' / ' + devices.length)))
        .append($tiles)
        .append($('<div></div>').addClass('sysTableWrap')
                .append($('<table></table>').addClass('tableMultiCol sysTable sysServices wifiTable')
                        .append($('<thead></thead>').append($head))
                        .append($tbody)));
}
