//***************************************************************************
// Automation Control
// File lmc.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 2010-2023 Jörg Wendel
//***************************************************************************

#include <algorithm>

#include "lib/json.h"
#include "daemon.h"

//***************************************************************************
// LMS Image Url
//   the images of LMS are delivered via the image proxy of homectld ('/lmsimage/<hex path>',
//   see cWebSock::serveLmsImage) - the browser blocks the plain http url of LMS on a
//   HTTPS page (mixed content)
//***************************************************************************

static std::string lmsImageUrl(const std::string& url)
{
   size_t pos {url.find("://")};
   pos = pos != std::string::npos ? url.find('/', pos + 3) : std::string::npos;

   if (pos == std::string::npos)
      return url;

   static const char* hexDigits {"0123456789abcdef"};
   std::string proxyUrl {"/lmsimage/"};

   for (size_t i = pos; i < url.length(); ++i)
   {
      proxyUrl += hexDigits[((unsigned char)url[i]) >> 4];
      proxyUrl += hexDigits[((unsigned char)url[i]) & 0x0f];
   }

   return proxyUrl;
}

//***************************************************************************
// Init / Exit
//***************************************************************************

int HomeCtl::lmcInit(bool force)
{
   static time_t lastTryAt {0};

   if (lmcHost.empty())
      return done;

   if (!force && lastTryAt > time(0) - 10)
      return done;

   lastTryAt = time(0);

   cWebSock::setLmsBaseUrl("http://" + lmcHost + ":9000");

   if (!lmc)
      lmc = new LmcCom(lmcPlayerMac.c_str());

   tell(eloAlways, "[LMC] Try opening connection to server at '%s:%d'", lmcHost.c_str(), lmcPort);

   if (lmc->open(lmcHost.c_str(), lmcPort) != success)
   {
      tell(eloAlways, "[LMC] Opening connection to server at '%s:%d' failed", lmcHost.c_str(), lmcPort);
      return fail;
   }

   tell(eloAlways, "[LMC] Opening connection to server at '%s:%d' succeeded", lmcHost.c_str(), lmcPort);

   lmcSelectPlayer();

   lmc->update();
   // lmc->startNotify();
   lmcUpdates();

   return success;
}

//***************************************************************************
// Select Player
//   the last selected player (stored by 'changePlayer') if the server knows it,
//   otherwise a playing one, a connected one or the first one of the server.
//   Only stored if no player was stored before - a temporarily unknown stored
//   player is used again after the next reconnect
//***************************************************************************

int HomeCtl::lmcSelectPlayer()
{
   std::string storedMac;
   LmcCom::RangeList players;

   getConfigItem("lmcPlayerMac", storedMac, "");

   if (lmc->queryPlayers(&players) != success || players.empty())
   {
      tell(eloAlways, "[LMC] No player at the server, retrying later");
      lmcPlayerMac = "";
      return fail;
   }

   for (const auto& player : players)
   {
      if (!storedMac.empty() && strcasecmp(player.content.c_str(), storedMac.c_str()) == 0)
      {
         lmcPlayerMac = player.content;
         lmc->setMac(lmcPlayerMac.c_str());
         tell(eloAlways, "[LMC] Using player '%s' (%s)", player.command.c_str(), lmcPlayerMac.c_str());
         return success;
      }
   }

   const LmcCom::ListItem* selected {&players.front()};
   bool connectedFound {false};

   for (const auto& player : players)
   {
      if (!player.isConnected)
         continue;

      if (!connectedFound)
      {
         selected = &player;
         connectedFound = true;
      }

      if (lmc->restQuery("mode", {"?"}, player.content.c_str()) == success)
      {
         json_t* jResult {lmc->getRestResult()};
         std::string mode {getStringByPath(jResult, "result/_mode", "")};
         json_decref(jResult);

         if (mode == "play")
         {
            selected = &player;
            break;
         }
      }
   }

   lmcPlayerMac = selected->content;
   lmc->setMac(lmcPlayerMac.c_str());

   if (storedMac.empty())
      setConfigItem("lmcPlayerMac", lmcPlayerMac.c_str());

   tell(eloAlways, "[LMC] %s, using player '%s' (%s)",
        storedMac.empty() ? "No player stored" : ("Stored player '" + storedMac + "' unknown").c_str(),
        selected->command.c_str(), lmcPlayerMac.c_str());

   return success;
}

