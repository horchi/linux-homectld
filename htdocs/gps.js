/*
 *  gps.js
 *
 *  (c) 2020-2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  Page 'Map': live position of the GPS sensor, recording of tours, fuel stops
 *  and display of recorded tours.
 *
 *  Views:  'live'  - the map follows the live position
 *          'sat'   - dish alignment: the map with the live position, the bearing to the TV satellite
 *                    (config 'gpsSatLongitude') and the vehicle axis (sensor GPS:0x0b 'Heading', the
 *                    course of the last movement), azimuth / elevation / skew, the angle relative to
 *                    the vehicle and the text of the DVB signal monitor (script sensor dvb-signal.sh)
 *          'tours' - the recorded tours: names in the control panel (left), details and the
 *                    event list of the selected tour on the right (show on map, edit, delete)
 *          'tour'  - a recorded tour on the map
 *
 *  Events of a tour (fuel stops, toll, pauses, night stops, notes) are entered while the tour
 *  is active (buttons in the tool bar), each with the current position. The automatic pauses
 *  (standstill) are recorded by the daemon as 'halt' with begin and end. Together with the
 *  odometer at start / end (asked on start / stop, editable with the name) the costs and the
 *  fuel consumption are calculated by the daemon.
 *
 *  Ferry: the button 'Fähre' starts it (event 'ferry'), the same button ends it. The part of the
 *  route on the ferry is drawn in its own color, without recorded points (no GPS in the hold or
 *  homectld down) begin and end are connected by a dashed line.
 *
 *  Trips ('trips' view): a journey brackets the tours and the events outside of a tour by its time
 *  range (tours starting within it, standalone fuel stops and costs). While a trip is active and no
 *  tour is recorded the tool bar offers fuel stop, toll, night stop and note as standalone events.
 *  The details show the tours, all fuel stops and costs and the totals (costs by kind, consumption).
 */

var gpsView = localStorage.getItem(storagePrefix + 'gpsView') || 'live';   // 'live' | 'tours' | 'tour' - the tab survives a reload
var gpsTours = null;         // event 'gpstours': { active, tours, minDistance, pauseAfter }
var gpsShownTour = null;     // event 'gpstourpoints' of the displayed tour
var gpsFuelList = null;      // event 'gpsfuellist' - all fuel stops (tours and standalone) with the consumption chain
var gpsLivePoints = [];      // live positions received in this session (L.LatLng)
var gpsLastPosition = null;  // the last live position (also below the live min distance)
var gpsSatReverse = localStorage.getItem(storagePrefix + 'gpsSatReverse') == '1';   // parked in reverse: vehicle axis + 180°
var gpsLiveMinDistance = 10; // [m] a live point is added when moved at least this distance
var gpsSelectedTour = parseInt(localStorage.getItem(storagePrefix + 'gpsSelectedTour')) || null;   // tour shown in the 'tours' view (details / events)
var gpsFocusEvent = null;    // event id to center on the map once the tour points arrived (click in the event list)
var gpsTourEvents = {};      // event 'gpstourevents': events and totals by tour id
var gpsFerryColor = '#00838f';   // the route on a ferry
var gpsTrips = null;         // event 'gpstrips': { active, trips }
var gpsTripDetails = {};     // event 'gpstrip': tours, costs and totals by trip id
var gpsSelectedTrip = parseInt(localStorage.getItem(storagePrefix + 'gpsSelectedTrip')) || null;   // trip shown in the 'trips' view
var gpsTripEventTypes = ['fuel', 'toll', 'night', 'camping', 'note'];   // events outside of a tour within a trip

// event types: label, icon (mdi), which input fields the dialog offers

var gpsEventTypes = {
   'fuel':  { label: 'Tankstopp',  icon: 'mdi-gas-station',   color: '#d32f2f', fields: ['amount', 'full', 'price', 'odometer', 'note'] },
   'toll':  { label: 'Maut',       icon: 'mdi-boom-gate',     color: '#f57c00', fields: ['price', 'note'] },
   'pause': { label: 'Pause',      icon: 'mdi-coffee',        color: '#1976d2', fields: ['price', 'note'] },
   'night': { label: 'Nachtstopp', icon: 'mdi-weather-night', color: '#512da8', fields: ['price', 'note'] },
   'camping': { label: 'Camping',  icon: 'mdi-tent',          color: '#2e7d32', fields: ['price', 'note'] },   // camp site / pitch fee
   'note':  { label: 'Hinweis',    icon: 'mdi-note-text',     color: '#455a64', fields: ['note'] },
   'ferry': { label: 'Fähre',      icon: 'mdi-ferry',         color: '#00838f', fields: ['price', 'note'] },   // begin by the button, end by the same button (action 'ferryend')
   'halt':  { label: 'Stillstand', icon: 'mdi-pause-circle-outline', color: '#78909c', fields: ['note'] }   // by the daemon (automatic pause), only the note is editable
};

mapManager = {
   map: null,
   routeLine: null,
   ferryLayer: null,           // the parts of a tour on a ferry
   pointsLayer: null,          // historic points (circle markers)
   eventsLayer: null,          // the events of the shown tour (fuel, toll, ...)
   eventMarkers: {},           // their markers by event id
   currentLocationMarker: null,
   isTrackingActive: true,     // live view: the map follows the live position
   isTourTrackingActive: localStorage.getItem(storagePrefix + 'gpsTourFollow') == '1',   // tour view of the active tour: follow the live position
   autoMove: false,            // a programmatic pan is running (not a user interaction)
   buttonControl: null,

   init() {
      this.map = L.map('map', {
         fadeAnimation: false,
         zoomControl: false,           // own zoom buttons in the button column on the right (gpsZoomButtons)
         attributionControl: false     // deaktiviert das leaflet element unten rechts
      }).setView([50.1109, 8.6821], 2);

      if (navigator.onLine) {
         L.tileLayer('https://tile.openstreetmap.de/{z}/{x}/{y}.png', {
            attribution: '© OpenStreetMap',
            maxZoom: 19                // the tile server serves 19, Leaflet's default is 18
         }).addTo(this.map);
      }

      this.routeLine = L.polyline([], {
         color: '#0066cc',
         weight: 5,
         opacity: 0.85
      }).addTo(this.map);

      this.ferryLayer = L.layerGroup().addTo(this.map);
      this.pointsLayer = L.layerGroup().addTo(this.map);
      this.eventsLayer = L.layerGroup().addTo(this.map);
      this.satLayer = L.layerGroup().addTo(this.map);      // bearing lines of the 'sat' view

      // dragging the map stops following, zooming (buttons, wheel, pinch) does not: after a zoom the
      // position is centered again (a pinch zooms around the fingers and shifts the view)

      this.map.on('dragstart', () => {
         if (this.following())
            this.setFollow(false);
      });

      this.map.on('zoomend', () => {
         if (this.following() && !this.autoMove)
            this.followCurrent();
      });

      L.control.scale({ metric: true, imperial: false, position: 'bottomright' }).addTo(this.map);   // scale bar

      this.createTrackingButton();
      gpsCenterControl(this.map, () => this.centerView());
      gpsMapButton(this.map, 'mdi-format-list-bulleted', 'zurück zur Tourenliste', () => gpsShowTours());
      gpsZoomButtons(this.map);

      // CSS Maße des DIVs sofort neu berechnen

      setTimeout(() => {
         this.map.invalidateSize();
      }, 100); // 100ms Verzögerung gibt dem Browser Zeit für das Layout
   },

   createTrackingButton() {
      const CustomControl = L.Control.extend({
         options: { position: 'topright' },
         onAdd: () => {
            const btn = L.DomUtil.create('button', 'live-tracking-control');
            this.buttonControl = btn;
            this.updateButtonUI();

            L.DomEvent.on(btn, 'click', (e) => {
               L.DomEvent.stopPropagation(e); // Verhindert Klick-Event auf der Karte

               // live view: start following, tour view: toggle

               this.setFollow(gpsView == 'live' ? true : !this.isTourTrackingActive);

               // Sofort zum letzten bekannten Punkt springen, falls vorhanden

               if (this.following())
                  this.followLast();
            });
            return btn;
         }
      });
      this.map.addControl(new CustomControl());
   },

   // 'Zentrieren': the whole route (live or tour) into view, with a single point that one

   centerView() {
      let points = this.routeLine.getLatLngs();

      if (gpsView == 'sat' && gpsLastPosition) {
         this.map.setView(gpsLastPosition, Math.max(this.map.getZoom(), 17));
         return;
      }

      if (points.length >= 2)
         this.map.fitBounds(this.routeLine.getBounds(), { padding: [30, 30], maxZoom: 17 });
      else if (this.currentLocationMarker)
         this.map.setView(this.currentLocationMarker.getLatLng(), Math.max(this.map.getZoom(), 15));
      else if (points.length)
         this.map.setView(points[0], Math.max(this.map.getZoom(), 15));
   },

   // following the live position: live view, or the map of the tour being recorded

   isTourLive() {
      return gpsView == 'tour' && gpsShownTour && gpsTours && gpsTours.active && gpsTours.active.id == gpsShownTour.id;
   },

   following() {
      if (gpsView == 'live')
         return this.isTrackingActive;

      return this.isTourLive() && this.isTourTrackingActive;
   },

   setFollow(on) {
      if (gpsView == 'live')
         this.isTrackingActive = on;
      else {
         this.isTourTrackingActive = on;
         localStorage.setItem(storagePrefix + 'gpsTourFollow', on ? '1' : '0');
      }

      this.updateButtonUI();
   },

   // pan to a position without stopping the following by the own 'movestart'

   follow(latLng, zoom) {
      this.autoMove = true;

      if (zoom != null)
         this.map.setView(latLng, zoom, { animate: false });
      else
         this.map.panTo(latLng, { animate: false });

      this.autoMove = false;
   },

   followLast() {
      const points = this.routeLine.getLatLngs();

      if (this.currentLocationMarker)
         this.follow(this.currentLocationMarker.getLatLng(), Math.max(this.map.getZoom(), 15));
      else if (points.length > 0)
         this.follow(points[points.length - 1], Math.max(this.map.getZoom(), 15));
   },

   // center the position at the current zoom (after a zoom by the user)

   followCurrent() {
      const points = this.routeLine.getLatLngs();

      if (this.currentLocationMarker)
         this.follow(this.currentLocationMarker.getLatLng());
      else if (points.length > 0)
         this.follow(points[points.length - 1]);
   },

   updateButtonUI() {
      if (!this.buttonControl) return;

      // the follow button belongs to the live view and to the map of the tour being recorded

      let visible = gpsView == 'live' || this.isTourLive();   // not in the 'sat' view: the vehicle stands

      this.buttonControl.style.display = visible ? '' : 'none';

      if (!visible)
         return;

      if (this.following()) {
         this.buttonControl.innerHTML = gpsView == 'live' ? '● Live-Tracking aktiv' : '● Live-Verfolgung aktiv';
         this.buttonControl.classList.add('live-tracking-active');
      } else {
         this.buttonControl.innerHTML = gpsView == 'live' ? '🔄 Tracking pausiert (Klicken zum Folgen)' : '🔄 Live-Verfolgung (Klicken zum Folgen)';
         this.buttonControl.classList.remove('live-tracking-active');
      }
   },

   clear() {
      this.routeLine.setLatLngs([]);
      this.ferryLayer.clearLayers();
      this.pointsLayer.clearLayers();
      this.eventsLayer.clearLayers();
      this.satLayer.clearLayers();
      if (this.currentLocationMarker) {
         this.map.removeLayer(this.currentLocationMarker);
         this.currentLocationMarker = null;
      }
   },

   addHistoryPoint(latLng) {
      L.circleMarker(latLng, {
         radius: 4,
         fillColor: '#33a2ff', // Soft historical light-blue
         fillOpacity: 0.7,
         color: '#0066cc',
         weight: 1,
         className: 'map-point'
      }).addTo(this.pointsLayer);
   },

   // the current position as motorhome symbol (mdi-rv-truck in a pulsing ring)

   setCurrentLocation(latLng) {
      if (!this.currentLocationMarker) {
         let icon = L.divIcon({ className: 'gpsVehicleMarker', html: '<span class="mdi mdi-rv-truck current-location"></span>',
                                iconSize: [32, 32], iconAnchor: [16, 16] });

         this.currentLocationMarker = L.marker(latLng, { icon: icon, zIndexOffset: 1000, interactive: false, opacity: gpsView == 'sat' ? 0 : 1 }).addTo(this.map);
      }
      else
         this.currentLocationMarker.setLatLng(latLng);
   },

   // the 'sat' view shows the vehicle as outline instead (the symbol would hide its orientation)

   showVehicleMarker(visible) {
      if (this.currentLocationMarker)
         this.currentLocationMarker.setOpacity(visible ? 1 : 0);
   },

   // live view: redraw all live points of this session

   showLive(points) {
      this.clear();
      this.routeLine.setStyle({ color: '#0066cc' });

      if (!points.length) {
         this.updateButtonUI();
         return;
      }

      for (let i = 0; i < points.length - 1; i++)
         this.addHistoryPoint(points[i]);

      this.routeLine.setLatLngs(points.length == 1 ? [points[0], points[0]] : points);
      this.setCurrentLocation(points[points.length - 1]);
      this.follow(points[points.length - 1], Math.max(this.map.getZoom(), 15));
      this.updateButtonUI();
   },

   addLivePoint(latLng, first) {
      if (first) {
         this.routeLine.setLatLngs([latLng, latLng]);
         this.follow(latLng, 15);
         this.setCurrentLocation(latLng);
         return;
      }

      // den alten Standort in die Historie überführen, den Live-Marker verschieben

      if (this.currentLocationMarker)
         this.addHistoryPoint(this.currentLocationMarker.getLatLng());

      this.routeLine.addLatLng(latLng);
      this.setCurrentLocation(latLng);

      if (gpsView == 'live' && this.isTrackingActive)
         this.follow(latLng);
   },

   // 'sat' view: the bearing to the satellite (75 m, dashed, arrow with the azimuth at its end) and the
   //  vehicle axis (solid, the heading of the last movement)

   showSatLines(pos, azimuth, heading) {
      this.satLayer.clearLayers();

      let end = gpsDestination(pos, azimuth, 75);
      let line = { color: '#2177AD', weight: 2, opacity: 0.9, dashArray: '6 6' };
      let head = { color: '#2177AD', weight: 2, opacity: 0.9 };

      L.polyline([pos, end], line).addTo(this.satLayer);
      L.polyline([gpsDestination(end, azimuth + 155, 5), end, gpsDestination(end, azimuth - 155, 5)], head).addTo(this.satLayer);
      L.tooltip({ permanent: true, direction: 'right', className: 'gpsSatLabel' })
         .setLatLng(end).setContent('Satellit ' + Math.round(azimuth) + '°').addTo(this.satLayer);

      if (heading != null) {
         L.polyline([gpsDestination(pos, heading + 180, 20), gpsDestination(pos, heading, 60)], { color: '#2177AD', weight: 2, opacity: 0.8 })
            .bindTooltip('Fahrzeug ' + Math.round(heading) + '°', { permanent: true, direction: 'top', className: 'gpsSatLabel' })
            .addTo(this.satLayer);
      }

      // the motorhome as outline (7 x 2.3 m, nose forward), the GPS position as its center;
      //  blue with a known heading, gray (pointing north) without one

      let known = heading != null;
      let color = known ? '#2177AD' : '#888888';
      let outline = [[-1.15, -3.5], [1.15, -3.5], [1.15, 2.4], [0.7, 3.5], [-0.7, 3.5], [-1.15, 2.4]];   // [right, forward] in m
      let corners = outline.map(([x, y]) => gpsDestination(pos, (known ? heading : 0) + Math.atan2(x, y) * 180 / Math.PI, Math.sqrt(x * x + y * y)));

      L.polygon(corners, { color: color, weight: 2, fillColor: color, fillOpacity: 0.35 })
         .bindTooltip(known ? 'Fahrzeug' : 'Fahrzeug, Ausrichtung unbekannt (noch keine Fahrt)')
         .addTo(this.satLayer);
   },

   // a recorded tour: points [[lat, lng, time], ...]; 'active' - the tour is being recorded,
   // the last point is the current position (live marker instead of the 'Ende' marker)

   showTour(points, active = false, events = [], tz = null, tzEnd = null) {
      this.clear();
      this.routeLine.setStyle({ color: '#d32f2f' });

      let latLngs = points.map(p => L.latLng(p[0], p[1]));

      if (!latLngs.length) {
         this.updateButtonUI();
         return;
      }

      this.drawRoute(points, events);

      L.circleMarker(latLngs[0], {
         radius: 7, fillColor: '#2e7d32', fillOpacity: 1, color: '#ffffff', weight: 3
      }).bindTooltip('Start ' + gpsFmtTime(points[0][2], tz)).addTo(this.pointsLayer);

      if (active)
         this.setCurrentLocation(latLngs[latLngs.length - 1]);
      else if (latLngs.length > 1) {
         let last = points[points.length - 1];
         L.circleMarker(latLngs[latLngs.length - 1], {
            radius: 7, fillColor: '#d32f2f', fillOpacity: 1, color: '#ffffff', weight: 3
         }).bindTooltip('Ende ' + gpsFmtTime(last[2], tzEnd || tz)).addTo(this.pointsLayer);
      }

      // maxZoom: a short tour (or one at standstill) would otherwise open at the maximum zoom

      this.autoMove = true;
      this.map.fitBounds(L.latLngBounds(latLngs), { padding: [30, 30], animate: false, maxZoom: 17 });
      this.autoMove = false;

      if (active && this.isTourTrackingActive)
         this.followLast();

      this.updateButtonUI();
   },

   // tour being recorded: a stored point (event 'gpstourpoint') extends the route on the map,
   // optionally the map follows

   addTourLivePoint(latLng, points, events) {
      this.drawRoute(points, events);
      this.setCurrentLocation(latLng);

      if (this.isTourTrackingActive)
         this.follow(latLng);
   },

   // the route of a tour: the parts on a ferry (events 'ferry', 'time' - 'endtime', open while on the
   //  ferry) in their own color, each from the last point before to the first one after it (or its
   //  begin / end position); without points on the ferry dashed - the straight line of begin and end

   drawRoute(points, events) {
      let ferries = (events || []).filter(ev => ev.type == 'ferry')
          .map(ev => ({ ev: ev, from: ev.time, to: ev.endtime != null ? ev.endtime : Infinity }));
      let onFerry = (t) => ferries.some(f => t >= f.from && t <= f.to);
      let segments = [];
      let segment = [];
      let lastTime = null;

      for (let p of points) {
         if (onFerry(p[2]))
            continue;

         // a ferry between the previous point and this one interrupts the route

         if (lastTime != null && ferries.some(f => f.from > lastTime && f.from <= p[2]) && segment.length) {
            segments.push(segment);
            segment = [];
         }

         segment.push(L.latLng(p[0], p[1]));
         lastTime = p[2];
      }

      if (segment.length)
         segments.push(segment);

      if (segments.length == 1 && segments[0].length == 1)
         segments[0].push(segments[0][0]);

      this.routeLine.setLatLngs(segments);
      this.ferryLayer.clearLayers();

      for (let f of ferries) {
         let before = null;
         let after = null;
         let inside = [];

         for (let p of points) {
            if (p[2] < f.from)
               before = p;
            else if (p[2] <= f.to)
               inside.push(L.latLng(p[0], p[1]));
            else if (!after)
               after = p;
         }

         let line = [];

         if (before)
            line.push(L.latLng(before[0], before[1]));
         if (f.ev.lat || f.ev.lon)
            line.push(L.latLng(f.ev.lat, f.ev.lon));

         line = line.concat(inside);

         if (f.ev.endlat != null)
            line.push(L.latLng(f.ev.endlat, f.ev.endlon));
         if (after && f.to != Infinity)
            line.push(L.latLng(after[0], after[1]));

         if (line.length < 2)
            continue;

         L.polyline(line, { color: gpsFerryColor, weight: 5, opacity: 0.85, dashArray: inside.length ? null : '10 10' })
            .bindTooltip('Fähre ' + gpsFmtTime(f.ev.time, f.ev.tz) + ' · ' + gpsFmtHaltEnd(f.ev) + (f.ev.ferrydistance ? ' · ' + gpsFmtDistance(f.ev.ferrydistance) : '')
                         + (inside.length ? '' : ' · ohne GPS, Luftlinie'), { sticky: true })
            .addTo(this.ferryLayer);
      }
   },

   // the events of a tour as markers, the popup shows the details (edit / delete with control rights)

   showEvents(events) {
      this.eventsLayer.clearLayers();
      this.eventMarkers = {};

      for (let ev of events || []) {
         if (!ev.lat && !ev.lon)
            continue;

         let type = gpsEventTypes[ev.type] || gpsEventTypes['note'];
         let icon = L.divIcon({ className: 'gpsEventIcon', html: '<span class="mdi ' + type.icon + '" style="color:' + type.color + '"></span>', iconSize: [26, 26], iconAnchor: [13, 13], popupAnchor: [0, -12] });
         let popup = '<div class="gpsEventPopup"><b>' + type.label + '</b> · ' + gpsFmtTime(ev.time, ev.tz) + '<br/>' + gpsEventDetails(ev, '<br/>');

         if (gpsHasControlRights())
            popup += '<div class="gpsEventPopupActions"><button class="rounded-border buttonOptions" type="button" onclick="gpsEventDialog(\'' + ev.type + '\', ' + ev.id + ')">Ändern</button>'
                   + '<button class="rounded-border buttonOptions" type="button" onclick="gpsEventDelete(' + ev.id + ')">Löschen</button></div>';

         popup += '</div>';

         this.eventMarkers[ev.id] = L.marker([ev.lat, ev.lon], { icon: icon, zIndexOffset: 500 })
            .bindTooltip(type.label + ' · ' + gpsEventDetails(ev, ' · '))
            .bindPopup(popup)
            .addTo(this.eventsLayer);
      }
   },

   // center on an event and open its popup (click in the event list)

   focusEvent(id) {
      let marker = this.eventMarkers[id];

      if (!marker)
         return false;

      this.map.setView(marker.getLatLng(), Math.max(this.map.getZoom(), 15), { animate: false });
      marker.openPopup();

      return true;
   }
};

