/*
 *  iosetup.js
 *
 *  (c) 2020-2023 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 */

var activeSection = '';
var ioSections = {};
var changes = false;
var cvEditor = null;
var doEditor = null;

// CodeMirror (the LUA editor) is loaded on demand, it is only needed here

async function loadCodeMirror()
{
   try {
      await loadAssets(['lib/codemirror/codemirror.js', 'lib/codemirror/codemirror.css']);
      await Promise.all(['lib/codemirror/simple.js',
                         'lib/codemirror/jump-to-line.js',
                         'lib/codemirror/searchcursor.js',
                         'lib/codemirror/search.js',
                         'lib/codemirror/annotatescrollbar.js',
                         'lib/codemirror/matchesonscrollbar.js',
                         'lib/codemirror/matchesonscrollbar.css',
                         'lib/codemirror/dialog.js',
                         'lib/codemirror/dialog.css',
                         'lib/codemirror/show-hint.js',
                         'lib/codemirror/show-hint.css'].map(function(url) { return loadAssets([url]); }));
   }
   catch (e) {
      showInfoDialog({ 'status': -1, 'message': 'Laden des Editors fehlgeschlagen: ' + e.message });
      return false;
   }

   defineLuaMode();

   return true;
}

function defineLuaMode()
{
   if (CodeMirror.modes.lua)
      return;

   CodeMirror.defineSimpleMode('lua', {
      start: [
         {regex: /--\[\[/,                                          token: 'comment',  next: 'comment_ml'},
         {regex: /--.*$/,                                           token: 'comment'},
         {regex: /"(?:[^\\"]|\\.)*"?/,                             token: 'string'},
         {regex: /'(?:[^\\']|\\.)*'?/,                             token: 'string'},
         {regex: /\[\[/,                                            token: 'string',   next: 'string_ml'},
         {regex: /(?:and|break|do|else|elseif|end|false|for|function|goto|if|in|local|nil|not|or|repeat|return|then|true|until|while)\b/, token: 'keyword'},
         {regex: /[+\-*\/\^%#<>=&|~:,;.(){}\[\]]/,                token: 'operator'},
         {regex: /0x[0-9a-fA-F]+|[0-9]+\.?[0-9]*(?:[eE][+\-]?[0-9]+)?/, token: 'number'},
         {regex: /[a-zA-Z_][a-zA-Z0-9_]*/,                        token: 'variable'},
      ],
      comment_ml: [
         {regex: /.*?\]\]/,  token: 'comment', next: 'start'},
         {regex: /.*/,       token: 'comment'},
      ],
      string_ml: [
         {regex: /.*?\]\]/,  token: 'string',  next: 'start'},
         {regex: /.*/,       token: 'string'},
      ],
      meta: { lineComment: '--' }
   });
}

// ----------------------------------------------------------------
// Sensor Setup
// ----------------------------------------------------------------

function initSensorSetup()
{
   // console.log(JSON.stringify(valueFacts, undefined, 4));

   changes = false;
   hideProgressDialog();

   showControlContainer();
   $('#container').removeClass('hidden');

   prepareSetupMenu();

   // die zuletzt gewählte Sensor Kategorie wiederherstellen,
   //   sofern dieser Typ (noch) existiert

   if (activeSection == '')
      activeSection = localStorage.getItem(storagePrefix + 'activeIoSection');

   let sections = [];

   for (var i = 0; i < valueTypes.length; i++)
      sections.push(ioSectionId(valueTypes[i]));

   if (!sections.includes(activeSection))
      activeSection = sections.length ? sections[0] : '';

   $("#controlContainer")
      .empty()
      .append($('<div></div>')
              .append($('<button></button>')
                      .attr('id', 'btnStoreIoSetup')
                      .attr('disabled', true)
                      .addClass('rounded-border tool-button')
                      .html('Speichern')
                      .click(function() { storeSensorSetup(); }))
              .append($('<button></button>')
                      .addClass('rounded-border tool-button')
                      .html('Update Scripts')
                      .click(function() {
                         socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'valuefacts', 'forceScripts':true } });
                         showProgressDialog();
                      })))
      .append($('<button></button>')
              .addClass('rounded-border tool-button')
              .html('GPIO Pinout')
              .click(function() { showGpio(); }))

      .append($('<div></div>')
              .addClass('button-group-spacing'))
      .append($('<div></div>')
              .addClass('labelB1')
              .html('Filter'))
      .append($('<input></input>')
              .attr('id', 'incSearchName')
              .attr('placeholder', 'expression... (Titel, Typ, ID)')
              .attr('type', 'search')
              .addClass('input rounded-border clearableOD')
              .css('width', '-webkit-fill-available')
              .css('width', '-moz-available')
              .css('margin-bottom', '8px')
              .val(localStorage.getItem(storagePrefix + 'ioFilterName') || '')
              .on('input search change', function() {
                 localStorage.setItem(storagePrefix + 'ioFilterName', $(this).val());
                 switchTable(activeSection);
              }))
      .append($('<div></div>')
              .append($('<select></select>')
                      .attr('id', 'filterSensorSetup')
                      .attr('title', 'Status der Sensoren')
                      .addClass('rounded-border input')
                      .css('width', '-webkit-fill-available')      // as wide as the filter input and the buttons
                      .css('width', '-moz-available')
                      .append(ioFilterModes.map(m => $('<option></option>').val(m).text(ioFilterLabels[m])))
                      .val(filterMode)
                      .on('change', function() { filterSensorSetup($(this).val()); })))
      .append($('<div></div>')
              .addClass('button-group-spacing'))
      .append($('<div></div>')
              .addClass('button-group-spacing'));

   let padding = parseInt(getComputedStyle(document.documentElement).getPropertyValue('--containerPadding'));
   var w = $('#container').innerWidth() - padding * 2 - 20;
   var h = $('#container').innerHeight() - padding * 2 - 20;

   $('#container')
      .empty()
      .append($('<div></div>')
              .attr('id', 'ioSetupContainer')
              .addClass('setupContainer ioSetup'))       // styles in iosetup.css
      .append($('<div></div>')
              .attr('id', 'gpioState')
              .addClass('hidden rounded-border ioGpio'));

   for (var i = 0; i < valueTypes.length; i++) {
      var section = ioSectionId(valueTypes[i]);

      if (!$("#"+'btn_' + section).length) {
         $("#controlContainer").append($('<div></div>')
                                       .append($('<button></button>')
                                               .attr('id', 'btn_' + section)
                                               .attr('title', valueTypes[i].title)
                                               .addClass('rounded-border tool-button cfgCatButton')
                                               .click({ "section" : section }, function(event) { switchTable(event.data.section); })
                                               .append($('<span></span>').addClass('mdi ' + ioTypeIcon(valueTypes[i])))
                                               .append($('<span></span>').text(valueTypes[i].title))));

         ioSections[section] = {};
         ioSections[section].title = valueTypes[i].title;
         ioSections[section].type = valueTypes[i].type;
         ioSections[section].icon = ioTypeIcon(valueTypes[i]);
      }
   }

   $("#content").height($(window).height() - getTotalHeightOf('menu')- getTotalHeightOf('footer') - sab);
   $("#container").css('height', '');  // reset until all pages using the height of 'content'
   window.onresize = function() {
      $("#content").height($(window).height() - getTotalHeightOf('menu')- getTotalHeightOf('footer') - sab);
   };

   showTable(activeSection);
}

// the id of the section (table body / button) of a value type: from its title, letters and digits only -
//   the id is used unescaped in selectors ('#' + id), a '@' (free@home) or '.' would break them

function ioSectionId(valueType)
{
   return 'io' + valueType.title.replace(/[^\p{L}\p{N}_-]/gu, '');
}

// the filter of the sensor setup, kept in the browser: all, without the unused ones (not connected / configured,
//   reported by a service like p4mqttd, the default), only the active ones, only the inactive ones (state 'D')

const ioFilterModes = [ 'all', 'used', 'active', 'inactive' ];
const ioFilterLabels = { 'all': 'alle', 'used': 'belegte', 'active': 'aktive', 'inactive': 'inaktive' };
var filterMode = { '0': 'all', '1': 'active', '3': 'inactive' }[localStorage.getItem(storagePrefix + 'ioFilterActive')] || 'used';

// the icon of a sensor type, the symbol of the value type is 'mdi:mdi-<name>'

function ioTypeIcon(valueType)
{
   let symbol = valueType && valueType.symbol ? valueType.symbol : '';
   return symbol.startsWith('mdi:') ? symbol.substring(4) : 'mdi-tune-variant';
}

function filterSensorSetup(mode)
{
   function doProceed() {
      filterMode = mode;
      localStorage.setItem(storagePrefix + 'ioFilterActive', { 'all': '0', 'active': '1', 'used': '2', 'inactive': '3' }[filterMode]);
      showTable(activeSection);
   }

   // aborted -> the select box shows the filter in use again

   $("#filterSensorSetup").val(filterMode);

   if (changes)
      confirmDialog(() => { $("#filterSensorSetup").val(mode); doProceed(); },
                    'Changes pending, proceed and forget changes or abort?', 'Proceed', 'Abort');
   else {
      $("#filterSensorSetup").val(mode);
      doProceed();
   }
}

function switchTable(section)
{
   function doProceed() {
      showTable(section)
   }

   if (changes)
      confirmDialog(doProceed, 'Changes pending, proceed and forget changes or abort?', 'Proceed', 'Abort');
   else
      showTable(section);
}