int HomeCtl::lmcExit()
{
   if (lmc)
   {
      lmc->stopNotify();
      lmc->close();
   }

   delete lmc;
   lmc = nullptr;

   return success;
}

//***************************************************************************
// Perform LMC Updates
//***************************************************************************

int HomeCtl::performLmcUpdates()
{
   if (!lmc)
      return done;

   if (!lmc->isOpen())
   {
      if (lmcInit(true) != success)
         return fail;
   }

   if (lmcPlayerMac.empty())
   {
      // no player at the server on init, retry every 10 seconds

      static time_t nextSelectAt {0};

      if (time(0) < nextSelectAt)
         return done;

      nextSelectAt = time(0) + 10;

      if (lmcSelectPlayer() != success)
         return done;

      lmc->update();
      lmcUpdates();
   }

   if (lmc->checkNotify(0) == success)
   {
      tell(eloDebugLmc, "[LMC] Changes pending");
      lmcUpdates();
   }

   return success;
}

int HomeCtl::lmcUpdates(long client)
{
   if (!lmc)
      return done;

   json_t* oJson {json_object()};
   lmcTrack2Json(oJson, lmc->getCurrentTrack());
   lmcPlayerState2Json(oJson);
   lmcPlaylist2Json(oJson);
   lmcMainMenu2Json(oJson);
   lmcPlayers2Json(oJson);

   return pushOutMessage(oJson, "lmcdata", client);
}

//***************************************************************************
// LMC Track Source
//   derived from the url scheme of the track: 'library' for local files, 'radio' for
//   plain http(s) streams, 'spotify', 'tidal', ... for the streaming plugins
//   (SpotOn / Spotty deliver 'spoton://' / 'spotify://'), otherwise the scheme itself
//***************************************************************************

static std::string lmcTrackSource(TrackInfo* track)
{
   const std::string& url {track->file};
   size_t pos {url.find(':')};

   if (pos == std::string::npos || pos == 0)
      return track->remote ? "radio" : "";

   std::string scheme {url.substr(0, pos)};
   std::transform(scheme.begin(), scheme.end(), scheme.begin(), ::tolower);

   if (scheme == "file")
      return "library";

   if (scheme == "http" || scheme == "https")
      return "radio";

   if (scheme == "spoton" || scheme == "spotify")
      return "spotify";

   if (scheme == "wimp")
      return "tidal";

   return scheme;
}

//***************************************************************************
// LMC Track To Json
//***************************************************************************

int HomeCtl::lmcTrack2Json(json_t* obj, TrackInfo* track)
{
   tell(eloDebugLmc, "[LMC] Track: %s / %s / %s / %s ", track->title.c_str(), track->artist.c_str(), track->genre.c_str(), track->album.c_str());

   // current track

   json_t* current {json_object()};
   json_object_set_new(obj, "current", current);

   json_object_set_new(current, "title", json_string(track->title.c_str()));
   json_object_set_new(current, "artist", json_string(track->artist.c_str()));
   json_object_set_new(current, "remoteTitle", json_string(track->remoteTitle.c_str()));
   json_object_set_new(current, "genre", json_string(track->genre.c_str()));
   json_object_set_new(current, "album", json_string(track->album.c_str()));

   json_object_set_new(current, "duration", json_integer(track->duration));

   json_object_set_new(current, "bitrate", json_integer(track->bitrate));
   json_object_set_new(current, "contentType", json_string(track->contentType.c_str()));
   json_object_set_new(current, "source", json_string(lmcTrackSource(track).c_str()));
   json_object_set_new(current, "year", json_string(track->year.c_str()));
   json_object_set_new(current, "lyrics", json_string(track->lyrics.c_str()));
   // json_object_set_new(current, "id", json_integer(track->id));

   std::string url;
   lmc->getCurrentCoverUrl(track, url, true);

   tell(eloDebugLmc, "[LMC] Using artworkurl '%s'", track->artworkUrl.c_str());
   json_object_set_new(current, "cover", json_string(lmsImageUrl(url).c_str()));

   return success;
}

