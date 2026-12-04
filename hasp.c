//***************************************************************************
// Automation Control
// File hasp.c
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 2026 - Jörg Wendel
//***************************************************************************
//
// openHASP panel support
//
//  The pages of the panel are configured in the WEBIF (setup page 'HASP Panel')
//  and stored in the tables 'hasppages' and 'hasppagewidgets'. From this
//  configuration the jsonl objects are generated and sent line by line via
//  MQTT to <haspMqttTopic>/command/jsonl. openHASP forgets objects received
//  via MQTT on reboot, therefore the pages are sent again whenever the panel
//  publishes 'online' on its LWT topic.
//
//  Layout: a page has up to 4 rows, each row its own number of columns (1..3),
//  stored as json array in hasppages.OPTS: {"layout":[3,2]}
//  Slot (hasppagewidgets.POSITION) = row * 10 + column
//
//  Object id scheme per page (index = row * 3 + column):
//    base = 10 + index * 20
//    base     container (obj)     base+1  title label
//    base+2   main object         base+3  value label
//    base+4.. additional objects (scale labels/ticks, level layers, bulb, ...)
//
//***************************************************************************

#include <jansson.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <thread>
#include <filesystem>
#include <curl/curl.h>

#include "lib/json.h"
#include "daemon.h"

//***************************************************************************
// Look (taken from the WEBIF dark theme)
//***************************************************************************

namespace
{
   const int panelWidth {800};
   const int panelHeight {480};
   const int panelMargin {10};
   const int panelGap {10};
   const int maxPages {12};              // HASP_NUM_PAGES of the firmware
   const int maxRows {4};
   const int maxCols {3};
   const int maxLineLength {1900};       // MQTT_MAX_PACKET_SIZE of the firmware is 2048
   const int maxGlyphSize {120};         // FreeType sbit cache stores the advance in 8 bit, glyphs >= 128px vanish

   const char* colorPage {"#000000"};
   const char* colorCard {"#272727"};
   const char* colorText {"#ffffff"};
   const char* colorDim {"#a3a3a3"};
   const char* colorOn {"#059eeb"};
   const char* colorFill {"#2177AD"};
   const char* colorScale {"#cccccc"};
   const char* colorNeedle {"#f08080"};
   const char* colorCritical {"#ff5757"};
   const char* colorBarBg {"#333333"};
   const char* colorPositive {"#4caf50"};

   // openHASP accepts '#rrggbb' and a few color names; the WEBIF stores
   // also 'rgb(...)' values which the panel can't parse

   // the widget colors come from the dashboard settings: '#rrggbb', 'rgb(r, g, b)', 'rgba(...)'
   // or a CSS color name (older settings, e.g. 'green', 'gray'); the panel wants '#rrggbb'

   const std::map<std::string,const char*> cssColors
   {
      { "white", "#ffffff" }, { "black", "#000000" }, { "gray", "#808080" }, { "grey", "#808080" },
      { "silver", "#c0c0c0" }, { "lightgray", "#d3d3d3" }, { "lightgrey", "#d3d3d3" }, { "darkgray", "#a9a9a9" },
      { "darkgrey", "#a9a9a9" }, { "dimgray", "#696969" }, { "dimgrey", "#696969" },
      { "red", "#ff0000" }, { "darkred", "#8b0000" }, { "crimson", "#dc143c" }, { "tomato", "#ff6347" },
      { "orangered", "#ff4500" }, { "coral", "#ff7f50" }, { "salmon", "#fa8072" }, { "pink", "#ffc0cb" },
      { "hotpink", "#ff69b4" }, { "magenta", "#ff00ff" }, { "fuchsia", "#ff00ff" }, { "violet", "#ee82ee" },
      { "purple", "#800080" }, { "indigo", "#4b0082" }, { "blue", "#0000ff" }, { "darkblue", "#00008b" },
      { "navy", "#000080" }, { "royalblue", "#4169e1" }, { "dodgerblue", "#1e90ff" }, { "deepskyblue", "#00bfff" },
      { "skyblue", "#87ceeb" }, { "lightblue", "#add8e6" }, { "steelblue", "#4682b4" }, { "cyan", "#00ffff" },
      { "aqua", "#00ffff" }, { "turquoise", "#40e0d0" }, { "teal", "#008080" }, { "green", "#008000" },
      { "darkgreen", "#006400" }, { "forestgreen", "#228b22" }, { "seagreen", "#2e8b57" }, { "limegreen", "#32cd32" },
      { "lime", "#00ff00" }, { "lightgreen", "#90ee90" }, { "springgreen", "#00ff7f" }, { "olive", "#808000" },
      { "yellow", "#ffff00" }, { "lightyellow", "#ffffe0" }, { "gold", "#ffd700" }, { "khaki", "#f0e68c" },
      { "orange", "#ffa500" }, { "darkorange", "#ff8c00" }, { "brown", "#a52a2a" }, { "maroon", "#800000" },
      { "chocolate", "#d2691e" }, { "tan", "#d2b48c" }, { "wheat", "#f5deb3" }, { "beige", "#f5f5dc" }
   };

   // '#rrggbb' lighter (factor > 1) or darker (factor < 1)

   std::string haspShade(const std::string& color, double factor)
   {
      unsigned r {0}, g {0}, b {0};

      if (sscanf(color.c_str(), "#%02x%02x%02x", &r, &g, &b) != 3)
         return color;

      auto f = [factor](unsigned c) { return (unsigned)std::clamp((int)lround(c * factor + (factor > 1 ? 8 : 0)), 0, 255); };
      char hex[10];
      snprintf(hex, sizeof(hex), "#%02x%02x%02x", f(r), f(g), f(b));

      return hex;
   }

   // MDI symbol and color of the weather icon of OpenWeatherMap ('01d' .. '50n', 'n' = night)

   struct HaspWeatherSymbol { const char* symbol; const char* color; };

   const std::map<std::string,HaspWeatherSymbol>& haspWeatherSymbols()
   {
      static const std::map<std::string,HaspWeatherSymbol> symbols
      {
         { "01d", { "weather-sunny", "#ffc107" } },          { "01n", { "weather-night", "#b0bec5" } },
         { "02d", { "weather-partly-cloudy", "#ffd54f" } },  { "02n", { "weather-night-partly-cloudy", "#b0bec5" } },
         { "03d", { "weather-cloudy", "#cfd8dc" } },         { "03n", { "weather-cloudy", "#cfd8dc" } },
         { "04d", { "weather-cloudy", "#90a4ae" } },         { "04n", { "weather-cloudy", "#90a4ae" } },
         { "09d", { "weather-pouring", "#4fc3f7" } },        { "09n", { "weather-pouring", "#4fc3f7" } },
         { "10d", { "weather-partly-rainy", "#4fc3f7" } },   { "10n", { "weather-rainy", "#4fc3f7" } },
         { "11d", { "weather-lightning-rainy", "#ffd54f" } }, { "11n", { "weather-lightning-rainy", "#ffd54f" } },
         { "13d", { "weather-snowy", "#ffffff" } },          { "13n", { "weather-snowy", "#ffffff" } },
         { "50d", { "weather-fog", "#9e9e9e" } },            { "50n", { "weather-fog", "#9e9e9e" } }
      };

      return symbols;
   }

   HaspWeatherSymbol haspWeatherSymbol(const std::string& icon)
   {
      auto it = haspWeatherSymbols().find(icon);
      return it != haspWeatherSymbols().end() ? it->second : HaspWeatherSymbol { "weather-cloudy", "#cfd8dc" };
   }

   // small MDI symbol in front of the card title, by the unit of the sensor (widgets without an own symbol)

   std::string haspValueText(const std::string& value, const char* unit)
   {
      if (isEmpty(unit))
         return value;

      return value + " " + colorDim + " " + unit + "#";        // '#a3a3a3 °C#' -> unit in grey
   }

   const char* haspTitleSymbol(const char* unit)
   {
      static const std::map<std::string,const char*> symbols
      {
         { "°C", "thermometer" }, { "°F", "thermometer" }, { "W", "flash" }, { "kW", "flash" },
         { "kWh", "lightning-bolt" }, { "Wh", "lightning-bolt" }, { "hPa", "gauge" }, { "A", "current-ac" },
         { "V", "sine-wave" }, { "m/s", "weather-windy" }, { "km/h", "speedometer" }, { "l", "water" },
         { "lx", "brightness-5" }, { "ppm", "molecule-co2" }
      };

      auto it = symbols.find(isEmpty(unit) ? "" : unit);

      return it != symbols.end() ? it->second : nullptr;
   }

   std::string haspColor(const char* color, const char* def)
   {
      if (isEmpty(color))
         return def;

      if (color[0] == '#')
         return color;

      int r {0}, g {0}, b {0};
      float a {0};

      if (sscanf(color, "rgb(%d, %d, %d)", &r, &g, &b) == 3 || sscanf(color, "rgb(%d,%d,%d)", &r, &g, &b) == 3
          || sscanf(color, "rgba(%d, %d, %d, %f)", &r, &g, &b, &a) == 4 || sscanf(color, "rgba(%d,%d,%d,%f)", &r, &g, &b, &a) == 4)
      {
         char hex[10];
         snprintf(hex, sizeof(hex), "#%02x%02x%02x", r & 0xff, g & 0xff, b & 0xff);
         return hex;
      }

      std::string name {color};
      std::transform(name.begin(), name.end(), name.begin(), ::tolower);

      auto it = cssColors.find(name);

      if (it != cssColors.end())
         return it->second;

      tell(eloDetail, "HASP: Unknown color '%s', using default", color);

      return def;
   }

   json_t* haspObj(int page, int id, const char* obj, int parentId, int x, int y, int w, int h)
   {
      json_t* j {json_object()};

      json_object_set_new(j, "page", json_integer(page));
      json_object_set_new(j, "id", json_integer(id));

      if (parentId)
         json_object_set_new(j, "parentid", json_integer(parentId));

      json_object_set_new(j, "obj", json_string(obj));
      json_object_set_new(j, "x", json_integer(x));
      json_object_set_new(j, "y", json_integer(y));
      json_object_set_new(j, "w", json_integer(w));
      json_object_set_new(j, "h", json_integer(h));

      return j;
   }

   json_t* haspLabel(int page, int id, int parentId, int x, int y, int w, int h,
                     const char* text, int font, const char* color, const char* align = nullptr)
   {
      json_t* j {haspObj(page, id, "label", parentId, x, y, w, h)};

      json_object_set_new(j, "text", json_string(text));
      json_object_set_new(j, "text_font", json_integer(font));
      json_object_set_new(j, "text_color", json_string(color));
      json_object_set_new(j, "click", json_false());

      if (align)
         json_object_set_new(j, "align", json_string(align));

      return j;
   }

   // activity ring: spinner (arc turning once per 2 s) in a square box, hidden until the sensor is 'on'

   json_t* haspSpinner(int page, int id, int parentId, int x, int y, int size, bool small, const char* color)
   {
      json_t* j {haspObj(page, id, "spinner", parentId, x, y, size, size)};

      json_object_set_new(j, "speed", json_integer(2000));          // ms per turn
      json_object_set_new(j, "angle", json_integer(90));            // arc length in degrees
      json_object_set_new(j, "line_width", json_integer(small ? 3 : 4));
      json_object_set_new(j, "line_color", json_string("#3a3a3a"));  // the background ring
      json_object_set_new(j, "line_width10", json_integer(small ? 3 : 4));
      json_object_set_new(j, "line_color10", json_string(color));
      json_object_set_new(j, "line_rounded10", json_integer(1));
      json_object_set_new(j, "bg_opa", json_integer(0));
      json_object_set_new(j, "border_width", json_integer(0));
      json_object_set_new(j, "click", json_false());
      json_object_set_new(j, "hidden", json_integer(1));

      return j;
   }

   void utf8Append(std::string& out, uint32_t cp)
   {
      if (cp < 0x80)
         out += (char)cp;
      else if (cp < 0x800)
      {
         out += (char)(0xC0 | (cp >> 6));
         out += (char)(0x80 | (cp & 0x3F));
      }
      else if (cp < 0x10000)
      {
         out += (char)(0xE0 | (cp >> 12));
         out += (char)(0x80 | ((cp >> 6) & 0x3F));
         out += (char)(0x80 | (cp & 0x3F));
      }
      else
      {
         out += (char)(0xF0 | (cp >> 18));
         out += (char)(0x80 | ((cp >> 12) & 0x3F));
         out += (char)(0x80 | ((cp >> 6) & 0x3F));
         out += (char)(0x80 | (cp & 0x3F));
      }
   }
}

//***************************************************************************
// Widget Types
//***************************************************************************

const char* HomeCtl::haspWidgetTypeNames[] =
{
   "",
   "Meter",
   "MeterLevel",
   "Value",
   "Text",
   "Symbol",
   "SymbolValue",
   "Time",
   "Level",
   "Choice",
   "Balance",
   "Timer",
   "Weather",
   nullptr
};

int HomeCtl::haspWidgetTypes2Json(json_t* obj)
{
   // the options use the dashboard widget type ids (the WEBIF dialog depends on them),
   // 'Timer' exists only here; mapped to HaspWidgetType by haspTypeOfDashboardType()

   json_object_set_new(obj, "Symbol", json_integer(wtSymbol));
   json_object_set_new(obj, "SymbolValue", json_integer(wtSymbolValue));
   json_object_set_new(obj, "Value", json_integer(wtValue));
   json_object_set_new(obj, "Text", json_integer(wtText));
   json_object_set_new(obj, "Meter", json_integer(wtMeter));          // same names and ids as the dashboard
   json_object_set_new(obj, "MeterLevel", json_integer(wtMeterLevel));
   json_object_set_new(obj, "Time", json_integer(wtTime));
   json_object_set_new(obj, "Level", json_integer(wtLevel));
   json_object_set_new(obj, "Choice", json_integer(wtChoice));
   json_object_set_new(obj, "Balance", json_integer(wtBalance));
   json_object_set_new(obj, "Timer", json_integer(wtTimer));
   json_object_set_new(obj, "Weather", json_integer(wtWeather));

   return done;
}

// map the WEBIF dashboard widget type to the panel widget type
//  (keep in sync with haspTypeOfDashboardType() in htdocs/hasp.js)

HomeCtl::HaspWidgetType HomeCtl::haspTypeOfDashboardType(int dashboardWidgetType)
{
   switch (dashboardWidgetType)
   {
      case wtSymbol:        return hwtSymbol;
      case wtSpecialSymbol: return hwtSymbol;
      case wtGauge:         return hwtMeter;
      case wtMeter:         return hwtMeter;
      case wtMeterLevel:    return hwtMeterLevel;
      case wtChartBar:      return hwtMeterLevel;
      case wtText:          return hwtText;
      case wtPlainText:     return hwtText;
      case wtChoice:        return hwtChoice;
      case wtTime:          return hwtTime;
      case wtSymbolValue:   return hwtSymbolValue;
      case wtSymbolText:    return hwtSymbolValue;
      case wtLevel:     return hwtLevel;
      case wtBalance:   return hwtBalance;
      case wtTimer:     return hwtTimer;
      case wtWeather:   return hwtWeather;
      default:              return hwtValue;
   }
}

//***************************************************************************
// Layout
//   {"layout":[3,2]} -> columns per row; fallback to the rows/cols columns
//***************************************************************************

// option 'cardColor' of the page (hasppages.OPTS: {"layout":[3,2],"cardColor":"#272727"}), empty = default

std::string HomeCtl::haspCardColorOf(const char* opts)
{
   json_t* jOpts {isEmpty(opts) ? nullptr : jsonLoad(opts, 0, true)};
   std::string color {jOpts ? getStringFromJson(jOpts, "cardColor", "") : ""};

   if (jOpts)
      json_decref(jOpts);

   unsigned r, g, b;

   return sscanf(color.c_str(), "#%02x%02x%02x", &r, &g, &b) == 3 ? color : "";
}

std::vector<int> HomeCtl::haspLayoutOf(const char* opts, int rows, int cols)
{
   std::vector<int> layout;
   json_t* jOpts {isEmpty(opts) ? nullptr : jsonLoad(opts, 0, true)};
   const json_t* jLayout {jOpts ? json_object_get(jOpts, "layout") : nullptr};

   if (jLayout && json_is_array(jLayout))
   {
      size_t index {0};
      const json_t* jCols {};

      json_array_foreach(jLayout, index, jCols)
      {
         if ((int)layout.size() >= maxRows)
            break;

         layout.push_back(std::clamp((int)json_integer_value(jCols), 1, maxCols));
      }
   }

   if (jOpts)
      json_decref(jOpts);

   if (layout.empty())
   {
      rows = std::clamp(rows, 1, maxRows);
      cols = std::clamp(cols, 1, maxCols);

      for (int r = 0; r < rows; r++)
         layout.push_back(cols);
   }

   return layout;
}

//***************************************************************************
// MDI Codepoints
//   parsed from the MDI css of the WEBIF, so the panel uses exactly the
//   same icon set (the complete MDI font has to be uploaded to the panel
//   as /mdi.ttf, see openHASP/README.md)
//***************************************************************************

int HomeCtl::haspLoadMdiCodepoints()
{
   if (!mdiCodepoints.empty())
      return done;

   char* path {};
   asprintf(&path, "%s/mds/css/materialdesignicons.min.css", httpPath);
   std::ifstream file(path);

   if (!file.is_open())
   {
      tell(eloAlways, "Error: HASP: Can't open '%s' for MDI codepoint lookup", path);
      free(path);
      return fail;
   }

   std::stringstream buffer;
   buffer << file.rdbuf();
   std::string css {buffer.str()};

   // pattern: .mdi-fridge-variant-outline::before{content:"\F15F9"}

   size_t pos {0};

   while ((pos = css.find(".mdi-", pos)) != std::string::npos)
   {
      pos += 5;
      size_t end {css.find_first_of(":,{ ", pos)};

      if (end == std::string::npos)
         break;

      std::string name {css.substr(pos, end-pos)};
      size_t c {css.find("content:\"\\", end)};
      size_t brace {css.find('}', end)};

      if (c == std::string::npos || brace == std::string::npos || c > brace)
         continue;

      c += 10;
      size_t q {css.find('"', c)};

      if (q == std::string::npos)
         break;

      mdiCodepoints[name] = strtoul(css.substr(c, q-c).c_str(), nullptr, 16);
      pos = brace;
   }

   tell(eloDetail, "HASP: Loaded %zu MDI codepoints from '%s'", mdiCodepoints.size(), path);
   free(path);

   return done;
}

