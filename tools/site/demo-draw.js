/* ---- The website demo's screens: ported from src/sampleboot-ui.c ----
 * Added to the theme editor's renderer by tools/build_site.py. The editor
 * draws fixed examples of the keypad and the options; these draw them from
 * the demo's state, as the C program does. Keep them in step with the C. */

/* A theme file over the built-in colours (sampleboot.conf), as theme_apply(). */
function themeFrom(text) {
  const th = Object.assign({}, THEME);
  for (const m of text.matchAll(/^\s*([A-Z0-9_]+)=["']?([^"'\s]*)/gm)) {
    const k = m[1], v = m[2];
    if (!(k in THEME)) continue;
    if (/^#[0-9a-fA-F]{6}$/.test(v)) th[k] = parseInt(v.slice(1), 16);
    else if (/^\d+$/.test(v) && k.endsWith("_OPACITY")) th[k] = parseInt(v, 10);
  }
  return th;
}
const THEME_NAMES = Object.keys(THEME_FILES).sort((a, b) => a.toLowerCase() < b.toLowerCase() ? -1 : a.toLowerCase() > b.toLowerCase() ? 1 : 0);

/* The name filter, as name_has(): case, space, '-' and '_' don't count. */
const normCh = c => { c = c.toLowerCase(); return c === "-" || c === "_" ? " " : c; };
function nameHas(name, f) {
  if (!f) return true;
  const n = Array.from(name).map(normCh).join(""), g = Array.from(f).map(normCh).join("");
  return n.includes(g);
}

/* The top bar, as draw_top_bar(): with the filter typed, or the SHIFT keys. */
function drawTopBarF(scr, th, countdown, shift, filter) {
  if (shift) { drawTopBar(scr, th, countdown, shift); return; }
  scr.fill(0, 0, W, BAR_TOP_H, th.TOP_BAR_BG, pct(th.TOP_BAR_OPACITY));
  scr.fill(0, BAR_TOP_H - 1, W, 1, th.TOP_BAR_LINE, 255);
  let cw = 0;
  if (countdown >= 0) {
    const s = "Auto start in " + countdown + " s";
    cw = textW(F.label, s);
    drawText(scr, F.label, W - 14 - cw, 28, s, th.TOP_BAR_COUNTDOWN);
  }
  if (filter) {
    const lw = textW(F.label, "Filter ");
    drawText(scr, F.label, 14, 28, "Filter ", th.TOP_BAR_COUNTDOWN);
    drawText(scr, F.name, 14 + lw, 28, fit(F.name, filter, W - 28 - lw - cw - 10), th.TOP_BAR_TITLE);
  } else drawText(scr, F.name, 14, 28, "SampleBoot", th.TOP_BAR_TITLE);
}

/* The bottom bar under the keypad and an empty list, as draw_name_bar(). */
function drawNameBar(scr, th, list, sel) {
  scr.fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.BOTTOM_BAR_BG, 255);
  scr.fill(0, BAR_BOT_Y, W, 1, th.BOTTOM_BAR_LINE, 255);
  if (!list.length) { textCenter(scr, F.label, W / 2, H - 25, "No system matches", W - 64, th.BOTTOM_BAR_INFO); return; }
  drawBarName(scr, th, list[sel]);
  textCenter(scr, F.small, W / 2, H - 8, infoLine(sel, list.length), W - 16, th.BOTTOM_BAR_INFO);
  drawArrows(scr, th, list.length);
}

/* The menu, as draw_menu(): st = { list, sel, countdown, shift, filter, view } */
function drawMenuF(scr, th, st) {
  const list = st.list, n = list.length;
  if (!n) {
    scr.clear(th.LIST_BG);
    drawNameBar(scr, th, list, 0);
    drawTopBarF(scr, th, st.countdown, st.shift, st.filter);
    return;
  }
  if (st.view === "list") {
    scr.clear(th.LIST_BG);
    const rows = Math.trunc((BAR_BOT_Y - BAR_TOP_H) / LIST_ROW);
    const yPad = Math.trunc((BAR_BOT_Y - BAR_TOP_H - rows * LIST_ROW) / 2);
    let first = st.sel - Math.trunc(rows / 2);
    if (first > n - rows) first = n - rows;
    if (first < 0) first = 0;
    for (let r = 0; r < rows && first + r < n; r++) {
      const i = first + r, y = BAR_TOP_H + yPad + r * LIST_ROW;
      let c = th.LIST_TEXT;
      if (i === st.sel) { scr.fill(0, y, W, LIST_ROW, th.LIST_SELECTED_BG, 255); c = th.LIST_SELECTED_TEXT; }
      drawText(scr, F.label, 14, y + 18, fit(F.label, entryLabel(list[i]), W - 28 - 26), c);
      if (list[i].fav) drawStar(scr, W - 22.5, y + 12.5, 6.5, i === st.sel ? th.LIST_SELECTED_TEXT : th.FAVOURITE_STAR);
    }
    if (n > rows) {
      const track = rows * LIST_ROW, y0 = BAR_TOP_H + yPad;
      const h = Math.max(8, Math.trunc(track * rows / n)), y = y0 + Math.trunc((track - h) * first / (n - rows));
      scr.fill(W - 5, y0, 2, track, th.LIST_INFO, 90);
      scr.fill(W - 6, y, 4, h, th.LIST_INFO, 255);
    }
    scr.fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.BOTTOM_BAR_BG, 255);
    scr.fill(0, BAR_BOT_Y, W, 1, th.BOTTOM_BAR_LINE, 255);
    textCenter(scr, F.small, W / 2, H - 19, infoLine(st.sel, n), W - 60, th.BOTTOM_BAR_INFO);
    drawArrows(scr, th, n);
    drawTopBarF(scr, th, st.countdown, st.shift, st.filter);
    return;
  }
  drawBg(scr, th, list[st.sel]);
  drawTopBarF(scr, th, st.countdown, st.shift, st.filter);
  scr.fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.BOTTOM_BAR_BG, pct(th.BOTTOM_BAR_OPACITY));
  scr.fill(0, BAR_BOT_Y, W, 1, th.BOTTOM_BAR_LINE, 255);
  drawBarName(scr, th, list[st.sel]);
  textCenter(scr, F.small, W / 2, H - 8, infoLine(st.sel, n), W - 16, th.BOTTOM_BAR_INFO);
  drawArrows(scr, th, n);
}