//***************************************************************************
// Page
//***************************************************************************

// called on switching to the page 'gpslive' (main.js)

function initGpsPage()
{
   if ((gpsView == 'tour' && !gpsShownTour) || (gpsView == 'sat' && !gpsSatAvailable()))
      gpsView = 'live';

   gpsBuildToolbar();

   if (gpsView == 'tours')
      gpsShowTours();
   else if (gpsView == 'tour')
      gpsShowTour(gpsShownTour.id);
   else if (gpsView == 'fuel')
      gpsShowFuel();
   else if (gpsView == 'trips')
      gpsShowTrips();
   else if (gpsView == 'sat')
      gpsShowSat();
   else
      gpsShowLive();

   socket.send({ "event" : "gpstour", "object" : { "action" : "list" } });
}

// the views on the map which follow the live position

function gpsIsLiveView()
{
   return gpsView == 'live' || gpsView == 'sat';
}

function gpsHasControlRights()
{
   return (localStorage.getItem(storagePrefix + 'Rights') & 0x02) != 0;
}

function gpsBuildToolbar()
{
   $('#dashboardMenu').removeClass('hidden').addClass('gpsToolbar')    // opaque background (dashboard.js removes the classes)
      .toggleClass('gpsToolbarBig', bigDashSymbols());                 // higher bar like the big dashboard symbols (kiosk URL parameter, else config)
   $('#dashboardMenu').empty();

   $('#dashboardMenu')
      .append($('<button></button>')
              .attr('id', 'gpsBtnLive')
              .addClass('rounded-border buttonDashboard gpsViewButton mdi mdi-crosshairs-gps')
              .attr('title', 'Live-Position')
              .click(function() { gpsShowLive(); }))
      .append($('<button></button>')
              .attr('id', 'gpsBtnTours')
              .addClass('rounded-border buttonDashboard gpsViewButton mdi mdi-routes')
              .attr('title', 'Touren')
              .click(function() { gpsShowTours(); }))
      .append($('<button></button>')
              .attr('id', 'gpsBtnTrips')
              .addClass('rounded-border buttonDashboard gpsViewButton mdi mdi-bag-suitcase')
              .attr('title', 'Reisen')
              .click(function() { gpsShowTrips(); }))
      .append($('<button></button>')
              .attr('id', 'gpsBtnFuel')
              .addClass('rounded-border buttonDashboard gpsViewButton mdi mdi-gas-station')
              .attr('title', 'Tankstopps und Verbrauch')
              .click(function() { gpsShowFuel(); }))
      .append($('<span></span>')
              .attr('id', 'gpsEventButtons')
              .addClass('gpsEventButtons'));

   if (gpsSatAvailable())            // the dish alignment needs the configured signal sensor
      $('#gpsEventButtons').before($('<button></button>')
                                   .attr('id', 'gpsBtnSat')
                                   .addClass('rounded-border buttonDashboard gpsViewButton mdi mdi-satellite-uplink')
                                   .attr('title', 'Sat-Schüssel ausrichten')
                                   .click(function() { gpsShowSat(); }));

   gpsUpdateToolbar();
}

// the event buttons (tool bar) while a tour is active - control rights needed

function gpsUpdateEventButtons()
{
   let active = gpsTours ? gpsTours.active : null;
   let bar = $('#gpsEventButtons').empty();

   if (!gpsHasControlRights())
      return;

   // no tour but a trip: fuel stop and costs outside of a tour (with the current position)

   if (!active && gpsTrips && gpsTrips.active) {
      for (let key of gpsTripEventTypes) {
         let type = gpsEventTypes[key];
         bar.append($('<button></button>')
                    .addClass('rounded-border buttonDashboard gpsEventBtn mdi ' + type.icon)
                    .attr('title', type.label + " eintragen (Reise '" + gpsTrips.active.name + "', ohne Tour)")
                    .click(function() { gpsEventDialog(key, null, true); }));
      }
   }

   if (!active)
      return;

   for (let key of ['fuel', 'toll', 'pause', 'night', 'camping', 'note']) {
      let type = gpsEventTypes[key];
      bar.append($('<button></button>')
                 .addClass('rounded-border buttonDashboard gpsEventBtn mdi ' + type.icon)
                 .attr('title', type.label + ' eintragen (mit der aktuellen Position)')
                 .click(function() { gpsEventDialog(key); }));
   }

   // ferry: begin (dialog like the other events) and end by the same button

   bar.append($('<button></button>')
              .addClass('rounded-border buttonDashboard gpsEventBtn mdi mdi-ferry')
              .toggleClass('buttonDashboardActive', active.ferry != null)
              .attr('title', active.ferry != null ? 'Fähre beenden (an Bord seit ' + gpsFmtClock(active.ferry, Math.floor(Date.now() / 1000)) + ')' : 'Fähre - Beginn der Überfahrt (mit der aktuellen Position)')
              .click(function() { gpsFerryToggle(); }));
}

function gpsFerryToggle()
{
   let active = gpsTours ? gpsTours.active : null;

   if (!active)
      return;

   if (active.ferry == null) {
      gpsEventDialog('ferry');
      return;
   }

   confirmDialog(function() {
      socket.send({ "event" : "gpstour", "object" : { "action" : "ferryend" } });
   }, 'Fähre beenden? (an Bord seit ' + gpsFmtClock(active.ferry, Math.floor(Date.now() / 1000)) + ')', 'Beenden');
}

function gpsUpdateToolbar()
{
   $('.gpsViewButton').removeClass('buttonDashboardActive');

   if (gpsView == 'live')
      $('#gpsBtnLive').addClass('buttonDashboardActive');
   else if (gpsView == 'fuel')
      $('#gpsBtnFuel').addClass('buttonDashboardActive');
   else if (gpsView == 'sat')
      $('#gpsBtnSat').addClass('buttonDashboardActive');
   else if (gpsView == 'trips')
      $('#gpsBtnTrips').addClass('buttonDashboardActive');
   else
      $('#gpsBtnTours').addClass('buttonDashboardActive');

   // an active trip colors the 'Reisen' button

   $('#gpsBtnTrips').toggleClass('gpsTripActive', !!(gpsTrips && gpsTrips.active))
      .attr('title', gpsTrips && gpsTrips.active ? "Reisen - aktiv: '" + gpsTrips.active.name + "'" : 'Reisen');

   // the recording state colors the 'Touren' button (like the 'Map' tab)

   let active = gpsTours ? gpsTours.active : null;

   $('#gpsBtnTours').removeClass('tabRecording tabPaused');

   if (active)
      $('#gpsBtnTours').addClass(active.paused ? 'tabPaused' : 'tabRecording');

   gpsUpdateEventButtons();
}

// the recording state is shown by the color of the 'Map' tab (red: recording, orange: paused),
//  on every page; called with each 'gpstours' event and after the menu was rebuilt