function showTable(section)
{
   changes = false;
   $('#btnStoreIoSetup').attr('disabled', true)
   $('#gpioState').addClass('hidden');
   $('#ioSetupContainer').removeClass('hidden');

   activeSection = section;

   // a filter hiding more than the unused sensors is marked (orange)
   $('#filterSensorSetup').toggleClass('ioFilterSet', filterMode != 'used' && filterMode != 'all');

   if (activeSection)
      localStorage.setItem(storagePrefix + 'activeIoSection', activeSection);

   $('button[id^="btn_io"]').removeClass('cfgCatActive');
   $('#btn_' + activeSection).addClass('cfgCatActive');

   let headRow = $('<tr>')
      .append($('<td>').css('width', '22%').text('Name'))
      .append($('<td>').css('min-width', '25vw').text('Titel'))
      .append($('<td>').css({width: '7%', 'min-width': '70px'}).text('Einheit'))
      .append($('<td>').css('width', '5%').text('Aktiv'))
      .append($('<td>').css('width', '5%').text('Aufz.'))
      .append($('<td>').css('width', '12%').text('ID'))
      .append($('<td>').css('width', '7%').text('Batterie'));

   if (activeSection == 'ioGPIO')
      headRow.append($('<td>').css('width', '10%').text('Funktion'));

   headRow.append($('<td>').addClass('ioActionsCol'));      // the width in iosetup.css (fits the icon buttons)

   let tbody = $('<tbody>').attr('id', section);

   let table = $('<table>')
       .addClass('tableMultiCol ioTable')
       .append($('<thead>')
               .append(headRow))
       .append(tbody);

   // the head: icon, title and count of the category, the add button for CV / SCN

   let count = $('<span></span>').addClass('ioSetupCount');
   let head = $('<div></div>').addClass('ioSetupHead')
       .append($('<div></div>').addClass('ioSetupTitle')
               .append($('<span></span>').addClass('mdi ' + (ioSections[section].icon || 'mdi-tune-variant')))
               .append($('<span></span>').text(ioSections[section].title))
               .append(count));

   if (ioSections[section].type == 'CV' || ioSections[section].type == 'SCN') {
      head.append($('<button>')
                  .attr('type', 'button')
                  .addClass('buttonOptions rounded-border ioAdd')
                  .append($('<span></span>').addClass('mdi mdi-plus'))
                  .append($('<span></span>').text(ioSections[section].type == 'SCN' ? 'Neue Szene' : 'Neuer Calc Sensor'))
                  .on('click', function() {
                     socket.send({ "event" : "storesensorsetup", "object" : {
                        'type' : ioSections[section].type,
                        'name' : ioSections[section].type == 'SCN' ? 'Szene' : 'Calc Sensor',
                        'action' : 'add'
                     }});
                  }));
   }

   $('#ioSetupContainer').empty()
      .append(head)
      .append($('<div></div>').addClass('ioTableWrap').append(table))
      .off('change input')
      .on('change input', 'input, select', function() {
         let tr = $(this).closest('tr');
         tr.data('changed', true).addClass('ioChanged');
         if (this.id && this.id.startsWith('state_'))
            tr.toggleClass('ioInactive', !this.checked);
         $('#btnStoreIoSetup').attr('disabled', false);
         changes = true;
      });

   let filterSensorExpression = null;

   if ($("#incSearchName").val() != "") {
      try {
         filterSensorExpression = new RegExp($("#incSearchName").val());
      }
      catch (err) {
         filterSensorExpression = null;      // incomplete while typing (e.g. '('), no filter
      }
   }

   // sort value facts

   let valueFactsSorted = Object.keys(valueFacts).sort(function(a, b) {
      if (valueFacts[a].type != valueFacts[b].type)
         return valueFacts[a].type.localeCompare(valueFacts[b].type);
      if (isNaN(valueFacts[a].name[0]))
         return valueFacts[a].name.localeCompare(valueFacts[b].name);
      return parseInt(valueFacts[a].name) - parseInt(valueFacts[b].name);
   });

   for (let k = 0; k < valueFactsSorted.length; ++k) {
      let key = valueFactsSorted[k];
      let item = valueFacts[key];
      let usrtitle = item.usrtitle != null ? item.usrtitle : "";

      if ((filterMode == 'active' && !item.state) || (filterMode == 'used' && item.unused && !item.state)
          || (filterMode == 'inactive' && (item.state || item.unused)))
         continue;

      // the expression matches the title, the own title or the id with the type ('P4VA', 'P4VA:0x1d')

      if (filterSensorExpression && !filterSensorExpression.test(item.title) && !filterSensorExpression.test(usrtitle)
          && !filterSensorExpression.test(key))
         continue;

      let sectionId = '';

      for (var i = 0; i < valueTypes.length; i++) {
         if (valueTypes[i].type == item.type) {
            sectionId = ioSectionId(valueTypes[i]);
         }
      }

      let root = $('#' + sectionId);

      if (!root.length)
         continue;

      let titleParts = item.title.split("\n");
      let id = item.type + item.address;

      // the classes / labels of the cells: on small displays a row is a card (iosetup.css)

      let tr = $('<tr>')
          .toggleClass('ioInactive', !item.state)
          .toggleClass('ioUnused', !!item.unused && !item.state)
          .append($('<td>')
                  .addClass('ioCellName')
                  .attr('id', 'row_' + id)
                  .data('address', item.address)
                  .data('type', item.type)
                  .append($('<div>')
                          .addClass('ioName')
                          .text(titleParts[0])
                          .append(item.unused ? $('<span>').addClass('ioUnusedTag')
                                  .attr('title', 'Laut Steuerung nicht angeschlossen bzw. nicht konfiguriert')
                                  .text('nicht belegt') : []))
                  .append($('<div>')
                          .addClass('ioSub')
                          .text(titleParts.length > 1 ? titleParts[1] : '')))
          .append($('<td>').addClass('tableMultiColCell ioCellTitle').attr('data-label', 'Titel')
                  .append($('<input>')
                          .attr({id: 'usrtitle_' + id, type: 'search', value: usrtitle})
                          .addClass('inputSetting rounded-border')
                         ))
          .append($('<td>').addClass('tableMultiColCell ioCellUnit').attr('data-label', 'Einheit')
                  .append($('<input>')
                          .attr({id: 'unit_' + id, type: 'search', value: item.unit})
                          .addClass('inputSetting rounded-border')
                         ))
          .append($('<td>').addClass('ioCellSwitch').attr('data-label', 'Aktiv')
                  .append($('<input>')
                          .attr({id: 'state_' + id, type: 'checkbox'})
                          .prop('checked', !!item.state)
                          .addClass('rounded-border input'))
                  .append($('<label>')
                          .attr('for', 'state_' + id)))
          .append($('<td>').addClass('ioCellSwitch').attr('data-label', 'Aufzeichnen')
                  .append($('<input>').attr({id: 'record_' + id, type: 'checkbox'})
                          .prop('checked', !!item.record)
                          .addClass('rounded-border input'))
                  .append($('<label>').attr('for', 'record_' + id)))
          .append($('<td>').addClass('ioCellId').attr('data-label', 'ID')
                  .append($('<div>').addClass('ioKey').text(key))
                  .append($('<div>').addClass('ioSub').text(item.mac || '')))   // deCONZ MAC
          .append($('<td>').addClass('ioCellBattery')        // battery devices (deCONZ sensors, ...)
                  .toggleClass('ioCellEmpty', !(allSensors[key] && allSensors[key].battery != null && allSensors[key].battery >= 0))
                  .attr('data-label', 'Batterie')
                  .append(allSensors[key] && allSensors[key].battery != null && allSensors[key].battery >= 0
                          ? [batterySymbol(allSensors[key].battery), $('<span></span>').text(' ' + allSensors[key].battery + ' %')]
                          : []));

      let gpioFct = "deactivated";

      if (item.type == 'GPIO') {
         gpioFct = (item.settings && item.settings.fct && item.settings.fct != '') ? item.settings.fct : "deactivated";
         tr.append(
            $('<td>').addClass('tableMultiColCell ioCellFunction').attr('data-label', 'Funktion').append(
               $('<select>').attr('id', 'function_' + id).addClass('inputSetting rounded-border')
                  .append($('<option>').val('deactivated').text('Off'))
                  .append($('<option>').val('occupied').text('Occupied'))
                  .append($('<option>').val('in').text('In'))
                  .append($('<option>').val('out').text('Out'))
                  .val(gpioFct))
         );
      }

      // action buttons (icons) in one cell, a missing one keeps its place (the icons stay in columns)

      let actions = $('<td>').addClass('iconButtons ioCellActions');

      let iconButton = function(show, icon, color, title, action) {
         let btn = $('<button>')
             .addClass('iconButton ' + color)
             .attr('title', title)
             .append($('<span></span>').addClass('mdi ' + icon));

         if (show)
            btn.on('click', action);
         else
            btn.addClass('iconButtonSpace').attr('tabindex', -1);

         actions.append(btn);
         return btn;
      };

      let hasSetup = item.type.startsWith('MCPO') || item.type.startsWith('MCPI') ||
          item.type == 'SC' || item.type == 'SCN' || item.type == 'GPIO' ||
          item.type == 'CV' || item.type == 'AI' ||
          item.light || item.blind || item.ruleSource ||
          item.type.startsWith('ADS');
      let deletable = item.type != 'WEA' && item.type != 'BMS' && item.type != 'MOPEKA'
          && item.type != 'VIC' && !item.type.startsWith('VOTRO');

      // the info dialog of the dashboard (data, rules, last raw message if the daemon holds one)

      iconButton(allSensors[key], 'mdi-information', 'iconBlue', 'Info', () => sensorInfoDialog(key));

      iconButton(hasSetup, 'mdi-cog', 'iconGray', 'Setup', () => sensorSetupDialog(item.type, item.address))
         .attr('id', 'btnSensorSetup_' + id)
         .attr('disabled', hasSetup && item.type == 'GPIO' ? gpioFct == 'deactivated' || gpioFct == 'occupied' : false);

      iconButton(item.type == 'SC' && item.parameter && item.parameter.cloneable, 'mdi-content-copy', 'iconGreen', 'Clone',
                 () => sensorScClone(item.type, item.address));

      iconButton(deletable, 'mdi-trash-can-outline', 'iconRed', 'Löschen', () => deleteValueFact(item.type, item.address));

      tr.append(actions);
      root.append(tr);
   }

   let rows = $('#' + section + ' > tr').length;

   count.text(rows);

   if (!rows)
      $('#' + section).append($('<tr>').append($('<td>').attr('colspan', headRow.children().length).addClass('ioEmpty')
                                               .text(filterMode != 'all' || filterSensorExpression ? 'Keine Sensoren für den Filter' : 'Keine Sensoren')));
}

var calSensorType = '';
var calSensorAddress = -1;

function updateSensorSetupValue()
{
   if (typeof scnUpdate === 'function')
      scnUpdate();

   var key = toKey(calSensorType, calSensorAddress);

   if (calSensorType != '' && allSensors[key] != null && allSensors[key].plain != null) {
      $('#actuaCalValue').val(allSensors[key].value + ' ' + valueFacts[key].unit + ' (' + allSensors[key].plain + ')');
   }
}

function sensorSetupDialog(type, address)
{
   function doProceed() {
      let fact = valueFacts[toKey(type, parseInt(address))] || {};   // capabilities: light, blind, ruleSource

      showTable(activeSection);

      if (type == 'GPIO')
         sensorGpioSetup(type, address);
      else if (type == 'AI' || type.startsWith('ADS'))
         sensorAiSetup(type, address);
      else if (type == 'CV')
         sensorCvSetup(type, address);
      else if (type.startsWith('MCPO'))
         sensorDoSetup(type, address);
      else if (type.startsWith('MCPI'))
         sensorDiSetup(type, address);
      else if (type == 'SC')
         sensorScSetup(type, address);
      else if (type == 'SCN')
         sensorScnSetup(type, address);
      else if (fact.light || fact.blind)
         sensorActorSetup(type, address);
      else if (fact.ruleSource)
         sensorRulesSetup(type, address);
   }

   if (changes)
      confirmDialog(doProceed, 'Changes pending, proceed and forget changes or abort?', 'Proceed', 'Abort');
   else
      doProceed();
}

function sensorAiSetup(type, address)
{
   console.log("sensorSetup ", type, address);

   calSensorType = type;
   calSensorAddress = parseInt(address);

   var key = toKey(calSensorType, calSensorAddress);
   var currentPoint = 'pointA';
   var form = document.createElement("div");

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined");
      return;
   }

   $(form).append($('<div></div>')
                  .addClass('settingsDialogContent')
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Kalibrieren'))
                          .append($('<span></span>')
                                  .append($('<select></select>')
                                          .attr('id', 'calPointSelect')
                                          .addClass('rounded-border inputSetting')
                                          .change(function() {
                                             if (currentPoint == 'pointA') {
                                                valueFacts[key].calPointA = parseFloat($('#calPoint').val());
                                                valueFacts[key].calPointValueA = parseFloat($('#calPointValue').val());
                                             } else {
                                                valueFacts[key].calPointB = parseFloat($('#calPoint').val());
                                                valueFacts[key].calPointValueB = parseFloat($('#calPointValue').val());
                                             }
                                             currentPoint = $(this).val();
                                             if (currentPoint == 'pointA') {
                                                $('#calPoint').val(valueFacts[key].calPointA);
                                                $('#calPointValue').val(valueFacts[key].calPointValueA);
                                             } else {
                                                $('#calPoint').val(valueFacts[key].calPointB);
                                                $('#calPointValue').val(valueFacts[key].calPointValueB);
                                             }
                                          }))
                                 ))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Aktuell'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'actuaCalValue')
                                          .addClass('rounded-border inputSetting')
                                          .css('pointer-events', 'none')
                                          .css('background-color', 'var(--yellow2)')
                                          .css('color', 'var(--neutral0)')
                                          .css('width', '60%')
                                          .val('-'))
                                  .append($('<button></button>')
                                          .addClass('buttonOptions rounded-border')
                                          .css('width', 'auto')
                                          .css('float', 'right')
                                          .html('>')
                                          .click(function() { $('#calPointValue').val(allSensors[toKey(calSensorType, calSensorAddress)].plain); }))
                                 ))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('bei Wert'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'calPoint')
                                          .attr('type', 'number')
                                          .attr('step', 0.1)
                                          .addClass('rounded-border inputSetting')
                                          .val(valueFacts[key].calPointA)
                                         )))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('-> Sensor Wert'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'calPointValue')
                                          .attr('type', 'number')
                                          .attr('step', 0.1)
                                          .addClass('rounded-border inputSetting')
                                          .val(valueFacts[key].calPointValueA)
                                         )))
                  .append($('<br></br>'))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Runden'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'round')
                                          .attr('type', 'number')
                                          .attr('step', 0.1)
                                          .addClass('rounded-border inputSetting')
                                          .val(valueFacts[key].round)
                                         )))
                  .append($('<div></div>')
                          .append($('<span></span>')
                                  .html('Abschneiden unter')
                                 )
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'cutBelow')
                                          .attr('type', 'number')
                                          .attr('step', 0.1)
                                          .addClass('rounded-border inputSetting')
                                          .val(valueFacts[key].cutBelow)
                                         )))
                 );

   var title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   $(form).dialog({
      modal: true,
      resizable: false,
      closeOnEscape: true,
      hide: "fade",
      width: "500px",
      title: "Sensor '" + title + "' kalibrieren",
      open: function() {
         calSensorType = type;
         calSensorAddress = parseInt(address);

         $('#calPointSelect').append($('<option></option>').val('pointA').html('Punkt 1'));
         $('#calPointSelect').append($('<option></option>').val('pointB').html('Punkt 2'));

         if (allSensors[key] != null)
            $('#actuaCalValue').val(allSensors[key].value + ' ' + valueFacts[key].unit + ' (' + (allSensors[key].plain != null ? allSensors[key].plain : '-') + ')');
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Speichern': function () {
            valueFacts[key].cutBelow = parseFloat($('#cutBelow').val());
            valueFacts[key].round = parseInt($('#round').val());

            if (currentPoint == 'pointA') {
               valueFacts[key].calPointA = parseFloat($('#calPoint').val());
               valueFacts[key].calPointValueA = parseFloat($('#calPointValue').val());
            } else {
               valueFacts[key].calPointB = parseFloat($('#calPoint').val());
               valueFacts[key].calPointValueB = parseFloat($('#calPointValue').val());
            }

            console.log("store AI sensor settings", valueFacts[key].calPointA, '/', valueFacts[key].calPointValueA, '|', valueFacts[key].calPointB, '/', valueFacts[key].calPointValueB);

            socket.send({ "event" : "storesensorsetup", "object" : {
               'type':     calSensorType,
               'address':  calSensorAddress,
               'settings': {
                  'round':    valueFacts[key].round,
                  'cutBelow': valueFacts[key].cutBelow,
                  'pointA':   valueFacts[key].calPointA,
                  'valueA':   valueFacts[key].calPointValueA,
                  'pointB':   valueFacts[key].calPointB,
                  'valueB':   valueFacts[key].calPointValueB
               }
            }});

            $(this).dialog('close');
         }
      },
      close: function() {
         calSensorType = '';
         calSensorAddress = -1;
         $(this).dialog('destroy').remove();
      }
   });
}

