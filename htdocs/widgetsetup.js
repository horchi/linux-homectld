/*
 *  widgetsetup.js
 *
 *  (c) 2020-2024 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 */

// hasp (optional): { widget, types, onSave(widget), onDelete() } -> dialog works on the given
//   widget object instead of the dashboard widget (used by the HASP panel setup, hasp.js)

function widgetSetup(key, hasp)
{
   var item = valueFacts[key];
   var widget = hasp ? hasp.widget : dashboards[actDashboard].widgets[key];

   if (allSensors[key] != null)
   {
      // console.log("sensor " + JSON.stringify(allSensors[key], undefined, 4));
      // console.log("sensor found, batt is : " + allSensors[key].battery);
   }
   else
      console.log("sensor not found: " + key);

   if (widget == null)
      console.log("widget not found: " + key);

   var form = document.createElement("div");

   $(form).append($('<div></div>')
                  .addClass('settingsDialogContent')

                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('ID'))
                          .append($('<span></span>')
                                  .append($('<div></div>')
                                          .addClass('rounded-border')
                                          .html(key + ' (' + parseInt(key.split(":")[1]) + ')')
                                         )))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Widget'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .change(function() {widgetTypeChanged(true);})
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'widgettype')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divHtml')
                          .append(hasp ? null : htmlWidgetSetupRows(widget)))

                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Titel'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('type', 'search')
                                          .attr('id', 'title')
                                          .val(widget.title)
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divUnit')
                          .append($('<span></span>')
                                  .html('Einheit'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('type', 'search')
                                          .attr('id', 'unit')
                                          .val(widget.unit)
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divScalemin')
                          .append($('<span></span>')
                                  .html('Skala Min'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'scalemin')
                                          .attr('type', 'number')
                                          .attr('step', '0.1')
                                          .val(widget.scalemin)
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divScalemax')
                          .append($('<span></span>')
                                  .html('Skala Max'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'scalemax')
                                          .attr('type', 'number')
                                          .attr('step', '0.1')
                                          .val(widget.scalemax)
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divRescale')
                          .append($('<span></span>')
                                  .html('Rescale'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'rescale')
                                          .attr('type', 'checkbox')
                                          .prop('checked', widget.rescale))
                                  .append($('<label></label>')
                                          .prop('for', 'rescale')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divScalestep')
                          .append($('<span></span>')
                                  .html('Skala Step'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'scalestep')
                                          .attr('type', 'number')
                                          .attr('step', '0.1')
                                          .attr('min', '0')
                                          .attr('title', '0 or empty = automatic')
                                          .val(widget.scalestep)
                                          .on('keydown', function(e) {
                                            if (e.key === '-' || e.keyCode === 189 || e.keyCode === 109)
                                              e.preventDefault();
                                          })
                                          .on('change', function() {
                                            let v = parseFloat(this.value);
                                            if (!isNaN(v) && v < 0)
                                              this.value = 0;
                                          })
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divCritmin')
                          .append($('<span></span>')
                                  .html('Skala Crit Min'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'critmin')
                                          .attr('type', 'number')
                                          .attr('step', '0.1')
                                          .val(widget.critmin)
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divCritmax')
                          .append($('<span></span>')
                                  .html('Skala Crit Max'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'critmax')
                                          .attr('type', 'number')
                                          .attr('step', '0.1')
                                          .val(widget.critmax)
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divBarWidth')
                          .append($('<span></span>')
                                  .html('Bar Breite '))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'barwidth')
                                          .attr('type', 'number')
                                          .attr('step', '1')
                                          .attr('min', '1')
                                          .val(widget.barwidth)
                                          .on('keydown', function(e) {
                                            if (e.key === '-' || e.keyCode === 189 || e.keyCode === 109)
                                              e.preventDefault();
                                          })
                                          .on('input change', function() {
                                            let v = parseInt(this.value, 10);
                                            if (!isNaN(v) && v < 1)
                                              this.value = 1;
                                          })
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divBarColor')
                          .append($('<span></span>')
                                  .html('Bar Farbe, condition'))
                          .append($('<span></span>')
                                  .css('display', 'flex')
                                  .append($('<span></span>')
                                          .css('margin-right', '5px')
                                          .append($('<input></input>')
                                                  .attr('id', 'barcolor')
                                                  .attr('type', 'text')
                                                  .addClass('rounded-border inputSetting')
                                                  .val(widget.barcolor)))
                                  .append($('<span></span>')
                                          .css('width', '-webkit-fill-available')
                                          .css('width', '-moz-available')
                                          .append($('<input></input>')
                                                  .attr('id', 'colorConditionBar')
                                                  .attr('title', 'Syntax:\nWert1=Farbe1,Wert2=Farbe2,...\n Operatoren =,<,>,>=,<=,<>,~\n ~ enthalten in\nFarbe: rgb(r g b), #xxxxxx, <color>')
                                                  .attr('type', 'search')
                                                  .addClass('rounded-border inputSetting')
                                                  .val(widget.colorConditionBar)
                                                 ))))

                  .append($('<div></div>')
                          .attr('id', 'divSymbol')
                          .append($('<span></span>')
                                  .append($('<a></a>')
                                          .html('Icon')
                                          .attr('target', '_blank')  // open in new tab
                                          .attr('href', 'https://pictogrammers.github.io/@mdi/font/7.4.47')))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'symbol')
                                          .attr('type', 'search')
                                          .val(widget.symbol)
                                          .change(function() {widgetTypeChanged();})
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divSymbolOn')
                          .append($('<span></span>')
                                  .append($('<a></a>')
                                          .html('Icon an')
                                          .attr('target', '_blank')  // open in new tab
                                          .attr('href', 'https://pictogrammers.github.io/@mdi/font/7.4.47')))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'symbolOn')
                                          .attr('type', 'search')
                                          .val(widget.symbolOn)
                                          .change(function() {widgetTypeChanged();})
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divImgoff')
                          .append($('<span></span>')
                                  .html('Image'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'imgoff')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divImgon')
                          .append($('<span></span>')
                                  .html('Image an'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'imgon')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divColor')
                          .append($('<span></span>')
                                  .attr('id', 'spanColor')
                                  .html('Farbe, condition'))
                          .append($('<span></span>')
                                  .css('display', 'flex')
                                  .append($('<span></span>')
                                          .attr('id', 'colorSpan')
                                          .append($('<input></input>')
                                                  .attr('id', 'color')
                                                  .attr('type', 'text')
                                                  .addClass('rounded-border inputSetting')
                                                  .val(widget.color)
                                                 ))
                                  .append($('<span></span>')
                                          .css('margin-right', '5px')
                                          .append($('<input></input>')
                                                  .attr('id', 'colorOn')
                                                  .attr('type', 'text')
                                                  .addClass('rounded-border inputSetting')
                                                  .val(widget.colorOn)
                                                 ))

                                  .append($('<span></span>')
                                          .attr('id', 'divColorCondition')
                                          .css('width', '-webkit-fill-available')
                                          .css('width', '-moz-available')
                                          .append($('<input></input>')
                                                  .attr('id', 'colorCondition')
                                                  .attr('title', 'Syntax:\nWert1=Farbe1,Wert2=Farbe2,...\n Operatoren =,<,>,>=,<=,<>,~\n ~ enthalten in\nFarbe: rgb(r g b), #xxxxxx, <color>')
                                                  .attr('type', 'search')
                                                  .addClass('rounded-border inputSetting')
                                                  .val(widget.colorCondition)
                                                 ))
                                 ))

                  .append($('<div></div>')
                          .attr('id', 'divPeak')
                          .append($('<span></span>')
                                  .html('Peak Max anzeigen'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'peak')
                                          .attr('type', 'checkbox')
                                          .prop('checked', widget.showpeak))
                                  .append($('<label></label>')
                                          .prop('for', 'peak')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divPeakMin')
                          .append($('<span></span>')
                                  .html('Peak Min anzeigen'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'peakmin')
                                          .attr('type', 'checkbox')
                                          .prop('checked', widget.showpeakmin))
                                  .append($('<label></label>')
                                          .prop('for', 'peakmin')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divShowValue')
                          .append($('<span></span>')
                                  .html('Value anzeigen'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'showvalue')
                                          .attr('type', 'checkbox')
                                          .prop('checked', widget.showvalue != null ? widget.showvalue : true))
                                  .append($('<label></label>')
                                          .prop('for', 'showvalue')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divButtons')
                          .append($('<span></span>')
                                  .html('Buttons'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'buttons')
                                          .attr('type', 'checkbox')
                                          .attr('title', 'Auswahl als Button-Feld statt als Liste anzeigen')
                                          .prop('checked', widget.buttons == true))
                                  .append($('<label></label>')
                                          .prop('for', 'buttons')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divSpin')
                          .append($('<span></span>')
                                  .html('Spin bei Aktivität'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'spin')
                                          .attr('type', 'checkbox')
                                          .attr('title', 'Solange der Sensor an ist: das Symbol dreht sich (Dashboard) bzw. ein Ring dreht sich um das Symbol (HASP Panel)')
                                          .prop('checked', widget.spin == true))
                                  .append($('<label></label>')
                                          .prop('for', 'spin')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divFillRect')
                          .append($('<span></span>')
                                  .html('Füllung als Fläche'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'fillrect')
                                          .attr('type', 'checkbox')
                                          .attr('title', 'Eine Fläche hinter dem Symbol wird gefüllt statt des Symbols selbst - für Rahmen-Symbole ohne gefüllte Variante (z.B. mdi-crop-landscape als Tank)')
                                          .prop('checked', widget.fillrect == true))
                                  .append($('<label></label>')
                                          .prop('for', 'fillrect')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divMinutes')
                          .append($('<span></span>')
                                  .html('Minuten'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'minutes')
                                          .attr('type', 'number')
                                          .attr('min', '1')
                                          .attr('max', '60')
                                          .attr('step', '1')
                                          .attr('title', 'Vorgabe des Timers in Minuten (1..60), am Panel mit den Buttons änderbar')
                                          .val(widget.minutes ? widget.minutes : 10)
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divSteps')
                          .append($('<span></span>')
                                  .html('Schritte'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'steps')
                                          .attr('type', 'search')
                                          .attr('title', 'Buttons zum Verstellen der Zeit, durch Komma getrennt: Minuten oder Sekunden mit Suffix s, z.B. -30s,30s,5,30 (bis zu 6)')
                                          .val(widget.steps ? widget.steps : '-1,1,5')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divInvert')
                          .append($('<span></span>')
                                  .html('Richtung tauschen'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'invert')
                                          .attr('type', 'checkbox')
                                          .attr('title', 'Positive Werte nach links (Farbe −), negative nach rechts (Farbe +) - für Sensoren, die das Entladen / den Bezug positiv melden. Der Wert selbst wird unverändert angezeigt')
                                          .prop('checked', widget.invert == true))
                                  .append($('<label></label>')
                                          .prop('for', 'invert')
                                         )))

                  .append($('<div></div>')
                          .attr('id', 'divFontSize')
                          .append($('<span></span>')
                                  .html('Schriftgröße'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'fontsize')
                                          .attr('title', 'Größe des Werts bzw. Texts in Pixel, Standard = Vorgabe des Widgets.\n' +
                                                (hasp ? 'Panel: 12, 16, 24 und 32 sind in der Firmware enthalten, andere Größen rendert FreeType und brauchen zusätzlich RAM'
                                                      : 'Dashboard: Value, Text und Symbol-Value'))
                                          .append([0, 12, 16, 24, 32, 40, 48].map(function(s) {
                                             return $('<option></option>').val(s).html(s ? s + ' px' : 'Standard').attr('selected', (widget.fontsize || 0) == s);
                                          })))))

                  .append($('<div></div>')
                          .attr('id', 'divLinefeed')
                          .append($('<span></span>')
                                  .html('Art'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'spacermode')
                                          .attr('title', 'Platzhalter: Leerraum in der Breite des Widgets\n' +
                                                'Zeilenumbruch: die folgenden Widgets beginnen in einer neuen Zeile\n' +
                                                'Zentrieren: Zeilenumbruch, die folgenden Widgets bis zum nächsten Zeilenumbruch werden in ihrer Zeile zentriert (Layout \'grid\', bei \'flex\' sind die Zeilen immer zentriert)')
                                          .append($('<option></option>').val('').html('Platzhalter'))
                                          .append($('<option></option>').val('linefeed').html('Zeilenumbruch'))
                                          .append($('<option></option>').val('center').html('Zentrieren'))
                                          .val(widget.linefeed ? (widget.center ? 'center' : 'linefeed') : '')
                                         )))
                  .append($('<div></div>')
                          .attr('id', 'divRange')
                          .append($('<span></span>')
                                  .html('Chart Bereich (Tage)'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('title', 'Zeitraum des Charts in Tagen, z. B. 30 oder 365 (Balken: auf ganze Balken gerundet, der laufende ist der letzte)')
                                          .attr('id', 'range')
                                          .attr('type', 'number')
                                          .attr('step', '0.5')
                                          .val(widget.range)
                                         )))
                  .append($('<div></div>')
                          .attr('id', 'divBarUnit')
                          .append($('<span></span>')
                                  .html('Ein Balken je'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'barunit')
                                          .append($('<option></option>').val('hour').html('Stunde'))
                                          .append($('<option></option>').val('day').html('Tag'))
                                          .append($('<option></option>').val('week').html('Woche'))
                                          .append($('<option></option>').val('month').html('Monat'))
                                          .val(widget.barunit || 'month')
                                         )))
                  .append($('<div></div>')
                          .attr('id', 'divBarAgg')
                          .append($('<span></span>')
                                  .html('Balkenwert'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'baragg')
                                          .attr('title', 'Summe der Tagesendwerte: für Zähler, die über den Tag wachsen und um Mitternacht neu beginnen (z. B. Heizminuten oder kWh pro Tag)')
                                          .append($('<option></option>').val('avg').html('Durchschnitt'))
                                          .append($('<option></option>').val('max').html('Maximum'))
                                          .append($('<option></option>').val('daymax').html('Summe der Tagesendwerte (Tageszähler)'))
                                          .val(widget.baragg || 'avg')
                                          .change(function() { barAggChanged(); })
                                         )))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Breite'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'widthfactor')
                                         )))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Höhe'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'heightfactor')
                                         )))
                 );

   function widgetTypeChanged(byUser)
   {
      var wType = parseInt($('#widgettype').val());

      $("#divUnit").css("display", [1,3,4,5,6,9,13,14,15,16].includes(wType) ? 'flex' : 'none');
      // $("#divFactor").css("display", [1,3,4,6,9,13].includes(wType) ? 'flex' : 'none');
      $("#divScalemax").css("display", [5,6,14,15,16].includes(wType) ? 'flex' : 'none');
      $("#divRescale").css("display", [5,6].includes(wType) ? 'flex' : 'none');
      $("#divScalemin").css("display", [5,6,15,16].includes(wType) ? 'flex' : 'none');
      $("#divScalestep").css("display", [5,6].includes(wType) ? 'flex' : 'none');
      $("#divCritmin").css("display", [5,6,16].includes(wType) ? 'flex' : 'none');
      $("#divCritmax").css("display", [5,6,16].includes(wType) ? 'flex' : 'none');
      $("#divBarWidth").css("display", [6,14,16].includes(wType) ? 'flex' : 'none');
      $("#divBarColor").css("display", [6,15].includes(wType) ? 'flex' : 'none');
      $("#divSymbolOn").css("display", [6].includes(wType) ? 'flex' : 'none');
      $("#divSymbol").css("display", [0,9,12,15].includes(wType) ? 'flex' : 'none');
      $("#divSymbolOn").css("display", [0,9,12].includes(wType) ? 'flex' : 'none');
      $("#divImgon").css("display", ([0,9,12].includes(wType) && $('#symbol').val() == '') ? 'flex' : 'none');
      $("#divImgoff").css("display", ([0,9,12].includes(wType) && $('#symbol').val() == '') ? 'flex' : 'none');
      $("#divPeak").css("display", [1,3,4,5,6,13].includes(wType) ? 'flex' : 'none');
      $("#divPeakMin").css("display", [1,3,4,5,6,13].includes(wType) ? 'flex' : 'none');
      $("#divShowValue").css("display", [5,6].includes(wType) ? 'flex' : 'none');   // only the meters evaluate 'showvalue'
      $("#divColor").css("display", [0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,16].includes(wType) ? 'flex' : 'none');
      $("#divColorCondition").css("display", [0,2,3,6,7,8,9,10,11,12].includes(wType) ? 'flex' : 'none');
      $("#divLinefeed").css("display", [10].includes(wType) ? 'flex' : 'none');
      $("#divButtons").css("display", [8].includes(wType) && !hasp ? 'flex' : 'none');
      $("#divFillRect").css("display", [15].includes(wType) ? 'flex' : 'none');
      $("#divSpin").css("display", [0,9,12].includes(wType) ? 'flex' : 'none');
      $("#divInvert").css("display", [16].includes(wType) ? 'flex' : 'none');
      $("#divFontSize").css("display", (hasp ? [2,3,4,5,6,7,9,12,15,16] : [2,3,7,9,12]).includes(wType) ? 'flex' : 'none');
      $("#divMinutes").css("display", [17].includes(wType) ? 'flex' : 'none');
      $("#divSteps").css("display", [17].includes(wType) ? 'flex' : 'none');
      $("#divRange").css("display", [1,5,6,13].includes(wType) ? 'flex' : 'none');
      $("#divBarUnit, #divBarAgg").css("display", [13].includes(wType) ? 'flex' : 'none');
      barAggChanged();
      $("#divHtml").css("display", [18].includes(wType) && !hasp ? 'contents' : 'none');

      if (wType == 18 && !hasp)
         htmlWidgetSetupParams(widget);

      if ([0,9,12].includes(wType) && $('#symbol').val() == '' && $('#symbolOn').val() == '')
         $("#divColor").css("display", 'none');

      if (wType == 16) {
         // Balance: the two colors are the negative (left) / positive (right) side

         if (byUser) {
            $('#color').spectrum('set', '#ff5757');
            $('#colorOn').spectrum('set', '#4caf50');

            if (!(parseInt($('#barwidth').val()) > 7))
               $('#barwidth').val(22);

            let sMax = parseFloat($('#scalemax').val()) || 100;
            if (!(parseFloat($('#scalemin').val()) < 0))
               $('#scalemin').val(-sMax);
         }
         $('.spColorOn').css('display', 'flex');
         $('#spanColor').html("Farbe −, +");
         $('#colorSpan').css("margin-right", '5px');
      }
      else if (![0,9,12].includes(wType) || $('#symbolOn').val() == '') {
         $('.spColorOn').css('display', 'none');
         $('#spanColor').html("Farbe, condition");
      }
      else {
         $('.spColorOn').css('display', 'flex');
         $('#spanColor').html("Farbe aus, an, condition");
         $('#colorSpan').css("margin-right", '5px');
      }

      if (hasp) {
         // settings without meaning for the HASP panel

         ['#divRescale', '#divScalestep', ...(wType == 16 ? [] : ['#divBarWidth']), '#divImgon', '#divImgoff', '#divPeak', '#divPeakMin', '#divShowValue',
          '#divLinefeed', '#divButtons', '#divRange', '#divBarUnit', '#divBarAgg'].forEach(function(id) { $(id).css('display', 'none'); });
         $('#widthfactor, #heightfactor').parent().parent().css('display', 'none');   // the rows 'Breite' and 'Höhe'
      }

      if (!hasp && item && item.blind && [0,9,12].includes(wType)) {
         // blinds on the dashboard: always the shutter symbol with the position (updateBlindSymbol()),
         //   the color mixed between 'zu' (0 %) and 'auf' (100 %) - no choice of the symbol

         ['#divSymbol', '#divSymbolOn', '#divImgon', '#divImgoff', '#divSpin'].forEach(function(id) { $(id).css('display', 'none'); });
         $('#divColor').css('display', 'flex');
         $('.spColorOn').css('display', 'flex');
         $('#spanColor').html("Farbe zu, auf, condition");
         $('#colorSpan').css("margin-right", '5px');
      }
   }

   var title = key.split(":")[0];

   if (item != null)
      title = (item.usrtitle ? item.usrtitle : item.title);

   $(form).dialog({
      modal: true,
      resizable: false,
      closeOnEscape: true,
      hide: 'fade',
      width: 'auto',
      title: 'Widget - ' + title,
      open: function() {
         var types = hasp ? hasp.types : widgetTypes;

         for (var wdKey in types) {
            $('#widgettype').append($('<option></option>')
                                    .val(types[wdKey])
                                    .html(wdKey)
                                    .attr('selected', types[wdKey] == widget.widgettype));
         }

         images.sort();

         for (var img in images) {
            $('#imgoff').append($('<option></option>')
                                .val(images[img])
                                .html(images[img])
                                .attr('selected', widget.imgoff == images[img]));
            $('#imgon').append($('<option></option>')
                               .val(images[img])
                               .html(images[img])
                               .attr('selected', widget.imgon == images[img]));
         }

         if (widget.widthfactor == null)
            widget.widthfactor = 1;

         for (var w = 0.25; w <= Math.max(8.0, widget.widthfactor); w += 0.25)
            $('#widthfactor').append($('<option></option>')
                                     .val(w)
                                     .html(w)
                                     .attr('selected', widget.widthfactor == w));

         if (widget.heightfactor == null)
            widget.heightfactor = 1;

         for (var h = 0.25; h <= Math.max(8.0, widget.heightfactor); h += 0.25)
            $('#heightfactor').append($('<option></option>')
                                     .val(h)
                                      .html(h)
                                     .attr('selected', widget.heightfactor == h));

         $('#color').spectrum({
            type: "color",
            containerClassName: 'rounded-border',
            showPalette: true,
            showSelectionPalette: true,
            palette: [ ],
            localStorageKey: "homectrl",
            togglePaletteOnly: false,
            showInitial: true,
            showAlpha: true,
            allowEmpty: false,
            replacerClassName: 'spColor'
         });

         $('#colorOn').spectrum({
            type : "color",
            showPalette: true,
            showSelectionPalette: true,
            palette: [ ],
            localStorageKey: "homectrl",
            togglePaletteOnly: false,
            showInitial: true,
            showAlpha: true,
            allowEmpty: false,
            replacerClassName: 'spColorOn'
         });

         $('#barcolor').spectrum({
            type : "color",
            showPalette: true,
            showSelectionPalette: true,
            palette: [ ],
            localStorageKey: "homectrl",
            togglePaletteOnly: false,
            showInitial: true,
            showAlpha: true,
            allowEmpty: false,
            replacerClassName: 'spColor'
         });

         var wType = parseInt($('#widgettype').val());

         if (![0,9].includes(wType) || $('#symbolOn').val() == '') {
            $('.spColorOn').css('display', 'none');
            $('#spanColor').html("Farbe");
         }

         widgetTypeChanged();

         if (hasp) {
            $(".ui-dialog-buttonpane button:contains('Vorschau')").hide();
            $(".ui-dialog-buttonpane button:contains('Reset')").hide();
         }
         $(".ui-dialog-buttonpane button:contains('Widget löschen')").attr('style','color:#ff5757');
         $(".ui-dialog-buttonpane button:contains('Reset')").attr('style','color:#ffa500');
         $(".ui-dialog-buttonpane button:contains('Reset')").attr('title', 'Alle Einstellungen dieses Widgets verwerfen und auf die Vorgaben des Sensors zurücksetzen, so als wäre es gerade neu zum Dashboard hinzugefügt worden');
      },
      buttons: {
         'Reset': function () {
            // reset the widget to its defaults: stored without options the daemon treats
            // it like a newly added widget and derives the options from the valuefacts

            var json = {};
            $('#widgetContainer > div').each(function () {
               var k = $(this).attr('id').substring($(this).attr('id').indexOf("_") + 1);
               json[k] = k == key ? "" : dashboards[actDashboard].widgets[k];
            });

            socket.send({ "event" : "storedashboards", "object" : { [actDashboard] : { 'title' : dashboards[actDashboard].title, 'widgets' : json } } });
            socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'dashboards' } });
            $(this).dialog('close');
         },

         'Widget löschen': function () {
            if (hasp) {
               hasp.onDelete();
               $(this).dialog('close');
               return;
            }

            console.log("delete widget: " + key);
            document.getElementById('div_' + key).remove();

            var json = {};
            $('#widgetContainer > div').each(function () {
               var key = $(this).attr('id').substring($(this).attr('id').indexOf("_") + 1);
               json[key] = dashboards[actDashboard].widgets[key];
            });

            // console.log("delete widget " + JSON.stringify(json, undefined, 4));
            socket.send({ "event" : "storedashboards", "object" : { [actDashboard] : { 'title' : dashboards[actDashboard].title, 'widgets' : json } } });
            socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'dashboards' } });
            $(this).dialog('close');
         },

         'Abbrechen': function () {
            if (hasp) {
               $(this).dialog('close');
               return;
            }

            // socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'dashboards' } });
            if (allSensors[key] == null) {
               console.log("missing sensor!!");
            }
            initWidget(key, dashboards[actDashboard].widgets[key]);
            updateWidget(allSensors[key], true, dashboards[actDashboard].widgets[key]);

            $(this).dialog('close');
         },
         'Vorschau': function () {
            if (hasp)
               return;      // no preview for the panel

            widget = Object.create(dashboards[actDashboard].widgets[key]); // valueFacts[key]);
            widget.title = $("#title").val();
            widget.unit = $("#unit").val();
            widget.scalemax = parseFloat($("#scalemax").val()) || 0.0;
            widget.scalemin = parseFloat($("#scalemin").val()) || 0.0;
            widget.rescale = $("#rescale").is(':checked');
            widget.scalestep = Math.max(0, parseFloat($("#scalestep").val()) || 0.0);
            widget.critmin = parseFloat($("#critmin").val()) || -1;
            widget.critmax = parseFloat($("#critmax").val()) || -1;
            widget.barwidth = Math.max(1, parseInt($("#barwidth").val()) || 7);
            widget.barcolor = $("#barcolor").spectrum('get').toRgbString();
            widget.symbol = $("#symbol").val();
            widget.symbolOn = $("#symbolOn").val();
            widget.imgon = $("#imgon").val();
            widget.imgoff = $("#imgoff").val();
            widget.widgettype = parseInt($("#widgettype").val());
            widget.color = $("#color").spectrum('get').toRgbString();
            widget.colorOn = $("#colorOn").spectrum('get').toRgbString();
            widget.colorCondition = $("#colorCondition").val();
            widget.colorConditionBar = $("#colorConditionBar").val();
            widget.showpeak = $("#peak").is(':checked');
            widget.showpeakmin = $("#peakmin").is(':checked');
            widget.showvalue = $("#showvalue").is(':checked');
            widget.buttons = $("#buttons").is(':checked');
            widget.linefeed = ['linefeed', 'center'].includes($("#spacermode").val());
            widget.center = $("#spacermode").val() == 'center';
            widget.spin = $("#spin").is(':checked');
            widget.widthfactor = $("#widthfactor").val();
            widget.heightfactor = $("#heightfactor").val();
            widget.range = $("#range").val();
            widget.barunit = $("#barunit").val();
            widget.baragg = $("#baragg").val();
            widget.fontsize = parseInt($("#fontsize").val()) || 0;

            if (widget.widgettype == 18)
               htmlWidgetSetupStore(widget);

            initWidget(key, widget);
            if (allSensors[key] != null)
               updateWidget(allSensors[key], true, widget);
         },
         'Ok': function () {
            widget.title = $("#title").val();
            widget.unit = $("#unit").val();
            widget.scalemax = parseFloat($("#scalemax").val()) || 0.0;
            widget.scalemin = parseFloat($("#scalemin").val()) || 0.0;
            widget.rescale = $("#rescale").is(':checked');
            widget.scalestep = Math.max(0, parseFloat($("#scalestep").val()) || 0.0);
            widget.critmin = parseFloat($("#critmin").val()) || -1;
            widget.critmax = parseFloat($("#critmax").val()) || -1;
            widget.barwidth = Math.max(1, parseInt($("#barwidth").val()) || 7);
            widget.barcolor = $("#barcolor").spectrum('get').toRgbString();
            widget.symbol = $("#symbol").val();
            widget.symbolOn = $("#symbolOn").val();
            widget.imgon = $("#imgon").val();
            widget.imgoff = $("#imgoff").val();
            widget.widgettype = parseInt($("#widgettype").val());
            widget.color = $("#color").spectrum("get").toRgbString();
            widget.colorOn = $("#colorOn").spectrum("get").toRgbString();
            widget.colorCondition = $("#colorCondition").val();
            widget.colorConditionBar = $("#colorConditionBar").val();
            widget.showpeak = $("#peak").is(':checked');
            widget.showpeakmin = $("#peakmin").is(':checked');
            widget.showvalue = $("#showvalue").is(':checked');
            widget.buttons = $("#buttons").is(':checked');
            widget.linefeed = ['linefeed', 'center'].includes($("#spacermode").val());
            widget.center = $("#spacermode").val() == 'center';
            widget.spin = $("#spin").is(':checked');
            widget.widthfactor = $("#widthfactor").val();
            widget.heightfactor = $("#heightfactor").val();
            widget.range = $("#range").val();
            widget.barunit = $("#barunit").val();
            widget.baragg = $("#baragg").val();
            widget.fontsize = parseInt($("#fontsize").val()) || 0;

            var json = {};

            if (hasp) {
               json[key] = widget;
            }
            else {
               initWidget(key, widget);
               if (allSensors[key] != null)
                  updateWidget(allSensors[key], true, widget);

               $('#widgetContainer > div').each(function () {
                  var key = $(this).attr('id').substring($(this).attr('id').indexOf("_") + 1);
                  json[key] = dashboards[actDashboard].widgets[key];
               });
            }

            if ($("#title").length)
               json[key]["title"] = $("#title").val();
            if ($("#unit").length)
               json[key]["unit"] = $("#unit").val();
            // if ($("#factor").length)
            //    json[key]["factor"] = parseFloat($("#factor").val());
            if ($("#scalemax").length)
               json[key]["scalemax"] = parseFloat($("#scalemax").val());
            if ($("#scalemin").length)
               json[key]["scalemin"] = parseFloat($("#scalemin").val());
            if ($("#scalestep").length)
               json[key]["scalestep"] = Math.max(0, parseFloat($("#scalestep").val()) || 0.0);
            if ($("#critmin").length)
               json[key]["critmin"] = parseFloat($("#critmin").val());
            if ($("#critmax").length)
               json[key]["critmax"] = parseFloat($("#critmax").val());
            if ($("#barwidth").length)
               json[key]["barwidth"] = Math.max(1, parseInt($("#barwidth").val()) || 7);
            if ($("#symbol").length)
               json[key]["symbol"] = $("#symbol").val();
            if ($("#symbolOn").length)
               json[key]["symbolOn"] = $("#symbolOn").val();
            if ($("#imgon").length)
               json[key]["imgon"] = $("#imgon").val();
            if ($("#imgoff").length)
               json[key]["imgoff"] = $("#imgoff").val();

            json[key]["widthfactor"] = parseFloat($("#widthfactor").val());
            json[key]["heightfactor"] = parseFloat($("#heightfactor").val());
            json[key]["range"] = parseFloat($("#range").val());
            if ($("#barunit").length)
               json[key]["barunit"] = $("#barunit").val();
            if ($("#baragg").length)
               json[key]["baragg"] = $("#baragg").val();
            json[key]["widgettype"] = parseInt($("#widgettype").val());
            json[key]["rescale"] = $("#rescale").is(':checked');
            json[key]["showpeak"] = $("#peak").is(':checked');
            json[key]["showpeakmin"] = $("#peakmin").is(':checked');
            json[key]["showvalue"] = $("#showvalue").is(':checked');
            json[key]["buttons"] = $("#buttons").is(':checked');
            json[key]["fillrect"] = $("#fillrect").is(':checked');
            json[key]["spin"] = $("#spin").is(':checked');
            json[key]["invert"] = $("#invert").is(':checked');
            json[key]["fontsize"] = parseInt($("#fontsize").val()) || 0;
            if ($("#minutes").length)
               json[key]["minutes"] = parseInt($("#minutes").val()) || 10;
            if ($("#steps").length)
               json[key]["steps"] = $("#steps").val();
            json[key]["linefeed"] = ['linefeed', 'center'].includes($("#spacermode").val());
            json[key]["center"] = $("#spacermode").val() == 'center';
            json[key]["color"] = $("#color").spectrum("get").toRgbString();
            json[key]["colorOn"] = $("#colorOn").spectrum("get").toRgbString();
            json[key]["colorCondition"] = $("#colorCondition").val();
				json[key]["colorConditionBar"] = $("#colorConditionBar").val();
            json[key]["barcolor"] = $("#barcolor").spectrum("get").toRgbString();

            if (json[key]["widgettype"] == 18 && !hasp)
               htmlWidgetSetupStore(json[key]);

            if (hasp) {
               hasp.onSave(widget);
            }
            else {
               socket.send({ "event" : "storedashboards", "object" : { [actDashboard] : { 'title' : dashboards[actDashboard].title, 'widgets' : json } } });
               socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'dashboards' } });
            }

            $(this).dialog('close');
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}
function dashboardSetup(did)
{
   let form = document.createElement("div");
   let dashboardId = parseInt(did.substring(4));

   if (dashboards[dashboardId].options == null)
      dashboards[dashboardId].options = {};

   $(form).append($('<div></div>')
                  .addClass('settingsDialogContent')

                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Titel'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'dashTitle')
                                          .attr('type', 'search')
                                          .val(dashboards[dashboardId].title)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Symbol'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'dashSymbol')
                                          .attr('type', 'search')
                                          .val(dashboards[dashboardId].symbol)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Layout'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'dashLayout')
                                          .attr('title', 'Fließend: Zeile für Zeile, ein höheres Widget macht seine ganze Zeile höher\n' +
                                                'Raster: ein höheres Widget belegt mehrere Reihen, die Widgets daneben füllen sie auf\n' +
                                                'Frei: im Setup mit der Maus beliebig anordnen (verschieben, Größe an der Ecke rechts unten)')
                                          .append($('<option></option>').val('flex').html('Fließend'))
                                          .append($('<option></option>').val('grid').html('Raster'))
                                          .append($('<option></option>').val('free').html('Frei'))
                                          .val(['grid', 'free'].includes(dashboards[dashboardId].options.layout) ? dashboards[dashboardId].options.layout : 'flex')
                                          .on('change', function() { $('#dashFreeWidthRow').css('display', $(this).val() == 'free' ? 'flex' : 'none'); })
                                         )))
                  .append($('<div></div>')
                          .attr('id', 'dashFreeWidthRow')
                          .css('display', dashboards[dashboardId].options.layout == 'free' ? 'flex' : 'none')
                          .append($('<span></span>')
                                  .html('Widgets pro Zeile'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('type', 'number').attr('min', 1).attr('max', 30).attr('step', 0.5)
                                          .attr('id', 'freewidth')
                                          .attr('placeholder', 'wie bisher')
                                          .attr('title', 'Layout Frei: so viele Widgets der Breite 1 passen nebeneinander, sie füllen immer die ganze Breite')
                                          .val(dashboards[dashboardId].options.freewidth)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Zeilenhöhe'))
                          .append($('<span></span>')
                                  // .append($('<select></select>')
											 .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'heightfactor')
                                          .val(dashboards[dashboardId].options.heightfactor)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Zeilenhöhe Kiosk'))
                          .append($('<span></span>')
                                  // .append($('<select></select>')
											 .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'heightfactorKiosk')
                                          .val(dashboards[dashboardId].options.heightfactorKiosk)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Widget Breite Kiosk'))
                          .append($('<span></span>')
                                  // .append($('<select></select>')
											 .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'widthfactorKiosk')
                                          .val(dashboards[dashboardId].options.widthfactorKiosk)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Radius Widgets'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('type', 'number').attr('min', 0).attr('max', 50).attr('step', 1)
                                          .attr('id', 'widgetRadius')
                                          .attr('title', 'Runde Ecken der Widgets dieses Dashboards [px], 0 = eckig')
                                          .val(dashboards[dashboardId].options.widgetRadius || 0)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Recht'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('id', 'dashRights')
                                          .attr('title', 'Das Dashboard wird nur Benutzern mit diesem Recht angezeigt')
                                          .append($('<option></option>').val(0x01).html('View'))
                                          .append($('<option></option>').val(0x02).html('Control'))
                                          .append($('<option></option>').val(0x04).html('Full Control'))
                                          .append($('<option></option>').val(0x08).html('Settings'))
                                          .append($('<option></option>').val(0x10).html('Admin'))
                                          .val(dashboards[dashboardId].options.rights || 0x01)
                                         )))
                  .append($('<div></div>')
                          .css('display', 'flex')
                          .append($('<span></span>')
                                  .html('Gruppe'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .addClass('rounded-border inputSetting')
                                          .attr('type', 'number')
                                          .attr('id', 'group')
                                          .val(dashboards[dashboardId].group)
                                         )))
                 );

   $(form).dialog({
      modal: true,
      resizable: false,
      closeOnEscape: true,
      hide: "fade",
      width: "auto",
      title: "Dashboard" + (dashboards[dashboardId].title ? " - " + dashboards[dashboardId].title : ""),
      open: function() {
         $(".ui-dialog-buttonpane button:contains('Dashboard löschen')").attr('style','color:#ff5757');

         // the symbol of the dashboard in front of the title, follows the input 'Symbol'

         let $title = $(this).parent().find('.ui-dialog-title');
         let showTitle = function() {
            let symbol = ($('#dashSymbol').val() || '').trim();
            let title = ($('#dashTitle').val() || '').trim();
            $title.empty()
               .append(symbol != '' ? $('<span></span>').addClass(symbol.replace(':', ' ')).css('margin-right', '6px') : null)
               .append($('<span></span>').text('Dashboard' + (title != '' ? ' - ' + title : '')));
         };

         showTitle();
         $('#dashSymbol, #dashTitle').on('input', showTitle);

         if (!dashboards[dashboardId].options.heightfactor)
            dashboards[dashboardId].options.heightfactor = 1;
         if (!dashboards[dashboardId].options.heightfactorKiosk)
            dashboards[dashboardId].options.heightfactorKiosk = 1;
         if (!dashboards[dashboardId].options.widthfactorKiosk)
            dashboards[dashboardId].options.widthfactorKiosk = 1;

//         for (let w = 0.5; w <= 2.0; w += 0.5) {
//            $('#heightfactor').append($('<option></option>')
//                                      .val(w).html(w).attr('selected', dashboards[dashboardId].options.heightfactor == w));
//            $('#heightfactorKiosk').append($('<option></option>')
//                                      .val(w).html(w).attr('selected', dashboards[dashboardId].options.heightfactorKiosk == w));
//         }
      },
      buttons: {
         'Dashboard löschen': function () {
            console.log("delete dashboard: " + dashboards[dashboardId].title);
            socket.send({ "event" : "storedashboards", "object" : { [dashboardId] : { 'action' : 'delete' } } });
            socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'dashboards' } });

            $(this).dialog('close');
         },
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Ok': function () {
            // change to the layout 'free': start with the actual arrangement

            let freeWidth = Math.min(30, Math.max(0, parseFloat($("#freewidth").val()) || 0));
            let takenWidth = $("#dashLayout").val() == 'free' ? freeTakeOver(dashboardId) : null;

            dashboards[dashboardId].options = {};
            dashboards[dashboardId].options.freewidth = freeWidth || takenWidth || freeDefaultWidth;
            dashboards[dashboardId].options.widgetRadius = Math.max(0, parseInt($("#widgetRadius").val()) || 0);
            dashboards[dashboardId].options.heightfactor = $("#heightfactor").val();
            dashboards[dashboardId].options.heightfactorKiosk = $("#heightfactorKiosk").val();
            dashboards[dashboardId].options.widthfactorKiosk = $("#widthfactorKiosk").val();
            dashboards[dashboardId].options.layout = $("#dashLayout").val();
            dashboards[dashboardId].options.rights = parseInt($("#dashRights").val()) || 0x01;
            console.log("set options: " + JSON.stringify(dashboards[dashboardId].options, undefined, 4));
            dashboards[dashboardId].title = $("#dashTitle").val();
            dashboards[dashboardId].symbol = $("#dashSymbol").val();
            dashboards[dashboardId].group = parseInt($("#group").val());

            socket.send({ "event" : "storedashboards", "object" : { [dashboardId] : { 'title' : dashboards[dashboardId].title,
                                                                                      'group' : dashboards[dashboardId].group,
                                                                                      'symbol' : dashboards[dashboardId].symbol,
                                                                                      ...(takenWidth ? { 'widgets' : dashboards[dashboardId].widgets } : {}),
                                                                                      'options' : dashboards[dashboardId].options} } });
            socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'dashboards' } });
            $(this).dialog('close');
         }
      },

      close: function() { $(this).dialog('destroy').remove(); }
   });
}

//***************************************************************************
// Bar Chart Widget - the sum of the day values needs bars of at least a day
//***************************************************************************

function barAggChanged()
{
   let dayMax = $('#baragg').val() == 'daymax';

   $('#barunit option[value="hour"]').prop('disabled', dayMax);

   if (dayMax && $('#barunit').val() == 'hour')
      $('#barunit').val('day');
}
