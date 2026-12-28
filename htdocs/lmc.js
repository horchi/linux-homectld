/*
 *  lmc.js
 *
 *  (c) 2020-2024 Jörg Wendel
 *
 * This code is distributed under the terms and conditions of the
 * GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 */

function lmcButton(id, icon, title, cls, action)
{
   let btn = $('<button></button>')
       .attr('title', title)
       .addClass('mdi ' + icon + ' lmcButton' + (cls ? ' ' + cls : ''))
       .click(action);

   if (id)
      btn.attr('id', id);

   return btn;
}

function initLmc()
{
   $('#container').removeClass('hidden');
   $('#container').empty();

   // console.log("initLmc " + JSON.stringify(lmcData, undefined, 4));

   // links: Cover, Titel / Interpret, Station / Album, Genre / Stream, Fortschritt

   let nowPlaying = $('<div></div>')
       .addClass('lmcNowPlaying')
       .append($('<div></div>')
               .attr('id', 'lmcCover')
               .addClass('lmcCover')
               .append($('<img></img>')
                       .attr('id', 'lmcCoverImage')))
       .append($('<div></div>')
               .addClass('lmcCurrentTrack')
               .append($('<div></div>')
                       .attr('id', 'lmcCurrentTitle')
                       .addClass('lmcCurrentTitle'))
               .append($('<div></div>')
                       .attr('id', 'lmcCurrentArtist')
                       .addClass('lmcCurrentArtist'))
               .append($('<div></div>')
                       .attr('id', 'lmcDivCurrentRemoteTitle')
                       .addClass('lmcCurrentLine')
                       .append($('<span></span>')
                               .attr('title', 'Station')
                               .addClass('mdi mdi-radio-tower lmcLineIcon'))
                       .append($('<span></span>')
                               .attr('id', 'lmcCurrentRemoteTitle')))
               .append($('<div></div>')
                       .attr('id', 'lmcDivCurrentAlbum')
                       .addClass('lmcCurrentLine')
                       .append($('<span></span>')
                               .attr('title', 'Album')
                               .addClass('mdi mdi-album lmcLineIcon'))
                       .append($('<span></span>')
                               .attr('id', 'lmcCurrentAlbum')))
               .append($('<div></div>')
                       .addClass('lmcMeta')
                       .append($('<span></span>')
                               .attr('id', 'lmcDivCurrentSource')
                               .addClass('lmcChip')
                               .append($('<span></span>')
                                       .attr('id', 'lmcCurrentSourceIcon')
                                       .addClass('mdi lmcLineIcon'))
                               .append($('<span></span>')
                                       .attr('id', 'lmcCurrentSource')))
                       .append($('<span></span>')
                               .attr('id', 'lmcDivCurrentGenreYear')
                               .addClass('lmcChip')
                               .append($('<span></span>')
                                       .attr('id', 'lmcCurrentGenreYear')))
                       .append($('<span></span>')
                               .attr('id', 'lmcDivCurrentStream')
                               .addClass('lmcChip')
                               .append($('<span></span>')
                                       .attr('id', 'lmcCurrenStream'))))
               .append($('<div></div>')
                       .attr('id', 'lmcTrackProgress')
                       .addClass('lmcTrackProgress')
                       .click(function(event) {
                          let relX = event.pageX - $(this).offset().left;
                          let percent = parseInt(relX / ($(this).width()/100));
                          // console.log("click position", percent, '%');
                          socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : 'time', 'percent' : percent} });
                       })
                       .append($('<div></div>')
                               .attr('id', 'lmcTrackProgressBar')
                               .addClass('lmcTrackProgressBar')))
               .append($('<div></div>')
                       .addClass('lmcTrackTimes')
                       .append($('<span></span>')
                               .attr('id', 'lmcTrackTime'))
                       .append($('<span></span>')
                               .attr('id', 'lmcTrackDuration'))));

   // rechts oben: Transport, darunter Optionen, Lautstärke, Player

   let transport = $('<div></div>')
       .addClass('lmcTransport')
       .append(lmcButton('btnLmcPrev', 'mdi-skip-previous', 'Vorheriger Titel', '', function() { lmcAction('prevTrack'); }))
       .append(lmcButton('btnLmcStop', 'mdi-stop', 'Stop', '', function() { lmcAction('stop'); }))
       .append(lmcButton('btnLmcPlay', 'mdi-play', 'Play', 'lmcButtonMain', function() { lmcAction('play'); }))
       .append(lmcButton('btnLmcPause', 'mdi-pause', 'Pause', 'lmcButtonMain', function() { lmcAction('pause'); }))
       .append(lmcButton('btnLmcNext', 'mdi-skip-next', 'Nächster Titel', '', function() { lmcAction('nextTrack'); }))
       .append(lmcButton('btnLmcFavorite', 'mdi-heart-outline', 'Als Favorit markieren', 'lmcButtonSmall', function() { lmcAction('favorite'); }));

   let options = $('<div></div>')
       .addClass('lmcOptions')
       .append($('<div></div>')
               .addClass('lmcGroup')
               .append(lmcButton('lmcBtnBurgerMenu', 'mdi-menu', 'Menü', 'lmcButtonSmall', function() { onMenu(); }))
               .append(lmcButton('btnLmcRepeat', 'mdi-repeat', 'Wiederholen', 'lmcButtonSmall', function() { lmcAction('repeat'); }))
               .append(lmcButton('btnLmcShuffle', 'mdi-shuffle-variant', 'Zufällige Reihenfolge', 'lmcButtonSmall', function() { lmcAction('shuffle'); }))
               .append(lmcButton('btnLmcRandonTracks', 'mdi-dice-multiple', 'Zufallstitel', 'lmcButtonSmall', function() { lmcAction('randomTracks'); }))
               .append(lmcButton('btnLmcSavePlaylist', 'mdi-content-save', 'Playlist speichern', 'lmcButtonSmall', function() { lmcSavePlaylist(); }))
               .append(lmcButton('btnLmcClearPlaylist', 'mdi-playlist-remove', 'Playlist leeren', 'lmcButtonSmall', function() { if (confirm('Playlist leeren?')) lmcAction('clearPlaylist'); })))
       .append($('<div></div>')
               .addClass('lmcGroup')
               .append(lmcButton('btnLmcMute', 'mdi-volume-off', 'Stumm', 'lmcButtonSmall', function() { lmcAction('muteToggle'); }))
               .append(lmcButton('', 'mdi-volume-minus', 'Leiser', 'lmcButtonSmall', function() { lmcAction('volumeDown'); }))
               .append($('<span></span>')
                       .attr('id', 'infoVolume')
                       .addClass('lmcVolumeValue'))
               .append(lmcButton('', 'mdi-volume-plus', 'Lauter', 'lmcButtonSmall', function() { lmcAction('volumeUp'); })))
       .append($('<div></div>')
               .addClass('lmcGroup lmcPlayerGroup')
               .append($('<select></select>')
                       .attr('id', 'playerSelect')
                       .attr('title', 'Player')
                       .addClass('lmcPlayerSelect')
                       .on('change', function() {
                          socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : 'changePlayer', 'mac' : $(this).val()} });
                       }))
               .append(lmcButton('btnLmcSync', 'mdi-link-variant', 'Player synchronisieren', 'lmcButtonSmall', function() { lmcSyncDialog(); })));

   // small screens (the whole page scrolls): bar with the essentials, stays at the top
   //   as soon as the transport buttons are scrolled out

   let miniBar = $('<div></div>')
       .attr('id', 'lmcMiniBar')
       .addClass('lmcMiniBar')
       .append($('<div></div>')
               .append($('<img></img>')
                       .attr('id', 'lmcMiniCover'))
               .append($('<div></div>')
                       .addClass('lmcMiniTrack')
                       .attr('title', 'Nach oben')
                       .click(function() { $('#container').scrollTop(0); })
                       .append($('<div></div>')
                               .attr('id', 'lmcMiniTitle'))
                       .append($('<div></div>')
                               .attr('id', 'lmcMiniArtist')))
               .append(lmcButton('', 'mdi-skip-previous', 'Vorheriger Titel', '', function() { lmcAction('prevTrack'); }))
               .append(lmcButton('btnLmcMiniPlay', 'mdi-play', 'Play', '', function() { lmcAction(lmcData.state.mode == 'play' ? 'pause' : 'play'); }))
               .append(lmcButton('', 'mdi-skip-next', 'Nächster Titel', '', function() { lmcAction('nextTrack'); }))
               .append($('<div></div>')
                       .attr('id', 'lmcMiniProgressBar')
                       .addClass('lmcMiniProgressBar')));

   $('#container').off('scroll.lmc').on('scroll.lmc', updateMiniBar);

   $('#container')
      .append($('<div></div>')
              .attr('id', 'lmcContainer')
              .addClass('lmcContainer')
              .append(miniBar)
              .append($('<div></div>')
                      .addClass('lmcLeftColumn lmcMenu hidden')
                      .attr('id', 'lmcLeftColumnMenu'))
              .append($('<div></div>')
                      .addClass('lmcLeftColumn')
                      .attr('id', 'lmcLeftColumn')
                      .append(nowPlaying))
              .append($('<div></div>')
                      .addClass('lmcRightColumn')
                      .attr('id', 'lmcRightColumn')
                      .append($('<div></div>')
                              .addClass('lmcControl')
                              .append(transport)
                              .append(options))
                      .append($('<div></div>')
                              .attr('id', 'lmcPlInfo')
                              .addClass('lmcPlInfo'))
                      .append($('<div></div>')
                              .attr('id', 'lmcPlaylist')
                              .addClass('lmcPlaylist'))));

   // calc container size - before the update, it scrolls the playlist to the current track

   $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('footer') - sab - 5);
   window.onresize = function() {
      $("#container").height($(window).height() - getTotalHeightOf('menu') - getTotalHeightOf('footer') - sab - 5);
   };

   updateLmc();
}