function deleteValueFact(type, address)
{
   let form = $('<div>')
       .append($('<div>').addClass('dialog-content').text('Sensor ' + toKey(type, address) + ' löschen?'))
       .append($('<div>').css('margin-top', '12px')
               .append($('<input>').attr({ id: 'deleteWithData', type: 'checkbox' }).addClass('rounded-border input'))
               .append($('<label>').attr('for', 'deleteWithData')
                       .text('auch Messwerte, Spitzenwerte, Alarme und Schema-Element löschen')));

   form.dialog({
      hide: "fade",
      width: "auto",
      modal: true,
      title: "CONFIRM",
      buttons: {
         'Löschen': function() {
            let withData = $('#deleteWithData').is(':checked');
            $(this).dialog('close');
            console.log("sensor delete ", type, address, withData ? "with data" : "");

            socket.send({ "event" : "storesensorsetup", "object" : {
               'type' : type,
               'address' : parseInt(address),
               'action' : 'delete',
               'withData' : withData
            }});
         },
         'Abbrechen': function() { $(this).dialog('close'); }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

//***************************************************************************
// Time ranges (tab 'Zeiten' of the outputs, time control of the actors)
//   start / end: fixed time 'HH:MM' or sun event (sunRefs), each with an offset [min];
//   with allowEmpty a side can be 'keine' (actors switch only at the limits)
//***************************************************************************

function createTimeSide(label, cls, ref, offset, allowEmpty = false) {
   let isSun = sunRefs[ref] != null;
   let isEmpty = allowEmpty && !ref;
   let $select = $('<select></select>').addClass('rounded-border do-timer-ref ' + cls + '-ref');

   if (allowEmpty)
      $select.append($('<option></option>').val('').text('keine'));

   $select.append($('<option></option>').val('time').text('Uhrzeit'));

   for (const [key, title] of Object.entries(sunRefs))
      $select.append($('<option></option>').val(key).text(title));

   $select.val(isEmpty ? '' : isSun ? ref : 'time');

   let $time = $('<input></input>').attr('type', 'time').addClass('do-timer-input ' + cls).val(isSun || isEmpty ? '' : ref);
   let $offset = $('<input></input>').attr('type', 'number').attr('step', '1').attr('title', 'Offset [min]')
       .addClass('do-timer-input do-timer-offset ' + cls + '-offset').val(offset ? offset : 0);
   let $unit = $('<span>min</span>');
   let $resolved = $('<span></span>').addClass('do-timer-resolved');

   let update = function() {
      let sel = $select.val();
      $time.toggle(sel == 'time');
      $offset.toggle(sel != '');
      $unit.toggle(sel != '');
      let resolved = sel != '' ? resolveTimeRef(sel != 'time' ? sel : $time.val(), $offset.val()) : null;
      $resolved.text(resolved ? '(' + resolved + ')' : '');
   };

   $select.on('change', update);
   $time.on('change', update);
   $offset.on('input', update);
   update();

   // the fields in their own wrapping block, a wrapped line stays beside the label

   return $('<div></div>').addClass('do-timer-side')
      .append($('<span></span>').text(label).addClass('do-timer-label'))
      .append($('<span></span>').addClass('do-timer-fields')
              .append($select)
              .append($time)
              .append($offset)
              .append($unit)
              .append($resolved));
}

// optional date range of a time range ('DD.MM', also over the turn of the year), selected by day and month

const monthNames = ['Jan', 'Feb', 'Mär', 'Apr', 'Mai', 'Jun', 'Jul', 'Aug', 'Sep', 'Okt', 'Nov', 'Dez'];

function createDateSide(t) {
   let $date = (cls, value) => {
      let [d, m] = (value || '').split('.');
      let $day = $('<select></select>').addClass('rounded-border do-timer-ref ' + cls + '-day').append($('<option></option>').val('').text('--'));
      let $month = $('<select></select>').addClass('rounded-border do-timer-ref ' + cls + '-month').append($('<option></option>').val('').text('--'));

      for (let i = 1; i <= 31; i++)
         $day.append($('<option></option>').val(String(i).padStart(2, '0')).text(i + '.'));
      for (let i = 1; i <= 12; i++)
         $month.append($('<option></option>').val(String(i).padStart(2, '0')).text(monthNames[i-1]));

      $day.val(d || '');
      $month.val(m || '');

      return $('<span></span>').addClass('do-timer-date').append($day).append($month);
   };

   return $('<div></div>').addClass('do-timer-side').attr('title', 'leer = ganzjährig')
      .append($('<span></span>').text('Gültig').addClass('do-timer-label'))
      .append($('<span></span>').addClass('do-timer-fields')
              .append($date('timer-date-from', t.dateFrom))
              .append($('<span>–</span>'))
              .append($date('timer-date-to', t.dateTo)));
}

function dateSideValue($row, cls) {      // 'DD.MM' or '' (day and month both needed)
   let d = $row.find('.' + cls + '-day').val();
   let m = $row.find('.' + cls + '-month').val();

   return d && m ? d + '.' + m : '';
}

//   levels: blinds (HMB), position [%] at start / end of the range { 'levelIn': 0, 'levelOut': 100 }

let timeRowCount = 0;

function createTimeRow(t = { 'start': '08:00', 'end': '17:00' }, labels = ['Von', 'Bis'], allowEmpty = false, levels = null) {
   let $row = $('<div></div>').addClass('do-timer-row');

   // enabled: a switched off range stays configured (the checkbox is drawn by its label, needs a unique id)

   let enId = 'timeRowEnabled' + (++timeRowCount);
   let $enabled = $('<input></input>').attr('type', 'checkbox').attr('id', enId).addClass('timer-enabled')
       .prop('checked', t.enabled !== false)
       .on('change', function() { $row.toggleClass('do-timer-off', !this.checked); });

   $row.toggleClass('do-timer-off', t.enabled === false)
      .append($('<span></span>').addClass('do-timer-enabled').attr('title', 'Zeile aktiv')
              .append($enabled).append($('<label></label>').prop('for', enId)));

   let $start = createTimeSide(labels[0], 'timer-start', t.start, t.startOffset, allowEmpty);
   let $end = createTimeSide(labels[1], 'timer-end', t.end, t.endOffset, allowEmpty);

   if (levels) {
      let level = (cls, value, title) => $('<span></span>').addClass('do-timer-level')
          .append($('<input></input>').attr('type', 'number').attr('min', '0').attr('max', '100').attr('step', '1')
                  .attr('title', title).addClass('do-timer-input do-timer-offset ' + cls).val(value))
          .append($('<span>%</span>'));

      // right after the label 'Zu' / 'Auf' (fixed place, the rest of the side varies with the time reference)

      $start.find('.do-timer-fields').prepend(level('timer-start-level', levels.levelIn, 'Position [%], 0 = ganz zu'));
      $end.find('.do-timer-fields').prepend(level('timer-end-level', levels.levelOut, 'Position [%], 100 = ganz auf'));
   }

   $row.append($('<div></div>').addClass('do-timer-sides')
               .append($start)
               .append($end)
               .append(createDateSide(t)))
       .append($('<button></button>').text('X').addClass('do-timer-delete').on('click', function() { $row.remove(); }));
   return $row;
}

// the rows of a container -> [{ start, startOffset, end, endOffset [, dateFrom, dateTo] }]

function collectTimeRows($container, allowEmpty = false) {
   let timesArray = [];

   $container.find('.do-timer-row').each(function() {
      let side = (cls) => {
         let ref = $(this).find('.' + cls + '-ref').val();
         return ref == '' ? '' : ref != 'time' ? ref : $(this).find('input.' + cls).val();
      };
      let start = side('timer-start');
      let end = side('timer-end');

      if (allowEmpty ? (start || end) : (start && end)) {
         let range = { 'start': start, 'startOffset': parseInt($(this).find('.timer-start-offset').val()) || 0,
                       'end': end, 'endOffset': parseInt($(this).find('.timer-end-offset').val()) || 0 };
         let dateFrom = dateSideValue($(this), 'timer-date-from');
         let dateTo = dateSideValue($(this), 'timer-date-to');

         if (dateFrom && dateTo) {         // both or none
            range.dateFrom = dateFrom;
            range.dateTo = dateTo;
         }

         if (!$(this).find('.timer-enabled').is(':checked'))
            range.enabled = false;

         if ($(this).find('.timer-start-level').length) {   // blinds: position per range
            let level = (cls, def) => { let v = parseInt($(this).find('.' + cls).val()); return isNaN(v) ? def : Math.min(100, Math.max(0, v)); };
            range.levelIn = level('timer-start-level', 0);
            range.levelOut = level('timer-end-level', 100);
         }

         timesArray.push(range);
      }
   });

   return timesArray;
}

function sensorGpioSetup(type, address)
{
   let key = toKey(type, parseInt(address));

   if (!valueFacts[key].settings)
      valueFacts[key].settings = {};

   if (!valueFacts[key].settings.fct || valueFacts[key].settings.fct == '')
      valueFacts[key].settings.fct = 'deactivated';

   if (valueFacts[key].settings.fct == 'in')
      sensorDiSetup(type, address);
   else if (valueFacts[key].settings.fct == 'out')
      sensorDoSetup(type, address);
}

async function sensorDoSetup(type, address)
{
   if (!await loadCodeMirror())
      return;

   calSensorType = type;
   calSensorAddress = address;

   let key = toKey(calSensorType, parseInt(calSensorAddress));
   let form = document.createElement("div");

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined");
      return;
   }

   let currentOutputMode = (valueFacts[key].settings && valueFacts[key].settings.outputModes !== undefined)
                           ? valueFacts[key].settings.outputModes
                           : 1;

   let isManualChecked = (currentOutputMode & 0x01) === 0x01;
   let isAutoChecked = (currentOutputMode & 0x02) === 0x02;

   // Struktur bleibt 1:1 identisch, wir schalten die Zeilen später einfach per ID sichtbar/unsichtbar

   $(form).append($('<div></div>')
                  .addClass('settingsDialogContent')
                  .append($('<div></div>')
                          .attr('id', 'row-modus')
                          .append($('<span></span>').html('Modus'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'modeManual')
                                          .attr('type', 'checkbox')
                                          .addClass('rounded-border inputSetting')
                                          .prop('checked', isManualChecked))
                                  .append($('<label></label>').prop('for', 'modeManual').text('Manuell '))
                                  .append($('<input></input>')
                                          .attr('id', 'modeAuto')
                                          .attr('type', 'checkbox')
                                          .addClass('rounded-border inputSetting')
                                          .css('margin-left', '15px')
                                          .prop('checked', isAutoChecked))
                                  .append($('<label></label>').prop('for', 'modeAuto').text('Auto'))))
                  .append($('<div></div>')
                          .attr('id', 'row-invert')
                          .append($('<span></span>').html('Invertieren'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'invertDo')
                                          .attr('type', 'checkbox')
                                          .addClass('rounded-border inputSetting')
                                          .prop('checked', valueFacts[key].settings ? valueFacts[key].settings.invert : true))
                                  .append($('<label></label>').prop('for', 'invertDo'))))

                  .append($('<div></div>')
                          .attr('id', 'row-ask')
                          .attr('title', 'Rückfrage beim manuellen schalten')
                          .append($('<span></span>').html('Rückfrage'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'askDo')
                                          .attr('type', 'checkbox')
                                          .addClass('rounded-border inputSetting')
                                          .prop('checked', valueFacts[key].settings ? valueFacts[key].settings.ask : false))
                                  .append($('<label></label>').prop('for', 'askDo'))))

                  .append($('<div></div>')
                          .attr('id', 'row-impulse')
                          .append($('<span></span>').html('Impuls (50ms)'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'impulseDo')
                                          .attr('type', 'checkbox')
                                          .addClass('rounded-border inputSetting')
                                          .prop('checked', valueFacts[key].settings ? valueFacts[key].settings.impulse : false))
                                  .append($('<label></label>').prop('for', 'impulseDo'))))
                  .append($('<div></div>')
                          .attr('id', 'row-feedback')
                          .append($('<span></span>').html('Feedback Input'))
                          .append($('<span></span>')
                                  .append($('<input></input>')
                                          .attr('id', 'feedbackIo')
                                          .attr('type', 'search')
                                          .addClass('rounded-border inputSetting')
                                          .val(valueFacts[key].settings && valueFacts[key].settings.feedbackInType && valueFacts[key].settings.feedbackInAddress?
                                               valueFacts[key].settings.feedbackInType + ':0x' + valueFacts[key].settings.feedbackInAddress.toString(16) :
                                               ''))))
                  .append($('<div></div>')
                          .attr('id', 'row-zeiten')
                          .append($('<span></span>')
                                  .append($('<button></button>').text('+').addClass('rounded-border button2')
                                          .on('click', function() { $('#doTimerListContainer').append(createTimeRow()); }))
                                  .append($('<div></div>').attr('id', 'doTimerListContainer').addClass('do-timer-list'))))
                  .append($('<div></div>')
                          .attr('id', 'row-script')
                          .addClass('textarea-row')
                          .append($('<span></span>').html('Skript'))
                          .append($('<span></span>')
                                  .append($('<div></div>').addClass('lua-cm-editor'))))
                  .append($('<div></div>')
                          .attr('id', 'luaCheckResult')
                          .css('font-size', 'large')
                          .css('margin-top', '8px')
                          .addClass('luaCheckResult'))
                 );

   let existingTimes = (valueFacts[key].settings && Array.isArray(valueFacts[key].settings.times)) ? valueFacts[key].settings.times : [];

   existingTimes.forEach(t => { $(form).find('#doTimerListContainer').append(createTimeRow(t)); });
   let doScript = valueFacts[key].settings && valueFacts[key].settings.script ? valueFacts[key].settings.script : '';
   let title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   $(form).dialog({
      modal: true,
      resizable: true,
      closeOnEscape: true,
      hide: "fade",
      width: Math.round($(window).width() * 0.8),
      height: Math.round($(window).height() * 0.6),
      title: "DO settings '" + title + "'",
      open: function() {
         calSensorType = type;
         calSensorAddress = address;

         // Titelzeile holen und Navigations-Container mit ID erstellen

         let $titlebar = $(this).dialog('widget').find('.ui-dialog-titlebar');
         let $tabNav = $('<div></div>').attr('id', 'sensor-tabs-nav').css({'float': 'right', 'margin-right': '40px', 'display': 'flex', 'gap': '5px'})
            .append($('<button>Allgemein</button>').addClass('rounded-border tool-button active-tab').on('click', function() {
               // Visuelles Umschalten der aktiven Klasse
               $('#sensor-tabs-nav button').removeClass('active-tab');
               $(this).addClass('active-tab');

               $('#row-modus, #row-invert, #row-impulse, #row-feedback, #row-ask').show();
               $('#row-zeiten, #row-script, #luaCheckResult').hide();
            }))
            .append($('<button>Zeiten</button>').addClass('rounded-border tool-button').on('click', function() {
               $('#sensor-tabs-nav button').removeClass('active-tab');
               $(this).addClass('active-tab');

               $('#row-zeiten').show();
               $('#row-modus, #row-invert, #row-impulse, #row-feedback, #row-script, #luaCheckResult, #row-ask').hide();
            }))
            .append($('<button>Skript</button>').addClass('rounded-border tool-button').on('click', function() {
               $('#sensor-tabs-nav button').removeClass('active-tab');
               $(this).addClass('active-tab');

               $('#row-script, #luaCheckResult').show();
               $('#row-modus, #row-invert, #row-impulse, #row-feedback, #row-zeiten, #row-ask').hide();
               doEditor.refresh();
            }));
         $titlebar.append($tabNav);

         // Initiale Ansicht beim Starten (Allgemein aktiv)
         $('#row-modus, #row-invert, #row-impulse, #row-feedback, #row-ask').show();
         $('#row-zeiten, #row-script, #luaCheckResult').hide();

         doEditor = CodeMirror($(form).find('.lua-cm-editor')[0], {
            value:          doScript,
            mode:           'lua',
            lineNumbers:    true,
            indentUnit:     3,
            tabSize:        3,
            indentWithTabs: false,
            lineWrapping:   true,
            autofocus:      true,
            extraKeys:      { 'Esc': () => $(form).dialog('close') },
         });
         doEditor.setSize('100%', '220px');
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Syntax prüfen': function () {
            // Beim automatischen Wechsel zum Skript auch den Button als aktiv markieren
            $('#sensor-tabs-nav button').removeClass('active-tab');
            $('#sensor-tabs-nav button').slice(2, 3).addClass('active-tab');

            $('#row-script, #luaCheckResult').show();
            $('#row-modus, #row-invert, #row-impulse, #row-feedback, #row-zeiten').hide();
            doEditor.refresh();
            $('#luaCheckResult').text('...').css('color', '');
            socket.send({ "event" : "checkluascript", "object" : { 'lua': doEditor.getValue() }});
         },
         'Speichern': function () {
            let targetMode = 0;
            if ($('#modeManual').is(':checked')) targetMode |= 0x01;
            if ($('#modeAuto').is(':checked')) targetMode |= 0x02;

            if (targetMode === 0) {
               alert('Es muss mindestens ein Modus (Manuell oder Auto) ausgewählt sein!');
               return;
            }

            let timesArray = collectTimeRows($(form));

            let splitVal = $('#feedbackIo').val().split(":");
            let fbType = splitVal ? splitVal : '';
            let addr = (splitVal && splitVal) ? parseInt(splitVal) : 0;

            socket.send({ "event" : "storesensorsetup", "object" : {
               'type': calSensorType,
               'address': parseInt(calSensorAddress),
               'settings': {
                  'outputModes': targetMode,
                  'invert': $('#invertDo').is(':checked'),
                  'ask': $('#askDo').is(':checked'),
                  'impulse': $('#impulseDo').is(':checked'),
                  'script': doEditor.getValue(),
                  'feedbackInType': fbType,
                  'feedbackInAddress': addr,
                  'times': timesArray,
                  'fct' : valueFacts[key].settings ? valueFacts[key].settings.fct : ''
               }
            }});
            $(this).dialog('close');
         }
      },
      close: function() {
         doEditor = null;
         calSensorType = '';
         calSensorAddress = -1;
         $(this).dialog('destroy').remove();
      }
   });
}