function gpsUpdateTabState()
{
   let active = gpsTours ? gpsTours.active : null;
   let tab = $('#mainmenu_gpslive').removeClass('tabRecording tabPaused');

   if (active)
      tab.addClass(active.paused ? 'tabPaused' : 'tabRecording')
         .attr('title', (active.paused ? 'Tour pausiert' : 'Tour wird aufgezeichnet') + ": '" + active.name + "'");
   else
      tab.removeAttr('title');
}

// tool panel on the left of the tour list (like the setup pages)


// start / stop button like on a tape deck: red record dot to start, stop square while running

function gpsRecButtonHtml(running, text)
{
   return '<span class="mdi ' + (running ? 'mdi-stop' : 'mdi-record gpsRecDot') + ' gpsRecSymbol"></span>' + text;
}

function gpsBuildControlPanel()
{
   let active = gpsTours ? gpsTours.active : null;

   $("#controlContainer").empty();

   if (gpsHasControlRights()) {
      $("#controlContainer")
         .append($('<div></div>')
                 .append($('<button></button>')
                         .attr('id', 'gpsBtnRecord')
                         .addClass('rounded-border tool-button')
                         .html(gpsRecButtonHtml(active, active ? 'Tour beenden' : 'Tour starten'))
                         .attr('title', active ? "Aufzeichnung von '" + active.name + "' beenden" : 'Aufzeichnung einer neuen Tour starten')
                         .click(function() { gpsToggleRecording(); })))
         .append($('<div></div>')
                 .addClass('button-group-spacing'));
   }

   // the tours by name, the selected one is shown on the right

   if (gpsTours && gpsTours.tours.length) {
      let list = $('<div></div>').addClass('gpsTourList');

      for (let tour of gpsTours.tours) {
         let isActive = gpsTours.active && gpsTours.active.id == tour.id;

         list.append($('<button></button>')
                     .addClass('rounded-border tool-button gpsTourBtn' + (tour.id == gpsSelectedTour ? ' active' : ''))
                     .attr('data-id', tour.id)
                     .attr('title', tour.name)
                     .html((isActive ? '<span class="' + (gpsTours.active.paused ? 'gpsPaused' : 'gpsRecording') + '">● </span>' : '') + gpsEscape(tour.name)
                           + '<br/><span class="gpsTourBtnSub">' + gpsTourBtnSub(tour) + '</span>')
                     .click(function() { gpsSelectTour(tour.id); }));
      }

      $("#controlContainer")
         .append($('<div></div>').addClass('labelB1').html('Touren'))
         .append(list)
         .append($('<div></div>').addClass('button-group-spacing'));
   }

   $("#controlContainer")
      .append($('<button></button>')
              .addClass('rounded-border tool-button')
              .html('Hilfe')
              .attr('title', 'Beschreibung im README')
              .click(function() { showHelp('doc/gps.md#gps-tours'); }));
}

function gpsResizeContainer(id)
{
   let height = $(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - sab - 15;
   $('#' + id).height(height);
   window.onresize = function() {
      $('#' + id).height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - sab - 15);
      if (mapManager.map)
         mapManager.map.invalidateSize();
   };
}

// show the map container and make sure the leaflet map exists

function gpsShowMap()
{
   $('#container').addClass('hidden');
   $('#controlContainer').addClass('hidden');
   $('#controlToggle').addClass('hidden');
   $('#mapcontainer').removeClass('hidden');

   if (!$('#map').length)
      $('#mapcontainer').empty().append($('<div></div>').attr('id', 'map'));

   gpsResizeContainer('mapcontainer');

   if (!mapManager.map)
      mapManager.init();
   else
      setTimeout(() => { mapManager.map.invalidateSize(); }, 100);
}

function gpsShowLive()
{
   gpsView = 'live';
   localStorage.setItem(storagePrefix + 'gpsView', 'live');
   gpsUpdateToolbar();
   gpsShowMap();
   $('#gpsTourInfo').addClass('hidden');
   $('#gpsSatInfo').addClass('hidden');
   mapManager.isTrackingActive = true;
   mapManager.showLive(gpsLivePoints);
   mapManager.showVehicleMarker(true);
}

//***************************************************************************
// Dish alignment ('sat' view)
//***************************************************************************

function gpsShowSat()
{
   gpsView = 'sat';
   localStorage.setItem(storagePrefix + 'gpsView', 'sat');
   gpsUpdateToolbar();
   gpsShowMap();
   $('#gpsTourInfo').addClass('hidden');
   mapManager.showLive(gpsLivePoints);
   mapManager.showVehicleMarker(false);

   if (!$('#gpsSatInfo').length)
      $('#mapcontainer').append($('<div></div>').attr('id', 'gpsSatInfo').addClass('rounded-border gpsTourInfo gpsSatInfo'));

   $('#gpsSatInfo').removeClass('hidden');

   // the pitch at the maximum zoom, the bearing line leads out of the view anyway

   let pos = gpsLastPosition || (gpsLivePoints.length ? gpsLivePoints[gpsLivePoints.length - 1] : null);

   if (pos)
      mapManager.follow(pos, mapManager.map.getMaxZoom());

   gpsSatUpdate();
}

// look angles to a geostationary satellite (ECEF vectors): azimuth (true north, clockwise),
//  elevation, LNB skew (northern hemisphere: positive = clockwise seen from behind the dish)

function gpsSatLookAngles(lat, lng, satLng)
{
   const R = 6378.137, rs = 42164.0;
   const f = lat * Math.PI / 180, l = lng * Math.PI / 180, s = satLng * Math.PI / 180;
   const P = [R * Math.cos(f) * Math.cos(l), R * Math.cos(f) * Math.sin(l), R * Math.sin(f)];
   const Q = [rs * Math.cos(s), rs * Math.sin(s), 0];
   const d = [Q[0] - P[0], Q[1] - P[1], Q[2] - P[2]];
   const e = [-Math.sin(l), Math.cos(l), 0];
   const n = [-Math.sin(f) * Math.cos(l), -Math.sin(f) * Math.sin(l), Math.cos(f)];
   const u = [Math.cos(f) * Math.cos(l), Math.cos(f) * Math.sin(l), Math.sin(f)];
   const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
   const len = Math.sqrt(dot(d, d));

   return {
      azimuth: (Math.atan2(dot(d, e), dot(d, n)) * 180 / Math.PI + 360) % 360,
      elevation: Math.asin(dot(d, u) / len) * 180 / Math.PI,
      skew: Math.atan(Math.sin(s - l) / Math.tan(f)) * 180 / Math.PI
   };
}

// point in 'bearing' degrees and 'meters' distance from 'pos'

function gpsDestination(pos, bearing, meters)
{
   const R = 6371000;
   const f = pos.lat * Math.PI / 180, l = pos.lng * Math.PI / 180, b = bearing * Math.PI / 180, dr = meters / R;
   const f2 = Math.asin(Math.sin(f) * Math.cos(dr) + Math.cos(f) * Math.sin(dr) * Math.cos(b));
   const l2 = l + Math.atan2(Math.sin(b) * Math.sin(dr) * Math.cos(f), Math.cos(dr) - Math.sin(f) * Math.sin(f2));

   return L.latLng(f2 * 180 / Math.PI, l2 * 180 / Math.PI);
}

// the sensor of the DVB signal monitor (config 'gpsSatSignalSensor', e.g. 'SC:0x30' or 'SC:48'),
//  null without a configured / existing one - then the 'sat' view is not offered

function gpsSignalSensorKey()
{
   let m = (config.gpsSatSignalSensor || '').trim().match(/^([A-Za-z0-9]+):(0x[0-9a-fA-F]+|[0-9]+)$/);

   if (!m)
      return null;

   let key = toKey(m[1].toUpperCase(), parseInt(m[2]));

   return valueFacts && valueFacts[key] ? key : null;
}

function gpsSatAvailable()
{
   return gpsSignalSensorKey() != null;
}

function gpsFmtDeg(value, digits = 0)
{
   return value.toFixed(digits).replace('.', ',') + '°';
}

// the info box and the bearing lines: on every position, heading and signal update

function gpsSatUpdate()
{
   if (gpsView != 'sat' || !$('#gpsSatInfo').length)
      return;

   let pos = gpsLastPosition || (gpsLivePoints.length ? gpsLivePoints[gpsLivePoints.length - 1] : null);
   let satLng = parseFloat((config.gpsSatLongitude || '19.2').replace(',', '.'));   // the config UI stores a decimal comma
   let satName = gpsFmtDeg(Math.abs(satLng), 1) + (satLng < 0 ? ' West' : ' Ost');
   let html = '<div class="gpsSatHead">Satellit ' + satName + '</div>';

   if (!pos) {
      $('#gpsSatInfo').html(html + '<div class="gpsTourSub">Warte auf die GPS-Position ...</div>');
      return;
   }

   let a = gpsSatLookAngles(pos.lat, pos.lng, satLng);
   let headingKey = toKey('GPS', 0x0b);
   let heading = allSensors[headingKey] && allSensors[headingKey].value != null ? parseFloat(allSensors[headingKey].value) : null;

   if (heading != null && gpsSatReverse)
      heading = (heading + 180) % 360;

   html += '<table class="gpsSatTable">';
   html += '<tr><td>Azimut</td><td class="gpsNum">' + gpsFmtDeg(a.azimuth) + '</td><td class="gpsTourSub">rechtweisend (Kompass: Missweisung dazu, in D etwa +3°)</td></tr>';
   html += '<tr><td>Elevation</td><td class="gpsNum">' + gpsFmtDeg(a.elevation) + '</td><td class="gpsTourSub">' + (a.elevation < 5 ? 'Satellit (fast) unter dem Horizont' : 'Neigung über dem Horizont') + '</td></tr>';
   html += '<tr><td>Skew</td><td class="gpsNum">' + (a.skew >= 0 ? '+' : '') + gpsFmtDeg(a.skew) + '</td><td class="gpsTourSub">LNB-Drehung, von hinter der Schüssel gesehen im Uhrzeigersinn</td></tr>';

   // crank mast (Kathrein HDM 140: 12° per turn, the flat antenna lies horizontal at 0)

   let crankDegrees = parseFloat((config.gpsSatCrankDegrees || '0').replace(',', '.'));

   if (crankDegrees > 0 && a.elevation > 0) {
      let tilt = 90 - a.elevation;
      let turns = Math.floor(tilt / crankDegrees);
      let rest = Math.round(tilt - turns * crankDegrees);

      html += '<tr><td>Kurbel</td><td class="gpsNum"><b>' + (tilt / crankDegrees).toFixed(1).replace('.', ',') + ' U</b></td><td class="gpsTourSub">'
            + turns + ' Umdrehungen + ' + rest + '° (' + gpsFmtDeg(crankDegrees) + ' je Umdrehung, Antenne waagerecht = 0)</td></tr>';
   }

   if (heading != null) {
      let rel = (a.azimuth - heading + 360) % 360;
      let relText = rel <= 180 ? gpsFmtDeg(rel) + ' rechts' : gpsFmtDeg(360 - rel) + ' links';

      html += '<tr><td>Fahrzeug</td><td class="gpsNum">' + gpsFmtDeg(heading) + '</td><td class="gpsTourSub">Fahrtrichtung der letzten Bewegung'
            + (gpsSatReverse ? ' + 180° (rückwärts eingeparkt)' : '') + '</td></tr>';
      html += '<tr><td>Satellit</td><td class="gpsNum"><b>' + relText + '</b></td><td class="gpsTourSub">von der Fahrzeuglängsachse, in Fahrtrichtung gesehen</td></tr>';
      html += '</table>';
      html += gpsSatSvg(rel, a.elevation);
      html += '<label class="gpsSatReverse"><input type="checkbox" ' + (gpsSatReverse ? 'checked' : '') + ' onchange="gpsSatToggleReverse(this.checked)"> rückwärts eingeparkt</label>';
   }
   else {
      html += '</table>';
      html += '<div class="gpsTourSub">Kein Kurs: der Sensor GPS:0x0b (Heading) fehlt oder ist nicht aktiv, oder es gab noch keine Fahrt (ab 5 km/h). Die Fahrzeugachse und der Winkel dazu erscheinen nach der nächsten Fahrt.</div>';
   }

   // the DVB signal monitor

   let signalKey = gpsSignalSensorKey();

   if (signalKey) {
      let sensor = allSensors[signalKey];
      let running = sensor && sensor.value;       // status sensors carry the state in 'value' (like the dashboard)
      let fact = valueFacts[signalKey];

      html += '<div class="gpsSatSignal' + (running ? ' gpsSatSignalOn' : '') + '">'
            + '<span class="gpsSatSignalText"><span class="mdi ' + (running ? 'mdi-satellite-variant' : 'mdi-satellite-uplink') + '"></span> '
            + (running && sensor.text ? gpsEscape(sensor.text) : 'Signalmonitor aus') + '</span>'
            + (gpsHasControlRights() ? '<button class="rounded-border buttonOptions" type="button" onclick="gpsSatToggleSignal()">' + (running ? 'Stop' : 'Start') + '</button>' : '')
            + '</div>';
   }

   $('#gpsSatInfo').html(html);

   mapManager.showSatLines(pos, a.azimuth, heading);
}

// vehicle from above (nose up) with the direction to the satellite relative to it

function gpsSatSvg(rel, elevation)
{
   let r = rel * Math.PI / 180;
   let x = 70 + 55 * Math.sin(r), y = 70 - 55 * Math.cos(r);

   return '<svg class="gpsSatSvg" viewBox="0 0 140 140" width="140" height="140">'
        + '<circle cx="70" cy="70" r="62" fill="none" stroke="#888" stroke-width="1" stroke-dasharray="3 3"/>'
        + '<rect x="56" y="36" width="28" height="68" rx="6" fill="#2177AD" opacity="0.85"/>'
        + '<rect x="58" y="40" width="24" height="12" rx="3" fill="#cfe3f2"/>'
        + '<line x1="70" y1="70" x2="' + x.toFixed(1) + '" y2="' + y.toFixed(1) + '" stroke="#f0a04b" stroke-width="4" stroke-linecap="round"/>'
        + '<circle cx="' + x.toFixed(1) + '" cy="' + y.toFixed(1) + '" r="6" fill="#f0a04b"/>'
        + '<text x="70" y="134" text-anchor="middle" font-size="11" fill="#333">Elevation ' + gpsFmtDeg(elevation) + '</text>'
        + '</svg>';
}