function updateMiniBar()
{
   let transport = $('.lmcTransport');

   if (!transport.length)
      return;

   $('#lmcMiniBar').toggleClass('lmcMiniVisible',
                                transport.offset().top + transport.outerHeight() < $('#container').offset().top);
}

function lmcCurrentPlayer()
{
   if (!lmcData || !lmcData.players)
      return null;

   return lmcData.players.find(p => p.iscurrent) || null;
}

//***************************************************************************
// Sync Dialog - attach the other players to the current one
//   checked: in the group of the current player
//***************************************************************************

function lmcSyncDialog()
{
   let current = lmcCurrentPlayer();

   if (!current) {
      showInfoDialog({'message' : 'Kein aktueller Player gewählt', 'title' : 'Player synchronisieren'});
      return;
   }

   let currentGroup = current.syncGroup != null ? current.syncGroup : -1;
   let form = $('<div></div>').addClass('dialog-content lmcSyncDialog');
   let others = lmcData.players.filter(p => !p.iscurrent);

   if (!others.length)
      form.append($('<div></div>').text('Keine weiteren Player vorhanden'));

   let i = 0;

   for (const p of others) {
      let inGroup = currentGroup >= 0 && p.syncGroup == currentGroup;
      let hint = !p.connected ? ' (nicht verbunden)' : (!inGroup && p.syncGroup != null && p.syncGroup >= 0) ? ' (in anderer Gruppe)' : '';

      // checkbox.css: the input is hidden, the following label is drawn as switch

      let inputId = 'lmcSync_' + i++;

      form.append($('<div></div>')
                  .append($('<input></input>')
                          .attr('id', inputId)
                          .attr('type', 'checkbox')
                          .addClass('lmcSyncCheck')
                          .attr('data-mac', p.mac)
                          .attr('data-ingroup', inGroup ? '1' : '0')
                          .prop('checked', inGroup))
                  .append($('<label></label>')
                          .attr('for', inputId)
                          .text(p.name))
                  .append($('<span></span>').addClass('lmcSyncHint').text(hint)));
   }

   form.append($('<div></div>')
               .addClass('lmcSyncHint')
               .text('Angehakte Player spielen synchron mit \'' + current.name + '\' und übernehmen dessen Playlist.'));

   form.dialog({
      modal: true,
      width: 'auto',
      title: 'Synchron mit \'' + current.name + '\'',
      buttons: {
         'Abbrechen': function() { $(this).dialog('close'); },
         'Übernehmen': function() {
            let sync = [];
            let unsync = [];

            $(this).find('.lmcSyncCheck').each(function() {
               let wasIn = $(this).attr('data-ingroup') == '1';

               if ($(this).prop('checked') && !wasIn)
                  sync.push($(this).attr('data-mac'));
               else if (!$(this).prop('checked') && wasIn)
                  unsync.push($(this).attr('data-mac'));
            });

            if (sync.length || unsync.length)
               socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : 'syncPlayers', 'sync' : sync, 'unsync' : unsync } });

            $(this).dialog('close');
         }
      },
      close: function() { $(this).dialog('destroy').remove(); }
   });
}