//***************************************************************************
// MDI Glyph Bounds
//   the drawn area of a glyph (em units, y up from the baseline) from the glyf table of
//   the MDI TTF, for the Level widget: the fill refers to the drawn height of the symbol,
//   not to the glyph cell (a drop fills only ~75 % of its cell). All glyphs advance 1 em.
//***************************************************************************

namespace
{
   struct MdiBounds { double xMin {0}; double yMin {0}; double xMax {0}; double yMax {0}; };

   std::map<uint32_t,MdiBounds> mdiBounds;
   double mdiAscender {0.875};       // hhea ascender [em], the text top is this above the baseline
   bool mdiBoundsLoaded {false};

   uint16_t be16(const unsigned char* p) { return (p[0] << 8) | p[1]; }
   uint32_t be32(const unsigned char* p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

   bool loadMdiBounds(const char* httpPath)
   {
      if (mdiBoundsLoaded)
         return !mdiBounds.empty();

      mdiBoundsLoaded = true;

      char* path {};
      asprintf(&path, "%s/mds/fonts/materialdesignicons-webfont.ttf", httpPath);
      std::ifstream file(path, std::ios::binary);

      if (!file.is_open())
      {
         tell(eloAlways, "Error: HASP: Can't open '%s' for the glyph bounds", path);
         free(path);
         return false;
      }

      std::string data {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      const unsigned char* d {(const unsigned char*)data.data()};
      size_t len {data.size()};
      std::map<std::string,std::pair<uint32_t,uint32_t>> tables;   // tag -> offset, length

      if (len < 12)
      {
         free(path);
         return false;
      }

      uint16_t numTables {be16(d + 4)};

      for (uint16_t i = 0; i < numTables && 12 + 16 * (size_t)i + 16 <= len; i++)
      {
         const unsigned char* r {d + 12 + 16 * i};
         tables[std::string((const char*)r, 4)] = { be32(r + 8), be32(r + 12) };
      }

      for (const char* tag : { "head", "hhea", "cmap", "loca", "glyf" })
      {
         if (!tables.count(tag) || tables[tag].first + tables[tag].second > len)
         {
            tell(eloAlways, "Error: HASP: Table '%s' missing in '%s'", tag, path);
            free(path);
            return false;
         }
      }

      uint32_t head {tables["head"].first};
      double unitsPerEm {(double)be16(d + head + 18)};
      bool longLoca {(int16_t)be16(d + head + 50) != 0};
      uint32_t hhea {tables["hhea"].first};
      mdiAscender = (int16_t)be16(d + hhea + 4) / unitsPerEm;

      uint32_t loca {tables["loca"].first};
      uint32_t locaLen {tables["loca"].second};
      uint32_t glyf {tables["glyf"].first};
      uint32_t glyfLen {tables["glyf"].second};

      auto boundsOf = [&](uint32_t gid, MdiBounds& b) -> bool
      {
         uint32_t a {0}, e {0};

         if (longLoca)
         {
            if ((gid + 1) * 4 + 4 > locaLen) return false;
            a = be32(d + loca + gid * 4);
            e = be32(d + loca + gid * 4 + 4);
         }
         else
         {
            if ((gid + 1) * 2 + 2 > locaLen) return false;
            a = be16(d + loca + gid * 2) * 2;
            e = be16(d + loca + gid * 2 + 2) * 2;
         }

         if (e <= a || e - a < 10 || e > glyfLen)
            return false;

         const unsigned char* g {d + glyf + a};
         const unsigned char* gEnd {d + glyf + e};
         int16_t contours {(int16_t)be16(g)};

         // the bbox of the glyph header is not reliable in this font (xMin 0 and the same xMax for
         // many glyphs), so the extents are taken from the outline points of the simple glyphs;
         // the header is the fallback for composite glyphs

         b.xMin = (int16_t)be16(g + 2) / unitsPerEm;
         b.yMin = (int16_t)be16(g + 4) / unitsPerEm;
         b.xMax = (int16_t)be16(g + 6) / unitsPerEm;
         b.yMax = (int16_t)be16(g + 8) / unitsPerEm;

         if (contours <= 0)
            return true;

         const unsigned char* p {g + 10};

         if (p + 2 * contours + 2 > gEnd)
            return true;

         uint16_t points {(uint16_t)(be16(p + 2 * (contours - 1)) + 1)};
         p += 2 * contours;
         p += 2 + be16(p);                          // instructions

         std::vector<uint8_t> flags;

         while (flags.size() < points && p < gEnd)
         {
            uint8_t f {*p++};
            flags.push_back(f);

            if ((f & 0x08) && p < gEnd)
            {
               uint8_t repeat {*p++};

               for (uint8_t r = 0; r < repeat && flags.size() < points; r++)
                  flags.push_back(f);
            }
         }

         if (flags.size() < points)
            return true;

         int v {0};
         int xMin {INT_MAX}, xMax {INT_MIN}, yMin {INT_MAX}, yMax {INT_MIN};

         for (uint8_t f : flags)                    // x coordinates (deltas)
         {
            if (f & 0x02)
            {
               if (p >= gEnd) return true;
               v += (f & 0x10) ? *p : -(int)*p;
               p++;
            }
            else if (!(f & 0x10))
            {
               if (p + 2 > gEnd) return true;
               v += (int16_t)be16(p);
               p += 2;
            }

            xMin = std::min(xMin, v);
            xMax = std::max(xMax, v);
         }

         v = 0;

         for (uint8_t f : flags)                    // y coordinates (deltas)
         {
            if (f & 0x04)
            {
               if (p >= gEnd) return true;
               v += (f & 0x20) ? *p : -(int)*p;
               p++;
            }
            else if (!(f & 0x20))
            {
               if (p + 2 > gEnd) return true;
               v += (int16_t)be16(p);
               p += 2;
            }

            yMin = std::min(yMin, v);
            yMax = std::max(yMax, v);
         }

         b.xMin = xMin / unitsPerEm;
         b.yMin = yMin / unitsPerEm;
         b.xMax = xMax / unitsPerEm;
         b.yMax = yMax / unitsPerEm;

         return true;
      };

      // cmap format 12 (the MDI codepoints are above U+FFFF)

      uint32_t cmap {tables["cmap"].first};
      uint16_t subTables {be16(d + cmap + 2)};

      for (uint16_t i = 0; i < subTables; i++)
      {
         uint32_t sub {cmap + be32(d + cmap + 4 + 8 * i + 4)};

         if (sub + 16 > len || be16(d + sub) != 12)
            continue;

         uint32_t groups {be32(d + sub + 12)};

         for (uint32_t gr = 0; gr < groups && sub + 16 + 12 * (size_t)gr + 12 <= len; gr++)
         {
            const unsigned char* r {d + sub + 16 + 12 * gr};
            uint32_t start {be32(r)}, end {be32(r + 4)}, gid {be32(r + 8)};

            for (uint32_t cp = start; cp <= end && cp - start < 0x10000; cp++)
            {
               MdiBounds b;

               if (boundsOf(gid + (cp - start), b))
                  mdiBounds[cp] = b;
            }
         }
      }

      tell(eloDetail, "HASP: Loaded the bounds of %zu MDI glyphs from '%s' (ascender %.3f em)", mdiBounds.size(), path, mdiAscender);
      free(path);

      return !mdiBounds.empty();
   }
}

//***************************************************************************
// MDI Char
//   symbol like 'mdi:mdi-fridge-outline', 'mdi-fridge-outline' or 'fridge-outline'
//   returns the UTF-8 encoded codepoint for the panel text
//***************************************************************************

std::string HomeCtl::haspMdiName(const char* symbol)
{
   std::string name {symbol ? symbol : ""};

   if (name.rfind("mdi:", 0) == 0)
      name.erase(0, 4);

   if (name.rfind("mdi-", 0) == 0)
      name.erase(0, 4);

   return name;
}

bool HomeCtl::haspMdiExists(const std::string& name)
{
   haspLoadMdiCodepoints();
   return !name.empty() && mdiCodepoints.count(name);
}

std::string HomeCtl::haspMdiChar(const char* symbol)
{
   std::string name {haspMdiName(symbol)};
   std::string out;

   haspLoadMdiCodepoints();

   auto it = mdiCodepoints.find(name);

   if (it == mdiCodepoints.end())
   {
      if (!name.empty())
         tell(eloDetail, "HASP: Unknown MDI symbol '%s', using default", symbol);

      it = mdiCodepoints.find("help-circle-outline");
   }

   if (it != mdiCodepoints.end())
   {
      utf8Append(out, it->second);
      haspUsedCodepoints.insert(it->second);     // the font for the panel gets only these, see haspUploadThread()
   }

   return out;
}

//***************************************************************************
// Widget Defaults
//   1. the same defaults as used for new dashboard widgets (valuefacts)
//   2. overlayed by the options of the widget on the dashboard, if the
//      sensor is configured on one (first found), incl. the mapped widget type
//***************************************************************************

json_t* HomeCtl::haspWidgetDefaults(const char* type, long address)
{
   json_t* jDefaults {json_object()};

   tableValueFacts->clear();
   tableValueFacts->setValue("TYPE", type);
   tableValueFacts->setValue("ADDRESS", address);

   if (!tableValueFacts->find())
   {
      if (strcmp(type, "TIME") == 0)
      {
         json_object_set_new(jDefaults, "title", json_string("Uhrzeit"));
         json_object_set_new(jDefaults, "widgettype", json_integer(wtTime));
         return jDefaults;
      }

      if (strcmp(type, "WEATHER") == 0)  // title empty -> the place of the forecast
      {
         json_object_set_new(jDefaults, "title", json_string(""));
         json_object_set_new(jDefaults, "widgettype", json_integer(wtWeather));
         return jDefaults;
      }

      if (strcmp(type, "TIMER") == 0)
      {
         json_object_set_new(jDefaults, "title", json_string("Timer"));
         json_object_set_new(jDefaults, "widgettype", json_integer(wtTimer));
         json_object_set_new(jDefaults, "minutes", json_integer(10));
         return jDefaults;
      }

      tell(eloDetail, "HASP: No valuefact for '%s:0x%02lx'", type, address);
      json_object_set_new(jDefaults, "title", json_string(type));
      json_object_set_new(jDefaults, "widgettype", json_integer(wtValue));
      return jDefaults;
   }

   const char* title {!tableValueFacts->getValue("USRTITLE")->isEmpty() ? tableValueFacts->getStrValue("USRTITLE") : tableValueFacts->getStrValue("TITLE")};

   widgetDefaults2Json(jDefaults, tableValueFacts->getStrValue("TYPE"),
                       tableValueFacts->getStrValue("UNIT"), title,
                       tableValueFacts->getIntValue("ADDRESS"));

   json_t* jParameters {jsonLoad(tableValueFacts->getStrValue("PARAMETER"), 0, true)};

   if (jParameters)
   {
      const char* paramId {};
      json_t* jParam {};

      json_object_foreach(jParameters, paramId, jParam)
      {
         if (!json_is_null(jParam))
            json_object_set(jDefaults, paramId, jParam);
      }

      json_decref(jParameters);
   }

   json_object_set_new(jDefaults, "title", json_string(title));
   tableValueFacts->reset();

   // overlay with the dashboard widget of this sensor (if any)

   bool found {false};
   tableDashboards->clear();

   for (bool f = selectDashboards->find(); f && !found; f = selectDashboards->fetch())
   {
      tableDashboardWidgets->clear();
      tableDashboardWidgets->setValue("DASHBOARDID", tableDashboards->getIntValue("ID"));

      for (bool w = selectDashboardWidgetsFor->find(); w && !found; w = selectDashboardWidgetsFor->fetch())
      {
         if (strcmp(tableDashboardWidgets->getStrValue("TYPE"), type) != 0 || tableDashboardWidgets->getIntValue("ADDRESS") != address)
            continue;

         json_t* jDashOpts {jsonLoad(tableDashboardWidgets->getStrValue("WIDGETOPTS"), 0, true)};

         if (jDashOpts)
         {
            const char* optId {};
            json_t* jOpt {};

            json_object_foreach(jDashOpts, optId, jOpt)
            {
               if (json_is_null(jOpt))
                  continue;

               if (json_is_string(jOpt) && isEmpty(json_string_value(jOpt)))
                  continue;                   // empty strings (e.g. title) don't override the defaults

               json_object_set(jDefaults, optId, jOpt);
            }

            json_decref(jDashOpts);
            found = true;
         }
      }

      selectDashboardWidgetsFor->freeResult();
   }

   selectDashboards->freeResult();

   return jDefaults;
}

//***************************************************************************
// Hasp Pages 2 Json
//   { "pages": { "<id>": { title, order, layout: [3,2], widgets: { "<pos>": { key, ...opts } } } },
//     "widgettypes": { "Meter": 1, ... }, "topic": "hasp/plates" }
//***************************************************************************

int HomeCtl::haspPages2Json(json_t* obj)
{
   json_t* oPages {json_object()};
   json_object_set_new(obj, "pages", oPages);
   json_object_set_new(obj, "ip", json_string(haspPanelIp.c_str()));
   json_object_set_new(obj, "fontOutdated", json_boolean(haspFontOutdated()));

   json_t* oFiles {json_array()};                          // for the confirmation of 'Dateien hochladen'
   json_object_set_new(obj, "uploadFiles", oFiles);

   for (const auto& f : haspUploadFileList())
      json_array_append_new(oFiles, json_string(f.second.substr(1).c_str()));

   tableHaspPages->clear();

   for (bool f = selectHaspPages->find(); f; f = selectHaspPages->fetch())
   {
      json_t* oPage {json_object()};
      char* tmp {};

      asprintf(&tmp, "%ld", tableHaspPages->getIntValue("ID"));
      json_object_set_new(oPages, tmp, oPage);
      free(tmp);

      json_object_set_new(oPage, "title", json_string(tableHaspPages->getStrValue("TITLE")));
      json_object_set_new(oPage, "order", json_integer(tableHaspPages->getIntValue("ORDER")));
      json_object_set_new(oPage, "cardColor", json_string(haspCardColorOf(tableHaspPages->getStrValue("OPTS")).c_str()));

      json_t* oLayout {json_array()};

      for (int cols : haspLayoutOf(tableHaspPages->getStrValue("OPTS"), tableHaspPages->getIntValue("ROWS"), tableHaspPages->getIntValue("COLUMNS")))
         json_array_append_new(oLayout, json_integer(cols));

      json_object_set_new(oPage, "layout", oLayout);

      json_t* oWidgets {json_object()};
      json_object_set_new(oPage, "widgets", oWidgets);

      tableHaspPageWidgets->clear();
      tableHaspPageWidgets->setValue("PAGEID", tableHaspPages->getIntValue("ID"));

      for (bool w = selectHaspPageWidgetsFor->find(); w; w = selectHaspPageWidgetsFor->fetch())
      {
         json_t* oWidget {jsonLoad(tableHaspPageWidgets->getStrValue("WIDGETOPTS"), 0, true)};

         if (!oWidget)
            oWidget = json_object();

         char* key {};
         asprintf(&key, "%s:0x%02lx", tableHaspPageWidgets->getStrValue("TYPE"), tableHaspPageWidgets->getIntValue("ADDRESS"));
         json_object_set_new(oWidget, "key", json_string(key));
         free(key);

         asprintf(&tmp, "%ld", tableHaspPageWidgets->getIntValue("POSITION"));
         json_object_set_new(oWidgets, tmp, oWidget);
         free(tmp);
      }

      selectHaspPageWidgetsFor->freeResult();
   }

   selectHaspPages->freeResult();

   json_t* oTypes {json_object()};
   haspWidgetTypes2Json(oTypes);
   json_object_set_new(obj, "widgettypes", oTypes);
   json_object_set_new(obj, "topic", json_string(haspMqttTopic.c_str()));

   int idleShort {0};
   int idleLong {0};

   getConfigItem("haspIdleShort", idleShort, 0);
   getConfigItem("haspIdleLong", idleLong, 0);
   json_object_set_new(obj, "idleShort", json_integer(idleShort));
   json_object_set_new(obj, "idleLong", json_integer(idleLong));

   int homeAfter {0};
   getConfigItem("haspHomeAfter", homeAfter, 0);
   json_object_set_new(obj, "homeAfter", json_integer(homeAfter));

   haspStatus2Json(obj);

   return done;
}

//***************************************************************************
// Hasp Status to Json
//   memory of the panel (last statusupdate) and its last warnings / errors,
//   with 'hasppages' and as event 'haspstatus' on each update
//***************************************************************************

void HomeCtl::haspStatus2Json(json_t* obj)
{
   // alive: LWT of the panel (online / offline), missing = not known yet

   if (haspOnline != na)
   {
      json_object_set_new(obj, "online", json_boolean(haspOnline == 1));
      json_object_set_new(obj, "onlineChangedAt", json_integer(haspOnlineChangedAt));
   }

   if (!haspIdleState.empty())
      json_object_set_new(obj, "idle", json_string(haspIdleState.c_str()));

   json_t* oMemory {json_object()};
   json_object_set_new(obj, "memory", oMemory);

   if (haspMemory.at)
   {
      json_object_set_new(oMemory, "at", json_integer(haspMemory.at));

      auto addValue = [oMemory](const char* name, long value) {
         if (value != na)
            json_object_set_new(oMemory, name, json_integer(value));
      };

      addValue("heapFree", haspMemory.heapFree);
      addValue("heapFrag", haspMemory.heapFrag);
      addValue("heapMaxBlock", haspMemory.heapMaxBlock);
      addValue("psramFree", haspMemory.psramFree);
      addValue("psramSize", haspMemory.psramSize);
      addValue("uptime", haspMemory.uptime);
   }

   json_t* oLog {json_array()};
   json_object_set_new(obj, "log", oLog);

   for (const auto& entry : haspLog)
   {
      json_t* oEntry {json_object()};
      json_object_set_new(oEntry, "time", json_integer(entry.time));
      json_object_set_new(oEntry, "level", json_string(entry.level.c_str()));
      json_object_set_new(oEntry, "tag", json_string(entry.tag.c_str()));
      json_object_set_new(oEntry, "text", json_string(entry.text.c_str()));
      json_array_append_new(oLog, oEntry);
   }
}

//***************************************************************************
// Perform Hasp Pages (WEBIF request)
//   { "action": "send" } -> send pages to the panel
//   { "action": "upload" } -> upload the scripts and the MDI font to the panel
//   otherwise the configuration is sent to the client
//***************************************************************************

int HomeCtl::performHaspPages(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "")};

