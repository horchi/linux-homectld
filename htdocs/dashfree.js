/*
 *  dashfree.js - dashboard layout 'free' (option 'layout' of the dashboard)
 *
 *  This code is distributed under the terms and conditions of the
 *  GNU GENERAL PUBLIC LICENSE. See the file COPYING for details.
 *
 */

// The dashboard is a raster of fixed 'cells' (quarter widget units), its columns share the whole width of
// the container - the arrangement is the same on all displays. On smaller displays first the blank columns at
// the left and right get smaller, the widgets (and rows) not until they need the whole width.
//
//   dashboard option 'freewidth'                - widgets (of width 1) per row, a cell is a quarter of it
//   widget options   'x', 'y'                   - position [half widgets], in steps of 0.5 (one cell)
//                    'widthfactor/heightfactor' - size like the other layouts (0.25 = one cell)
//
// Widgets without a position (new ones) take the first free place. On small displays (cells smaller
// than freeMinCell) the widgets are arranged automatically in the order of their positions.

const freeDefaultWidth = 8;
const freeUnit = 4;                     // cells of a widget of width / height 1
const freeMinCell = 35;                 // [px] below the widgets are arranged automatically
const freeNormalSize = 110;             // [px] half a widget, the themes reduce it for windows below 900px, here only for 'compact'
const freeGap = 6;                      // margin and padding of the widgets (see .widgetContainer > div)

var free = { 'pos' : {}, 'cols' : 0, 'cellW' : 0, 'cellH' : 0, 'offset' : 0, 'compact' : false };
var freeDrag = null;                    // the actual drag / resize
var freeResizeTimer = null;

function freeCssNumber(name, def)
{
   return parseFloat(getComputedStyle(document.documentElement).getPropertyValue(name)) || def;
}

function freeOptions()
{
   return (dashboards[actDashboard] && dashboards[actDashboard].options) || {};
}

// the row height factor of the dashboard (URL parameter, kiosk mode, dashboard option)

function freeHeightFactor()
{
   const useKioskHeight = kioskMode == 1 || kioskMode == 2 || kioskMode == 4;
   let options = freeOptions();

   return parseFloat(heightFactor) || parseFloat(useKioskHeight ? options.heightfactorKiosk : options.heightfactor) || 1;
}

//***************************************************************************
// Arrangement - { key : { x, y, w, h } } in cells
//***************************************************************************

// size of a widget, null - not shown: the spacers 'Zeilenumbruch' / 'Zentrieren' without title have
//   no meaning here, with a title they are a heading over the whole width (as long as not positioned)

function freeSize(widget, cols)
{
   if (widget.widgettype == 10 && widget.linefeed) {
      if (isEmpty(widget.title) || widget.title.trim() == '')
         return null;
      if (widget.x == null)
         return { 'w' : cols, 'h' : freeUnit / 2 };
   }

   return { 'w' : Math.min(cols, Math.max(1, Math.round((parseFloat(widget.widthfactor) || 1) * freeUnit))),
            'h' : Math.max(1, Math.round((parseFloat(widget.heightfactor) || 1) * freeUnit)) };
}

function freeToCell(value)              // stored position [half widgets] -> cell
{
   return Math.max(0, Math.round((parseFloat(value) || 0) * freeUnit / 2));
}