function lmcSavePlaylist()
{
   if (!lmcData.playlist || !lmcData.playlist.length) {
      showInfoDialog({ 'status': 10, 'message': 'Die Playlist ist leer' });
      return;
   }

   inputDialog(function(name) {
      socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : 'savePlaylist', 'name' : name } });
   }, 'Playlist speichern', 'Name der Playlist', '', 'Speichern');
}

function lmcAction(action)
{
   socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : action } });
}

var lastTrackTime = 0;
var lastTrackTimeAt = 0;
var progressTrigger = 0;

function updateLmc()
{
   console.log("updateLmc lmcData.state", JSON.stringify(lmcData.state, undefined, 4));
   // console.log("updateLmc lmcData.players", JSON.stringify(lmcData.players, undefined, 4));

   if (!lmcData || !lmcData.current || !lmcData.state) {
      clearProgressTrigger();
      return;
   }

   $('#playerSelect').empty();
   let playerFound = false;
   let current = lmcCurrentPlayer();
   let currentGroup = current ? current.syncGroup : -1;

   for (var i = 0; i < lmcData.players.length; i++) {
      let syncGroup = lmcData.players[i].syncGroup;
      let mark = syncGroup == null || syncGroup < 0 ? '' : syncGroup == currentGroup ? ' \u21c4' : ' (sync)';
      $('#playerSelect').append($('<option></option>')
                                .text(lmcData.players[i].name + mark)
                                .val(lmcData.players[i].mac)
                                .attr('selected', lmcData.players[i].iscurrent)
                               );
      if (lmcData.players[i].iscurrent)
         playerFound = true;
   }

   $('#btnLmcSync').toggleClass('lmcActive', currentGroup != null && currentGroup >= 0);

   // $('#playerSelect').append($('<option>xx</option>')
   //                           .attr('selected', !playerFound));

   if (lmcData.state.mode != "play")
      clearProgressTrigger();

   $('#lmcCurrentArtist').html(lmcData.current.artist);
   $('#lmcCurrentTitle').html(lmcData.current.title);
   $('#lmcMiniArtist').html(lmcData.current.artist);
   $('#lmcMiniTitle').html(lmcData.current.title);

   // radio/stream station name. Hide it when the stream delivers no song metadata,
   //   LMS then reports the station in 'title' as well

   let station = lmcData.current.remoteTitle || '';

   if (station == lmcData.current.title)
      station = '';

   $('#lmcDivCurrentRemoteTitle').css('display', station != '' ? '' : 'none');
   $('#lmcCurrentRemoteTitle').html(station);

   $('#lmcDivCurrentAlbum').css('display', lmcData.current.album != '' ? '' : 'none');
   $('#lmcCurrentAlbum').html(lmcData.current.album);
   $('#infoVolume').html(lmcData.state.volume + '%');

   // Quelle des Titels (Sammlung, Spotify, Radio, ...), Daemon leitet sie aus dem URL-Schema ab

   const sources = {
      'library' : { 'label' : 'Sammlung', 'icon' : 'mdi-bookshelf' },
      'spotify' : { 'label' : 'Spotify',  'icon' : 'mdi-spotify' },
      'radio'   : { 'label' : 'Radio',    'icon' : 'mdi-radio' },
      'tidal'   : { 'label' : 'Tidal',    'icon' : 'mdi-waves' },
      'qobuz'   : { 'label' : 'Qobuz',    'icon' : 'mdi-music-circle' },
      'deezer'  : { 'label' : 'Deezer',   'icon' : 'mdi-music-circle' }
   };

   let source = lmcData.current.source || '';
   let sourceInfo = sources[source] || { 'label' : source, 'icon' : 'mdi-cloud-outline' };
   $('#lmcDivCurrentSource').css('display', source != '' ? '' : 'none');
   $('#lmcCurrentSourceIcon').attr('class', 'mdi lmcLineIcon ' + sourceInfo.icon);
   $('#lmcCurrentSource').html(sourceInfo.label);

   let genreYear = [lmcData.current.genre, lmcData.current.year > 0 ? lmcData.current.year : ''].filter(function(v) { return v; }).join(' · ');
   $('#lmcDivCurrentGenreYear').css('display', genreYear != '' ? '' : 'none');
   $('#lmcCurrentGenreYear').html(genreYear);

   let contentType = lmcData.current.contentType == 'flc' ? 'flac' : (lmcData.current.contentType || '');
   let stream = [lmcData.current.bitrate ? lmcData.current.bitrate + ' kb/s' : '', contentType].filter(function(v) { return v; }).join(' · ');
   $('#lmcDivCurrentStream').css('display', stream != '' ? '' : 'none');
   $('#lmcCurrenStream').html(stream);

   lastTrackTime = lmcData.state.trackTime;
   lastTrackTimeAt = lNow();
   calcProgress();

   if ($('#lmcCoverImage').attr('src') != lmcData.current.cover)
      $('#lmcCoverImage').attr('src', lmcData.current.cover);

   if ($('#lmcMiniCover').attr('src') != lmcData.current.cover)
      $('#lmcMiniCover').attr('src', lmcData.current.cover);

   if (lmcData.state.mode == 'play' && !progressTrigger) {
      // console.log("starting progress timer!");
      progressTrigger = setInterval(function() {
         calcProgress();
      }, 1000);
   }

   updateButtons();
   updatePlaylist();
   updateMiniBar();
}