   if (action == "send")
   {
      int status {haspSendPages()};

      if (status == success)
      {
         haspPagesSentClient = client;     // messages of the panel while it builds the pages -> this client
         return replyResult(success, client, "Seiten an das Panel gesendet");
      }

      return replyResult(fail, client, "%s", status == ignore ? "HASP Panel nicht konfiguriert (haspMqttTopic)" : "Senden fehlgeschlagen, MQTT nicht verbunden?");
   }

   if (action == "status")      // the WEBIF needs the IP of the panel (screenshot) and it is not known yet
   {
      haspPublish("statusupdate", "");
      return replyResult(success, client, "Status beim Panel angefordert, bitte die Seite neu laden und erneut versuchen");
   }

   if (action == "wake" || action == "reboot")
   {
      // 'idle off': wakes the panel and restarts its idle cycle (dim / off); 'reboot' restarts the
      // panel, it reports online afterwards and the pages are sent again automatically

      int status {action == "wake" ? haspPublish("idle", "off") : haspPublish("reboot", "")};

      if (status == success)
         return replyResult(success, client, "%s", action == "wake" ? "Panel geweckt" : "Neustart an das Panel gesendet, die Seiten werden nach dem Start automatisch neu gesendet");

      return replyResult(fail, client, "%s", status == ignore ? "HASP Panel nicht konfiguriert (haspMqttTopic)" : "Senden fehlgeschlagen, MQTT nicht verbunden?");
   }

   if (action == "upload")
      return haspUploadFiles(client);

   if (action == "statusupdate")         // the answer of the panel comes as event 'haspstatus'
      return haspPublish("statusupdate", "");

   if (action == "clearlog")
   {
      haspLog.clear();

      json_t* oJson {json_object()};
      haspStatus2Json(oJson);
      pushOutMessage(oJson, "haspstatus");

      return done;
   }

   json_t* oJson {json_object()};
   haspPages2Json(oJson);
   pushOutMessage(oJson, "hasppages", client);

   haspPublish("statusupdate", "");      // current memory values for the page (event 'haspstatus')

   return done;
}

//***************************************************************************
// Upload Files to the Panel (WEBIF button 'Dateien hochladen')
//   the scripts <confDir>/hasp/*.cmd (idle_short/_long/_off, installed by
//   'make install' with the make switch HASP) and the MDI font as /mdi.ttf
//   via the web editor of the panel (multipart POST to http://<ip>/edit).
//   The font is a subset of the WEBIF font with the symbols of the pages
//   only (python3 -m fontTools.subset, package python3-fonttools): with the complete font (1.3 MB,
//   7447 symbols) the panel runs out of memory ('MQTT RCV: Out of memory').
//   After a change of the symbols it has to be uploaded again. Runs in a thread (the font has ~1.3 MB), the result
//   is reported by haspCheckUpload(), afterwards the panel is rebooted to
//   load the font (the pages are sent again when it is online).
//   The backlight is off during the upload: writing the flash blocks the
//   PSRAM framebuffer of the RGB display, the picture flickers heavily
//***************************************************************************

//***************************************************************************
// Font Outdated
//   the pages use MDI symbols which are not in the font uploaded last
//   (config 'haspFontCodepoints', written after a successful upload)
//***************************************************************************

bool HomeCtl::haspFontOutdated()
{
   if (haspUsedCodepoints.empty())
      return false;                      // pages not built yet (e.g. right after the start)

   std::string stored;
   getConfigItem("haspFontCodepoints", stored, "");
   std::set<uint32_t> uploaded;

   for (const auto& hex : split(stored, ','))
      if (!hex.empty())
         uploaded.insert((uint32_t)strtoul(hex.c_str(), nullptr, 16));

   return !std::includes(uploaded.begin(), uploaded.end(), haspUsedCodepoints.begin(), haspUsedCodepoints.end());
}

std::vector<std::pair<std::string,std::string>> HomeCtl::haspUploadFileList()
{
   std::vector<std::pair<std::string,std::string>> files;    // local path, name on the panel
   std::error_code ec;

   for (const auto& entry : std::filesystem::directory_iterator(std::string(confDir) + "/hasp", ec))
   {
      if (entry.is_regular_file() && entry.path().extension() == ".cmd")
         files.emplace_back(entry.path().string(), "/" + entry.path().filename().string());
   }

   std::sort(files.begin(), files.end());

   std::string font {std::string(httpPath) + "/mds/fonts/materialdesignicons-webfont.ttf"};

   if (fileExists(font.c_str()))
      files.emplace_back(font, "/mdi.ttf");

   return files;
}

int HomeCtl::haspUploadFiles(long client)
{
   if (haspMqttTopic.empty())
      return replyResult(fail, client, "HASP Panel nicht konfiguriert (haspMqttTopic)");

   if (haspUpload.active)
      return replyResult(fail, client, "Upload an das Panel läuft bereits");

   if (haspPanelIp.empty())
   {
      haspPublish("statusupdate", "");
      return replyResult(fail, client, "IP des Panels noch nicht bekannt, Status angefordert - bitte gleich erneut versuchen");
   }

   auto files {haspUploadFileList()};

   if (files.empty())
      return replyResult(fail, client, "Keine Dateien gefunden (%s/hasp/*.cmd, %s/mds/fonts/materialdesignicons-webfont.ttf)", confDir, httpPath);

   if (haspUsedCodepoints.empty())
      haspSendPages();                   // the codepoints are collected while the pages are built

   haspUpload.active = true;
   haspUpload.done = false;
   haspUpload.client = client;

   haspPublish("backlight", "off");      // hide the flicker while the flash is written

   try
   {
      haspUpload.codepoints = haspUsedCodepoints;
      std::thread(&HomeCtl::haspUploadThread, this, haspPanelIp, files, haspUsedCodepoints).detach();
   }
   catch (const std::system_error& e)
   {
      haspUpload.active = false;
      haspPublish("idle", "off");        // display on again
      return replyResult(fail, client, "Upload Thread konnte nicht gestartet werden");
   }

   std::string names;

   for (const auto& f : files)
      names += (names.empty() ? "" : ", ") + f.second.substr(1);

   return replyResult(success, client, "Upload an %s gestartet: %s ...", haspPanelIp.c_str(), names.c_str());
}

void HomeCtl::haspUploadThread(std::string ip, std::vector<std::pair<std::string,std::string>> files, std::set<uint32_t> codepoints)
{
   std::string url {"http://" + ip + "/edit"};
   std::string failed;
   std::string uploaded;
   std::string subset {"/tmp/" TARGET "-hasp-mdi-" + std::to_string(getpid()) + ".ttf"};

   // the font: subset with the used symbols instead of the complete WEBIF font

   for (auto& [path, name] : files)
   {
      if (name != "/mdi.ttf")
         continue;

      std::string unicodes;

      for (uint32_t cp : codepoints)
      {
         char hex[16];
         snprintf(hex, sizeof(hex), "%s%X", unicodes.empty() ? "" : ",", cp);
         unicodes += hex;
      }

      std::string cmd {"python3 -m fontTools.subset '" + path + "' --unicodes=" + (unicodes.empty() ? std::string("F02D7") : unicodes) +
                       " --output-file='" + subset + "' --no-hinting 2>&1"};

      unlink(subset.c_str());
      std::string out {executeCommand("%s", cmd.c_str())};

      if (!fileExists(subset.c_str()))
      {
         tell(eloAlways, "HASP: Building the MDI subset failed (package python3-fonttools installed?): %s", out.c_str());
         haspUpload.status = fail;
         haspUpload.message = "MDI Schrift konnte nicht erzeugt werden (python3 -m fontTools.subset, Paket python3-fonttools installiert?)";
         haspUpload.done = true;
         return;
      }

      tell(eloInfo, "HASP: Built MDI subset with %zu symbols", codepoints.size());
      path = subset;
   }

   CURL* handle {curl_easy_init()};

   for (const auto& [path, name] : files)
   {
      if (!handle)
         break;

      curl_easy_reset(handle);

      curl_mime* mime {curl_mime_init(handle)};
      curl_mimepart* part {curl_mime_addpart(mime)};
      curl_mime_name(part, "data");
      curl_mime_filedata(part, path.c_str());
      curl_mime_filename(part, name.c_str());      // the panel stores the file under this name

      curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
      curl_easy_setopt(handle, CURLOPT_MIMEPOST, mime);
      curl_easy_setopt(handle, CURLOPT_TIMEOUT, 120L);
      curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 10L);
      curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
      curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, +[](char*, size_t size, size_t nmemb, void*) { return size * nmemb; });

      CURLcode res {curl_easy_perform(handle)};
      long httpCode {0};
      curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &httpCode);
      curl_mime_free(mime);

      if (res != CURLE_OK || httpCode != 200)
      {
         tell(eloAlways, "HASP: Upload of '%s' to %s failed (%s, HTTP %ld)", path.c_str(), url.c_str(),
              res != CURLE_OK ? curl_easy_strerror(res) : "-", httpCode);
         failed += (failed.empty() ? "" : ", ") + name;
         continue;
      }

      tell(eloInfo, "HASP: Uploaded '%s' as '%s' to %s", path.c_str(), name.c_str(), ip.c_str());
      uploaded += (uploaded.empty() ? "" : ", ") + name.substr(1);
   }

   if (handle)
      curl_easy_cleanup(handle);

   unlink(subset.c_str());

   if (failed.empty() && handle)
   {
      haspUpload.status = success;
      haspUpload.message = "Übertragen: " + uploaded + " - das Panel wird neu gestartet";
   }
   else
   {
      haspUpload.status = fail;
      haspUpload.message = !handle ? std::string("Upload fehlgeschlagen (curl)")
         : "Upload an " + ip + " fehlgeschlagen: " + failed + (uploaded.empty() ? "" : " (übertragen: " + uploaded + ")");
   }

   haspUpload.done = true;
}

void HomeCtl::haspCheckPageChange()
{
   if (!haspPageChangeAt || time(0) < haspPageChangeAt)
      return;

   haspPageChangeAt = 0;
   haspPublish("page", "1");
}

//***************************************************************************
// Check Send Result
//   some seconds after the pages were sent: the warnings / errors the panel
//   reported meanwhile (e.g. unknown attribute, out of memory) to the WEBIF
//   client which saved / sent the pages
//***************************************************************************

void HomeCtl::haspCheckSendResult()
{
   constexpr time_t collectTime {15};   // [s] the panel needs some seconds to build the pages
   constexpr size_t maxShown {10};

   if (!haspPagesSentAt || time(0) < haspPagesSentAt + collectTime)
      return;

   haspPagesSentAt = 0;
   size_t count {std::min(haspLogTotal - haspLogAtSend, haspLog.size())};

   if (!count)
      return;

   tell(eloAlways, "HASP: The panel reported %zu warning(s) / error(s) while building the pages", count);

   if (!haspPagesSentClient)
      return;

   std::string text;
   size_t first {haspLog.size() - count};

   for (size_t i = first; i < haspLog.size() && i < first + maxShown; i++)
      text += "<br/>" + haspLog[i].tag + ": " + haspLog[i].text;

   if (count > maxShown)
      text += "<br/>... und " + std::to_string(count - maxShown) + " weitere (Liste auf der Seite HASP Panel)";

   replyResult(fail, haspPagesSentClient, "Das Panel meldet beim Aufbau der Seiten %zu Fehler/Warnung(en):%s", count, text.c_str());
   haspPagesSentClient = 0;
}

void HomeCtl::haspCheckUpload()
{
   haspCheckPageChange();
   haspCheckHomePage();
   haspCheckSendResult();

   if (!haspUpload.done)
      return;

   haspUpload.done = false;
   haspUpload.active = false;

   if (haspUpload.status == success)
   {
      std::string hex;

      for (uint32_t cp : haspUpload.codepoints)
      {
         char buf[16];
         snprintf(buf, sizeof(buf), "%s%X", hex.empty() ? "" : ",", cp);
         hex += buf;
      }

      setConfigItem("haspFontCodepoints", hex.c_str());   // no more hint 'new symbols'
      haspPublish("reboot", "");          // load the font, the pages are sent again when the panel is online

      json_t* oJson {json_object()};
      haspPages2Json(oJson);
      pushOutMessage(oJson, "hasppages");
   }
   else
      haspPublish("idle", "off");         // no reboot -> display on again (and restart the idle cycle)

   replyResult(haspUpload.status, haspUpload.client, "%s", haspUpload.message.c_str());
}

//***************************************************************************
// Check Home Page
//   back to page 1 after 'haspHomeAfter' seconds without use: no touch of an object,
//   no page change and no wake up (the panel reports touches of the background not)
//***************************************************************************

void HomeCtl::haspCheckHomePage()
{
   if (haspOnline != 1 || haspCurrentPage <= 1 || haspPageChangeAt)
      return;

   int homeAfter {0};
   getConfigItem("haspHomeAfter", homeAfter, 0);

   if (homeAfter <= 0 || time(0) < haspLastActivity + homeAfter)
      return;

   tell(eloDetail, "HASP: No use for %d seconds, back to page 1 (was %d)", homeAfter, haspCurrentPage);
   haspCurrentPage = 1;                  // confirmed by the panel (state/page)
   haspPublish("page", "1");
}

//***************************************************************************
// Dispatch LWT (online / offline of the panel)
//***************************************************************************

void HomeCtl::haspDispatchLwt(const char* message)
{
   int online {strcasecmp(message, "online") == 0};

   if (online != haspOnline)
   {
      tell(eloAlways, "HASP: Panel %s", online ? "online" : "offline");
      haspOnline = online;
      haspOnlineChangedAt = time(0);

      if (!online)
      {
         haspIdleState.clear();
         haspCurrentPage = 0;
      }

      haspUpdateSensor();

      json_t* oJson {json_object()};
      haspStatus2Json(oJson);
      pushOutMessage(oJson, "haspstatus");
   }

   // (re)connected -> it lost all pages sent via MQTT, send them again

   if (online)
   {
      haspLastActivity = time(0);
      haspSendPages();
   }
}

//***************************************************************************
// Sensor HASP:0x01 (display of the panel)
//   state: display on (idle 'off'), off when dimmed or dark; invalid while the
//   panel is offline. Switching on wakes the panel (idle off, the idle cycle
//   restarts), off switches the display off (idle long) - for the dashboard
//   and the scenes
//***************************************************************************

void HomeCtl::haspUpdateSensor()
{
   if (!sensors.count("HASP") || !sensors["HASP"].count(1))
      return;

   SensorData& sensor {sensors["HASP"][1]};

   if (haspOnline == 1)
   {
      sensor.setState(haspIdleState.empty() || haspIdleState == "off");
      sensor.setText(haspIdleState == "long" ? "aus" : haspIdleState == "short" ? "gedimmt" : "an");
   }
   else
   {
      sensor.invalidate(time(0));
      sensor.text = haspOnline == 0 ? "offline" : "";
   }

   json_t* ojData {json_object()};
   sensor2Json(ojData, "HASP", 1);
   sensorValue2Json(ojData, "HASP", 1);

   if (sensor.text.empty())
      json_object_set_new(ojData, "text", json_string(""));

   jsonSensorList["HASP:0x01"] = ojData;
   pushDataUpdate("update", 0L);
}

int HomeCtl::haspToggleDisplay(int state)
{
   bool on {state == na ? !sensors["HASP"][1].state : state != 0};

   tell(eloAlways, "HASP: Display %s", on ? "on (wake up)" : "off");

   return haspPublish("idle", on ? "off" : "long");
}

//***************************************************************************
// Store Hasp Pages (WEBIF request)
//   { "action": "order", "order": [ "<id>", ... ] }
//   { "<id>": { "action": "delete" } }
//   { "<id>": { title, order, layout: [3,2], widgets: { "<pos>": { key, widgettype, symbol, title } } } }
//   id < 0 -> new page
//***************************************************************************