/* ---- the pad keypad, as kp_*() and draw_keypad() ---- */
const KP_ABC = [
  ["CLR", "", "clr"], ["abc", "abc"], ["def", "def"], ["DEL", "", "del"],
  ["ghi", "ghi"], ["jkl", "jkl"], ["mno", "mno"], ["", "", "next"],
  ["pqrs", "pqrs"], ["tuv", "tuv"], ["wxyz", "wxyz"], ["123", "", "mode"],
  ["SPACE", " "], ["SPACE", " "], ["SPACE", " "], [".", "."]];
const KP_NUM = [
  ["1", "1"], ["2", "2"], ["3", "3"], ["DEL", "", "del"],
  ["4", "4"], ["5", "5"], ["6", "6"], ["", "", "next"],
  ["7", "7"], ["8", "8"], ["9", "9"], ["ABC", "", "mode"],
  ["0", "0"], ["0", "0"], ["0", "0"], [".", "."]];
const KP_TAP_S = 1.0, KP_MAX = 40;
class Keypad {
  constructor() { this.clear(); }
  keys() { return this.digits ? KP_NUM : KP_ABC; }
  clear() { this.text = ""; this.pend = -1; this.pendI = 0; this.pendT = 0; this.digits = false; this.hit = -1; this.hitUntil = 0; }
  filter() { return this.text + (this.pend >= 0 ? this.keys()[this.pend][1][this.pendI] : ""); }
  commit() { if (this.pend >= 0 && this.text.length < KP_MAX) this.text += this.keys()[this.pend][1][this.pendI]; this.pend = -1; }
  press(key, t) {
    const k = this.keys()[key];
    this.hit = key; this.hitUntil = t + 0.25;
    if (k[2] === "clr") { this.text = ""; this.pend = -1; }
    else if (k[2] === "del") { if (this.pend >= 0) this.pend = -1; else this.text = this.text.slice(0, -1); }
    else if (k[2] === "next") this.commit();
    else if (k[2] === "mode") { this.commit(); this.digits = !this.digits; }
    else {
      const n = k[1].length;
      if (n > 1 && this.pend === key && t - this.pendT < KP_TAP_S) this.pendI = (this.pendI + 1) % n;
      else {
        this.commit();
        if (this.text.length < KP_MAX) {
          if (n > 1) { this.pend = key; this.pendI = 0; } else this.text += k[1];
        }
      }
      this.pendT = t;
    }
  }
  /* returns true when the screen changes */
  tick(t) {
    let ch = false;
    if (this.pend >= 0 && t - this.pendT >= KP_TAP_S) { this.commit(); ch = true; }
    if (this.hit >= 0 && t >= this.hitUntil) { this.hit = -1; ch = true; }
    return ch;
  }
}
function drawKeypadF(scr, th, kp, list, sel, countdown, shift) {
  scr.fill(0, BAR_TOP_H, W, BAR_BOT_Y - BAR_TOP_H, th.KEYPAD_BG, 255);
  const FY = 49, GY = 79, ROW = 27, base = FY + 18, maxw = W - 9 - 40;
  scr.fill(2, FY, W - 4, 26, th.KEYPAD_FIELD_BG, 255);
  let x = 9, t = kp.text;
  while (t && textW(F.label, t) > maxw - 14) t = t.slice(1);
  drawText(scr, F.label, x, base, t, th.KEYPAD_FIELD_TEXT);
  x += textW(F.label, t);
  if (kp.pend >= 0) {
    const ch = kp.keys()[kp.pend][1][kp.pendI], w = ch === " " ? 6 : textW(F.label, ch);
    scr.fill(x, FY + 4, w + 2, 18, th.KEYPAD_PRESSED, 255);
    drawText(scr, F.label, x + 1, base, ch, th.KEYPAD_PRESSED_TEXT);
    x += w + 2;
  } else scr.fill(x + 1, FY + 5, 2, 16, th.KEYPAD_FIELD_TEXT, 255);
  if (!kp.text && kp.pend < 0) drawText(scr, F.label, x + 8, base, "type with the pads", th.KEYPAD_ACTION);
  if (countdown >= 0) { const s = countdown + " s"; drawText(scr, F.small, W - 9 - textW(F.small, s), base - 1, s, th.KEYPAD_ACTION); }
  const keys = kp.keys();
  for (let r = 0; r < 4; r++)
    for (let c = 0; c < 4; c++) {
      const i = r * 4 + c, x0 = 2 + Math.trunc(c * 319 / 4), x1 = 2 + Math.trunc((c + 1) * 319 / 4) - 3, y0 = GY + r * (ROW + 2);
      const hit = i === kp.hit || i === kp.pend;
      const fg = hit ? th.KEYPAD_PRESSED_TEXT : keys[i][2] ? th.KEYPAD_ACTION : th.KEYPAD_TEXT;
      scr.fill(x0, y0, x1 - x0, ROW, hit ? th.KEYPAD_PRESSED : th.KEYPAD_KEY, 255);
      if (!hit) scr.fill(x0, y0, x1 - x0, 1, 0xffffff, 14);
      if (keys[i][2] === "next") {
        const cx = Math.trunc((x0 + x1) / 2), cy = y0 + Math.trunc(ROW / 2);
        scr.fill(cx - 8, cy - 1, 14, 2, fg, 255); scr.chevron(cx + 4.5, cy, 10, 1.7, +1, fg);
      } else textCenter(scr, F.label, Math.trunc((x0 + x1) / 2), y0 + 18, keys[i][0], x1 - x0 - 4, fg);
    }
  drawNameBar(scr, th, list, sel);
  if (shift) { drawTopBarF(scr, th, countdown, shift, ""); return; }
  drawBarKeys(scr, th, 5);
  textCenter(scr, F.label, KX[0] + Math.trunc(KW[0] / 2), 27, "Cancel", KW[0] - 10, th.SHIFT_BAR_TEXT);
  textCenter(scr, F.label, KX[2] + Math.trunc(KW[2] / 2), 27, "Done", KW[2] - 10, th.SHIFT_BAR_TEXT);
  textCenter(scr, F.label, KX[1] + Math.trunc(KW[1] / 2), 27, list.length ? list.length + " found" : "none", KW[1] - 6, th.KEYPAD_ACTION);
}