function gpsSatToggleReverse(on)
{
   gpsSatReverse = on;
   localStorage.setItem(storagePrefix + 'gpsSatReverse', on ? '1' : '0');
   gpsSatUpdate();
}

function gpsSatToggleSignal()
{
   let key = gpsSignalSensorKey();

   if (key)
      socket.send({ "event" : "toggleio", "object" : { "action" : "toggle", "type" : valueFacts[key].type, "address" : valueFacts[key].address } });
}

// sensor updates (event 'update' / 'all') while the GPS page is shown

function gpsSensorUpdate(sensors, all)
{
   if (gpsView != 'sat')
      return;

   let signalKey = gpsSignalSensorKey();

   if (all || sensors[toKey('GPS', 0x0b)] || (signalKey && sensors[signalKey]))
      gpsSatUpdate();
}

function gpsShowTour(id)
{
   gpsView = 'tour';
   localStorage.setItem(storagePrefix + 'gpsView', 'tours');   // after a reload back to the list (the points are gone)
   gpsUpdateToolbar();
   gpsShowMap();

   if (gpsShownTour && gpsShownTour.id == id)
      mapManager.showTour(gpsShownTour.points, gpsShownTour.stop == null, gpsShownTour.events, gpsShownTour.tz, gpsShownTour.tzend);
   else
      mapManager.clear();

   socket.send({ "event" : "gpstour", "object" : { "action" : "points", "id" : id } });
}

//***************************************************************************
// Live position - event 'gpslive' [lat, lng]
//***************************************************************************

function processLiveGpsMessage(coordinate)
{
   if (!Array.isArray(coordinate) || coordinate.length !== 2) {
      console.warn("Invalid coordinate format", coordinate);
      return;
   }

   const latLng = L.latLng(parseFloat(coordinate[0]), parseFloat(coordinate[1]));

   if (isNaN(latLng.lat) || isNaN(latLng.lng))
      return;

   gpsLastPosition = latLng;

   // nur bei Bewegung einen Punkt anhängen

   let first = !gpsLivePoints.length;

   if (!first && gpsLivePoints[gpsLivePoints.length - 1].distanceTo(latLng) < gpsLiveMinDistance)
      return;

   gpsLivePoints.push(latLng);

   if (currentPage != 'gpslive' || !mapManager.map)
      return;

   if (gpsIsLiveView())
      mapManager.addLivePoint(latLng, first);      // 'sat': the marker moves, the map does not follow (the button is hidden there)

   if (gpsView == 'sat') {
      if (first)
         mapManager.follow(latLng, mapManager.map.getMaxZoom());

      gpsSatUpdate();
   }
}

//***************************************************************************
// Tours - event 'gpstours'
//***************************************************************************

function processGpsTours(tours)
{
   gpsTours = tours;
   gpsUpdateTabState();

   if (currentPage != 'gpslive')
      return;

   gpsUpdateToolbar();

   if (gpsView == 'tours') {
      if (gpsSelectedTour)
         socket.send({ "event" : "gpstour", "object" : { "action" : "events", "id" : gpsSelectedTour } });   // events may have changed
      gpsShowTours();
   }
   else if (gpsView == 'fuel')
      socket.send({ "event" : "gpstour", "object" : { "action" : "fuellist" } });   // a fuel stop may have changed
   else if (gpsView == 'trips' && gpsSelectedTrip)
      socket.send({ "event" : "gpstour", "object" : { "action" : "trip", "id" : gpsSelectedTrip } });   // tours / events may have changed
   else if (gpsView == 'tour' && gpsShownTour) {
      let entry = gpsTours.tours.find(t => t.id == gpsShownTour.id);
      let isActive = gpsTours.active && gpsTours.active.id == gpsShownTour.id;

      if (gpsShownTour.stop == null && !isActive) {
         // the shown tour ended: the final state and the 'Ende' marker, the points once more
         socket.send({ "event" : "gpstour", "object" : { "action" : "points", "id" : gpsShownTour.id } });
      }
      else {
         // the points are already there (per 'gpstourpoint'), only name / events may have changed
         if (entry) {
            gpsShownTour.name = entry.name;
            gpsShownTour.distance = entry.distance;
            gpsShownTour.pausetime = entry.pausetime;
         }

         socket.send({ "event" : "gpstour", "object" : { "action" : "events", "id" : gpsShownTour.id } });
         $('#gpsTourInfo').html(gpsTourInfoHtml(gpsShownTour));
         mapManager.updateButtonUI();
      }
   }
}

function gpsShowTours()
{
   gpsView = 'tours';
   localStorage.setItem(storagePrefix + 'gpsView', 'tours');
   gpsUpdateToolbar();

   $('#mapcontainer').addClass('hidden');
   showControlContainer();
   $('#container').removeClass('hidden');
   gpsResizeContainer('container');

   // default selection: the active tour, else the newest

   if (gpsTours && gpsTours.tours.length && !gpsTours.tours.find(t => t.id == gpsSelectedTour))
      gpsSelectTour(gpsTours.active ? gpsTours.active.id : gpsTours.tours[0].id, false);

   gpsBuildControlPanel();

   let root = document.getElementById("container");

   if (!gpsTours) {
      root.innerHTML = '<div class="rounded-border seperatorFold">Touren werden geladen ...</div>';
      return;
   }

   if (!gpsTours.tours.length) {
      let html = '<div class="rounded-border setupContainer gpsTourHint">Noch keine Tour aufgezeichnet.';
      if (gpsHasControlRights())
         html += " Mit '● Tour starten' wird eine neue Tour gestartet.";
      root.innerHTML = html + '</div>';
      return;
   }

   root.innerHTML = gpsTourDetailsHtml(gpsTours.tours.find(t => t.id == gpsSelectedTour));
}

// select a tour (button in the control panel) and fetch its events

function gpsSelectTour(id, render = true)
{
   gpsSelectedTour = id;
   localStorage.setItem(storagePrefix + 'gpsSelectedTour', id);
   socket.send({ "event" : "gpstour", "object" : { "action" : "events", "id" : id } });

   if (render)
      gpsShowTours();
}

// event 'gpstourevents' - events and totals of one tour

function processGpsTourEvents(obj)
{
   gpsTourEvents[obj.id] = obj;

   if (gpsShownTour && gpsShownTour.id == obj.id) {
      gpsShownTour.events = obj.events;
      gpsShownTour.totals = obj.totals;
   }

   if (currentPage != 'gpslive')
      return;

   if (gpsView == 'tours' && gpsSelectedTour == obj.id)
      $('#gpsTourEvents').html(gpsTourEventsHtml(obj));
   else if (gpsView == 'tour' && gpsShownTour && gpsShownTour.id == obj.id && mapManager.map) {
      mapManager.drawRoute(gpsShownTour.points, obj.events);     // a ferry may have begun / ended
      mapManager.showEvents(obj.events);
      $('#gpsTourInfo').html(gpsTourInfoHtml(gpsShownTour));
   }
}

// event 'gpstourpoint' - a stored point of the tour being recorded with the totals

function processGpsTourPoint(obj)
{
   if (gpsTours && gpsTours.active && gpsTours.active.id == obj.id) {
      gpsTours.active.distance = obj.distance;
      gpsTours.active.points = obj.points;

      let entry = gpsTours.tours.find(t => t.id == obj.id);

      if (entry) {
         entry.distance = obj.distance;
         entry.points = obj.points;
      }
   }

   if (gpsShownTour && gpsShownTour.id == obj.id) {
      gpsShownTour.points.push(obj.point);
      gpsShownTour.distance = obj.distance;
   }

   if (currentPage != 'gpslive')
      return;

   gpsUpdateToolbar();

   if (gpsView == 'tours') {
      // targeted updates, no rebuild of the panel and the details
      $('.gpsTourBtn[data-id="' + obj.id + '"] .gpsTourBtnSub').html(gpsTourBtnSub(gpsTours.tours.find(t => t.id == obj.id)));

      if (gpsSelectedTour == obj.id) {
         $('#gpsTourState').html(gpsTourStateHtml());
         $('#gpsTourDistance').html(gpsTourDistanceHtml(gpsTours.tours.find(t => t.id == obj.id), obj.distance));
         $('#gpsTourPoints').html(obj.points);
      }
   }
   else if (gpsView == 'tour' && gpsShownTour && gpsShownTour.id == obj.id && mapManager.map) {
      mapManager.addTourLivePoint(L.latLng(obj.point[0], obj.point[1]), gpsShownTour.points, gpsShownTour.events);
      $('#gpsTourInfo').html(gpsTourInfoHtml(gpsShownTour));
   }
}

//***************************************************************************
// Fuel stops - view 'fuel', event 'gpsfuellist'
//   all fuel stops of all tours plus the ones entered outside of a tour, with the
//   consumption from full tank to full tank by the odometer readings
//***************************************************************************

function gpsShowFuel()
{
   gpsView = 'fuel';
   localStorage.setItem(storagePrefix + 'gpsView', 'fuel');
   gpsUpdateToolbar();

   $('#mapcontainer').addClass('hidden');
   showControlContainer();
   $('#container').removeClass('hidden');
   gpsResizeContainer('container');

   gpsBuildFuelPanel();
   document.getElementById("container").innerHTML = gpsFuelListHtml(gpsFuelList);

   socket.send({ "event" : "gpstour", "object" : { "action" : "fuellist" } });
}

function gpsBuildFuelPanel()
{
   $("#controlContainer").empty();

   if (gpsHasControlRights()) {
      $("#controlContainer")
         .append($('<div></div>')
                 .append($('<button></button>')
                         .addClass('rounded-border tool-button')
                         .html('<span class="mdi mdi-gas-station gpsRecSymbol gpsFuelSymbol"></span>Tankstopp eintragen')
                         .attr('title', 'Tankstopp außerhalb einer Tour eintragen (mit Datum und km-Stand)')
                         .click(function() { gpsEventDialog('fuel', null, true); })))
         .append($('<div></div>').addClass('button-group-spacing'));
   }

   $("#controlContainer")
      .append($('<button></button>')
              .addClass('rounded-border tool-button')
              .html('Hilfe')
              .attr('title', 'Beschreibung im README')
              .click(function() { showHelp('doc/gps.md#gps-fuel'); }));
}

function processGpsFuelList(obj)
{
   gpsFuelList = obj;

   if (currentPage == 'gpslive' && gpsView == 'fuel')
      document.getElementById("container").innerHTML = gpsFuelListHtml(obj);
}

function gpsFuelListHtml(data)
{
   if (!data)
      return '<div class="rounded-border seperatorFold">Tankstopps werden geladen ...</div>';

   let t = data.totals || {};
   let control = gpsHasControlRights();
   let html = '<div class="gpsTourDetails">';

   html += ' <div class="rounded-border seperatorFold gpsTourHead"><span>Tankstopps' + (t.stops ? ' (' + t.stops + ')' : '') + '</span></div>';

   if (!data.stops.length) {
      html += ' <div class="rounded-border gpsTourBody"><div class="gpsTourSub">Noch keine Tankstopps. Sie werden während einer Tour über den Button in der Leiste eingetragen';
      if (control)
         html += " oder hier mit 'Tankstopp eintragen' auch außerhalb einer Tour";
      return html + '.</div></div></div>';
   }

   // the totals: average consumption over the counted fills, liters, costs, price per liter

   let parts = [];

   if (t.consumption != null)
      parts.push('<b>Ø ' + gpsFmtConsumption(t.consumption) + '</b> <span class="gpsTourSub">über ' + t.consumptionKm.toLocaleString('de-DE') + ' km, ' + t.counted + (t.counted == 1 ? ' Tankfüllung' : ' Tankfüllungen') + '</span>');
   parts.push(gpsFmtLiters(t.liters) + ' gesamt');
   if (t.costs)
      parts.push(gpsFmtMoney(t.costs) + ' gesamt');
   if (t.pricePerLiter != null && t.costs)
      parts.push('Ø ' + gpsFmtMoney(t.pricePerLiter, 3) + '/l');

   html += ' <div class="rounded-border gpsTourBody">' + parts.join(' · ') + '</div>';

   // the list, newest first

   html += ' <div class="rounded-border seperatorFold gpsTourHead">Liste</div>';
   html += ' <div class="rounded-border gpsTourBody"><table class="gpsEventTable">';
   html += '<thead><tr><td>Zeit</td><td>Tour</td><td class="gpsNum">km-Stand</td><td class="gpsNum">Menge</td><td class="gpsNum">Preis</td><td class="gpsNum">Verbrauch</td><td>Notiz</td><td></td></tr></thead><tbody>';

   for (let i = data.stops.length - 1; i >= 0; i--) {
      let ev = data.stops[i];
      let consumption = '';

      if (ev.consumption != null)
         consumption = gpsFmtConsumption(ev.consumption) + '<br/><span class="gpsTourSub">' + ev.km.toLocaleString('de-DE') + ' km' + (ev.pendingLiters ? ', mit ' + gpsFmtLiters(ev.pendingLiters) + ' Teilbetankung' : '') + '</span>';
      else if (ev.full === false)
         consumption = '<span class="gpsTourSub">Teilbetankung</span>';
      else if (!ev.odometer)
         consumption = '<span class="gpsTourSub">kein km-Stand</span>';

      html += '<tr>';
      html += '<td>' + gpsFmtTime(ev.time, ev.tz) + '</td>';
      html += '<td>' + (ev.tourid ? '<a class="gpsLink" title="Tour anzeigen" onclick="gpsSelectTour(' + ev.tourid + ')">' + gpsEscape(ev.tour || ('Tour ' + ev.tourid)) + '</a>' : '<span class="gpsTourSub">-</span>') + '</td>';
      html += '<td class="gpsNum">' + (ev.odometer ? ev.odometer.toLocaleString('de-DE') + ' km' : '') + '</td>';
      html += '<td class="gpsNum">' + (ev.amount ? gpsFmtLiters(ev.amount) + (ev.full === false ? '<br/><span class="gpsTourSub">nicht voll</span>' : '') : '') + '</td>';
      html += '<td class="gpsNum">' + (ev.price ? gpsFmtMoney(ev.price) + (ev.amount ? '<br/><span class="gpsTourSub">' + gpsFmtMoney(ev.price / ev.amount, 3) + '/l</span>' : '') : '') + '</td>';
      html += '<td class="gpsNum">' + consumption + '</td>';
      html += '<td class="gpsWrap">' + gpsEscape(ev.note) + '</td>';
      html += '<td class="gpsTourActions">';

      if (control)
         html += '<button class="rounded-border tool-button mdi mdi-lead-pencil" type="button" title="ändern" onclick="gpsEventDialog(\'fuel\', ' + ev.id + ')"></button>'
               + '<button class="rounded-border tool-button mdi mdi-delete actDelete" type="button" title="löschen" onclick="gpsEventDelete(' + ev.id + ')"></button>';

      html += '</td></tr>';
   }

   html += '</tbody></table></div></div>';

   return html;
}