int HomeCtl::storeHaspPages(json_t* obj, long client)
{
   std::string action {getStringFromJson(obj, "action", "store")};

   if (action == "order")
   {
      const json_t* jOrder {getObjectFromJson(obj, "order")};
      size_t index {0};
      const json_t* jId {};

      json_array_foreach(jOrder, index, jId)
      {
         long id {json_is_string(jId) ? atol(json_string_value(jId)) : (long)json_integer_value(jId)};

         tableHaspPages->clear();
         tableHaspPages->setValue("ID", id);

         if (tableHaspPages->find())
         {
            tableHaspPages->setValue("ORDER", (long)index);
            tableHaspPages->store();
         }

         tableHaspPages->reset();
      }
   }
   else
   {
      const char* pageIdStr {};
      json_t* jPage {};

      json_object_foreach(obj, pageIdStr, jPage)
      {
         if (!json_is_object(jPage))
            continue;

         if (strcmp(pageIdStr, "config") == 0)      // the idle times of the panel (HASP setup page)
         {
            setConfigItem("haspIdleShort", (long)std::max(getIntFromJson(jPage, "idleShort", 0), 0));
            setConfigItem("haspIdleLong", (long)std::max(getIntFromJson(jPage, "idleLong", 0), 0));
            setConfigItem("haspHomeAfter", (long)std::max(getIntFromJson(jPage, "homeAfter", 0), 0));
            continue;
         }

         long pageId {atol(pageIdStr)};
         const char* pageAction {getStringFromJson(jPage, "action", "store")};

         if (strcmp(pageAction, "delete") == 0)
         {
            tell(eloDebugWebSock, "Debug: HASP: Deleting page '%ld'", pageId);
            tableHaspPages->deleteWhere("%s = %ld", tableHaspPages->getField("ID")->getQuotedDbName(), pageId);
            tableHaspPageWidgets->deleteWhere("%s = %ld", tableHaspPageWidgets->getField("PAGEID")->getQuotedDbName(), pageId);
            continue;
         }

         const char* title {getStringFromJson(jPage, "title", "Seite")};

         // layout: columns per row

         std::vector<int> layout;
         const json_t* jLayout {getObjectFromJson(jPage, "layout")};

         if (jLayout && json_is_array(jLayout))
         {
            size_t index {0};
            const json_t* jCols {};

            json_array_foreach(jLayout, index, jCols)
            {
               if ((int)layout.size() < maxRows)
                  layout.push_back(std::clamp((int)json_integer_value(jCols), 1, maxCols));
            }
         }

         if (layout.empty())
            layout = { 3, 3 };

         int maxColumns {*std::max_element(layout.begin(), layout.end())};
         json_t* jOpts {json_object()};
         json_t* jLayoutOut {json_array()};

         for (int cols : layout)
            json_array_append_new(jLayoutOut, json_integer(cols));

         json_object_set_new(jOpts, "layout", jLayoutOut);

         const char* cardColor {getStringFromJson(jPage, "cardColor", "")};

         if (!isEmpty(cardColor))
            json_object_set_new(jOpts, "cardColor", json_string(cardColor));

         char* options {json_dumps(jOpts, JSON_COMPACT)};
         json_decref(jOpts);

         if (pageId < 0)
         {
            tableHaspPages->clear();
            tableHaspPages->setValue("TITLE", title);
            tableHaspPages->setValue("COLUMNS", (long)maxColumns);
            tableHaspPages->setValue("ROWS", (long)layout.size());
            tableHaspPages->setValue("ORDER", (long)getIntFromJson(jPage, "order", 99));
            tableHaspPages->setValue("OPTS", options);
            tableHaspPages->store();
            pageId = tableHaspPages->getLastInsertId();
            tell(eloWebSock, "HASP: Created new page '%ld/%s'", pageId, title);
         }

         tableHaspPages->clear();
         tableHaspPages->setValue("ID", pageId);

         if (!tableHaspPages->find())
         {
            tell(eloAlways, "Error: HASP: Storing page '%ld/%s' failed, not found", pageId, title);
            free(options);
            continue;
         }

         tableHaspPages->setValue("TITLE", title);
         tableHaspPages->setValue("COLUMNS", (long)maxColumns);
         tableHaspPages->setValue("ROWS", (long)layout.size());
         tableHaspPages->setValue("ORDER", (long)getIntFromJson(jPage, "order", tableHaspPages->getIntValue("ORDER")));
         tableHaspPages->setValue("OPTS", options);
         tableHaspPages->store();
         tableHaspPages->reset();
         free(options);

         // the widgets

         json_t* jWidgets {getObjectFromJson(jPage, "widgets")};

         if (!jWidgets)
            continue;

         // the options are rebuilt on every store: defaults of the dashboard widget / valuefacts
         // overlayed by the explicit settings of the WEBIF (type, symbol, title)

         tableHaspPageWidgets->deleteWhere("%s = %ld", tableHaspPageWidgets->getField("PAGEID")->getQuotedDbName(), pageId);

         const char* posStr {};
         json_t* jWidget {};

         json_object_foreach(jWidgets, posStr, jWidget)
         {
            int pos {atoi(posStr)};
            const char* key {getStringFromJson(jWidget, "key", "")};

            if (isEmpty(key))
               continue;                        // empty slot

            auto tuple = split(key, ':');

            if (tuple.size() < 2)
            {
               tell(eloAlways, "Error: HASP: Ignoring invalid widget key '%s'", key);
               continue;
            }

            long address {strtol(tuple[1].c_str(), nullptr, 0)};
            const json_t* jOptsIn {getObjectFromJson(jWidget, "opts")};
            json_t* jWidgetOpts {};

            // the complete options come from the WEBIF (dialog), seeded there once from the
            // dashboard widget; if missing the daemon seeds them the same way

            if (jOptsIn && json_is_object(jOptsIn) && json_object_size(jOptsIn))
               jWidgetOpts = json_deep_copy(jOptsIn);
            else
               jWidgetOpts = haspWidgetDefaults(tuple[0].c_str(), address);

            char* opts {json_dumps(jWidgetOpts, JSON_REAL_PRECISION(4))};

            tableHaspPageWidgets->clear();
            tableHaspPageWidgets->setValue("PAGEID", pageId);
            tableHaspPageWidgets->setValue("POSITION", (long)pos);
            tableHaspPageWidgets->setValue("TYPE", tuple[0].c_str());
            tableHaspPageWidgets->setValue("ADDRESS", address);
            tableHaspPageWidgets->setValue("WIDGETOPTS", opts);
            tableHaspPageWidgets->store();

            tell(eloDebugWebSock, "Debug: HASP: Page %ld slot %d -> '%s' [%s]", pageId, pos, key, opts);

            free(opts);
            json_decref(jWidgetOpts);
         }
      }
   }

   // the pages to the panel and the new configuration to all clients (after sending: the hint
   //   'new symbols' compares the symbols collected while building the pages)

   int status {haspSendPages()};

   if (status == success)
      haspPagesSentClient = client;        // messages of the panel while it builds the pages -> this client

   json_t* oJson {json_object()};
   haspPages2Json(oJson);
   pushOutMessage(oJson, "hasppages");

   if (status == fail)
      return replyResult(fail, client, "Konfiguration gespeichert, Senden an das Panel fehlgeschlagen (MQTT nicht verbunden?)");

   if (status == ignore)
      return replyResult(success, client, "Konfiguration gespeichert (kein Panel konfiguriert)");

   if (haspFontOutdated())               // the hint in the tool panel is easily overlooked
      return replyResult(success, client, "Konfiguration gespeichert und an das Panel gesendet - neue Symbole, bitte 'Dateien hochladen'");

   return replyResult(success, client, "Konfiguration gespeichert und an das Panel gesendet");
}

//***************************************************************************
// Publish
//***************************************************************************

int HomeCtl::haspPublish(const char* command, const char* payload)
{
   if (haspMqttTopic.empty())
      return ignore;

   if (mqttCheckConnection() != success || !mqttWriter || !mqttWriter->isConnected())
   {
      tell(eloAlways, "Error: HASP: MQTT not connected, can't send '%s'", command);
      return fail;
   }

   std::string topic {haspMqttTopic + "/command/" + command};

   if (strcmp(command, "idle") == 0 && strcmp(payload, "off") == 0)
      haspWakeSentAt = time(0);            // see '/backlight' in haspDispatchState()

   tell(eloMqtt, "-> (%s) [%s]", topic.c_str(), payload);

   return mqttWriter->write(topic.c_str(), payload);
}

// the objects are collected into jsonl messages of up to maxLineLength bytes (the firmware
//  takes several lines per message) and sent with a pause: the panel queues incoming
//  messages (64) and drops them when the queue is full for 500 ms - with one message
//  per object a page set of ~100 objects lost cards now and then. jObj nullptr -> flush

namespace
{
   std::string haspJsonlBatch;
}

int HomeCtl::haspPublishJsonl(json_t* jObj)
{
   int status {success};

   if (jObj)
   {
      // touchable objects get the swipe of the page ('swipe':true -> left / right = next / previous
      //   page): in the firmware a swipe starting on a button stays at the button (no page change)
      //   and switches it on release. With the swipe the page changes and haspDispatchState()
      //   ignores the release right after the page change

      json_t* jClick {json_object_get(jObj, "click")};

      if (json_object_get(jObj, "obj") && !json_is_false(jClick) && !json_object_get(jObj, "swipe"))
         json_object_set_new(jObj, "swipe", json_true());

      char* line {json_dumps(jObj, JSON_COMPACT | JSON_REAL_PRECISION(2))};
      json_decref(jObj);

      if ((int)strlen(line) > maxLineLength)
         tell(eloAlways, "Warning: HASP: jsonl line exceeds %d bytes, the panel will truncate it [%s]", maxLineLength, line);

      if (!haspJsonlBatch.empty() && (int)(haspJsonlBatch.size() + strlen(line) + 1) > maxLineLength)
         status = haspPublishJsonl(nullptr);     // full -> send what we have

      haspJsonlBatch += line;
      haspJsonlBatch += "\n";
      free(line);

      return status;
   }

   if (haspJsonlBatch.empty())
      return success;

   status = haspPublish("jsonl", haspJsonlBatch.c_str());
   haspJsonlBatch.clear();
   usleep(25000);   // be gentle with the panel, it handles one message per loop

   return status;
}

//***************************************************************************
// Send Pages
//   generates all configured pages and sends them to the panel
//***************************************************************************

int HomeCtl::haspSendPages()
{
   if (haspMqttTopic.empty())
      return ignore;

   haspUsedCodepoints.clear();                   // filled again by haspMdiChar() while the pages are built
   haspLogAtSend = haspLogTotal;                 // messages of the panel from now on belong to these pages

   struct Page { long id; std::string title; std::vector<int> layout; json_t* widgets; std::string cardColor; };
   std::vector<Page> pages;

   tableHaspPages->clear();

   for (bool f = selectHaspPages->find(); f && (int)pages.size() < maxPages; f = selectHaspPages->fetch())
   {
      Page page;

      page.id = tableHaspPages->getIntValue("ID");
      page.title = tableHaspPages->getStrValue("TITLE");
      page.layout = haspLayoutOf(tableHaspPages->getStrValue("OPTS"), tableHaspPages->getIntValue("ROWS"), tableHaspPages->getIntValue("COLUMNS"));
      page.cardColor = haspCardColorOf(tableHaspPages->getStrValue("OPTS"));
      page.widgets = json_object();

      tableHaspPageWidgets->clear();
      tableHaspPageWidgets->setValue("PAGEID", page.id);

      for (bool w = selectHaspPageWidgetsFor->find(); w; w = selectHaspPageWidgetsFor->fetch())
      {
         json_t* oWidget {jsonLoad(tableHaspPageWidgets->getStrValue("WIDGETOPTS"), 0, true)};

         if (!oWidget)
            oWidget = json_object();

         char* key {};
         asprintf(&key, "%s:0x%02lx", tableHaspPageWidgets->getStrValue("TYPE"), tableHaspPageWidgets->getIntValue("ADDRESS"));
         json_object_set_new(oWidget, "key", json_string(key));
         free(key);

         char* pos {};
         asprintf(&pos, "%ld", tableHaspPageWidgets->getIntValue("POSITION"));
         json_object_set_new(page.widgets, pos, oWidget);
         free(pos);
      }

      selectHaspPageWidgetsFor->freeResult();
      pages.push_back(page);
   }

   selectHaspPages->freeResult();

   haspObjects.clear();
   haspLastSent.clear();
   haspPending.clear();
   haspDateLabels.clear();

   // clear page by page, not 'clearpage all': in the firmware 'all' creates all page screens anew
   // (hasp_init), the active one is deleted async and the new one loaded by an animation - two sends
   // in short succession delete the new screen before it is loaded, the active screen of LVGL is
   // NULL afterwards and the next touch / page change crashes the panel (lv_obj_hittest,
   // 'lv_scr_get_disp: screen not found')

   int status {success};

   for (int p = 1; p <= maxPages && status == success; p++)
      status = haspPublish("clearpage", std::to_string(p).c_str());

   if (status != success)
   {
      for (auto& page : pages)
         json_decref(page.widgets);

      return status;
   }

   // the panel queues 'clearpage' and may execute it later than the next jsonl message (serial log:
   // 'QUE clearpage', 'QUE jsonl', then 'RCV: clearpage') -> without a pause the first objects
   // (page 1 settings 'swipe/next/prev' and the first card) are deleted again

   usleep(1000 * 1000);

   int count {(int)pages.size()};

   for (int i = 0; i < count; i++)
   {
      int pageNo {i+1};
      int next {i+1 < count ? pageNo+1 : 1};
      int prev {i > 0 ? pageNo-1 : count};

      haspCardColor = pages[i].cardColor;          // used by haspBuildWidget()
      haspBuildPage(pageNo, pages[i].layout, pages[i].widgets, next, prev);
      json_decref(pages[i].widgets);
   }

   haspPublishJsonl(nullptr);

   // show page 1, delayed (haspCheckPageChange()): without it the panel doesn't show the new
   // objects, right after the objects it crashed the firmware 0.7.0.2 in the start phase
   // ('lv_scr_get_disp: screen not found', LoadStoreError) -> boot loop

   if (count)
      haspPageChangeAt = time(0) + 3;

   // the idle times (config 'haspIdleShort' / 'haspIdleLong'): short -> the panel dims (its
   // script idle_short.cmd), long -> display off (idle_long.cmd); both 0 -> the panel keeps its own

   int idleShort {0};
   int idleLong {0};

   getConfigItem("haspIdleShort", idleShort, 0);
   getConfigItem("haspIdleLong", idleLong, 0);

   if (idleShort > 0 || idleLong > 0)
   {
      char payload[60];
      snprintf(payload, sizeof(payload), "{\"idle1\":%d,\"idle2\":%d}", idleShort, idleLong);
      haspPublish("config/gui", payload);
   }

   tell(eloAlways, "HASP: Sent %d pages with %zu sensor widgets to '%s'", count, haspObjects.size(), haspMqttTopic.c_str());

   haspPagesSentAt = time(0);            // collect the messages of the panel, see haspCheckSendResult()
   haspPagesSentClient = 0;              // set by the caller (WEBIF request)

   haspPublish("statusupdate", "");       // the panel answers with its IP, version, ... (statusupdate on its state topic)

   haspPublishAllValues();

   return success;
}

//***************************************************************************
// Build Page
//***************************************************************************

int HomeCtl::haspBuildPage(int pageNo, const std::vector<int>& layout, json_t* jWidgets, int nextPage, int prevPage)
{
   // the page itself: black, swipe left/right to change the page

   json_t* jPage {json_object()};

   json_object_set_new(jPage, "page", json_integer(pageNo));
   json_object_set_new(jPage, "id", json_integer(0));
   json_object_set_new(jPage, "bg_color", json_string(colorPage));
   json_object_set_new(jPage, "bg_grad_color", json_string(colorPage));
   json_object_set_new(jPage, "bg_grad_dir", json_integer(0));
   json_object_set_new(jPage, "swipe", json_true());
   json_object_set_new(jPage, "next", json_integer(nextPage));
   json_object_set_new(jPage, "prev", json_integer(prevPage));

   haspPublishJsonl(jPage);

   // the cards, each row with its own number of columns

   int rows {(int)layout.size()};
   int cardHeight {(panelHeight - 2*panelMargin - (rows-1)*panelGap) / rows};

   for (int row = 0; row < rows; row++)
   {
      int cols {layout[row]};
      int cardWidth {(panelWidth - 2*panelMargin - (cols-1)*panelGap) / cols};

      for (int col = 0; col < cols; col++)
      {
         char posStr[16];
         snprintf(posStr, sizeof(posStr), "%d", row * 10 + col);
         json_t* jOpts {json_object_get(jWidgets, posStr)};

         if (!jOpts)
            continue;

         int x {panelMargin + col * (cardWidth + panelGap)};
         int y {panelMargin + row * (cardHeight + panelGap)};

         haspBuildWidget(pageNo, row, col, x, y, cardWidth, cardHeight, getStringFromJson(jOpts, "key", ""), jOpts);
      }
   }

   return done;
}

//***************************************************************************
// Build Widget (one card)
//***************************************************************************