int HomeCtl::lmcPlayerState2Json(json_t* obj)
{
   // player state

   json_t* state = json_object();
   json_object_set_new(obj, "state", state);

   const PlayerState* currentState {lmc->getPlayerState()};

   // json_object_set_new(state, "updatedAtMs", json_integer(currentState->updatedAt));

   json_object_set_new(state, "plIndex", json_integer(currentState->plIndex));
   json_object_set_new(state, "plName", json_string(currentState->plName.c_str()));
   json_object_set_new(state, "plCount", json_integer(currentState->plCount));
   json_object_set_new(state, "plShuffle", json_integer(currentState->plShuffle));
   json_object_set_new(state, "plRepeat", json_integer(currentState->plRepeat));
   json_object_set_new(state, "favorite", json_boolean(currentState->favorite));
   json_object_set_new(state, "plRandomMix", json_string(currentState->plRandomMix.c_str()));
   json_object_set_new(state, "muted", json_boolean(currentState->muted));
   json_object_set_new(state, "mode", json_string(currentState->mode.c_str()));
   json_object_set_new(state, "trackTime", json_integer(currentState->trackTime));
   json_object_set_new(state, "volume", json_integer(currentState->volume / (100 / 100.0)));

   static int lastTime {0};

   tell(eloDebugLmc, "[LMC] Mode: %s", currentState->mode.c_str());

   if (currentState->mode == "play")
      lastTime = currentState->trackTime + (cTimeMs::Now() - currentState->updatedAt) / 1000;

   json_object_set_new(state, "trackTime", json_integer(lastTime));

   return success;
}

int HomeCtl::lmcPlayers2Json(json_t* obj)
{
   LmcCom::RangeList players;
   json_t* oPlayers = json_array();
   json_object_set_new(obj, "players", oPlayers);

   if (lmc->queryPlayers(&players) == success)
   {
      // sync groups - each player gets the index of its group (or -1)

      LmcCom::SyncGroups syncGroups;
      lmc->querySyncGroups(&syncGroups);

      for (const auto& player : players)
      {
         int syncGroup {na};
         int i {0};

         for (const auto& group : syncGroups)
         {
            if (std::find(group.begin(), group.end(), player.content) != group.end())
            {
               syncGroup = i;
               break;
            }

            i++;
         }

         json_t* oPlayer {json_object()};
         json_array_append_new(oPlayers, oPlayer);

         json_object_set_new(oPlayer, "id", json_integer(atoi(player.id.c_str())));
         json_object_set_new(oPlayer, "name", json_string(player.command.c_str()));
         json_object_set_new(oPlayer, "mac", json_string(player.content.c_str()));
         json_object_set_new(oPlayer, "connected", json_boolean(player.isConnected));
         json_object_set_new(oPlayer, "iscurrent", json_boolean(player.content == lmcPlayerMac));
         json_object_set_new(oPlayer, "syncGroup", json_integer(syncGroup));
      }
   }

   return success;
}

//***************************************************************************
// Track Source - derived by the scheme of the track url
//   file://...  local, spoton://... (SpotOn) or spotify:...  Spotify,
//   http(s)://...  stream (radio)
//***************************************************************************

static const char* lmcTrackSource(const std::string& url)
{
   if (url.rfind("file:", 0) == 0)
      return "local";

   if (url.rfind("spoton:", 0) == 0 || url.rfind("spotify:", 0) == 0)
      return "spotify";

   if (url.rfind("http:", 0) == 0 || url.rfind("https:", 0) == 0)
      return "stream";

   return "other";
}