//***************************************************************************
// Trips - view 'trips', events 'gpstrips' (list) and 'gpstrip' (details)
//   a journey: the tours starting within its time range and the fuel stops /
//   costs entered outside of a tour within it, with the totals of the trip
//***************************************************************************

function processGpsTrips(obj)
{
   gpsTrips = obj;

   if (currentPage != 'gpslive')
      return;

   gpsUpdateToolbar();

   if (gpsView == 'trips') {
      if (gpsSelectedTrip && gpsTrips.trips.find(t => t.id == gpsSelectedTrip))
         socket.send({ "event" : "gpstour", "object" : { "action" : "trip", "id" : gpsSelectedTrip } });
      gpsShowTrips();
   }
   else if (gpsView == 'tours')
      gpsShowTours();             // the link to the trip in the tour details
}

function processGpsTrip(obj)
{
   gpsTripDetails[obj.id] = obj;

   if (currentPage == 'gpslive' && gpsView == 'trips' && gpsSelectedTrip == obj.id)
      document.getElementById("container").innerHTML = gpsTripDetailsHtml(obj);
}

function gpsShowTrips()
{
   gpsView = 'trips';
   localStorage.setItem(storagePrefix + 'gpsView', 'trips');
   gpsUpdateToolbar();

   $('#mapcontainer').addClass('hidden');
   showControlContainer();
   $('#container').removeClass('hidden');
   gpsResizeContainer('container');

   // default selection: the active trip, else the newest

   if (gpsTrips && gpsTrips.trips.length && !gpsTrips.trips.find(t => t.id == gpsSelectedTrip))
      gpsSelectTrip(gpsTrips.active ? gpsTrips.active.id : gpsTrips.trips[0].id, false);

   gpsBuildTripPanel();

   let root = document.getElementById("container");

   if (!gpsTrips) {
      root.innerHTML = '<div class="rounded-border seperatorFold">Reisen werden geladen ...</div>';
      socket.send({ "event" : "gpstour", "object" : { "action" : "triplist" } });
      return;
   }

   if (!gpsTrips.trips.length) {
      let html = '<div class="rounded-border setupContainer gpsTourHint">Noch keine Reise. Eine Reise fasst die Touren und die Tankstopps / Kosten'
          + ' zwischen den Touren über ihren Zeitraum zusammen und liefert am Ende die Kosten- und Verbrauchsaufstellung.';
      if (gpsHasControlRights())
         html += " Mit '● Reise starten' beginnt eine neue Reise, der Beginn kann auch in der Vergangenheit liegen.";
      root.innerHTML = html + '</div>';
      return;
   }

   root.innerHTML = gpsTripDetailsHtml(gpsTripDetails[gpsSelectedTrip], gpsTrips.trips.find(t => t.id == gpsSelectedTrip));
}

// select a trip (control panel, link in the tour details) and fetch its details

function gpsSelectTrip(id, render = true)
{
   gpsSelectedTrip = id;
   localStorage.setItem(storagePrefix + 'gpsSelectedTrip', id);
   socket.send({ "event" : "gpstour", "object" : { "action" : "trip", "id" : id } });

   if (render)
      gpsShowTrips();
}

function gpsBuildTripPanel()
{
   let active = gpsTrips ? gpsTrips.active : null;

   $("#controlContainer").empty();

   if (gpsHasControlRights()) {
      $("#controlContainer")
         .append($('<div></div>')
                 .append($('<button></button>')
                         .addClass('rounded-border tool-button')
                         .html(gpsRecButtonHtml(active, active ? 'Reise beenden' : 'Reise starten'))
                         .attr('title', active ? "Reise '" + active.name + "' beenden" : 'Eine neue Reise beginnen (auch nachträglich)')
                         .click(function() { active ? gpsTripStopDialog() : gpsTripDialog(null); })))
         .append($('<div></div>').addClass('button-group-spacing'));
   }

   if (gpsTrips && gpsTrips.trips.length) {
      let list = $('<div></div>').addClass('gpsTourList');

      for (let trip of gpsTrips.trips) {
         let isActive = trip.stop == null;

         list.append($('<button></button>')
                     .addClass('rounded-border tool-button gpsTourBtn' + (trip.id == gpsSelectedTrip ? ' active' : ''))
                     .attr('title', trip.name)
                     .html((isActive ? '<span class="gpsTripActiveText">● </span>' : '') + gpsEscape(trip.name)
                           + '<br/><span class="gpsTourBtnSub">' + gpsTripRange(trip) + '</span>')
                     .click(function() { gpsSelectTrip(trip.id); }));
      }

      $("#controlContainer")
         .append($('<div></div>').addClass('labelB1').html('Reisen'))
         .append(list)
         .append($('<div></div>').addClass('button-group-spacing'));
   }

   $("#controlContainer")
      .append($('<button></button>')
              .addClass('rounded-border tool-button')
              .html('Hilfe')
              .attr('title', 'Beschreibung im README')
              .click(function() { showHelp('doc/gps.md#gps-trips'); }));
}

function gpsTripRange(trip)
{
   return trip.stop == null ? 'seit ' + gpsFmtDate(trip.start) : gpsFmtDate(trip.start) + ' - ' + gpsFmtDate(trip.stop);
}

// the trip a tour belongs to (the tour starts within the range of the trip)

function gpsTripOfTour(tour)
{
   if (!gpsTrips || !tour)
      return null;

   return gpsTrips.trips.find(t => tour.start >= t.start && (t.stop == null || tour.start <= t.stop)) || null;
}

// details of a trip (right side of the 'trips' view); 'entry' of the list while the details are loading

function gpsTripDetailsHtml(trip, entry = null)
{
   trip = trip || entry;

   if (!trip)
      return '';

   let isActive = trip.stop == null;
   let control = gpsHasControlRights();
   let t = trip.totals;
   let html = '<div class="gpsTourDetails">';

   html += ' <div class="rounded-border seperatorFold gpsTourHead"><span>' + gpsEscape(trip.name)
         + (isActive ? ' <span class="gpsTripActiveText">● aktiv</span>' : '') + '</span>';
   html += '  <span class="gpsTourActions">';

   if (control) {
      html += '   <button class="rounded-border tool-button mdi mdi-lead-pencil" type="button" title="Name, Zeitraum, km-Stände und Kommentar ändern" onclick="gpsTripDialog(' + trip.id + ')"></button>';
      if (!isActive)
         html += '   <button class="rounded-border tool-button mdi mdi-delete actDelete" type="button" title="Reise löschen (Touren und Tankstopps bleiben)" onclick="gpsTripDelete(' + trip.id + ')"></button>';
   }

   html += '  </span></div>';

   if (!t)
      return html + ' <div class="rounded-border gpsTourBody"><div class="gpsTourSub">Reise wird geladen ...</div></div></div>';

   let stop = trip.stop != null ? trip.stop : Math.floor(Date.now() / 1000);
   let days = Math.max(1, Math.ceil(t.duration / 86400));
   let km = t.odometerKm != null ? t.odometerKm : t.distance / 1000;   // km by the odometer, else GPS

   let rows = [['Beginn', gpsFmtTime(trip.start)],
               ['Ende', trip.stop != null ? gpsFmtTime(trip.stop) : '<span class="gpsTripActiveText">läuft</span>'],
               ['Dauer', gpsFmtDuration(stop - trip.start) + ' <span class="gpsTourSub">' + days + (days == 1 ? ' Tag' : ' Tage') + '</span>'],
               ['Touren', t.tours],
               ['Strecke (GPS)', gpsFmtDistance(t.distance) + (t.ferryDistance >= 1 ? ' <span class="gpsTourSub">+ ' + gpsFmtDistance(t.ferryDistance) + ' Fähre</span>' : '')],
               ['Fahrzeit', gpsFmtDuration(t.driveTime)]];

   if (t.nights)
      rows.push(['Nachtstopps', t.nights]);
   if (t.odometerStart)
      rows.push(['km-Stand Start', t.odometerStart.toLocaleString('de-DE') + ' km']);
   if (t.odometerEnd)
      rows.push(['km-Stand Ende', t.odometerEnd.toLocaleString('de-DE') + ' km']);
   if (t.odometerKm != null)
      rows.push(['Strecke (Tacho)', t.odometerKm.toLocaleString('de-DE') + ' km']);
   if (t.fuelStops)
      rows.push(['Getankt', t.fuelStops + 'x · ' + gpsFmtLiters(t.liters) + (t.pricePerLiter != null ? ' <span class="gpsTourSub">Ø ' + gpsFmtMoney(t.pricePerLiter, 3) + '/l</span>' : '')]);
   if (t.previousFullAt)
      rows.push(['Volltanken vor Reise', gpsFmtDate(t.previousFullAt) + ' <span class="gpsTourSub">bei ' + t.previousFullOdometer.toLocaleString('de-DE') + ' km</span>']);
   if (t.consumption != null)
      rows.push(['Ø Verbrauch (Tacho)', gpsFmtConsumption(t.consumption) + ' <span class="gpsTourSub">auf ' + t.consumptionKm.toLocaleString('de-DE') + ' km'
                 + (t.sinceStart ? ', ab Reise-Start' : '') + '</span>']);
   if (t.totalCosts)
      rows.push(['Kosten gesamt', '<b>' + gpsFmtMoney(t.totalCosts) + '</b>']);

   html += ' <div class="rounded-border gpsTourBody gpsTourBodyFlex">' + gpsDetailsTableHtml(rows);

   if (trip.comment)
      html += ' <div class="gpsTourCommentText">' + gpsEscape(trip.comment).replace(/\n/g, '<br/>') + '</div>';

   html += ' </div>';

   // the costs by kind with their share, per day and per 100 km

   if (t.totalCosts) {
      let kinds = [['Kraftstoff', t.fuelCosts, t.fuelStops ? t.fuelStops + 'x · ' + gpsFmtLiters(t.liters) : ''],
                   ['Maut', t.tollCosts, ''],
                   ['Fähre', t.ferryCosts, t.ferries ? t.ferries + 'x' : ''],
                   ['Übernachtung', t.nightCosts, t.nights ? t.nights + (t.nights == 1 ? ' Nachtstopp' : ' Nachtstopps') : ''],
                   ['Camping', t.campingCosts, ''],
                   ['Sonstiges', t.otherCosts, '']];

      html += ' <div class="rounded-border seperatorFold gpsTourHead">Kosten</div>';
      html += ' <div class="rounded-border gpsTourBody"><table class="gpsEventTable gpsTripCostTable">';
      html += '<thead><tr><td>Art</td><td class="gpsNum">Betrag</td><td class="gpsNum">Anteil</td><td></td></tr></thead><tbody>';

      for (let [label, value, sub] of kinds) {
         if (!value)
            continue;

         html += '<tr><td>' + label + '</td><td class="gpsNum">' + gpsFmtMoney(value) + '</td><td class="gpsNum">'
               + Math.round(value / t.totalCosts * 100) + ' %</td><td class="gpsTourSub">' + sub + '</td></tr>';
      }

      html += '<tr class="gpsTripCostSum"><td>Gesamt</td><td class="gpsNum">' + gpsFmtMoney(t.totalCosts) + '</td><td></td><td class="gpsTourSub">'
            + gpsFmtMoney(t.totalCosts / days) + ' pro Tag' + (km >= 1 ? ' · ' + gpsFmtMoney(t.totalCosts / km * 100) + ' pro 100 km'
            + (t.odometerKm != null ? '' : ' (GPS)') : '') + '</td></tr>';
      html += '</tbody></table></div>';
   }

   // the tours of the trip

   html += ' <div class="rounded-border seperatorFold gpsTourHead">Touren' + (t.tours ? ' (' + t.tours + ')' : '') + '</div>';
   html += ' <div class="rounded-border gpsTourBody">';

   if (!trip.tours.length)
      html += '<div class="gpsTourSub">Keine Tour in diesem Zeitraum. Zur Reise gehören die Touren, die zwischen Beginn und Ende der Reise starten.</div>';
   else {
      html += '<table class="gpsEventTable">';
      html += '<thead><tr><td>Start</td><td>Tour</td><td class="gpsNum">Strecke</td><td class="gpsNum">Fahrzeit</td><td class="gpsNum">km (Tacho)</td><td class="gpsNum">Kosten</td><td></td></tr></thead><tbody>';

      for (let tour of trip.tours) {
         let tt = tour.totals || {};

         html += '<tr class="gpsEventLine gpsEventClickable" title="Tour anzeigen" onclick="gpsSelectTour(' + tour.id + ')">';
         html += '<td>' + gpsFmtTime(tour.start, tour.tz) + '</td>';
         html += '<td>' + (tour.stop == null ? '<span class="gpsRecording">● </span>' : '') + gpsEscape(tour.name) + '</td>';
         html += '<td class="gpsNum">' + gpsFmtDistance(Math.max(0, tour.distance - (tour.ferryDistance || 0)))
               + (tour.ferryDistance >= 1 ? '<br/><span class="gpsTourSub">+ ' + gpsFmtDistance(tour.ferryDistance) + ' Fähre</span>' : '') + '</td>';
         html += '<td class="gpsNum">' + gpsFmtDuration(tour.driveTime) + '</td>';
         html += '<td class="gpsNum">' + (tt.odometerKm != null ? tt.odometerKm.toLocaleString('de-DE') + ' km' : '') + '</td>';
         html += '<td class="gpsNum">' + (tt.totalCosts ? gpsFmtMoney(tt.totalCosts) : '') + '</td>';
         html += '<td class="gpsTourActions"><button class="rounded-border tool-button mdi mdi-map-marker-path" type="button" title="auf der Karte anzeigen"'
               + ' onclick="event.stopPropagation(); gpsShowTour(' + tour.id + ')"></button></td>';
         html += '</tr>';
      }

      html += '</tbody></table>';
   }

   html += ' </div>';

   // all fuel stops and costs (tours and outside of a tour)

   html += ' <div class="rounded-border seperatorFold gpsTourHead"><span>Tankstopps und Ausgaben' + (trip.costs.length ? ' (' + trip.costs.length + ')' : '') + '</span>';

   if (control) {
      let at = isActive ? 0 : trip.stop;   // a finished trip: entered at its end, the time can be changed in the dialog
      html += '  <span class="gpsTourActions">';
      for (let key of gpsTripEventTypes)
         html += '<button class="rounded-border tool-button mdi ' + gpsEventTypes[key].icon + '" type="button" title="' + gpsEventTypes[key].label
               + ' ohne Tour eintragen" onclick="gpsEventDialog(\'' + key + '\', null, true' + (at ? ', ' + at : '') + ')"></button>';
      html += '  </span>';
   }

   html += ' </div>';
   html += ' <div class="rounded-border gpsTourBody">' + gpsTripCostsHtml(trip) + '</div>';
   html += '</div>';

   return html;
}