function updateButtons()
{
   let mode = lmcData.state.mode;

   // Play / Pause teilen sich einen Platz: läuft -> Pause anbieten, sonst Play

   $('#btnLmcPlay').toggleClass('hidden', mode == 'play');
   $('#btnLmcPause').toggleClass('hidden', mode != 'play');
   $('#btnLmcStop').toggleClass('lmcActive', mode == 'stop');
   $('#btnLmcMiniPlay').toggleClass('mdi-play', mode != 'play')
      .toggleClass('mdi-pause', mode == 'play')
      .attr('title', mode == 'play' ? 'Pause' : 'Play');

   // repeat: 0 off, 1 current track, 2 whole playlist

   let repeat = lmcData.state.plRepeat;
   $('#btnLmcRepeat').toggleClass('lmcActive', !!repeat)
      .toggleClass('mdi-repeat', repeat != 1)
      .toggleClass('mdi-repeat-once', repeat == 1)
      .attr('title', 'Wiederholen: ' + (repeat == 1 ? 'aktueller Titel' : repeat == 2 ? 'ganze Liste' : 'aus'));

   $('#btnLmcShuffle').toggleClass('lmcActive', !!lmcData.state.plShuffle);

   // the random mix (LMS plugin RandomPlay) refills only an unshuffled playlist

   let randomMix = !!lmcData.state.plRandomMix;
   $('#btnLmcShuffle').prop('disabled', randomMix)
      .attr('title', randomMix ? 'Zufällige Reihenfolge (nicht während Zufallstitel)' : 'Zufällige Reihenfolge');
   $('#btnLmcRandonTracks').toggleClass('lmcActive', randomMix);
   $('#btnLmcMute').toggleClass('lmcActive', !!lmcData.state.muted);

   // Favorit (Plugin Favorites des LMS) - nur für Titel mit URL

   let favorite = !!lmcData.state.favorite;
   $('#btnLmcFavorite')
      .toggleClass('lmcActive', favorite)
      .toggleClass('mdi-heart', favorite)
      .toggleClass('mdi-heart-outline', !favorite)
      .prop('disabled', !lmcData.playlist || !lmcData.playlist.length)
      .attr('title', favorite ? 'Aus den Favoriten entfernen' : 'Als Favorit markieren');
   $('#lmcContainer').toggleClass('lmcPaused', mode != 'play');
}