int HomeCtl::lmcPlaylist2Json(json_t* obj)
{
   // playlist

   json_t* oPlaylist = json_array();
   json_object_set_new(obj, "playlist", oPlaylist);

   for (int i = 0; i < lmc->getTrackCount(); i++)
   {
      TrackInfo* track = lmc->getTrack(i);

      json_t* oTrack = json_object();
      json_array_append_new(oPlaylist, oTrack);

      json_object_set_new(oTrack, "title", json_string(track->title.c_str()));
      json_object_set_new(oTrack, "artist", json_string(track->artist.c_str()));
      json_object_set_new(oTrack, "album", json_string(track->album.c_str()));
      json_object_set_new(oTrack, "duration", json_integer(track->duration));
      json_object_set_new(oTrack, "favorite", json_boolean(track->favorite));
      json_object_set_new(oTrack, "source", json_string(lmcTrackSource(track->file)));

      std::string url;

      // thumbnails, displayed with 55px height (see .lmcPlaylist img) - request
      //   twice that for high density displays instead of the full size cover

      if (lmc->getCoverUrl(track, url, "110x110_f") == success)
         json_object_set_new(oTrack, "cover", json_string(lmsImageUrl(url).c_str()));
   }

   return success;
}

struct MenuItem
{
   const char* name;
   LmcCom::RangeQueryType queryType;
};

MenuItem menuItems[] =
{
   { "Artists",            LmcCom::rqtArtists },
   { "Albums",             LmcCom::rqtAlbums },
   { "Genres",             LmcCom::rqtGenres },
   { "Years",              LmcCom::rqtYears },
   // { "Play random tracks", LmcCom::rqtUnknown },
   { "Playlists",          LmcCom::rqtPlaylists },
   { "Radios",             LmcCom::rqtRadios },
   { "Favorites",          LmcCom::rqtFavorites },
   { "Apps",               LmcCom::rqtApps },        // xmlbrowser apps like SpotOn (Spotify)
// { "Players",            LmcCom::rqtPlayers },

//   { "", LmcCom::rqtUnknown }
};

int HomeCtl::lmcMainMenu2Json(json_t* obj)
{
   json_t* oMenu {json_object()};
   json_object_set_new(obj, "menu", oMenu);
   json_object_set_new(oMenu, "typeid", json_integer(na));
   json_object_set_new(oMenu, "type", json_string("main"));
   json_object_set_new(oMenu, "title", json_string("Home"));

   json_t* oItems {json_array()};
   json_object_set_new(oMenu, "items", oItems);

   for (const auto& item : menuItems)
   {
      json_t* oItem = json_object();
      json_array_append_new(oItems, oItem);

      json_object_set_new(oItem, "name", json_string(item.name));
      char tmp[20];
      sprintf(tmp, "%d", item.queryType);
      json_object_set_new(oItem, "id", json_string(tmp));
   }

   return success;
}

//***************************************************************************
// LMC Collection Filter
//   filter of playlistcontrol / tracks for all tracks of a genre, artist,
//   album or year, empty for other types
//***************************************************************************

std::string HomeCtl::lmcCollectionFilter(const std::string& type, const std::string& id)
{
   if (id.empty())
      return "";

   if (type == "genres")
      return "genre_id:" + id;
   else if (type == "artists")
      return "artist_id:" + id;
   else if (type == "albums")
      return "album_id:" + id;
   else if (type == "years")
      return "year:" + id;          // 'year_id' isn't supported by the LMS

   return "";
}

//***************************************************************************
// LMC Action
//***************************************************************************