/* ---- the options, as draw_options(): op = { page, sel, edit, vals, themeRow, themeInUse, colSel } ---- */
const OP_LABEL = ["View", "Sort order", "Countdown", "Countdown after browsing", "Beeps",
  "Splash screen", "Splash animation", "Splash time", "Wait for a system", "Boot logs kept", "SD card on a computer"];
const OP_HELP = ["One system per screen, or a list", "The stock firmware stays first", "Before the system shown starts",
  "The same, once you have browsed", "In the last 5 seconds of the countdown", "From the next start",
  "Bands with a scan line, or line by line", "From the next start", "Then the stock firmware starts", "Kept in boot-history.log",
  "Use it from a computer over USB"];
const COL_KEYS = ["TOP_BAR_BG", "TOP_BAR_OPACITY", "TOP_BAR_LINE", "TOP_BAR_TITLE", "TOP_BAR_COUNTDOWN",
  "BOTTOM_BAR_BG", "BOTTOM_BAR_OPACITY", "BOTTOM_BAR_LINE", "BOTTOM_BAR_NAME", "BOTTOM_BAR_INFO", "BOTTOM_BAR_ARROWS",
  "TEMPLATE_BG", "TEMPLATE_TEXT", "TEMPLATE_SUBTEXT",
  "POPUP_SHADE", "POPUP_SHADE_OPACITY", "POPUP_BG", "POPUP_BORDER", "POPUP_TITLE", "POPUP_TEXT", "POPUP_INFO",
  "SWITCHOFF_BG", "SWITCHOFF_TEXT", "LIST_BG", "LIST_TEXT", "LIST_SELECTED_BG", "LIST_SELECTED_TEXT", "LIST_INFO",
  "SHIFT_BAR_BG", "SHIFT_BAR_TEXT", "SHIFT_BAR_LINE", "SHIFT_BAR_KEY", "FAVOURITE_STAR",
  "KEYPAD_BG", "KEYPAD_KEY", "KEYPAD_TEXT", "KEYPAD_ACTION", "KEYPAD_PRESSED", "KEYPAD_PRESSED_TEXT",
  "KEYPAD_FIELD_BG", "KEYPAD_FIELD_TEXT", "SPLASH_BEAM"];