// Quelle der Titel in der Playlist (vom Daemon anhand der URL ermittelt)

const lmcSources = {
   'local'   : { 'icon' : 'mdi-folder-music', 'name' : 'Lokal' },
   'spotify' : { 'icon' : 'mdi-spotify',      'name' : 'Spotify' },
   'stream'  : { 'icon' : 'mdi-radio',        'name' : 'Stream / Radio' },
   'other'   : { 'icon' : 'mdi-web',          'name' : 'Sonstige' }
};

var lmcPlCurrent = null;       // { index, title } of the current track at the last update
var lmcPlShowPlayed = false;   // small screens: show the played tracks too

// '3 h 12 min' / '12 min'

function lmcFormatDuration(seconds)
{
   let minutes = Math.round(seconds / 60);

   return minutes >= 60 ? parseInt(minutes / 60) + ' h ' + (minutes % 60) + ' min' : minutes + ' min';
}

// line above the playlist: position, count, played tracks, total and remaining time

function updatePlaylistInfo()
{
   let playlist = lmcData.playlist || [];

   if (!playlist.length) {
      $('#lmcPlInfo').text('Die Playlist ist leer');
      return;
   }

   let plIndex = lmcData.state.plIndex;
   let total = 0;
   let remaining = 0;
   let unknown = false;     // streams have no duration

   playlist.forEach(function(track, i) {
      total += track.duration || 0;
      unknown = unknown || !track.duration;

      if (i >= plIndex)
         remaining += track.duration || 0;
   });

   remaining = Math.max(remaining - (lmcData.state.trackTime || 0), 0);

   let atLeast = unknown ? 'mind. ' : '';
   let info = ['Titel ' + (plIndex + 1) + ' von ' + playlist.length];

   if (plIndex > 0)
      info.push(plIndex + ' gespielt');

   if (total > 0) {
      info.push('gesamt ' + atLeast + lmcFormatDuration(total));
      info.push('noch ' + atLeast + lmcFormatDuration(remaining));
   }

   $('#lmcPlInfo').text(info.join(' · '));
}