int HomeCtl::haspBuildWidget(int pageNo, int row, int col, int x, int y, int w, int h, const char* key, json_t* jOpts)
{
   int base {10 + (row * maxCols + col) * 20};    // up to 20 object ids per card (max 12 cards -> id 250)
   bool small {h < 160};                     // 4 rows -> small fonts
   int titleFont {small ? 16 : 24};
   int smallFont {small ? 12 : 16};
   HaspWidgetType widgetType {haspTypeOfDashboardType(getIntFromJson(jOpts, "widgettype", wtValue))};

   // value / text font: the widget option 'fontsize' (widget dialog 'Schriftgröße', 0 = default);
   // 12, 16, 24 and 32 are bitmap fonts of the firmware, other sizes are rendered by FreeType (RAM!)

   int valueFont {small && widgetType != hwtValue ? 24 : 32};
   int textFont {h < 140 ? 16 : 24};
   int fontSize {getIntFromJson(jOpts, "fontsize", 0)};

   if (fontSize > 0)
   {
      valueFont = std::clamp(fontSize, 10, 96);
      textFont = valueFont;
   }
   int titleHeight {widgetType == hwtTime ? 0 : titleFont + 14};   // enough for the font incl. line spacing, otherwise 'dots' truncates

   // the title: the dialog stores an empty title if the user didn't set one -> title of the valuefact

   std::string titleStr {getStringFromJson(jOpts, "title", "")};

   if (titleStr.empty())
   {
      auto tuple = split(key, ':');

      tableValueFacts->clear();
      tableValueFacts->setValue("TYPE", tuple[0].c_str());
      tableValueFacts->setValue("ADDRESS", tuple.size() > 1 ? strtol(tuple[1].c_str(), nullptr, 0) : 0L);

      if (tableValueFacts->find())
         titleStr = !tableValueFacts->getValue("USRTITLE")->isEmpty() ? tableValueFacts->getStrValue("USRTITLE") : tableValueFacts->getStrValue("TITLE");
      else
         titleStr = tuple[0] == "TIMER" ? "Timer" : tuple[0] == "TIME" ? "Uhrzeit" : key;

      if (tuple[0] == "WEATHER")           // the place of the forecast (WEA:0x0e)
      {
         titleStr = "Wetter";

         if (sensors.count("WEA") && sensors["WEA"].count(0x0e) && !sensors["WEA"][0x0e].text.empty())
            titleStr = sensors["WEA"][0x0e].text;
      }

      tableValueFacts->reset();
   }

   const char* title {titleStr.c_str()};
   const char* unit {getStringFromJson(jOpts, "unit", "")};
   int scaleMin {getIntFromJson(jOpts, "scalemin", 0)};
   int scaleMax {getIntFromJson(jOpts, "scalemax", 100)};
   int critMax {getIntFromJson(jOpts, "critmax", scaleMax)};

   if (widgetType == hwtBalance)        // zero must be inside the range
   {
      if (scaleMax <= 0)
         scaleMax = 100;

      if (!json_object_get(jOpts, "scalemin") || scaleMin >= scaleMax)   // only if not set default symmetric
         scaleMin = -scaleMax;
   }
   else if (scaleMax <= scaleMin)
      scaleMax = scaleMin + 100;

   std::string valueText {"--"};

   if (!isEmpty(unit))
      valueText += std::string(" ") + unit;

   // container and title

   // the card: color of the page (option 'Kachelfarbe'), rounded with a fine lighter border;
   //   no gradient: the display has 16 bit colors (RGB565) and LVGL 7 no dithering, a gradient
   //   shows as horizontal stripes

   json_t* jCard {haspObj(pageNo, base, "obj", 0, x, y, w, h)};
   std::string cardColor {haspCardColor.empty() ? colorCard : haspCardColor};

   json_object_set_new(jCard, "bg_color", json_string(cardColor.c_str()));
   json_object_set_new(jCard, "bg_grad_color", json_string(cardColor.c_str()));
   json_object_set_new(jCard, "bg_grad_dir", json_integer(0));
   json_object_set_new(jCard, "radius", json_integer(10));
   json_object_set_new(jCard, "border_width", json_integer(1));
   json_object_set_new(jCard, "border_color", json_string(haspShade(cardColor, 1.35).c_str()));
   json_object_set_new(jCard, "click", json_false());
   haspPublishJsonl(jCard);

   // small symbol in front of the title for the widgets without an own symbol, by the unit

   int titleX {8};

   if (widgetType != hwtTime && widgetType != hwtSymbol && widgetType != hwtSymbolValue && widgetType != hwtLevel && widgetType != hwtTimer && widgetType != hwtWeather)
   {
      const char* symbol {haspTitleSymbol(unit)};

      if (symbol && haspMdiExists(symbol))
      {
         char font[20];
         snprintf(font, sizeof(font), "mdi_%d", titleFont);
         json_t* jIcon {haspLabel(pageNo, base+19, base, 8, 4, titleFont + 4, titleHeight, haspMdiChar(symbol).c_str(), 0, colorDim)};
         json_object_set_new(jIcon, "text_font", json_string(font));      // MDI font instead of the size
         haspPublishJsonl(jIcon);
         titleX += titleFont + 8;
      }
   }

   if (widgetType != hwtTime)
   {
      json_t* jTitle {haspLabel(pageNo, base+1, base, titleX, 4, w-8-titleX, titleHeight, title, titleFont, colorText)};
      json_object_set_new(jTitle, "pad_top", json_integer(0));
      json_object_set_new(jTitle, "pad_bottom", json_integer(0));
      json_object_set_new(jTitle, "mode", json_string("dots"));
      haspPublishJsonl(jTitle);
   }

   // inner area below the title

   int ix {8};
   int iy {titleHeight + 6};
   int iw {w - 16};
   int ih {h - iy - 8};

   HaspObjRef ref;
   ref.page = pageNo;
   ref.objId = base + 2;
   ref.widgetType = widgetType;
   ref.unit = unit;
   ref.symbolOff = haspMdiChar(getStringFromJson(jOpts, "symbol", ""));
   ref.symbolOn = haspMdiChar(getStringFromJson(jOpts, "symbolOn", getStringFromJson(jOpts, "symbol", "")));
   ref.colorOff = haspColor(getStringFromJson(jOpts, "color", ""), colorText);
   ref.colorCondition = getStringFromJson(jOpts, "colorCondition", "");
   ref.colorOn = haspColor(getStringFromJson(jOpts, "colorOn", ""), colorOn);
   ref.scaleMin = scaleMin;
   ref.scaleMax = scaleMax;
   ref.spin = getBoolFromJson(jOpts, "spin", false);
   ref.showText = getIntFromJson(jOpts, "widgettype", wtValue) == wtSymbolText;

   // scenes and scripts show their running ('working') by the ring like the arc of the dashboard, also without 'spin'

   bool working {strncmp(key, "SCN:", 4) == 0 || strncmp(key, "SC:", 3) == 0};

   if (strcmp(unit, "%") == 0)             // percent values: fixed range
   {
      ref.scaleMin = 0;
      ref.scaleMax = 100;
   }

   switch (widgetType)
   {
      case hwtMeter:
      {
         int size {std::min(iw, ih)};
         json_t* jGauge {haspObj(pageNo, base+2, "gauge", base, (w - size) / 2, iy, size, size)};

         json_object_set_new(jGauge, "min", json_integer(scaleMin));
         json_object_set_new(jGauge, "max", json_integer(scaleMax));
         json_object_set_new(jGauge, "val", json_integer(scaleMin));
         json_object_set_new(jGauge, "critical_value", json_integer(critMax));
         json_object_set_new(jGauge, "angle", json_integer(240));
         json_object_set_new(jGauge, "line_count", json_integer(small ? 16 : 21));
         json_object_set_new(jGauge, "label_count", json_integer(small ? 3 : 5));
         json_object_set_new(jGauge, "bg_opa", json_integer(0));
         json_object_set_new(jGauge, "border_width", json_integer(0));
         json_object_set_new(jGauge, "click", json_false());
         json_object_set_new(jGauge, "line_color", json_string(colorScale));
         json_object_set_new(jGauge, "scale_grad_color", json_string(colorScale));
         json_object_set_new(jGauge, "scale_end_color", json_string(colorCritical));
         json_object_set_new(jGauge, "line_color20", json_string(colorScale));
         json_object_set_new(jGauge, "scale_grad_color20", json_string(colorScale));
         json_object_set_new(jGauge, "scale_end_color20", json_string(colorCritical));
         json_object_set_new(jGauge, "text_color20", json_string(colorText));
         json_object_set_new(jGauge, "text_font20", json_integer(12));
         std::string needle {haspColor(getStringFromJson(jOpts, "color", ""), colorNeedle)};
         json_object_set_new(jGauge, "line_color10", json_string(needle.c_str()));
         json_object_set_new(jGauge, "line_width10", json_integer(small ? 3 : 4));
         json_object_set_new(jGauge, "bg_color10", json_string(needle.c_str()));
         haspPublishJsonl(jGauge);

         // the value in the gap of the 240° scale at the bottom of the gauge
         haspPublishJsonl(haspLabel(pageNo, base+3, base, ix, iy + size - valueFont - 6, iw, valueFont + 6, valueText.c_str(), valueFont, colorText, "center"));
         ref.valueId = base + 3;
         break;
      }

      case hwtMeterLevel:
      {
         // vertical bar (LVGL: h > w) growing from the bottom, 3 scale marks with labels
         // to the right, value on the right half; temperatures get a bulb -> thermometer

         bool thermometer {strstr(unit, "°") != nullptr};
         int barWidth {small ? 16 : 22};
         int bulb {thermometer ? barWidth * 7 / 5 : 0};
         int barX {ix + 12};
         int barY {iy + 4};
         int barHeight {ih - 8 - (thermometer ? bulb / 2 + 2 : 0)};
         std::string fillColor {haspColor(getStringFromJson(jOpts, "barcolor", ""), thermometer ? colorCritical : colorFill)};
         const char* fill {fillColor.c_str()};

         json_t* jBar {haspObj(pageNo, base+2, "bar", base, barX, barY, barWidth, barHeight)};

         json_object_set_new(jBar, "min", json_integer(scaleMin));
         json_object_set_new(jBar, "max", json_integer(scaleMax));
         json_object_set_new(jBar, "val", json_integer(scaleMin));
         json_object_set_new(jBar, "anim_time", json_integer(500));
         json_object_set_new(jBar, "click", json_false());
         json_object_set_new(jBar, "bg_color", json_string(colorBarBg));
         json_object_set_new(jBar, "bg_grad_color", json_string(colorBarBg));
         json_object_set_new(jBar, "bg_grad_dir", json_integer(0));
         json_object_set_new(jBar, "border_width", json_integer(2));
         json_object_set_new(jBar, "border_color", json_string("#545454"));
         json_object_set_new(jBar, "radius", json_integer(barWidth / 2));
         json_object_set_new(jBar, "bg_color10", json_string(fill));
         json_object_set_new(jBar, "bg_grad_color10", json_string(fill));
         json_object_set_new(jBar, "bg_grad_dir10", json_integer(0));
         json_object_set_new(jBar, "radius10", json_integer(barWidth / 2));
         haspPublishJsonl(jBar);

         if (thermometer)
         {
            json_t* jBulb {haspObj(pageNo, base+7, "obj", base, barX + barWidth/2 - bulb/2, barY + barHeight - bulb/2 - 2, bulb, bulb)};
            json_object_set_new(jBulb, "bg_color", json_string(fill));
            json_object_set_new(jBulb, "bg_grad_color", json_string(fill));
            json_object_set_new(jBulb, "bg_grad_dir", json_integer(0));
            json_object_set_new(jBulb, "border_width", json_integer(2));
            json_object_set_new(jBulb, "border_color", json_string("#545454"));
            json_object_set_new(jBulb, "radius", json_integer(bulb / 2));
            json_object_set_new(jBulb, "click", json_false());
            haspPublishJsonl(jBulb);
         }

         // scale: min (bottom), mid, max (top) with tick marks

         int scaleX {barX + barWidth + 4};
         int labelWidth {small ? 40 : 56};
         const int marks[3] {scaleMax, (scaleMin + scaleMax) / 2, scaleMin};

         for (int i = 0; i < 3; i++)
         {
            int yMark {barY + i * (barHeight - 1) / 2};
            char text[30];

            json_t* jTick {haspObj(pageNo, base+8+i, "obj", base, scaleX, yMark - 1, 6, 2)};
            json_object_set_new(jTick, "bg_color", json_string(colorScale));
            json_object_set_new(jTick, "bg_grad_color", json_string(colorScale));
            json_object_set_new(jTick, "bg_grad_dir", json_integer(0));
            json_object_set_new(jTick, "border_width", json_integer(0));
            json_object_set_new(jTick, "radius", json_integer(0));
            json_object_set_new(jTick, "click", json_false());
            haspPublishJsonl(jTick);

            snprintf(text, sizeof(text), "%d", marks[i]);
            haspPublishJsonl(haspLabel(pageNo, base+4+i, base, scaleX + 8, yMark - (smallFont + 4) / 2, labelWidth, smallFont + 4, text, smallFont, colorDim, "left"));
         }

         // the value on the right half

         int valueX {scaleX + 8 + labelWidth + 4};
         haspPublishJsonl(haspLabel(pageNo, base+3, base, valueX, iy + (ih - valueFont - 6) / 2, w - 8 - valueX, valueFont + 6, valueText.c_str(), valueFont, colorText, "center"));
         ref.valueId = base + 3;
         break;
      }

      case hwtText:
      {
         json_t* jText {haspLabel(pageNo, base+2, base, ix, iy + 4, iw, ih - 8, "--", textFont, colorText)};
         json_object_set_new(jText, "mode", json_string("break"));
         haspPublishJsonl(jText);
         ref.valueId = base + 2;
         break;
      }

      case hwtSymbol:
      {
         // the symbol itself is the (toggle) button, color shows the state

         int size {std::min(iw, ih)};
         json_t* jBtn {haspObj(pageNo, base+2, "btn", base, (w - size) / 2, iy + (ih - size) / 2, size, size)};
         char font[20];

         // option 'spin' (Spin bei Aktivität): a spinner (arc turning once per 2 s, like the dashboard
         // symbol turning with 'mdispin') around the symbol while 'on'

         bool ring {ref.spin || working};

         snprintf(font, sizeof(font), "mdi_%d", std::min(size - (ring ? 28 : 16), maxGlyphSize));

         json_object_set_new(jBtn, "toggle", json_true());
         json_object_set_new(jBtn, "val", json_integer(0));
         json_object_set_new(jBtn, "text", json_string(ref.symbolOff.c_str()));
         json_object_set_new(jBtn, "text_font", json_string(font));
         json_object_set_new(jBtn, "text_color", json_string(ref.colorOff.c_str()));
         json_object_set_new(jBtn, "text_color01", json_string(ref.colorOn.c_str()));
         json_object_set_new(jBtn, "text_color02", json_string(colorDim));
         json_object_set_new(jBtn, "text_color03", json_string(colorFill));
         json_object_set_new(jBtn, "bg_opa", json_integer(0));
         json_object_set_new(jBtn, "bg_opa01", json_integer(0));
         json_object_set_new(jBtn, "bg_color02", json_string("#ffffff"));     // pressed: light circle behind the symbol
         json_object_set_new(jBtn, "bg_grad_color02", json_string("#ffffff"));
         json_object_set_new(jBtn, "bg_opa02", json_integer(40));
         json_object_set_new(jBtn, "bg_color03", json_string("#ffffff"));
         json_object_set_new(jBtn, "bg_grad_color03", json_string("#ffffff"));
         json_object_set_new(jBtn, "bg_opa03", json_integer(40));
         json_object_set_new(jBtn, "radius", json_integer(size / 2));
         json_object_set_new(jBtn, "border_width", json_integer(0));
         json_object_set_new(jBtn, "outline_width", json_integer(0));
         json_object_set_new(jBtn, "shadow_width", json_integer(0));
         haspPublishJsonl(jBtn);

         if (ring)
         {
            haspPublishJsonl(haspSpinner(pageNo, base+3, base, (w - size) / 2, iy + (ih - size) / 2, size, small, ref.colorOn.c_str()));
            ref.spinnerId = base + 3;
         }
         break;
      }

      case hwtSymbolValue:
      {
         int size {std::min(ih, iw / 2)};
         bool ring {ref.spin || working};       // option 'Spin bei Aktivität': ring around the symbol
         char font[20];

         snprintf(font, sizeof(font), "mdi_%d", std::min(size - (ring ? 20 : 8), maxGlyphSize));

         if (ring)
         {
            haspPublishJsonl(haspSpinner(pageNo, base+4, base, ix, iy + (ih - size) / 2, size, small, ref.colorOn.c_str()));
            ref.spinnerId = base + 4;
         }

         // a switchable sensor: the symbol is a button like the Symbol widget (touch toggles like on the
         //   dashboard), no toggle button - the state shows the color resp. the symbol (haspPublishSensor())

         json_t* jSym {};
         auto keyParts = split(key, ':');

         if (keyParts.size() >= 2 && haspControllable(keyParts[0], (uint)strtoul(keyParts[1].c_str(), nullptr, 0)))
         {
            jSym = haspObj(pageNo, base+2, "btn", base, ix, iy + (ih - size) / 2, size, size);
            json_object_set_new(jSym, "text", json_string(ref.symbolOff.c_str()));
            json_object_set_new(jSym, "text_color", json_string(ref.colorOff.c_str()));
            json_object_set_new(jSym, "bg_opa", json_integer(0));
            json_object_set_new(jSym, "bg_color02", json_string("#ffffff"));     // pressed: light circle behind the symbol
            json_object_set_new(jSym, "bg_grad_color02", json_string("#ffffff"));
            json_object_set_new(jSym, "bg_opa02", json_integer(40));
            json_object_set_new(jSym, "radius", json_integer(size / 2));
            json_object_set_new(jSym, "border_width", json_integer(0));
            json_object_set_new(jSym, "outline_width", json_integer(0));
            json_object_set_new(jSym, "shadow_width", json_integer(0));
         }
         else
            jSym = haspLabel(pageNo, base+2, base, ix, iy + (ih - size) / 2, size, size, ref.symbolOff.c_str(), 0, ref.colorOff.c_str(), "center");

         json_object_set_new(jSym, "text_font", json_string(font));
         haspPublishJsonl(jSym);

         json_t* jValue {haspLabel(pageNo, base+3, base, ix + size + 6, iy + (ih - valueFont - 6) / 2, iw - size - 6, valueFont + 6,
                                   ref.showText ? "" : valueText.c_str(), valueFont, colorText, "center")};

         if (ref.showText)
            json_object_set_new(jValue, "mode", json_string("dots"));    // a longer text in one line

         haspPublishJsonl(jValue);
         ref.valueId = base + 3;
         break;
      }

      case hwtTime:
      {
         // clock and date, rendered and refreshed by the panel itself (label template = strftime)

         int clockFont {small ? 40 : 72};
         int dateFont {small ? 16 : 24};
         json_t* jClock {haspLabel(pageNo, base+2, base, ix, iy + (ih - clockFont - dateFont - 20) / 2, iw, clockFont + 12, "--:--", clockFont, colorText, "center")};
         json_object_set_new(jClock, "template", json_string("%H:%M"));
         haspPublishJsonl(jClock);

         // the date: no strftime template, the firmware knows only english weekday names,
         // the text is set by haspPublishAllValues() (german weekday)

         haspPublishJsonl(haspLabel(pageNo, base+3, base, ix, iy + (ih - clockFont - dateFont - 20) / 2 + clockFont + 16, iw, dateFont + 8, "", dateFont, colorDim, "center"));
         haspDateLabels.push_back({ pageNo, base+3 });
         break;
      }

      case hwtWeather:
      {
         // left the current weather: symbol, temperature, description and today's max / min plus the
         //   rain probability; right (if the card is wide enough) one column per next day.
         //   The values come from the forecast JSON of WEA:0x01, see haspPublishSensor()

         for (const auto& ws : haspWeatherSymbols())     // the symbol changes with the weather -> all into the font subset
            haspMdiChar(ws.second.symbol);

         int dayW {small ? 72 : 92};
         int days {iw >= 360 ? std::min(4, (iw - 230) / dayW) : 0};
         int cw {iw - days * dayW};
         int size {std::min({ih, cw * 2 / 5, maxGlyphSize + 8})};
         int tempFont {small ? 32 : 48};
         int lineH {smallFont + 6};
         bool showInfo {ih >= tempFont + 8 + 2 * lineH};
         int textH {tempFont + 8 + lineH + (showInfo ? lineH : 0)};
         int tx {ix + size + 8};
         int tw {cw - size - 8};
         int ty {iy + (ih - textH) / 2};
         char font[20];

         snprintf(font, sizeof(font), "mdi_%d", size - 8);
         json_t* jSym {haspLabel(pageNo, base+2, base, ix, iy + (ih - size) / 2, size, size, "", 0, colorText, "center")};
         json_object_set_new(jSym, "text_font", json_string(font));
         haspPublishJsonl(jSym);

         haspPublishJsonl(haspLabel(pageNo, base+3, base, tx, ty, tw, tempFont + 8, "--", tempFont, colorText, "left"));

         json_t* jDetail {haspLabel(pageNo, base+4, base, tx, ty + tempFont + 8, tw, lineH, "", smallFont, colorDim, "left")};
         json_object_set_new(jDetail, "mode", json_string("dots"));
         haspPublishJsonl(jDetail);

         if (showInfo)
         {
            json_t* jInfo {haspLabel(pageNo, base+5, base, tx, ty + tempFont + 8 + lineH, tw, lineH, "", smallFont, colorText, "left")};
            json_object_set_new(jInfo, "mode", json_string("dots"));
            haspPublishJsonl(jInfo);
            ref.infoId = base + 5;
         }

         // the next days: name, symbol, max / min

         int daySize {std::min({ih - 2 * lineH - 4, dayW - 16, 72})};
         int dayY {iy + (ih - 2 * lineH - daySize) / 2};

         snprintf(font, sizeof(font), "mdi_%d", daySize - 4);

         for (int d = 0; d < days; d++)
         {
            int dx {ix + cw + d * dayW};
            int id {base + 6 + d * 3};

            haspPublishJsonl(haspLabel(pageNo, id, base, dx, dayY, dayW, lineH, "", smallFont, colorDim, "center"));

            json_t* jDaySym {haspLabel(pageNo, id+1, base, dx + (dayW - daySize) / 2, dayY + lineH, daySize, daySize, "", 0, colorText, "center")};
            json_object_set_new(jDaySym, "text_font", json_string(font));
            haspPublishJsonl(jDaySym);

            haspPublishJsonl(haspLabel(pageNo, id+2, base, dx, dayY + lineH + daySize, dayW, lineH, "", smallFont, colorText, "center"));
         }

         ref.objId = base + 2;
         ref.valueId = base + 3;
         ref.extraId = base + 4;
         ref.dayId = base + 6;
         ref.days = days;
         break;
      }

      case hwtLevel:
      {
         // three layers: solid glyph dark gray (body), solid glyph in fill color clipped by a
         // container growing from the bottom (fill), outline glyph on top (frame).
         // MDI has most symbols as pair 'name' / 'name-outline', we derive the other variant.

         std::string name {haspMdiName(getStringFromJson(jOpts, "symbol", ""))};
         std::string solid {name};
         std::string outline;

         if (name.size() > 8 && name.compare(name.size()-8, 8, "-outline") == 0)
         {
            outline = name;
            solid = name.substr(0, name.size()-8);

            if (!haspMdiExists(solid))
               solid = name;
         }
         else if (haspMdiExists(name + "-outline"))
            outline = name + "-outline";

         std::string solidChar {haspMdiChar(solid.c_str())};
         std::string outlineChar {outline.empty() || outline == solid ? "" : haspMdiChar(outline.c_str())};

         int size {std::min({ih, iw / 2, maxGlyphSize + 4})};
         int top {iy + (ih - size) / 2};
         int fontPx {size - 4};
         char font[20];

         snprintf(font, sizeof(font), "mdi_%d", fontPx);

         // the drawn area of the glyph: the fill refers to its height (not to the cell), with the
         // option 'fillrect' a rectangle behind the symbol is filled (frame symbols like
         // mdi-crop-landscape, which have no filled variant)

         bool rectFill {getBoolFromJson(jOpts, "fillrect", false)};
         const std::string& boundsName {rectFill ? name : solid};
         int inkTop {top};
         int inkBottom {top + size};
         int inkLeft {ix};
         int inkRight {ix + size};

         if (loadMdiBounds(httpPath) && mdiCodepoints.count(boundsName) && mdiBounds.count(mdiCodepoints[boundsName]))
         {
            const MdiBounds& b {mdiBounds[mdiCodepoints[boundsName]]};
            int glyphLeft {ix + (size - fontPx) / 2};                       // 1 em advance, centered in the label
            inkTop = top + (int)lround((mdiAscender - b.yMax) * fontPx);
            inkBottom = top + (int)lround((mdiAscender - b.yMin) * fontPx);
            inkLeft = glyphLeft + (int)lround(b.xMin * fontPx);
            inkRight = glyphLeft + (int)lround(b.xMax * fontPx);
         }

         std::string levelColor {haspColor(getStringFromJson(jOpts, "barcolor", ""), ref.colorOn.c_str())};

         auto rect = [&](int id, int parent, int rx, int ry, int rw, int rh, const char* color)
         {
            json_t* j {haspObj(pageNo, id, "obj", parent, rx, ry, rw, rh)};
            json_object_set_new(j, "bg_color", json_string(color));
            json_object_set_new(j, "bg_grad_color", json_string(color));
            json_object_set_new(j, "bg_grad_dir", json_integer(0));
            json_object_set_new(j, "radius", json_integer(0));
            json_object_set_new(j, "border_width", json_integer(0));
            json_object_set_new(j, "click", json_false());
            return j;
         };

         if (rectFill)
            haspPublishJsonl(rect(base+4, base, inkLeft, inkTop, inkRight - inkLeft, inkBottom - inkTop, "#3a3a3a"));   // body
         else
         {
            json_t* jBody {haspLabel(pageNo, base+4, base, ix, top, size, size, solidChar.c_str(), 0, "#3a3a3a", "center")};
            json_object_set_new(jBody, "text_font", json_string(font));
            haspPublishJsonl(jBody);
         }

         // the clip container grows from the bottom of the drawn area, the fill layer inside it
         // stays aligned with the body (its y is adjusted with every value)

         json_t* jClip {haspObj(pageNo, base+2, "obj", base, rectFill ? inkLeft : ix, inkBottom, rectFill ? inkRight - inkLeft : size, 1)};
         json_object_set_new(jClip, "bg_opa", json_integer(0));
         json_object_set_new(jClip, "border_width", json_integer(0));
         json_object_set_new(jClip, "radius", json_integer(0));
         json_object_set_new(jClip, "click", json_false());
         haspPublishJsonl(jClip);

         if (rectFill)
            haspPublishJsonl(rect(base+5, base+2, 0, inkTop - inkBottom, inkRight - inkLeft, inkBottom - inkTop, levelColor.c_str()));   // fill
         else
         {
            json_t* jFill {haspLabel(pageNo, base+5, base+2, 0, top - inkBottom, size, size, solidChar.c_str(), 0, levelColor.c_str(), "center")};
            json_object_set_new(jFill, "text_font", json_string(font));
            haspPublishJsonl(jFill);
         }

         if (rectFill)
         {
            json_t* jFrame {haspLabel(pageNo, base+7, base, ix, top, size, size, haspMdiChar(name.c_str()).c_str(), 0, ref.colorOff.c_str(), "center")};
            json_object_set_new(jFrame, "text_font", json_string(font));
            haspPublishJsonl(jFrame);
         }
         else if (!outlineChar.empty())
         {
            json_t* jFrame {haspLabel(pageNo, base+7, base, ix, top, size, size, outlineChar.c_str(), 0, "#707070", "center")};
            json_object_set_new(jFrame, "text_font", json_string(font));
            haspPublishJsonl(jFrame);
         }

         haspPublishJsonl(haspLabel(pageNo, base+3, base, ix + size + 6, iy + (ih - valueFont - smallFont - 12) / 2, iw - size - 6, valueFont + 6, valueText.c_str(), valueFont, colorText, "center"));
         haspPublishJsonl(haspLabel(pageNo, base+6, base, ix + size + 6, iy + (ih - valueFont - smallFont - 12) / 2 + valueFont + 8, iw - size - 6, smallFont + 6, "-- %", smallFont, colorDim, "center"));

         ref.valueId = base + 3;
         ref.extraId = base + 6;
         ref.size = size;
         ref.top = top;
         ref.inkTop = inkTop;
         ref.inkBottom = inkBottom;
         ref.rectFill = rectFill;
         break;
      }

      case hwtBalance:
      {
         // horizontal trough with zero inside (centered for a symmetric scale), the fill grows
         // from zero to the left (negative, red) or to the right (positive, green); value above,
         // 5 scale marks below (min, min/2, 0, max/2, max) colored by side

         bool invert {getBoolFromJson(jOpts, "invert", false)};
         std::string colorNeg {haspColor(getStringFromJson(jOpts, "color", ""), colorCritical)};
         std::string colorPos {haspColor(getStringFromJson(jOpts, "colorOn", ""), colorPositive)};
         int troughH {getIntFromJson(jOpts, "barwidth", 0)};     // 'Balkenbreite', 7 is the dialog default of other types

         if (troughH <= 7)
            troughH = small ? 16 : 22;

         troughH = std::clamp(troughH, 8, std::max(8, ih / 2));
         int labelW {small ? 40 : 56};
         int labelH {smallFont + 4};
         int gap {std::clamp((ih - (valueFont + 6) - troughH - labelH) / 2, 0, 6)};   // 4 rows: no room for gaps
         int total {valueFont + 6 + gap + troughH + gap + labelH};
         int top {iy + std::max(0, (ih - total) / 2)};
         int troughX {ix + labelW / 2};
         int troughW {iw - labelW};
         int troughY {top + valueFont + 6 + gap};
         int innerX {2};
         int innerW {troughW - 4};
         double range {(double)scaleMax - scaleMin};

         auto xOf = [&](double v) { return innerX + (int)lround((v - scaleMin) / range * innerW); };
         int zeroX {xOf(std::clamp(0.0, (double)scaleMin, (double)scaleMax))};   // fill starts at the edge if zero is outside
         bool zeroInside {scaleMin < 0 && scaleMax > 0};

         auto rect = [&](int id, int parent, int rx, int ry, int rw, int rh, const char* color, int radius)
         {
            json_t* j {haspObj(pageNo, id, "obj", parent, rx, ry, rw, rh)};
            json_object_set_new(j, "bg_color", json_string(color));
            json_object_set_new(j, "bg_grad_color", json_string(color));
            json_object_set_new(j, "bg_grad_dir", json_integer(0));
            json_object_set_new(j, "radius", json_integer(radius));
            json_object_set_new(j, "border_width", json_integer(0));
            json_object_set_new(j, "click", json_false());
            return j;
         };

         haspPublishJsonl(haspLabel(pageNo, base+3, base, ix, top, iw, valueFont + 6, valueText.c_str(), valueFont, colorText, "center"));

         json_t* jTrough {rect(base+2, base, troughX, troughY, troughW, troughH, colorBarBg, troughH / 2)};
         json_object_set_new(jTrough, "border_width", json_integer(2));
         json_object_set_new(jTrough, "border_color", json_string("#545454"));
         json_object_set_new(jTrough, "clip_corner", json_integer(1));   // style attributes are parsed with atoi, 'true' would be 0
         haspPublishJsonl(jTrough);

         // the fill is a pill (own radius, the panel does not clip children to the rounded trough),
         // a square patch of the same color covers its rounding at the zero end

         int fillR {(troughH - 4) / 2};
         haspPublishJsonl(rect(base+4, base+2, zeroX, innerX, 1, troughH - 4, colorPos.c_str(), fillR));               // fill
         haspPublishJsonl(rect(base+16, base+2, zeroX, innerX, 1, troughH - 4, colorPos.c_str(), 0));                  // patch
         if (zeroInside)
            haspPublishJsonl(rect(base+5, base, troughX + zeroX - 1, troughY - 3, 2, troughH + 6, colorScale, 0));    // zero mark

         // crit limits as red marks (-1 / unset = off)

         const char* const critKeys[2] {"critmin", "critmax"};

         for (int i = 0; i < 2; i++)
         {
            int crit {getIntFromJson(jOpts, critKeys[i], -1)};

            if (crit != -1 && crit > scaleMin && crit < scaleMax)
               haspPublishJsonl(rect(base+17+i, base, troughX + xOf(crit) - 1, troughY - 3, 2, troughH + 6, colorCritical, 0));
         }

         // zero inside the range: min, min/2, 0, max/2, max (min, 0, max with crit limits, ids for 5 marks only),
         // otherwise min and max; the crit values are labeled in red at their line, close marks are dropped

         std::vector<std::pair<double, std::string>> marks;
         std::vector<double> crits;

         for (int i = 0; i < 2; i++)
         {
            int crit {getIntFromJson(jOpts, critKeys[i], -1)};

            if (crit != -1 && crit > scaleMin && crit < scaleMax)
               crits.push_back(crit);
         }

         std::vector<double> std_;

         if (zeroInside)
            std_ = crits.empty() ? std::vector<double>{(double)scaleMin, scaleMin / 2.0, 0, scaleMax / 2.0, (double)scaleMax}
                                 : std::vector<double>{(double)scaleMin, 0, (double)scaleMax};
         else
            std_ = {(double)scaleMin, (double)scaleMax};

         for (double m : std_)
         {
            bool close {false};

            for (double c : crits)
               if (fabs(c - m) / range < 0.12)
                  close = true;

            if (!close)
               marks.push_back({m, m < 0 ? colorNeg : m > 0 ? colorPos : colorScale});
         }

         for (double c : crits)
            marks.push_back({c, colorCritical});

         for (size_t i = 0; i < marks.size() && i < 5; i++)
         {
            int xMark {troughX + xOf(marks[i].first)};
            const char* color {marks[i].second.c_str()};
            char text[30];

            haspPublishJsonl(rect(base+6+i, base, xMark - 1, troughY + troughH + 1, 2, 4, color, 0));

            if (fabs(marks[i].first - lround(marks[i].first)) < 0.05)
               snprintf(text, sizeof(text), "%ld", lround(marks[i].first));
            else
               snprintf(text, sizeof(text), "%.1f", marks[i].first);

            haspPublishJsonl(haspLabel(pageNo, base+11+i, base, xMark - labelW / 2, troughY + troughH + gap, labelW, labelH, text, smallFont, color, "center"));
         }

         ref.valueId = base + 3;
         ref.extraId = base + 4;
         ref.patchId = base + 16;
         ref.fillRadius = fillR;
         ref.innerX = innerX;
         ref.innerW = innerW;
         ref.zeroX = zeroX;
         ref.invert = invert;
         ref.colorNeg = colorNeg;
         ref.colorPos = colorPos;
         break;
      }

      case hwtTimer:
      {
         // countdown running on the panel itself (firmware command custom/timer, see openHASP/README.md):
         // mm:ss label (touch = start/stop, long press = reset), progress bar and the buttons
         // -1 / +1 / +5 minutes / Start-Stop; the buttons call the firmware locally via 'action',
         // the firmware updates label, bar and button text and beeps when the time is up

         int minutes {std::clamp(getIntFromJson(jOpts, "minutes", 10), 1, 60)};
         int labelFont {small ? 24 : std::clamp(ih / 3, 40, 72)};       // grows with the card (2 rows)
         int labelH {labelFont + 8};
         int barH {small ? 8 : 10};
         int btnH {std::clamp(ih - labelH - barH - 12, small ? 24 : 36, 80)};
         int btnFont {small ? smallFont : btnH >= 60 ? 32 : titleFont};
         int gap {std::clamp((ih - labelH - barH - btnH) / 2, 0, 6)};
         int total {labelH + gap + barH + gap + btnH};
         int top {iy + std::max(0, (ih - total) / 2)};

         // the step buttons: option 'steps' ("-1,1,5"), minutes or seconds with suffix 's' ("-30s,30s,5"),
         // plus the Start/Stop button

         std::vector<int> steps;      // seconds

         for (const auto& s : split(getStringFromJson(jOpts, "steps", "-1,1,5"), ','))
         {
            double v {atof(s.c_str())};
            int sec {(int)lround(s.find('s') != std::string::npos ? v : v * 60)};

            if (sec != 0 && steps.size() < 6)
               steps.push_back(sec);
         }

         json_t* jLabel {haspLabel(pageNo, base+2, base, ix, top, iw, labelH, "--:--", labelFont, colorDim, "center")};
         json_object_set_new(jLabel, "click", json_true());
         json_object_set_new(jLabel, "action", json_string("{\"up\":\"custom/timer toggle\",\"long\":\"custom/timer reset\"}"));
         haspPublishJsonl(jLabel);

         json_t* jBar {haspObj(pageNo, base+3, "bar", base, ix, top + labelH + gap, iw, barH)};
         json_object_set_new(jBar, "min", json_integer(0));
         json_object_set_new(jBar, "max", json_integer(minutes * 60));
         json_object_set_new(jBar, "val", json_integer(0));
         json_object_set_new(jBar, "anim_time", json_integer(300));
         json_object_set_new(jBar, "click", json_false());
         json_object_set_new(jBar, "bg_color", json_string(colorBarBg));
         json_object_set_new(jBar, "bg_grad_color", json_string(colorBarBg));
         json_object_set_new(jBar, "bg_grad_dir", json_integer(0));
         json_object_set_new(jBar, "border_width", json_integer(0));
         json_object_set_new(jBar, "radius", json_integer(barH / 2));
         json_object_set_new(jBar, "pad_top", json_integer(0));        // the theme padding would leave no room for the indicator
         json_object_set_new(jBar, "pad_bottom", json_integer(0));
         json_object_set_new(jBar, "pad_left", json_integer(0));
         json_object_set_new(jBar, "pad_right", json_integer(0));
         json_object_set_new(jBar, "bg_color10", json_string(colorFill));
         json_object_set_new(jBar, "bg_grad_color10", json_string(colorFill));
         json_object_set_new(jBar, "bg_grad_dir10", json_integer(0));
         json_object_set_new(jBar, "radius10", json_integer(barH / 2));
         haspPublishJsonl(jBar);

         int count {(int)steps.size() + 1};
         int btnW {(iw - (count - 1) * 6) / count};
         int btnY {top + labelH + gap + barH + gap};
         int startId {base + 4 + (int)steps.size()};

         for (int i = 0; i < count; i++)
         {
            char text[20];
            char action[60];

            if (i < (int)steps.size())
            {
               if (steps[i] % 60 == 0)
                  snprintf(text, sizeof(text), "%+d", steps[i] / 60);
               else
                  snprintf(text, sizeof(text), "%+ds", steps[i]);

               snprintf(action, sizeof(action), "{\"down\":\"custom/timer add %d\"}", steps[i]);
            }
            else
            {
               strcpy(text, "Start");
               strcpy(action, "{\"down\":\"custom/timer toggle\"}");
            }

            json_t* jBtn {haspObj(pageNo, base+4+i, "btn", base, ix + i * (btnW + 6), btnY, btnW, btnH)};
            json_object_set_new(jBtn, "text", json_string(text));
            json_object_set_new(jBtn, "text_font", json_integer(btnFont));
            json_object_set_new(jBtn, "text_color", json_string(colorText));
            json_object_set_new(jBtn, "bg_color", json_string("#3a3a3a"));
            json_object_set_new(jBtn, "bg_grad_color", json_string("#3a3a3a"));
            json_object_set_new(jBtn, "bg_grad_dir", json_integer(0));
            json_object_set_new(jBtn, "radius", json_integer(4));
            json_object_set_new(jBtn, "border_width", json_integer(0));
            json_object_set_new(jBtn, "outline_width", json_integer(0));
            json_object_set_new(jBtn, "shadow_width", json_integer(0));
            json_object_set_new(jBtn, "action", json_string(action));
            haspPublishJsonl(jBtn);
         }

         // bind the firmware timer to the objects; arrives before the objects (the jsonl messages
         // are paused), the firmware retries the display until they exist

         char cfg[80];
         snprintf(cfg, sizeof(cfg), "config %d %d %d %d %d", pageNo, base+2, base+3, startId, minutes * 60);
         haspPublish("custom/timer", cfg);
         break;
      }

      case hwtChoice:
      {
         // the choices of the valuefact as button matrix, the current value is the checked
         // button (one_check), a touch sends the choice like the dashboard choice widget

         auto tuple {split(key, ':')};
         const std::string& type {tuple[0]};
         uint address {tuple.size() > 1 ? (uint)strtoul(tuple[1].c_str(), nullptr, 0) : 0};

         if (sensors.count(type) && sensors[type].count(address))
            for (const auto& choice : split(sensors[type][address].choices, ','))
               if (!choice.empty())
                  ref.choices.push_back(choice);

         if (ref.choices.empty())
         {
            haspPublishJsonl(haspLabel(pageNo, base+2, base, ix, iy + 4, iw, ih - 8, "keine Auswahl", smallFont, colorDim, "center"));
            break;
         }

         int perRow {ref.choices.size() <= 4 ? 2 : 3};
         int rows {((int)ref.choices.size() + perRow - 1) / perRow};
         json_t* jOptions {json_array()};

         for (size_t i = 0; i < ref.choices.size(); i++)
         {
            if (i && i % perRow == 0)
               json_array_append_new(jOptions, json_string("\n"));

            json_array_append_new(jOptions, json_string(ref.choices[i].c_str()));
         }

         json_array_append_new(jOptions, json_string(""));     // terminator of the LVGL map

         json_t* jMatrix {haspObj(pageNo, base+2, "btnmatrix", base, ix, iy, iw, ih)};

         json_object_set_new(jMatrix, "options", jOptions);
         json_object_set_new(jMatrix, "toggle", json_true());
         json_object_set_new(jMatrix, "one_check", json_true());
         json_object_set_new(jMatrix, "val", json_integer(-1));
         json_object_set_new(jMatrix, "text_font", json_integer(rows > 2 || small ? smallFont : titleFont));
         json_object_set_new(jMatrix, "bg_opa", json_integer(0));
         json_object_set_new(jMatrix, "border_width", json_integer(0));
         json_object_set_new(jMatrix, "pad_inner", json_integer(4));
         json_object_set_new(jMatrix, "pad_left", json_integer(0));
         json_object_set_new(jMatrix, "pad_right", json_integer(0));
         json_object_set_new(jMatrix, "pad_top", json_integer(0));
         json_object_set_new(jMatrix, "pad_bottom", json_integer(0));
         json_object_set_new(jMatrix, "radius40", json_integer(4));              // the buttons (part 'items')
         json_object_set_new(jMatrix, "border_width40", json_integer(0));
         json_object_set_new(jMatrix, "bg_color40", json_string("#3a3a3a"));
         json_object_set_new(jMatrix, "bg_color41", json_string(ref.colorOn.c_str()));   // checked = current value
         json_object_set_new(jMatrix, "text_color40", json_string(ref.colorOff.c_str()));
         json_object_set_new(jMatrix, "text_color41", json_string(colorText));
         haspPublishJsonl(jMatrix);
         break;
      }

      case hwtValue:
      default:
      {
         // value and unit in one line (the unit is appended by haspPublishSensor())

         // the unit dimmed by the LVGL recolor syntax '#rrggbb text#' (see haspValueText()), openHASP
         //   enables recolor for all labels (there is no attribute 'recolor')

         int valueY {iy + (ih - valueFont - 8) / 2};
         json_t* jValue {haspLabel(pageNo, base+2, base, ix, valueY, iw, valueFont + 8, haspValueText("--", unit).c_str(), valueFont, colorText, "center")};
         haspPublishJsonl(jValue);
         ref.valueId = base + 2;
         break;
      }
   }

   if (widgetType == hwtWeather)
      haspObjects["WEA:0x01"].push_back(ref);     // updated with the forecast
   else if (widgetType != hwtTime)
      haspObjects[key].push_back(ref);

   haspPublishJsonl(nullptr);     // one message per card

   return done;
}