//***************************************************************************
// Time control of the actors (lights and blinds - fact.light, fact.blind)
//   switched only at the limits of the ranges (see sun.c), a limit may be empty
//***************************************************************************

function sensorActorSetup(type, address)
{
   let key = toKey(type, parseInt(address));

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined");
      return;
   }

   let settings = valueFacts[key].settings ? valueFacts[key].settings : {};
   let blind = valueFacts[key].blind == true;
   let labels = blind ? ['Zu', 'Auf'] : ['An', 'Aus'];
   let form = document.createElement("div");

   let numberRow = (id, label, value, title) => $('<div></div>')
       .append($('<span></span>').html(label))
       .append($('<span></span>')
               .append($('<input></input>')
                       .attr('id', id)
                       .attr('type', 'number').attr('min', '0').attr('max', '100').attr('step', '1')
                       .attr('title', title)
                       .addClass('rounded-border inputSetting')
                       .val(value)));

   // blinds: position per range, ranges stored before take the former position of the blind

   let rowLevels = (t) => !blind ? null : {
      'levelIn': t.levelIn != null ? t.levelIn : settings.levelIn != null ? settings.levelIn : 0,
      'levelOut': t.levelOut != null ? t.levelOut : settings.levelOut != null ? settings.levelOut : 100 };

   let dlgContent = $('<div></div>')
       .attr('id', 'actorSetupTimes')
       .addClass('settingsDialogContent')
       .append($('<div></div>')
               .append($('<span></span>').html('Zeitsteuerung aktiv'))
               .append($('<span></span>')
                       .append($('<input></input>')
                               .attr('id', 'timesEnabled')
                               .attr('type', 'checkbox')
                               .addClass('rounded-border inputSetting')
                               .prop('checked', settings.timesEnabled != null ? settings.timesEnabled : true))
                       .append($('<label></label>').prop('for', 'timesEnabled'))));

   if (!blind)
      dlgContent
         .append(numberRow('timesBri', 'Helligkeit bei \'An\' [%]', settings.bri != null && settings.bri > 0 ? settings.bri : '', 'leer = unverändert'));

   dlgContent
      .append($('<div></div>')
              .append($('<span></span>').html('Zeiten')))
      .append($('<div></div>').attr('id', 'actorTimerListContainer').addClass('do-timer-list'))
      .append($('<div></div>')
              .append($('<button></button>').text('+').attr('title', 'Zeit hinzufügen').addClass('rounded-border button2')
                      .on('click', function() { $('#actorTimerListContainer').append(createTimeRow({ 'start': '', 'end': '' }, labels, true, rowLevels({}))); })))
      .append($('<div></div>')
              .css('font-size', 'smaller').css('color', '#999').css('margin-top', '8px')
              .html('Geschaltet wird nur zu den eingestellten Zeiten, von Hand geschaltet bleibt es bis zur nächsten Zeit. ' +
                    'Eine der beiden Zeiten darf \'keine\' sein. Gültig (Tag / Monat, leer = ganzjährig): nur an diesen Tagen, ' +
                    'auch über den Jahreswechsel, das Ende über Mitternacht gehört zum Vortag.' +
                    (blind ? ' Die Position [%] gilt für \'Zu\' bzw. \'Auf\' dieser Zeile (0 = ganz zu, 100 = ganz auf).' : '')));

   // shading of the blinds (see shade.c), own tab

   let shadeContent = null;

   if (blind) {
      let shade = settings.shade || {};
      let num = (id, label, value, min, max, title) => $('<div></div>')
          .append($('<span></span>').html(label))
          .append($('<span></span>')
                  .append($('<input></input>').attr('id', id).attr('type', 'number')
                          .attr('min', min).attr('max', max).attr('step', '1').attr('title', title || '')
                          .addClass('rounded-border inputSetting').val(value)));
      let sensorSelect = (id, label, selected, units) => {
         let $sel = $('<select></select>').attr('id', id).addClass('rounded-border inputSetting')
             .append($('<option></option>').val('').text('– keiner –'));
         let opts = [];

         for (const k in valueFacts) {
            let f = valueFacts[k];
            if (f.state && units.includes(f.unit))
               opts.push({ 'key': k, 'title': (f.usrtitle ? f.usrtitle : f.title) + ' (' + k + ')' });
         }

         opts.sort((a, b) => a.title.localeCompare(b.title));

         for (const o of opts)
            $sel.append($('<option></option>').val(o.key).text(o.title));

         return $('<div></div>').append($('<span></span>').html(label)).append($('<span></span>').append($sel.val(selected || '')));
      };

      let sun = sunPositionNow();

      shadeContent = $('<div></div>')
         .attr('id', 'actorSetupShade')
         .addClass('settingsDialogContent')
         .append($('<div></div>')
                 .append($('<span></span>').html('Beschattung aktiv'))
                 .append($('<span></span>')
                         .append($('<input></input>').attr('id', 'shadeEnabled').attr('type', 'checkbox')
                                 .addClass('rounded-border inputSetting').prop('checked', shade.enabled == true))
                         .append($('<label></label>').prop('for', 'shadeEnabled'))))
         .append(num('shadeLevel', 'Position bei Beschattung [%]', shade.level != null ? shade.level : 30, 0, 100, '100 = ganz auf'))
         .append(num('shadeAzFrom', 'Sonne auf dem Fenster ab Azimut [°]', shade.azFrom != null ? shade.azFrom : 180, 0, 360, '0 = Nord, 90 = Ost, 180 = Süd, 270 = West'))
         .append(num('shadeAzTo', '... bis Azimut [°]', shade.azTo != null ? shade.azTo : 290, 0, 360))
         .append(num('shadeMinEl', 'Mindesthöhe der Sonne [°]', shade.minElevation != null ? shade.minElevation : 10, 0, 90))
         .append($('<div></div>')
                 .append($('<span></span>').html('Sonne jetzt'))
                 .append($('<span></span>').addClass('do-timer-resolved')
                         .text(sun ? 'Azimut ' + sun.azimuth.toFixed(0) + '°, Höhe ' + sun.elevation.toFixed(0) + '°' : 'unbekannt')))
         .append(sensorSelect('shadeLuxSensor', 'Helligkeits-Sensor', shade.luxSensor, ['lx', 'W', 'W/m²']))
         .append(num('shadeLuxMin', 'ab Helligkeit', shade.luxMin != null ? shade.luxMin : '', 0, 200000, 'Schwelle in der Einheit des Sensors (lx)'))
         .append(sensorSelect('shadeTempSensor', 'Außentemperatur-Sensor', shade.tempSensor, ['°C']))
         .append(num('shadeTempMin', 'ab Temperatur [°C]', shade.tempMin != null ? shade.tempMin : 22, -30, 50))
         .append(num('shadeDelayOn', 'Verzögerung Beschatten [min]', shade.delayOn != null ? shade.delayOn : 10, 0, 120, 'so lange müssen die Bedingungen erfüllt sein'))
         .append(num('shadeDelayOff', 'Verzögerung Ende [min]', shade.delayOff != null ? shade.delayOff : 20, 0, 120, 'so lange müssen die Bedingungen weg sein'))
         .append($('<div></div>')
                 .css('font-size', 'smaller').css('color', '#999').css('margin-top', '8px')
                 .html('Fährt nur nach unten auf die Beschattungsposition und danach zurück, wenn er noch dort steht. ' +
                       'Von Hand gefahren: Beschattung bis morgen aus. Die Zeitsteuerung hat Vorrang.'));
   }

   // blinds: tabs 'Zeiten' / 'Beschattung' (look of the tabs of the info dialog)

   if (shadeContent)
      $(form).append($('<div></div>').attr('id', 'actorSetupTabs')
                     .append($('<ul></ul>')
                             .append($('<li></li>').append($('<a></a>').attr('href', '#actorSetupTimes').html('Zeiten')))
                             .append($('<li></li>').append($('<a></a>').attr('href', '#actorSetupShade').html('Beschattung'))))
                     .append(dlgContent)
                     .append(shadeContent));
   else
      $(form).append(dlgContent);

   (Array.isArray(settings.times) ? settings.times : []).forEach(t => {
      $(form).find('#actorTimerListContainer').append(createTimeRow(t, labels, true, rowLevels(t)));
   });

   let title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   $(form).dialog({
      modal: true,
      resizable: true,
      closeOnEscape: true,
      hide: "fade",
      width: Math.min(Math.round($(window).width() * 0.9), 700),
      maxHeight: Math.round($(window).height() * 0.9),
      title: "Zeitsteuerung '" + title + "'",
      open: function() {
         calSensorType = type;
         calSensorAddress = address;

         if (blind)
            $('#actorSetupTabs').tabs({ active: 0 });     // always start with 'Zeiten' (else jQuery UI picks the tab matching location.hash)
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Speichern': function () {
            let newSettings = Object.assign({}, settings);   // keep other settings of the sensor

            newSettings.timesEnabled = $('#timesEnabled').is(':checked');
            newSettings.times = collectTimeRows($(form), true);

            if (blind) {
               delete newSettings.levelIn;          // the position is per range now
               delete newSettings.levelOut;

               let int = (id, def) => { let v = parseInt($('#' + id).val()); return isNaN(v) ? def : v; };

               newSettings.shade = {
                  'enabled': $('#shadeEnabled').is(':checked'),
                  'level': int('shadeLevel', 30),
                  'azFrom': int('shadeAzFrom', 180),
                  'azTo': int('shadeAzTo', 290),
                  'minElevation': int('shadeMinEl', 10),
                  'luxSensor': $('#shadeLuxSensor').val(),
                  'luxMin': int('shadeLuxMin', 0),
                  'tempSensor': $('#shadeTempSensor').val(),
                  'tempMin': int('shadeTempMin', 22),
                  'delayOn': int('shadeDelayOn', 10),
                  'delayOff': int('shadeDelayOff', 20)
               };
            }
            else
               newSettings.bri = parseInt($('#timesBri').val()) || 0;

            socket.send({ "event" : "storesensorsetup", "object" : {
               'type' : type,
               'address' : parseInt(address),
               'settings' : newSettings
            }});

            $(this).dialog('close');
         }
      },
      close: function() {
         calSensorType = '';
         calSensorAddress = -1;
         $(this).dialog('destroy').remove();
      }
   });
}