function gpsTripCostsHtml(trip)
{
   if (!trip.costs.length)
      return '<div class="gpsTourSub">Keine Tankstopps oder Ausgaben. Sie kommen aus den Touren (Ereignisse mit Preis) oder werden ohne Tour eingetragen:'
         + ' während der Reise über die Buttons in der Leiste, nachträglich über die Buttons oben rechts.</div>';

   let control = gpsHasControlRights();
   let html = '<table class="gpsEventTable">';

   html += '<thead><tr><td>Zeit</td><td>Ereignis</td><td>Tour</td><td class="gpsNum">Menge</td><td class="gpsNum">Preis</td><td class="gpsNum">km-Stand</td><td class="gpsNum">Verbrauch</td><td>Notiz</td><td></td></tr></thead><tbody>';

   for (let ev of trip.costs) {
      let type = gpsEventTypes[ev.type] || gpsEventTypes['note'];
      let onMap = ev.tourid && (ev.lat || ev.lon);
      let consumption = gpsFmtEventConsumption(ev, '<br/>');

      if (ev.type == 'fuel' && !consumption)
         consumption = ev.full === false ? '<span class="gpsTourSub">Teilbetankung</span>' : !ev.odometer ? '<span class="gpsTourSub">kein km-Stand</span>' : '';

      html += '<tr class="gpsEventLine' + (onMap ? ' gpsEventClickable' : '') + '"' + (onMap ? ' title="auf der Karte zeigen" onclick="gpsShowEventOnMap(' + ev.tourid + ', ' + ev.id + ')"' : '') + '>';
      html += '<td>' + gpsFmtTime(ev.time, ev.tz) + '</td>';
      html += '<td><span class="mdi ' + type.icon + '" style="color:' + type.color + '"></span> ' + type.label + '</td>';
      html += '<td>' + (ev.tourid ? gpsEscape(ev.tour || ('Tour ' + ev.tourid)) : '<span class="gpsTourSub">-</span>') + '</td>';
      html += '<td class="gpsNum">' + (ev.amount ? gpsFmtLiters(ev.amount) + (ev.full === false ? '<br/><span class="gpsTourSub">nicht voll</span>' : '') : '') + '</td>';
      html += '<td class="gpsNum">' + (ev.price ? gpsFmtMoney(ev.price) + (ev.amount ? '<br/><span class="gpsTourSub">' + gpsFmtMoney(ev.price / ev.amount, 3) + '/l</span>' : '') : '') + '</td>';
      html += '<td class="gpsNum">' + (ev.odometer ? ev.odometer.toLocaleString('de-DE') + ' km' : '') + '</td>';
      html += '<td class="gpsNum">' + consumption + '</td>';
      html += '<td class="gpsWrap">' + gpsEscape(ev.note) + '</td>';
      html += '<td class="gpsTourActions">';

      if (control)
         html += '<button class="rounded-border tool-button mdi mdi-lead-pencil" type="button" title="ändern" onclick="event.stopPropagation(); gpsEventDialog(\'' + ev.type + '\', ' + ev.id + ')"></button>'
               + '<button class="rounded-border tool-button mdi mdi-delete actDelete" type="button" title="löschen" onclick="event.stopPropagation(); gpsEventDelete(' + ev.id + ')"></button>';

      html += '</td></tr>';
   }

   html += '</tbody></table>';

   return html;
}

// key / value table, two pairs per row (one on phones)

function gpsDetailsTableHtml(rows)
{
   let narrow = window.innerWidth < 900;
   let half = narrow ? rows.length : Math.ceil(rows.length / 2);
   let html = '<table class="gpsDetailsTable">';

   for (let i = 0; i < half; i++) {
      let l = rows[i];
      let r = narrow ? null : rows[i + half];
      html += '<tr><td>' + l[0] + '</td><td class="gpsNum"' + (l[2] ? ' id="' + l[2] + '"' : '') + '>' + l[1] + '</td>';
      if (!narrow)
         html += r ? '<td class="gpsDetailsCol2">' + r[0] + '</td><td class="gpsNum"' + (r[2] ? ' id="' + r[2] + '"' : '') + '>' + r[1] + '</td>' : '<td></td><td></td>';
      html += '</tr>';
   }

   return html + '</table>';
}

// start (id null) or edit a trip: name, begin, end (finished trip), odometer readings, comment (edit)

