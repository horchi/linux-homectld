/*
 *  chart.js
 *
 *  (c) 2020 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 */

var currentRequest = null;
var chartFollow = true;         // the shown range ends 'now' and moves on with the refresh
var lastChartData = null;       // zum Neuzeichnen nach Änderung der Achsen-Einstellungen
var chartPalette = ['#3498db','#f39c12','#2ecc71','#e74c3c','#9b59b6','#1abc9c','#e67e22','#ec407a','#f1c40f','#95a5a6','#00bcd4'];

//***************************************************************************
// Einstellungen der Y-Achsen (je Einheit: Seite, sichtbar, Min / Max), im Browser gespeichert
//***************************************************************************

function getChartAxisConfig()
{
   try {
      var raw = localStorage.getItem(storagePrefix + 'ChartAxes');
      return raw ? JSON.parse(raw) : {};
   }
   catch (e) {
      return {};
   }
}

function saveChartAxisConfig(cfg)
{
   try {
      localStorage.setItem(storagePrefix + 'ChartAxes', JSON.stringify(cfg || {}));
   }
   catch (e) {
      console.log("saveChartAxisConfig error:", e);
   }
}

function drawCharts(dataObject)
{
   abLeaveCompare();                    // z.B. ein Lesezeichen während des A/B-Vergleichs

   var root = document.getElementById("chartContainer");

   pageScrollHold();                    // the rebuild below clamps the scroll position (main.js)

   if (!root) {
      pageScrollTrack('chart', '#chartContainer');

      $('#container').removeClass('hidden');
      $('#dashboardMenu').removeClass('hidden');
      $('#dashboardMenu').html('');

      document.getElementById("dashboardMenu").innerHTML =
         '<div class="chartHeader">' +
         '  <div id="chartTitle" class="chartTitle"></div>' +
         '  <div id="chartBookmarks" class="chartBookmarks"></div>' +
         '</div>';

      document.getElementById("container").innerHTML =
         '<div class="chartCard">' +
         '  <div id="chartContainer" class="chartContainer">' +
         '    <canvas id="chartCanvas" class="chartCanvas"></canvas>' +
         '  </div>' +
         '  <div class="chartButtons">' +
         '    <div class="chartButtonsLeft">' +
         '      <button type="button" class="chartButton" title="Achsen ein-/ausblenden und skalieren" onclick="openAxisSettings()">Achsen</button>' +
         '      <button type="button" class="chartButton" title="zwei Zeitspannen übereinander legen (Trigger-Suche oder manuell)" onclick="openCompareABDialog()">A / B</button>' +
         '    </div>' +
         '    <div class="chartNav">' +
         '    <div class="chartSegment">' +
         '      <button class="chartButton" title="30 Tage zurück" onclick="chartSelect(\'prevmonth\')">&#10094;&#10094; <span class="chartLong">Monat</span><span class="chartShort">M</span></button>' +
         '      <button class="chartButton" title="7 Tage zurück" onclick="chartSelect(\'prevweek\')">&#10094; <span class="chartLong">Woche</span><span class="chartShort">W</span></button>' +
         '      <button class="chartButton" title="1 Tag zurück" onclick="chartSelect(\'prev\')">&#10094; <span class="chartLong">Tag</span><span class="chartShort">T</span></button>' +
         '    </div>' +
         '    <button class="chartButton chartButtonNow" onclick="chartSelect(\'now\')">Jetzt</button>' +
         '    <div class="chartSegment">' +
         '      <button class="chartButton" title="1 Tag vor" onclick="chartSelect(\'next\')"><span class="chartLong">Tag</span><span class="chartShort">T</span> &#10095;</button>' +
         '      <button class="chartButton" title="7 Tage vor" onclick="chartSelect(\'nextweek\')"><span class="chartLong">Woche</span><span class="chartShort">W</span> &#10095;</button>' +
         '      <button class="chartButton" title="30 Tage vor" onclick="chartSelect(\'nextmonth\')"><span class="chartLong">Monat</span><span class="chartShort">M</span> &#10095;&#10095;</button>' +
         '    </div>' +
         '    </div>' +
         '    <div class="chartInputs">' +
         '      <label class="chartField"><span>Start</span><input class="chartInput" type="date" onchange="chartSelect(\'setstart\')" id="chartStart" min="2020-01-01"></input></label>' +
         '      <label class="chartField"><span>Tage</span><input class="chartInput chartInputRange" onchange="chartSelect(\'range\')" id="chartRange" type="number" step="0.25" min="0.25" value="' + theChartRange + '"></input></label>' +
         '    </div>' +
         '    <div class="chartRefresh"><input id="refresh" type="checkbox" onclick="toggleChartRefresh()"/><label for="refresh">Refresh</label></div>' +
         '  </div>' +
         '</div>' +
         '<div class="chartSelectors">' +
         '  <input id="chartSelFilter" class="chartInput chartSelFilter" type="search" placeholder="Filter: expression... (Titel, Typ:Adresse)"' +
         '         oninput="chartFilterSensors(true)"></input>' +
         '  <div id="chartSelector" class="chartSelList"></div>' +
         '</div>';

      $('#chartSelFilter').val(localStorage.getItem(storagePrefix + 'chartFilter') || '');
   }

   var startInput = document.getElementById("chartStart");

   if (document.activeElement != startInput)       // not while typing
      startInput.valueAsDate = theChartStart;

   root = document.getElementById("chartCanvas");

   if (theChart != null) {
      theChart.destroy();
      theChart = null;
   }

   // Farben aus dem aktiven Theme

   var style = getComputedStyle(document.documentElement);
   var cssVar = function(name, def) { var v = style.getPropertyValue(name).trim(); return v != '' ? v : def; };
   var fontColor = cssVar('--fontColor', 'white');
   var gridColor = cssVar('--neutral2', '#545454');
   var mutedColor = cssVar('--neutral4', '#a3a3a3');
   var tipBackground = cssVar('--neutral1', '#454545');
   var multiDay = theChartRange > 1;

   var data = {
      type: "line",
      data: {
         labels: [],
         datasets: []
      },
      options: {
         responsive: true,
         maintainAspectRatio: false,
         animation: { duration: 300 },
         tooltips: {
            mode: "chartTime",                  // siehe Chart.Interaction.modes.chartTime
            intersect: false,
            itemSort: function(a, b) { return a.datasetIndex - b.datasetIndex; },
            backgroundColor: tipBackground,
            titleFontColor: fontColor,
            bodyFontColor: fontColor,
            borderColor: gridColor,
            borderWidth: 1,
            xPadding: 10,
            yPadding: 8,
            caretPadding: 6,
            cornerRadius: 6,
            // Text-Bänder: der Zustand zur Zeit am Fadenkreuz (nicht über den Index, die Abschnitte haben
            //   ein eigenes Raster), bei Linien dazu in afterBody, sonst trägt ihr eigenes Item den Tooltip

            filter: function(item, d) { return !hasLines || d.datasets[item.datasetIndex].logical != 'text'; },
            callbacks: {
               title: function() {
                  var time = tooltipTime(this);
                  return time != null ? moment(time).format('dd DD.MM.YYYY HH:mm') : '';
               },
               afterBody: function(items, d) {
                  if (!hasLines)
                     return [];
                  var time = tooltipTime(this);
                  return d.datasets.filter(function(ds) { return ds.logical == 'text'; }).map(function(ds) {
                     var seg = time != null ? textLaneStateAt(ds, time) : null;
                     return ' ' + ds.label + ': ' + (seg ? seg.text : '-');
                  });
               },
               label: function(item, d) {
                  var ds = d.datasets[item.datasetIndex];
                  if (ds.logical == 'text') {
                     var time = tooltipTime(this);
                     var seg = time != null ? textLaneStateAt(ds, time) : null;
                     return ' ' + ds.label + ': ' + (seg ? seg.text : '-');
                  }
                  if (ds.logical == 'state')
                     return ' ' + ds.label + ': ' + (item.yLabel > 0 ? 'An' : 'Aus');
                  if (ds.logical == 'duty')
                     return ' ' + ds.label + ': ' + Math.round(item.yLabel * 100) + ' % an';
                  return ' ' + ds.label + ': ' + item.yLabel.toLocaleString(undefined, { maximumFractionDigits: 2 })
                     + (ds.unit ? ' ' + ds.unit : '') + tooltipTimeHint(this, ds.data[item.index]);
               }
            }
         },
         hover: {
            mode: "chartTime",
            intersect: false
         },
         legend: {
            display: true,
            position: 'top',
            labels: {
               filter: function(item, d) { return !d.datasets[item.datasetIndex].logical; },   // Bänder haben ihren Titel links
               fontColor: fontColor,
               usePointStyle: true,
               boxWidth: 8,
               padding: 14
            }
         },
         scales: {
            xAxes: [{
               type: "time",
               distribution: "linear",
               display: true,
               time: {
                  displayFormats: {
                     millisecond: 'HH:mm:ss',
                     second: 'HH:mm:ss',
                     minute: 'HH:mm',
                     hour: multiDay ? 'DD.MM. HH:mm' : 'HH:mm',
                     day: 'DD.MM.',
                     week: 'DD.MM.',
                     month: 'MMM YYYY',
                     quarter: 'MMM YYYY',
                     year: 'YYYY' }
               },
               ticks: {
                  autoSkip: true,          // Anzahl aus Breite / Labelgröße
                  autoSkipPadding: 30,
                  maxRotation: 0,
                  padding: 8,
                  fontColor: mutedColor
               },
               gridLines: {
                  color: gridColor,
                  drawBorder: false,
                  drawTicks: false,
                  borderDash: [3,4]
               }
            }],
         }
      }
   };

   // console.log("dataObject: " + JSON.stringify(dataObject, undefined, 4));

   var colors = chartPalette;
   var yAxes = [];
   var knownUnits = {};
   var sensorColors = {};

   var lanes = [];          // Index der Datasets mit logischen Werten (Statusbänder)
   var hasLines = dataObject.rows.some(function(r) { return r.logical != 'text'; });   // für den Tooltip

   for (var i = 0; i < dataObject.rows.length; i++) {
      var unit = valueFacts[dataObject.rows[i].key].unit;
      var color = colors[i % colors.length];
      var dataset = {};

      sensorColors[dataObject.rows[i].key] = color;

      // logische Werte (siehe wsactions.c): unsichtbares Dataset auf eigener Achse für Tooltip
      //  und Zeitachse, gezeichnet wird es vom statusLanesPlugin als Band unter dem Chart

      if (dataObject.rows[i].logical) {
         lanes.push(data.data.datasets.length);
         data.data.datasets.push({
            data: dataObject.rows[i].data,
            label: dataObject.rows[i].title,
            logical: dataObject.rows[i].logical,
            segments: dataObject.rows[i].logical == 'text' ? textLaneSegments(dataObject.rows[i].data) : null,
            backgroundColor: color,
            borderColor: color,
            showLine: false,
            fill: false,
            pointRadius: 0,
            pointHoverRadius: 0,
            pointHitRadius: 0,
            yAxisID: 'logical'
         });
         continue;
      }

      if (knownUnits[unit] == null) {
         // eine Y-Achse pro Einheit, abwechselnd links / rechts, Gitter nur von der ersten (in deren Farbe);
         //   Seite, Sichtbarkeit und Min / Max aus den Achsen-Einstellungen (openAxisSettings())

         var axisCfg = getChartAxisConfig()[unit] || {};
         var ticks = { padding: 8, maxTicksLimit: 10, fontColor: color };

         if (axisCfg.min != null && !isNaN(parseFloat(axisCfg.min)))
            ticks.min = parseFloat(axisCfg.min);
         if (axisCfg.max != null && !isNaN(parseFloat(axisCfg.max)))
            ticks.max = parseFloat(axisCfg.max);

         knownUnits[unit] = true;
         yAxes.push({
            id: unit,
            display: !axisCfg.hidden,
            position: axisCfg.position == 'left' || axisCfg.position == 'right' ? axisCfg.position : (yAxes.length % 2 ? 'right' : 'left'),
            ticks: ticks,
            gridLines: { color: color + '80', zeroLineColor: mutedColor, drawBorder: false, drawTicks: false,
                         borderDash: [5,5], drawOnChartArea: yAxes.length == 0 },
            scaleLabel: { display: unit != '', fontColor: color, labelString: unit }
         });
      }

      dataset["data"] = dataObject.rows[i].data;
      dataset["backgroundColor"] = color;
      dataset["borderColor"] = color;
      dataset["label"] = dataObject.rows[i].title;
      dataset["unit"] = unit;
      dataset["borderWidth"] = 2;
      dataset["fill"] = false;
      dataset["lineTension"] = 0.2;
      dataset["pointRadius"] = 0;
      dataset["pointHoverRadius"] = 4;
      dataset["pointHoverBorderColor"] = fontColor;
      dataset["pointHoverBorderWidth"] = 2;
      dataset["yAxisID"] = unit;

      data.data.datasets.push(dataset);
   }

   if (lanes.length)
      setupStatusLanes(data, yAxes, lanes, { gridColor: gridColor, mutedColor: mutedColor, background: cssVar('--neutral1', '#454545') });

   // vertical line at the position of the tooltip (mouse over), through the plot and the status lanes

   var lanesHeight = lanes.length ? data.options.scales.xAxes[0].ticks.padding - 8 : 0;

   data.plugins = (data.plugins || []).concat([chartCrosshairPlugin(mutedColor, lanesHeight)]);    // main.js

   data.options.scales.yAxes = yAxes;
   var end = chartAddDays(new Date(theChartStart.getTime()), theChartRange);

   $("#chartTitle").html(moment(theChartStart).format('dd DD.MM.YYYY HH:mm') + ' &ndash; ' + moment(end).format('dd DD.MM.YYYY HH:mm'));
   $("#chartSelector").html("");

   updateChartBookmarks();

   for (var i = 0; i < dataObject.sensors.length; i++) {
      // console.log("sensor " + dataObject.sensors[i].id);
      var fact = valueFacts[dataObject.sensors[i].id];

      var color = sensorColors[dataObject.sensors[i].id];
      var unit = fact && fact.unit ? ' <span class="chartSelUnit">' + fact.unit + '</span>' : '';
      var html = '<div class="chartSel"><input id="checkChartSel_' + dataObject.sensors[i].id +
          '" type="checkbox" onclick="chartSelect(\'choice\')" ' + (dataObject.sensors[i].active ? 'checked' : '') +
          '/><label for="checkChartSel_' + dataObject.sensors[i].id + '"' + (color ? ' style="--selColor:' + color + '"' : '') + '>'
          + dataObject.sensors[i].title + unit + '</label></div>';
      $("#chartSelector").append($(html).attr('data-filter', dataObject.sensors[i].id + '\n' + dataObject.sensors[i].title
                                              + (fact && fact.title ? '\n' + fact.title : '')));
   }

   chartFilterSensors(false);

   lastChartData = dataObject;
   theChart = new Chart(root.getContext("2d"), data);

   // calc container size

   $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - 15);
   window.onresize = function() {
      $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - 15);
   };

   pageScrollRestore('chart');
}