function updatePlaylist()
{
   updatePlaylistInfo();

   // the list is built again on each update - keep the scroll positions of the list and,
   //   on small screens, of the page (#container), else they jump to the top

   let plScrollTop = $('#lmcPlaylist').scrollTop();
   let pageScrollTop = $('#container').scrollTop();
   let isNew = !$('#lmcPlaylist').children().length;

   $('#lmcPlaylist').empty();

   if (!lmcData.playlist || !lmcData.playlist.length) {
      lmcPlCurrent = null;
      return;
   }

   // on small screens the whole page scrolls instead of the list, there the
   //   played tracks (except the last two) are shown on request only

   let plIndex = lmcData.state.plIndex;
   let listScrolls = $('#lmcPlaylist').css('overflow-y') != 'visible';
   let startWith = 0;

   if (!listScrolls && plIndex > 2) {
      startWith = lmcPlShowPlayed ? 0 : plIndex - 2;

      $('#lmcPlaylist')
         .append($('<div></div>')
                 .addClass('lmcPlShowPlayed')
                 .text(lmcPlShowPlayed ? 'Gespielte Titel ausblenden' : (plIndex - 2) + ' gespielte Titel anzeigen')
                 .click(function() {
                    lmcPlShowPlayed = !lmcPlShowPlayed;
                    updatePlaylist();
                 }));
   }

   for (let i = startWith; i < lmcData.playlist.length; i++) {
      let source = lmcSources[lmcData.playlist[i].source] ? lmcData.playlist[i].source : 'other';

      $('#lmcPlaylist')
         .append($('<div></div>')
                 .attr('id', 'plItem_' + i)
                 .addClass('lmcPlItem' + (i == plIndex ? ' lmcPlCurrent' : i < plIndex ? ' lmcPlPlayed' : ''))
                 .click(function() {
                    let index = $(this).attr('id').substring($(this).attr('id').indexOf("_") + 1);
                    socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : 'play', 'id' : index } });
                 })
                 .append($('<span></span>')
                         .append($('<img></img>')
                                 .attr('loading', 'lazy')
                                 .attr('src', lmcData.playlist[i].cover)))
                 .append($('<span></span>')
                         .append($('<div></div>')
                                 .html(lmcData.playlist[i].title))
                         .append($('<div></div>')
                                 .append($('<span></span>')
                                         .addClass('mdi ' + lmcSources[source].icon + ' lmcPlSource lmcPlSource_' + source)
                                         .attr('title', lmcSources[source].name))
                                 .append($('<span></span>')
                                         .html([lmcData.playlist[i].artist, lmcData.playlist[i].album].filter(function(v) { return v; }).join(' · '))))
                        )
                 .append($('<span></span>')
                         .addClass(i != lmcData.state.plIndex ? '' : 'mdi ' + (lmcData.state.mode == 'play' ? 'mdi-volume-high' : 'mdi-pause')))
                 .append($('<span></span>')
                         .addClass('mdi lmcPlFavorite ' + (lmcData.playlist[i].favorite ? 'mdi-heart lmcActive' : 'mdi-heart-outline'))
                         .attr('title', lmcData.playlist[i].favorite ? 'Aus den Favoriten entfernen' : 'Als Favorit markieren')
                         .click(function(event) {
                            event.stopPropagation();
                            let index = $(this).parent().attr('id').substring($(this).parent().attr('id').indexOf("_") + 1);
                            socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : 'favorite', 'id' : index } });
                         }))
                 .append($('<span></span>')
                         .addClass('mdi mdi-close lmcPlRemove')
                         .attr('title', 'Aus der Playlist entfernen')
                         .click(function(event) {
                            event.stopPropagation();
                            let index = $(this).parent().attr('id').substring($(this).parent().attr('id').indexOf("_") + 1);
                            socket.send({ 'event' : 'lmcaction', 'object' : { 'action' : 'remove', 'id' : index } });
                         }))
                );
   }

   // scroll to the current track (below the last two played ones) if it has changed, an index
   //   shifted by one with the same title is only a removed track -> keep the position

   let title = lmcData.playlist[plIndex] ? lmcData.playlist[plIndex].title : '';
   let changed = isNew || !lmcPlCurrent || lmcPlCurrent.title != title || Math.abs(lmcPlCurrent.index - plIndex) > 1;
   let first = $('#plItem_' + Math.max(plIndex - 2, 0));

   if (changed && listScrolls && first.length)
      plScrollTop = first.offset().top - $('#plItem_0').offset().top;

   $('#lmcPlaylist').scrollTop(plScrollTop);
   lmcPlCurrent = { 'index' : plIndex, 'title' : title };
   $('#container').scrollTop(pageScrollTop);
}

function clearProgressTrigger()
{
   if (progressTrigger) {
      // console.log("stopping progress timer!");
      clearInterval(progressTrigger);
      progressTrigger = 0;
   }
}

function calcProgress()
{
   let time = lastTrackTime;

   if (lmcData.state.mode == 'play' && lastTrackTimeAt) {
      time = parseInt(lastTrackTime + (lNow() - lastTrackTimeAt));
   }

   let percent = time / (lmcData.current.duration / 100.0);
   $('#lmcTrackProgress').css('display', lmcData.current.duration > 0 ? '' : 'none');
   $('#lmcTrackProgressBar').css('width', percent + '%');
   $('#lmcMiniProgressBar').css('width', (lmcData.current.duration > 0 ? Math.min(percent, 100) : 0) + '%');

   // console.log("setting progress to", paserInt(percent)+'%');

   $('#lmcTrackTime').html(parseInt(time/60) + ':' + (time%60).toString().padStart(2, '0'));
   $('#lmcTrackDuration').css('display', lmcData.current.duration > 0 ? '' : 'none');
   $('#lmcTrackDuration').html(parseInt(lmcData.current.duration/60) + ':' + (lmcData.current.duration%60).toString().padStart(2, '0'));
}

function onMenu()
{
   if ($('#lmcLeftColumnMenu').hasClass('hidden')) {
      $('#lmcLeftColumnMenu').removeClass('hidden');
      $('#lmcLeftColumn').addClass('hidden');
      lmcMenu();
   }
   else {
      $('#lmcLeftColumnMenu').addClass('hidden');
      $('#lmcLeftColumn').removeClass('hidden');
   }
}