//***************************************************************************
// Light rules of switches / motion sensors (DZS, see lightrules.c)
//***************************************************************************

let ruleBlockCount = 0;

function createRuleBlock(rule, targetOptions, lastButton)
{
   let $block = $('<div></div>').addClass('rule-block rounded-border');
   let row = (label, ...content) => $('<div></div>').addClass('rule-row')
       .append($('<span></span>').addClass('rule-label').html(label))
       .append($('<span></span>').addClass('rule-value').append(...content));

   let $trigger = $('<select></select>').addClass('rounded-border rule-trigger')
       .append($('<option></option>').val('button').text('Taste'))
       .append($('<option></option>').val('motion').text('Bewegung'))
       .val(rule.trigger || 'button');
   let $button = $('<input></input>').attr('type', 'number').addClass('rounded-border rule-button')
       .attr('title', 'Tastencode, z.B. 1002 kurz, 1004 doppelt')
       .val(rule.button != null ? rule.button : (lastButton || 1002));
   let $buttonHint = $('<span></span>').addClass('do-timer-resolved')
       .text(lastButton ? '(zuletzt: ' + lastButton + ')' : '');

   let $action = $('<select></select>').addClass('rounded-border rule-action')
       .append($('<option></option>').val('toggle').text('Umschalten'))
       .append($('<option></option>').val('on').text('An'))
       .append($('<option></option>').val('off').text('Aus'))
       .append($('<option></option>').val('follow').text('Folgen (an bei Bewegung, aus ohne)'))
       .append($('<option></option>').val('dim').text('Dimmen (Taste halten)'))
       .val(rule.action || 'toggle');
   let $stopButton = $('<input></input>').attr('type', 'number').addClass('rounded-border rule-stopbutton')
       .attr('title', 'Tastencode, der das Dimmen beendet (Loslassen), z.B. 1003')
       .val(rule.stopButton != null ? rule.stopButton : 1003);

   let $targets = $('<select></select>').attr('multiple', true).attr('size', 8).addClass('rounded-border rule-targets');

   for (const opt of targetOptions)
      $targets.append($('<option></option>').val(opt.key).text(opt.title)
                      .prop('selected', Array.isArray(rule.targets) && rule.targets.includes(opt.key)));

   let num = (cls, value, title) => $('<input></input>').attr('type', 'number').attr('min', '0')
       .attr('title', title).addClass('rounded-border rule-number ' + cls).val(value ? value : '');

   let cond = rule.condition || {};
   // the checkbox is drawn by its label (checkbox.css), needs a unique id

   let condId = 'ruleCondOn' + (++ruleBlockCount);
   let $condOn = $('<input></input>').attr('type', 'checkbox').attr('id', condId).addClass('rule-cond-on').prop('checked', rule.condition != null);
   let $condLabel = $('<label></label>').prop('for', condId);
   let $condSides = $('<div></div>').addClass('do-timer-sides rule-cond')
       .append(createTimeSide('Von', 'timer-start', cond.start || 'dusk', cond.startOffset))
       .append(createTimeSide('Bis', 'timer-end', cond.end || 'sunrise', cond.endOffset));

   let enId = 'ruleEnabled' + (++ruleBlockCount);
   let $enabled = $('<input></input>').attr('type', 'checkbox').attr('id', enId).addClass('rule-enabled')
       .prop('checked', rule.enabled !== false);
   let $enLabel = $('<label></label>').prop('for', enId);

   let update = () => {
      $block.toggleClass('rule-off', !$enabled.is(':checked'));
      let button = $trigger.val() == 'button';
      let dim = $action.val() == 'dim';
      $button.toggle(button);
      $buttonHint.toggle(button);
      $condSides.toggle($condOn.is(':checked'));
      $block.find('.rule-for-dim').toggle(dim);
      $block.find('.rule-not-dim').toggle(!dim);
      $block.find('.rule-transition').attr('title', dim ? 'Dauer über den ganzen Bereich, leer = 4 s' : 'leer = Standard');
   };

   $trigger.on('change', update);
   $action.on('change', update);
   $condOn.on('change', update);
   $enabled.on('change', update);

   $block
      .append(row('Aktiv', $enabled, $enLabel).addClass('rule-enabled-row'))
      .append(row('Auslöser', $trigger, $button, $buttonHint))
      .append(row('Aktion', $action))
      .append(row('Stopp bei Taste', $stopButton).addClass('rule-for-dim'))
      .append(row('Ziele', $targets))
      .append(row('Helligkeit [%]', num('rule-bri', rule.bri, 'leer = unverändert')).addClass('rule-not-dim'))
      .append(row('Übergang [s]', num('rule-transition', rule.transition, 'leer = Standard')))
      .append(row('Aus nach [s]', num('rule-offafter', rule.offAfter, 'leer = kein Timer; jede weitere Bewegung / Tastendruck startet ihn neu; bei Bewegung zählt er ab dem Ende der Bewegung (Folgen ohne Angabe: 30 s)')).addClass('rule-not-dim'))
      .append(row('Nur im Zeitfenster', $condOn, $condLabel, $condSides).addClass('rule-not-dim'))
      .append(row('Nur an den Tagen', $('<div></div>').addClass('do-timer-sides').append(createDateSide(rule))).addClass('rule-not-dim'))
      .append($('<div></div>').addClass('rule-for-dim do-timer-resolved')
              .text('Halten dimmt, Loslassen stoppt: aus -> an und heller, sonst ab 50 % dunkler, darunter heller; ' +
                    'erneut halten innerhalb von 5 s dimmt in die andere Richtung'))
      .append($('<div></div>').css('text-align', 'right')
              .append($('<button></button>').text('Regel löschen').addClass('rounded-border do-timer-delete')
                      .on('click', () => $block.remove())));

   update();
   return $block;
}

function collectRuleBlocks($container)
{
   let rules = [];

   $container.find('.rule-block').each(function() {
      let $b = $(this);
      let rule = {
         'trigger': $b.find('.rule-trigger').val(),
         'action': $b.find('.rule-action').val(),
         'targets': $b.find('.rule-targets').val() || []
      };

      if (!$b.find('.rule-enabled').is(':checked'))
         rule.enabled = false;

      if (rule.trigger == 'button')
         rule.button = parseInt($b.find('.rule-button').val()) || 0;

      if (rule.action == 'dim')
         rule.stopButton = parseInt($b.find('.rule-stopbutton').val()) || 1003;

      for (const [cls, name] of [['rule-bri', 'bri'], ['rule-transition', 'transition'], ['rule-offafter', 'offAfter']]) {
         if (rule.action == 'dim' && name != 'transition')      // hidden for dim
            continue;
         let v = parseInt($b.find('.' + cls).val());
         if (v > 0)
            rule[name] = v;
      }

      if (rule.action != 'dim' && $b.find('.rule-cond-on').is(':checked')) {
         let side = (cls) => {
            let ref = $b.find('.' + cls + '-ref').val();
            return ref != 'time' ? ref : $b.find('input.' + cls).val();
         };
         rule.condition = { 'start': side('timer-start'), 'startOffset': parseInt($b.find('.timer-start-offset').val()) || 0,
                            'end': side('timer-end'), 'endOffset': parseInt($b.find('.timer-end-offset').val()) || 0 };
      }

      if (rule.action != 'dim') {
         let dateFrom = dateSideValue($b, 'timer-date-from');
         let dateTo = dateSideValue($b, 'timer-date-to');

         if (dateFrom && dateTo) {         // both or none
            rule.dateFrom = dateFrom;
            rule.dateTo = dateTo;
         }
      }

      if (rule.targets.length)
         rules.push(rule);
   });

   return rules;
}