//***************************************************************************
// Statusbänder für logische Werte
//   je Sensor ein Band zwischen Plot und Zeitachse, Titel links
//   'state': an (0/1), 'duty': Einschaltdauer 0..1 als Deckkraft,
//   'text': ein Abschnitt je Zustand (z.B. Status der Heizung), Farbe je Zustand, Text im Abschnitt
//***************************************************************************

function setupStatusLanes(data, yAxes, lanes, colors)
{
   var laneGap = 5, top = 10;
   var font = '11px ' + Chart.defaults.global.defaultFontFamily;

   // Höhe und Lage der Bänder, die Text-Bänder höher (Platz für den Text)

   var laneTop = [], laneH = [];
   var lanesHeight = top;

   for (var i = 0; i < lanes.length; i++) {
      laneTop.push(lanesHeight);
      laneH.push(data.data.datasets[lanes[i]].logical == 'text' ? 18 : 14);
      lanesHeight += laneH[i] + laneGap;
   }

   // Platz für die Titel links

   var ctx = document.createElement('canvas').getContext('2d');
   ctx.font = font;
   var labelWidth = 60;

   for (var i = 0; i < lanes.length; i++)
      labelWidth = Math.max(labelWidth, ctx.measureText(data.data.datasets[lanes[i]].label).width + 14);

   labelWidth = Math.min(labelWidth, 160);

   // die Titel stehen links: Platz über die erste sichtbare linke Y-Achse, ohne eine (alle rechts
   //   oder ausgeblendet) über die Achse 'logical'

   var leftAxis = yAxes.find(function(a) { return a.position == 'left' && a.display !== false; });

   if (leftAxis)
      leftAxis.afterFit = function(scale) { scale.width = Math.max(scale.width, labelWidth); };

   yAxes.push({
      id: 'logical',
      display: true,
      position: 'left',
      ticks: { display: false, min: 0, max: 1 },
      gridLines: { display: false, drawBorder: false },
      afterFit: function(scale) { scale.width = leftAxis ? 0 : labelWidth; }
   });

   // Zeitachse unter die Bänder schieben

   data.options.scales.xAxes[0].ticks.padding = 8 + lanesHeight;

   data.plugins = [{
      afterDraw: function(chart) {
         var c = chart.ctx;
         var area = chart.chartArea;
         var xScale = chart.scales['x-axis-0'];

         c.save();
         c.font = font;
         c.textBaseline = 'middle';
         c.textAlign = 'right';

         for (var l = 0; l < lanes.length; l++) {
            var ds = chart.data.datasets[lanes[l]];
            var y = area.bottom + laneTop[l];
            var h = laneH[l];
            var points = ds.data || [];

            // Titel (gekürzt)

            var title = ds.label;
            while (title.length > 1 && c.measureText(title).width > labelWidth - 10)
               title = title.slice(0, -2) + '…';

            c.fillStyle = colors.mutedColor;
            c.fillText(title, area.left - 6, y + h / 2);

            // Hintergrund

            c.fillStyle = colors.background;
            c.fillRect(area.left, y, area.right - area.left, h);

            if (chart.getDatasetMeta(lanes[l]).hidden || !points.length)
               continue;

            c.save();
            c.beginPath();
            c.rect(area.left, y, area.right - area.left, h);
            c.clip();

            if (ds.logical == 'text') {
               drawTextLane(c, xScale, ds, y, h, area);
               c.restore();
               continue;
            }

            drawStateLane(c, xScale, ds, y, h);
            c.restore();
         }

         c.restore();
      }
   }];
}

