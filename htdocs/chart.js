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
var lastChartData = null;       // zum Neuzeichnen nach Änderung der Achsen-Einstellungen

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
         '    <button type="button" class="chartButton chartAxisButton" title="Achsen ein-/ausblenden und skalieren" onclick="openAxisSettings()">Achsen</button>' +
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
         '    <div class="chartRefresh"><input id="refresh" type="checkbox" onclick="setRefreshTimer()"/><label for="refresh">Refresh</label></div>' +
         '  </div>' +
         '</div>' +
         '<div class="chartSelectors">' +
         '  <input id="chartSelFilter" class="chartInput chartSelFilter" type="search" placeholder="Filter: expression... (Titel, Typ:Adresse)"' +
         '         oninput="chartFilterSensors(true)"></input>' +
         '  <div id="chartSelector" class="chartSelList"></div>' +
         '</div>';

      $('#chartSelFilter').val(localStorage.getItem(storagePrefix + 'chartFilter') || '');

      document.getElementById("chartStart").valueAsDate = theChartStart;
   }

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
            // Text-Bänder: der Zustand zur Zeit am Fadenkreuz (nicht über den Index, die Abschnitte haben
            //   ein eigenes Raster), bei Linien dazu in afterBody, sonst trägt ihr eigenes Item den Tooltip

            filter: function(item, d) { return !hasLines || d.datasets[item.datasetIndex].logical != 'text'; },
            callbacks: {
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
                     + (ds.unit ? ' ' + ds.unit : '');
               }
            }
         },
         hover: {
            mode: "index",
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
                  tooltipFormat: 'dd DD.MM.YYYY HH:mm',      // Tooltip-Titel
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

   var colors = ['#3498db','#f39c12','#2ecc71','#e74c3c','#9b59b6','#1abc9c','#e67e22','#ec407a','#f1c40f','#95a5a6','#00bcd4'];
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
   var end = new Date();
   end.setFullYear(theChartStart.getFullYear(), theChartStart.getMonth(), theChartStart.getDate()+theChartRange);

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
   var analog = yAxes.length > 0;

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

   if (analog)
      yAxes[0].afterFit = function(scale) { scale.width = Math.max(scale.width, labelWidth); };

   yAxes.push({
      id: 'logical',
      display: true,
      position: 'left',
      ticks: { display: false, min: 0, max: 1 },
      gridLines: { display: false, drawBorder: false },
      afterFit: function(scale) { scale.width = analog ? 0 : labelWidth; }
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

   return chart.scales['x-axis-0'].getValueForPixel(active[0]._view.x).valueOf();
}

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

function setRefreshTimer()
{
   if (refreshTimer)
      clearTimeout(refreshTimer);

   refreshTimer = null;

   if ($('#refresh').is(":checked")) {
      refreshTimer = setTimeout(function() {
         refresh();
         console.log("refresh");
      }, 120000);
   }
}

function refresh()
{
   if (currentRequest) {
      console.log("do refresh", JSON.stringify(currentRequest, undefined, 4));
      socket.send({ "event" : "chartdata", "object" : currentRequest });
      showProgressDialog();
   }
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

function chartSelect(action)
{
   theChartRange = parseFloat($("#chartRange").val());
   console.log("theChartRange: " + theChartRange);
   var sensors = getSensors();
   var now = new Date();

   if (action == "next")
      theChartStart.setFullYear(theChartStart.getFullYear(), theChartStart.getMonth(), theChartStart.getDate()+1);
   else if (action == "nextmonth")
      theChartStart.setFullYear(theChartStart.getFullYear(), theChartStart.getMonth(), theChartStart.getDate()+30);
   else if (action == "nextweek")
      theChartStart.setFullYear(theChartStart.getFullYear(), theChartStart.getMonth(), theChartStart.getDate()+7);
   else if (action == "prev")
      theChartStart.setFullYear(theChartStart.getFullYear(), theChartStart.getMonth(), theChartStart.getDate()-1);
   else if (action == "prevmonth")
      theChartStart.setFullYear(theChartStart.getFullYear(), theChartStart.getMonth(), theChartStart.getDate()-30);
   else if (action == "prevweek")
      theChartStart.setFullYear(theChartStart.getFullYear(), theChartStart.getMonth(), theChartStart.getDate()-7);
   else if (action == "now")
      theChartStart.setFullYear(now.getFullYear(), now.getMonth(), now.getDate()-theChartRange);
   else if (action == "range")
      ;
   else if (action == "choice")
      ;
   else if (action == "setstart")
      theChartStart = new Date(document.getElementById("chartStart").value);
   else
      console.log("chartSelect(" + action + ")");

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
   if (!theChart || !theChart.options || !theChart.options.scales || !theChart.options.scales.yAxes)
      return;

   var axes = theChart.options.scales.yAxes.filter(function(a) { return a.id !== 'logical'; });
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
            $(this).dialog('close');
            if (lastChartData)
               drawCharts(lastChartData);
            else
               refresh();
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}