function freeOverlap(a, b)
{
   return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

function freeCollides(p, pos, except)
{
   for (let key in pos) {
      if (key != except && freeOverlap(p, pos[key]))
         return true;
   }

   return false;
}

function freeBottom(pos)
{
   return Object.values(pos).reduce((bottom, p) => Math.max(bottom, p.y + p.h), 0);
}

function freeSorted(pos)         // the keys from top left to bottom right
{
   return Object.keys(pos).sort((a, b) => pos[a].y - pos[b].y || pos[a].x - pos[b].x);
}

// first free place for p from row 'y' on

function freeFirstPlace(p, pos, cols, y = 0)
{
   for (p.y = y; ; p.y++) {
      for (p.x = 0; p.x + p.w <= cols; p.x++) {
         if (!freeCollides(p, pos))
            return p;
      }
   }
}

function freeArrange(widgets, cols)
{
   let wanted = {};
   let pos = {};
   let open = [];

   for (let key in widgets) {
      let size = freeSize(widgets[key], cols);

      if (!size)
         continue;

      if (widgets[key].x != null && widgets[key].y != null)
         wanted[key] = { ...size, 'x' : Math.min(freeToCell(widgets[key].x), cols - size.w),
                         'y' : freeToCell(widgets[key].y) };
      else
         open.push([key, size]);
   }

   for (let key of freeSorted(wanted)) {
      while (freeCollides(wanted[key], pos))
         wanted[key].y++;
      pos[key] = wanted[key];
   }

   // no positions at all (new or imported dashboard): row by row in the order of the widgets, with the line feeds

   if (open.length && !Object.keys(pos).length) {
      let top = 0;
      let last = null;

      for (let key in widgets) {
         let size = freeSize(widgets[key], cols);

         if (widgets[key].widgettype == 10 && widgets[key].linefeed) {
            top = freeBottom(pos);
            last = null;
         }

         if (!size)
            continue;

         let p = { ...size, 'x' : last ? last.x + last.w : 0, 'y' : last ? last.y : top };

         while (p.x + p.w > cols || freeCollides(p, pos)) {
            if (++p.x + p.w > cols) {
               p.x = 0;
               p.y++;
            }
         }

         pos[key] = last = p;

         if (widgets[key].widgettype == 10 && widgets[key].linefeed) {
            top = p.y + p.h;
            last = null;
         }
      }
   }
   else {
      for (let [key, size] of open)
         pos[key] = freeFirstPlace({ ...size }, pos, cols);
   }

   return pos;
}

// small displays: the order of the arrangement, but only as wide as the display, the
//   rest of the rows is filled by the widgets; blank spacers aren't needed

function freeArrangeCompact(arranged, widgets, cols)
{
   let pos = {};
   let y = 0;

   for (let key of freeSorted(arranged)) {
      if (widgets[key].widgettype == 10 && (isEmpty(widgets[key].title) || widgets[key].title.trim() == ''))
         continue;

      let p = { 'w' : Math.min(cols, Math.max(widgets[key].widgettype == 10 ? freeUnit / 2 : freeUnit, arranged[key].w)), 'h' : arranged[key].h };

      pos[key] = freeFirstPlace(p, pos, cols, y);
      y = Math.max(0, p.y - freeUnit / 2);        // may fill the row beside, but doesn't jump far ahead of its order
   }

   for (let key of freeSorted(pos).reverse()) {
      let p = pos[key];
      while (p.x + p.w < cols && !freeCollides({ ...p, 'w' : p.w + 1 }, pos, key))
         p.w++;
   }

   return pos;
}

// the widgets which are completely at the place p change the place with the widget 'key',
//   null if not possible

function freeSwap(old, key, p)
{
   let hit = Object.keys(old).filter(k => k != key && freeOverlap(p, old[k]));

   if (!hit.length || p.w != old[key].w || p.h != old[key].h ||
       !hit.every(k => old[k].x >= p.x && old[k].y >= p.y && old[k].x + old[k].w <= p.x + p.w && old[k].y + old[k].h <= p.y + p.h))
      return null;

   let pos = {};

   for (let k in old)
      pos[k] = { ...old[k] };

   pos[key] = { ...p };

   for (let k of hit) {
      pos[k].x += old[key].x - p.x;
      pos[k].y += old[key].y - p.y;
   }

   return hit.some(k => freeCollides(pos[k], pos, k)) ? null : pos;
}

// a place with other widgets: up to one cell beside it, if they can change the place there (nobody
//   hits the cell exactly)

function freeSnap(old, key, p, cols)
{
   if (!freeCollides(p, old, key))
      return p;

   for (let [dx, dy] of [[0,0], [-1,0], [1,0], [0,-1], [0,1], [-1,-1], [1,-1], [-1,1], [1,1]]) {
      let q = { ...p, 'x' : p.x + dx, 'y' : p.y + dy };

      if (q.x >= 0 && q.x + q.w <= cols && q.y >= 0 && freeSwap(old, key, q))
         return q;
   }

   return p;
}

// the arrangement with the widget 'key' at the place p: widgets which were there completely change the
//   place with it, otherwise the widgets in the way move down; all others stay

function freeWithPlace(old, key, p)
{
   let pos = freeSwap(old, key, p);

   if (pos)
      return pos;

   pos = { [key] : { ...p } };

   for (let k of freeSorted(old)) {
      if (k == key)
         continue;

      let q = { ...old[k] };
      while (freeCollides(q, pos))
         q.y++;
      pos[k] = q;
   }

   return pos;
}

//***************************************************************************
// Layout
//***************************************************************************

function freeCalc(container, override)
{
   let options = freeOptions();
   let widgets = Object.assign({}, dashboards[actDashboard].widgets, override || {});
   let cellSize = size => (size * 2 + freeGap) / freeUnit;
   let themeW = freeCssNumber('--widgetWidthBase', freeNormalSize);
   let themeH = freeCssNumber('--widgetHeightBase', freeNormalSize);
   let baseW = cellSize(Math.max(themeW, freeNormalSize));
   let baseH = cellSize(Math.max(themeH, freeNormalSize));
   let cols = Math.max(freeUnit, Math.round((parseFloat(options.freewidth) || freeDefaultWidth) * freeUnit));
   let width = container.clientWidth || cols * baseW;
   let cellW = width / cols;

   free.pos = freeArrange(widgets, cols);
   free.offset = 0;

   // the used columns are centered, narrower than normal: take the space of the blank columns at the left
   //   and right (setup mode: they are needed to move the widgets)

   if (!setupMode && Object.keys(free.pos).length) {
      let left = Object.values(free.pos).reduce((x, p) => Math.min(x, p.x), cols);
      let used = Object.values(free.pos).reduce((x, p) => Math.max(x, p.x + p.w), 0) - left;

      cellW = Math.max(cellW, Math.min(baseW, width / used));
      free.offset = (width - used * cellW) / 2 - left * cellW;
   }

   free.compact = cellW < freeMinCell;

   if (free.compact) {
      baseW = cellSize(themeW);
      baseH = cellSize(themeH);
      cols = Math.min(cols, Math.max(2, Math.floor(width / (baseW * 2))) * 2);      // whole half widgets
      free.pos = freeArrangeCompact(free.pos, widgets, cols);
      free.offset = 0;
      cellW = width / cols;
   }

   free.cols = cols;
   free.cellW = cellW;

   // the rows: smaller with the columns, but higher than normal only on very wide displays

   free.cellH = Math.max(Math.min(free.cellW, baseW), free.cellW * 0.7) * baseH / baseW * freeHeightFactor();
}

// calculate the arrangement and place the widgets

function layoutFree(override)
{
   let container = document.getElementById('widgetContainer');

   if (!container || !dashboards[actDashboard])
      return;

   // the scrollbar of #container may appear by the new height and take width -> once more

   for (let i = 0; i < 2; i++) {
      let width = container.clientWidth;

      freeCalc(container, override);
      freeContainerHeight(container);

      if (container.clientWidth == width)
         break;
   }

   $(container)
      .toggleClass('freeSetup', setupMode && !free.compact)
      .css('--freeCellW', free.cellW + 'px')
      .css('--freeCellH', free.cellH + 'px');

   for (let key in dashboards[actDashboard].widgets)
      freePlace(key);
}

function freeContainerHeight(container)
{
   // setup mode: space to move widgets below the others

   container.style.height = Math.ceil((freeBottom(free.pos) + (setupMode && !free.compact ? freeUnit * 2 : 0)) * free.cellH) + 'px';
}

function freeRect(p)                    // [px] whole pixels, neighbours fit without a gap
{
   let left = Math.round(free.offset + p.x * free.cellW);
   let top = Math.round(p.y * free.cellH);

   return { 'left' : left, 'top' : top,
            'width' : Math.round(free.offset + (p.x + p.w) * free.cellW) - left - freeGap,
            'height' : Math.round((p.y + p.h) * free.cellH) - top - freeGap };
}

function freePlace(key, pos = free.pos)
{
   let elem = document.getElementById('div_' + key);

   if (!elem)
      return;

   elem.style.display = pos[key] ? '' : 'none';

   if (pos[key]) {
      let r = freeRect(pos[key]);

      for (let name in r)
         elem.style[name] = r[name] + 'px';
   }
}

// called by initWidget(), before the content is created (some widgets draw by the size of the element);
//   the 'Vorschau' of the widget setup may come with another size

function freeInitWidget(key, widget)
{
   let size = freeSize(widget, 1000);
   let known = freeSize(dashboards[actDashboard].widgets[key] || {}, 1000);

   if (JSON.stringify(size) != JSON.stringify(known) || free.preview == key || !free.pos[key]) {
      free.preview = JSON.stringify(size) != JSON.stringify(known) ? key : null;
      layoutFree({ [key] : widget });
   }
   else
      freePlace(key);
}

// size of the window changed: place the widgets, then draw them again (gauges, canvas, ...)

function freeResized()
{
   let width = free.cellW;
   let height = free.cellH;

   if (freeDrag)
      freeDragEnd(false);

   layoutFree();

   if (Math.abs(free.cellW - width) < 0.01 && Math.abs(free.cellH - height) < 0.01)
      return;

   clearTimeout(freeResizeTimer);
   freeResizeTimer = setTimeout(function() {
      if (layout != 'free' || currentPage != 'dashboard' || !document.getElementById('widgetContainer') || !dashboards[actDashboard])
         return;

      for (let key in dashboards[actDashboard].widgets) {
         initWidget(key, dashboards[actDashboard].widgets[key]);
         updateWidget(allSensors[key], true, dashboards[actDashboard].widgets[key]);
      }
   }, 250);
}

//***************************************************************************
// Store
//***************************************************************************

function freeStore(pos)
{
   let widgets = dashboards[actDashboard].widgets;
   let json = {};

   for (let key in widgets) {
      if (pos[key]) {
         widgets[key].x = pos[key].x * 2 / freeUnit;
         widgets[key].y = pos[key].y * 2 / freeUnit;
         widgets[key].widthfactor = pos[key].w / freeUnit;
         widgets[key].heightfactor = pos[key].h / freeUnit;
      }
      json[key] = widgets[key];         // the order (used by the other layouts) stays
   }

   socket.send({ "event" : "storedashboards", "object" : { [actDashboard] : { 'title' : dashboards[actDashboard].title, 'widgets' : json } } });
   socket.send({ "event" : "forcerefresh", "object" : { 'action' : 'dashboards' } });
}

// the layout of the shown dashboard is changed to 'free': take over the actual arrangement of the page
//   returns the widgets per row, null if the dashboard isn't shown

function freeTakeOver(did)
{
   let container = document.getElementById('widgetContainer');

   if (did != actDashboard || layout == 'free' || !container || !dashboards[did])
      return null;

   let widgets = dashboards[did].widgets;

   if (Object.values(widgets).some(w => w.x != null))         // was 'free' before
      return null;

   let cellW = gridColumnWidth();
   let cellH = (freeCssNumber('--widgetHeightBase', 110) * freeHeightFactor()) + freeGap / 2;
   let cols = Math.max(2, Math.floor(container.clientWidth / cellW));       // here half widgets
   let quarters = Object.values(widgets).some(w => (w.widthfactor || 1) * 2 % 1 || (w.heightfactor || 1) * 2 % 1);
   let round = value => quarters ? Math.round(value * 2) / 2 : Math.round(value);
   let base = container.getBoundingClientRect();
   let rects = {};
   let left = Infinity;

   for (let key in widgets) {
      let elem = document.getElementById('div_' + key);

      if (!elem || !freeSize(widgets[key], cols * freeUnit / 2))
         continue;

      rects[key] = elem.getBoundingClientRect();
      left = Math.min(left, rects[key].left);
   }

   let used = 0;
   let first = Object.values(rects).reduce((top, r) => Math.min(top, r.top), Infinity);

   for (let key in rects) {
      widgets[key].x = Math.max(0, round((rects[key].left - left) / cellW));
      widgets[key].y = Math.max(0, round((rects[key].top - first) / cellH));
      used = Math.max(used, widgets[key].x + freeSize(widgets[key], cols * freeUnit / 2).w * 2 / freeUnit);
   }

   // only the used columns (no blank border), but a few widgets shouldn't be blown up

   return Math.min(cols, Math.max(Math.ceil(used), Math.ceil(cols * 0.75))) / 2;
}

function freeCloseGaps()                // move all widgets up as far as possible
{
   let pos = {};

   for (let key of freeSorted(free.pos)) {
      let p = { ...free.pos[key] };
      while (p.y > 0 && !freeCollides({ ...p, 'y' : p.y - 1 }, pos))
         p.y--;
      pos[key] = p;
   }

   freeStore(pos);
}

//***************************************************************************
// The layouts 'flex' and 'grid': raster and change of the size in the setup mode
//   (the place results of the order of the widgets, moved by dragWidget() / dropWidget())
//***************************************************************************

// size [px] of a quarter widget incl. its margin, see initWidget()

function flowCellSize()
{
   return { 'w' : gridColumnWidth() / 2,
            'h' : (freeCssNumber('--widgetHeightBase', freeNormalSize) * 2 * freeHeightFactor() + freeGap) / freeUnit };
}

function flowRaster()
{
   let cell = flowCellSize();

   $('#widgetContainer')
      .toggleClass('flowSetup', setupMode ? true : false)
      .css('--freeCellW', cell.w + 'px')
      .css('--freeCellH', cell.h + 'px');
}

function flowSizeStart(elem, key)   // returns the additional data of the drag
{
   let cell = flowCellSize();
   let size = freeSize(dashboards[actDashboard].widgets[key], 1000);

   elem.setAttribute('draggable', false);          // not the drag and drop of the browser

   return { ...cell, 'size' : size, 'max' : Math.max(1, Math.floor(elem.parentElement.clientWidth / cell.w)) };
}

// the frame shows the new size, the widgets are arranged on releasing it

function flowSizeUpdate()
{
   let d = freeDrag;
   let dw = Math.round((d.x - d.startX) / d.flow.w);
   let dh = Math.round((d.y - d.startY + $('#container').scrollTop() - d.scroll) / d.flow.h);
   let p = { 'w' : dw ? Math.max(1, Math.min(d.flow.max, d.flow.size.w + dw)) : d.flow.size.w,
             'h' : Math.max(1, d.flow.size.h + dh) };

   d.target = p;

   $('.freeTarget')
      .attr('data-size', freeSizeText(p))
      .css({ 'left' : d.elem.offsetLeft - 2 + 'px', 'top' : d.elem.offsetTop - 2 + 'px',      // without the margin
             'width' : p.w * d.flow.w - freeGap + 'px', 'height' : p.h * d.flow.h - freeGap + 'px' });
}

function flowSizeEnd(d, store)
{
   let widget = dashboards[actDashboard] ? dashboards[actDashboard].widgets[d.key] : null;

   if (!store || !widget || !d.target || (d.target.w == d.flow.size.w && d.target.h == d.flow.size.h))
      return;

   widget.widthfactor = d.target.w / freeUnit;
   widget.heightfactor = d.target.h / freeUnit;
   freeStore({});
}

//***************************************************************************
// Move and resize (setup mode)
//   mouse: the whole widget, touch: only its title (the page has to be scrollable)
//   the corner at the bottom right changes the size (all layouts)
//***************************************************************************

function freeSizeText(p)
{
   return (p.w / freeUnit).toLocaleString() + ' x ' + (p.h / freeUnit).toLocaleString();
}

function freeInitDrag(container)
{
   container.addEventListener('pointerdown', freePointerDown, true);
   container.addEventListener('pointermove', freePointerMove);
   container.addEventListener('pointerup', function() { freeDragEnd(true); });
   container.addEventListener('pointercancel', function() { freeDragEnd(false); });
   container.addEventListener('dragstart', function(e) { if (layout == 'free' || freeDrag) e.preventDefault(); });
}

function freePointerDown(e)
{
   let flow = layout != 'free';

   if (freeDrag && !freeDrag.active)       // released outside of the container
      freeDragEnd(false);

   if (!setupMode || (!flow && free.compact) || freeDrag || !e.isPrimary || e.button != 0)
      return;

   let elem = e.target.closest('#widgetContainer > div');

   if (!elem || !elem.id.startsWith('div_'))
      return;

   let key = elem.id.substring(4);
   let r = elem.getBoundingClientRect();
   let resize = r.right - e.clientX < 22 && r.bottom - e.clientY < 22;

   if (flow && (!resize || elem.dataset.dragtype != 'widget' || elem.dataset.linefeed || !dashboards[actDashboard].widgets[key]))
      return;

   if (!flow && (!free.pos[key] || (e.pointerType != 'mouse' && !resize && !e.target.closest('.widget-title'))))
      return;

   freeDrag = { 'elem' : elem, 'key' : key, 'resize' : resize, 'active' : false, 'pointerId' : e.pointerId,
                'startX' : e.clientX, 'startY' : e.clientY, 'x' : e.clientX, 'y' : e.clientY,
                'scroll' : $('#container').scrollTop(), 'target' : null,
                ...(flow ? { 'flow' : flowSizeStart(elem, key) } : { 'rect' : freeRect(free.pos[key]), 'pos' : free.pos }) };
}

function freePointerMove(e)
{
   if (!freeDrag || e.pointerId != freeDrag.pointerId)
      return;

   freeDrag.x = e.clientX;
   freeDrag.y = e.clientY;

   if (!freeDrag.active) {
      if (Math.abs(e.clientX - freeDrag.startX) < 6 && Math.abs(e.clientY - freeDrag.startY) < 6)
         return;                        // just a click

      freeDrag.active = true;
      e.currentTarget.setPointerCapture(e.pointerId);
      $('#widgetContainer').addClass('freeDragging').append($('<div></div>').addClass('freeTarget'));
      $(freeDrag.elem).addClass('freeDragged');
      document.addEventListener('keydown', freeKeyDown, true);
      freeAutoScroll();
   }

   freeDragUpdate();
}

function freeKeyDown(e)
{
   if (e.key == 'Escape') {
      e.preventDefault();
      e.stopPropagation();
      freeDragEnd(false);
   }
}

function freeDragUpdate()
{
   if (freeDrag.flow)
      return flowSizeUpdate();

   let d = freeDrag;
   let old = free.pos[d.key];
   let dx = d.x - d.startX;
   let dy = d.y - d.startY + $('#container').scrollTop() - d.scroll;
   let p = { ...old };

   if (d.resize) {
      d.elem.style.width = Math.max(free.cellW - freeGap, d.rect.width + dx) + 'px';
      d.elem.style.height = Math.max(free.cellH - freeGap, d.rect.height + dy) + 'px';
      p.w = Math.min(free.cols - old.x, Math.max(1, Math.round(old.w + dx / free.cellW)));
      p.h = Math.max(1, Math.round(old.h + dy / free.cellH));
   }
   else {
      d.elem.style.left = d.rect.left + dx + 'px';
      d.elem.style.top = d.rect.top + dy + 'px';
      p.x = Math.min(free.cols - old.w, Math.max(0, Math.round(old.x + dx / free.cellW)));
      p.y = Math.max(0, Math.round(old.y + dy / free.cellH));
      p = freeSnap(free.pos, d.key, p, free.cols);

      // on the button of another dashboard -> move it there

      let button = freeDashboardAt(d.x, d.y);

      if (button != d.button) {
         $(d.button).removeAttr('drop-active');
         $(button).attr('drop-active', true);
         d.button = button;
      }

      if (button)
         p = { ...old };
   }

   if (d.target && ['x', 'y', 'w', 'h'].every(name => d.target[name] == p[name]))
      return;

   d.target = p;
   d.pos = freeWithPlace(free.pos, d.key, p);

   for (let key in d.pos) {
      if (key != d.key)
         freePlace(key, d.pos);
   }

   let r = freeRect(p);

   if (d.resize)
      $('.freeTarget').attr('data-size', freeSizeText(p));

   for (let name in r)
      $('.freeTarget').css(name, r[name] + 'px');

   let container = document.getElementById('widgetContainer');

   container.style.height = Math.max(parseFloat(container.style.height), Math.ceil((freeBottom(d.pos) + freeUnit * 2) * free.cellH)) + 'px';
}

function freeDashboardAt(x, y)
{
   let elem = document.elementFromPoint(x, y);
   let button = elem ? elem.closest('#dashboardMenu > button[data-dragtype="dashboard"]') : null;

   return button && button.id != 'dash' + actDashboard ? button : null;
}

function freeAutoScroll()               // at the upper and lower border of the page
{
   if (!freeDrag || !freeDrag.active)
      return;

   let container = document.getElementById('container');
   let r = container.getBoundingClientRect();
   let step = freeDrag.y > r.bottom - 40 ? 8 : (freeDrag.y < r.top + 40 && freeDrag.y > r.top - 10 ? -8 : 0);
   let top = container.scrollTop;

   if (step)
      container.scrollTop += step;

   if (container.scrollTop != top)
      freeDragUpdate();

   requestAnimationFrame(freeAutoScroll);
}

function freeDragEnd(store)
{
   let d = freeDrag;

   freeDrag = null;

   if (d && d.flow)
      d.elem.setAttribute('draggable', true);

   if (!d || !d.active)
      return;

   document.removeEventListener('keydown', freeKeyDown, true);

   // no click (setup dialog, switching) by releasing the widget

   let noClick = function(e) { e.preventDefault(); e.stopPropagation(); };
   window.addEventListener('click', noClick, true);
   setTimeout(function() { window.removeEventListener('click', noClick, true); }, 50);

   $('.freeTarget').remove();
   $('#widgetContainer').removeClass('freeDragging');
   $(d.elem).removeClass('freeDragged');
   $(d.button).removeAttr('drop-active');

   if (d.flow)
      return flowSizeEnd(d, store);

   if (store && d.button) {
      let widget = dashboards[actDashboard].widgets[d.key];

      delete widget.x;                  // takes a free place of the other dashboard
      delete widget.y;
      d.elem.remove();
      freeStore(free.pos[d.key] ? Object.fromEntries(Object.entries(free.pos).filter(([key]) => key != d.key)) : free.pos);
      socket.send({ "event" : "storedashboards", "object" : { 'action' : 'move', 'key' : d.key, 'from' : parseInt(actDashboard),
                                                              'to' : parseInt(d.button.id.substring(4)) } });
      return;
   }

   let changed = store && d.target && JSON.stringify(d.pos) != JSON.stringify(free.pos) &&
       Object.keys(d.pos).some(key => ['x', 'y', 'w', 'h'].some(name => d.pos[key][name] != free.pos[key][name]));

   if (changed)
      free.pos = d.pos;

   for (let key in free.pos)
      freePlace(key);

   if (changed)
      freeStore(free.pos);
}