//***************************************************************************
// Values
//   called for every sensor change (via mqttHaPublish) and after sending
//   the pages; commands are batched into 'json' messages:
//   ["p1b12.val=23","p1b13.text=23.4 °C", ...]
//***************************************************************************

namespace
{
   // the option 'colorCondition', same syntax and meaning as on the dashboard (getWidgetColor() of
   //   dashboard.js): comma separated '<val><op><color>', op one of <>, <=, >=, <, >, =, ~
   //   ('~': the text contains val); compared is 'val op value', e.g. '30<#ff0000' -> red if
   //   30 < value. The first matching item wins, empty if none matches

   std::string haspConditionColor(const std::string& condition, double value, const std::string& text, bool isText)
   {
      static const char* const ops[] {"<>", "<=", ">=", "<", ">", "=", "~"};

      auto trimmed = [](std::string s) {
         s.erase(0, s.find_first_not_of(" \t"));
         s.erase(s.find_last_not_of(" \t") + 1);
         return s;
      };

      for (const auto& item : split(condition, ','))
      {
         for (const char* op : ops)
         {
            size_t pos {item.find(op)};

            if (pos == std::string::npos)
               continue;

            std::string val {trimmed(item.substr(0, pos))};
            std::string color {trimmed(item.substr(pos + strlen(op)))};
            std::string sop {op};
            bool match {false};

            char* end {};
            double threshold {strtod(val.c_str(), &end)};
            bool numeric {!val.empty() && end && *end == 0};
            double actual {value};

            if (isText && numeric)                         // a text sensor with a number
            {
               char* tend {};
               actual = strtod(text.c_str(), &tend);
               numeric = !text.empty() && tend && *tend == 0;
            }

            if (sop == "~")
               match = text.find(val) != std::string::npos;
            else if (!numeric)
               match = sop == "=" ? text == val : sop == "<>" ? text != val
                  : sop == "<" ? val < text : sop == ">" ? val > text : sop == "<=" ? val <= text : val >= text;
            else
               match = sop == "=" ? threshold == actual : sop == "<>" ? threshold != actual
                  : sop == "<" ? threshold < actual : sop == ">" ? threshold > actual : sop == "<=" ? threshold <= actual : threshold >= actual;

            if (match)
               return color;

            break;                                         // only the first operator of the item counts
         }
      }

      return "";
   }

