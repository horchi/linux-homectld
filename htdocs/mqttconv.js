/*
 *  mqttconv.js
 *
 *  (c) 2026 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 *  Setup page 'MQTT Konverter' (admin only): the converters of the table 'mqttconverters'
 *  for MQTT messages of foreign devices (e.g. TASMOTA), see mqttconv.c
 *
 *    topic    MQTT topic filter, '+' one level, '#' the rest
 *    script   called with the MQTT url, topic, message, call count
 *    alias    uses the script of another converter
 *    skip     the messages of the topic are dropped
 */

var mqttConv = null;                // { converters: [ ... ], subscriptions: [ ... ], topics: [ ... ] }
var mqttConvSelected = null;        // id of the converter in the editor, 'new' for a new one
var mqttConvSelectTopic = null;     // select the converter of this topic with the next list (after storing a new one)
var mqttConvNew = null;             // preset of a new one { topic, kind, code, target }
var mqttConvEditor = null;          // CodeMirror of the script

const mqttConvKinds = {
   'script': { 'title': 'Skript',     'icon': 'mdi-script-text-outline' },
   'alias':  { 'title': 'Alias',      'icon': 'mdi-link-variant' },
   'skip':   { 'title': 'Verwerfen',  'icon': 'mdi-cancel' }
};

const mqttConvTemplate = `#! /bin/bash

# converter of the MQTT messages of a foreign device to the format of homectld
#   \$1 MQTT url of homectld (homectld2mqtt/scripts), \$2 topic, \$3 message, \$4 call count (1 = first call)

MQTTURL="\${1}"
INTOPIC="\${2}"
MSG="\${3}"
CALL_COUNT=\${4}

LOGGER="logger -t sensormqtt -p kern.warn"

sensor()
{
   ADDRESS=\${1}
   ELEMENT="\${2}"
   TITLE="\${3}"
   UNIT="\${4}"

   value=$(echo "\${MSG}" | jq -r "\${ELEMENT}")

   RESULT=$(jo \\
               type="MYDEV" \\
               address=\${ADDRESS} \\
               kind="value" \\
               title="\${TITLE}" \\
               unit="\${UNIT}" \\
               valid=true \\
               value=\${value})

   mosquitto_pub --quiet -L \${MQTTURL} -m "\${RESULT}"
}

sensor 1 '.temperature' 'Temperatur' '°C'
`;

// event 'mqttconverters'

function mqttConvReceived(obj)
{
   mqttConv = obj;

   if (currentPage == 'mqttconverters')
      initMqttConvPage();
}

// MQTT topic filter ('+' one level, '#' the rest)

function mqttTopicMatches(filter, topic)
{
   let f = filter.split('/');
   let t = topic.split('/');

   for (let i = 0; i < f.length; i++) {
      if (f[i] == '#')
         return true;
      if (i >= t.length || (f[i] != '+' && f[i] != t[i]))
         return false;
   }

   return f.length == t.length;
}

// the subscription 's' receives all topics of the filter 'filter'

function mqttFilterCovers(s, filter)
{
   let a = s.split('/');
   let b = filter.split('/');

   for (let i = 0; i < a.length; i++) {
      if (a[i] == '#')
         return true;
      if (i >= b.length || b[i] == '#')
         return false;
      if (a[i] != '+' && a[i] != b[i])
         return false;
   }

   return a.length == b.length;
}

// the subscription of the configuration receiving the topic (filter), null if none
//   partly: a subscription receiving at least some topics of the filter

function mqttConvSubscription(filter, partly)
{
   let subscriptions = mqttConv.subscriptions || [];
   let s = subscriptions.find(s => mqttFilterCovers(s, filter));

   if (!s && partly)
      s = subscriptions.find(s => mqttFilterCovers(filter, s) || mqttTopicMatches(filter, s));

   return s || null;
}

// check of the topic filter like the daemon, the error text or null