const COL_LABEL = ["Top bar: background", "Top bar: opacity", "Top bar: line", "Top bar: title", "Top bar: countdown",
  "Bottom bar: background", "Bottom bar: opacity", "Bottom bar: line", "Bottom bar: name", "Bottom bar: info",
  "Bottom bar: arrows", "Template: background", "Template: name", "Template: second line",
  "Switch-off box: shade", "Switch-off box: shade opacity", "Switch-off box: background", "Switch-off box: border",
  "Switch-off box: title", "Switch-off box: text", "Switch-off box: info",
  "Switching off: background", "Switching off: text",
  "List: background", "List: names", "List: chosen row", "List: chosen name", "List: scroll bar",
  "SHIFT bar: background", "SHIFT bar: labels", "SHIFT bar: line", "SHIFT bar: keys", "Favourite star",
  "Keypad: background", "Keypad: keys", "Keypad: letters", "Keypad: CLR, DEL, 123",
  "Keypad: key struck", "Keypad: its text", "Keypad: field", "Keypad: field text", "Splash: scan line"];
const OP_PAGES = 3;
function drawOptionsBar(scr, th, page, version) {
  drawBarKeys(scr, th, 1);
  textCenter(scr, F.label, KX[0] + Math.trunc(KW[0] / 2), 27, "Back", KW[0] - 10, th.SHIFT_BAR_TEXT);
  const cx = KX[1] + Math.trunc(KW[1] / 2);
  textCenter(scr, F.label, cx, 27, page === 2 ? "Colours" : page ? "Themes" : "Options", KW[1] - 10, th.SHIFT_BAR_TEXT);
  for (let k = 0, x0 = cx - Math.trunc((OP_PAGES * 7 - 2) / 2); k < OP_PAGES; k++)
    scr.fill(x0 + k * 7, 34, 5, 2, th.SHIFT_BAR_TEXT, k === page ? 255 : 32);
  const ver = "v" + version;
  drawText(scr, F.small, W - 12 - textW(F.small, ver), 27, ver, th.TOP_BAR_COUNTDOWN);
}
/* rows of a list page between the bars: draws them, returns nothing */
function drawRows(scr, th, n, sel, row) {
  const rows = Math.trunc((BAR_BOT_Y - BAR_TOP_H) / LIST_ROW), yPad = Math.trunc((BAR_BOT_Y - BAR_TOP_H - rows * LIST_ROW) / 2);
  scr.fill(0, BAR_TOP_H, W, BAR_BOT_Y - BAR_TOP_H, th.LIST_BG, 255);
  let first = sel - Math.trunc(rows / 2);
  if (first > n - rows) first = n - rows;
  if (first < 0) first = 0;
  for (let r = 0; r < rows && first + r < n; r++) {
    const i = first + r, y = BAR_TOP_H + yPad + r * LIST_ROW;
    let c = th.LIST_TEXT;
    if (i === sel) { scr.fill(0, y, W, LIST_ROW, th.LIST_SELECTED_BG, 255); c = th.LIST_SELECTED_TEXT; }
    row(i, y, c);
  }
  if (n > rows) {
    const track = rows * LIST_ROW, y0 = BAR_TOP_H + yPad;
    const h = Math.trunc(track * rows / n), y = y0 + Math.trunc((track - h) * first / (n - rows));
    scr.fill(W - 5, y0, 2, track, th.LIST_INFO, 90);
    scr.fill(W - 6, y, 4, h, th.LIST_INFO, 255);
  }
  scr.fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.BOTTOM_BAR_BG, 255);
  scr.fill(0, BAR_BOT_Y, W, 1, th.BOTTOM_BAR_LINE, 255);
}
const hex6 = c => "#" + c.toString(16).padStart(6, "0").toUpperCase();
function drawOptionsF(scr, th, op, version) {
  if (op.page === 0) {
    drawRows(scr, th, OP_LABEL.length, op.sel, (i, y, c) => {
      const v = op.vals[i], vw = textW(F.label, v);
      let vx = W - 18 - vw;
      if (i === op.sel && op.edit) {
        vx = W - 32 - vw;
        scr.fill(vx - 18, y + 3, vw + 36, LIST_ROW - 6, th.KEYPAD_PRESSED, 255);
        scr.chevron(vx - 10, y + 12.5, 9, 1.4, -1, th.KEYPAD_PRESSED_TEXT);
        scr.chevron(vx + vw + 10, y + 12.5, 9, 1.4, +1, th.KEYPAD_PRESSED_TEXT);
        drawText(scr, F.label, vx, y + 18, v, th.KEYPAD_PRESSED_TEXT);
      } else drawText(scr, F.label, vx, y + 18, v, i === op.sel ? c : th.LIST_INFO);
      drawText(scr, F.label, 14, y + 18, fit(F.label, OP_LABEL[i], vx - 14 - 26), c);
    });
    textCenter(scr, F.label, W / 2, H - 25, OP_HELP[op.sel], W - 20, th.BOTTOM_BAR_NAME);
    textCenter(scr, F.small, W / 2, H - 8, op.edit ? "turn to change   ·   push to keep"
      : op.sel === OP_LABEL.length - 1 ? "turn to choose   ·   push to lend it" : "turn to choose   ·   push to change", W - 16, th.BOTTOM_BAR_INFO);
  } else if (op.page === 1) {
    drawRows(scr, th, THEME_NAMES.length, op.themeRow, (i, y, c) => {
      const tag = i === op.themeInUse ? "In use" : "", tw = tag ? textW(F.small, tag) : 0;
      if (tag) drawText(scr, F.small, W - 18 - tw, y + 17, tag, i === op.themeRow ? c : th.LIST_INFO);
      drawText(scr, F.label, 14, y + 18, fit(F.label, THEME_NAMES[i], W - 14 - 26 - tw - 10), c);
    });
    textCenter(scr, F.label, W / 2, H - 25, op.themeRow === op.themeInUse ? "The theme in use" : "Push to use this theme", W - 20, th.BOTTOM_BAR_NAME);
    textCenter(scr, F.small, W / 2, H - 8, "turn to try   ·   push to use", W - 16, th.BOTTOM_BAR_INFO);
  } else {
    drawRows(scr, th, COL_KEYS.length, op.colSel, (i, y, c) => {
      const k = COL_KEYS[i], isC = !k.endsWith("_OPACITY"), v = isC ? hex6(th[k]) : th[k] + " %";
      const vw = textW(F.small, v), vx = W - 18 - vw;
      drawText(scr, F.small, vx, y + 17, v, i === op.colSel ? c : th.LIST_INFO);
      if (isC) { scr.fill(vx - 22, y + 5, 16, 15, i === op.colSel ? c : th.LIST_INFO, 255); scr.fill(vx - 21, y + 6, 14, 13, th[k], 255); }
      drawText(scr, F.label, 14, y + 18, fit(F.label, COL_LABEL[i], vx - 14 - 30), c);
    });
    textCenter(scr, F.label, W / 2, H - 25, COL_KEYS[op.colSel].endsWith("_OPACITY") ? "Push, then turn the wheel" : "Push, then turn K1, K2 and K3", W - 20, th.BOTTOM_BAR_NAME);
    textCenter(scr, F.small, W / 2, H - 8, "turn to choose   ·   push to change", W - 16, th.BOTTOM_BAR_INFO);
  }
  drawOptionsBar(scr, th, op.page, version);
}