// Band eines logischen Werts: 'state' an (y > 0) in der Farbe des Datasets, 'duty' Einschaltdauer als Deckkraft

function drawStateLane(c, xScale, ds, y, h)
{
   var points = ds.data || [];

   // typischer Abstand der Samples -> Lücken ohne Daten nicht füllen

   var times = points.map(function(p) { return moment(p.x).valueOf(); });
   var diffs = [];
   for (var i = 1; i < times.length; i++) diffs.push(times[i] - times[i-1]);
   diffs.sort(function(a, b) { return a - b; });
   var step = diffs.length ? diffs[Math.floor(diffs.length / 2)] : 5*60*1000;

   c.fillStyle = ds.borderColor;

   for (var i = 0; i < points.length; i++) {
      var v = points[i].y;
      if (!(v > 0))
         continue;

      var t1 = i + 1 < times.length ? Math.min(times[i+1], times[i] + 2*step) : times[i] + step;
      var x0 = Math.floor(xScale.getPixelForValue(times[i]));
      var x1 = Math.ceil(xScale.getPixelForValue(t1));

      c.globalAlpha = ds.logical == 'duty' ? 0.15 + 0.85 * Math.min(v, 1) : 1;
      c.fillRect(x0, y, Math.max(x1 - x0, 1), h);
   }

   c.globalAlpha = 1;
}

// Lage eines Bands im Plot: ohne Höhe über die ganze Höhe, sonst mittig

function laneBox(area, height)
{
   var h = height ? Math.min(height, area.bottom - area.top) : area.bottom - area.top;
   return { y: area.top + (area.bottom - area.top - h) / 2, h: h };
}

// Chart.js Plugin: ein Band eines logischen Werts (Chart-Widget), Hintergrund in background

function stateLanePlugin(ds, height, background)
{
   return {
      beforeDatasetsDraw: function(chart) {
         var c = chart.ctx;
         var area = chart.chartArea;
         var box = laneBox(area, height);

         c.save();
         c.beginPath();
         c.rect(area.left, box.y, area.right - area.left, box.h);
         c.clip();
         c.fillStyle = background;
         c.fillRect(area.left, box.y, area.right - area.left, box.h);
         drawStateLane(c, chart.scales['x-axis-0'], ds, box.y, box.h);
         c.restore();
      }
   };
}

//***************************************************************************
// Text-Bänder
//   die Abschnitte liefert der Server (wsactions.c) als { x: Beginn, x2: letztes Sample, y: Code, text },
//   ein Abschnitt reicht bis zum nächsten, außer nach einer Lücke ohne Daten (> 20 Minuten)
//***************************************************************************

function textLaneSegments(points)
{
   var gap = 20*60*1000;
   var sampleStep = 60*1000;     // nach dem letzten Sample eines Abschnitts noch eine Minute
   var codes = {}, texts = {};

   var segments = points.map(function(p) {
      codes[p.y] = true;
      texts[p.text] = true;
      return { t0: moment(p.x).valueOf(), t2: moment(p.x2).valueOf(), code: p.y, text: p.text };
   });

   for (var i = 0; i < segments.length; i++) {
      var next = i + 1 < segments.length ? segments[i+1].t0 : null;
      segments[i].t1 = next != null && next - segments[i].t2 <= gap ? next : segments[i].t2 + sampleStep;
   }

   // Farbe je Zustand: über den Code, ohne eindeutigen Code (z.B. alle 0) über den Text

   var byCode = Object.keys(codes).length >= Object.keys(texts).length;

   segments.forEach(function(seg) { seg.color = textLaneColor(byCode ? seg.code : seg.text); });

   return segments;
}

function textLaneColor(key)
{
   var n = Number(key);

   if (typeof key !== 'number' || isNaN(n)) {
      n = 0;
      for (var i = 0; i < String(key).length; i++)
         n = (n * 31 + String(key).charCodeAt(i)) | 0;
      n = Math.abs(n);
   }

   return 'hsl(' + Math.round((n * 137.508) % 360) + ', 55%, 42%)';   // goldener Winkel -> benachbarte Codes verschieden
}

// Chart des Verlaufs eines Text-Sensors (Chart-Dialog, Chart-Widget):
//   Anfang und Ende jedes Abschnitts als unsichtbare Punkte (der Tooltip nimmt den nächsten),
//   gezeichnet werden die Abschnitte über die ganze Höhe

function textSegmentPoints(segments)
{
   var points = [];

   segments.forEach(function(seg) {
      points.push({ x: seg.t0, y: 0.5, seg: seg });
      points.push({ x: seg.t1 - 1, y: 0.5, seg: seg });
   });

   return points;
}

function textSegmentsPlugin(segments, fontSize, height)    // height: Höhe des Bands (mittig), ohne die ganze Höhe
{
   var font = fontSize + 'px ' + Chart.defaults.global.defaultFontFamily;

   return {
      beforeDatasetsDraw: function(chart) {
         var c = chart.ctx;
         var area = chart.chartArea;
         var box = laneBox(area, height);

         c.save();
         c.font = font;
         c.textBaseline = 'middle';
         drawTextLane(c, chart.scales['x-axis-0'], { segments: segments }, box.y, box.h, area);
         c.restore();
      }
   };
}

var textSegmentTooltipCallbacks = {
   title: function(items, d) { return items.length ? d.datasets[0].data[items[0].index].seg.text : ''; },
   label: function(item, d) {
      var seg = d.datasets[0].data[item.index].seg;
      return moment(seg.t0).format('dd DD.MM. HH:mm') + ' - ' + moment(seg.t1).format('HH:mm')
         + ' (' + textDurationShort(seg.t1 - seg.t0) + ')';
   }
};

// Dauer kurz: '45 min', '6 h 20 min', '2 d 3 h'

function textDurationShort(ms)
{
   var min = Math.max(0, Math.round(ms / 60000));

   if (min < 60)
      return min + ' min';

   var h = Math.floor(min / 60);

   if (h < 24)
      return h + ' h' + (min % 60 ? ' ' + (min % 60) + ' min' : '');

   return Math.floor(h / 24) + ' d' + (h % 24 ? ' ' + (h % 24) + ' h' : '');
}

function textLaneStateAt(ds, time)
{
   var segs = ds.segments || [];

   for (var i = 0; i < segs.length; i++) {
      if (time >= segs[i].t0 && time < segs[i].t1)
         return segs[i];
   }

   return null;
}

// Zeit am Fadenkreuz (das aktive Element, wie chartCrosshairPlugin), tooltip: 'this' der Callbacks

function tooltipTime(tooltip)
{
   var chart = tooltip._chart;
   var active = tooltip._active;

   if (!chart || !active || !active.length)
      return null;

   return moment(chart.data.datasets[active[0]._datasetIndex].data[active[0]._index].x).valueOf();
}

// Raster der Werte des Servers in ms (siehe wsactions.c, performChartData())

function chartStepMs()
{
   return (theChartRange > 20 ? 360 : theChartRange > 3 ? 60 : 5) * 60000;
}

// Zeit des Werts, wenn er nicht vom Fadenkreuz stammt (Lücke in den Samples des Sensors)

function tooltipTimeHint(tooltip, point)
{
   var time = tooltipTime(tooltip);

   if (time == null || Math.abs(moment(point.x).valueOf() - time) <= chartStepMs())
      return '';

   return ' (' + moment(point.x).format(moment(point.x).isSame(time, 'day') ? 'HH:mm' : 'DD.MM. HH:mm') + ')';
}

// Tooltip / Hover der Chart-Seite: je Dataset der Punkt, der zeitlich am nächsten liegt. Der Modus 'index'
//   nimmt überall den n-ten Punkt, die Sensoren haben aber unterschiedlich viele Samples.
//   Das erste Element liegt am Zeiger und bestimmt Fadenkreuz und Zeit, Linien die dort noch nicht
//   oder nicht mehr laufen fehlen im Tooltip