function mqttConvFilterError(filter)
{
   let levels = filter.split('/');

   for (let i = 0; i < levels.length; i++) {
      if (!/[+#]/.test(levels[i]))
         continue;
      if (levels[i] != '+' && levels[i] != '#')
         return 'Platzhalter (+ #) nur als ganze Ebene, z. B. \'tele/+/SENSOR\'';
      if (levels[i] == '#' && i != levels.length - 1)
         return '\'#\' nur als letzte Ebene, z. B. \'stat/mydevice/#\'';
   }

   return null;
}

function mqttConvSeen(topic)
{
   return (mqttConv.topics || []).find(t => t.topic == topic) || null;
}

function mqttConvById(id)
{
   return (mqttConv.converters || []).find(c => c.id == id) || null;
}

//***************************************************************************
// Page
//***************************************************************************

async function initMqttConvPage()
{
   $('#container').removeClass('hidden');
   prepareSetupMenu();
   setupContainerHeight();

   if (!mqttConv) {
      $('#container').empty().append($('<div></div>').addClass('rounded-border inputTableConfig').text('wird geladen ...'));
      return;
   }

   let converters = mqttConv.converters || [];

   if (mqttConvSelectTopic != null) {
      let c = converters.find(c => c.topic == mqttConvSelectTopic);
      if (c)
         mqttConvSelected = c.id;
      mqttConvSelectTopic = null;
   }

   if (mqttConvSelected != 'new' && !mqttConvById(mqttConvSelected))
      mqttConvSelected = converters.length ? converters[0].id : 'new';

   let isNew = mqttConvSelected == 'new';
   let conv = isNew
       ? Object.assign({ 'id': 0, 'topic': '', 'kind': 'script', 'code': mqttConvTemplate, 'prio': 0, 'active': true, 'title': '' }, mqttConvNew || {})
       : mqttConvById(mqttConvSelected);

   // list of the converters (in the order of matching, the first matching one is called)

   let $items = $('<div></div>').addClass('htmlWidgetListItems');

   if (!converters.length)
      $items.append($('<div></div>').addClass('htmlWidgetListEmpty').text('noch keine'));

   for (let c of converters) {
      let hint = c.topic + (c.title ? ' - ' + c.title : '') + '\n' + mqttConvKinds[c.kind].title;

      if (c.kind == 'alias')
         hint += ' von ' + (mqttConvById(c.target) ? mqttConvById(c.target).topic : '?');
      if (c.prio)
         hint += ', Priorität ' + c.prio;
      if (!c.active)
         hint += ', inaktiv';
      if (c.file)
         hint += '\nimportiert aus mqtt.d/' + c.file + ', das Topic wird mit der ersten Nachricht bestätigt';

      let $item = $('<div></div>')
          .addClass('htmlWidgetListItem' + (c.id == mqttConvSelected ? ' active' : '') + (c.active ? '' : ' mqttConvInactive'))
          .attr('title', hint)
          .append($('<span></span>').addClass('mdi ' + mqttConvKinds[c.kind].icon))
          .append($('<span></span>').text(' ' + c.topic + (c.title ? '  (' + c.title + ')' : '')))
          .click(function() { mqttConvSelected = c.id; mqttConvNew = null; initMqttConvPage(); });

      if (!mqttConvSubscription(c.topic, true))
         $item.append($('<span></span>').addClass('mdi mdi-alert-outline mqttConvWarnIcon').attr('title', 'Topic nicht abonniert'));
      else if (c.file)
         $item.append($('<span></span>').addClass('mdi mdi-help-circle-outline mqttConvWarnIcon').attr('title', 'Importiert, Topic noch nicht bestätigt'));

      $items.append($item);
   }

   let $list = $('<div></div>').addClass('htmlWidgetList')
       .append($('<div></div>').addClass('htmlWidgetListTitle')
               .text('Konverter (' + converters.length + ')')
               .attr('title', 'In der Reihenfolge der Prüfung: zu einem Topic wird der erste passende aktive Konverter aufgerufen'))
       .append($items)
       .append($('<div></div>').addClass('htmlWidgetListButtons')
               .append($('<button></button>')
                       .addClass('rounded-border button1')
                       .append($('<span></span>').addClass('mdi mdi-plus'))
                       .append(' Neu')
                       .click(function() { mqttConvStartNew({}); })));

   // the received topics without converter (via the subscriptions)

   let open = (mqttConv.topics || []).filter(t => !t.converter)
       .sort((a, b) => a.topic.localeCompare(b.topic));
   let $topics = $('<div></div>').addClass('htmlWidgetListItems');

   if (!open.length)
      $topics.append($('<div></div>').addClass('htmlWidgetListEmpty').text('keine'));

   for (let t of open) {
      $topics.append($('<div></div>')
                     .addClass('htmlWidgetListItem')
                     .attr('title', 'Letzte Nachricht ' + mqttConvAgo(t.time) + ':\n' + t.message.substring(0, 300) + '\n\nKlick: Konverter anlegen')
                     .append($('<span></span>').addClass('mdi ' + (mqttConvIsNative(t.message) ? 'mdi-check' : 'mdi-help-circle-outline')))
                     .append($('<span></span>').text(' ' + t.topic))
                     .click(function() { mqttConvStartNew({ 'topic': t.topic }); }));
   }

   let $seen = $('<div></div>').addClass('htmlWidgetList mqttConvSeenList')
       .append($('<div></div>').addClass('htmlWidgetListTitle')
               .text('Empfangene Topics ohne Konverter (' + open.length + ')')
               .attr('title', 'Seit dem Start von homectld über die abonnierten Topics empfangen.\n' +
                     '✓ versteht homectld direkt (JSON mit type), ? braucht vermutlich einen Konverter'))
       .append($topics);

   // editor

   let scripts = converters.filter(c => c.kind == 'script' && c.id != conv.id);
   let $target = $('<select></select>').attr('id', 'mcTarget').addClass('rounded-border inputSetting');

   for (let s of scripts)
      $target.append($('<option></option>').val(s.id).text(s.topic + (s.title ? '  (' + s.title + ')' : '')));

   $target.val(conv.target || (scripts.length ? scripts[0].id : ''));

   let $topicList = $('<datalist></datalist>').attr('id', 'mcTopicList');

   for (let t of open)
      $topicList.append($('<option></option>').val(t.topic));

   let $editor = $('<div></div>').addClass('htmlWidgetEditor')
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>').text('Topic'))
               .append($('<input></input>').attr('id', 'mcTopic').attr('type', 'text').attr('list', 'mcTopicList')
                       .attr('placeholder', 'stat/mydevice/POWER, tele/+/SENSOR oder stat/mydevice/#')
                       .addClass('rounded-border inputSetting').val(conv.topic)
                       .attr('title', 'MQTT Topic, \'+\' eine Ebene, \'#\' der Rest (nur am Ende)')
                       .on('input', function() { mqttConvTopicInfo(); }))
               .append($topicList))
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>'))
               .append($('<div></div>').attr('id', 'mcTopicInfo').addClass('mqttConvInfo')))
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>').text('Bezeichnung'))
               .append($('<input></input>').attr('id', 'mcTitle').attr('type', 'text').attr('maxlength', 100)
                       .attr('placeholder', 'optional, z. B. Steckdosen Garten')
                       .addClass('rounded-border inputSetting').val(conv.title || '')))
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>').text('Art'))
               .append($('<select></select>').attr('id', 'mcKind')
                       .addClass('rounded-border inputSetting')
                       .append($('<option></option>').val('script').text('Skript'))
                       .append($('<option></option>').val('alias').text('Alias (Skript eines anderen Konverters)').prop('disabled', !scripts.length))
                       .append($('<option></option>').val('skip').text('Verwerfen (Nachrichten ignorieren)'))
                       .val(conv.kind)
                       .change(function() { mqttConvKindChanged(); })))
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>').text('Priorität'))
               .append($('<div></div>').addClass('mqttConvTestBar')
                       .append($('<input></input>').attr('id', 'mcPrio').attr('type', 'number').attr('step', 1)
                               .addClass('rounded-border inputSetting mqttConvPrio').val(conv.prio || 0)
                               .attr('title', 'Passen mehrere Konverter auf ein Topic, gilt der mit der höheren Priorität, ' +
                                     'bei gleicher das genauere Topic (ohne Platzhalter, mehr feste Ebenen, + vor #)'))
                       .append($('<label></label>')
                               .append($('<input></input>').attr('id', 'mcActive').attr('type', 'checkbox').prop('checked', conv.active !== false))
                               .append(' aktiv'))))
       .append($('<div></div>').addClass('htmlWidgetRow mcForScript')
               .append($('<span></span>').text('Skript'))
               .append($('<textarea></textarea>').attr('id', 'mcCode').attr('spellcheck', false)
                       .addClass('rounded-border htmlWidgetCode').val(conv.kind == 'script' ? (conv.code || '') : mqttConvTemplate)))
       .append($('<div></div>').addClass('htmlWidgetRow mcForAlias')
               .append($('<span></span>').text('Skript von'))
               .append($target))
       .append($('<div></div>').addClass('htmlWidgetRow mcForSkip')
               .append($('<span></span>'))
               .append($('<div></div>').addClass('mqttConvInfo')
                       .text('Die Nachrichten der Topics werden verworfen, z. B. Antworten eines Geräts auf ' +
                             'einem Topic, das über einen Platzhalter mit abonniert ist.')))
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>'))
               .append($('<div></div>').attr('id', 'mcState').addClass('htmlWidgetWarn')))
       .append($('<div></div>').addClass('htmlWidgetButtons')
               .append($('<button></button>').addClass('rounded-border button1').text('Speichern')
                       .click(function() { mqttConvStore(); }))
               .append($('<button></button>').addClass('rounded-border button1').text('Duplizieren')
                       .attr('title', 'Als neuen Konverter für ein anderes Topic')
                       .prop('disabled', isNew)
                       .click(function() { mqttConvStartNew({ 'kind': $('#mcKind').val(), 'code': mqttConvCode(), 'target': $('#mcTarget').val(),
                                                              'prio': $('#mcPrio').val(), 'title': $('#mcTitle').val() }); }))
               .append($('<button></button>').addClass('rounded-border button1').text('Alias anlegen')
                       .attr('title', 'Ein weiteres Topic mit diesem Skript')
                       .prop('disabled', isNew || conv.kind != 'script')
                       .click(function() { mqttConvStartNew({ 'kind': 'alias', 'target': conv.id }); }))
               .append($('<button></button>').addClass('rounded-border button1 htmlWidgetDelete').text('Löschen')
                       .prop('disabled', isNew)
                       .click(function() { mqttConvDelete(conv); })))
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>').text('Testtopic'))
               .append($('<input></input>').attr('id', 'mcTestTopic').attr('type', 'text').attr('list', 'mcTestTopicList')
                       .addClass('rounded-border inputSetting')
                       .attr('title', 'Ein Topic ohne Platzhalter, für die letzte Nachricht und den Test ($2)')
                       .on('input', function() { mqttConvTestTopicChanged(); }))
               .append($('<datalist></datalist>').attr('id', 'mcTestTopicList')))
       .append($('<div></div>').addClass('htmlWidgetRow')
               .append($('<span></span>').text('Letzte Nachricht'))
               .append($('<pre></pre>').attr('id', 'mcLastMessage').addClass('rounded-border mqttConvMessage')))
       .append($('<div></div>').addClass('htmlWidgetRow mcForScript')
               .append($('<span></span>').text('Testnachricht'))
               .append($('<textarea></textarea>').attr('id', 'mcTestMessage').attr('spellcheck', false).attr('rows', 4)
                       .attr('placeholder', 'Nachricht des Geräts für den Test, z. B. ON oder {"data": {"temperature": 21.5}}')
                       .addClass('rounded-border mqttConvMessage')
                       .on('input', function() { $(this).data('edited', true); mqttConvTestState(); })))
       .append($('<div></div>').addClass('htmlWidgetRow mcForScript')
               .append($('<span></span>'))
               .append($('<div></div>').addClass('mqttConvTestBar')
                       .append($('<button></button>').attr('id', 'mcTest').addClass('rounded-border button1')
                               .append($('<span></span>').addClass('mdi mdi-play'))
                               .append(' Testen')
                               .attr('title', 'Das Skript im Editor (auch ungespeichert) mit der Testnachricht ausführen, ' +
                                     'die erzeugten Nachrichten werden nur angezeigt, nicht gesendet')
                               .click(function() { mqttConvTest(); }))
                       .append($('<button></button>').attr('id', 'mcTestLast').addClass('rounded-border button1')
                               .append($('<span></span>').addClass('mdi mdi-restore'))
                               .append(' Letzte Nachricht')
                               .attr('title', 'Die letzte empfangene Nachricht des Testtopics als Testnachricht')
                               .click(function() { mqttConvTestMessage(true); }))))
       .append($('<div></div>').addClass('htmlWidgetRow mcForScript')
               .append($('<span></span>').text('Testergebnis'))
               .append($('<div></div>').attr('id', 'mcTestResult').addClass('mqttConvTestResult')))
       .append($('<div></div>').addClass('htmlWidgetHelp')
               .html('<b>Achtung:</b> die Skripte laufen als <b>root</b> auf dem Server.<br>' +
                     'Für jede Nachricht ruft homectld den ersten passenden aktiven Konverter auf (Reihenfolge der Liste), ' +
                     'das Skript mit <code>$1</code> MQTT URL (homectld2mqtt/scripts), <code>$2</code> Topic, <code>$3</code> Nachricht, ' +
                     '<code>$4</code> Aufrufzähler je Topic (1 beim ersten Aufruf nach dem Start bzw. nach dem Speichern, z. B. für <code>action="init"</code>).<br>' +
                     'Das Skript sendet die Werte im Format von homectld per <code>mosquitto_pub -L $1 -m \'{ "type": "...", "address": 1, "kind": "value", "title": "...", "unit": "...", "value": 1.0 }\'</code> ' +
                     '(<code>kind</code> value | status mit <code>state</code> | text mit <code>text</code>), <code>jq</code> und <code>jo</code> helfen beim Zerlegen und Bauen des JSON.<br>' +
                     'Der Konverter wird nur aufgerufen, wenn das Topic abonniert ist: <i>Konfiguration -&gt; MQTT -&gt; Zusätzliche sensor Topics</i>. ' +
                     '<a href="#" class="mqttConvHelp">Mehr im README</a>'));

   let $page = $('<div></div>').addClass('rounded-border inputTableConfig htmlWidgetPage mqttConvPage')
       .append($('<div></div>').addClass('htmlWidgetSide').append($list).append($seen))
       .append($('<div></div>').addClass('htmlWidgetMain').append($editor));

   $('#container').empty().append($page);
   $('.mqttConvHelp').click(function(e) { e.preventDefault(); showHelp('doc/mqtt-converter.md#mqtt-converter'); });

   mqttConvEditor = null;
   mqttConvKindChanged();
   mqttConvTopicInfo();

   let state = [];

   if (!isNew && conv.kind == 'alias' && !mqttConvById(conv.target))
      state.push('Das Skript ' + conv.target + ' des Alias gibt es nicht');
   if (!isNew && conv.kind == 'script') {
      let aliases = converters.filter(c => c.kind == 'alias' && c.target == conv.id).map(c => c.topic);
      if (aliases.length)
         $('#mcState').before($('<div></div>').addClass('mqttConvInfo').text('Auch verwendet von: ' + aliases.join(', ')));
   }

   $('#mcState').text(state.join(', '));

   // CodeMirror (iosetup.js), without it the plain textarea stays

   let area = document.getElementById('mcCode');

   if (!await loadCodeMirror() || !document.body.contains(area))
      return;

   defineShellMode();

   mqttConvEditor = CodeMirror.fromTextArea(area, {
      mode:           'shellsimple',
      lineNumbers:    true,
      indentUnit:     3,
      tabSize:        3,
      indentWithTabs: false,
      lineWrapping:   true,
      extraKeys:      { 'Ctrl-S': function() { mqttConvStore(); } }
   });

   mqttConvEditor.getWrapperElement().classList.add('htmlWidgetCm', 'mcCodeCm');
   new ResizeObserver(function() { mqttConvEditor && mqttConvEditor.refresh(); }).observe(mqttConvEditor.getWrapperElement());
}