/* The card on a computer, as draw_card_screen() (cable connected). */
function drawCardScreen(scr, th) {
  scr.clear(th.LIST_BG);
  drawBarKeys(scr, th, 0);
  drawText(scr, F.name, 14, 28, "SD card on the computer", th.TOP_BAR_TITLE);
  const cy = Math.trunc((BAR_TOP_H + BAR_BOT_Y) / 2), x0 = W / 2 - 20, y0 = cy - 46;
  scr.fill(x0, y0, 40, 50, th.LIST_INFO, 255);
  scr.fill(x0 + 2, y0 + 2, 36, 46, th.LIST_BG, 255);
  for (let i = 0; i < 4; i++) scr.fill(x0 + 7 + i * 7, y0 + 6, 4, 10, th.LIST_INFO, 255);
  textCenter(scr, F.label, W / 2, cy + 26, "Open it on the computer", W - 20, th.LIST_TEXT);
  textCenter(scr, F.small, W / 2, cy + 44, "When done, eject it there", W - 20, th.LIST_INFO);
  scr.fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.BOTTOM_BAR_BG, 255);
  scr.fill(0, BAR_BOT_Y, W, 1, th.BOTTOM_BAR_LINE, 255);
  textCenter(scr, F.label, W / 2, H - 25, "Push to take the card back", W - 20, th.BOTTOM_BAR_NAME);
  textCenter(scr, F.small, W / 2, H - 8, "eject it on the computer first   ·   SHIFT + push: now", W - 16, th.BOTTOM_BAR_INFO);
}