Chart.Interaction.modes.chartTime = function(chart, e)
{
   var pointerX = e.native ? e.x : Chart.helpers.getRelativePosition(e, chart).x;
   var metas = chart._getSortedVisibleDatasetMetas();
   var isText = function(meta) { return chart.data.datasets[meta.index].logical == 'text'; };
   var lines = metas.filter(function(meta) { return !isText(meta); });

   var nearest = function(meta, x) {
      var best = null;
      meta.data.forEach(function(el) {
         if (!el._view.skip && (!best || Math.abs(el._view.x - x) < Math.abs(best._view.x - x)))
            best = el;
      });
      return best;
   };

   // die Text-Bänder nur ohne Linien, ihre Punkte sind die Abschnitte

   var anchor = null;

   (lines.length ? lines : metas).forEach(function(meta) {
      var el = nearest(meta, pointerX);
      if (el && (!anchor || Math.abs(el._view.x - pointerX) < Math.abs(anchor._view.x - pointerX)))
         anchor = el;
   });

   if (!anchor)
      return [];

   var timeOf = function(el) { return moment(chart.data.datasets[el._datasetIndex].data[el._index].x).valueOf(); };
   var time = timeOf(anchor);
   var elements = [anchor];

   metas.forEach(function(meta) {
      if (meta.index == anchor._datasetIndex)
         return;

      var el = nearest(meta, anchor._view.x);

      if (!el)
         return;

      var outside = el._index == 0 ? timeOf(el) - time : el._index == meta.data.length - 1 ? time - timeOf(el) : 0;

      if (isText(meta) || outside <= chartStepMs())
         elements.push(el);
   });

   return elements;
};

function drawTextLane(c, xScale, ds, y, h, area)
{
   c.textAlign = 'center';

   (ds.segments || []).forEach(function(seg) {
      var x0 = Math.max(Math.floor(xScale.getPixelForValue(seg.t0)), area.left);
      var x1 = Math.min(Math.ceil(xScale.getPixelForValue(seg.t1)), area.right);

      if (x1 < area.left || x0 > area.right)
         return;

      var w = Math.max(x1 - x0, 1);

      c.fillStyle = seg.color;
      c.fillRect(x0, y, w, h);

      // Text nur wenn er in den (sichtbaren) Abschnitt passt

      if (seg.text && c.measureText(seg.text).width + 8 <= w) {
         c.fillStyle = '#fff';
         c.fillText(seg.text, x0 + w / 2, y + h / 2 + 1);
      }
   });
}

//***************************************************************************
// Filter der Sensorauswahl
//   regulärer Ausdruck (ohne Groß-/Kleinschreibung) auf Titel und Typ:Adresse,
//   blendet nur aus, die Auswahl (checked) bleibt erhalten
//***************************************************************************

function chartFilterSensors(store)
{
   var input = $('#chartSelFilter');
   var expr = input.val() || '';
   var regexp = null;

   if (store)
      localStorage.setItem(storagePrefix + 'chartFilter', expr);

   if (expr != '') {
      try {
         regexp = new RegExp(expr, 'i');
      }
      catch (err) {
         regexp = null;      // unvollständig während der Eingabe (z.B. '('), kein Filter
      }
   }

   input.toggleClass('chartSelFilterInvalid', expr != '' && !regexp);

   $('#chartSelector .chartSel').each(function() {
      var fields = ($(this).attr('data-filter') || '').split('\n');
      $(this).toggle(!regexp || fields.some(function(f) { return regexp.test(f); }));
   });
}

function getSensors()
{
   var sensors = "";
   var root = document.getElementById("chartSelector");
   var elements = root.querySelectorAll("[id^='checkChartSel_']");

   for (var i = 0; i < elements.length; i++) {
      if (elements[i].checked) {
         var id = elements[i].id.substring(elements[i].id.indexOf("_") + 1);
         sensors += id + ",";
       }
   }

   return sensors;
}

var refreshTimer = null;

// switched on: refresh at once, the next one is started by the answer (drawCharts() -> setRefreshTimer())

function toggleChartRefresh()
{
   stopChartRefresh();

   if ($('#refresh').is(":checked"))
      refresh();
}

// also on leaving the page (mainMenuSel())

function stopChartRefresh()
{
   if (refreshTimer)
      clearTimeout(refreshTimer);

   refreshTimer = null;
}

// the refresh ends (e.g. A/B comparison): timer stopped and checkbox off

function chartRefreshOff()
{
   stopChartRefresh();
   $('#refresh').prop('checked', false);
}

function setRefreshTimer()
{
   stopChartRefresh();

   if ($('#refresh').is(":checked")) {
      refreshTimer = setTimeout(function() {
         refresh();
         console.log("refresh");
      }, 120000);
   }
}

function refresh()
{
   if (abState.active || abState.pending) {  // A/B-Vergleich / Trigger-Suche, der Refresh endet hier
      chartRefreshOff();
      return;
   }

   var sensors = currentRequest ? currentRequest.sensors : config.chartSensors;
   var now = new Date();

   // a range which ended 'now' moves on, a range of the past stays

   if (chartFollow && chartAddDays(new Date(theChartStart.getTime()), theChartRange).getTime() < now.getTime())
      theChartStart = chartAddDays(now, -theChartRange);

   var jsonRequest = {};
   prepareChartRequest(jsonRequest, sensors, theChartStart, theChartRange, "chart");
   currentRequest = jsonRequest;
   console.log("do refresh", JSON.stringify(currentRequest, undefined, 4));
   socket.send({ "event" : "chartdata", "object" : currentRequest });
   showProgressDialog();
}

function sameSensors(a, b)
{
   // Sensorlisten 'T:0x1,T:0x2,' unabhängig von Reihenfolge und leeren Einträgen vergleichen

   var norm = function(s) { return (s || '').split(',').filter(function(e) { return e != ''; }).sort().join(','); };
   return norm(a) != '' && norm(a) == norm(b);
}

function updateChartBookmarks()
{
   var html = '';

   if (localStorage.getItem(storagePrefix + 'Rights') & 0x08 || localStorage.getItem(storagePrefix + 'Rights') & 0x10)
      html += '<button title="Lesezeichen hinzufügen" class="chartBookmarkButton chartBookmarkIcon" onclick="addBookmark()">&#128209;</button>'
         + '<button title="zum Löschen hier ablegen" ondrop="dropBm(event)" ondragover="allowDropBm(event)" class="chartBookmarkButton chartBookmarkIcon">&#128465;</button>'
         + '<span class="chartBookmarkSep"></span>';

   if (chartBookmarks != null) {
      for (var i = 0; i < chartBookmarks.length; i++)
         html += '<button class="chartBookmarkButton' + (sameSensors(chartBookmarks[i].sensors, config.chartSensors) ? ' chartBookmarkActive' : '')
            + '" ondragstart="dragBm(event, \'' + chartBookmarks[i].name + '\')" draggable="true" onclick="chartSelectBookmark(\'' + chartBookmarks[i].sensors + '\')">' + chartBookmarks[i].name + '</button>';
   }


   $("#chartBookmarks").html(html);

   setRefreshTimer();
}

function dragBm(ev, name)
{
   console.log("drag: " + name);
   ev.dataTransfer.setData("name", name);
}

function allowDropBm(ev)
{
   console.log("allowDropBm");
   ev.preventDefault();
}

function dropBm(ev)
{
   ev.preventDefault();
   var name = ev.dataTransfer.getData("name");

   console.log("dropBm: " + name);
   for (var i = 0; i < chartBookmarks.length; i++) {
      if (chartBookmarks[i].name == name) {
         chartBookmarks.splice(i, 1);
         break;
      }
   }

   socket.send({ "event" : "storechartbookmarks", "object" : chartBookmarks});

   // console.log("bookmarks now " + JSON.stringify(chartBookmarks, undefined, 4));
}

Date.prototype.subHours = function(h)
{
  this.setTime(this.getTime() - (h*60*60*1000));
  return this;
}

// Tage (auch Bruchteile) addieren, ganze Tage per setDate() damit die Uhrzeit über die Sommerzeitumstellung erhalten bleibt
// (setFullYear() schneidet Bruchteile ab, 0.25 Tage gingen dabei verloren)

function chartAddDays(date, days)
{
   var whole = Math.trunc(days);
   date.setDate(date.getDate() + whole);
   date.setTime(date.getTime() + Math.round((days - whole) * 24*60*60*1000));
   return date;
}

function chartSelect(action)
{
   var lastRange = theChartRange;
   theChartRange = parseFloat($("#chartRange").val());

   if (!(theChartRange > 0))
      theChartRange = lastRange;

   console.log("theChartRange: " + theChartRange);
   var sensors = getSensors();
   var now = new Date();

   if (action == "next")
      chartAddDays(theChartStart, 1);
   else if (action == "nextmonth")
      chartAddDays(theChartStart, 30);
   else if (action == "nextweek")
      chartAddDays(theChartStart, 7);
   else if (action == "prev")
      chartAddDays(theChartStart, -1);
   else if (action == "prevmonth")
      chartAddDays(theChartStart, -30);
   else if (action == "prevweek")
      chartAddDays(theChartStart, -7);
   else if (action == "now")
      theChartStart = chartAddDays(now, -theChartRange);
   else if (action == "range") {
      // reichte die Anzeige (bis auf eine Stunde) bis jetzt, bleibt das Ende auf 'jetzt' und der Start wandert mit

      if (chartFollow || chartAddDays(new Date(theChartStart.getTime()), lastRange).getTime() >= now.getTime() - 60*60*1000)
         theChartStart = chartAddDays(new Date(now.getTime()), -theChartRange);
   }
   else if (action == "choice")
      ;
   else if (action == "setstart")
      theChartStart = new Date(document.getElementById("chartStart").value);
   else
      console.log("chartSelect(" + action + ")");

   // the refresh moves the range on, if it reaches (up to one hour) until now; 'choice' doesn't change the range

   if (action != "choice")
      chartFollow = chartAddDays(new Date(theChartStart.getTime()), theChartRange).getTime() >= Date.now() - 60*60*1000;

   // console.log("sensors:  '" + sensors + "'" + ' Range:' + theChartRange);

   config.chartSensors = sensors;        // wird vom Server ebenfalls gespeichert, ohne Reload aber nicht neu geliefert

   var jsonRequest = {};
   prepareChartRequest(jsonRequest, sensors, theChartStart, theChartRange, "chart");
   currentRequest = jsonRequest;
   socket.send({ "event" : "chartdata", "object" : jsonRequest });
   showProgressDialog();
}