function mqttConvStartNew(preset)
{
   mqttConvSelected = 'new';
   mqttConvNew = preset;
   initMqttConvPage();
}

function mqttConvCode()
{
   return mqttConvEditor ? mqttConvEditor.getValue() : $('#mcCode').val();
}

function mqttConvKindChanged()
{
   let kind = $('#mcKind').val();

   $('.mcForScript').toggle(kind == 'script');
   $('.mcForAlias').toggle(kind == 'alias');
   $('.mcForSkip').toggle(kind == 'skip');

   if (mqttConvEditor)
      mqttConvEditor.refresh();
}

// check, subscription and the received topics of the topic (filter) in the editor

function mqttConvTopicInfo()
{
   let filter = $('#mcTopic').val().trim();
   let $info = $('#mcTopicInfo').empty().removeClass('htmlWidgetError');
   let $testTopic = $('#mcTestTopic');
   let $testList = $('#mcTestTopicList').empty();

   if (filter == '') {
      $testTopic.val('');
      mqttConvTestTopicChanged();
      return;
   }

   let error = mqttConvFilterError(filter);
   let selected = mqttConvSelected == 'new' ? 0 : mqttConvSelected;
   let other = (mqttConv.converters || []).find(c => c.topic == filter && c.id != selected);

   if (error)
      $info.addClass('htmlWidgetError').text(error);
   else if (other)
      $info.addClass('htmlWidgetError').text('Für das Topic gibt es schon einen Konverter');
   else {
      let subscription = mqttConvSubscription(filter, false);
      let partly = subscription ? null : mqttConvSubscription(filter, true);

      if (subscription)
         $info.text('Abonniert über \'' + subscription + '\'');
      else if (partly)
         $info.text('Nur teilweise abonniert über \'' + partly + '\'');
      else
         $info.addClass('htmlWidgetError')
            .text('Nicht abonniert - der Konverter wird nie aufgerufen. Das Topic (oder ein Muster wie \'' +
                  filter.replace(/\/[^\/]*$/, '/+') + '\') in Konfiguration -> MQTT -> Zusätzliche sensor Topics eintragen.');
   }

   // the received topics matching the filter - which of them go to this converter

   let matching = (mqttConv.topics || []).filter(t => mqttTopicMatches(filter, t.topic))
       .sort((a, b) => a.topic.localeCompare(b.topic));

   for (let t of matching)
      $testList.append($('<option></option>').val(t.topic));

   if (matching.length && /[+#]/.test(filter)) {
      let mine = matching.filter(t => selected && t.converter == selected).map(t => t.topic);
      let others = matching.filter(t => t.converter && t.converter != selected)
          .map(t => t.topic + ' (' + (mqttConvById(t.converter) ? mqttConvById(t.converter).topic : '?') + ')');

      if (mine.length)
         $info.append($('<div></div>').text('Empfangen: ' + mine.join(', ')));
      if (others.length)
         $info.append($('<div></div>').text('Gehen an andere Konverter: ' + others.join(', ')));
      if (!selected)
         $info.append($('<div></div>').text('Passende empfangene Topics: ' + matching.map(t => t.topic).join(', ')));
   }

   // the test topic: the filter itself or a received topic matching it

   let current = $testTopic.val().trim();

   if (!/[+#]/.test(filter))
      $testTopic.val(filter);
   else if (current == '' || !mqttTopicMatches(filter, current))
      $testTopic.val(matching.length ? matching[0].topic : '');

   mqttConvTestTopicChanged();
}

function mqttConvTestTopicChanged()
{
   let topic = $('#mcTestTopic').val().trim();
   let seen = topic != '' ? mqttConvSeen(topic) : null;

   mqttConvTestMessage(false);

   if (topic == '') {
      $('#mcLastMessage').text('');
      return;
   }

   if (!seen) {
      $('#mcLastMessage').text('seit dem Start von homectld nichts empfangen');
      return;
   }

   let text = seen.message;

   try {
      text = JSON.stringify(JSON.parse(seen.message), null, 2);
   }
   catch (e) {}

   $('#mcLastMessage').text(mqttConvAgo(seen.time) + ':\n' + text);
}

// a message homectld processes itself (JSON with 'type'), no converter needed

function mqttConvIsNative(message)
{
   try {
      let o = JSON.parse(message);
      return o != null && typeof o == 'object' && !!o.type;
   }
   catch (e) {
      return false;
   }
}

function mqttConvAgo(time)
{
   let seconds = Math.max(0, Math.round(Date.now() / 1000 - (daemonState.timeOffset || 0) - time));
   return 'vor ' + prettyDuration(seconds);
}

function mqttConvStore()
{
   let isNew = mqttConvSelected == 'new';
   let topic = $('#mcTopic').val().trim();
   let kind = $('#mcKind').val();
   let error = topic == '' ? 'Das Topic fehlt' : mqttConvFilterError(topic);

   if (error) {
      showInfoDialog({ 'status': -1, 'message': error });
      return;
   }

   let send = function() {
      mqttConvSelectTopic = topic;
      mqttConvNew = null;
      socket.send({ 'event': 'mqttconverters', 'object': {
         'action': 'store',
         'id':     isNew ? 0 : mqttConvSelected,
         'topic':  topic,
         'kind':   kind,
         'code':   kind == 'script' ? mqttConvCode() : '',
         'target': kind == 'alias' ? parseInt($('#mcTarget').val()) || 0 : 0,
         'prio':   parseInt($('#mcPrio').val()) || 0,
         'active': $('#mcActive').is(':checked'),
         'title':  $('#mcTitle').val().trim()
      }});
   };

   if (!mqttConvSubscription(topic, true))
      confirmDialog(send, 'Das Topic \'' + topic + '\' ist nicht abonniert, der Konverter wird so nie aufgerufen. Trotzdem speichern?', 'Speichern', 'Abbrechen');
   else
      send();
}

function mqttConvDelete(conv)
{
   confirmDialog(function() {
      mqttConvSelected = null;
      socket.send({ 'event': 'mqttconverters', 'object': { 'action': 'delete', 'id': conv.id } });
   }, 'Konverter \'' + conv.topic + '\' löschen?', 'Löschen', 'Abbrechen');
}

// shell mode of the editor (CodeMirror simple mode, lib/codemirror/simple.js)

function defineShellMode()
{
   if (CodeMirror.modes.shellsimple)
      return;

   CodeMirror.defineSimpleMode('shellsimple', {
      start: [
         {regex: /#!.*$/,                                          token: 'meta'},
         {regex: /#.*$/,                                           token: 'comment'},
         {regex: /"(?:[^\\"]|\\.)*"?/,                            token: 'string'},
         {regex: /'[^']*'?/,                                       token: 'string'},
         {regex: /\$\{[^}]*\}|\$[A-Za-z_][A-Za-z0-9_]*|\$[0-9#?@*$!-]/, token: 'variable-2'},
         {regex: /(?:if|then|else|elif|fi|for|while|until|do|done|case|esac|in|function|return|local|export|exit|break|continue)\b/, token: 'keyword'},
         {regex: /(?:echo|printf|jq|jo|mosquitto_pub|logger|grep|sed|awk|test|read|cut|tr)\b/, token: 'builtin'},
         {regex: /[0-9]+\b/,                                       token: 'number'},
         {regex: /[|&;<>()\[\]{}=]/,                              token: 'operator'}
      ]
   });
}

//***************************************************************************
// Test - the script of the editor with the last message of the test topic, the daemon runs
//   it with a stand-in of mosquitto_pub which only notes the messages (mqttconv.c)
//***************************************************************************

// the test message: the last message of the test topic as long as it isn't edited (force: take it anyway)

function mqttConvTestMessage(force)
{
   let $msg = $('#mcTestMessage');
   let topic = $('#mcTestTopic').val().trim();
   let seen = topic != '' ? mqttConvSeen(topic) : null;

   if (force || !$msg.data('edited')) {
      $msg.val(seen ? seen.message : '');
      $msg.data('edited', false);
   }

   $('#mcTestLast').prop('disabled', !seen);
   mqttConvTestState();
}

function mqttConvTestState()
{
   let topic = $('#mcTestTopic').val().trim();
   $('#mcTest').prop('disabled', topic == '' || /[+#]/.test(topic) || $('#mcTestMessage').val() == '');
}

function mqttConvTest()
{
   let topic = $('#mcTestTopic').val().trim();
   let message = $('#mcTestMessage').val();

   if (topic == '' || message == '')
      return;

   $('#mcTestResult').empty().append($('<div></div>').addClass('mqttConvInfo').text('läuft ...'));

   socket.send({ 'event': 'mqttconverters', 'object': {
      'action':  'test',
      'topic':   topic,
      'message': message,
      'code':    mqttConvCode()
   }});
}

// event 'mqttconvtest'

function mqttConvTestResult(obj)
{
   let $result = $('#mcTestResult').empty();

   if (!$result.length)
      return;

   let published = obj.published || [];

   $result.append($('<div></div>').addClass('mqttConvInfo')
                  .text(published.length ? published.length + ' Nachricht(en) generiert (nicht gesendet):'
                                         : 'Keine Nachricht generiert (mosquitto_pub nicht aufgerufen)'));

   for (let msg of published) {
      let text = msg;
      let problem = null;

      try {
         let o = JSON.parse(msg);
         text = JSON.stringify(o, null, 2);

         if (!o.type)
            problem = '\'type\' fehlt';
         else if (o.address == null)
            problem = '\'address\' fehlt';
         else if (o.value == null && o.state == null && o.text == null && o.action != 'init')
            problem = 'weder \'value\', \'state\' noch \'text\'';
      }
      catch (e) {
         problem = 'kein gültiges JSON: ' + e.message;
      }

      let $pre = $('<pre></pre>').addClass('rounded-border mqttConvMessage').text(text);

      if (problem)
         $pre.addClass('mqttConvBad').attr('title', problem);

      $result.append($pre);

      if (problem)
         $result.append($('<div></div>').addClass('htmlWidgetError').text(problem));
   }

   if (obj.output && obj.output.trim() != '')
      $result.append($('<div></div>').addClass('mqttConvInfo').text('Ausgabe des Skripts:'))
         .append($('<pre></pre>').addClass('rounded-border mqttConvMessage').text(obj.output.trim()));
}