int HomeCtl::performLmcAction(json_t* oObject, long client)
{
   if (!lmc)
      return done;

   std::string action = getStringFromJson(oObject, "action", "");

   if (lmcPlayerMac.empty() && action != "changePlayer")
   {
      tell(eloAlways, "[LMC] Ignoring action '%s', no player selected", action.c_str());
      return done;
   }

   LmcCom::Parameters filters;
   std::string id {getStringFromJson(oObject, "id", "")};
   std::string command {getStringFromJson(oObject, "cmd", "")};
   std::string commandsp {getStringFromJson(oObject, "cmdsp", "")};

   // #TODO
   // don't use LmcCom::RangeQueryType!
   LmcCom::RangeQueryType actualMenu {(LmcCom::RangeQueryType)getIntFromJson(oObject, "typeid")};
   std::string type {getStringFromJson(oObject, "type", "")};

   if (action == "menuaction")
   {
      std::string what {getStringFromJson(oObject, "what", "")};

      tell(eloLmc, "[LMC] Menu got action '%s', actualMenu '%s', what '%s', type '%s', id '%s'",
           action.c_str(), LmcCom::toName(actualMenu), what.c_str(), type.c_str(), id.c_str());

      if (!type.length())
         type = LmcCom::toName(actualMenu);

      // a whole genre, artist, album or year -> load (playnow) or add (append) all its tracks

      std::string collection {lmcCollectionFilter(type, id)};

      if (!collection.empty())
      {
         tell(eloLmc, "[LMC] %s all tracks of '%s'", what == "playnow" ? "Playing" : "Appending", collection.c_str());

         if (what == "playnow")
            lmc->restQuery("playlistcontrol", {"cmd:load", collection});
         else if (what == "append")
            lmc->restQuery("playlistcontrol", {"cmd:add", collection});

         return done;
      }

      if (what == "playnow")
      {
         if (type == "tracks")
         {
            lmc->restQuery("playlist", {"clear"});
            char par[50] {};
            sprintf(par, "track_id:%d", atoi(id.c_str()));
            lmc->restQuery("playlistcontrol", {"cmd:add", par});
            lmc->restQuery("play");
         }
         else if (type == "music" || type == "local" || type == "favorites")
         {
            // ["local", "playlist", "play", "menu:local", "item_id:e5b1dc1c.1.2.0.1", "isContextMenu:1"]
            char tmp[50] {};
            filters.push_back("playlist");
            filters.push_back("play");
            sprintf(tmp, "menu:%s", type.c_str());
            filters.push_back(tmp);
            sprintf(tmp, "item_id:%s", id.c_str());
            filters.push_back(tmp);
            lmc->restQuery(type, filters);
         }
         else if (type == "playlists")
         {
            char tmp[50] {};
            filters.push_back("cmd:load");
            sprintf(tmp, "playlist_id:%s", id.c_str());
            filters.push_back(tmp);
            lmc->restQuery("playlistcontrol", filters);
         }
         else if (!type.empty())
         {
            // generic xmlbrowser menu (apps like SpotOn, radio plugins)
            //   ["spoton", "playlist", "play", "menu:spoton", "item_id:2.3.1"]
            lmc->restQuery(type, {"playlist", "play", "menu:" + type, "item_id:" + id});
         }
         else
            tell(eloAlways, "[LMC] Unexpected type '%s' for playnow", type.c_str());
      }
      else if (what == "append")
      {
         if (type == "playlists")
            lmc->restQuery("playlistcontrol", {"cmd:add", "playlist_id:" + id});
         else if (type.empty() || type == "tracks")
         {
            char par[50] {};
            sprintf(par, "track_id:%d", atoi(id.c_str()));
            lmc->restQuery("playlistcontrol", {"cmd:add", par});
         }
         else
         {
            // a category of an app (like 'Tracks' of a SpotOn search) may contain nothing playable

            auto playlistTracks = [&]() -> int {
               if (lmc->restQuery("playlist", {"tracks", "?"}) != success)
                  return na;
               json_t* jResult {lmc->getRestResult()};
               int count {jResult ? getIntByPath(jResult, "result/_tracks", na) : na};
               json_decref(jResult);
               return count;
            };

            int before {playlistTracks()};
            lmc->restQuery(type, {"playlist", "add", "menu:" + type, "item_id:" + id});
            int after {playlistTracks()};

            if (before != na && after != na)
            {
               if (after > before)
                  replyResult(10, client, "%d Titel an die Warteliste angehängt", after - before);
               else
                  replyResult(10, client, "Nichts zum Anhängen gefunden");
            }
         }
      }

      return done;
   }
   else if (action == "menu")
   {
      constexpr int maxElements {50000};
      constexpr int appPageSize {100};     // apps (SpotOn, ...) fetch their items online, page by page
      LmcCom::RangeList list;
      int total {0};
      std::string queryMenuString;
      std::string special;
      std::string collectionType;          // track list of a whole genre, artist, album or year
      std::string collectionId;
      int status {success};

      std::string clickedText {getStringFromJson(oObject, "text", "")};
      int offset {std::max(0, getIntFromJson(oObject, "offset", 0))};
      LmcCom::RangeQueryType queryMenu = (LmcCom::RangeQueryType)getIntFromJson(oObject, "typeid", na);

      tell(eloLmc, "[LMC] Menu got action '%s', actualMenu '%s', queryMenu '%s', command '%s', commandsp '%s', id '%s', clickedText '%s'",
           action.c_str(), LmcCom::toName(actualMenu), LmcCom::toName(queryMenu), command.c_str(), commandsp.c_str(), id.c_str(), clickedText.c_str());

      if (queryMenu == LmcCom::rqtUnknown && !command.length())
         queryMenu = (LmcCom::RangeQueryType)atoi(id.c_str());

      else if (command.length())
      {
         queryMenu = LmcCom::rqtUnknown;
         queryMenuString = command;
         special = commandsp.length() ? commandsp : "items";
         if (id.length())
            filters.push_back("item_id:" + id);
         filters.push_back("menu:" + command);

         // search item of a xmlbrowser menu (like 'Suche' of SpotOn)

         std::string search {getStringFromJson(oObject, "search", "")};

         if (!search.empty())
            filters.push_back("search:" + search);
      }

      else if (id.length())
      {
         filters.push_back("menu_title:" + clickedText);

         if (id == "local")
         {
            queryMenu = LmcCom::rqtUnknown;
            queryMenuString = id;
            special = "items";
            filters.push_back("menu:local");
         }

         else if (queryMenu == LmcCom::rqtAlbums)
         {
            collectionType = LmcCom::toName(queryMenu);
            collectionId = id;
            queryMenu = LmcCom::rqtTracks;
            filters.push_back("tags:distbhz1kyuAACGPSE");
            filters.push_back("sort:tracknum");
            filters.push_back("album_id:" + id);
         }

         else if (queryMenu == LmcCom::rqtGenres || queryMenu == LmcCom::rqtYears || queryMenu == LmcCom::rqtArtists)
         {
            collectionType = LmcCom::toName(queryMenu);
            collectionId = id;
            queryMenu = LmcCom::rqtTracks;
            filters.push_back(lmcCollectionFilter(collectionType, id));
         }
         else if (queryMenu == LmcCom::rqtRadios)
         {
            queryMenu = LmcCom::rqtMusic;
            special = "items";
            filters.push_back("menu:music");
         }
         else if (queryMenu == LmcCom::rqtMusic)
         {
            queryMenu = LmcCom::rqtMusic;
            special = "items";
            filters.push_back("menu:music");
            char* tmp {};
            asprintf(&tmp, "item_id:%s", id.c_str());
            filters.push_back(tmp);
            free(tmp);
         }
      }

      if (queryMenu == LmcCom::rqtNewMusic)
         filters.push_back("sort:new");
      else if (queryMenu == LmcCom::rqtPlaylists)
         filters.push_back("tags:suxE");
      else if (queryMenu == LmcCom::rqtFavorites)
         special = "items";

      std::string title;

      if (queryMenu != LmcCom::rqtUnknown)
      {
         // old by hardcoded enum

         offset = 0;
         tell(eloLmc, "[LMC] Menu query: action '%s', queryMenu '%s' with special '%s'", action.c_str(), LmcCom::toName(queryMenu), special.c_str());
         status = lmc->restQueryRange(LmcCom::toName(queryMenu), 0, maxElements, special.c_str(), &list, total, title, &filters);
      }
      else
      {
         // new by string

         tell(eloLmc, "[LMC] Menu query: action '%s', queryMenuString '%s' with special '%s', offset %d", action.c_str(), queryMenuString.c_str(), special.c_str(), offset);
         status = lmc->restQueryRange(queryMenuString, offset, appPageSize, special.c_str(), &list, total, title, &filters);
      }

      json_t* oMenu {json_object()};
      json_t* oItems {json_array()};
      json_object_set_new(oMenu, "items", oItems);
      json_object_set_new(oMenu, "typeid", json_integer(queryMenu));
      json_object_set_new(oMenu, "offset", json_integer(offset));

      if (queryMenu != LmcCom::rqtUnknown)
         json_object_set_new(oMenu, "type", json_string(LmcCom::toName(queryMenu)));
      else
         json_object_set_new(oMenu, "type", json_string(queryMenuString.c_str()));

      if (!collectionType.empty())
      {
         json_object_set_new(oMenu, "collectionType", json_string(collectionType.c_str()));
         json_object_set_new(oMenu, "collectionId", json_string(collectionId.c_str()));
      }

      if (status == success)
      {
         json_object_set_new(oMenu, "title", json_string(title.c_str()));
         json_object_set_new(oMenu, "total", json_integer(total));

         LmcCom::RangeList::iterator it;

         for (it = list.begin(); it != list.end(); ++it)
         {
            json_t* oItem = json_object();
            json_array_append_new(oItems, oItem);

            json_object_set_new(oItem, "id", json_string((*it).id.c_str()));
            json_object_set_new(oItem, "cmd", json_string((*it).command.c_str()));
            json_object_set_new(oItem, "cmdsp", json_string((*it).commandSpecial.c_str()));
            json_object_set_new(oItem, "name", json_string((*it).content.c_str()));
            json_object_set_new(oItem, "contextMenu", json_boolean((*it).contextMenu));
            json_object_set_new(oItem, "type", json_string((*it).type.c_str()));

            if ((*it).tracknum != na)
               json_object_set_new(oItem, "tracknum", json_integer((*it).tracknum));

            if (!(*it).icon.empty())
            {
               char* tmp {};
               if ((*it).icon.at(0) == '/')
                  asprintf(&tmp, "http://%s:%d%s", lmcHost.c_str(), 9000, (*it).icon.c_str());
               else
                  asprintf(&tmp, "http://%s:%d/%s", lmcHost.c_str(), 9000, (*it).icon.c_str());
               json_object_set_new(oItem, "icon", json_string(lmsImageUrl(tmp).c_str()));
               free(tmp);
            }
         }

         pushOutMessage(oMenu, "lmcmenu", client);

         if (queryMenu != LmcCom::rqtUnknown && total > maxElements)
            tell(eloAlways, "[LMC] Warning: %d more, only maxElements supported", total-maxElements);
      }
   }
   else if (action == "time")
   {
      int percent {getIntFromJson(oObject, "percent", na)};
      int seconds = lmc->getCurrentTrack()->duration / 100.0 * percent;
      char par[50] {};
      tell(eloAlways, "Jump to %d%% (%d seconds)", percent, seconds);
      sprintf(par, "%d", seconds);
      lmc->restQuery("time", {par});
   }
   else if (action == "clearPlaylist")
      lmc->restQuery("playlist", {"clear"});
   else if (action == "remove" && id.length())
      lmc->restQuery("playlist", {"delete", id});
   else if (action == "play" && id.length())
      lmc->restQuery("playlist", {"index", id});   // lmc->track(atoi(id.c_str()));
   else if (action == "play")
      lmc->restQuery(action);
   else if (action == "pause")
      lmc->restQuery(action);
   else if (action == "stop")
      lmc->restQuery(action);
   else if (action == "prevTrack")
      lmc->restQuery("playlist", {"index", "-1"});
   else if (action == "nextTrack")
      lmc->restQuery("playlist", {"index", "+1"});
   else if (action == "repeat")
   {
      // off (0) -> whole playlist (2) -> current track (1) -> off

      int repeat {lmc->getPlayerState()->plRepeat};
      lmc->restQuery("playlist", {"repeat", repeat == 0 ? "2" : repeat == 2 ? "1" : "0"});
   }
   else if (action == "shuffle")
   {
      // the random mix (plugin RandomPlay) refills only an unshuffled playlist

      if (lmc->getPlayerState()->plRandomMix.empty())
         lmc->restQuery("playlist", {"shuffle"}); // modes; 0, 1, 2
   }
   else if (action == "randomTracks")
   {
      lmc->restQuery("playlist", {"shuffle", "0"});
      lmc->restQuery("randomplay", {"tracks"});
   }
   else if (action == "favorite")
   {
      // toggle a track ('id' index in the playlist, without the current one) as favorite
      //   of the LMS (plugin Favorites), shown by all LMS clients

      int idx {id.length() ? atoi(id.c_str()) : -1};

      if (idx >= lmc->getTrackCount())
         return done;

      TrackInfo* track {idx >= 0 ? lmc->getTrack(idx) : lmc->getCurrentTrack()};

      if (track->file.empty())
         return done;

      if (track->favorite)
         lmc->restQuery("favorites", {"delete", "url:" + track->file});
      else
         lmc->restQuery("favorites", {"add", "url:" + track->file, "title:" + track->title, "type:audio"});

      tell(eloLmc, "[LMC] '%s' %s the favorites", track->title.c_str(), track->favorite ? "removed from" : "added to");

      // same url may be in the playlist more than once

      bool favorite {!track->favorite};
      std::string file {track->file};

      for (int i = 0; i < lmc->getTrackCount(); i++)
         if (lmc->getTrack(i)->file == file)
            lmc->getTrack(i)->favorite = favorite;

      lmc->getPlayerState()->favorite = lmc->getCurrentTrack()->favorite;
      lmcUpdates();
   }
   else if (action == "volumeDown")
      lmc->restQuery("mixer", {"volume", "-5"});
   else if (action == "volumeUp")
      lmc->restQuery("mixer", {"volume", "+5"});
   else if (action == "muteToggle")
      lmc->restQuery("mixer", {"muting", "toggle"});
   else if (action == "savePlaylist")
   {
      // save the current playlist (waitlist) as a playlist of the server, an existing
      //   one with the same name will be overwritten

      std::string name {getStringFromJson(oObject, "name", "")};

      if (!name.empty())
      {
         tell(eloLmc, "[LMC] Saving current playlist as '%s'", name.c_str());
         lmc->restQuery("playlist", {"save", name, "silent:1"});
      }
   }
   else if (action == "syncPlayers")
   {
      // 'sync' - attach the players to the current one, 'unsync' - remove them from their group

      const json_t* oSync {getObjectFromJson(oObject, "sync")};
      const json_t* oUnsync {getObjectFromJson(oObject, "unsync")};
      size_t index {0};
      json_t* jMac {};

      json_array_foreach(oUnsync, index, jMac)
      {
         const char* mac {json_string_value(jMac)};

         if (isEmpty(mac))
            continue;

         tell(eloLmc, "[LMC] Unsync player '%s'", mac);
         lmc->restQuery("sync", {"-"}, mac);
      }

      json_array_foreach(oSync, index, jMac)
      {
         const char* mac {json_string_value(jMac)};

         if (isEmpty(mac) || lmcPlayerMac == mac)
            continue;

         tell(eloLmc, "[LMC] Sync player '%s' to '%s'", mac, lmcPlayerMac.c_str());
         lmc->restQuery("sync", {mac});
      }

      lmcUpdates();
   }
   else if (action == "changePlayer")
   {
      const char* mac = getStringFromJson(oObject, "mac");

      if (isEmpty(mac))
         return done;

      lmcExit();
      tell(eloLmc, "[LMC] Changing player to '%s'", mac);
      setConfigItem("lmcPlayerMac", mac);
      lmcInit(true);
   }

   return done;
}