function chartSelectBookmark(sensors)
{
   console.log("bookmark: " + sensors);

   config.chartSensors = sensors;        // wird vom Server ebenfalls gespeichert, ohne Reload aber nicht neu geliefert

   var jsonRequest = {};
   prepareChartRequest(jsonRequest, sensors, theChartStart, theChartRange, "chart");
   currentRequest = jsonRequest;
   socket.send({ "event" : "chartdata", "object" : jsonRequest });
   showProgressDialog();
}

function addBookmark()
{
   var sensors = getSensors();

   var form = '<form><div>Sensoren: ' + sensors + '</div><br/><input type="text" name="input"><br></form>';

   $(form).dialog({
      modal: true,
      width: "60%",
      title: "Lesezeichen",
      buttons: {
         'Speichern': function () {
            var name = $('input[name="input"]').val();
            if (name != "")
               storeBookmark(name, sensors);
            $(this).dialog('close');
         },
         'Abbrechen': function () {
            $(this).dialog('close');
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });

   function storeBookmark(name, sensors) {
      if (chartBookmarks != null)
         chartBookmarks.push({ "name"  : name, "sensors" : sensors });
      else
         chartBookmarks = [{ "name"  : name, "sensors" : sensors }];

      console.log("storing " + name + " - " + sensors);
      socket.send({ "event" : "storechartbookmarks", "object" : chartBookmarks});
   }
}

//***************************************************************************
// Dialog der Achsen-Einstellungen
//   je Y-Achse (Einheit): Seite, Ein / Aus, Min / Max (leer = automatisch), gespeichert im Browser
//***************************************************************************

// Inhalt des Buttons der Seite (Klick wechselt links / rechts)

function axisPosHtml(pos)
{
   return pos === 'right'
      ? 'Rechts <span class="mdi mdi-format-horizontal-align-right"></span>'
      : '<span class="mdi mdi-format-horizontal-align-left"></span> Links';
}

function openAxisSettings()
{
   var chart = abState.active ? abState.chart : theChart;     // auch für den A/B-Vergleich

   if (!chart || !chart.options || !chart.options.scales || !chart.options.scales.yAxes)
      return;

   var axes = chart.options.scales.yAxes.filter(function(a) { return a.id !== 'logical'; });
   var cfgAll = getChartAxisConfig();

   if (!axes.length) {
      $('<div>Keine Y-Achsen im aktuellen Chart vorhanden.</div>').dialog({
         modal: true,
         resizable: false,
         closeOnEscape: true,
         title: "Achsen",
         buttons: { 'OK': function() { $(this).dialog('close'); } },
         close: function() { $(this).dialog('destroy').remove(); }
      });
      return;
   }

   // Aufbau wie die übrigen Dialoge: Felder 'rounded-border input', Ein / Aus als Schalter (checkbox.css)

   var html = '<form id="axisSettingsForm"><table class="chartAxisTable">'
      + '<tr><th class="labelB1">Achse</th><th class="labelB1">Seite</th><th class="labelB1">Anzeigen</th>'
      + '<th class="labelB1">Min</th><th class="labelB1">Max</th><th></th></tr>';

   for (var i = 0; i < axes.length; i++) {
      var id = axes[i].id;
      var curPos = axes[i].position === 'right' ? 'right' : 'left';
      var c = cfgAll[id] || {};
      var minVal = c.min != null ? c.min : '';
      var maxVal = c.max != null ? c.max : '';

      html += '<tr data-axis-id="' + encodeURIComponent(id) + '">'
         + '<td class="chartAxisName">' + (id || '(ohne Einheit)') + '</td>'
         + '<td><button type="button" class="rounded-border input chartAxisPos axis-pos" data-pos="' + curPos + '">'
         + axisPosHtml(curPos) + '</button></td>'
         + '<td><input type="checkbox" class="axis-shown" id="axisShown_' + i + '"' + (!c.hidden ? ' checked' : '') + '/>'
         + '<label for="axisShown_' + i + '"></label></td>'
         + '<td><input type="number" step="any" class="rounded-border input axis-min" value="' + minVal + '" placeholder="auto"></td>'
         + '<td><input type="number" step="any" class="rounded-border input axis-max" value="' + maxVal + '" placeholder="auto"></td>'
         + '<td><span class="mdi mdi-backup-restore chartAxisReset" title="Min / Max automatisch"></span></td>'
         + '</tr>';
   }

   html += '</table></form>';

   var $dlg = $(html);

   $dlg.find('.axis-pos').on('click', function() {
      var pos = $(this).attr('data-pos') === 'right' ? 'left' : 'right';
      $(this).attr('data-pos', pos).html(axisPosHtml(pos));
   });

   $dlg.find('.chartAxisReset').on('click', function() {
      var $tr = $(this).closest('tr');
      $tr.find('.axis-min').val('');
      $tr.find('.axis-max').val('');
   });

   // Übernehmen: speichern und den Chart neu zeichnen, der Dialog bleibt offen

   var apply = function() {
      var nextCfg = getChartAxisConfig();
      $dlg.find('tr[data-axis-id]').each(function() {
         var axisId = decodeURIComponent($(this).attr('data-axis-id'));
         var minRaw = $(this).find('.axis-min').val();
         var maxRaw = $(this).find('.axis-max').val();
         nextCfg[axisId] = {
            position: $(this).find('.axis-pos').attr('data-pos') === 'right' ? 'right' : 'left',
            hidden: !$(this).find('.axis-shown').is(':checked'),
            min: minRaw === '' ? null : parseFloat(minRaw),
            max: maxRaw === '' ? null : parseFloat(maxRaw)
         };
      });
      saveChartAxisConfig(nextCfg);
      if (abState.active)
         abRenderChart();
      else if (lastChartData)
         drawCharts(lastChartData);
      else
         refresh();
   };

   $dlg.dialog({
      modal: true,
      resizable: false,
      closeOnEscape: true,
      width: "auto",
      title: "Achsen",
      buttons: {
         'Abbrechen': function() {
            $(this).dialog('close');
         },
         'Übernehmen': function() {
            apply();
         },
         'OK': function() {
            apply();
            $(this).dialog('close');
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

//***************************************************************************
// A/B-Vergleich
//   zwei Zeitspannen gleicher Dauer übereinander, X-Achse: Zeit ab Beginn der Spanne,
//   A durchgezogen, B gestrichelt, logische Werte als Statusbänder 'Titel A' / 'Titel B'
//   die Spannen aus den Treffern einer Trigger-Bedingung (z.B. Status der Heizung == 3) oder von Hand
//   die Anfragen haben die id 'chartab' (wsactions.c), sie ändern Auswahl und Zeitraum der Chart-Seite nicht
//***************************************************************************

var abState = {
   active: false,              // der Vergleich wird angezeigt
   pending: null,              // erwartete Antwort: 'search' | 'A' | 'B'
   timer: null,                // Timeout der offenen Anfrage
   reqKeys: [],                // Sensoren der offenen Anfrage
   winA: null,                 // { startMs, label }
   winB: null,
   durationMin: 0,             // Dauer beider Spannen
   keys: [],                   // gewählte Sensoren
   series: { A: {}, B: {} },   // key -> Zeile des Servers (title, logical, data)
   chart: null
};

var abSearch = {
   mode: 'trigger',            // 'trigger' | 'manual'
   sensorKey: '',
   op: '==',
   value: '',
   minDurationMin: 0,
   endMs: null,                // Suchbereich: 'hours' Stunden zurück ab 'endMs'
   hours: 72,
   chunks: [],                 // Abschnitte der Suche (je eine Anfrage)
   chunkIdx: 0,
   rows: [],                   // Zeilen des Trigger-Sensors je Abschnitt
   hits: [],
   hitA: null,
   hitB: null,
   duration: '',               // Vergleichsdauer (Minuten), leer: im Trigger-Modus der längere Treffer
   startAMs: null,             // manuelle Spannen
   startBMs: null
};

// eine Anfrage, die Antwort kommt über abHandleData()

function abRequest(what, startMs, durationMin, keys)
{
   chartRefreshOff();                     // A/B-Vergleich / Trigger-Suche beendet den Refresh

   abState.pending = what;
   abState.reqKeys = keys;

   clearTimeout(abState.timer);
   abState.timer = setTimeout(function() { abFailed('keine Antwort vom Server'); }, 120000);

   // nicht über prepareChartRequest(), dessen URL-Parameter 'sensors' (Gauge) ersetzt die Sensoren

   socket.send({ "event" : "chartdata", "object" : {
      id: 'chartab',
      name: 'chartdata',
      start: Math.floor(startMs / 1000),
      range: durationMin / (24*60),
      sensors: keys.join(',') + ','
   }});

   showProgressDialog();
}

function abFailed(message)
{
   clearTimeout(abState.timer);
   abState.pending = null;
   hideProgressDialog();

   if ($('#abStatus').length)
      $('#abStatus').text('Fehler: ' + message);
   else
      showInfoDialog({ status: -1, message: 'A/B-Vergleich: ' + message });
}

function abHandleData(dataObject)
{
   var what = abState.pending;

   if (!what)                                 // verspätet (nach dem Timeout)
      return;

   clearTimeout(abState.timer);
   abState.pending = null;

   var rows = Array.isArray(dataObject.rows) ? dataObject.rows : [];
   var rowOf = function(key) { return rows.find(function(r) { return r.key == key; }); };

   if (what == 'search') {
      var row = rowOf(abSearch.sensorKey);

      if (row)
         abSearch.rows.push(row);

      abSearch.chunkIdx++;
      abSearchNext();
      return;
   }

   // auch ohne Zeile merken, sonst würde der Sensor immer wieder angefragt

   abState.reqKeys.forEach(function(key) { abState.series[what][key] = rowOf(key) || { key: key, data: [] }; });

   if (what == 'A')
      abRequest('B', abState.winB.startMs, abState.durationMin, abState.reqKeys);
   else
      abRenderChart();
}

//***************************************************************************
// Trigger-Suche
//   der Suchbereich in Abschnitten von 3 Tagen (der Server liefert bis 3 Tage 5-Minuten-Werte),
//   ein Treffer: zusammenhängende Intervalle, in denen die Bedingung erfüllt ist
//***************************************************************************

function abSearchNext()
{
   if (abSearch.chunkIdx < abSearch.chunks.length) {
      var chunk = abSearch.chunks[abSearch.chunkIdx];

      $('#abStatus').text('Suche ' + (abSearch.chunkIdx + 1) + ' / ' + abSearch.chunks.length + ' ...');

      // eine Sekunde vor dem nächsten Abschnitt enden, sonst käme dessen erstes Intervall doppelt

      abRequest('search', chunk.startMs, (chunk.endMs - chunk.startMs) / 60000 - 1/60, [abSearch.sensorKey]);
      return;
   }

   abSearch.hits = abFindHits(abSearch.rows);
   abSearch.hitA = abSearch.hits.length > 1 ? abSearch.hits.length - 2 : 0;    // vorletzter gegen letzten
   abSearch.hitB = abSearch.hits.length - 1;
   abFillHitSelects();
   $('#abStatus').text(abSearch.hits.length + ' Treffer');
}

// Bedingung für ein Intervall: Minimum / Maximum im Intervall (5 Minuten), Text-Sensoren: Code oder Text

function abMatch(min, max, text)
{
   var op = abSearch.op;
   var value = abSearch.value;
   var num = value != '' ? Number(value.replace(',', '.')) : NaN;

   if (isNaN(num)) {
      if (text == null)
         return false;

      var eq = String(text).toLowerCase() == value.toLowerCase();
      return op == '==' ? eq : op == '!=' ? !eq : false;
   }

   switch (op) {
      case '>':  return max > num;
      case '>=': return max >= num;
      case '<':  return min < num;
      case '<=': return min <= num;
      case '!=': return min != num || max != num;
      default:   return min == num || max == num;    // '==': der Wert kam im Intervall vor (Zustände)
   }
}

// Intervalle [t0, t1) mit Treffer ja / nein, ein Intervall reicht bis zum nächsten,
//   nach einer Lücke ohne Daten (> 20 Minuten) 5 Minuten weit

function abIntervals(rows)
{
   var step = 5*60*1000, gap = 20*60*1000;
   var out = [];

   rows.forEach(function(row) {
      var points = row.data || [];

      if (row.logical == 'text') {
         textLaneSegments(points).forEach(function(seg) {
            out.push({ t0: seg.t0, t1: seg.t1, match: abMatch(seg.code, seg.code, seg.text) });
         });
         return;
      }

      for (var i = 0; i < points.length; i++) {
         var p = points[i];
         var t = moment(p.x).valueOf();
         var next = i + 1 < points.length ? moment(points[i+1].x).valueOf() : null;
         var min = p.min != null ? p.min : p.y;
         var max = p.max != null ? p.max : p.y;

         out.push({ t0: t, t1: next != null && next - t <= gap ? next : t + step, match: abMatch(min, max, null) });
      }
   });

   return out;
}

function abFindHits(rows)
{
   var gap = 20*60*1000;
   var minDur = abSearch.minDurationMin * 60000;
   var hits = [];
   var cur = null;

   abIntervals(rows).forEach(function(iv) {
      if (cur && (!iv.match || iv.t0 - cur.endMs > gap)) {
         hits.push(cur);
         cur = null;
      }

      if (iv.match) {
         if (!cur)
            cur = { startMs: iv.t0, endMs: iv.t1 };
         else
            cur.endMs = iv.t1;
      }
   });

   if (cur)
      hits.push(cur);

   hits = hits.filter(function(h) { return h.endMs - h.startMs >= minDur; });

   hits.forEach(function(h, i) {
      var sameDay = moment(h.startMs).isSame(h.endMs, 'day');
      h.label = '#' + (i + 1) + ': ' + moment(h.startMs).format('dd DD.MM. HH:mm') + ' – '
         + moment(h.endMs).format(sameDay ? 'HH:mm' : 'dd DD.MM. HH:mm') + ' (' + textDurationShort(h.endMs - h.startMs) + ')';
   });

   return hits;
}

function abFillHitSelects()
{
   var html = '';

   abSearch.hits.forEach(function(h, i) { html += '<option value="' + i + '">' + h.label + '</option>'; });

   if (!abSearch.hits.length)
      html = '<option value="">-- keine Treffer --</option>';

   $('#abHitA').html(html).val(abSearch.hits.length ? String(abSearch.hitA) : '');
   $('#abHitB').html(html).val(abSearch.hits.length ? String(abSearch.hitB) : '');
}

//***************************************************************************
// Dialog
//***************************************************************************

function abDateTime(prefix)
{
   var d = $('#' + prefix + 'Date').val();
   var t = $('#' + prefix + 'Time').val() || '00:00';
   var m = moment(d + ' ' + t, 'YYYY-MM-DD HH:mm');

   return d && m.isValid() ? m.valueOf() : null;
}

function abDateTimeHtml(prefix, ms)
{
   return '<input id="' + prefix + 'Date" class="rounded-border input" type="date" value="' + moment(ms).format('YYYY-MM-DD') + '"/>'
      + ' <input id="' + prefix + 'Time" class="rounded-border input" type="time" value="' + moment(ms).format('HH:mm') + '"/>';
}

function openCompareABDialog()
{
   if (!lastChartData || !Array.isArray(lastChartData.sensors))
      return;

   var now = Math.floor(Date.now() / 60000) * 60000;
   var ops = ['==', '!=', '>', '>=', '<', '<='];
   var sensorOpts = '';

   lastChartData.sensors.forEach(function(s) {
      var fact = valueFacts[s.id];
      sensorOpts += '<option value="' + s.id + '"' + (s.id == abSearch.sensorKey ? ' selected' : '') + '>'
         + s.title + (fact && fact.unit ? ' (' + fact.unit + ')' : '') + '</option>';
   });

   var html = '<form class="chartAbForm"><table class="chartAxisTable chartAbTable">'
      + '<tr><td>Zeitspannen</td><td><select id="abMode" class="rounded-border input">'
      + '<option value="trigger"' + (abSearch.mode == 'trigger' ? ' selected' : '') + '>Treffer einer Trigger-Bedingung</option>'
      + '<option value="manual"' + (abSearch.mode == 'manual' ? ' selected' : '') + '>von Hand</option>'
      + '</select></td></tr>'

      + '<tr class="abTrigger"><td>Trigger</td><td><select id="abTrigSensor" class="rounded-border input">' + sensorOpts + '</select></td></tr>'
      + '<tr class="abTrigger"><td>Bedingung</td><td><select id="abTrigOp" class="rounded-border input">'
      + ops.map(function(op) { return '<option value="' + op + '"' + (op == abSearch.op ? ' selected' : '') + '>' + op.replace('<', '&lt;').replace('>', '&gt;') + '</option>'; }).join('')
      + '</select> <input id="abTrigVal" class="rounded-border input" type="text" value="' + abSearch.value + '" placeholder="Wert oder Text"'
      + ' title="Zahl, bei Text-Sensoren auch der Text des Zustands (nur = und !=)"/></td></tr>'
      + '<tr class="abTrigger"><td>Mindestdauer</td><td><input id="abTrigMinDur" class="rounded-border input" type="number" min="0" step="1" value="'
      + abSearch.minDurationMin + '"/> Minuten</td></tr>'
      + '<tr class="abTrigger"><td>Suchbereich bis</td><td>' + abDateTimeHtml('abSearch', abSearch.endMs || now)
      + ' <input id="abSearchHours" class="rounded-border input" type="number" min="1" max="2160" step="1" value="' + abSearch.hours + '"/> Std. zurück</td></tr>'
      + '<tr class="abTrigger"><td></td><td><button type="button" id="abFindHits" class="chartButton">Treffer suchen</button></td></tr>'
      + '<tr class="abTrigger"><td>A</td><td><select id="abHitA" class="rounded-border input"></select></td></tr>'
      + '<tr class="abTrigger"><td>B</td><td><select id="abHitB" class="rounded-border input"></select></td></tr>'

      + '<tr class="abManual"><td>Start A</td><td>' + abDateTimeHtml('abStartA', abSearch.startAMs || now - (24*60 + 300) * 60000) + '</td></tr>'
      + '<tr class="abManual"><td>Start B</td><td>' + abDateTimeHtml('abStartB', abSearch.startBMs || now - 300 * 60000) + '</td></tr>'

      + '<tr><td>Dauer</td><td><input id="abDuration" class="rounded-border input" type="number" min="1" max="28800" step="1" value="'
      + abSearch.duration + '"/> Minuten <span class="abTrigger">(leer: der längere Treffer)</span></td></tr>'
      + '</table>'
      + '<div id="abStatus" class="chartAbStatus">' + (abSearch.hits.length ? abSearch.hits.length + ' Treffer' : '') + '</div>'
      + '<div class="chartAbHint">Verglichen werden die unter dem Chart gewählten Sensoren (ohne Auswahl der Trigger).</div>'
      + '</form>';

   var $dlg = $(html);

   var showMode = function() {
      var manual = $dlg.find('#abMode').val() == 'manual';
      $dlg.find('.abTrigger').toggle(!manual);
      $dlg.find('.abManual').toggle(manual);
   };

   $dlg.find('#abMode').on('change', showMode);
   showMode();

   $dlg.find('#abFindHits').on('click', function() {
      var endMs = abDateTime('abSearch');
      var hours = parseFloat($('#abSearchHours').val());
      var value = ($('#abTrigVal').val() || '').trim();

      if (!endMs || !(hours > 0) || value == '' || !$('#abTrigSensor').val()) {
         $('#abStatus').text('Trigger, Wert und Suchbereich angeben');
         return;
      }

      abSearch.sensorKey = $('#abTrigSensor').val();
      abSearch.op = $('#abTrigOp').val();
      abSearch.value = value;
      abSearch.minDurationMin = Math.max(0, parseFloat($('#abTrigMinDur').val()) || 0);
      abSearch.endMs = endMs;
      abSearch.hours = hours;
      abSearch.chunks = [];
      abSearch.chunkIdx = 0;
      abSearch.rows = [];
      abSearch.hits = [];

      for (var start = endMs - hours * 3600000; start < endMs; start += 3 * 24 * 3600000)
         abSearch.chunks.push({ startMs: start, endMs: Math.min(start + 3 * 24 * 3600000, endMs) });

      abFillHitSelects();
      abSearchNext();
   });

   $dlg.dialog({
      modal: true,
      resizable: false,
      closeOnEscape: true,
      width: "auto",
      title: "Vergleich A / B",
      open: function() { abFillHitSelects(); },
      buttons: {
         'Abbrechen': function() {
            $(this).dialog('close');
         },
         'Vergleichen': function() {
            var manual = $('#abMode').val() == 'manual';
            var durRaw = $('#abDuration').val();
            var duration = durRaw !== '' ? parseFloat(durRaw) : null;
            var startA, startB;

            if (duration != null && !(duration > 0 && duration <= 20 * 24 * 60)) {
               $('#abStatus').text('Dauer: 1 Minute bis 20 Tage');
               return;
            }

            if (manual) {
               startA = abDateTime('abStartA');
               startB = abDateTime('abStartB');

               if (!startA || !startB || duration == null) {
                  $('#abStatus').text('Start A, Start B und Dauer angeben');
                  return;
               }

               abSearch.startAMs = startA;
               abSearch.startBMs = startB;
            }
            else {
               var hitA = abSearch.hits[parseInt($('#abHitA').val(), 10)];
               var hitB = abSearch.hits[parseInt($('#abHitB').val(), 10)];

               if (!hitA || !hitB) {
                  $('#abStatus').text('erst Treffer suchen und A / B wählen');
                  return;
               }

               abSearch.hitA = abSearch.hits.indexOf(hitA);
               abSearch.hitB = abSearch.hits.indexOf(hitB);
               startA = hitA.startMs;
               startB = hitB.startMs;

               if (duration == null)
                  duration = Math.min(20 * 24 * 60, Math.max(5, Math.ceil(Math.max(hitA.endMs - hitA.startMs, hitB.endMs - hitB.startMs) / 60000)));
            }

            var keys = getSensors().split(',').filter(function(k) { return k != ''; });

            if (!keys.length && !manual)
               keys = [abSearch.sensorKey];

            if (!keys.length) {
               $('#abStatus').text('keine Sensoren gewählt');
               return;
            }

            abSearch.mode = manual ? 'manual' : 'trigger';
            abSearch.duration = durRaw;
            $(this).dialog('close');

            abState.winA = { startMs: startA };
            abState.winB = { startMs: startB };
            abState.durationMin = duration;
            abState.keys = keys;
            abState.series = { A: {}, B: {} };

            abRequest('A', startA, duration, keys);
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

//***************************************************************************
// Anzeige
//***************************************************************************

// Raster der Werte des Servers (wsactions.c: bis 3 Tage 5 Minuten, darüber eine Stunde), alle Datasets
//   auf dem gleichen Raster, sonst passt der Tooltip (mode 'index') nicht zusammen

function abStepMin()
{
   return abState.durationMin > 3 * 24 * 60 ? 60 : 5;
}

function abGrid(points, startMs)
{
   var step = abStepMin();
   var n = Math.floor(abState.durationMin / step) + 1;
   var grid = [];

   for (var i = 0; i < n; i++)
      grid.push({ x: i * step, y: null });

   (points || []).forEach(function(p) {
      var i = Math.round((moment(p.x).valueOf() - startMs) / 60000 / step);

      if (i >= 0 && i < n)
         grid[i].y = p.y;
   });

   return grid;
}

// Abschnitte eines Text-Sensors in Minuten ab Beginn der Spanne

function abSegments(points, startMs)
{
   var dur = abState.durationMin;

   return textLaneSegments(points || []).map(function(seg) {
      return { t0: Math.max(0, (seg.t0 - startMs) / 60000), t1: Math.min(dur, (seg.t1 - startMs) / 60000),
               code: seg.code, text: seg.text, color: seg.color };
   }).filter(function(seg) { return seg.t1 > seg.t0; });
}

function abOffsetText(min)
{
   var h = Math.floor(min / 60);
   var m = Math.round(min % 60);

   return '+' + h + ':' + (m < 10 ? '0' : '') + m;
}

function abTickStep(durationMin)
{
   var steps = [5, 10, 15, 30, 60, 120, 180, 360, 720, 1440, 2880];

   for (var i = 0; i < steps.length; i++) {
      if (durationMin / steps[i] <= 12)
         return steps[i];
   }

   return 4320;
}

function abLeaveCompare()
{
   if (!abState.active)
      return;

   abState.active = false;
   abState.pending = null;
   clearTimeout(abState.timer);

   if (abState.chart) {
      abState.chart.destroy();
      abState.chart = null;
   }
}

function abReturnToNormalChart()
{
   abLeaveCompare();
   drawCharts(lastChartData);    // baut die Chart-Seite neu auf (ohne #chartContainer)
}

function abToggleSensor(key, on)
{
   abState.keys = abState.keys.filter(function(k) { return k != key; });

   if (on)
      abState.keys.push(key);

   var missing = abState.keys.filter(function(k) { return !abState.series.A[k] || !abState.series.B[k]; });

   if (missing.length)
      abRequest('A', abState.winA.startMs, abState.durationMin, missing);
   else
      abRenderChart();
}

function abRenderChart()
{
   var wA = abState.winA;
   var wB = abState.winB;
   var dur = abState.durationMin;

   if (!wA || !wB || !lastChartData)
      return;

   abState.active = true;

   if (theChart != null) {           // der Chart der Seite, sein Canvas wird ersetzt
      theChart.destroy();
      theChart = null;
   }

   if (abState.chart != null) {
      abState.chart.destroy();
      abState.chart = null;
   }

   var style = getComputedStyle(document.documentElement);
   var cssVar = function(name, def) { var v = style.getPropertyValue(name).trim(); return v != '' ? v : def; };
   var fontColor = cssVar('--fontColor', 'white');
   var gridColor = cssVar('--neutral2', '#545454');
   var mutedColor = cssVar('--neutral4', '#a3a3a3');
   var tipBackground = cssVar('--neutral1', '#454545');
   var winText = function(w) { return moment(w.startMs).format('dd DD.MM.YYYY HH:mm'); };

   if (!document.getElementById('abChartCanvas')) {
      $('#container').removeClass('hidden').html(
         '<div class="chartCard">' +
         '  <div class="chartContainer">' +
         '    <canvas id="abChartCanvas" class="chartCanvas"></canvas>' +
         '  </div>' +
         '  <div class="chartButtons">' +
         '    <div class="chartButtonsLeft">' +
         '      <button type="button" class="chartButton" title="Achsen ein-/ausblenden und skalieren" onclick="openAxisSettings()">Achsen</button>' +
         '      <button type="button" class="chartButton" title="Zeitspannen ändern" onclick="openCompareABDialog()">A / B</button>' +
         '    </div>' +
         '    <div id="abLegend" class="chartAbLegend"></div>' +
         '    <button type="button" class="chartButton" onclick="abReturnToNormalChart()">Zurück zum Chart</button>' +
         '  </div>' +
         '</div>' +
         '<div class="chartSelectors">' +
         '  <input id="chartSelFilter" class="chartInput chartSelFilter" type="search" placeholder="Filter: expression... (Titel, Typ:Adresse)"' +
         '         oninput="chartFilterSensors(true)"></input>' +
         '  <div id="chartSelector" class="chartSelList"></div>' +
         '</div>');

      $('#chartSelFilter').val(localStorage.getItem(storagePrefix + 'chartFilter') || '');
   }

   $('#chartTitle').html('Vergleich A / B &ndash; ' + textDurationShort(dur * 60000));
   $('#abLegend').html('<span><span class="chartAbLine"></span><b>A</b> ' + winText(wA) + '</span>'
                       + '<span><span class="chartAbLine chartAbLineDashed"></span><b>B</b> ' + winText(wB) + '</span>');

   // Sensoren in der Reihenfolge der Auswahl unter dem Chart -> gleiche Farben wie im Chart der Seite

   var keys = lastChartData.sensors.map(function(s) { return s.id; })
       .filter(function(id) { return abState.keys.indexOf(id) != -1; });

   var data = {
      type: 'line',
      data: { datasets: [] },
      options: {
         responsive: true,
         maintainAspectRatio: false,
         animation: { duration: 300 },
         tooltips: {
            mode: 'index',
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
            filter: function(item, d) {
               var ds = d.datasets[item.datasetIndex];
               return ds.logical == 'text' || (ds.data[item.index] && ds.data[item.index].y != null);
            },
            callbacks: {
               title: function(items, d) {
                  if (!items.length)
                     return '';
                  var x = d.datasets[items[0].datasetIndex].data[items[0].index].x;
                  return [abOffsetText(x),
                          'A: ' + moment(wA.startMs + x * 60000).format('dd DD.MM. HH:mm'),
                          'B: ' + moment(wB.startMs + x * 60000).format('dd DD.MM. HH:mm')];
               },
               label: function(item, d) {
                  var ds = d.datasets[item.datasetIndex];
                  var p = ds.data[item.index];
                  if (ds.logical == 'text') {
                     var seg = textLaneStateAt(ds, p.x);
                     return ' ' + ds.label + ': ' + (seg ? seg.text : '-');
                  }
                  if (ds.logical == 'state')
                     return ' ' + ds.label + ': ' + (p.y > 0 ? 'An' : 'Aus');
                  if (ds.logical == 'duty')
                     return ' ' + ds.label + ': ' + Math.round(p.y * 100) + ' % an';
                  return ' ' + ds.label + ': ' + Number(p.y).toLocaleString(undefined, { maximumFractionDigits: 2 })
                     + (ds.unit ? ' ' + ds.unit : '');
               }
            }
         },
         hover: { mode: 'index', intersect: false },
         legend: {
            display: true,
            position: 'top',
            labels: {
               filter: function(item, d) { return !d.datasets[item.datasetIndex].logical; },
               fontColor: fontColor,
               usePointStyle: true,
               boxWidth: 8,
               padding: 14
            }
         },
         scales: {
            xAxes: [{
               type: 'linear',
               position: 'bottom',
               ticks: {
                  min: 0,
                  max: dur,
                  stepSize: abTickStep(dur),
                  maxRotation: 0,
                  padding: 8,
                  fontColor: mutedColor,
                  callback: function(v) { return abOffsetText(v); }
               },
               gridLines: { color: gridColor, drawBorder: false, drawTicks: false, borderDash: [3,4] }
            }]
         }
      }
   };

   var yAxes = [];
   var lanes = [];
   var cfgAll = getChartAxisConfig();

   keys.forEach(function(key, i) {
      var color = chartPalette[i % chartPalette.length];
      var rowA = abState.series.A[key];
      var rowB = abState.series.B[key];
      var row = rowA && rowA.title ? rowA : rowB;

      if (!row || !row.title)          // ohne Daten (noch nicht geladen oder keine Samples)
         return;

      [['A', rowA, wA], ['B', rowB, wB]].forEach(function(spec) {
         var points = spec[1] ? spec[1].data : [];

         if (row.logical) {
            lanes.push(data.data.datasets.length);
            data.data.datasets.push({
               data: row.logical == 'text' ? abGrid([], 0).map(function(p) { return { x: p.x, y: 0.5 }; }) : abGrid(points, spec[2].startMs),
               label: row.title + ' ' + spec[0],
               logical: row.logical,
               segments: row.logical == 'text' ? abSegments(points, spec[2].startMs) : null,
               backgroundColor: color,
               borderColor: color,
               showLine: false,
               fill: false,
               pointRadius: 0,
               pointHoverRadius: 0,
               pointHitRadius: 0,
               yAxisID: 'logical'
            });
            return;
         }

         var unit = valueFacts[key] ? valueFacts[key].unit || '' : '';
         var axisId = unit || 'none';

         if (!yAxes.some(function(a) { return a.id == axisId; })) {
            var axisCfg = cfgAll[axisId] || {};
            var ticks = { padding: 8, maxTicksLimit: 10, fontColor: color };

            if (axisCfg.min != null && !isNaN(parseFloat(axisCfg.min)))
               ticks.min = parseFloat(axisCfg.min);
            if (axisCfg.max != null && !isNaN(parseFloat(axisCfg.max)))
               ticks.max = parseFloat(axisCfg.max);

            yAxes.push({
               id: axisId,
               display: !axisCfg.hidden,
               position: axisCfg.position == 'left' || axisCfg.position == 'right' ? axisCfg.position : (yAxes.length % 2 ? 'right' : 'left'),
               ticks: ticks,
               gridLines: { color: color + '80', zeroLineColor: mutedColor, drawBorder: false, drawTicks: false,
                            borderDash: [5,5], drawOnChartArea: yAxes.length == 0 },
               scaleLabel: { display: unit != '', fontColor: color, labelString: unit }
            });
         }

         data.data.datasets.push({
            data: abGrid(points, spec[2].startMs),
            label: row.title + ' ' + spec[0],
            unit: unit,
            backgroundColor: color,
            borderColor: color,
            borderDash: spec[0] == 'B' ? [6,4] : [],
            borderWidth: 2,
            fill: false,
            spanGaps: true,
            lineTension: 0.2,
            pointRadius: 0,
            pointHoverRadius: 4,
            pointHoverBorderColor: fontColor,
            pointHoverBorderWidth: 2,
            yAxisID: axisId
         });
      });
   });

   if (lanes.length)
      setupStatusLanes(data, yAxes, lanes, { gridColor: gridColor, mutedColor: mutedColor, background: cssVar('--neutral1', '#454545') });

   var lanesHeight = lanes.length ? data.options.scales.xAxes[0].ticks.padding - 8 : 0;

   data.plugins = (data.plugins || []).concat([chartCrosshairPlugin(mutedColor, lanesHeight)]);    // main.js
   data.options.scales.yAxes = yAxes;

   // Sensorauswahl, fehlende Sensoren werden beim Anklicken für A und B nachgeladen

   $('#chartSelector').html('');

   lastChartData.sensors.forEach(function(s) {
      var fact = valueFacts[s.id];
      var idx = keys.indexOf(s.id);
      var unit = fact && fact.unit ? ' <span class="chartSelUnit">' + fact.unit + '</span>' : '';
      var html = '<div class="chartSel"><input id="checkChartSel_' + s.id + '" type="checkbox" onclick="abToggleSensor(\'' + s.id + '\', this.checked)"'
          + (abState.keys.indexOf(s.id) != -1 ? ' checked' : '') + '/><label for="checkChartSel_' + s.id + '"'
          + (idx != -1 ? ' style="--selColor:' + chartPalette[idx % chartPalette.length] + '"' : '') + '>' + s.title + unit + '</label></div>';

      $('#chartSelector').append($(html).attr('data-filter', s.id + '\n' + s.title + (fact && fact.title ? '\n' + fact.title : '')));
   });

   chartFilterSensors(false);

   abState.chart = new Chart(document.getElementById('abChartCanvas').getContext('2d'), data);

   $('#container').height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - 15);
   window.onresize = function() {
      $('#container').height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('dashboardMenu') - getTotalHeightOf('footer') - 15);
   };
}