function sensorRulesSetup(type, address)
{
   let key = toKey(type, parseInt(address));

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined");
      return;
   }

   let settings = valueFacts[key].settings ? valueFacts[key].settings : {};
   let sensor = allSensors[key];
   let lastButton = sensor && sensor.value > 1000 ? sensor.value : null;
   let form = document.createElement("div");

   // targets: active lights, light groups, outputs and scenes

   let targetOptions = [];

   for (const k in valueFacts) {
      let f = valueFacts[k];

      if (!f.state || !(f.light || f.type.startsWith('MCPO') || f.type == 'SCN' || f.type == 'HASP' ||
                        (f.type == 'GPIO' && f.settings && f.settings.fct == 'out')))
         continue;

      targetOptions.push({ 'key': k, 'title': (f.usrtitle ? f.usrtitle : f.title) + ' (' + k + ')' });
   }

   targetOptions.sort((a, b) => a.title.localeCompare(b.title));

   let $list = $('<div></div>').attr('id', 'ruleListContainer');

   (Array.isArray(settings.rules) ? settings.rules : []).forEach(r => $list.append(createRuleBlock(r, targetOptions, lastButton)));

   $(form)
      .append($('<div></div>')
              .append($('<button></button>').text('+ Regel').addClass('rounded-border button2')
                      .on('click', () => $list.append(createRuleBlock({}, targetOptions, lastButton)))))
      .append($list)
      .append($('<div></div>')
              .css('font-size', 'smaller').css('color', '#999').css('margin-top', '8px')
              .html('Jeder Tastendruck und jede Bewegung löst aus. \'Umschalten\': ist eines der Ziele an, gehen alle aus, sonst alle an. ' +
                    'Der Aus-Timer schaltet nur aus, was die Regel selbst eingeschaltet hat. ' +
                    'Das Zeitfenster gilt nur für das Einschalten. ' +
                    'Szenen: \'An\' startet, \'Aus\' bricht ab, \'Umschalten\' bricht eine laufende ab, sonst startet sie; ' +
                    'Dimmen wirkt nicht auf Szenen, ein Aus-Timer bricht eine noch laufende Szene ab.'));

   let title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   $(form).dialog({
      modal: true,
      resizable: true,
      closeOnEscape: true,
      hide: "fade",
      width: Math.min(Math.round($(window).width() * 0.95), 800),
      maxHeight: Math.round($(window).height() * 0.9),
      title: "Regeln '" + title + "'",
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Speichern': function () {
            let newSettings = Object.assign({}, settings);   // keep other settings of the sensor
            newSettings.rules = collectRuleBlocks($list);

            socket.send({ "event" : "storesensorsetup", "object" : {
               'type' : type,
               'address' : parseInt(address),
               'settings' : newSettings
            }});

            $(this).dialog('close');
         }
      },
      close: function() {
         $(this).dialog('destroy').remove();
      }
   });
}

function sensorDiSetup(type, address)
{
   console.log("sensorSetup ", type, address);

   calSensorType = type;
   calSensorAddress = address;

   let key = toKey(calSensorType, parseInt(calSensorAddress));
   let form = document.createElement("div");

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined");
      return;
   }

   let dlgContent = $('<div></div>')
       .addClass('settingsDialogContent')
       .append($('<div></div>')
               .append($('<span></span>')
                       .html('Invertieren'))
               .append($('<span></span>')
                       .append($('<input></input>')
                               .attr('id', 'invertDi')
                               .attr('type', 'checkbox')
                               .addClass('rounded-border inputSetting')
                               .prop('checked', valueFacts[key].settings ? valueFacts[key].settings.invert : true))
                       .append($('<label></label>')
                               .prop('for', 'invertDi'))))
       .append($('<div></div>')
               .append($('<span></span>')
                       .html('Pull Up/Down'))
               .append($('<span></span>')
                       .append($('<select></select>')
                               .attr('id', 'pullDi')
                               .addClass('rounded-border inputSetting'))));

   $(form).append(dlgContent);

   var title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   $(form).dialog({
      modal: true,
      resizable: false,
      closeOnEscape: true,
      hide: "fade",
      width: "500px",
      title: "DI settings '" + title + '"',
      open: function() {
         calSensorType = type;
         calSensorAddress = address;
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Speichern': function () {
            socket.send({ "event" : "storesensorsetup", "object" : {
               'type' : calSensorType,
               'address' : parseInt(calSensorAddress),
               'settings' : {
                  'invert' : $('#invertDi').is(':checked'),
                  'pull' : parseInt($('#pullDi').val()),
                  'fct' : valueFacts[key].settings ? valueFacts[key].settings.fct : ''
               }
            }});

            $(this).dialog('close');
         }
      },
      open: function(){
         let pull = valueFacts[key].settings ? valueFacts[key].settings.pull : 0;
         $('#pullDi')
            .append($('<option></option>')
                    .val(0)
                    .attr('selected', pull == 0)
                    .html('None'))
            .append($('<option></option>')
                    .val(1)
                    .attr('selected', pull == 1)
                    .html('Up'))
            .append($('<option></option>')
                    .val(2)
                    .attr('selected', pull == 2)
                    .html('Down'));
      },
      close: function() {
         calSensorType = '';
         calSensorAddress = -1;
         $(this).dialog('destroy').remove();
      }
   });
}

function sensorScClone(type, address)
{
   socket.send({ "event" : "storesensorsetup", "object" : {
      'type' : type,
      'address' : parseInt(address),
      'action' : 'clone'
   }});
}

async function sensorScSetup(type, address)
{
   if (!await loadCodeMirror())
      return;

   defineHtmlWidgetModes();     // the 'jsonsimple' mode

   calSensorType = type;
   calSensorAddress = parseInt(address);

   var key = toKey(calSensorType, calSensorAddress);
   var form = document.createElement("div");

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined, seems not activated");
      return;
   }

   let settings = '';
   let note = '';

   if (isEmpty(valueFacts[key].settings) && valueFacts[key].parameter && valueFacts[key].parameter.options)
      settings = valueFacts[key].parameter.options.example;
   else
      settings = valueFacts[key].settings;

   if (valueFacts[key].parameter && valueFacts[key].parameter.options)
      note = valueFacts[key].parameter.options.note;

   // help: one argument per line 'key: description (optional, default: x)',
   //   shown as table, lines without key span both columns

   const help = $('<div></div>').addClass('scriptHelp');

   for (const line of (note || '').split('\n')) {
      if (line.trim() == '')
         continue;

      const m = line.match(/^\s*([\w.-]+)\s*:\s*(.*)$/);

      if (!m) {
         help.append($('<div></div>').addClass('scriptHelpText').text(line));
         continue;
      }

      const opt = m[2].match(/^(.*?)\s*\((optional[^)]*)\)\s*$/);
      const desc = $('<div></div>').text(opt ? opt[1] : m[2]);

      if (opt)
         desc.append($('<span></span>').addClass('scriptHelpOptional').text(opt[2]));

      help.append($('<div></div>').addClass('scriptHelpKey').text(m[1]))
         .append(desc);
   }

   const content = $('<div></div>').addClass('settingsDialogContent');

   if (help.children().length)
      content.append($('<div></div>').addClass('scriptHelpTitle').text('Help'))
         .append(help);

   $(form).append(content
                  .append($('<div></div>')
                          .addClass('textarea-row')
                          .append($('<span></span>')
                                  .html('Argumente (JSON)'))
                          .append($('<span></span>')
                                  .append($('<div></div>')
                                          .addClass('lua-cm-editor'))))
                  .append($('<div></div>')
                          .attr('id', 'scArgsResult')
                          .css('margin-top', '8px')
                          .addClass('luaCheckResult'))
                 );

   let argsEditor = null;

   var title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   $(form).dialog({
      modal: true,
      resizable: true,
      closeOnEscape: true,
      hide: "fade",
      width: Math.round($(window).width() * 0.8),
      height: Math.round($(window).height() * 0.5),
      title: "Skript Argumente für '" + title + "'",
      open: function() {
         calSensorType = type;
         calSensorAddress = parseInt(address);
         argsEditor = CodeMirror($(form).find('.lua-cm-editor')[0], {
            value:          JSON.stringify(settings, undefined, 3) || '',
            mode:           'jsonsimple',
            lineNumbers:    true,
            indentUnit:     3,
            tabSize:        3,
            indentWithTabs: false,
            lineWrapping:   false,
            autofocus:      true,
            extraKeys:      { 'Esc': () => $(form).dialog('close') },
         });
         argsEditor.setSize('100%', '100%');
         setTimeout(() => argsEditor.refresh(), 50);
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Speichern': function () {
            let args;

            try {
               args = JSON.parse(argsEditor.getValue());
            }
            catch (e) {
               $('#scArgsResult').text('Ungültiges JSON: ' + e.message).css('color', 'red');
               return;
            }

            socket.send({ "event" : "storesensorsetup", "object" : {
               'type':     calSensorType,
               'address':  calSensorAddress,
               'settings': args
            }});

            $(this).dialog('close');
         }
      },
      close: function() {
         argsEditor = null;
         calSensorType = '';
         calSensorAddress = -1;
         $(this).dialog('destroy').remove();
      }
   });
}

async function sensorCvSetup(type, address)
{
   if (!await loadCodeMirror())
      return;

   calSensorType = type;
   calSensorAddress = parseInt(address);

   var key = toKey(calSensorType, calSensorAddress);
   var form = document.createElement("div");

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined");
      return;
   }

   var luaCode = (valueFacts[key].settings && valueFacts[key].settings.lua) ? valueFacts[key].settings.lua : '';

   $(form).append($('<div></div>')
                  .addClass('settingsDialogContent')
                  .append($('<div></div>')
                          .addClass('textarea-row')
                          .append($('<span></span>')
                                  .html('Skript'))
                          .append($('<span></span>')
                                  .append($('<div></div>')
                                          .addClass('lua-cm-editor'))))
                  .append($('<div></div>')
                          .attr('id', 'luaCheckResult')
                          .css('font-size', 'large')
                          .css('margin-top', '8px')
                          .addClass('luaCheckResult'))
                 );

   var title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   $(form).dialog({
      modal: true,
      resizable: true,
      closeOnEscape: true,
      hide: "fade",
      width: Math.round($(window).width() * 0.8),
      height: Math.round($(window).height() * 0.5),
      title: "LUA Skript für '" + title + "'",
      open: function() {
         calSensorType = type;
         calSensorAddress = parseInt(address);
         cvEditor = CodeMirror($(form).find('.lua-cm-editor')[0], {
            value:         luaCode,
            mode:          'lua',
            lineNumbers:   true,
            indentUnit:    3,
            tabSize:       3,
            indentWithTabs: false,
            lineWrapping:  false,
            autofocus:     true,
            extraKeys:     { 'Esc': () => $(form).dialog('close') },
         });
         cvEditor.setSize('100%', '100%');
         setTimeout(() => cvEditor.refresh(), 50);
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'Syntax prüfen': function () {
            $('#luaCheckResult').text('...').css('color', '');
            socket.send({ "event" : "checkluascript", "object" : {
               'lua': cvEditor.getValue()
            }});
         },
         'Speichern': function () {
            socket.send({ "event" : "storesensorsetup", "object" : {
               'type':    calSensorType,
               'address': calSensorAddress,
               'settings': {
                  'lua': cvEditor.getValue()
               }
            }});
            $(this).dialog('close');
         }
      },
      close: function() {
         cvEditor = null;
         calSensorType = '';
         calSensorAddress = -1;
         $(this).dialog('destroy').remove();
      }
   });
}

//***************************************************************************
// Scene Setup (sensor type 'SCN', the steps are performed by the daemon, scenes.c)
//   settings: { "steps": [ { "do": "set|wait|waitfor|stop|goto|scene|shell", ..., "if": { key, op, value } } ],
//               "state": { key, op, value } }     optional, the state of the scene (symbol) follows the condition
//***************************************************************************