/* A message over the screen for a moment, as draw_toast(). */
function drawToast(scr, th, l1, l2) {
  const x0 = 14, w = W - 28, h = 64, y0 = Math.trunc((BAR_TOP_H + BAR_BOT_Y - h) / 2);
  scr.fill(x0, y0, w, h, th.POPUP_BORDER, 255);
  scr.fill(x0 + 2, y0 + 2, w - 4, h - 4, th.POPUP_BG, 255);
  textCenter(scr, F.label, W / 2, y0 + 27, l1, w - 16, th.POPUP_TITLE);
  textCenter(scr, F.small, W / 2, y0 + 47, l2, w - 12, th.POPUP_TEXT);
}

/* A colour being changed, as draw_col_preview(): the screen that uses it, and,
 * while a knob turns (strip true), its name and value with K1, K2 and K3.
 * c = { i: index in COL_KEYS, list, sel, splash: image or null, strip } */
function drawColPreview(scr, th, c) {
  const k = COL_KEYS[c.i], list = c.list;
  let sel = c.sel < list.length ? c.sel : 0, barAtTop = false;
  const menu = (view, shift, s) => drawMenuF(scr, th, { list, sel: s, countdown: 10, shift, filter: "", view });
  if (k.startsWith("TEMPLATE") || k.startsWith("TOP_BAR") || k.startsWith("BOTTOM_BAR")) {
    const g = list.findIndex(e => !e.pix);                       /* a generated screen */
    menu("carousel", null, g >= 0 ? g : sel);
    barAtTop = k.startsWith("BOTTOM_BAR");
  } else if (k.startsWith("POPUP")) drawConfirm(scr, th, list[sel], sel, list.length, 10);
  else if (k.startsWith("SWITCHOFF")) drawMessage(scr, th, "Switching off…");
  else if (k.startsWith("LIST") || k === "FAVOURITE_STAR") {
    let f = -1, marked = -1;
    for (let i = 1; i < list.length && f < 0; i++) if (list[i].fav) f = i;
    if (f < 0 && list.length > 1) { f = list.length > 2 ? 2 : 1; list[f].fav = true; marked = f; }
    menu("list", null, f > 0 ? f - 1 : 0);
    if (marked >= 0) list[marked].fav = false;
  } else if (k.startsWith("SHIFT")) menu("carousel", { fav: list[sel].fav, favOnly: false, list: false }, sel);
  else if (k === "SPLASH_BEAM") {
    if (c.splash) drawSplashBands(scr, c.splash, Math.trunc(H * 15 / SPLASH_BANDS), 255, th.SPLASH_BEAM); else scr.clear(0);
  } else if (k.startsWith("KEYPAD")) {
    const kp = new Keypad(); kp.text = "sa"; kp.pend = 6; kp.pendI = 0; kp.hit = 1;
    drawKeypadF(scr, th, kp, list.filter(e => nameHas(entryLabel(e), "sam")), 0, 10, null);
  }
  if (!c.strip) return;
  const y0 = barAtTop ? 0 : H - 50, isC = !k.endsWith("_OPACITY");
  scr.fill(0, y0, W, 50, 0x000000, 255);
  scr.fill(0, barAtTop ? 49 : y0, W, 1, 0x505054, 255);
  const v = isC ? hex6(th[k]) : th[k] + " %";
  drawText(scr, F.small, 10, y0 + 15, COL_LABEL[c.i], 0xe1e1e4);
  drawText(scr, F.small, W - 10 - textW(F.small, v), y0 + 15, v, 0xffffff);
  if (!isC) { textCenter(scr, F.small, W / 2, y0 + 38, "turn the wheel   ·   push to keep", W - 16, 0x8a8a94); return; }
  const nm = ["K1  RED", "K2  GREEN", "K3  BLUE"], tint = [0xff5050, 0x50e070, 0x60a0ff];
  for (let j = 0; j < 3; j++) {
    const val = th[k] >> (16 - 8 * j) & 255, bx = 10 + j * 102, bw = 96, s = String(val);
    drawText(scr, F.small, bx, y0 + 35, nm[j], tint[j]);
    drawText(scr, F.small, bx + bw - textW(F.small, s), y0 + 35, s, 0xffffff);
    scr.fill(bx, y0 + 41, bw, 3, 0x3c3c40, 255);
    scr.fill(bx, y0 + 41, Math.trunc(bw * val / 255), 3, tint[j], 255);
  }
}