   std::string haspFormatValue(double value)
   {
      char buf[50];

      if (fabs(value - round(value)) < 0.05 || fabs(value) >= 1000)
         snprintf(buf, sizeof(buf), "%.0f", value);
      else
         snprintf(buf, sizeof(buf), "%.1f", value);

      return buf;
   }
}

void HomeCtl::haspQueueCommand(const std::string& objAttr, const std::string& value)
{
   auto it = haspLastSent.find(objAttr);

   if (it != haspLastSent.end() && it->second == value)
      return;                                   // unchanged

   haspLastSent[objAttr] = value;
   haspPending.push_back(objAttr + "=" + value);
}

int HomeCtl::haspFlushCommands()
{
   int status {success};

   while (!haspPending.empty())
   {
      json_t* jArray {json_array()};
      size_t size {2};

      while (!haspPending.empty() && size + haspPending.front().size() + 3 < (size_t)maxLineLength)
      {
         size += haspPending.front().size() + 3;
         json_array_append_new(jArray, json_string(haspPending.front().c_str()));
         haspPending.erase(haspPending.begin());
      }

      if (!json_array_size(jArray))
      {
         tell(eloAlways, "Warning: HASP: Dropping oversized command [%s]", haspPending.front().c_str());
         haspPending.erase(haspPending.begin());
         json_decref(jArray);
         continue;
      }

      char* payload {json_dumps(jArray, JSON_COMPACT)};
      json_decref(jArray);
      status = haspPublish("json", payload);
      free(payload);

      if (status != success)
      {
         haspPending.clear();
         return status;
      }
   }

   return status;
}

int HomeCtl::haspPublishSensor(const SensorData& sensor)
{
   if (haspMqttTopic.empty() || haspObjects.empty())
      return ignore;

   char* key {};
   asprintf(&key, "%s:0x%02x", sensor.type.c_str(), sensor.address);
   auto it = haspObjects.find(key);
   free(key);

   if (it == haspObjects.end())
      return ignore;

   bool isStatus {sensor.kind == "status"};
   bool on {sensor.valid() && (isStatus ? sensor.state : sensor.value != 0.0)};   // a stale sensor (device offline) is 'off', like on the dashboard
   bool working {sensor.working && sensor.valid()};
   std::string number {haspFormatValue(isStatus ? (double)sensor.state : sensor.value)};
   char obj[30];

   for (const auto& ref : it->second)
   {
      std::string withUnit {number + (ref.unit.empty() ? "" : " " + ref.unit)};

      switch (ref.widgetType)
      {
         case hwtMeter:
         case hwtMeterLevel:
            snprintf(obj, sizeof(obj), "p%db%d.val", ref.page, ref.objId);
            haspQueueCommand(obj, std::to_string((long)lround(sensor.value)));
            snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.valueId);
            haspQueueCommand(obj, withUnit);
            break;

         case hwtValue:
            snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.valueId);
            haspQueueCommand(obj, sensor.kind == "text" && !sensor.text.empty() ? sensor.text : haspValueText(number, ref.unit.c_str()));
            break;

         case hwtText:
         {
            // the panel knows no tabs (e.g. the table of the sun times SUN:0x01)

            std::string text {!sensor.text.empty() ? sensor.text : withUnit};
            std::replace(text.begin(), text.end(), '\t', ' ');
            snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.valueId);
            haspQueueCommand(obj, text);
            break;
         }

         case hwtSymbol:
            snprintf(obj, sizeof(obj), "p%db%d.val", ref.page, ref.objId);
            haspQueueCommand(obj, on ? "1" : "0");

            if (ref.symbolOn != ref.symbolOff)
            {
               snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.objId);
               haspQueueCommand(obj, on ? ref.symbolOn : ref.symbolOff);
            }

            if (ref.spinnerId)
            {
               snprintf(obj, sizeof(obj), "p%db%d.hidden", ref.page, ref.spinnerId);
               haspQueueCommand(obj, (ref.spin && on) || working ? "0" : "1");
            }
            break;

         case hwtLevel:
         {
            double range {ref.scaleMax - ref.scaleMin};
            double pct {range > 0 ? (sensor.value - ref.scaleMin) / range : 0};
            pct = std::clamp(pct, 0.0, 1.0);
            int inkHeight {ref.inkBottom - ref.inkTop};
            int fill {(int)lround(inkHeight * pct)};
            int clipY {ref.inkBottom - fill};

            snprintf(obj, sizeof(obj), "p%db%d.y", ref.page, ref.objId);
            haspQueueCommand(obj, std::to_string(clipY));
            snprintf(obj, sizeof(obj), "p%db%d.h", ref.page, ref.objId);
            haspQueueCommand(obj, std::to_string(std::max(fill, 1)));
            snprintf(obj, sizeof(obj), "p%db%d.y", ref.page, ref.objId + 3);      // the fill layer inside the clip container, aligned with the body
            haspQueueCommand(obj, std::to_string((ref.rectFill ? ref.inkTop : ref.top) - clipY));
            snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.valueId);
            haspQueueCommand(obj, withUnit);
            snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.extraId);
            haspQueueCommand(obj, std::to_string((int)lround(pct * 100)) + " %");
            break;
         }

         case hwtBalance:
         {
            // the fill grows from zero to the position of the value, color by side

            double v {ref.invert ? -sensor.value : sensor.value};
            double range {ref.scaleMax - ref.scaleMin};
            int xVal {ref.innerX + (int)lround((std::clamp(v, ref.scaleMin, ref.scaleMax) - ref.scaleMin) / range * ref.innerW)};
            const std::string& color {v < 0 ? ref.colorNeg : ref.colorPos};
            int fillX {std::min(xVal, ref.zeroX)};
            int fillW {std::max(std::abs(xVal - ref.zeroX), 1)};
            int patchW {std::min(fillW, ref.fillRadius)};
            int patchX {xVal < ref.zeroX ? ref.zeroX - patchW : ref.zeroX};

            snprintf(obj, sizeof(obj), "p%db%d.x", ref.page, ref.extraId);
            haspQueueCommand(obj, std::to_string(fillX));
            snprintf(obj, sizeof(obj), "p%db%d.w", ref.page, ref.extraId);
            haspQueueCommand(obj, std::to_string(fillW));
            snprintf(obj, sizeof(obj), "p%db%d.bg_color", ref.page, ref.extraId);
            haspQueueCommand(obj, color);
            snprintf(obj, sizeof(obj), "p%db%d.x", ref.page, ref.patchId);
            haspQueueCommand(obj, std::to_string(patchX));
            snprintf(obj, sizeof(obj), "p%db%d.w", ref.page, ref.patchId);
            haspQueueCommand(obj, std::to_string(patchW));
            snprintf(obj, sizeof(obj), "p%db%d.bg_color", ref.page, ref.patchId);
            haspQueueCommand(obj, color);
            snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.valueId);
            haspQueueCommand(obj, withUnit);
            snprintf(obj, sizeof(obj), "p%db%d.text_color", ref.page, ref.valueId);
            haspQueueCommand(obj, sensor.value == 0.0 ? colorText : color);
            break;
         }

         case hwtWeather:
            haspPublishWeather(ref, sensor);
            break;

         case hwtChoice:
         {
            // the checked button is the one with the sensor text, -1 = none

            int index {-1};

            for (size_t i = 0; i < ref.choices.size(); i++)
               if (ref.choices[i] == sensor.text)
                  index = i;

            snprintf(obj, sizeof(obj), "p%db%d.val", ref.page, ref.objId);
            haspQueueCommand(obj, std::to_string(index));
            break;
         }

         case hwtSymbolValue:
            snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.valueId);
            haspQueueCommand(obj, ref.showText ? sensor.text : isStatus ? std::string(on ? "An" : "Aus") : withUnit);

            if (ref.spinnerId)
            {
               snprintf(obj, sizeof(obj), "p%db%d.hidden", ref.page, ref.spinnerId);
               haspQueueCommand(obj, (ref.spin && on) || working ? "0" : "1");
            }

            if (isStatus)
            {
               snprintf(obj, sizeof(obj), "p%db%d.text_color", ref.page, ref.objId);
               haspQueueCommand(obj, on ? ref.colorOn : ref.colorOff);

               if (ref.symbolOn != ref.symbolOff)
               {
                  snprintf(obj, sizeof(obj), "p%db%d.text", ref.page, ref.objId);
                  haspQueueCommand(obj, on ? ref.symbolOn : ref.symbolOff);
               }
            }
            break;

         default:
            break;
      }

      // option 'colorCondition': like on the dashboard the symbol (Symbol, SymbolValue) resp. the
      //   value / text (Value, Text, MeterLevel) gets the color of the first matching condition,
      //   otherwise its normal color

      if (!ref.colorCondition.empty())
      {
         bool isText {ref.widgetType == hwtText || sensor.kind == "text"};
         std::string text {isText ? sensor.text : number};
         std::string color {haspConditionColor(ref.colorCondition, isStatus ? (double)sensor.state : sensor.value, text, isText)};
         std::string matched {color.empty() ? "" : haspColor(color.c_str(), colorText)};

         switch (ref.widgetType)
         {
            case hwtSymbol:
               snprintf(obj, sizeof(obj), "p%db%d.text_color", ref.page, ref.objId);
               haspQueueCommand(obj, !matched.empty() ? matched : ref.colorOff);
               snprintf(obj, sizeof(obj), "p%db%d.text_color01", ref.page, ref.objId);   // state checked (on)
               haspQueueCommand(obj, !matched.empty() ? matched : ref.colorOn);
               break;

            case hwtSymbolValue:
               snprintf(obj, sizeof(obj), "p%db%d.text_color", ref.page, ref.objId);
               haspQueueCommand(obj, !matched.empty() ? matched : isStatus && on ? ref.colorOn : ref.colorOff);
               break;

            case hwtValue:
            case hwtText:
            case hwtMeterLevel:
               snprintf(obj, sizeof(obj), "p%db%d.text_color", ref.page, ref.valueId);
               haspQueueCommand(obj, !matched.empty() ? matched : colorText);
               break;

            default:
               break;
         }
      }
   }

   return haspFlushCommands();
}