const scnStepTypes = { 'set': 'Setzen', 'wait': 'Warten', 'waitfor': 'Warten bis', 'stop': 'Beenden', 'goto': 'Springe zu', 'scene': 'Szene', 'shell': 'Befehl' };
const scnOps = ['==', '!=', '<', '>', '<=', '>='];

function scnSelect(options, selected, onChange)
{
   let sel = $('<select></select>').addClass('rounded-border inputSetting scnInput');

   for (const [value, label] of options)
      sel.append($('<option></option>').attr('value', value).text(label));

   sel.val(selected);
   sel.on('change', function() { onChange($(this).val()); });

   return sel;
}

function scnSensorSelect(selected, onChange, exclude)
{
   let keys = Object.keys(valueFacts).filter(k => k != exclude).sort(function(a, b) {
      if (valueFacts[a].type != valueFacts[b].type)
         return valueFacts[a].type.localeCompare(valueFacts[b].type);
      return scnTitle(a).localeCompare(scnTitle(b));
   });

   let options = [['', '- Sensor -']];

   for (const k of keys)
      options.push([k, k + '  ' + scnTitle(k)]);

   if (selected && !valueFacts[selected])
      options.push([selected, selected + ' (unbekannt)']);

   return scnSelect(options, selected || '', onChange);
}

function scnTitle(key)
{
   let f = valueFacts[key];
   return f ? (f.usrtitle ? f.usrtitle : f.title) : '';
}

// value of a step / condition: toggle (set only), on, off or a value (number, text; a choice if the sensor has choices)

function scnValueEditor(obj, field, key, allowToggle, render = scnRender)
{
   let fact = valueFacts[key];
   let choices = fact && fact.choices ? fact.choices.split(',').map(s => s.trim()).filter(s => s != '') : [];
   let v = obj[field];
   let mode = 'value';

   if (v === undefined || v === 'toggle')
      mode = allowToggle ? 'toggle' : 'on';
   else if (v === true || (v === 'on' && !choices.length))
      mode = 'on';
   else if (v === false || (v === 'off' && !choices.length))
      mode = 'off';

   let span = $('<span></span>').addClass('scnValue');
   let modes = allowToggle ? [['toggle', 'umschalten']] : [];
   modes.push(['on', 'an'], ['off', 'aus'], ['value', 'Wert']);

   span.append(scnSelect(modes, mode, function(m) {
      if (m == 'toggle')
         delete obj[field];
      else if (m == 'on')
         obj[field] = true;
      else if (m == 'off')
         obj[field] = false;
      else
         obj[field] = choices.length ? choices[0] : '';
      render();
   }));

   if (mode == 'value') {
      if (choices.length) {
         let cur = String(v);
         let options = choices.map(c => [c, c]);
         if (!choices.includes(cur)) {
            obj[field] = choices[0];
            cur = choices[0];
         }
         span.append(scnSelect(options, cur, function(val) { obj[field] = val; }));
      }
      else {
         span.append($('<input>').attr('type', 'text').addClass('rounded-border inputSetting scnInput scnShort')
                     .attr('placeholder', 'Zahl / Text')
                     .val(v === undefined ? '' : v)
                     .on('input', function() {
                        let s = $(this).val().trim();
                        obj[field] = /^-?\d+(\.\d+)?$/.test(s) ? Number(s) : s;
                     }));
      }
   }

   return span;
}

// condition: sensor, operator, value

function scnCondEditor(cond, self, render = scnRender)
{
   let span = $('<span></span>').addClass('scnCond');

   span.append(scnSensorSelect(cond.key, function(k) { cond.key = k; render(); }, self));
   span.append(scnSelect(scnOps.map(o => [o, o]), cond.op || '==', function(o) { cond.op = o; }));
   span.append(scnValueEditor(cond, 'value', cond.key, false, render));

   return span;
}

var scnModel = [];          // the steps in the dialog
var scnState = null;        // condition for the state of the scene (symbol on / off), null = state while running
var scnSelf = '';           // key of the scene
var scnJsonMode = false;

function scnNewStep(type, old)
{
   let step = { 'do': type };

   if (type == 'wait')
      step.sec = 1;
   else if (type == 'waitfor')
      Object.assign(step, { 'key': '', 'op': '==', 'value': true, 'timeout': 30 });
   else if (type == 'scene')
      Object.assign(step, { 'id': '', 'mode': 'start' });
   else if (type == 'set')
      step.key = '';
   else if (type == 'shell')
      step.cmd = '';
   else if (type == 'goto')
      step.step = '';

   if (old && old.if)
      step.if = old.if;
   if (old && old.title)
      step.title = old.title;

   return step;
}

// switch in the style of homectld (checkbox.css: the checkbox is drawn by its label, needs a unique id)

function scnSwitch(id, checked, text, onChange)
{
   return $('<span></span>').addClass('scnCheck')
      .append($('<input>').attr('type', 'checkbox').attr('id', id).prop('checked', checked)
              .on('change', function() { onChange(this.checked); }))
      .append($('<label></label>').attr('for', id).text(text));
}

function scnIconButton(icon, title, action, disabled)
{
   return $('<button></button>')
      .attr('type', 'button')
      .attr('title', title)
      .attr('disabled', disabled ? true : false)
      .addClass('scnButton rounded-border')
      .append($('<span></span>').addClass('mdi ' + icon))
      .on('click', action);
}

function scnRenderState()
{
   let div = $('#scnStateCond').empty();

   div.append(scnSwitch('scnStateOn', !!scnState, 'Zustand (Symbol an) wenn', function(on) {
      scnState = on ? { 'key': '', 'op': '==', 'value': true } : null;
      scnRenderState();
   }));

   if (scnState)
      div.append(scnCondEditor(scnState, scnSelf, scnRenderState));
   else
      div.append($('<span></span>').addClass('scnNote').text('sonst: an solange die Szene läuft'));
}

function scnRender()
{
   scnRenderState();

   let list = $('#scnSteps').empty();

   if (!scnModel.length)
      list.append($('<div></div>').addClass('scnEmpty').text('Keine Schritte, mit "+" hinzufügen'));

   scnModel.forEach(function(step, i) {
      let row = $('<div></div>').addClass('scnStep rounded-border');
      let main = $('<div></div>').addClass('scnMain');

      main.append(scnSelect(Object.entries(scnStepTypes), step.do, function(t) {
         scnModel[i] = scnNewStep(t, step);
         scnRender();
      }));

      if (step.do == 'set') {
         if (step.action == 'color' || step.action == 'ct') {
            main.append(scnSensorSelect(step.key, function(k) { step.key = k; scnRender(); }, scnSelf));
            main.append($('<span></span>').addClass('scnNote').text(step.action == 'color' ? 'Farbe (JSON)' : 'Farbtemperatur (JSON)'));
         }
         else {
            main.append(scnSensorSelect(step.key, function(k) { step.key = k; scnRender(); }, scnSelf));
            main.append(scnValueEditor(step, 'value', step.key, true));
         }
      }
      else if (step.do == 'wait') {
         main.append($('<input>').attr('type', 'number').attr('min', 0).attr('step', 0.5)
                     .addClass('rounded-border inputSetting scnInput scnShort')
                     .val(step.sec)
                     .on('input', function() { step.sec = parseFloat($(this).val()) || 0; }));
         main.append($('<span></span>').addClass('scnNote').text('Sekunden'));
      }
      else if (step.do == 'waitfor') {
         main.append(scnCondEditor(step, scnSelf));
         main.append($('<span></span>').addClass('scnNote').text('max.'));
         main.append($('<input>').attr('type', 'number').attr('min', 1)
                     .addClass('rounded-border inputSetting scnInput scnShort')
                     .val(step.timeout !== undefined ? step.timeout : 30)
                     .on('input', function() { step.timeout = parseFloat($(this).val()) || 30; }));
         main.append($('<span></span>').addClass('scnNote').text('s,'));
         main.append(scnSwitch('scnContinue_' + i, step.continue === true, 'bei Timeout weitermachen',
                               function(on) { step.continue = on; }));
      }
      else if (step.do == 'goto') {
         main.append($('<span></span>').addClass('scnNote').text('Schritt'));
         main.append($('<input>').attr('type', 'number').attr('min', i + 2).attr('max', scnModel.length).attr('step', 1)
                     .attr('title', 'Nummer des Schritts, mit dem es weitergeht (nur ein späterer Schritt) - meist mit "nur wenn". Beim Verschieben von Schritten anpassen!')
                     .addClass('rounded-border inputSetting scnInput scnShort')
                     .val(step.step)
                     .on('input', function() { let n = parseInt($(this).val()); step.step = isNaN(n) ? '' : n; }));
      }
      else if (step.do == 'shell') {
         main.append($('<input>').attr('type', 'text').attr('placeholder', '/usr/sbin/etherwake -i eno1 00:11:22:33:44:55 (Programm nur aus der Whitelist)')
                     .attr('spellcheck', false)
                     .addClass('rounded-border inputSetting scnInput scnCmd')
                     .val(step.cmd || '')
                     .on('input', function() { step.cmd = $(this).val(); }));
      }
      else if (step.do == 'scene') {
         let options = [['', '- Szene -']];
         for (const k of Object.keys(valueFacts))
            if (valueFacts[k].type == 'SCN' && k != scnSelf)
               options.push([String(valueFacts[k].address), k + '  ' + scnTitle(k)]);
         main.append(scnSelect(options, String(step.id), function(v) { step.id = v == '' ? '' : parseInt(v); }));
         main.append(scnSelect([['start', 'starten'], ['stop', 'abbrechen']], step.mode || 'start', function(m) { step.mode = m; }));
      }

      main.append($('<span></span>').addClass('scnSpacer'));
      main.append(scnIconButton('mdi-arrow-up', 'nach oben', function() {
         scnModel.splice(i - 1, 0, scnModel.splice(i, 1)[0]); scnRender();
      }, i == 0));
      main.append(scnIconButton('mdi-arrow-down', 'nach unten', function() {
         scnModel.splice(i + 1, 0, scnModel.splice(i, 1)[0]); scnRender();
      }, i == scnModel.length - 1));
      main.append(scnIconButton('mdi-trash-can-outline', 'Schritt löschen', function() {
         scnModel.splice(i, 1); scnRender();
      }));

      // line 1: number and name of the step (shown in the state text of the scene)

      row.append($('<div></div>').addClass('scnHead')
                 .append($('<span></span>').addClass('scnNo').text(i + 1))
                 .append($('<span></span>').addClass('scnNote').text('Bezeichnung:'))
                 .append($('<input>').attr('type', 'text').attr('placeholder', 'z.B. Fernseher einschalten')
                         .attr('title', 'Name des Schritts, erscheint im Status der Szene (statt "setze <Sensor>")')
                         .attr('spellcheck', false)
                         .addClass('rounded-border inputSetting scnInput scnTitle')
                         .val(step.title || '')
                         .on('input', function() {
                            let t = $(this).val();
                            if (t == '') delete step.title; else step.title = t;
                         })));

      row.append(main);

      // condition and title

      let opt = $('<div></div>').addClass('scnOptions');

      opt.append(scnSwitch('scnIf_' + i, !!step.if, 'nur wenn', function(on) {
         if (on)
            step.if = { 'key': '', 'op': '==', 'value': true };
         else
            delete step.if;
         scnRender();
      }));

      if (step.if)
         opt.append(scnCondEditor(step.if, scnSelf));

      row.append(opt);
      list.append(row);
   });

   // add a step below the last one

   list.append($('<button></button>')
               .attr('type', 'button')
               .addClass('buttonOptions rounded-border scnAdd')
               .text('+')
               .attr('title', 'Schritt hinzufügen')
               .on('click', function() {
                  scnModel.push(scnNewStep('set'));
                  scnRender();
                  let box = $('#scnSteps').closest('.scnDialog');
                  box.scrollTop(box[0].scrollHeight);
               }));

   scnUpdate();
}

// progress and result of a run (test) in the dialog: the daemon sends { step, result, warnings } with the sensor
//   running -> the current step, error / timeout -> the failed step with the message,
//   warnings -> steps which failed but went on ('weitermachen')

var scnSince = 0;           // 'last' of the sensor at the opening, older results are not shown