function gpsTripDialog(id)
{
   let trip = id && gpsTrips ? gpsTrips.trips.find(t => t.id == id) : null;

   if (id && !trip)
      return;

   let now = Math.floor(Date.now() / 1000);
   let form = $('<div></div>').addClass('dialog-content');
   let input = function(key, label, type, value, attrs = {}) {
      let el = $('<input></input>').attr('id', 'gpsTrip_' + key).attr('type', type).addClass('rounded-border input').css('width', '100%').val(value);
      for (let a in attrs)
         el.attr(a, attrs[a]);
      form.append($('<div></div>').addClass('labelB1').html(label)).append(el);
   };

   input('name', 'Name', 'text', trip ? trip.name : 'Reise ' + new Date().toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric' }), { maxlength: 100 });
   input('start', 'Beginn', 'datetime-local', gpsToLocalInput(trip ? trip.start : now));

   if (trip && trip.stop != null)
      input('stop', 'Ende', 'datetime-local', gpsToLocalInput(trip.stop));

   input('odometer', 'km-Stand am Beginn (optional, sonst der der ersten Tour)', 'number', trip && trip.odometer ? trip.odometer : '', { min: 0, step: 1, placeholder: 'km' });

   if (trip && trip.stop != null)
      input('odometerend', 'km-Stand am Ende (optional, sonst der der letzten Tour)', 'number', trip.odometerend || '', { min: 0, step: 1, placeholder: 'km' });

   if (trip)
      form.append($('<div></div>').addClass('labelB1').html('Kommentar'))
          .append($('<textarea></textarea>').attr('id', 'gpsTrip_comment').attr('rows', 4).attr('maxlength', 2000)
                  .addClass('rounded-border input gpsTourComment').val(trip.comment || ''));

   if (!trip)
      form.append($('<div></div>').addClass('actSyncHint')
                  .html('Zur Reise gehören die Touren, die ab dem Beginn starten, und die Tankstopps / Ausgaben ohne Tour in ihrem Zeitraum.'
                        + ' Ein Beginn in der Vergangenheit übernimmt die Touren seitdem. Eine laufende Tour gehört immer dazu.'));

   let toTime = key => { let v = $('#gpsTrip_' + key).val(); return v ? Math.floor(new Date(v).getTime() / 1000) : 0; };
   let buttons = {};

   buttons['Abbrechen'] = function() { $(this).dialog('close'); };
   buttons[trip ? 'Speichern' : 'Starten'] = function() {
      let obj = { "action" : trip ? "tripupdate" : "tripstart",
                  "name" : $('#gpsTrip_name').val().trim(),
                  "start" : toTime('start'),
                  "odometer" : parseInt($('#gpsTrip_odometer').val()) || 0 };

      if (trip) {
         obj.id = trip.id;
         obj.comment = $('#gpsTrip_comment').val().trim();
         if (trip.stop != null) {
            obj.stop = toTime('stop');
            obj.odometerend = parseInt($('#gpsTrip_odometerend').val()) || 0;
         }
      }

      $(this).dialog('close');
      socket.send({ "event" : "gpstour", "object" : obj });
   };

   form.dialog({
      modal: true,
      width: Math.min(400, window.innerWidth - 20),
      title: trip ? 'Reise bearbeiten' : 'Reise starten',
      open: function() { $('#gpsTrip_name').focus().select(); },
      buttons: buttons,
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

function gpsTripStopDialog()
{
   let active = gpsTrips ? gpsTrips.active : null;

   if (!active)
      return;

   let form = $('<div></div>').addClass('dialog-content')
       .append($('<div></div>').html('Reise <b>' + gpsEscape(active.name) + '</b> beenden.'))
       .append($('<div></div>').addClass('labelB1').html('Ende'))
       .append($('<input></input>').attr('id', 'gpsTrip_stop').attr('type', 'datetime-local').addClass('rounded-border input').css('width', '100%')
               .val(gpsToLocalInput(Math.floor(Date.now() / 1000))))
       .append($('<div></div>').addClass('labelB1').html('km-Stand am Ende (optional)'))
       .append($('<input></input>').attr('id', 'gpsTrip_odometerend').attr('type', 'number').attr('min', 0).attr('step', 1).attr('placeholder', 'km')
               .addClass('rounded-border input').css('width', '100%'));

   if (gpsTours && gpsTours.active)
      form.append($('<div></div>').addClass('actSyncHint').html("Die laufende Tour '" + gpsEscape(gpsTours.active.name) + "' gehört zur Reise, sie wird nicht beendet."));

   form.dialog({
      modal: true,
      width: Math.min(400, window.innerWidth - 20),
      title: 'Reise beenden',
      buttons: {
         'Abbrechen': function() { $(this).dialog('close'); },
         'Beenden': function() {
            let v = $('#gpsTrip_stop').val();
            let stop = v ? Math.floor(new Date(v).getTime() / 1000) : 0;
            let odometer = parseInt($('#gpsTrip_odometerend').val()) || 0;
            $(this).dialog('close');
            socket.send({ "event" : "gpstour", "object" : { "action" : "tripstop", "stop" : stop, "odometer" : odometer } });
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

function gpsTripDelete(id)
{
   let trip = gpsTrips ? gpsTrips.trips.find(t => t.id == id) : null;

   if (!trip)
      return;

   confirmDialog(function() {
      socket.send({ "event" : "gpstour", "object" : { "action" : "tripdelete", "id" : id } });
   }, 'Reise <b>' + gpsEscape(trip.name) + '</b> löschen?<br/>Die Touren und Tankstopps bleiben erhalten, die anderen Ausgaben ohne Tour (Maut, Übernachtung, Camping, ...) werden mit gelöscht.', 'Löschen');
}

function gpsTourBtnSub(tour)
{
   return tour ? gpsFmtDate(tour.start, tour.tz) + ' · ' + gpsFmtDistance(tour.distance) : '';
}

// the state of the active tour behind its name (head of the tour, updated per point)

function gpsTourStateHtml()
{
   let a = gpsTours ? gpsTours.active : null;

   if (!a)
      return '';

   return '<span class="' + (a.paused ? 'gpsPaused' : 'gpsRecording') + '">' + (a.paused ? '❚❚ pausiert' : a.ferry != null ? '● auf der Fähre' : '● aktiv')
      + ' · ' + gpsFmtDistance(a.distance) + ' · ' + a.points + ' Punkte</span>';
}

// details and the event list of a tour (right side of the 'tours' view)

function gpsTourDetailsHtml(tour)
{
   if (!tour)
      return '';

   let isActive = gpsTours.active && gpsTours.active.id == tour.id;
   let stop = tour.stop != null ? tour.stop : Math.floor(Date.now() / 1000);
   let control = gpsHasControlRights();
   let t = tour.totals || {};
   let html = '';

   html += '<div class="gpsTourDetails">';
   html += ' <div class="rounded-border seperatorFold gpsTourHead"><span>' + gpsEscape(tour.name)
         + ' <span id="gpsTourState">' + (isActive ? gpsTourStateHtml() : '') + '</span></span>';
   html += '  <span class="gpsTourActions">';
   html += '   <button class="rounded-border tool-button mdi mdi-map-marker-path" type="button" title="auf der Karte anzeigen" onclick="gpsShowTour(' + tour.id + ')"> Karte</button>';

   if (control) {
      html += '   <button class="rounded-border tool-button mdi mdi-lead-pencil" type="button" title="Name und km-Stände ändern" onclick="gpsRenameTour(' + tour.id + ')"></button>';
      if (!isActive)
         html += '   <button class="rounded-border tool-button mdi mdi-delete actDelete" type="button" title="Tour mit Punkten und Ereignissen löschen" onclick="gpsDeleteTour(' + tour.id + ')"></button>';
   }

   html += '  </span></div>';

   let trip = gpsTripOfTour(tour);   // the trip the tour belongs to

   // key / value table, two pairs per row (one on phones)

   let rows = [['Start', gpsFmtTime(tour.start, tour.tz)],
               ['Ende', tour.stop != null ? gpsFmtTime(tour.stop, tour.tzend || tour.tz) : '-'],
               ['Dauer', gpsFmtDuration(stop - tour.start)],
               ['Pause', gpsFmtDuration(tour.pausetime) + (t.halts ? ' <span class="gpsTourSub">' + t.halts + 'x</span>' : '')],
               ['Fahrzeit', gpsFmtDuration(stop - tour.start - (tour.pausetime || 0) - (t.ferryTime || 0))],
               ['Strecke (GPS)', gpsTourDistanceHtml(tour, tour.distance), 'gpsTourDistance'],
               ['Punkte', tour.points, 'gpsTourPoints']];

   if (trip)
      rows.push(['Reise', '<a class="gpsLink" title="Reise anzeigen" onclick="gpsSelectTrip(' + trip.id + ')">' + gpsEscape(trip.name) + '</a>']);
   if (tour.odometer)
      rows.push(['km-Stand Start', tour.odometer.toLocaleString('de-DE') + ' km']);
   if (tour.odometerend)
      rows.push(['km-Stand Ende', tour.odometerend.toLocaleString('de-DE') + ' km']);
   if (t.odometerKm != null)
      rows.push(['Strecke (Tacho)', t.odometerKm.toLocaleString('de-DE') + ' km']);
   if (t.fuelStops)
      rows.push(['Getankt', t.fuelStops + 'x · ' + gpsFmtLiters(t.liters) + ' · ' + gpsFmtMoney(t.fuelCosts)]);
   if (t.tollCosts)
      rows.push(['Maut', gpsFmtMoney(t.tollCosts)]);
   if (t.nightCosts)
      rows.push(['Übernachtung', gpsFmtMoney(t.nightCosts)]);
   if (t.campingCosts)
      rows.push(['Camping', gpsFmtMoney(t.campingCosts)]);
   if (t.ferries)
      rows.push(['Fähre', (t.ferries > 1 ? t.ferries + 'x · ' : '') + gpsFmtDuration(t.ferryTime) + ' · ' + gpsFmtDistance(t.ferryDistance)
                 + (t.ferryCosts ? ' · ' + gpsFmtMoney(t.ferryCosts) : '')]);
   if (t.otherCosts)
      rows.push(['Sonstiges', gpsFmtMoney(t.otherCosts)]);
   if (t.totalCosts)
      rows.push(['Kosten gesamt', '<b>' + gpsFmtMoney(t.totalCosts) + '</b>']);
   if (t.previousFullAt)
      rows.push(['Volltanken vor Tour', gpsFmtDate(t.previousFullAt) + ' <span class="gpsTourSub">bei ' + t.previousFullOdometer.toLocaleString('de-DE') + ' km</span>']);
   if (t.consumption != null)
      rows.push(['Ø Verbrauch (Tacho)', gpsFmtConsumption(t.consumption) + ' <span class="gpsTourSub">auf ' + t.consumptionKm + ' km' + (t.sinceStart ? ', ab Tour-Start' : '') + '</span>']);
   if (t.consumptionGps != null)
      rows.push(['Ø Verbrauch (GPS)', gpsFmtConsumption(t.consumptionGps) + ' <span class="gpsTourSub">auf ' + Math.round(t.consumptionGpsKm) + ' km</span>']);

   html += ' <div class="rounded-border gpsTourBody gpsTourBodyFlex">' + gpsDetailsTableHtml(rows);

   if (tour.comment)        // the comment to the right of the values (below them on narrow screens)
      html += ' <div class="gpsTourCommentText">' + gpsEscape(tour.comment).replace(/\n/g, '<br/>') + '</div>';

   html += ' </div>';

   html += ' <div class="rounded-border seperatorFold gpsTourHead">Ereignisse' + (t.events ? ' (' + t.events + ')' : '') + '</div>';
   html += ' <div class="rounded-border gpsTourBody" id="gpsTourEvents">' + gpsTourEventsHtml(gpsTourEvents[tour.id]) + '</div>';
   html += '</div>';

   return html;
}

// click on an event in the list: the tour on the map, centered on the event

function gpsShowEventOnMap(tourId, eventId)
{
   gpsFocusEvent = eventId;
   gpsShowTour(tourId);
}

function gpsTourEventsHtml(data)
{
   if (!data)
      return '<div class="gpsTourSub">Ereignisse werden geladen ...</div>';

   if (!data.events.length)
      return '<div class="gpsTourSub">Keine Ereignisse. Tankstopps, Maut, Pausen, Nachtstopps, Camping, Fähren und Hinweise werden während der Aufzeichnung über die Buttons in der Leiste eingetragen, jeweils mit der aktuellen Position.</div>';

   let control = gpsHasControlRights();
   let html = '<table class="gpsEventTable">';

   html += '<thead><tr><td>Zeit</td><td>Ereignis</td><td class="gpsNum">Menge</td><td class="gpsNum">Preis</td><td class="gpsNum">km-Stand</td><td class="gpsNum">Verbrauch</td><td>Notiz</td><td></td></tr></thead><tbody>';

   for (let ev of data.events) {
      let type = gpsEventTypes[ev.type] || gpsEventTypes['note'];
      let hasPosition = ev.lat || ev.lon;

      html += '<tr class="gpsEventLine' + (hasPosition ? ' gpsEventClickable' : '') + '"' + (hasPosition ? ' title="auf der Karte zeigen" onclick="gpsShowEventOnMap(' + data.id + ', ' + ev.id + ')"' : '') + '>';
      html += '<td>' + gpsFmtTime(ev.time, ev.tz) + (ev.duration != null ? '<br/><span class="gpsTourSub">' + gpsFmtHaltEnd(ev) + '</span>' : '') + '</td>';
      html += '<td><span class="mdi ' + type.icon + '" style="color:' + type.color + '"></span> ' + type.label + '</td>';
      html += '<td class="gpsNum">' + (ev.type == 'ferry' ? gpsFmtDistance(ev.ferrydistance || 0) : '') + (ev.amount ? gpsFmtLiters(ev.amount) + (ev.full === false ? '<br/><span class="gpsTourSub">nicht voll</span>' : '') : '') + '</td>';
      html += '<td class="gpsNum">' + (ev.price ? gpsFmtMoney(ev.price) + (ev.amount ? '<br/><span class="gpsTourSub">' + gpsFmtMoney(ev.price / ev.amount, 3) + '/l</span>' : '') : '') + '</td>';
      html += '<td class="gpsNum">' + (ev.odometer ? ev.odometer.toLocaleString('de-DE') + ' km' : '') + '</td>';
      html += '<td class="gpsNum">' + gpsFmtEventConsumption(ev, '<br/>') + '</td>';
      html += '<td class="gpsWrap">' + gpsEscape(ev.note) + '</td>';
      html += '<td class="gpsTourActions">';

      if (control)
         html += '<button class="rounded-border tool-button mdi mdi-lead-pencil" type="button" title="ändern" onclick="event.stopPropagation(); gpsEventDialog(\'' + ev.type + '\', ' + ev.id + ')"></button>'
               + '<button class="rounded-border tool-button mdi mdi-delete actDelete" type="button" title="löschen" onclick="event.stopPropagation(); gpsEventDelete(' + ev.id + ')"></button>';

      html += '</td></tr>';
   }

   html += '</tbody></table>';

   return html;
}

// event 'gpstourpoints'

function processGpsTourPoints(tour)
{
   gpsShownTour = tour;

   if (currentPage != 'gpslive' || gpsView != 'tour' || !mapManager.map)
      return;

   mapManager.showTour(tour.points, tour.stop == null, tour.events, tour.tz, tour.tzend);
   mapManager.showEvents(tour.events);

   if (gpsFocusEvent) {
      mapManager.focusEvent(gpsFocusEvent);
      gpsFocusEvent = null;
   }

   if (!$('#gpsTourInfo').length)
      $('#mapcontainer').append($('<div></div>').attr('id', 'gpsTourInfo').addClass('rounded-border gpsTourInfo'));

   $('#gpsTourInfo').html(gpsTourInfoHtml(tour)).removeClass('hidden');
}

// the info box at the bottom of the tour map

function gpsTourInfoHtml(tour)
{
   let info = "'" + gpsEscape(tour.name) + "' · " + gpsFmtTime(tour.start, tour.tz)
       + (tour.stop != null ? ' - ' + gpsFmtTime(tour.stop, tour.tzend || tour.tz) : ' (aktiv)')
       + ' · ' + gpsTourDistanceHtml(tour, tour.distance) + ' · ' + tour.points.length + ' Punkte';

   if (tour.totals && tour.totals.events)
      info += '<div class="gpsTourInfoTotals">' + gpsFmtTotals(tour.totals, ' · ') + '</div>';

   return info;
}

//***************************************************************************
// Actions
//***************************************************************************

function gpsToggleRecording()
{
   if (gpsTours && gpsTours.active) {
      // ask the daemon for the end proposal first (arrival at the final position) -> gpsStopDialog()
      socket.send({ "event" : "gpstour", "object" : { "action" : "stopinfo" } });
      return;
   }

   let now = new Date();
   let defaultName = 'Tour ' + now.toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric' });

   gpsNameDialog('Tour starten', defaultName, 'Starten', function(name, odometer) {
      socket.send({ "event" : "gpstour", "object" : { "action" : "start", "name" : name, "odometer" : odometer } });
   }, true);
}

// event 'gpstourstopinfo': stop the tour now or at the arrival at the final position

function gpsStopDialog(info)
{
   let hasArrival = info.arrival != null && info.now - info.arrival > 60;
   let stillFor = hasArrival ? gpsFmtDuration(info.now - info.arrival) : '';

   let form = '<div class="dialog-content gpsStopDialog">' +
       ' <div>Aufzeichnung der Tour <b>' + gpsEscape(info.name) + '</b> beenden.</div>' +
       ' <div class="labelB1">Ende der Tour</div>' +
       ' <div><label><input type="radio" name="gpsStopMode" value="now"' + (hasArrival ? '' : ' checked') + '> jetzt (' + gpsFmtTime(info.now) + ')</label></div>';

   if (hasArrival)
      form += ' <div><label><input type="radio" name="gpsStopMode" value="arrival" checked> Ankunft ' + gpsFmtTime(info.arrival) +
              ' <span class="actSyncHint">(seit ' + stillFor + ' innerhalb von ' + info.tolerance + ' m um die Endposition)</span></label></div>';
   else
      form += ' <div class="actSyncHint">Keine Ankunft erkannt, die Position hat sich zuletzt um mehr als ' + info.tolerance + ' m bewegt.</div>';

   form += ' <div class="labelB1">km-Stand am Ende (optional)</div>' +
           ' <div><input type="number" id="gpsStopOdometer" class="rounded-border input" min="0" step="1" style="width:100%;" placeholder="km"></div>';
   form += '</div>';

   $(form).dialog({
      modal: true,
      width: 'auto',
      title: 'Tour beenden',
      buttons: {
         'Abbrechen': function() { $(this).dialog('close'); },
         'Beenden': function() {
            let mode = $('input[name=gpsStopMode]:checked').val();
            let odometer = parseInt($('#gpsStopOdometer').val()) || 0;
            $(this).dialog('close');
            socket.send({ "event" : "gpstour", "object" : { "action" : "stop", "stop" : mode == 'arrival' ? info.arrival : 0, "odometer" : odometer } });
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

function gpsRenameTour(id)
{
   let tour = gpsTours ? gpsTours.tours.find(t => t.id == id) : null;

   if (!tour)
      return;

   gpsNameDialog('Tour bearbeiten', tour.name, 'Speichern', function(name, odometer, odometerEnd, comment) {
      socket.send({ "event" : "gpstour", "object" : { "action" : "rename", "id" : id, "name" : name, "odometer" : odometer, "odometerend" : odometerEnd, "comment" : comment } });
   }, true, tour);
}

function gpsDeleteTour(id)
{
   let tour = gpsTours ? gpsTours.tours.find(t => t.id == id) : null;

   if (!tour)
      return;

   confirmDialog(function() {
      socket.send({ "event" : "gpstour", "object" : { "action" : "delete", "id" : id } });
   }, "Tour <b>" + gpsEscape(tour.name) + "</b> mit ihren Punkten und Ereignissen löschen?", 'Löschen');
}

// name and (withOdometer) the odometer at start, for a stopped tour (tour given) also at the end

function gpsNameDialog(title, value, okLabel, onOk, withOdometer = false, tour = null)
{
   let form = $('<div></div>').addClass('dialog-content')
       .append($('<div></div>').addClass('labelB1').html('Name'))
       .append($('<input></input>')
               .attr('id', 'gpsTourNameInput')
               .attr('type', 'text')
               .attr('maxlength', 100)
               .addClass('rounded-border input')
               .css('width', '100%')
               .val(value));

   let odometerInput = function(id, label, value) {
      form.append($('<div></div>').addClass('labelB1').html(label))
          .append($('<input></input>')
                  .attr('id', id)
                  .attr('type', 'number')
                  .attr('min', 0)
                  .attr('step', 1)
                  .attr('placeholder', 'km')
                  .addClass('rounded-border input')
                  .css('width', '100%')
                  .val(value || ''));
   };

   if (withOdometer) {
      odometerInput('gpsTourOdometerInput', 'km-Stand am Start (optional, für den Verbrauch)', tour ? tour.odometer : 0);

      if (tour && tour.stop != null)
         odometerInput('gpsTourOdometerEndInput', 'km-Stand am Ende', tour.odometerend);
   }

   // a comment for the whole tour (edit only, not on start)

   if (tour)
      form.append($('<div></div>').addClass('labelB1').html('Kommentar'))
          .append($('<textarea></textarea>')
                  .attr('id', 'gpsTourCommentInput')
                  .attr('rows', 4)
                  .attr('maxlength', 2000)
                  .addClass('rounded-border input gpsTourComment')
                  .val(tour.comment || ''));

   let buttons = {};

   buttons['Abbrechen'] = function() { $(this).dialog('close'); };
   buttons[okLabel] = function() {
      let name = $('#gpsTourNameInput').val().trim();
      let odometer = withOdometer ? parseInt($('#gpsTourOdometerInput').val()) || 0 : 0;
      let odometerEnd = $('#gpsTourOdometerEndInput').length ? parseInt($('#gpsTourOdometerEndInput').val()) || 0 : (tour ? tour.odometerend : 0);
      let comment = $('#gpsTourCommentInput').length ? $('#gpsTourCommentInput').val().trim() : '';
      $(this).dialog('close');
      onOk(name, odometer, odometerEnd, comment);
   };

   form.dialog({
      modal: true,
      resizable: false,
      closeOnEscape: true,
      hide: "fade",
      width: Math.min(400, window.innerWidth - 20),
      title: title,
      open: function() {
         $('#gpsTourNameInput').focus().select();
         $('#gpsTourNameInput').keypress(function(e) {
            if (e.which == 13)
               form.parent().find('.ui-dialog-buttonpane button:last').click();
         });
      },
      buttons: buttons,
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

//***************************************************************************
// Tour events - dialog (new with the current position, or edit), delete
//***************************************************************************

// standalone: a fuel stop outside of a tour (view 'fuel'), with date / time instead of 'now'

function gpsEventDialog(typeKey, id = null, standalone = false, defaultTime = null)
{
   let type = gpsEventTypes[typeKey];

   if (!type)
      return;

   let ev = null;

   if (id) {
      let lists = Object.values(gpsTourEvents).map(d => d.events);

      if (gpsShownTour)
         lists.unshift(gpsShownTour.events || []);
      if (gpsFuelList)
         lists.unshift(gpsFuelList.stops || []);
      for (let trip of Object.values(gpsTripDetails))
         lists.push(trip.costs || []);

      for (let list of lists)
         if (!ev)
            ev = list.find(e => e.id == id);
   }

   if (id && !ev)
      return;

   if (ev && ev.tourid === 0)        // the fuel list / trip costs carry the tour id, 0 -> entered outside of a tour
      standalone = true;

   let labels = { 'amount': 'Menge [l]', 'price': ['fuel', 'toll', 'ferry', 'camping'].includes(typeKey) ? 'Preis gesamt [€]' : 'Kosten [€] (optional)', 'odometer': 'km-Stand', 'note': 'Notiz' };
   let form = $('<div></div>').addClass('dialog-content gpsEventDialog')
       .append($('<div></div>').addClass('actDetailsHead').html('<span class="mdi ' + type.icon + '" style="color:' + type.color + '"></span> ' + type.label
                                                                + (standalone ? ' · außerhalb einer Tour' : ev ? ' · ' + gpsFmtTime(ev.time, ev.tz) : ' · jetzt, mit der aktuellen Position')));

   if (standalone) {
      form.append($('<div></div>').addClass('labelB1').html('Datum / Zeit' + (ev && ev.tz && gpsToLocalInput(ev.time, ev.tz) != gpsToLocalInput(ev.time) ? ' (Ortszeit ' + gpsEscape(ev.tz) + ')' : '')));
      form.append($('<input></input>').attr('id', 'gpsEv_time').attr('type', 'datetime-local').addClass('rounded-border input').css('width', '100%')
                  .val(gpsToLocalInput(ev ? ev.time : defaultTime || Math.floor(Date.now() / 1000), ev ? ev.tz : null)));
   }

   for (let field of type.fields) {
      if (field == 'full') {      // switch 'voll getankt' (checkbox.css styles input + label as a switch)
         form.append($('<div></div>').addClass('gpsEvFull')
                     .append($('<input></input>').attr('id', 'gpsEv_full').attr('type', 'checkbox').prop('checked', ev ? ev.full !== false : true))
                     .append($('<label></label>').attr('for', 'gpsEv_full').html('voll getankt')));
         continue;
      }

      form.append($('<div></div>').addClass('labelB1').html(labels[field]));

      if (field == 'note')
         form.append($('<input></input>').attr('id', 'gpsEv_note').attr('type', 'text').attr('maxlength', 200).addClass('rounded-border input').css('width', '100%').val(ev ? ev.note : ''));
      else
         form.append($('<input></input>').attr('id', 'gpsEv_' + field).attr('type', 'number').attr('min', 0).attr('step', field == 'odometer' ? 1 : 0.01)
                     .addClass('rounded-border input').css('width', '100%').val(ev && ev[field] ? ev[field] : ''));
   }

   if (typeKey == 'fuel')
      form.append($('<div></div>').addClass('actSyncHint').html('Verbrauch = Menge / km seit dem letzten Volltanken (oder dem Start). Eine Teilbetankung (Schalter „voll getankt“ aus) wird dem nächsten Volltanken zugerechnet und bekommt keinen eigenen Wert.'));

   let buttons = {};

   buttons['Abbrechen'] = function() { $(this).dialog('close'); };
   buttons['Speichern'] = function() {
      let obj = { "action" : "event", "type" : typeKey };

      if (ev)
         obj.id = ev.id;

      if (standalone) {
         let time = gpsFromLocalInput($('#gpsEv_time').val(), ev ? ev.tz : null);

         if (!ev)
            obj.tourid = 0;
         if (time > 0)
            obj.time = time;
      }

      for (let field of type.fields) {
         if (field == 'full')
            obj.full = $('#gpsEv_full').is(':checked');
         else {
            let v = $('#gpsEv_' + field).val();
            obj[field] = field == 'note' ? v.trim() : (parseFloat(v) || 0);
         }
      }

      $(this).dialog('close');
      socket.send({ "event" : "gpstour", "object" : obj });
   };

   form.dialog({
      modal: true,
      width: Math.min(400, window.innerWidth - 20),
      title: ev ? 'Ereignis ändern' : type.label + ' eintragen',
      open: function() { $('#gpsEv_' + (standalone && type.fields.includes('odometer') ? 'odometer' : type.fields[0])).focus(); },
      buttons: buttons,
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

function gpsEventDelete(id)
{
   if (mapManager.map)
      mapManager.map.closePopup();

   confirmDialog(function() {
      socket.send({ "event" : "gpstour", "object" : { "action" : "eventdelete", "id" : id } });
   }, 'Ereignis löschen?', 'Löschen');
}

// details of an event (popup, tooltip)

function gpsEventDetails(ev, sep)
{
   let parts = [];

   if (ev.duration != null)
      parts.push(gpsFmtHaltEnd(ev));
   if (ev.type == 'ferry' && ev.ferrydistance)
      parts.push(gpsFmtDistance(ev.ferrydistance));
   if (ev.amount)
      parts.push(gpsFmtLiters(ev.amount) + (ev.full === false ? ' (nicht voll)' : '') + (ev.price ? ' · ' + gpsFmtMoney(ev.price / ev.amount, 3) + '/l' : ''));
   if (ev.price)
      parts.push(gpsFmtMoney(ev.price));
   if (ev.odometer)
      parts.push(ev.odometer.toLocaleString('de-DE') + ' km');
   if (ev.consumption != null || ev.consumptionGps != null)
      parts.push(gpsFmtEventConsumption(ev, sep));
   if (ev.note)
      parts.push(gpsEscape(ev.note));

   return parts.join(sep);
}

// end and duration of a standstill ('halt'), a running one counts from its begin; a pause / night
//  stop entered during a halt carries the halt's begin as 'halttime' (the halt is not listed itself)

function gpsFmtHaltEnd(ev)
{
   let begin = ev.halttime || ev.time;
   let prefix = ev.halttime ? 'Stillstand ' + gpsFmtClock(ev.halttime, ev.time, ev.tz) + ' ' : '';

   if (ev.endtime)
      return prefix + 'bis ' + gpsFmtClock(ev.endtime, ev.time, ev.tz, ev.tzend) + ' · ' + gpsFmtDuration(ev.duration);

   return prefix + '<span class="gpsPaused">läuft</span> · ' + gpsFmtDuration(Math.floor(Date.now() / 1000) - begin);
}

// time of day, with the date only on another day than 'ref'
//   tz: time zone of 'ref' (shown before), tzEnd: the one of 'ts' if it may differ (ferry)

function gpsFmtClock(ts, ref, tz = null, tzEnd = null)
{
   let zone = tzEnd || tz;

   if (!ref || gpsFmtDate(ts, zone) != gpsFmtDate(ref, tz))
      return gpsFmtTime(ts, zone);

   let clock = z => new Date(ts * 1000).toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit', ...gpsZoneOption(z) });

   return clock(zone) + (clock(zone) != clock(tz) ? ' (Ortszeit)' : '');
}

// consumption of a fuel stop: by odometer and by GPS distance (whatever is known)

function gpsFmtEventConsumption(ev, sep)
{
   let parts = [];

   if (ev.consumption != null)
      parts.push(gpsFmtConsumption(ev.consumption) + ' <span class="gpsTourSub">Tacho ' + ev.km + ' km'
                 + (ev.since == 'start' ? ' ab Tour-Start' : ev.since ? ' seit Volltanken ' + gpsFmtDate(ev.since) : '') + '</span>');
   if (ev.consumptionGps != null)
      parts.push(gpsFmtConsumption(ev.consumptionGps) + ' <span class="gpsTourSub">GPS ' + Math.round(ev.kmGps) + ' km</span>');
   if (parts.length && ev.pendingLiters)
      parts.push('<span class="gpsTourSub">mit ' + gpsFmtLiters(ev.pendingLiters) + ' Teilbetankung</span>');

   return parts.join(sep);
}

// the totals of a tour (list, info box, control panel)

function gpsFmtTotals(t, sep)
{
   let parts = [];

   if (t.fuelStops)
      parts.push(t.fuelStops + 'x getankt · ' + gpsFmtLiters(t.liters) + ' · ' + gpsFmtMoney(t.fuelCosts));
   if (t.tollCosts)
      parts.push('Maut ' + gpsFmtMoney(t.tollCosts));
   if (t.ferryCosts)
      parts.push('Fähre ' + gpsFmtMoney(t.ferryCosts));
   if (t.nightCosts)
      parts.push('Übernachtung ' + gpsFmtMoney(t.nightCosts));
   if (t.campingCosts)
      parts.push('Camping ' + gpsFmtMoney(t.campingCosts));
   if (t.otherCosts)
      parts.push('Sonstiges ' + gpsFmtMoney(t.otherCosts));
   if (t.totalCosts)
      parts.push('<b>gesamt ' + gpsFmtMoney(t.totalCosts) + '</b>');
   if (t.consumption != null)
      parts.push('Ø ' + gpsFmtConsumption(t.consumption) + ' (Tacho, ' + t.consumptionKm + ' km)');
   if (t.consumptionGps != null)
      parts.push('Ø ' + gpsFmtConsumption(t.consumptionGps) + ' (GPS, ' + Math.round(t.consumptionGpsKm) + ' km)');
   if (t.odometerKm != null)
      parts.push(t.odometerStart.toLocaleString('de-DE') + ' - ' + t.odometerEnd.toLocaleString('de-DE') + ' km (' + t.odometerKm + ' km)');
   else if (t.odometerStart)
      parts.push('Start bei ' + t.odometerStart.toLocaleString('de-DE') + ' km');

   return parts.join(sep);
}

function gpsFmtMoney(v, digits = 2)
{
   return (v || 0).toLocaleString('de-DE', { minimumFractionDigits: digits, maximumFractionDigits: digits }) + ' €';
}

function gpsFmtLiters(v)
{
   return (v || 0).toLocaleString('de-DE', { minimumFractionDigits: 1, maximumFractionDigits: 1 }) + ' l';
}

function gpsFmtConsumption(v)
{
   return (v || 0).toLocaleString('de-DE', { minimumFractionDigits: 1, maximumFractionDigits: 1 }) + ' l/100 km';
}

//***************************************************************************
// Map control 'Zentrieren' (Leaflet button) - live map, Garmin track and activity map
//***************************************************************************

function gpsCenterControl(map, onClick, title = 'Zentrieren')
{
   return gpsMapButton(map, 'mdi-crosshairs-gps', title, onClick);
}

// a button on the map (top right), Leaflet control

// zoom in / out in the style of the other map buttons (the following of the position stays on)

function gpsZoomButtons(map)
{
   gpsMapButton(map, 'mdi-plus', 'Vergrößern', () => map.zoomIn());
   gpsMapButton(map, 'mdi-minus', 'Verkleinern', () => map.zoomOut());
}

function gpsMapButton(map, iconClass, title, onClick)
{
   let Control = L.Control.extend({
      options: { position: 'topright' },
      onAdd: function() {
         let btn = L.DomUtil.create('button', 'live-tracking-control mapCenterButton mdi ' + iconClass);
         btn.type = 'button';
         btn.title = title;
         L.DomEvent.disableClickPropagation(btn);
         L.DomEvent.on(btn, 'click', function(e) {
            L.DomEvent.preventDefault(e);
            onClick();
         });
         return btn;
      }
   });

   let control = new Control();
   map.addControl(control);

   return control;
}

//***************************************************************************
// Formatting
//***************************************************************************

function gpsEscape(text)
{
   return $('<div></div>').text(text == null ? '' : text).html();
}

// option for toLocaleString(), without a (known) zone the one of the browser

var gpsKnownZones = {};

function gpsZoneOption(tz)
{
   if (!tz)
      return {};

   if (gpsKnownZones[tz] === undefined) {
      try {
         new Intl.DateTimeFormat('de-DE', { timeZone: tz });
         gpsKnownZones[tz] = true;
      }
      catch (e) {
         gpsKnownZones[tz] = false;
      }
   }

   return gpsKnownZones[tz] ? { timeZone: tz } : {};
}

// tz: time zone of the place (tours and their events), marked if it is another time than the one of the browser

function gpsFmtTime(ts, tz = null)
{
   if (!ts)
      return '-';

   let fmt = z => new Date(ts * 1000).toLocaleString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric', hour: '2-digit', minute: '2-digit', ...gpsZoneOption(z) });
   let text = fmt(tz);

   return text + (tz && text != fmt(null) ? ' (Ortszeit)' : '');
}

// wall clock in the time zone as if it was UTC [ms]

function gpsWallClock(ts, tz)
{
   let p = {};

   for (let part of new Intl.DateTimeFormat('en-GB', { year: 'numeric', month: 'numeric', day: 'numeric', hour: 'numeric', minute: 'numeric',
                                                       second: 'numeric', hourCycle: 'h23', ...gpsZoneOption(tz) }).formatToParts(new Date(ts * 1000)))
      p[part.type] = parseInt(part.value);

   return Date.UTC(p.year, p.month - 1, p.day, p.hour, p.minute, p.second);
}

// value of an <input type="datetime-local"> (local time, 'YYYY-MM-DDTHH:MM') and back

function gpsToLocalInput(ts, tz = null)
{
   return new Date(gpsWallClock(ts, tz)).toISOString().substring(0, 16);
}

function gpsFromLocalInput(value, tz = null)
{
   let wall = Date.parse(value + 'Z');

   if (isNaN(wall))
      return 0;

   let ts = wall / 1000;

   for (let i = 0; i < 2; i++)         // the 2nd run for the days of the DST change
      ts += (wall - gpsWallClock(ts, tz)) / 1000;

   return Math.floor(ts);
}

function gpsFmtDate(ts, tz = null)
{
   if (!ts)
      return '-';

   return new Date(ts * 1000).toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric', ...gpsZoneOption(tz) });
}

function gpsFmtDuration(seconds)
{
   seconds = Math.max(0, Math.round(seconds || 0));

   let h = Math.floor(seconds / 3600);
   let m = Math.floor((seconds % 3600) / 60);

   if (h >= 24) {
      let d = Math.floor(h / 24);
      return d + ' d ' + (h % 24) + ' h';
   }

   if (h)
      return h + ' h ' + m + ' min';

   return m + ' min';
}

// the GPS distance of a tour: driven and, separately, on the ferries ('distance' may be newer than
//  the totals: while on the ferry the growth since then is ferry too, 'gpsDistance' is the distance
//  of the active tour at the time of the totals)

function gpsTourDistanceHtml(tour, distance)
{
   let t = (tour && tour.totals) || {};
   let ferry = t.ferryDistance || 0;
   let active = gpsTours ? gpsTours.active : null;

   if (tour && active && active.id == tour.id && active.ferry != null && t.gpsDistance != null)
      ferry += Math.max(0, distance - t.gpsDistance);

   if (ferry < 1)
      return gpsFmtDistance(distance);

   return gpsFmtDistance(Math.max(0, distance - ferry)) + ' <span class="gpsTourSub">+ ' + gpsFmtDistance(ferry) + ' Fähre</span>';
}

function gpsFmtDistance(meters)
{
   meters = meters || 0;

   if (meters < 1000)
      return Math.round(meters) + ' m';

   return (meters / 1000).toLocaleString('de-DE', { minimumFractionDigits: 1, maximumFractionDigits: 1 }) + ' km';
}