//***************************************************************************
// Publish Weather (card 'Weather')
//   sensor WEA:0x01: { "city": "...", "forecasts": [ { time, icon, detail, temp, pop, ... }, ... ] }
//   in 3 hour steps; the first step is the current weather (like the other WEA sensors)
//***************************************************************************

void HomeCtl::haspPublishWeather(const HaspObjRef& ref, const SensorData& sensor)
{
   static const char* const weekdays[] { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" };

   json_t* jWeather {sensor.valid() ? jsonLoad(sensor.text.c_str(), 0, true) : nullptr};
   json_t* jForecasts {jWeather ? json_object_get(jWeather, "forecasts") : nullptr};
   char obj[30];

   auto set = [&](int id, const char* attr, const std::string& value) {
      snprintf(obj, sizeof(obj), "p%db%d.%s", ref.page, id, attr);
      haspQueueCommand(obj, value);
   };

   if (!json_is_array(jForecasts) || !json_array_size(jForecasts))
   {
      set(ref.valueId, "text", "--");
      set(ref.extraId, "text", "keine Vorhersage");
      json_decref(jWeather);
      return;
   }

   auto dayOf = [](time_t t) { tm tmBuf; localtime_r(&t, &tmBuf); return (tmBuf.tm_year + 1900) * 1000 + tmBuf.tm_yday; };
   auto hourOf = [](time_t t) { tm tmBuf; localtime_r(&t, &tmBuf); return tmBuf.tm_hour; };
   auto temp = [](double t) { return haspFormatValue(round(t)) + "°"; };

   // per day: max, min, max. rain probability and the symbol around noon

   struct Day { int key {0}; time_t time {0}; double max {-100}; double min {100}; int pop {0}; std::string icon; int iconHourDiff {24}; };
   std::vector<Day> days;

   size_t index {0};
   json_t* jStep {};

   json_array_foreach(jForecasts, index, jStep)
   {
      time_t t {(time_t)getIntFromJson(jStep, "time", 0)};
      double tmp {getDoubleFromJson(jStep, "temp", 0.0)};

      if (days.empty() || days.back().key != dayOf(t))
         days.push_back({ dayOf(t), t });

      Day& day {days.back()};
      day.max = std::max(day.max, tmp);
      day.min = std::min(day.min, tmp);
      day.pop = std::max(day.pop, (int)getIntFromJson(jStep, "pop", 0));

      if (abs(hourOf(t) - 13) < day.iconHourDiff)
      {
         day.iconHourDiff = abs(hourOf(t) - 13);
         day.icon = getStringFromJson(jStep, "icon", "");
      }
   }

   // now (the first step)

   json_t* jNow {json_array_get(jForecasts, 0)};
   HaspWeatherSymbol ws {haspWeatherSymbol(getStringFromJson(jNow, "icon", ""))};

   set(ref.objId, "text", haspMdiChar(ws.symbol));
   set(ref.objId, "text_color", ws.color);
   set(ref.valueId, "text", haspValueText(haspFormatValue(getDoubleFromJson(jNow, "temp", 0.0)), "°C"));
   set(ref.extraId, "text", getStringFromJson(jNow, "detail", ""));

   if (ref.infoId)
   {
      const Day& today {days.front()};
      std::string info {temp(today.max) + " " + colorDim + " / " + temp(today.min) + "#"};

      if (today.pop >= 10)
         info += "   Regen " + std::to_string(today.pop) + " %";

      set(ref.infoId, "text", info);
   }

   // the next days

   for (int d = 0; d < ref.days; d++)
   {
      int id {ref.dayId + d * 3};

      if (d + 1 >= (int)days.size())       // the forecast covers 5 days, the last one partly
      {
         set(id, "text", "");
         set(id+1, "text", "");
         set(id+2, "text", "");
         continue;
      }

      const Day& day {days[d + 1]};
      time_t t {day.time};
      tm tmBuf;
      localtime_r(&t, &tmBuf);
      HaspWeatherSymbol dws {haspWeatherSymbol(day.icon)};

      set(id, "text", weekdays[tmBuf.tm_wday]);
      set(id+1, "text", haspMdiChar(dws.symbol));
      set(id+1, "text_color", dws.color);
      set(id+2, "text", temp(day.max) + " " + colorDim + " " + temp(day.min) + "#");
   }

   json_decref(jWeather);
}

int HomeCtl::haspPublishAllValues()
{
   if (haspMqttTopic.empty())
      return ignore;

   int count {0};

   for (const auto& it : haspObjects)
   {
      auto tuple = split(it.first, ':');

      if (tuple.size() < 2)
         continue;

      int address {(int)strtoul(tuple[1].c_str(), nullptr, 0)};

      if (!sensors.count(tuple[0]) || !sensors[tuple[0]].count(address))
         continue;

      const SensorData& sensor {sensors[tuple[0]][address]};

      if (!sensor.valid() && !sensor.last() && sensor.kind != "status")
         continue;                              // never got a value yet

      haspPublishSensor(sensor);
      count++;
   }

   // date of the Time widgets (german weekday)

   if (!haspDateLabels.empty())
   {
      static const char* const weekdays[] { "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag" };
      time_t now {time(0)};
      const tm* t {localtime(&now)};
      char date[60];
      char obj[30];

      snprintf(date, sizeof(date), "%s, %02d.%02d.%04d", weekdays[t->tm_wday], t->tm_mday, t->tm_mon+1, t->tm_year+1900);

      for (const auto& label : haspDateLabels)
      {
         snprintf(obj, sizeof(obj), "p%db%d.text", label.first, label.second);
         haspQueueCommand(obj, date);
      }

      haspFlushCommands();
   }

   if (count && !haspLastSent.empty())
      tell(eloDebug, "HASP: Checked values of %d sensors", count);

   return done;
}

//***************************************************************************
// HASP Controllable
//   the sensor can be switched by a touch on its symbol (the same ways as 'toggleio' of the
//   WEBIF): MQTT command topic, script, scene, panel display, actor (light, blind, ...), GPIO out
//***************************************************************************

bool HomeCtl::haspControllable(const std::string& type, uint address)
{
   if (!isEmpty(lookupCommandTopic(type.c_str(), address)))
      return true;

   if (type == "SC" || type == "SCN" || type == "HASP" || isActor(type))
      return true;

   return type == "GPIO" && sensors.count(type) && sensors[type].count(address) && sensors[type][address].fct == "out";
}

//***************************************************************************
// Dispatch State (touch events of the panel)
//   topic:   hasp/<hostname>/state/p<page>b<id>
//   payload: {"event":"up","val":1}  (toggle buttons deliver the new value with 'up')
//   The symbols (Symbol, SymbolValue, SymbolText) are buttons; controllable sensors are switched like by the
//   WEBIF (MQTT command topic or toggleIo()), for all others the button state is reverted
//   to the sensor state.
//***************************************************************************

int HomeCtl::haspDispatchState(const char* topic, const char* message)
{
   const char* obj {strrchr(topic, '/')};
   int page {0};
   int id {0};

   if (obj && strcmp(obj, "/statusupdate") == 0)     // remember the IP of the panel (screenshot link of the WEBIF)
   {
      json_t* jStatus {jsonLoad(message, 0, true)};

      if (jStatus)
      {
         std::string ip {getStringFromJson(jStatus, "ip", "")};

         if (!ip.empty() && ip != haspPanelIp)
         {
            tell(eloInfo, "HASP: Panel '%s' (%s) reachable at %s", getStringFromJson(jStatus, "node", ""), getStringFromJson(jStatus, "version", ""), ip.c_str());
            haspPanelIp = ip;
         }

         // memory: psram* and heapMaxBlock only with our firmware patch (openHASP/patches)

         haspMemory.heapFree = getIntFromJson(jStatus, "heapFree", na);
         haspMemory.heapFrag = getIntFromJson(jStatus, "heapFrag", na);
         haspMemory.heapMaxBlock = getIntFromJson(jStatus, "heapMaxBlock", na);
         haspMemory.psramFree = getIntFromJson(jStatus, "psramFree", na);
         haspMemory.psramSize = getIntFromJson(jStatus, "psramSize", na);
         haspMemory.uptime = getIntFromJson(jStatus, "uptime", na);
         haspMemory.at = time(0);

         // the idle state is reported (state/idle) only on a change -> after our start it comes from here

         std::string idle {getStringFromJson(jStatus, "idle", "")};

         if (!idle.empty() && idle != haspIdleState)
         {
            haspIdleState = idle;
            haspUpdateSensor();
         }

         json_decref(jStatus);

         json_t* oJson {json_object()};
         haspStatus2Json(oJson);
         pushOutMessage(oJson, "haspstatus");
      }

      return done;
   }

   if (obj && strcmp(obj, "/log") == 0)             // warning / error of the panel (firmware patch, log slot 2)
   {
      json_t* jLog {jsonLoad(message, 0, true)};

      if (!jLog)
         return ignore;

      HaspLogEntry entry;
      entry.time = time(0);
      entry.level = getStringFromJson(jLog, "level", "error");
      entry.tag = getStringFromJson(jLog, "tag", "");
      entry.text = getStringFromJson(jLog, "text", "");
      json_decref(jLog);

      tell(eloAlways, "HASP: Panel %s: %s: %s", entry.level.c_str(), entry.tag.c_str(), entry.text.c_str());

      haspLog.push_back(entry);
      haspLogTotal++;

      while (haspLog.size() > haspMaxLog)
         haspLog.pop_front();

      json_t* oJson {json_object()};
      haspStatus2Json(oJson);
      pushOutMessage(oJson, "haspstatus");

      return done;
   }

   if (obj && strcmp(obj, "/page") == 0)            // page change (e.g. by a swipe), see the 'up' below
   {
      haspPageChangedAt = cTimeMs::Now();
      haspCurrentPage = atoi(message);
      haspLastActivity = time(0);
      return done;
   }

   // the display was switched off by 'idle long' (HASP:0x01 off): the firmware keeps an offset on the
   //   idle time (hasp_set_sleep_state()), a touch switches the backlight on but the state stays 'long'
   //   and the idle cycle stops - only 'idle off' resets the offset. A touch reports 'backlight on'
   //   (first touch handler) -> wake it properly (not again right after our own 'idle off')

   if (obj && strcmp(obj, "/backlight") == 0)
   {
      json_t* jLight {jsonLoad(message, 0, true)};
      bool on {jLight && strcmp(getStringFromJson(jLight, "state", ""), "on") == 0};

      if (jLight)
         json_decref(jLight);

      if (on && haspIdleState == "long" && time(0) > haspWakeSentAt + 5)
      {
         tell(eloDetail, "HASP: Backlight on while idle 'long' (touch), wake the panel");
         haspPublish("idle", "off");
      }

      return done;
   }

   if (obj && strcmp(obj, "/idle") == 0)            // off (display on) / short (dimmed) / long (display off)
   {
      std::string idle {message};

      if (idle == "off" && haspIdleState != "off")   // woken by a touch or by us
         haspLastActivity = time(0);

      if (idle != haspIdleState)
      {
         tell(eloDetail, "HASP: Panel idle state '%s'", idle.c_str());
         haspIdleState = idle;
         haspUpdateSensor();

         json_t* oJson {json_object()};
         haspStatus2Json(oJson);
         pushOutMessage(oJson, "haspstatus");
      }

      return done;
   }

   if (!obj || sscanf(obj+1, "p%db%d", &page, &id) != 2)
      return ignore;                       // sensors, idle, ...

   json_t* jData {jsonLoad(message, 0, true)};

   if (!jData)
      return ignore;

   std::string event {getStringFromJson(jData, "event", "")};
   std::string text {getStringFromJson(jData, "text", "")};   // btnmatrix: the text of the pressed button
   int val {getIntFromJson(jData, "val", na)};
   json_decref(jData);

   haspLastActivity = time(0);              // any touch of an object (return to page 1)

   if (event != "up")
      return done;

   // the release of a swipe: the page changed while the finger was on the object -> no switching,
   //   the object (toggled by the panel itself) gets the state of the sensor again

   bool swiped {cTimeMs::Now() - haspPageChangedAt < 1000};

   for (const auto& it : haspObjects)
   {
      for (const auto& ref : it.second)
      {
         if (ref.page != page || ref.objId != id || (ref.widgetType != hwtSymbol && ref.widgetType != hwtSymbolValue && ref.widgetType != hwtChoice))
            continue;

         auto tuple = split(it.first, ':');

         if (tuple.size() < 2)
            return fail;

         const std::string& type {tuple[0]};
         uint address {(uint)strtoul(tuple[1].c_str(), nullptr, 0)};

         if (swiped)
         {
            tell(eloDetail, "HASP: Touch on '%s' (p%db%d) ignored, end of a swipe (page change)", it.first.c_str(), page, id);

            char attr[30];
            snprintf(attr, sizeof(attr), "p%db%d.val", page, id);
            haspLastSent.erase(attr);

            if (sensors.count(type) && sensors[type].count(address))
               haspPublishSensor(sensors[type][address]);

            return done;
         }

         // Choice: the selected text to the command topic (like the dashboard choice widget sends
         // 'toggleio' with action 'switch' and the value), without a topic the selection is reverted

         if (ref.widgetType == hwtChoice)
         {
            const char* choiceTopic {lookupCommandTopic(type.c_str(), address)};

            if (text.empty() && val >= 0 && val < (int)ref.choices.size())
               text = ref.choices[val];

            if (!isEmpty(choiceTopic) && !text.empty())
            {
               tell(eloAlways, "HASP: Choice on '%s' (p%db%d) -> '%s'", it.first.c_str(), page, id, text.c_str());
               switchCommand(type, address, "switch", choiceTopic, text.c_str());
            }
            else
            {
               tell(eloDetail, "HASP: Choice on '%s' (p%db%d) ignored, %s", it.first.c_str(), page, id, text.empty() ? "no text" : "no command topic");

               char attr[30];
               snprintf(attr, sizeof(attr), "p%db%d.val", page, id);
               haspLastSent.erase(attr);

               if (sensors.count(type) && sensors[type].count(address))
                  haspPublishSensor(sensors[type][address]);
            }

            return done;
         }

         // the same ways as 'toggleio' of the WEBIF (performToggleIo): sensors with a MQTT command
         // topic (e.g. KENWOOD, VICTRON, TASMOTA) are switched via the topic, the others via toggleIo()

         //   Symbol: the toggle button delivers the new state ('val'), SymbolValue / SymbolText: a plain
         //   button without 'val' -> toggled like a click on the dashboard symbol

         const char* cmdTopic {lookupCommandTopic(type.c_str(), address)};

         if (haspControllable(type, address) && (val != na || ref.widgetType == hwtSymbolValue))
         {
            if (val == na)
               val = !(sensors.count(type) && sensors[type].count(address) && sensors[type][address].state);

            tell(eloAlways, "HASP: Touch on '%s' (p%db%d) -> switch to %d%s", it.first.c_str(), page, id, val, !isEmpty(cmdTopic) ? " (command topic)" : "");

            if (!isEmpty(cmdTopic))
               switchCommand(type, address, "toggle", cmdTopic, val ? "1" : "0");
            else if (type == "SCN")
            {
               // a scene: a touch starts it resp. aborts the running one (like a click on the dashboard), its
               //   state can follow a condition ('state') - the button shows the state of the sensor again

               toggleIo(address, type.c_str());

               char attr[30];
               snprintf(attr, sizeof(attr), "p%db%d.val", page, id);
               haspLastSent.erase(attr);

               if (sensors.count(type) && sensors[type].count(address))
                  haspPublishSensor(sensors[type][address]);
            }
            else
               toggleIo(address, type.c_str(), val);
         }
         else
         {
            // not switchable: revert the button to the state of the sensor

            tell(eloDetail, "HASP: Touch on '%s' (p%db%d) ignored, sensor not controllable", it.first.c_str(), page, id);

            char attr[30];
            snprintf(attr, sizeof(attr), "p%db%d.val", page, id);
            haspLastSent.erase(attr);

            if (sensors.count(type) && sensors[type].count(address))
               haspPublishSensor(sensors[type][address]);
         }

         return done;
      }
   }

   return done;
}