function scnUpdate()
{
   if (scnSelf == '' || !$('#scnSteps').length)
      return;

   let sensor = allSensors[scnSelf];
   let rows = $('#scnSteps .scnStep');
   let status = $('#scnStatus');

   rows.removeClass('scnRunning scnFailed scnWarn').find('.scnMessage').remove();

   if (!sensor || !sensor.scene || !(sensor.last > scnSince)) {
      status.text('').attr('class', 'scnStatus');
      return;
   }

   let info = sensor.scene;
   let text = info.message != null ? info.message : (sensor.text || '');   // long text, the widget gets a short one

   function mark(n, cls, message) {
      let row = rows.eq(n - 1);

      if (!row.length)
         return;

      row.addClass(cls);

      if (message)
         row.append($('<div></div>').addClass('scnMessage ' + cls + 'Text')
                    .append($('<span></span>').addClass('mdi ' + (cls == 'scnFailed' ? 'mdi-alert-circle-outline' : 'mdi-alert-outline')))
                    .append($('<span></span>').text(message)));
   }

   status.text(text).attr('class', 'scnStatus scnResult-' + info.result);

   for (const w of (info.warnings || []))
      mark(w.step, 'scnWarn', 'Schritt fehlgeschlagen, weiter: ' + w.message);

   if (info.result == 'running')
      mark(info.step, 'scnRunning', '');
   else if (info.result == 'error' || info.result == 'timeout')
      mark(info.step, 'scnFailed', text);
}

// the steps for the daemon, null on an error (reported)

function scnCollect()
{
   for (let i = 0; i < scnModel.length; i++) {
      let s = scnModel[i];
      let err = '';

      if ((s.do == 'set' || s.do == 'waitfor') && !s.key)
         err = 'kein Sensor gewählt';
      else if (s.do == 'waitfor' && s.value === undefined)
         err = 'kein Wert';
      else if (s.do == 'wait' && !(s.sec > 0))
         err = 'Pause muss größer 0 sein';
      else if (s.do == 'shell' && !(s.cmd || '').trim())
         err = 'kein Befehl';
      else if (s.do == 'scene' && s.id === '')
         err = 'keine Szene gewählt';
      else if (s.do == 'goto' && !(s.step > i + 1 && s.step <= scnModel.length))
         err = 'Sprungziel muss ein späterer Schritt sein (' + (i + 2) + ' bis ' + scnModel.length + ')';
      else if (s.if && !s.if.key)
         err = 'Bedingung ohne Sensor';

      if (err) {
         showInfoDialog({ 'status': -1, 'message': 'Schritt ' + (i + 1) + ': ' + err });
         return null;
      }
   }

   return scnModel;
}

function sensorScnSetup(type, address)
{
   calSensorType = type;
   calSensorAddress = parseInt(address);

   var key = toKey(calSensorType, calSensorAddress);
   var form = document.createElement("div");

   if (valueFacts[key] == null) {
      console.log("Sensor ", key, "undefined");
      return;
   }

   scnSelf = key;
   scnJsonMode = false;
   scnSince = (allSensors[key] && allSensors[key].last) || 0;
   scnModel = JSON.parse(JSON.stringify((valueFacts[key].settings && valueFacts[key].settings.steps) || []));
   scnState = valueFacts[key].settings && valueFacts[key].settings.state ? JSON.parse(JSON.stringify(valueFacts[key].settings.state)) : null;

   $(form).append($('<div></div>')
                  .addClass('scnDialog')
                  .append($('<div></div>').attr('id', 'scnStatus').addClass('scnStatus'))
                  .append($('<div></div>').attr('id', 'scnStateCond').addClass('scnOptions scnStateCond rounded-border'))
                  .append($('<div></div>').attr('id', 'scnSteps'))
                  .append($('<textarea></textarea>').attr('id', 'scnJson').addClass('rounded-border inputSetting hidden')
                          .attr('spellcheck', false))
                  .append($('<div></div>').addClass('scnHelp')
                          .text('Ein Klick auf das Symbol startet die Szene, ein Klick auf eine laufende Szene bricht sie ab. ' +
                                '"Warten bis" prüft den Sensor laufend bis die Bedingung stimmt. ' +
                                'Mit "Zustand" folgt das Symbol (an / aus) der Bedingung, z.B. Fernseher an.')));

   var title = valueFacts[key].usrtitle != '' ? valueFacts[key].usrtitle : valueFacts[key].title;

   function store(thenStart) {
      if (scnJsonMode && !scnFromJson())
         return false;

      let steps = scnCollect();

      if (steps == null)
         return false;

      if (scnState && !scnState.key) {
         showInfoDialog({ 'status': -1, 'message': 'Zustand: kein Sensor gewählt' });
         return false;
      }

      let settings = { 'steps': steps };

      if (scnState)
         settings.state = scnState;

      socket.send({ "event" : "storesensorsetup", "object" : {
         'type':    calSensorType,
         'address': calSensorAddress,
         'settings': settings
      }});

      if (thenStart)
         socket.send({ "event": "toggleio", "object": { 'action': 'toggle', 'address': calSensorAddress, 'type': calSensorType } });

      return true;
   }

   $(form).dialog({
      modal: true,
      resizable: true,
      closeOnEscape: true,
      hide: "fade",
      width: Math.round($(window).width() * 0.9),
      height: Math.round($(window).height() * 0.8),
      title: "Szene '" + title + "'",
      open: function() {
         scnRender();
      },
      buttons: {
         'Abbrechen': function () {
            $(this).dialog('close');
         },
         'JSON': function () {
            if (scnJsonMode) {
               if (!scnFromJson())
                  return;
               scnJsonMode = false;
               $('#scnJson').addClass('hidden');
               $('#scnSteps').removeClass('hidden');
               scnRender();
            }
            else {
               scnJsonMode = true;
               $('#scnJson').val(JSON.stringify(scnModel, undefined, 2)).removeClass('hidden');
               $('#scnSteps').addClass('hidden');
            }
         },
         'Speichern und Testen': function () {
            store(true);          // the dialog stays open
         },
         'Speichern': function () {
            if (store(false))
               $(this).dialog('close');
         }
      },
      close: function() {
         scnModel = [];
         scnState = null;
         scnSelf = '';
         scnJsonMode = false;
         calSensorType = '';
         calSensorAddress = -1;
         $(this).dialog('destroy').remove();
      }
   });
}

function scnFromJson()
{
   try {
      let steps = JSON.parse($('#scnJson').val());

      if (!Array.isArray(steps))
         throw new Error('Die Schritte müssen eine Liste [ ... ] sein');

      scnModel = steps;
      return true;
   }
   catch (e) {
      showInfoDialog({ 'status': -1, 'message': 'Ungültiges JSON: ' + e.message });
      return false;
   }
}

function showLuaCheckResult(obj)
{
   let div = $('#luaCheckResult');
   if (!div.length) return;

   if (cvEditor)
      cvEditor.eachLine(line => cvEditor.removeLineClass(line, 'background', 'lua-error-line'));

   if (obj.status === 0) {
      div.text('OK').css('color', 'green');
   } else {
      let msg = obj.message || 'Fehler';
      let m = msg.match(/:(\d+): (.+)/);
      if (m) {
         let line = parseInt(m[1]) - 1;
         msg = 'Zeile ' + line + ': ' + m[2];
         if (cvEditor) cvEditor.addLineClass(line, 'background', 'lua-error-line');
      }
      div.text(msg).css('color', '#ff6b6b');
   }
}

function storeSensorSetup()
{
   let jsonArray = [];
   let rootSetup = document.getElementById("ioSetupContainer");
   let elements = rootSetup.querySelectorAll("[id^='row_']");

   for (var i = 0, n = 0; i < elements.length; i++) {
      let tr = $(elements[i]).closest('tr');

      if (!$(tr).data('changed')) {
         console.log('row not changed, skipping');
         continue;
      }

      var jsonObj = {};
      var type = $(elements[i]).data("type");
      var address = $(elements[i]).data("address");
      let key = toKey(type, address);

      if (!valueFacts[key].settings)
         valueFacts[key].settings = {};

      valueFacts[key].settings.fct = $("#function_" + type + address).val();

      jsonObj["type"] = type;
      jsonObj["address"] = address;
      jsonObj["usrtitle"] = $("#usrtitle_" + type + address).val();
      jsonObj["unit"] = $("#unit_" + type + address).val();
      jsonObj["state"] = $("#state_" + type + address).is(":checked");
      jsonObj["record"] = $("#record_" + type + address).is(":checked");

      // #TODO settings needed for GPOI sensors but delete settings of all other types
      //       until valueFacts[key].settings for them are not set yet!
      //console.log("key", key, "settings:", JSON.stringify(valueFacts[key].settings));
      if (type == 'GPIO')
         jsonObj["settings"] = JSON.stringify(valueFacts[key].settings);

      jsonArray[n++] = jsonObj;
   }

   // console.log("storeSensorSetup:", JSON.stringify(jsonArray, undefined, 4));
   socket.send({ "event" : "storeiosetup", "object" : jsonArray });
}

//***************************************************************************
// GPIO 40-pin header visualization
//***************************************************************************

function showGpio()
{
   socket.send({ 'event' : "gpiodata", 'object' : { } });
}

function initGpioHeader(pins)
{
   $('#gpioState').removeClass('hidden');
   $('#ioSetupContainer').addClass('hidden');

   console.log("initGpioHeader");

   let container = $('#gpioState');
   container.empty();

   let pinMap = {};
   for (let p of pins)
      pinMap[p.pin] = p;

   let wrap = $('<div>').addClass('gpio-wrap');
   let legend = $('<div>').addClass('gpio-legend')
      .append(gpioLegendItem('gpio-pwr5',     '5V'))
      .append(gpioLegendItem('gpio-pwr33',    '3.3V'))
      .append(gpioLegendItem('gpio-gnd',      'GND'))
      .append(gpioLegendItem('gpio-usable',   'GPIO free'))
      .append(gpioLegendItem('gpio-blocked',  'GPIO used'))
      .append(gpioLegendItem('gpio-special',  'Special Functions'));

   let table = $('<table>').addClass('gpio-table');

   for (let row = 0; row < 20; row++) {
      let oddPin  = row * 2 + 1;
      let evenPin = row * 2 + 2;
      let odd  = pinMap[oddPin];
      let even = pinMap[evenPin];

      let tr = $('<tr>');

      // left side: label | dot
      tr.append(makePinLabel(odd,  'left'));
      tr.append(makePinDot(odd,  oddPin));
      tr.append(makePinDot(even, evenPin));
      tr.append(makePinLabel(even, 'right'));

      table.append(tr);
   }

   wrap.append(legend).append(table);
   container.append(wrap);
}

function gpioLegendItem(cssClass, label)
{
   return $('<div>').addClass('gpio-legend-item')
      .append($('<span>').addClass('gpio-dot ' + cssClass))
      .append($('<span>').text(label));
}

function pinCssClass(pin)
{
   if (!pin) return 'gpio-unknown';
   if (pin.name == 'GND' || pin.voltage == 'GND') return 'gpio-gnd';
   if (pin.voltage == '5V')   return 'gpio-pwr5';
   if (!pin.gpio) return pin.voltage == '3.3V' ? 'gpio-pwr33' : 'gpio-special';
   if (pin.usable)  return 'gpio-usable';
   if (pin.blocked) return 'gpio-blocked';
   return 'gpio-special';
}

function pinTooltip(pin)
{
   if (!pin) return '';
   let parts = ['Pin ' + pin.pin, pin.name];
   if (pin.description) parts.push(pin.description);
   if (pin.gpio) {
      parts.push(pin.usable ? 'frei' : (pin.blocked ? 'belegt (Kernel)' : 'nicht nutzbar'));
      if (pin.chipLabel) parts.push(pin.chipLabel + ' offset ' + pin.offset);
      if (pin.pull) parts.push('Pull up/down');
      if (pin.interrupt) parts.push('Interrupt');
   }
   parts.push(pin.voltage);
   return parts.join(' | ');
}

function makePinDot(pin, num)
{
   let cls = pinCssClass(pin);
   let tip = pinTooltip(pin);
   return $('<td>').addClass('gpio-dot-cell')
      .append($('<span>')
         .addClass('gpio-dot ' + cls)
         .attr('title', tip)
         .text(num));
}

function makePinLabel(pin, side)
{
   if (!pin) return $('<td>');
   let cls = pinCssClass(pin);
   let tip = pinTooltip(pin);
   let label = pin.description ? pin.name + ' – ' + pin.description : pin.name;
   return $('<td>')
      .addClass('gpio-pin-label gpio-pin-' + side + ' ' + cls + '-text')
      .attr('title', tip)
      .text(label);
}