// Menü-Verlauf für den Schritt zurück, je Ebene Menü und Scrollposition

var lmcMenuStack = [];
var lmcMenuCurrent = null;

function lmcMenuBack()
{
   let prev = lmcMenuStack.pop();

   if (!prev)
      return;

   lmcMenu(prev.menu, true);
   $('#lmcLeftColumnMenu').scrollTop(prev.scroll);
}

function lmcMenu(menuData, isBack)
{
   // weitere Seite des aktuellen Menüs -> nur anhängen

   if (menuData && menuData.offset > 0) {
      lmcMenuLoading = 0;
      let cur = lmcMenuCurrent;
      if (cur && cur.request && cur.items.length == menuData.offset) {
         cur.items = cur.items.concat(menuData.items);
         cur.total = menuData.total;         // SpotOn kennt die Anzahl oft erst nach und nach
         lmcMenuAppendItems(cur, menuData.items);
      }
      return;
   }

   if (menuData && !isBack) {
      menuData.request = lmcMenuRequest;
      lmcMenuRequest = null;
      lmcMenuLoading = 0;
   }

   let menu = menuData ? menuData : lmcData.menu;

   if (!menuData)
      lmcMenuStack = [];                    // neu geöffnet, beginnt im Hauptmenü
   else if (!isBack && lmcMenuCurrent)
      lmcMenuStack.push({ 'menu' : lmcMenuCurrent, 'scroll' : $('#lmcLeftColumnMenu').scrollTop() });

   lmcMenuCurrent = menu;

   // console.log("menu " + JSON.stringify(menu, undefined, 4));

   $('#lmcLeftColumnMenu').empty()
      .append($('<div></div>')
              .addClass('lmcMenuTitle')
              .append(lmcButton('', 'mdi-close', 'Menü schließen', 'lmcButtonSmall', function() { onMenu(); }))
              .append(lmcMenuStack.length ? lmcButton('', 'mdi-arrow-left', 'Zurück', 'lmcButtonSmall', function() { lmcMenuBack(); }) : null)
              .append($('<span></span>')
                      .addClass('lmcMenuTitleText')
                      .html(menu.title))
              .append(menu.collectionType ? lmcButton('', 'mdi-play', 'Alle abspielen', 'lmcButtonSmall', function() {
                 lmcCollectionAction('playnow', menu.collectionType, menu.collectionId); }) : null)
              .append(menu.collectionType ? lmcButton('', 'mdi-playlist-plus', 'Alle an die Warteliste anhängen', 'lmcButtonSmall', function() {
                 lmcCollectionAction('append', menu.collectionType, menu.collectionId); }) : null));

   lmcMenuAppendItems(menu, menu.items);

   $('#lmcLeftColumnMenu')
      .off('scroll.lmcMore')
      .on('scroll.lmcMore', function() {
         if (this.scrollTop + this.clientHeight > this.scrollHeight - 200)
            lmcMenuMore();
      });

   if (!isBack)
      $('#lmcLeftColumnMenu').scrollTop(0);
}

// Menü anfragen, die Anfrage bleibt am Menü für das Nachladen weiterer Seiten
//  (Apps wie SpotOn liefern ihre Einträge seitenweise)

var lmcMenuRequest = null;
var lmcMenuLoading = 0;                // Zeitpunkt der laufenden Nachlade-Anfrage

function lmcMenuQuery(request)
{
   lmcMenuRequest = request;
   socket.send({ 'event' : 'lmcaction', 'object' : Object.assign({ 'action' : 'menu' }, request) });
}

function lmcMenuMore()
{
   let menu = lmcMenuCurrent;

   if (Date.now() - lmcMenuLoading < 30000 || !menu || !menu.request || !(menu.total > menu.items.length))
      return;

   lmcMenuLoading = Date.now();           // ohne Antwort nach 30 s erneut möglich
   $('#lmcMenuMoreRow .lmcMenuName').html('Lade weitere ...');
   socket.send({ 'event' : 'lmcaction', 'object' :
                 Object.assign({ 'action' : 'menu' }, menu.request, { 'offset' : menu.items.length }) });
}

function lmcMenuAppendItems(menu, items)
{
   $('#lmcMenuMoreRow').remove();

   for (let i = 0; i < items.length; i++)
      $('#lmcLeftColumnMenu').append(lmcMenuRow(menu, items[i]));

   if (menu.request && menu.total > menu.items.length)
      $('#lmcLeftColumnMenu')
         .append($('<div></div>')
                 .attr('id', 'lmcMenuMoreRow')
                 .append($('<span></span>')
                         .addClass('lmcMenuName')
                         .html('Weitere laden (' + menu.items.length + ' von ' + menu.total + ')'))
                 .append($('<span></span>')
                         .addClass('mdi mdi-chevron-down lmcMenuArrow'))
                 .click(function() { lmcMenuMore(); }));
}

function lmcMenuRow(menu, item)
{
   // ganze Genres, Interpreten, Alben und Jahre sowie Einträge mit Kontextmenü (Tracks,
   //   Alben/Playlists einer App wie SpotOn) und Kategorien einer App lassen sich abspielen oder anhängen

   let isApp = menu.typeid == -1 && menu.type != 'main';   // generisches Menü einer App (z.B. SpotOn), nicht das Hauptmenü
   let isCollection = ['genres', 'artists', 'albums', 'years'].includes(menu.type);
   let canOpen = !item.contextMenu || (isApp && item.type == 'playlist');

   // Kategorien einer App (z.B. 'Tracks' der SpotOn-Suche) lassen sich als Ganzes abspielen,
   //   enthalten sie nichts Abspielbares meldet der Server das

   let hasMore = isCollection || item.contextMenu || (isApp && ['link', 'outline'].includes(item.type));

   return $('<div></div>')
      .append($('<span></span>')
              .append($('<img></img>')
                      .attr('loading', 'lazy')
                      .attr('src', item.icon)))
      .append($('<span></span>')
              .html(item.tracknum ? item.tracknum + ' - ' : ''))
      .append($('<span></span>')
              .attr('title', item.id)
              .addClass('lmcMenuName')
              .html(item.name.replace(/\n/g, '<br/>')))
      .append(!hasMore ? null : $('<span></span>')
              .addClass('mdi mdi-dots-vertical lmcMenuMore')
              .attr('title', 'Abspielen / Anhängen')
              .click(function(event) {
                 event.stopPropagation();
                 lmcContextMenu(event, menu, item, item.id);
              }))
      .append(!canOpen ? null : $('<span></span>')
              .addClass('mdi mdi-chevron-right lmcMenuArrow'))
      .click(function(event) {
         if (!canOpen)
            return lmcContextMenu(event, menu, item, item.id);

         let send = function(search) {
            lmcMenuQuery({
               'text' : item.name,
               'cmd' : item.cmd || (isApp ? menu.type : ''),
               'cmdsp' : item.cmdsp || (isApp ? 'items' : ''),
               'search' : search,
               'typeid' : menu.typeid,
               'type' : menu.type,
               'id' : item.id.toString()
            });
         };

         // Suche eines App-Menüs (z.B. SpotOn)

         if (item.type == 'search')
            inputDialog(send, 'Suche', item.name, '', 'Suchen');
         else
            send('');
      });
}

function lmcCollectionAction(what, type, id)
{
   socket.send({ 'event': 'lmcaction', 'object': {
      'action': 'menuaction',
      'what': what,
      'type': type,
      'id': id.toString()
   }});
}

function lmcContextMenu(event, menu, item, id)
{
   var form = $('<div></div>')
       .attr('id', 'lmcContextDlg')
       .addClass('dialog-content');

   // Listen/Alben eines App-Menüs (z.B. Spotify Playlist) lassen sich auch öffnen

   let openButton = null;

   if (item.type == 'playlist')
      openButton = $('<button></button>')
         .addClass('rounded-border button1')
         .html('Open')
         .click(function() {
            $('#lmcContextDlg').dialog('destroy').remove();
            lmcMenuQuery({
               'text': item.name,
               'cmd': menu.type,
               'cmdsp': 'items',
               'typeid': menu.typeid,
               'type': menu.type,
               'id': id.toString()
            });
         });

   form.append($('<div></div>')
               .addClass('lmcContextMenu')
               .append(openButton)
               .append($('<button></button>')
                       .addClass('rounded-border button1')
                       .html('Play now')
                       .click(function() {
                          $('#lmcContextDlg').dialog('destroy').remove();
                          socket.send({ 'event': 'lmcaction', 'object': {
                             'action': 'menuaction',
                             'what': 'playnow',
                             'typeid': menu.typeid,
                             'type' : menu.type,
                             'id': id.toString()
                          }});
                       }))
               .append($('<button></button>')
                       .addClass('rounded-border button1')
                       .html('Append to waitlist')
                       .click(function() {
                          $('#lmcContextDlg').dialog('destroy').remove();
                          socket.send({ 'event': 'lmcaction', 'object': {
                             'action': 'menuaction',
                             'what': 'append',
                             'typeid': menu.typeid,
                             'type': menu.type,
                             'id': id.toString()
                          }});
                       }))
              );

   form.dialog({
      modal: true,
      position: { my: "left top", at: "center", of: event },
      minHeight: "0px",
      width: "200px",
      closeOnEscape: true,
      dialogClass: "no-titlebar ui-widget-content-dark",
      resizable: false,
		closeOnEscape: true,
      hide: "fade",
      open: function(event, ui) {
         $('.ui-widget-overlay').bind('click', function() { $("#lmcContextDlg").dialog('close'); });
      },
      close: function() {
         $(this).dialog('destroy').remove();
      }
   });
}
