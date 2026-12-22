"use strict";
import * as R from "./runtime.js?v=__FW_ASSET_TAG__";
import {
  actionMenu,
  appendRows,
  archiveChanged,
  archiveHeadings,
  archiveListNote,
  archiveMark,
  archiveStatsReady,
  armListSentinel,
  choiceMenu,
  companionArchive,
  copyTrace,
  copyVocabulary,
  deleteItem,
  downloadCsv,
  openOfflineCopy,
  recordCount,
  removeRecord,
  streamArchive,
  streamArchives,
} from "./records.js?v=__FW_ASSET_TAG__";
// actionMenu, choiceMenu, downloadCsv, armListSentinel and ICON_TRASH come
// from the records bundle prelude (records.js).
const $ = R.$;
function formatShotTime(r) {
  if (r.hasWallTime && r.endedAtLocalSec) return R.formatHumanTime(r.endedAtLocalSec);
  return "#" + r.bootId + " · " + __WEBUI_TEXT__("runtime.no_time");
}
function lastCurveWeightG(w) {
  if (!Array.isArray(w)) return null;
  for (let i = w.length - 1; i >= 0; i--) {
    if (typeof w[i] === "number" && w[i] !== 0) return w[i] / 100;
  }
  return null;
}
let chartFrame = 0,
  chartObserver;
function layoutChartLabels() {
  if (chartFrame) return;
  chartFrame = requestAnimationFrame(() => {
    chartFrame = 0;
    for (const e of document.querySelectorAll("[data-chart-axis]")) {
      const b = e.getBoundingClientRect();
      if (!b.width || !b.height) continue;
      const tk = [];
      for (const o of e.querySelectorAll("[data-p]")) o.dataset.m ? o.remove() : tk.push(o);
      const rect = (n) => {
        if (!n.dataset.m) n.style.transform = "";
        let r = n.getBoundingClientRect();
        if (n.classList.contains("ruleTick") && (r.left < b.left - 1 || r.right > b.right + 1)) {
          n.style.transform = r.left < b.left ? "translateX(0)" : "translateX(-100%)";
          r = n.getBoundingClientRect();
        }
        return r;
      };
      if (e.dataset.chartMerge !== undefined && tk.length > 1) {
        const R = tk.map(rect),
          runs = [];
        let s = 0;
        for (let i = 1; i <= tk.length; i++)
          if (i === tk.length || R[i].left >= R[i - 1].right + 4) {
            if (i - s > 1) runs.push(tk.slice(s, i));
            s = i;
          }
        for (const ru of runs) {
          const f = ru[0],
            l = ru.at(-1),
            tx = ru.map((x) => x.textContent),
            mm = tx.map((t) => t.split(/ (?=\S+$)/)),
            u = mm[0][1],
            n = document.createElement("span");
          n.className = "ruleTick";
          n.dataset.m = "1";
          n.dataset.p = Math.max(...ru.map((x) => +x.dataset.p)) + 1;
          n.dataset.k = "m" + f.dataset.k + "|" + l.dataset.k;
          n.textContent =
            u && mm.every((p) => p[1] === u)
              ? mm.map((p) => p[0]).join("–") + " " + u
              : tx.join(" – ");
          n.style.left = (parseFloat(f.style.left) + parseFloat(l.style.left)) / 2 + "%";
          n.style.transform = "translateX(-50%)";
          e.appendChild(n);
          tk.push(n);
        }
      }
      const used = [],
        next = new Set(),
        old = e._shown;
      for (const n of tk.sort((a, b) => b.dataset.p - a.dataset.p)) {
        if (n.dataset.k === "tare") {
          const t = n.parentElement;
          t.style.bottom = "";
          // The drop is rendered first; both markers share bottom:10%.
          if (tk.length > 1) {
            const d = e.firstElementChild.getBoundingClientRect(),
              r = t.getBoundingClientRect();
            if (r.left < d.right && d.left < r.right)
              t.style.bottom = "calc(10% + " + (d.height + 8) + "px)";
          }
        }
        const r = rect(n),
          gap = old && !old.has(n.dataset.k) ? 8 : 4,
          ok =
            r.left >= b.left - 1 &&
            r.right <= b.right + 1 &&
            used.every(
              (q) =>
                r.right + gap <= q.left ||
                q.right + gap <= r.left ||
                r.bottom + gap <= q.top ||
                q.bottom + gap <= r.top,
            );
        if (ok) {
          used.push(r);
          next.add(n.dataset.k);
        }
        n.style.visibility = ok ? "visible" : "hidden";
      }
      e._shown = next;
    }
  });
}
function watchChartLabels(e) {
  e.dataset.chartAxis = "";
  if (!chartObserver) {
    // Off Stats the labels are hidden; entering Stats lays them out again.
    chartObserver = new ResizeObserver(() => R.activeView === "stats" && layoutChartLabels());
    chartObserver.observe($("app"));
    document.fonts?.ready.then(layoutChartLabels);
  }
  layoutChartLabels();
}
function fillChartTicks(e, l, m, avoidOverlap, mg) {
  if (!e) return;
  e.replaceChildren();
  if (!(m > 0)) {
    e.removeAttribute("role");
    e.removeAttribute("aria-label");
    delete e.dataset.chartAxis;
    delete e.dataset.chartMerge;
    delete e._shown;
    return;
  }
  const s = {},
    raw = [];
  for (const t of l || []) {
    const a = +t[0];
    if (!isFinite(a)) continue;
    const k = avoidOverlap ? a + "|" + t[1] : ~~(a * 10);
    if (s[k]) continue;
    s[k] = 1;
    raw.push([Math.max(0, Math.min(1, a / m)), "" + t[1], t[2] || 0, t[3] || "" + t[1]]);
  }
  raw.sort((a, b) => a[0] - b[0]);
  if (avoidOverlap) {
    e.setAttribute("role", "img");
    e.setAttribute("aria-label", raw.map((t) => t[1]).join(", "));
  }
  for (const t of raw) {
    const n = document.createElement("span");
    n.className = "ruleTick";
    n.textContent = t[1];
    n.style.left = t[0] * 100 + "%";
    if (avoidOverlap) {
      n.dataset.p = t[2];
      n.dataset.k = t[3];
      n.style.visibility = "hidden";
    }
    e.appendChild(n);
  }
  if (mg) e.dataset.chartMerge = "";
  if (avoidOverlap) watchChartLabels(e);
}
function fixedChartTicks(max, step, unit) {
  const ticks = [];
  for (let v = 0; v <= max + 1e-6; v += step) ticks.push([v, R.axisLabel(v, unit)]);
  return ticks;
}
function shotDisplayActualG(actual, wCg) {
  if (typeof actual === "number" && actual !== 0) return actual;
  const fromCurve = lastCurveWeightG(wCg);
  return fromCurve !== null ? fromCurve : typeof actual === "number" ? actual : null;
}
function shotDisplayFlowGS(shot) {
  if (!shot) return null;
  if (typeof shot.avgFlowGS === "number" && Number.isFinite(shot.avgFlowGS)) return shot.avgFlowGS;
  const actual = shotDisplayActualG(shot.actualG, shot.wCg);
  const dur = typeof shot.durationS === "number" ? shot.durationS : null;
  const drop =
    typeof shot.firstDropS === "number"
      ? shot.firstDropS
      : typeof shot.dropS === "number"
        ? shot.dropS
        : null;
  if (actual == null || dur == null || drop == null || !(dur - drop > 0.5) || !(actual > 0))
    return null;
  return actual / (dur - drop);
}
function fillStarRate(h, r, off, fn) {
  if (!h) return;
  const n = Math.max(0, Math.min(5, +r || 0));
  h.classList.add("starRate");
  h.setAttribute("role", "radiogroup");
  h.setAttribute("aria-label", __WEBUI_TEXT__("runtime.shot_rating"));
  h.dataset.rating = "" + n;
  h.replaceChildren();
  // Radio keyboard pattern: one tab stop, arrows move to and select a star.
  h.onkeydown = (e) => {
    const d = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key],
      j = Math.max(1, Math.min(5, [...h.children].indexOf(e.target) + 1 + d));
    if (!d) return;
    e.preventDefault();
    if (j !== n) fn(j, j);
  };
  for (let i = 1; i <= 5; i++) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = i <= n ? "on" : "";
    b.disabled = !!off;
    b.tabIndex = i === (n || 1) ? 0 : -1;
    b.setAttribute("role", "radio");
    b.setAttribute("aria-checked", i === n);
    b.setAttribute("aria-label", R.plural(__WEBUI_TEXT__("runtime.n_stars"), i));
    b.innerHTML =
      '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 2.6l2.7 6.2 6.7.7-5.1 4.4 1.5 6.6L12 17.2 6.2 20.5l1.5-6.6L2.6 9.5l6.7-.7z"/></svg>';
    b.onclick = () => fn && fn(i === n ? 0 : i, i);
    h.appendChild(b);
  }
}
function shotMaxFlowGS(shot, model = R.buildShotSparkModel(shot)) {
  return model ? model.maxFlow : null;
}
function shotPresetName(shot) {
  return R.presetLabel(shot?.presetName) || "—";
}
function formatShotTimeCsv(r) {
  if (r.hasWallTime && r.endedAtLocalSec) return R.formatWallTimeLocal(r.endedAtLocalSec);
  return "";
}
// The stop: its time, the reading latched there and, against a post-drip yield, the drip.
function shotCut(r, m, actual) {
  const p =
      m && r.endS != null && (m.dripSegs[0]?.pts[0] ?? m.pts.reduce((a, b) => (b.t > a.t ? b : a))),
    g = p && p.cg / 100;
  return p
    ? {
        s: +r.endS,
        g,
        drip: actual !== null && r.actualWeightSource === "post_drip" ? actual - g : null,
      }
    : {};
}
function shotFlowCurveGS(shot, model = R.buildShotSparkModel(shot)) {
  return model ? model.flowCurve : [];
}
// The value of a time-sorted curve at t, linear between samples and held at its ends.
function curveAt(curve, t) {
  let i = 0;
  while (i < curve.length - 2 && curve[i + 1].t < t) i++;
  const a = curve[i],
    b = curve[i + 1] ?? a,
    k = b.t > a.t ? Math.min(1, Math.max(0, (t - a.t) / (b.t - a.t))) : 0;
  return (a.cg + (b.cg - a.cg) * k) / 100;
}
function renderShotSpark(h, shot, m = R.buildShotSparkModel(shot)) {
  if (!h) return null;
  h.replaceChildren();
  if (!m) {
    h.hidden = true;
    return null;
  }
  h.hidden = false;
  const rule = R.shotRuleModel(shot);
  if (rule.mode === "empty") return fillShotCharts(h, m);
  // Both charts span this shot's own max time, or longer when its data runs past it.
  m.timeMax = Math.max(rule.wall, m.dur);
  const preset = document.createElement("div"),
    readout = document.createElement("p"),
    combo = document.createElement("div"),
    // The cursor rides this shot's own curve from its last reading; a drip tail adds a top dot at the real stop.
    curve = m.pts.slice().sort((a, b) => a.t - b.t),
    stop = m.dripSegs.length ? +shot.endS : null;
  let cursorT = curve.at(-1).t;
  const place = () => {
    const v = preset._view,
      g = preset.querySelector(".shotCursor");
    if (!v || !g) return;
    const t = cursorT,
      w = curveAt(curve, t),
      cut = rule.mode === "active" ? R.withUnit(R.num(R.cutLine(t, rule), 1), R.UNIT.g) : "\u2014";
    g.children[0].setAttribute("d", `M${v.X(t).toFixed(1)} ${v.T}V${v.B}`);
    g.children[1].setAttribute("cx", v.X(t).toFixed(2));
    g.children[1].setAttribute("cy", v.Y(w).toFixed(2));
    R.placePill(
      g.children[2],
      R.sub(__WEBUI_HTML__("runtime.shot_cursor_pill"), [R.num(t, 1), R.fixed(w)]),
      v.X(t),
      v.Y(w),
    );
    preset.setAttribute("aria-valuenow", t.toFixed(1));
    readout.textContent = R.sub(__WEBUI_TEXT__("runtime.shot_cursor"), [
      R.num(t, 1),
      R.fixed(w),
      cut,
    ]);
    preset.setAttribute("aria-valuetext", readout.textContent);
  };
  const seek = (t) => {
    cursorT = Math.round(Math.max(curve[0].t, Math.min(curve.at(-1).t, t)) * 10) / 10;
    place();
  };
  const draw = () => {
    preset._w = preset.clientWidth;
    preset._view = R.presetGraph(preset, rule, {
      compact: true,
      tens: true,
      last: m.segs.map((s) => s.pts.map((q) => [q.t, q.cg / 100])),
      drip: m.dripSegs.map((s) => s.pts.map((q) => [q.t, q.cg / 100])),
      held: m.held.map((q) => [q.t, q.cg / 100]),
      maxG: m.rawMaxW,
      maxT: m.timeMax,
    });
    // The weight/flow chart below matches this plot's height, so grams read alike in both.
    if (preset._view) h.style.setProperty("--shotPlotH", preset._view.B - preset._view.T + "px");
    const v = preset._view;
    preset
      .querySelector("svg")
      ?.insertAdjacentHTML(
        "beforeend",
        `<g class="shotCursor"><path class="rvGuide"/><circle class="rvHandle" r="5"/>${R.PILL}</g>` +
          (stop == null || !v
            ? ""
            : `<circle class="shotStop" r="3" cx="${v.X(stop)}" cy="${v.Y(curveAt(curve, stop))}"/>`),
      );
    place();
  };
  R.bindScrub(
    preset,
    (x) => preset._view?.tAt(x - preset.firstChild.getBoundingClientRect().left),
    seek,
    () => cursorT,
    null,
    ".shotCursor .rvHandle",
  );
  preset.className = "shotPresetChart";
  preset.setAttribute("aria-valuemin", curve[0].t.toFixed(1));
  preset.setAttribute("aria-valuemax", curve.at(-1).t.toFixed(1));
  readout.className = "shotCursorText";
  // Only the zone the shot ended in keeps its fill (CSS); timer-only shots keep none.
  preset.dataset.zone =
    (shot.shotType || "").toLowerCase() === "timer_only"
      ? "none"
      : shot.verdict === "fast" || shot.verdict === "slow"
        ? shot.verdict
        : "on_recipe";
  // Compact legend (D5): the cut line, only the zone this shot ended in, the
  // shot and its post-stop drip tail as separate lines, and held weight.
  const zone = preset.dataset.zone,
    // Every entry is one swatch markup (two for the fast/slow zone) plus its text.
    leg = (c, t, ii) =>
      '<span class="rvLeg ' +
      c +
      '">' +
      (ii ? "<i></i><i></i>" : "<i></i>") +
      R.escHtml(t) +
      "</span>",
    legend = document.createElement("div");
  legend.className = "shotLegend";
  legend.innerHTML =
    leg("rvLegCut", __WEBUI_TEXT__("runtime.graph_legend_cut")) +
    (zone === "fast"
      ? leg("rvLegFast", __WEBUI_TEXT__("runtime.graph_legend_fast"), 1)
      : zone === "slow"
        ? leg("rvLegSlow", __WEBUI_TEXT__("runtime.graph_legend_slow"), 1)
        : zone === "on_recipe"
          ? leg("rvLegWindow", __WEBUI_TEXT__("runtime.graph_legend_corridor"))
          : "") +
    leg("rvLegLast", __WEBUI_TEXT__("runtime.graph_legend_last")) +
    (stop == null
      ? ""
      : leg("rvLegLast rvLegLastDrip", __WEBUI_TEXT__("runtime.graph_legend_drip")) +
        leg("rvLegStop", __WEBUI_TEXT__("runtime.graph_legend_stopped")) +
        leg("rvLegFinal", __WEBUI_TEXT__("runtime.graph_legend_final"))) +
    (m.held.length ? leg("rvLegHeld", __WEBUI_TEXT__("runtime.graph_legend_held")) : "");
  combo.className = "shotComboHost";
  h.append(preset, readout, legend, combo);
  fillShotCharts(combo, m);
  preset._draw = draw;
  R.observePresetHost(preset);
  draw();
}
let fadeSeq = 0;
// One chart for both series: weight on the left axis, flow on the right one,
// sharing the weight grid (10 g per line; flow takes the smallest step that fits).
function fillShotCharts(h, m) {
  const W = 240,
    H = 36,
    p = 1.5,
    X = (t) => p + (W - 2 * p) * Math.min(1, t / m.timeMax),
    Y = (v, max) => H - p - (H - 2 * p) * Math.max(0, Math.min(1, v / max)),
    xt = fixedChartTicks(m.timeMax, 10, R.UNIT.s),
    yt = fixedChartTicks(m.maxW, 10, R.UNIT.g),
    n = m.maxW / 10,
    step = [0.25, 0.5, 1, 2, 5].find((s) => s * n >= m.flowMax) ?? Math.ceil(m.flowMax / n),
    u = "sc" + ++fadeSeq,
    colors = [...new Set(m.segs.filter((s) => s.pts.length > 1).map((s) => s.color))];
  let defs = "";
  function series(segs, drips, max, flow) {
    function path(a, c, drip) {
      const d =
        a
          .map((q, i) => (i ? "L" : "M") + X(q.t).toFixed(1) + " " + Y(q.cg / 100, max).toFixed(1))
          .join(" ") + (a.length === 1 ? "h0" : "");
      let fill = "";
      if (!drip && a.length > 1 && a.some((q) => q.cg > 0)) {
        const id = u + "-" + defs.length;
        defs += R.fadeFill(id, c, flow ? 0.42 : 0.36, flow ? 0.02 : 0);
        fill =
          '<path d="' +
          d +
          "V" +
          (H - p) +
          "H" +
          X(a[0].t).toFixed(1) +
          'Z" fill="url(#' +
          id +
          ')"/>';
      }
      return (
        fill +
        '<path class="shotTrace' +
        (drip ? " shotDripTrace" : "") +
        '" d="' +
        d +
        '" fill="none" stroke="' +
        c +
        '" stroke-width="1.35" stroke-linejoin="round" stroke-linecap="round"' +
        (drip ? ' stroke-dasharray="3 3"' : "") +
        "/>"
      );
    }
    let svg = "";
    if (m.firstDropS > 0)
      svg += path(
        [
          { t: 0, cg: 0 },
          { t: m.firstDropS, cg: 0 },
          ...(flow && m.flowStart ? [m.flowStart] : []),
        ],
        flow ? "var(--gFlow)" : "var(--ok)",
      );
    for (const s of segs) svg += path(s.pts, s.color);
    for (const s of drips) svg += path(s.pts, s.color, true);
    if (!flow && m.held.length)
      svg +=
        '<path class="shotHeld" d="' +
        m.held
          .map((q) => "M" + X(q.t).toFixed(1) + " " + Y(q.cg / 100, max).toFixed(1) + "h0")
          .join("") +
        '" stroke="var(--mu)" stroke-width="2" stroke-linecap="round" opacity=".6" vector-effect="non-scaling-stroke"/>';
    return svg;
  }
  const grid = xt
      .map((q) => "M" + X(q[0]).toFixed(1) + " " + p + "V" + (H - p))
      .concat(
        yt.map(
          (q, i) => "M" + p + " " + (H - p - ((H - 2 * p) * i) / n).toFixed(1) + "H" + (W - p),
        ),
      )
      .join(""),
    ticks = (labels) =>
      labels
        .slice()
        .reverse()
        .map((q) => '<span class="shotYTick">' + R.escHtml(q) + "</span>")
        .join(""),
    // Flow is drawn first so the weight curve and its fill stay on top.
    body = series(m.flowSegs, m.dripFlowSegs, step * n, true) + series(m.segs, m.dripSegs, m.maxW);
  h.innerHTML =
    '<div class="shotCurve"><div class="shotSparkHost"><div class="shotSparkY">' +
    ticks(yt.map((q) => q[1])) +
    '</div><svg class="shotSpark" viewBox="0 0 ' +
    W +
    " " +
    H +
    '" preserveAspectRatio="none"><defs>' +
    defs +
    '</defs><path class="shotGrid" d="' +
    grid +
    '"/>' +
    body +
    // The cursor lives in its own unstretched layer, so its dots stay round.
    '</svg><svg class="shotSpark shotSparkCursor" aria-hidden="true"><g class="shotCursor"><line class="rvGuide" y1="0" y2="100%"/><circle class="rvHandle" r="5"/><circle class="rvHandle" r="5"/>' +
    R.PILL +
    '</g></svg><div class="shotSparkY shotSparkFlowY">' +
    ticks(yt.map((q, i) => R.withUnit(R.num(+(i * step).toFixed(2)), R.UNIT.gPerS))) +
    "</div>" +
    (m.finalPoint ? '<div class="shotDropOverlay"></div>' : "") +
    '<div class="ruleChartTicks"></div></div><div class="shotLegend">' +
    '<span class="rvLeg"><i class="shotKey"></i>' +
    __WEBUI_HTML__("home.weight_g") +
    "</span>" +
    '<span class="rvLeg"><i class="shotKey"></i>' +
    __WEBUI_HTML__("runtime.flow_rate_g_s") +
    "</span>" +
    (m.dripSegs.length || m.dripFlowSegs.length
      ? '<span class="rvLeg shotLegDrip"><i></i>' +
        __WEBUI_HTML__("runtime.graph_legend_drip") +
        "</span>"
      : "") +
    (m.held.length
      ? '<span class="rvLeg rvLegHeld"><i></i>' +
        __WEBUI_HTML__("runtime.graph_legend_held") +
        "</span>"
      : "") +
    (m.truncated
      ? '<span class="rvLeg">' + __WEBUI_HTML__("runtime.graph_legend_incomplete") + "</span>"
      : "") +
    "</div></div>";
  // The firmware CSP drops style attributes parsed from markup; CSSOM writes still apply.
  const c = h.querySelector(".shotSparkHost"),
    [kw, kf] = h.querySelectorAll(".shotKey");
  kw.style.background =
    colors.length > 1
      ? `linear-gradient(90deg,${colors[0]} 50%,${colors.at(-1)} 50%)`
      : colors[0] || "var(--ok)";
  kf.style.background = "var(--gFlow)";
  c.style.setProperty("--shotPlotMin", (n * 1.1).toFixed(2) + "rem");
  for (const axis of c.querySelectorAll(".shotSparkY")) {
    const y = axis.querySelectorAll(".shotYTick");
    // Each axis is as wide as its longest label (about .85ch per glyph), at least the preset chart's 30px.
    axis.style.width = `max(30px,${Math.max(...[...y].map((e) => e.textContent.length)) * 0.85}ch)`;
    y.forEach((e, i) => {
      e.style.top = (i / n) * 100 + "%";
      e.dataset.p = i === n ? 80 : i === 0 ? 70 : 20;
      e.dataset.k = e.textContent;
      e.style.visibility = "hidden";
    });
    axis.setAttribute("role", "img");
    axis.setAttribute("aria-label", [...y].map((e) => e.textContent).join(", "));
    watchChartLabels(axis);
  }
  fillChartTicks(
    c.querySelector(".ruleChartTicks"),
    xt.map((q, i) => [...q, i === 0 ? 80 : i === xt.length - 1 ? 70 : 20, "time-" + q[0]]),
    m.timeMax,
    true,
  );
  if (m.finalPoint) {
    const d = document.createElement("span");
    d.className = "shotFinalPoint";
    d.style.left = (X(m.finalPoint.t) / W) * 100 + "%";
    d.style.top = (Y(m.finalPoint.cg / 100, m.maxW) / H) * 100 + "%";
    Object.assign(d.style, {
      position: "absolute",
      width: "6px",
      height: "6px",
      boxSizing: "border-box",
      border: "1.35px solid " + m.dripSegs.at(-1).color,
      borderRadius: "50%",
      background: "var(--sf)",
      transform: "translate(-50%,-50%)",
      pointerEvents: "none",
    });
    d.setAttribute("aria-hidden", "true");
    h.querySelector(".shotDropOverlay").appendChild(d);
  }
  // Weight and flow dots share the cursor's time; the pill reads both, framed in the weight color.
  const cur = c.querySelector(".shotSparkCursor"),
    [guide, dotW, dotF, pill] = cur.firstChild.children,
    weight = m.pts.slice().sort((a, b) => a.t - b.t),
    flow = m.flowSegs
      .concat(m.dripFlowSegs)
      .flatMap((s) => s.pts)
      .sort((a, b) => a.t - b.t),
    attrs = (e, o) => Object.entries(o).forEach(([k, v]) => e.setAttribute(k, v));
  let cursorT = weight.at(-1).t;
  dotF.style.setProperty("--c", "var(--gFlow)");
  const seek = (t, held = true) => {
    cursorT = t = Math.round(Math.max(weight[0].t, Math.min(weight.at(-1).t, t)) * 10) / 10;
    const w = curveAt(weight, t),
      f = t >= flow[0]?.t && t <= flow.at(-1).t ? curveAt(flow, t) : null,
      x = (X(t) / W) * 100 + "%",
      yW = Y(w, m.maxW) / H,
      yF = f == null ? 1 : Y(f, step * n) / H,
      color =
        m.segs.concat(m.dripSegs).findLast((s) => s.pts[1] && s.pts[0].t <= t)?.color ??
        "var(--ok)",
      text = (form, a, b) =>
        R.sub(form, [R.num(t, 1), a, R.fixed(w), b, f == null ? "\u2014" : R.num(f, 1)]),
      dot = (c) => `<tspan fill="${c}">\u25CF</tspan>`;
    attrs(guide, { x1: x, x2: x });
    attrs(dotW, { cx: x, cy: yW * 100 + "%" });
    attrs(dotF, { cx: x, cy: yF * 100 + "%", visibility: f == null ? "hidden" : "visible" });
    attrs(c, {
      "aria-valuenow": t.toFixed(1),
      "aria-valuetext": text(__WEBUI_TEXT__("runtime.shot_flow_pill"), "\u00B7", "\u00B7"),
    });
    cur.style.setProperty("--c", color);
    if (!held) return;
    const box = cur.getBoundingClientRect();
    R.placePill(
      pill,
      text(__WEBUI_HTML__("runtime.shot_flow_pill"), dot(color), dot("var(--gFlow)")),
      (X(t) / W) * box.width,
      Math.min(yW, yF) * box.height,
    );
  };
  R.bindScrub(
    c,
    (x) =>
      ((((x - cur.getBoundingClientRect().left) / cur.clientWidth) * W - p) / (W - 2 * p)) *
      m.timeMax,
    seek,
    () => cursorT,
    null,
    ".rvHandle:not([visibility=hidden])",
  );
  attrs(c, {
    "aria-valuemin": weight[0].t.toFixed(1),
    "aria-valuemax": weight.at(-1).t.toFixed(1),
  });
  seek(cursorT, false);
  return m;
}
// The preset the three Stats charts follow (uiState.statsPreset): All, or the
// chosen one while it holds good shots; until one is chosen, or once the
// chosen one has none left, the active one while it holds good shots, else
// All, as the controller's header keeps following the active preset until a
// page names one. The header's `preset` names the one it was built for, so
// a header built for an earlier choice is told apart.
const statsChosenPreset = () => {
    const chosen = R.uiState.statsPreset,
      active = statsActivePreset(),
      has = (id) => (statsHeader().facets?.presets || []).some(([p]) => p === id);
    return chosen === 0 || has(chosen) ? chosen : has(active) ? active : 0;
  },
  statsActivePreset = () => (R.homeStatusCache()?.presets || R.presetState)?.activeId || 0;
// The Stats header (D10-D12): through the companion with the archive on, the
// one it builds over the whole history (S13) for any window; meanwhile, and
// whenever the companion cannot answer, the controller's, labelled and with
// its own windows only. Offline, the copy builds it (records.js). It stays
// here: Home and presets read only the controller's (AC15).
let statsMerged = null,
  statsMergedGood = null,
  statsMergedRetry = 0,
  statsGood = 0,
  statsHeaderAsk = 0,
  // The companion's last question, while pending or answered.
  statsMergedQuery = null;
const statsHeader = () => statsMerged || R.uiState.shotStats || {};
// The presets the toolbar's menu offers ([id, name], All first), and a pick.
let statsPresetItems = [];
function pickStatsPreset(v) {
  saveStatsChart("preset", (R.uiState.statsPreset = v));
  refreshMergedHeader();
  renderStatsDurChart();
}
function renderStatsDurChart() {
  const root = $("statsDurChart");
  if (!root) return;
  if (!root.dataset.ready) {
    root.className = "ruleChart";
    root.innerHTML = '<div id="statsDurChartPlot"></div>';
    root.dataset.ready = "1";
  }
  const host = $("statsDurChartPlot"),
    pick = $("statsPresetButton");
  if (!host) return;
  const st = statsHeader(),
    presets = R.homeStatusCache()?.presets || R.presetState,
    names = new Map(st.facets?.presets || []),
    ids = [...names.keys()],
    only = statsChosenPreset(),
    nameOf = (id) => R.presetLabel(presets.items?.find((x) => x.id === id)?.name || names.get(id)),
    // The firmware's charts over the panel's window, whatever the table's
    // order or scroll: density curves for all presets and the chosen one
    // (true = the same curve), and the timed arrivals oldest first.
    charts = st.dens || [],
    d = !only || charts[1] === true ? charts[0] : charts[1],
    // A series, or one value every shot shares.
    at = (v, i) => (Array.isArray(v) ? v[i] : v),
    timed = (st.cons?.t || []).map((t, i) => {
      const presetId = at(st.cons.p, i);
      return {
        arrivalS: t / 10,
        presetId,
        presetName: names.get(presetId),
        guard: st.cons.g?.[i] || 0,
        // Its own recipe window and verdict; a header without them hides
        // Recipe timing.
        fastS: at(st.cons.f, i) / 10,
        slowS: at(st.cons.s, i) / 10,
        verdict: st.cons.v?.[i] || 0,
        number: st.cons.n?.[i],
      };
    }),
    shots = timed.filter((r) => !only || r.presetId === only);
  // One toolbar button for the three charts names the preset they follow;
  // its menu lists All and the presets the log holds.
  statsPresetItems = [
    [0, __WEBUI_TEXT__("runtime.all_presets")],
    ...ids.map((id) => [id, nameOf(id)]),
  ];
  if (pick) {
    pick.hidden = !ids.length;
    pick.querySelector(".t").textContent = statsPresetItems.find(([v]) => v === only)[1];
  }
  // No good shots: no charts at all; none timed for this preset: no density.
  root.hidden = !ids.length;
  // A header built for another preset leaves the charts as they are until
  // the one they follow arrives: the companion is asked again, the
  // controller told the preset the page follows.
  if (st.preset != null && st.preset !== only) {
    if (statsMerged) refreshMergedHeader();
    else if (statsPresetSent !== only)
      R.sendUiOperation({ op: "stats", on: true, preset: (statsPresetSent = only) });
    return;
  }
  host.hidden = !d;
  renderStatsConsistency(shots);
  renderStatsRecipeTiming(shots);
  renderStatsCutAccuracy(st, !only && nameOf);
  const band = $("statsBandButton");
  if (band) {
    band.hidden = ["statsConsistency", "statsRecipeTiming", "statsCutAccuracy"].every(
      (id) => $(id).hidden,
    );
    band.querySelector(".t").textContent =
      R.uiState.statsBand === "ewma"
        ? __WEBUI_TEXT__("stats.band_ewma")
        : __WEBUI_TEXT__("stats.band_range");
    const bar = $("statsChartBar");
    bar.hidden = [...bar.children].every((b) => b.hidden);
  }
  if (!d) {
    host.innerHTML = "";
    return;
  }
  // Heights (0–100 of the peak) are sampled at 121 points from lo to hi;
  // the zone edges fall between samples.
  const { lo, hi, a, b, shared, h } = d,
    x = (t) => (((t - lo) / (hi - lo)) * 100).toFixed(2),
    dens = (t) => {
      const k = ((t - lo) / (hi - lo)) * 120,
        i = Math.max(0, Math.min(119, Math.floor(k)));
      return h[i] + (h[i + 1] - h[i]) * (k - i);
    },
    xs = Array.from({ length: 121 }, (_, i) => lo + ((hi - lo) * i) / 120),
    peak = 100,
    n = { fast: d.n[0], on_recipe: d.n[1], slow: d.n[2] },
    total = d.n[0] + d.n[1] + d.n[2],
    pct = {},
    L = (t) => R.axisLabel(t, R.UNIT.s);
  // Rounding the running total keeps the shares adding up to 100%.
  let sum = 0,
    done = 0;
  for (const k in n) done += pct[k] = Math.round((100 * (sum += n[k])) / total) - done;
  const zones = [
    ["fast", lo, a, "var(--gFast)", __WEBUI_TEXT__("runtime.fast")],
    ["on_recipe", a, b, "var(--ok)", __WEBUI_TEXT__("runtime.verdict_on_recipe")],
    ["slow", b, hi, "var(--gSlow)", __WEBUI_TEXT__("runtime.slow")],
  ];
  let svg = "",
    tops = "";
  for (const [k, t0, t1, c, name] of zones) {
    const line = [t0, ...xs.filter((t) => t > t0 && t < t1), t1]
      .map((t) => x(t) + " " + (50 - (46 * dens(t)) / peak).toFixed(2))
      .join(" L");
    svg +=
      R.fadeFill("sd" + k, c, 0.45, 0.02) +
      '<path d="M' +
      x(t0) +
      " 50 L" +
      line +
      " L" +
      x(t1) +
      ' 50Z" fill="url(#sd' +
      k +
      ')"/><path d="M' +
      line +
      '" fill="none" stroke="' +
      c +
      '" stroke-width="1.35" vector-effect="non-scaling-stroke"/>';
    tops +=
      "<span><b>" + R.percent(pct[k]) + "</b>" + R.num(n[k]) + " " + R.escHtml(name) + "</span>";
  }
  // Ticks step out from the window edges: seconds when shared, offsets otherwise.
  const ticks = [
    [a, shared ? L(a) : __WEBUI_TEXT__("runtime.window_start"), 80],
    [b, shared ? L(b) : __WEBUI_TEXT__("runtime.window_end"), 80],
  ];
  for (let d = 5; d < hi - lo; d += 5)
    ticks.push(
      [a - d, shared ? L(a - d) : "−" + L(d), 20],
      [b + d, shared ? L(b + d) : "+" + L(d), 20],
    );
  host.style.setProperty("--zf", x(a) + "%");
  host.style.setProperty("--zo", x(b) - x(a) + "%");
  // The legend says what each zone means, in seconds when the window is shared.
  host.innerHTML =
    '<p class="dcTitle">' +
    __WEBUI_HTML__("runtime.stats_title_time") +
    '</p><div class="statsDensZones">' +
    tops +
    '</div><div class="densPlot"><svg class="statsDensPlot" viewBox="0 0 100 50" preserveAspectRatio="none" aria-hidden="true">' +
    svg +
    '</svg><svg class="consCursor" aria-hidden="true"><g class="shotCursor"><line class="rvGuide" y1="0" y2="100%"/><circle class="rvHandle" r="5"/>' +
    R.PILL +
    '</g></svg></div><div class="ruleChartTicks"></div>' +
    statsLegend(statsWindowLegend(shared, a, b));
  fillChartTicks(
    host.querySelector(".ruleChartTicks"),
    ticks.filter(([t]) => t > lo && t < hi).map(([t, s, p]) => [t - lo, s, p]),
    hi - lo,
    true,
  );
  // The cursor starts on the peak and rides the curve in its zone's colour; the
  // pill reads the time and the share of shots within half a second of it.
  const plot = host.querySelector(".densPlot"),
    cur = plot.lastChild,
    [guide, dot, pill] = cur.firstChild.children,
    dx = (hi - lo) / 120,
    area = h.reduce((s, v, i) => s + (i && (v + h[i - 1]) / 2), 0) * dx,
    label = (t) =>
      shared
        ? L(t)
        : t < a
          ? "−" + L(a - t)
          : t > b
            ? "+" + L(t - b)
            : R.sub(__WEBUI_TEXT__("runtime.stats_time_window"), [L(t - a)]);
  let now = lo + h.indexOf(Math.max(...h)) * dx;
  const seek = (t, held = true) => {
    now = t = Math.round(Math.max(lo, Math.min(hi, t)) * 10) / 10;
    const px = x(t) + "%",
      y = 1 - (0.92 * dens(t)) / peak,
      text = R.sub(__WEBUI_TEXT__("runtime.stats_time_pill"), [
        label(t),
        Math.round((100 * dens(t)) / area),
      ]);
    guide.setAttribute("x1", px);
    guide.setAttribute("x2", px);
    dot.setAttribute("cx", px);
    dot.setAttribute("cy", y * 100 + "%");
    cur.style.setProperty("--c", zones[t < a ? 0 : t > b ? 2 : 1][3]);
    plot.setAttribute("aria-valuenow", t);
    plot.setAttribute("aria-valuetext", text);
    if (held)
      R.placePill(pill, R.escHtml(text), (x(t) / 100) * cur.clientWidth, y * cur.clientHeight);
  };
  R.bindScrub(
    plot,
    (cx) => {
      const r = cur.getBoundingClientRect();
      return lo + ((cx - r.left) / r.width) * (hi - lo);
    },
    seek,
    () => now,
    null,
    ".shotCursor .rvHandle",
  );
  plot.setAttribute("aria-label", __WEBUI_TEXT__("runtime.stats_time_cursor"));
  plot.setAttribute("aria-valuemin", lo);
  plot.setAttribute("aria-valuemax", hi);
  seek(now, false);
}
// Consistency of the window's timed shots, oldest first: each shot's time to
// target as a share of its own preset's average, so recipes of any length
// compare fairly.
// The level is the median distance from that average, so one odd shot cannot
// decide it; the bars and the band are coloured by the same 5 % and 10 %.
const CONSISTENT = 0.05,
  VARIED = 0.1;
function consistencyModel(rows) {
  const n = rows.length,
    avg = {};
  for (const r of rows) (avg[r.presetId] ??= []).push(r.arrivalS);
  for (const k in avg) avg[k] = avg[k].reduce((a, v) => a + v, 0) / avg[k].length;
  const rel = rows.map((r) => r.arrivalS / avg[r.presetId] - 1),
    d = rel.map(Math.abs).sort((a, b) => a - b),
    typical = n < 5 ? null : (d[(n - 1) >> 1] + d[n >> 1]) / 2,
    // One preset reads in seconds (sec is its average), several in percent.
    sec = Object.keys(avg).length === 1 ? avg[rows[0].presetId] : 0,
    // Never narrower than twice the band, never so wide one outlier flattens
    // the rest; then up to whole (or half) seconds or 5 % steps for the labels.
    raw = Math.min(
      6 * CONSISTENT,
      Math.max(2 * CONSISTENT, Math.max(0, ...rel.map(Math.abs)) * 1.15),
    ),
    step = sec ? (raw * sec < 2 ? 0.5 : 1) / sec : 0.05;
  return {
    rows,
    rel,
    sec,
    typical,
    M: Math.ceil(raw / step - 1e-9) * step,
    level:
      typical == null
        ? "few"
        : typical <= CONSISTENT
          ? "good"
          : typical <= VARIED
            ? "fair"
            : "poor",
    spread: n ? Math.max(...rel) - Math.min(...rel) : 0,
  };
}
// A chart legend: [class, text] pairs; a null class is a plain label.
function statsLegend(items) {
  return (
    '<div class="statsLegend">' +
    items
      .map(
        ([k, text]) =>
          "<span>" + (k ? '<i class="' + k + '"></i>' : "") + R.escHtml(text) + "</span>",
      )
      .join("") +
    "</div>"
  );
}
// Shot time and Recipe timing share the verdicts' legend, in seconds when
// every shot shares the window from `a` to `b`.
function statsWindowLegend(shared, a, b) {
  const L = (v) => R.axisLabel(v, R.UNIT.s);
  return [
    [
      "fast",
      shared
        ? R.sub(__WEBUI_TEXT__("runtime.stats_legend_fast"), [L(a)])
        : __WEBUI_TEXT__("runtime.stats_legend_fast_window"),
    ],
    [
      "on",
      shared
        ? R.sub(__WEBUI_TEXT__("runtime.stats_legend_on"), [L(a), L(b)])
        : __WEBUI_TEXT__("runtime.stats_legend_on_window"),
    ],
    [
      "slow",
      shared
        ? R.sub(__WEBUI_TEXT__("runtime.stats_legend_slow"), [L(b)])
        : __WEBUI_TEXT__("runtime.stats_legend_slow_window"),
    ],
  ];
}
// The bar charts' band and each guard.
function statsBandLegend() {
  return [
    R.uiState.statsBand === "ewma"
      ? ["spread", __WEBUI_TEXT__("runtime.stats_legend_spread")]
      : ["spread", R.sub(__WEBUI_TEXT__("runtime.stats_legend_range"), [SPREAD_SHOTS])],
    ["guard g1", __WEBUI_TEXT__("runtime.stats_legend_guard_fast")],
    ["guard g2", __WEBUI_TEXT__("runtime.stats_legend_guard_slow")],
    ["guard g3", __WEBUI_TEXT__("runtime.stats_legend_time_limit")],
  ];
}
// Consistency and Cut accuracy share one legend: the three sizes, then the
// band and guards, the limits written in the chart's own units.
function statsSizeLegend(near, mid, far) {
  return [
    ["near", R.sub(__WEBUI_TEXT__("runtime.stats_legend_within"), [near])],
    ["mid", R.sub(__WEBUI_TEXT__("runtime.stats_legend_off_range"), mid)],
    ["far", R.sub(__WEBUI_TEXT__("runtime.stats_legend_off_more"), [far])],
    ...statsBandLegend(),
  ];
}
// Consistency, Recipe timing and Cut accuracy share one frame: a column per
// shot (at least ten, latest on the right) on a 0–100 × 0–50 plot whose
// centre line is the reference; the band of recent counted shots behind the
// bars; tinted bars with a solid tip, guard-stopped ones neutral under a
// dashed border; the scale in a right gutter; and the shot cursor with its
// pill. `c` gives the title, figures, values and scale, each bar's class,
// colour and pill, `side`, the colour class of a value for the band (a key of
// `colors`, the sizes unless given), and optionally a `zone` drawn around the
// line, ± that value. For Consistency and Cut accuracy colour says how far a
// shot landed, never which way: the side of the line already says that.
// Within the near limit is green, up to the far one amber, beyond red.
const SPREAD_SHOTS = 5,
  BAND_WEIGHT = 0.5,
  BAND_MIN_SHOTS = 3,
  SIZE_COLORS = { near: "var(--ok)", mid: "var(--lw)", far: "var(--gFast)" },
  sizeOf = (v, near, far) =>
    Math.abs(v) <= near + 1e-9 ? "near" : Math.abs(v) <= far + 1e-9 ? "mid" : "far";
// The band behind the bars: the recent average of the counted shots plus or
// minus their spread, each older shot weighing half as much as the next, so
// it follows a change of trend within a few shots. It always starts at the
// reference line, so it shows how far recent shots reach, and takes the
// colour of their typical distance on the side of their average.
// Hidden below BAND_MIN_SHOTS counted shots.
function statsBand(vals, counts, side) {
  const band = [];
  for (let i = 0, k = 0, m = 0, v = 0, d = 0; i < vals.length; i++) {
    if (counts(i)) {
      const e = vals[i] - m;
      if (k++) {
        m += BAND_WEIGHT * e;
        v = (1 - BAND_WEIGHT) * (v + BAND_WEIGHT * e * e);
        d += BAND_WEIGHT * (Math.abs(vals[i]) - d);
      } else ((m = vals[i]), (d = Math.abs(m)));
    }
    if (k >= BAND_MIN_SHOTS) {
      const s = Math.sqrt(v);
      band.push({ i, m, hi: Math.max(0, m + s), lo: Math.min(0, m - s), k: side(m > 0 ? d : -d) });
    }
  }
  return band;
}
// "ewma": the weighted band, one solid-colour stretch per shot, the recent
// average drawn over it.
function statsEwmaBand(band, { X, Y, f }) {
  let svg = "";
  for (let i = 1; i < band.length; i++) {
    const p = band[i - 1],
      q = band[i];
    svg +=
      '<path class="consSpread ' +
      q.k +
      '" d="M' +
      [
        [X(p.i), Y(p.hi)],
        [X(q.i), Y(q.hi)],
        [X(q.i), Y(q.lo)],
        [X(p.i), Y(p.lo)],
      ]
        .map((pt) => f(pt[0]) + " " + f(pt[1]))
        .join("L") +
      'Z"/>';
  }
  if (band.length)
    svg +=
      '<path class="consMean" d="M' +
      band.map((p) => f(X(p.i)) + " " + f(Y(p.m))).join("L") +
      '"/>';
  return svg;
}
// "range": the spread of the last SPREAD_SHOTS counted shots, fading from its
// edges to the centre line. A shot's spread starts at its bar's left edge and
// holds across the bar, then slopes to the next shot's in the gap, keeping its
// colours. Each half takes the colour of its own farthest shot: the highest
// above the line, the lowest below it.
function statsRangeBand(c, vals, { n, X, Y, half, f }) {
  const spread = [];
  for (let i = 0, win = []; i < n; i++) {
    if (c.counts(i)) win = [...win, vals[i]].slice(-SPREAD_SHOTS);
    spread.push(win.length ? win : null);
  }
  let svg =
    "<defs>" +
    Object.entries(c.colors || SIZE_COLORS)
      .map(
        ([k, color]) =>
          '<linearGradient id="' +
          c.id +
          "Band" +
          k +
          '" gradientUnits="userSpaceOnUse" x1="0" y1="2" x2="0" y2="48">' +
          [0, 0.5, 1]
            .map(
              (o) =>
                '<stop offset="' +
                o +
                '" stop-color="' +
                color +
                '" stop-opacity="' +
                (o === 0.5 ? 0.02 : 0.45) +
                '"/>',
            )
            .join("") +
          "</linearGradient>",
      )
      .join("") +
    "</defs>";
  const up = (y) => Math.min(y, 25),
    down = (y) => Math.max(y, 25),
    part = (k, x0, a0, b0, x1, a1, b1) =>
      Math.max(b0 - a0, b1 - a1) > 0.01
        ? '<path class="consRange ' +
          k +
          '" d="M' +
          [x0, a0, x1, a1, x1, b1, x0, b0]
            .map((v, i) => (i % 2 ? " " : i ? "L" : "") + f(v))
            .join("") +
          'Z"/>'
        : "";
  for (let i = 0, prev = null; i < n; i++) {
    const w = spread[i];
    if (!w) continue;
    const s = {
        x: X(i),
        hi: Y(Math.max(...w)),
        lo: Y(Math.min(...w)),
        up: c.side(Math.max(0, ...w)),
        down: c.side(Math.min(0, ...w)),
      },
      L = s.x - half;
    if (prev)
      svg +=
        part(prev.up, prev.x + half, up(prev.hi), up(prev.lo), L, up(s.hi), up(s.lo)) +
        part(prev.down, prev.x + half, down(prev.hi), down(prev.lo), L, down(s.hi), down(s.lo));
    svg +=
      part(s.up, L, up(s.hi), up(s.lo), s.x + half, up(s.hi), up(s.lo)) +
      part(s.down, L, down(s.hi), down(s.lo), s.x + half, down(s.hi), down(s.lo));
    prev = s;
  }
  return svg;
}
function missChart(root, c) {
  const { vals, M } = c,
    n = vals.length,
    W = Math.max(10, n),
    gap = 94 / (W - 1),
    half = gap * 0.27,
    X = (i) => 3 + (W - n + i) * gap,
    Y = (v) => 25 - (23 * Math.max(-M, Math.min(M, v))) / M,
    f = (v) => v.toFixed(2),
    geo = { n, X, Y, half, f };
  // The zone first, under the band: a faint fill between two dashed limits.
  let svg =
    (c.zone
      ? '<rect class="consZone" x="0" width="100" y="' +
        f(Y(c.zone)) +
        '" height="' +
        f(Y(-c.zone) - Y(c.zone)) +
        '"/><path class="consLimit" d="M0 ' +
        f(Y(c.zone)) +
        "H100M0 " +
        f(Y(-c.zone)) +
        'H100"/>'
      : "") +
    (R.uiState.statsBand === "ewma"
      ? statsEwmaBand(statsBand(vals, c.counts, c.side), geo)
      : statsRangeBand(c, vals, geo));
  let rings = "";
  for (let i = 0; i < n; i++) {
    const v = vals[i],
      k = c.cls(i),
      x = f(X(i) - half),
      w = f(2 * half),
      y = Y(v),
      h = Math.abs(y - 25);
    if (c.ring?.(i)) {
      rings += '<circle class="cutRing" cx="' + f(X(i)) + '%" cy="50%" r="4"/>';
      continue;
    }
    svg +=
      '<rect class="consBar ' +
      k +
      '" x="' +
      x +
      '" width="' +
      w +
      '" y="' +
      f(h < 0.6 ? 24.7 : Math.min(y, 25)) +
      '" height="' +
      f(Math.max(h, 0.6)) +
      '"/>' +
      (c.guard(i)
        ? '<path class="consRim ' + k + '" d="M' + x + " 25V" + f(y) + "h" + w + 'V25"/>'
        : '<path class="consCap ' + k + '" d="M' + x + " " + f(y) + "h" + w + '"/>') +
      (Math.abs(v) > M
        ? '<path class="consOver ' + k + '" d="M' + x + " " + (v > 0 ? 1 : 49) + "h" + w + '"/>'
        : "");
  }
  root.innerHTML =
    '<p class="dcTitle">' +
    R.escHtml(c.title) +
    '</p><div class="statsDensZones">' +
    c.head +
    '</div><div class="consPlot"><svg class="statsDensPlot" viewBox="0 0 100 50" preserveAspectRatio="none" aria-hidden="true">' +
    svg +
    '<path class="consAvg" d="M0 25H100"/></svg>' +
    c.edges.map((e) => '<span class="consEdge">' + R.escHtml(e) + "</span>").join("") +
    '<svg class="consCursor" aria-hidden="true">' +
    rings +
    '<g class="shotCursor"><line class="rvGuide" y1="0" y2="100%"/><circle class="rvHandle" r="5"/>' +
    R.PILL +
    '</g></svg></div><div class="ruleChartTicks"><span class="ruleTick">' +
    __WEBUI_HTML__("runtime.consistency_oldest") +
    '</span><span class="ruleTick">' +
    __WEBUI_HTML__("runtime.consistency_latest") +
    "</span></div>" +
    statsLegend(c.legend);
  // The firmware CSP drops markup style attributes; CSSOM writes still apply.
  const plot = root.querySelector(".consPlot"),
    cur = plot.lastChild,
    [guide, dot, pill] = cur.querySelector(".shotCursor").children,
    [t0, t1] = root.querySelectorAll(".ruleTick");
  [Y(M), 25, Y(-M)].forEach(
    (y, k) => (plot.querySelectorAll(".consEdge")[k].style.top = y * 2 + "%"),
  );
  t0.style.left = X(0) - half + "%";
  t0.hidden = n < 4;
  t1.style.left = "100%";
  let at = n - 1;
  const seek = (v, held = true) => {
    at = Math.max(0, Math.min(n - 1, v > at ? Math.ceil(v) : Math.floor(v)));
    const x = X(at) + "%",
      y = c.ring?.(at) ? 25 : Y(vals[at]),
      text = c.pill(at);
    guide.setAttribute("x1", x);
    guide.setAttribute("x2", x);
    dot.setAttribute("cx", x);
    dot.setAttribute("cy", y * 2 + "%");
    cur.style.setProperty("--c", c.color(at));
    plot.setAttribute("aria-valuenow", at + 1);
    plot.setAttribute("aria-valuetext", text);
    if (held)
      R.placePill(
        pill,
        R.escHtml(text),
        (X(at) / 100) * cur.clientWidth,
        (y / 50) * cur.clientHeight,
      );
  };
  R.bindScrub(
    plot,
    (cx) => {
      const b = cur.getBoundingClientRect();
      return Math.round((((cx - b.left) / b.width) * 100 - 3) / gap) - (W - n);
    },
    seek,
    () => at,
    null,
    ".shotCursor .rvHandle",
  );
  plot.setAttribute("aria-label", c.aria);
  plot.setAttribute("aria-valuemin", 1);
  plot.setAttribute("aria-valuemax", n);
  seek(at, false);
}
// A guard-stopped shot: neutral under a dashed border in the guard's colour;
// guard 3 is a time limit, whose shot would have reached its target, if ever,
// after the time shown.
const guardColor = (g) => ["", "var(--gFast)", "var(--gSlow)", "var(--mu)"][g],
  arrivalLabel = (r) => (r.guard === 3 ? "≥ " : "") + R.axisLabel(r.arrivalS, R.UNIT.s);
function renderStatsConsistency(shots) {
  const root = $("statsConsistency");
  if (!root) return;
  const m = consistencyModel(shots),
    { rows, rel, sec, M } = m,
    n = rows.length;
  root.hidden = !n;
  if (!n) return;
  const L = (v) => (sec ? R.axisLabel(v * sec, R.UNIT.s) : R.percent(+(v * 100).toFixed(1))),
    signed = (v, k = Math.round(v * (sec || 100) * 10)) =>
      (k > 0 ? "+" : k < 0 ? "−" : "") + L(Math.abs(v)),
    size = (i) => sizeOf(rel[i], CONSISTENT, VARIED),
    pct = (v) => Math.round(v * 100);
  root.dataset.level = m.level;
  missChart(root, {
    id: "cons",
    title: __WEBUI_TEXT__("runtime.stats_title_consistency"),
    head:
      "<span><b>" +
      (m.typical == null ? "—" : "±" + R.escHtml(L(m.typical))) +
      "</b>" +
      {
        good: __WEBUI_HTML__("runtime.consistency_good"),
        fair: __WEBUI_HTML__("runtime.consistency_fair"),
        poor: __WEBUI_HTML__("runtime.consistency_poor"),
        few: __WEBUI_HTML__("runtime.consistency_few"),
      }[m.level] +
      "</span><span><b>" +
      R.escHtml(L(m.spread)) +
      "</b>" +
      __WEBUI_HTML__("runtime.consistency_spread") +
      "</span><span><b>" +
      R.num(n) +
      "</b>" +
      __WEBUI_HTML__("runtime.consistency_shots") +
      "</span>",
    vals: rel,
    M,
    // Guard-stopped shots still count: their timing is the variation shown.
    counts: () => true,
    cls: (i) => (rows[i].guard ? "guard g" + rows[i].guard : size(i)),
    guard: (i) => rows[i].guard,
    color: (i) => (rows[i].guard ? guardColor(rows[i].guard) : SIZE_COLORS[size(i)]),
    side: (v) => sizeOf(v, CONSISTENT, VARIED),
    edges: ["+" + L(M), sec ? L(1) : __WEBUI_TEXT__("runtime.consistency_avg"), "−" + L(M)],
    pill: (i) =>
      R.sub(__WEBUI_TEXT__("runtime.consistency_pill"), [
        rows[i].number ?? i + 1,
        sec ? "" : " · " + shotPresetName(rows[i]),
        arrivalLabel(rows[i]),
        signed(rel[i]),
      ]),
    aria: __WEBUI_TEXT__("runtime.consistency_cursor"),
    legend: statsSizeLegend(
      R.percent(pct(CONSISTENT)),
      [pct(CONSISTENT), R.percent(pct(VARIED))],
      R.percent(pct(VARIED)),
    ),
  });
}
// Recipe timing: each timed shot against its own recipe window, oldest
// first, its arrival measured from the window's centre in half windows (±1
// at its edges), shown in seconds while every window has the same width (sec
// is that half window), else as a share of each shot's own. Bars take the
// verdict the controller stored, the one Shot time counts; the band's halves
// take the side of the window their farthest shot reached. The scale spans
// 1.5 to 3 half windows, in half or whole seconds or 50 % steps.
const RECIPE_COLORS = { fast: "var(--gFast)", on: "var(--ok)", slow: "var(--gSlow)" },
  RECIPE_VERDICTS = ["on", "fast", "slow"],
  // Shots leaning less than this share of the half window are centred.
  RECIPE_CENTRED = 0.05;
function recipeModel(rows) {
  const n = rows.length,
    // In whole tenths, so equal widths compare equal wherever they sit.
    half = (r) => Math.round((r.slowS - r.fastS) * 10) / 20,
    sec = new Set(rows.map(half)).size === 1 ? half(rows[0]) : 0,
    vals = rows.map((r) => (r.arrivalS - (r.fastS + r.slowS) / 2) / half(r)),
    raw = Math.min(3, Math.max(1.5, Math.max(0, ...vals.map(Math.abs)) * 1.15)),
    step = sec ? (raw * sec < 4 ? 0.5 : 1) / sec : 0.5,
    count = (k) => rows.filter((r) => RECIPE_VERDICTS[r.verdict] === k).length;
  return {
    rows,
    vals,
    sec,
    M: Math.min(Math.ceil(raw / step - 1e-9), Math.floor(3 / step + 1e-9)) * step,
    lean: n ? vals.reduce((a, v) => a + v, 0) / n : 0,
    on: count("on"),
    fast: count("fast"),
    slow: count("slow"),
    // Every shot's window the same: its limits and centre in seconds.
    window: new Set(rows.map((r) => r.fastS + "/" + r.slowS)).size === 1 && rows[0],
  };
}
function renderStatsRecipeTiming(shots) {
  const root = $("statsRecipeTiming");
  if (!root) return;
  root.hidden = !shots.length || !shots.every((r) => r.slowS > r.fastS);
  if (root.hidden) return;
  const m = recipeModel(shots),
    { rows, vals, sec, M, window: w } = m,
    n = rows.length,
    L = (v) => (sec ? R.axisLabel(v * sec, R.UNIT.s) : R.percent(+(v * 100).toFixed(1))),
    signed = (v, k = Math.round(v * (sec || 100) * 10)) =>
      (k > 0 ? "+" : k < 0 ? "−" : "±") + L(Math.abs(v)),
    side = (v) => (v > 1 + 1e-9 ? "slow" : v < -1 - 1e-9 ? "fast" : "on"),
    verdict = (i) => RECIPE_VERDICTS[rows[i].verdict],
    several = new Set(rows.map((r) => r.presetId)).size > 1;
  missChart(root, {
    id: "rcp",
    title: __WEBUI_TEXT__("runtime.stats_title_recipe"),
    head:
      "<span><b>" +
      // Rounded as Shot time shares out its own, so both read the same.
      R.percent(Math.round((100 * (m.fast + m.on)) / n) - Math.round((100 * m.fast) / n)) +
      "</b>" +
      __WEBUI_HTML__("runtime.verdict_on_recipe") +
      "</span><span><b>" +
      R.num(m.fast) +
      "</b>" +
      __WEBUI_HTML__("runtime.fast") +
      "</span><span><b>" +
      R.num(m.slow) +
      "</b>" +
      __WEBUI_HTML__("runtime.slow") +
      "</span><span><b>" +
      R.escHtml(signed(m.lean)) +
      "</b>" +
      (Math.abs(m.lean) < RECIPE_CENTRED
        ? __WEBUI_HTML__("runtime.cut_centred")
        : m.lean > 0
          ? __WEBUI_HTML__("runtime.recipe_leans_slow")
          : __WEBUI_HTML__("runtime.recipe_leans_fast")) +
      "</span>",
    vals,
    M,
    zone: 1,
    colors: RECIPE_COLORS,
    // Guard-stopped shots still count: their timing is what the window judged.
    counts: () => true,
    cls: (i) => (rows[i].guard ? "guard g" + rows[i].guard : verdict(i)),
    guard: (i) => rows[i].guard,
    color: (i) => (rows[i].guard ? guardColor(rows[i].guard) : RECIPE_COLORS[verdict(i)]),
    side,
    edges: [
      "+" + L(M),
      w ? R.axisLabel((w.fastS + w.slowS) / 2, R.UNIT.s) : __WEBUI_TEXT__("runtime.recipe_mid"),
      "−" + L(M),
    ],
    pill: (i) =>
      R.sub(__WEBUI_TEXT__("runtime.consistency_pill"), [
        rows[i].number ?? i + 1,
        several ? " · " + shotPresetName(rows[i]) : "",
        arrivalLabel(rows[i]),
        signed(vals[i]),
      ]),
    aria: __WEBUI_TEXT__("runtime.recipe_cursor"),
    legend: [...statsWindowLegend(!!w, w.fastS, w.slowS), ...statsBandLegend()],
  });
}
// Cut accuracy: how far each automatic stop of the chosen preset, or of
// every preset with All, settled from its own shot's target, from the
// header's "cut" series (oldest first). A bullseye settles exactly on the
// target, as the Bullseye melody counts it; shots a guard or a time limit
// stopped are drawn but not scored. Past CUT_CLOSE_G a miss is amber, past CUT_FAR_G
// red.
const CUT_CLOSE_G = 0.2,
  CUT_FAR_G = 0.5;
function cutModel(cut) {
  const rows = cut.e.map((e, i) => ({
      targetG: (Array.isArray(cut.t) ? cut.t[i] : cut.t) / 10,
      presetId: Array.isArray(cut.p) ? cut.p[i] : cut.p,
      missG: e / 100,
      guard: cut.g?.[i] || 0,
      number: cut.n?.[i],
    })),
    kind = (r) =>
      r.guard
        ? "guard g" + r.guard
        : !Math.round(r.missG * 100)
          ? "bull"
          : sizeOf(r.missG, CUT_CLOSE_G, CUT_FAR_G),
    scored = rows.filter((r) => !r.guard),
    mean = (f) => scored.reduce((s, r) => s + f(r), 0) / (scored.length || 1),
    max = Math.max(0, ...scored.map((r) => Math.abs(r.missG)));
  return {
    rows,
    kind,
    scored: scored.length,
    bulls: scored.filter((r) => kind(r) === "bull").length,
    within: scored.filter((r) => Math.abs(r.missG) <= CUT_CLOSE_G + 1e-9).length,
    miss: mean((r) => Math.abs(r.missG)),
    lean: mean((r) => r.missG),
    // At least ±0.5 g, at most ±1.5 g, in 0.25 g steps over the scored misses.
    M: Math.min(1.5, Math.max(0.5, Math.ceil((max * 1.15) / 0.25 - 1e-9) * 0.25)),
  };
}
// With All (`nameOf` set) each shot's pill names its preset.
function renderStatsCutAccuracy(st, nameOf) {
  const root = $("statsCutAccuracy");
  if (!root) return;
  root.hidden = !st.facets?.presets?.length;
  if (root.hidden) return;
  const title = __WEBUI_TEXT__("runtime.stats_title_cut");
  if (!st.cut?.e?.length) {
    root.innerHTML =
      '<p class="dcTitle">' +
      R.escHtml(title) +
      '</p><p class="fieldHint">' +
      __WEBUI_HTML__("runtime.cut_none") +
      "</p>";
    return;
  }
  const m = cutModel(st.cut),
    { rows, kind, M } = m,
    num = (v) => {
      const t = (Math.round(v * 100) / 100).toFixed(2);
      return R.num(t.endsWith("0") ? t.slice(0, -1) : t);
    },
    grams = (v) => R.withUnit(num(v), R.UNIT.g),
    // The sign follows the hundredths shown, so a rounded zero reads ±0.
    signed = (v, k = Math.round(v * 100)) => (k > 0 ? "+" : k < 0 ? "−" : "±") + grams(Math.abs(v)),
    pct = (k) => (m.scored ? R.percent(Math.round((100 * k) / m.scored)) : "—"),
    within = R.sub(__WEBUI_TEXT__("runtime.cut_within"), [grams(CUT_CLOSE_G)]);
  missChart(root, {
    id: "cut",
    title,
    head:
      "<span><b>" +
      R.sub(__WEBUI_HTML__("runtime.cut_of"), [m.bulls, m.scored]) +
      "</b>" +
      __WEBUI_HTML__("runtime.cut_bullseyes") +
      "</span><span><b>" +
      pct(m.within) +
      "</b>" +
      R.escHtml(within) +
      "</span><span><b>" +
      (m.scored ? R.escHtml(grams(m.miss)) : "—") +
      "</b>" +
      __WEBUI_HTML__("runtime.cut_avg_miss") +
      "</span><span><b>" +
      (m.scored ? R.escHtml(signed(m.lean)) : "—") +
      "</b>" +
      (Math.abs(m.lean) < 0.05
        ? __WEBUI_HTML__("runtime.cut_centred")
        : m.lean > 0
          ? __WEBUI_HTML__("runtime.cut_leans_over")
          : __WEBUI_HTML__("runtime.cut_leans_under")) +
      "</span>",
    vals: rows.map((r) => r.missG),
    M,
    counts: (i) => !rows[i].guard,
    cls: (i) => kind(rows[i]),
    ring: (i) => kind(rows[i]) === "bull",
    guard: (i) => rows[i].guard,
    color: (i) =>
      rows[i].guard
        ? guardColor(rows[i].guard)
        : SIZE_COLORS[sizeOf(rows[i].missG, CUT_CLOSE_G, CUT_FAR_G)],
    side: (v) => sizeOf(v, CUT_CLOSE_G, CUT_FAR_G),
    edges: ["+" + grams(M), __WEBUI_TEXT__("runtime.cut_target"), "−" + grams(M)],
    pill: (i) =>
      R.sub(__WEBUI_TEXT__("runtime.cut_pill"), [
        rows[i].number ?? i + 1,
        nameOf ? " · " + nameOf(rows[i].presetId) : "",
        R.sub(__WEBUI_TEXT__("runtime.cut_of"), [
          grams(rows[i].targetG + rows[i].missG),
          grams(rows[i].targetG),
        ]),
        kind(rows[i]) === "bull" ? __WEBUI_TEXT__("runtime.cut_bullseye") : signed(rows[i].missG),
      ]),
    aria: __WEBUI_TEXT__("runtime.cut_cursor"),
    legend: [
      ["bull", __WEBUI_TEXT__("runtime.cut_bullseye")],
      ...statsSizeLegend(
        grams(CUT_CLOSE_G),
        [num(CUT_CLOSE_G), grams(CUT_FAR_G)],
        grams(CUT_FAR_G),
      ),
    ],
  });
}
function renderShotStats() {
  const z = "—",
    s = statsHeader(),
    q = (i, v, c) => {
      const e = $("statsAvg" + i);
      if (e) {
        e.textContent = v;
        if (c != null) {
          e.classList.toggle("shotErrHi", c > 0);
          e.classList.toggle("shotErrLo", c < 0);
        }
      }
    },
    f = (v, p, u = "") => (v == null ? z : R.num(v, p) + u);
  q("Dur", f(s.avgDurationS, 1, R.UNIT.s));
  q("Weight", f(s.avgYieldG, 1, R.UNIT.g));
  q("Daily", f(s.shotsPerDay, 1));
  q("Err", s.avgErrorPct == null ? z : R.percent(R.num(s.avgErrorPct, 1)), s.avgErrorPct);
  q("Flow", s.avgFlowGps == null ? z : R.withUnit(R.num(s.avgFlowGps, 2), R.UNIT.gPerS));
  // A date span covers its newest 100 shots on the controller, 1000 on the companion.
  const note = $("statsHeaderNote"),
    standIn = !statsMerged && !R.offlineView && archiveStatsReady(),
    cap = statsMerged ? 1000 : 100;
  note.hidden = !standIn && !(R.uiState.statsSpan != null && s.shotCount >= cap);
  note.textContent = !standIn
    ? R.plural(__WEBUI_TEXT__("stats.span_capped"), cap)
    : __WEBUI_TEXT__("stats.header_controller_only");
  statsWindowChoices();
  renderStatsDurChart();
}
async function refreshMergedHeader() {
  const ready = archiveStatsReady(),
    epoch = statsStreamEpoch,
    query =
      "stats?" +
      new URLSearchParams({
        ...statsScope(1000),
        active: statsChosenPreset(),
        epoch,
      });
  // A choice and the controller's header that follows it ask the same: a
  // question pending or answered is not asked again.
  if (ready && query === statsMergedQuery) return;
  const ask = ++statsHeaderAsk;
  statsMergedQuery = ready ? query : null;
  const reply = ready ? await companionArchive(query).catch(() => null) : null;
  if (ask !== statsHeaderAsk) return;
  // A failed answer shows the controller's header, labelled, and asks the
  // companion again a little later while Stats stay open; it and one from an
  // older copy (while a shot holds the sync) may be asked again.
  statsMerged = reply?.stats || null;
  if (reply) statsMergedGood = reply.good;
  if (reply?.epoch !== epoch) statsMergedQuery = null;
  clearTimeout(statsMergedRetry);
  if (!reply && archiveStatsReady())
    statsMergedRetry = setTimeout(() => shotStatsViewActive() && refreshMergedHeader(), 15e3);
  // Only the header changed: the rows stay as they are.
  if (shotStatsViewActive()) R.paint(renderShotStats);
}
// S18: every window smaller than the stored good shots, whatever the list's
// filter, since the header covers them all, plus the smallest one that covers
// them; no choice up to ten. The companion's header adds 500 and 1000 over the
// whole history; the pressed window is always the one the shown header covers.
// A selection no longer offered falls to the largest window shown. While the
// controller's header stands in for the companion's, the choice stays for its
// return: the largest button shown covers the same shots.
// The window sizes the toolbar's menu offers, the one it marks (none while a
// date span stands instead), and whether the companion's whole history adds
// 500 and 1000. The dates are always offered once there is a good shot.
const statsWindowState = { shown: [], pressed: 10, merged: false };
function statsWindowChoices() {
  const merged = !!statsMerged,
    span = R.uiState.statsSpan,
    n = merged ? (statsMergedGood ?? statsGood) : statsGood,
    sizes = merged ? [10, 25, 50, 100, 500, 1000] : [10, 25, 50, 100],
    shown = sizes.filter((v, i) => i === 0 || sizes[i - 1] < n),
    chosen = merged ? R.uiState.statsWindow : Math.min(R.uiState.statsWindow, 100),
    standIn = !merged && !R.offlineView && archiveStatsReady(),
    pressed = span != null ? null : standIn && !shown.includes(chosen) ? shown.at(-1) : chosen;
  Object.assign(statsWindowState, { shown, pressed, merged });
  const b = $("statsWindowButton");
  b.hidden = !n && span == null;
  b.querySelector(".t").textContent =
    span != null ? statsSpanLabel(span) : R.sub(__WEBUI_TEXT__("stats.last_n"), [pressed]);
  // A span up to today moves at the controller's midnight.
  if (span != null && String(statsDays()) !== statsDaysAsked) {
    sendStatsWindow();
    refreshMergedHeader();
  } else if (
    span == null &&
    !shown.includes(pressed) &&
    (merged ? statsMergedGood != null : statsSynced)
  ) {
    R.uiState.statsWindow = shown.at(-1);
    sendStatsWindow();
    // 500→100 or 1000→500 may leave the controller's window as it was: the
    // whole-history header follows the new choice itself.
    if (merged) refreshMergedHeader();
  }
}
function sendStatsWindow() {
  // Only the header changes: the firmware refreshes it and keeps the rows;
  // past 100 the controller keeps its largest window and the companion's
  // header covers the rest.
  R.sendUiOperation({ op: "stats", on: true, ...statsScope(100) });
}
// The date spans: today and the last 3, 7 and 30 days by the controller's
// calendar, or a custom [from, to] pair of ISO dates; days count from
// 1970-01-01 in the controller's zone, as its shots' local times do.
const STATS_SPANS = [1, 3, 7, 30],
  isoDay = (d) => new Date(d * 864e5).toISOString().slice(0, 10),
  dayOf = (iso) => Date.parse(iso) / 864e5,
  spanOk = (s) =>
    STATS_SPANS.includes(s) ||
    (Array.isArray(s) &&
      s.length === 2 &&
      s[0] <= s[1] &&
      s.every((d) => /^\d{4}-\d\d-\d\d$/.test(d) && dayOf(d) >= 1 && dayOf(d) < 65536));
// The controller's local day: its status clock, the browser's until one arrives.
const statsToday = () =>
  Math.floor(
    (R.deviceLocalSec() || Date.now() / 1e3 - new Date().getTimezoneOffset() * 60) / 86400,
  );
// The chosen span as [since, until] local days, or null for a window of shots.
function statsDays() {
  const s = R.uiState.statsSpan,
    t = statsToday();
  return s == null ? null : Array.isArray(s) ? s.map(dayOf) : [t - s + 1, t];
}
// The days last asked for, which a span up to today leaves at midnight.
let statsDaysAsked = "";
// The header's scope on the wire: the span's days, or the newest shots up to `max`.
function statsScope(max) {
  const days = statsDays();
  statsDaysAsked = String(days);
  return days ? { days } : { window: Math.min(R.uiState.statsWindow, max) };
}
function statsSpanLabel(s) {
  const date = (iso) =>
    R.formatDate(Date.parse(iso), { month: "short", day: "numeric", timeZone: "UTC" });
  return !Array.isArray(s)
    ? s === 1
      ? __WEBUI_TEXT__("runtime.today")
      : R.plural(__WEBUI_TEXT__("stats.n_days"), s)
    : s[0] === s[1]
      ? date(s[0])
      : date(s[0]) + " – " + date(s[1]);
}
// The custom dates: two native date fields, none past the controller's
// today, and a compact apply key beside them, scoped by the menu's Pick dates
// heading; they open on the chosen days or the last week.
function statsRangeForm(apply) {
  const form = document.createElement("form"),
    today = statsToday(),
    [since, until] = statsDays() || [today - 6, today];
  form.className = "statsRange";
  form.innerHTML =
    '<label><span></span><input type="date" required min="1970-01-02"></label>' +
    '<label><span></span><input type="date" required></label>' +
    '<button type="submit"><svg class="g" viewBox="0 0 24 24" aria-hidden="true"><path d="M4.5 12.5l4.7 4.7L19.5 6.9"/></svg></button>';
  const [from, to] = form.querySelectorAll("input"),
    [a, b] = form.querySelectorAll("span"),
    submit = form.querySelector("button"),
    label = __WEBUI_TEXT__("stats.apply_dates"),
    sync = () => {
      to.min = from.value || from.min;
      from.max = to.value || to.max;
    };
  a.textContent = __WEBUI_TEXT__("stats.date_from");
  b.textContent = __WEBUI_TEXT__("stats.date_to");
  submit.title = label;
  submit.setAttribute("aria-label", label);
  to.max = isoDay(today);
  from.value = isoDay(Math.min(since, today));
  to.value = isoDay(Math.min(until, today));
  sync();
  form.oninput = sync;
  form.onsubmit = (e) => {
    e.preventDefault();
    apply([from.value, to.value]);
  };
  return form;
}
// Results always; scales and presets only when the log holds more than one;
// bad shots last, which the list leaves out unless asked.
function shotFilterGroups() {
  const f = statsHeader().facets || {},
    presets = R.homeStatusCache()?.presets || R.presetState,
    facetPresets = f.presets || [],
    dot = (k) =>
      '<svg class="histFilterDot" data-kind="' +
      k +
      '" viewBox="0 0 10 10"><circle cx="5" cy="5" r="3.5"/></svg>';
  return [
    {
      key: "result",
      label: __WEBUI_TEXT__("runtime.filter_result"),
      options: ["fast", "slow", "on_recipe"].map((k) => [k, R.verdictLabel(k), dot(k)]),
    },
    f.scales?.length > 1 && {
      key: "scale",
      label: __WEBUI_TEXT__("runtime.scale"),
      options: f.scales,
    },
    facetPresets.length > 1 && {
      key: "preset",
      label: __WEBUI_TEXT__("runtime.preset"),
      options: facetPresets.map(([id, name]) => [
        id,
        R.presetLabel(presets.items?.find((p) => p.id === id)?.name || name),
      ]),
    },
    {
      key: "bad",
      label: __WEBUI_TEXT__("stats.filter_quality"),
      options: [["1", __WEBUI_TEXT__("stats.show_bad_shots")]],
    },
  ].filter(Boolean);
}
function renderShots() {
  renderShotStats();
  if (!shotsLoaded) return;
  const body = $("shotRows");
  if (!body) return;
  body.replaceChildren();
  const td = (p, l, v, c) => {
    const e = document.createElement("td");
    if (l) e.dataset.label = l;
    if (c) e.className = c;
    e.textContent = v;
    if (c === "shotDur" || c === "shotActual")
      e.innerHTML =
        '<span class="shotVal">' +
        e.innerHTML +
        '</span><svg class="shotMetricIcon" width="1.85rem" height="1.85rem" fill="currentColor" aria-hidden="true"><use href="#shotMetric' +
        (c === "shotDur" ? "Time" : "Yield") +
        '"/></svg>';
    p.appendChild(e);
    return e;
  };
  const list = R.uiState.shotHistory.shots,
    columns = $("shotRows").closest("table").tHead.rows[0].cells.length;
  if (list.length) {
    const labels = [
      __WEBUI_TEXT__("runtime.time"),
      __WEBUI_TEXT__("runtime.dur"),
      __WEBUI_TEXT__("runtime.goal"),
      __WEBUI_TEXT__("runtime.yield"),
      __WEBUI_TEXT__("runtime.err"),
      __WEBUI_TEXT__("runtime.drip"),
      __WEBUI_TEXT__("runtime.avg_flow"),
      __WEBUI_TEXT__("runtime.max_flow"),
      __WEBUI_TEXT__("runtime.target_temp"),
      __WEBUI_TEXT__("runtime.dose"),
      __WEBUI_TEXT__("runtime.ratio"),
      __WEBUI_TEXT__("runtime.1st_drop"),
      __WEBUI_TEXT__("runtime.tare_time"),
      __WEBUI_TEXT__("runtime.ended"),
      __WEBUI_TEXT__("runtime.shot"),
      __WEBUI_TEXT__("runtime.preset"),
      __WEBUI_TEXT__("runtime.scale"),
      __WEBUI_TEXT__("runtime.cut_at"),
      __WEBUI_TEXT__("stats.drip_delay"),
    ];
    // The cards are narrow: their units touch the figure.
    const grams = (v) => R.num(v, 1) + R.UNIT.g,
      secs = (v) => R.num(v, 1) + R.UNIT.s,
      flows = (v) => R.withUnit(R.num(v, 2), R.UNIT.gPerS);
    for (const [i, r] of list.entries()) {
      archiveHeadings(body, list, i, columns, streamArchives.shots, R.uiState.shotSort === "date");
      // Attached first, so the spark draws at its real width now instead of
      // growing inside a ResizeObserver callback (a "loop completed" error).
      const row = body.appendChild(document.createElement("tr"));
      row.dataset.id = r.id;
      if (r._archive) row.dataset.gen = r.archiveGeneration;
      row.dataset.detail = openShots.has(shotKey(row)) ? "full" : detailBase;
      // A scale-loss shot has no weighed yield: only its estimate, no error.
      // A bad shot shows what it stored, never a yield or flow from its curve.
      const bad = r.badReason,
        estimated = r.actualG == null && r.estimatedG != null,
        actual = estimated
          ? null
          : bad
            ? (r.actualG ?? null)
            : shotDisplayActualG(r.actualG, r.wCg),
        planned = r.cutLineG > 0 ? r.cutLineG : r.goalG;
      const errN = bad || actual === null || !planned ? null : ((actual - planned) / planned) * 100;
      const err = errN === null ? "—" : R.percent(R.num(errN, 1));
      // Drip: the settled yield minus the reading at the stop. A bad row
      // reads nothing from its curve: no max flow, drip or cut point.
      const flow = bad ? (r.avgFlowGS ?? null) : shotDisplayFlowGS(r),
        m = R.buildShotSparkModel(r),
        maxFlow = m && !bad ? m.maxFlow : null,
        cut = bad ? {} : shotCut(r, m, actual),
        drip = cut.drip ?? null;
      // Without a machine-reported target the temp cell is skipped outright,
      // so Dose and Ratio slide into its slot.
      const tempC = r.targetTempDeciC > 0 ? r.targetTempDeciC / 10 : null;
      const vals = [
        formatShotTime(r),
        secs(r.durationS),
        grams(r.goalG),
        estimated
          ? R.sub(__WEBUI_TEXT__("runtime.yield_estimated"), [Math.round(r.estimatedG)])
          : actual === null
            ? "—"
            : R.fixed(actual) + R.UNIT.g,
        err,
        drip === null ? "—" : (drip < 0 ? "" : "+") + R.fixed(drip) + R.UNIT.g,
        flow === null ? "—" : flows(flow),
        maxFlow === null
          ? "—"
          : r.wTruncated
            ? R.sub(__WEBUI_TEXT__("runtime.value_recorded"), [flows(maxFlow)])
            : flows(maxFlow),
        tempC === null ? null : R.num(tempC, 1) + __WEBUI_TEXT__("runtime.c"),
        r.doseG > 0 ? grams(r.doseG) : "—",
        r.ratio > 0 ? "1:" + R.fixed(r.ratio) : "—",
        r.firstDropS === null ? "—" : secs(r.firstDropS),
        r.tareS == null ? __WEBUI_TEXT__("runtime.none") : secs(r.tareS),
        R.formatShotEnded(r.stopDetail, r.verdict),
        r.shotType,
        shotPresetName(r),
        r.scaleName || __WEBUI_TEXT__("runtime.none"),
        cut.g == null ? "—" : R.fixed(cut.g) + R.UNIT.g + " · " + secs(cut.s),
        r.dripDelayS == null ? "—" : secs(r.dripDelayS),
      ];
      const cls = [
        "",
        "shotDur",
        "",
        "shotActual",
        errN > 0 ? "shotErrHi" : errN < 0 ? "shotErrLo" : "",
      ];
      if (tempC === null) row.classList.add("noTemp");
      vals.forEach((v, i) => {
        if (v !== null) td(row, labels[i], v, cls[i]);
      });
      R.wrapTimeEl(row.cells[0], r);
      // The end time rides in a neutral pill with the verdict's anatomy.
      const timeEl = row.cells[0].querySelector("time");
      if (timeEl) timeEl.classList.add("heroPill", "time");
      // The corner tag tells cards apart: a good shot's number (a row from
      // before numbering keeps its id), or a bad shot's grey reason, since
      // statistics and learning leave it out.
      const num = document.createElement("span");
      num.className = bad ? "shotNum bad" : "shotNum";
      num.textContent = bad
        ? {
            short: __WEBUI_TEXT__("stats.bad_short"),
            no_yield: __WEBUI_TEXT__("stats.bad_no_yield"),
            low_yield: __WEBUI_TEXT__("stats.bad_low_yield"),
          }[bad] || bad
        : "#" + (r.number ?? r.id);
      num.title = bad
        ? __WEBUI_TEXT__("stats.bad_hint")
        : R.sub(__WEBUI_TEXT__("stats.shot_number"), [r.number ?? r.id]);
      const tag = num.textContent;
      archiveMark(num, r);
      row.cells[0].prepend(num);
      // The verdict, then any channeling, sit beside the time so each card
      // says at a glance how the shot landed.
      const pill = (kind, text) =>
        row.cells[0].insertAdjacentHTML(
          "beforeend",
          '<span class="heroPill" data-kind="' + kind + '">' + R.escHtml(text) + "</span>",
        );
      if (!bad && r.arrivalS > 0 && ["fast", "on_recipe", "slow"].includes(r.verdict))
        pill(r.verdict, R.verdictLabel(r.verdict));
      if (!bad && r.channeling) pill("channeling", __WEBUI_TEXT__("runtime.cut_channeling"));
      const rate = document.createElement("td");
      rate.className = "shotRateCell";
      rate.dataset.label = __WEBUI_TEXT__("runtime.rate");
      const rateHost = document.createElement("div");
      rate.appendChild(rateHost);
      fillStarRate(rateHost, r.rating || 0, !R.controlsMutable, (n, star) =>
        r._archive ? rateArchivedShot(r, n, star) : rateHistoryShot(r.id, n, star),
      );
      row.appendChild(rate);
      const spark = row.appendChild(document.createElement("td"));
      spark.className = "shotSparkCell";
      renderShotSpark(spark, r, m);
      if (spark.hidden) {
        row.classList.add("noSpark");
        spark.remove();
      }
      const del = document.createElement("td");
      del.className = "shotDel";
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "btnGlyph";
      btn.title = __WEBUI_TEXT__("stats.shot_actions");
      btn.setAttribute("aria-label", __WEBUI_TEXT__("stats.shot_actions"));
      btn.setAttribute("aria-haspopup", "true");
      btn.setAttribute("aria-expanded", "false");
      btn.innerHTML = '<span class="g" aria-hidden="true">' + "⋯" + "</span>";
      btn.onclick = () => shotMenu.open(btn, r);
      // The phone sheet's head names the shot: its tag, then what it was.
      btn.dataset.sheetTag = tag;
      if (bad || num.classList.contains("archiveKept")) btn.dataset.sheetTagMuted = 1;
      btn.dataset.sheetHead = [shotPresetName(r), vals[3], vals[1]]
        .filter((v) => v && v !== "—")
        .join(" · ");
      del.appendChild(btn);
      row.appendChild(del);
    }
  }
  R.lockControls(body);
  R.refreshMenuSheet();
  pushedShotShow(list);
  archiveListNote("shotArchiveNote", R.uiState.shotHistory.hasMore);
  R.setEmptyState(
    "shotTableState",
    list.length
      ? null
      : Object.keys(R.uiState.shotFilter).length
        ? __WEBUI_TEXT__("runtime.no_shots_match_filter")
        : __WEBUI_TEXT__("runtime.no_recorded_shots_yet"),
  );
  updateShotLogSentinel();
}
function updateShotLogSentinel() {
  const el = $("shotLogSentinel");
  if (el) {
    const more = R.uiState.shotHistory.hasMore;
    el.hidden = !more;
    el.textContent = more ? "…" : "";
  }
}
// In rating order a new rating moves the row: the archive rows reload in
// place, so the merge stays a prefix of the companion's order.
const rateArchivedShot = (r, n, star) =>
  companionArchive("rate", { id: r.id, generation: r.archiveGeneration, rating: n }).then(
    () => {
      r.rating = n;
      const render = () => (renderShots(), focusShotStar(r, star));
      if (R.uiState.shotSort === "rating") archiveChanged("shots", render);
      render();
    },
    (e) => R.message(R.sub(__WEBUI_TEXT__("records.archive_failed"), [e.message]), "error"),
  );
function deleteOneShot(r) {
  return R.withCommandGate(async () => {
    try {
      await removeRecord(
        "shots",
        r,
        "/api/v1/stats/delete",
        () => {
          R.uiState.shotHistory.shots = R.uiState.shotHistory.shots.filter(
            (s) => s.id !== r.id || s._archive,
          );
          R.resetHeroDeck();
          if (typeof R.uiState.shotHistory.total === "number" && R.uiState.shotHistory.total > 0)
            R.uiState.shotHistory.total--;
          R.uiState.shotHistory.hasMore =
            R.uiState.shotHistory.shots.length < R.uiState.shotHistory.total;
        },
        renderShots,
      );
      R.message(__WEBUI_TEXT__("runtime.shot_deleted"), "ok");
    } catch (e) {
      R.message(R.formatCommandError(__WEBUI_TEXT__("runtime.could_not_delete_shot"), e), "error");
    }
  });
}
async function postShotRating(p, undo) {
  return R.withCommandGate(async () => {
    try {
      await R.api("/api/v1/stats/rate", { method: "POST", body: R.body(p) });
      R.noteReachOk();
      return true;
    } catch (e) {
      if (undo) undo();
      R.message(
        R.formatCommandError(__WEBUI_TEXT__("runtime.could_not_save_shot_rating"), e),
        "error",
      );
      return false;
    }
  });
}
// The rebuilt row replaces the clicked star: keyboard focus moves to its twin.
// An archive row may repeat a controller row's number, so its generation names it.
function focusShotStar(r, star) {
  const row = r._archive ? `[data-gen="${r.archiveGeneration}"]` : ":not([data-gen])";
  $("shotRows")
    ?.querySelector(`tr[data-id="${r.id}"]${row} .starRate`)
    ?.children[star - 1]?.focus();
}
function rateHistoryShot(id, n, star) {
  const s = R.uiState.shotHistory.shots.find((x) => x.id === id && !x._archive),
    p = s && s.rating;
  if (s) s.rating = n;
  renderShots();
  focusShotStar({ id }, star);
  return postShotRating({ id, rating: n }, () => {
    if (s) s.rating = p;
    renderShots();
  }).then((ok) => ok && R.uiState.shotSort === "rating" && refreshShots());
}
function syncShotSortButtons() {
  const d = $("sortDateButton"),
    r = $("sortRatingButton"),
    desc = R.uiState.shotSortDir === "desc",
    arrow = desc ? "↓" : "↑",
    // Each label names the order pressing that button will produce: the active
    // criterion flips the direction, the other one switches keeping it.
    sync = (b, on, name, after) => {
      b.setAttribute("aria-pressed", on);
      b.textContent = on ? name + " " + arrow : name;
      if (!on) {
        b.removeAttribute("aria-label");
        b.removeAttribute("title");
      } else {
        b.setAttribute("aria-label", after);
        b.title = after;
      }
    };
  if (d)
    sync(
      d,
      R.uiState.shotSort === "date",
      __WEBUI_TEXT__("stats.date"),
      desc ? __WEBUI_TEXT__("runtime.oldest_first") : __WEBUI_TEXT__("runtime.newest_first"),
    );
  if (r)
    sync(
      r,
      R.uiState.shotSort === "rating",
      __WEBUI_TEXT__("stats.rating"),
      desc ? __WEBUI_TEXT__("runtime.lowest_rating") : __WEBUI_TEXT__("runtime.highest_rating"),
    );
}
function setShotSort(field) {
  if (field !== "date" && field !== "rating") return;
  if (R.uiState.shotSort === field)
    R.uiState.shotSortDir = R.uiState.shotSortDir === "desc" ? "asc" : "desc";
  else R.uiState.shotSort = field;
  syncShotSortButtons();
  statsSendSubscribe();
}
// The shot a tapped notification names (sw.js), read once from the address, so
// a reload does not jump again. The tap loads the page anew, so no filter or sort
// is on; it asks for more pages, up to a limit, only while the card is missing.
const PUSHED_SHOT_PAGES = 5,
  PUSHED_SHOT_WAIT_MS = 2e4;
let pushedShot = null;
function pushedShotRead() {
  const query = new URLSearchParams(location.search),
    id = +query.get("shot");
  if (!(id > 0)) return;
  pushedShot = { id, boot: +query.get("boot"), end: +query.get("end"), left: PUSHED_SHOT_PAGES };
  history.replaceState({}, "", location.pathname);
  setTimeout(pushedShotMissing, PUSHED_SHOT_WAIT_MS);
}
function pushedShotMissing() {
  if (!pushedShot) return;
  pushedShot = null;
  $("shotPushedNote").hidden = false;
}
function pushedShotShow(list) {
  if (!pushedShot) return;
  const { id, boot, end } = pushedShot;
  if (!list.some((r) => r.id === id && r.bootId === boot && r.endedAtMs === end)) {
    if (!R.uiState.shotHistory.hasMore || pushedShot.left-- <= 0) return pushedShotMissing();
    return void loadMoreShots();
  }
  pushedShot = null;
  const row = [...$("shotRows").rows].find((r) => +r.dataset.id === id);
  if (!row) return;
  row.classList.add("shotPushed");
  row.scrollIntoView({
    block: "center",
    behavior: matchMedia("(prefers-reduced-motion: reduce)").matches ? "auto" : "smooth",
  });
}
const loadMoreShots = () => {
  if (
    R.uiState.shotHistory.hasMore &&
    shotStatsViewActive() &&
    !R.uiState.statsFetchMark &&
    !statsExportInFlight
  ) {
    R.uiState.statsFetchMark = {
      request: ++R.uiState.statsNextRequest,
      offset: R.uiState.shotHistory.shots.length,
    };
    R.sendUiOperation({
      op: "stats",
      on: true,
      fetch: true,
      request: R.uiState.statsFetchMark.request,
      offset: R.uiState.statsFetchMark.offset,
      limit: SHOTS_PAGE_SIZE,
      sort: R.uiState.shotSort,
      dir: R.uiState.shotSortDir,
    });
  }
};
async function exportShotsCsv() {
  return runExport(async (job) => {
    const list = await exportRows(job, {});
    const maxW = list.reduce((m, r) => Math.max(m, r.wCg?.length || 0), 0);
    const rows = [
      [
        ...(
          "id boot_id local_time has_wall_time ended_at_unix tz_off duration_s goal_g " +
          "yield_g error_g error_pct offset_g avg_flow_g_s first_drop_s tare_s fast_side " +
          "cut_raised slow_side cut_lowered stop verdict channeling scale_loss_source " +
          "cut_line_g arrival_s fast_before_s slow_after_s fast_margin_g slow_margin_g " +
          "delay_s wall_s fast_ramp_s slow_ramp_s fast_curve slow_curve fast_curve_hardness " +
          "slow_curve_hardness shot_type cut_type yield_source rating ended_at_ms " +
          "bbw_algorithm bbw_algorithm_version bbw_alpha bbw_learning_applied preset_id " +
          "scale_name max_flow_g_s target_temp_c dose_g ratio curve_truncated curve_break_before curve_held cut_s cut_weight_g " +
          "drip_g drip_delay_s"
        ).split(" "),
        ...Array.from({ length: maxW }, (_, i) => [
          "sample_" + (i + 1) + "_time_s",
          "sample_" + (i + 1) + "_weight_g",
          "sample_" + (i + 1) + "_flow_g_s",
        ]).flat(),
      ],
    ];
    for (const r of list) {
      // One curve model per shot feeds the flow column, the cut and the maximum.
      const w = Array.isArray(r.wCg) ? r.wCg : [],
        m = R.buildShotSparkModel(r),
        f = shotFlowCurveGS(r, m),
        actual = shotDisplayActualG(r.actualG, r.wCg),
        cut = shotCut(r, m, actual);
      const errorG = actual === null || r.goalG == null ? null : actual - r.goalG;
      const errorPct = errorG === null || !r.goalG ? null : (errorG / r.goalG) * 100;
      rows.push([
        r.id,
        r.bootId,
        formatShotTimeCsv(r),
        r.hasWallTime ? "1" : "0",
        r.endedAtUnixSec || "",
        r.hasWallTime ? (r.timezoneOffsetMinutesAtCommit ?? "") : "",
        r.durationS,
        r.goalG.toFixed(1),
        actual ?? "",
        errorG ?? "",
        errorPct ?? "",
        r.offsetG,
        shotDisplayFlowGS(r) ?? "",
        r.firstDropS ?? "",
        r.tareS ?? "",
        ...(
          "extractionGuardEnabled extractionExtended slowExtractionGuardEnabled slowExtractionExtended " +
          "stopDetail verdict channeling scaleLossSource cutLineG arrivalS fastBeforeS slowAfterS " +
          "fastMarginG slowMarginG delayS wallS fastRampS slowRampS fastCurve slowCurve " +
          "fastCurveHardness slowCurveHardness"
        )
          .split(" ")
          .map((k) => (typeof r[k] == "boolean" ? +r[k] : (r[k] ?? ""))),
        r.shotType,
        r.cutType,
        r.actualWeightSource ?? "",
        r.rating ?? 0,
        r.endedAtMs,
        r.bbwAlgorithm ?? "",
        r.bbwAlgorithmVersion ?? "",
        r.bbwAlpha == null ? "" : Number(r.bbwAlpha).toFixed(2),
        r.bbwLearningApplied == null ? "" : r.bbwLearningApplied ? "1" : "0",
        r.presetId || "",
        r.scaleName || "",
        shotMaxFlowGS(r, m) ?? "",
        r.targetTempDeciC > 0 ? (r.targetTempDeciC / 10).toFixed(1) : "-1",
        r.doseG > 0 ? r.doseG.toFixed(1) : "",
        r.ratio > 0 ? R.roundTo(r.ratio, 2).toFixed(2) : "",
        r.wTruncated ? "1" : "0",
        (r.wBreakBefore || []).join(";"),
        (r.wHeld || []).join(";"),
        cut.s ?? "",
        cut.g ?? "",
        cut.drip?.toFixed(2) ?? "",
        r.dripDelayS ?? "",
        ...Array.from({ length: maxW }, (_, i) =>
          i < w.length
            ? [
                r.wAtMs?.[i] == null ? "" : r.wAtMs[i] / 1000,
                w[i] / 100,
                f[i] == null ? "" : f[i].toFixed(2),
              ]
            : ["", "", ""],
        ).flat(),
      ]);
    }
    downloadCsv("shot-history.csv", rows);
  });
}
// The toolbar export running, if any: { stopped, progress, cancel(text) }.
// While it runs the Export menu offers Cancel; a shot starting cancels it,
// since the firmware exports nothing during a shot.
let exportJob = null;
async function runExport(work) {
  if (exportJob || statsExportInFlight) return;
  const job = (exportJob = {
    stopped: null,
    progress: "",
    cancel(text) {
      this.stopped ??= text;
      if (R.uiState.statsExportResolve) statsSendSubscribe(); // Drops the firmware's page.
    },
  });
  const watch = setInterval(
    () => R.shotRunning() && job.cancel(__WEBUI_TEXT__("stats.export_stopped_shot")),
    500,
  );
  try {
    await work(job);
  } catch (e) {
    R.message(
      job.stopped ||
        R.formatCommandError(__WEBUI_TEXT__("runtime.could_not_export_shot_history"), e),
      job.stopped ? "" : "error",
    );
  } finally {
    clearInterval(watch);
    exportJob = null;
  }
}
// Every stored shot newest first, whatever the list filter: the good ones,
// or with { bad: true } the bad ones too.
async function exportRows(job, filter) {
  const list = await statsFrameWindow(0, SHOTS_EXPORT_LIMIT, "date", "desc", 180e3, filter);
  if (job.stopped || !list)
    throw new Error(job.stopped || __WEBUI_TEXT__("runtime.invalid_status"));
  return list;
}
// The file as parts, never one string: plain JSON, or gzip streamed through
// CompressionStream so only the compressed bytes accumulate.
function exportSink(gzip) {
  const parts = [];
  if (!gzip)
    return {
      write: (text) => parts.push(text),
      done: () => new Blob(parts, { type: "application/json" }),
      abort() {},
    };
  const zip = new CompressionStream("gzip"),
    writer = zip.writable.getWriter(),
    encoder = new TextEncoder(),
    out = new Response(zip.readable).blob();
  out.catch(() => {});
  return {
    write: (text) => writer.write(encoder.encode(text)),
    done: async () => (await writer.close(), new Blob([await out], { type: "application/gzip" })),
    abort: () => writer.abort().catch(() => {}),
  };
}
// Every shot, bad ones included, each with its decoded trace, then the newest
// traces without a shot that Shot storage lists; fetched one at a time (the
// Web UI talks to the controller one request at a time), as .json.gz where
// the browser can compress.
function exportShotsJson() {
  return runExport(async (job) => {
    const list = await exportRows(job, { bad: true }),
      gzip = typeof CompressionStream === "function",
      vocab = await shotTraceVocabulary().catch(() => null),
      sink = exportSink(gzip);
    try {
      await sink.write(JSON.stringify(shotsJson([])).slice(0, -2));
      for (const [i, r] of list.entries()) {
        if (job.stopped) throw new Error(job.stopped);
        const trace = await shotTraceForFile(r, vocab);
        await sink.write((i ? "," : "") + JSON.stringify(shotJson(r, trace)));
        job.progress = R.sub(__WEBUI_TEXT__("stats.export_progress"), [i + 1, list.length]);
        R.message(job.progress);
      }
      const orphans = await orphanTracesJson(job, vocab);
      await sink.write(orphans ? `],"orphanTraces":${JSON.stringify(orphans)}}` : "]}");
      // Local time as YYYYMMDD-HHMM ("sv" formats dates ISO-like).
      const stamp = new Date().toLocaleString("sv").slice(0, 16).replace(/\D/g, "");
      R.saveFile(
        await sink.done(),
        `openbrewbyweight-shots-diagnostics-${stamp.slice(0, 8)}-${stamp.slice(8)}.json` +
          `${gzip ? ".gz" : ""}`,
      );
      R.message(__WEBUI_TEXT__("stats.export_done"), "ok");
    } catch (e) {
      sink.abort();
      if (e.code === "SHOT_TRACE_BUSY") job.stopped ??= __WEBUI_TEXT__("stats.export_stopped_shot");
      throw e;
    }
  });
}
function downloadJson(name, value) {
  R.saveFile(new Blob([JSON.stringify(value)], { type: "application/json" }), name);
}
// A shot's decoded trace for a file: null when it has none, false when it
// could not be read now (the file goes on and says so); only a shot
// starting stops the file.
async function shotTraceForFile(r, vocab) {
  try {
    const data = await shotTrace(r);
    return data && decodeShotTrace(data, vocab);
  } catch (e) {
    if (e.code === "SHOT_TRACE_BUSY" && R.shotRunning()) throw e;
    return false;
  }
}
// The traces without a shot Shot storage lists (newest first, at most 16),
// or null when it cannot be read.
async function orphanTracesJson(job, vocab) {
  const storage = await R.api("/api/v1/diagnostic/shot-storage", { timeoutMs: 15e3 }).catch(
    () => null,
  );
  if (!storage) return null;
  const out = [];
  for (const { boot, end } of storage.orphanTraces) {
    const trace = await shotTraceForFile({ id: 0, bootId: boot, endedAtMs: end }, vocab);
    if (job.stopped) throw new Error(job.stopped);
    out.push({
      bootId: boot,
      endedAtMs: end,
      interrupted: !end,
      ...(trace ? { trace } : { traceUnavailable: true }),
    });
  }
  return out;
}
// One shot with its trace when it has one.
async function downloadShotJson(r) {
  try {
    const vocab = await shotTraceVocabulary().catch(() => null);
    downloadJson(
      `openbrewbyweight-shot-${r.id}.json`,
      shotsJson([r], [await shotTraceForFile(r, vocab)]),
    );
  } catch (e) {
    R.message(
      R.formatCommandError(__WEBUI_TEXT__("runtime.could_not_export_shot_history"), e),
      "error",
    );
  }
}
// ISO 8601 in the shot's own offset (minutes east of UTC).
function isoAt(unix, offset) {
  const a = Math.abs(offset);
  return (
    new Date((unix + offset * 60) * 1e3).toISOString().slice(0, 19) +
    (offset < 0 ? "-" : "+") +
    R.pad2((a / 60) | 0) +
    ":" +
    R.pad2(a % 60)
  );
}
function shotWallTimes(r) {
  if (!(r.hasWallTime && r.endedAtUnixSec > 0)) return null;
  const offset =
    typeof r.timezoneOffsetMinutesAtCommit === "number"
      ? r.timezoneOffsetMinutesAtCommit
      : Math.round((r.endedAtLocalSec - r.endedAtUnixSec) / 60);
  return [isoAt(r.endedAtUnixSec - r.durationS, offset), isoAt(r.endedAtUnixSec, offset), offset];
}
// Shot export v1 (docs/schemas/openbrewbyweight-shot-export-v1.schema.json):
// what the firmware stored, then under `derived` what this page computes, and
// with diagnostics each shot's decoded `trace`.
function shotsJson(rows, traces = []) {
  return {
    $schema:
      "https://raw.githubusercontent.com/Cheerpipe/Open-Brew-by-Weight/main/docs/schemas/openbrewbyweight-shot-export-v1.schema.json",
    format: "openbrewbyweight.shots",
    version: 1,
    exportedAt: new Date().toISOString(),
    source: {
      app: "openbrewbyweight",
      firmwareVersion: R.firmwareVersion || null,
      host: location.hostname || null,
    },
    shots: rows.map((r, i) => shotJson(r, traces[i])),
  };
}
function shotJson(r, trace) {
  const w = Array.isArray(r.wCg) ? r.wCg : [],
    m = R.buildShotSparkModel(r),
    flow = shotFlowCurveGS(r, m),
    estimated = r.actualG == null && r.estimatedG != null,
    actual = estimated ? null : shotDisplayActualG(r.actualG, r.wCg),
    cut = shotCut(r, m, actual),
    planned = r.cutLineG > 0 ? r.cutLineG : r.goalG,
    time = shotWallTimes(r),
    n = (v) => (typeof v === "number" && Number.isFinite(v) ? Math.round(v * 100) / 100 : null),
    pos = (v) => (v > 0 ? v : null),
    event = (s, cg) => (s == null || cg == null ? null : { atS: s, weightG: cg / 100 }),
    guard = (enabled, marginG, extended) => ({ enabled: !!enabled, marginG, extended: !!extended }),
    // DripLearnNote ids by number (firmware OpenBrewByWeightBbwTypes.h).
    dripNotes = (
      "trained,manual_brew,timer_only,weight_disturbed,channeling,no_flow_rate,not_weight_cut," +
      "no_final_weight,final_too_low,not_fresh,out_of_range,preset_gone,other_algorithm," +
      "restarted,impossible,outlier,target_only,cut_short,level_shift,touch_stop,overload," +
      "weight_jump,cup_lifted,scale_lost"
    ).split(","),
    // The v1 export keeps the legacy hardness names; the Stats row carries
    // the wire percent (whole levels only: a stored shot keeps its nearest
    // curve).
    hardness = (v) =>
      ["soft", "medium", "hard"][Math.min(2, Math.max(0, Math.round((+v || 0) / 50)))];
  return {
    id: r.id,
    number: r.number ?? null,
    bootId: r.bootId,
    time: {
      startedAt: time?.[0] ?? null,
      endedAt: time?.[1] ?? null,
      utcOffsetMinutes: time?.[2] ?? null,
      endedAtUptimeMs: r.endedAtMs,
    },
    type: r.shotType,
    rating: r.rating || null,
    preset: { id: r.presetId, name: r.presetName || null },
    scale: r.scaleName ? { name: r.scaleName } : null,
    recipe: {
      targetYieldG: r.goalG,
      doseG: pos(r.doseG),
      targetTemperatureC: r.targetTempDeciC > 0 ? r.targetTempDeciC / 10 : null,
    },
    outcome: {
      durationS: r.durationS,
      yieldG: r.actualG ?? null,
      yieldSource: r.actualWeightSource ?? null,
      estimatedYieldG: r.estimatedG ?? null,
      ratio: pos(r.ratio),
      averageFlowGS: r.avgFlowGS ?? null,
      firstDropS: r.firstDropS ?? null,
      tareS: r.tareS ?? null,
      arrivalS: r.arrivalS ?? null,
      verdict: r.verdict ?? null,
      channeling: !!r.channeling,
      badReason: r.badReason ?? null,
    },
    stop: {
      cut: r.cutType,
      reason: r.stopDetail,
      cutLineG: r.cutLineG ?? null,
      scaleLossSource: r.scaleLossSource ?? null,
      blind: !!r.blind,
    },
    control: {
      brewByWeight: {
        algorithm: r.bbwAlgorithm === "unknown" ? null : r.bbwAlgorithm || null,
        algorithmVersion: r.bbwAlgorithmVersion ?? null,
        alpha: r.bbwAlpha ?? null,
        learningApplied: r.bbwLearningApplied ?? null,
        // 0 also stands for an earlier record: "trained" only when learning applied.
        learningNote:
          r.dripNote > 0 || r.bbwLearningApplied ? (dripNotes[r.dripNote] ?? null) : null,
        offsetG: r.offsetG,
      },
      window: { fastBeforeS: r.fastBeforeS, slowAfterS: r.slowAfterS },
      fastGuard: guard(r.extractionGuardEnabled, r.fastMarginG, r.extractionExtended),
      slowGuard: guard(r.slowExtractionGuardEnabled, r.slowMarginG, r.slowExtractionExtended),
      cutDelayS: r.delayS,
      fastRampS: r.fastRampS,
      slowRampS: r.slowRampS,
      fastCurve: r.fastCurve,
      slowCurve: r.slowCurve,
      fastCurveHardness: hardness(r.fastCurveHardness),
      slowCurveHardness: hardness(r.slowCurveHardness),
      maxTimeS: r.wallS,
      dripDelayS: r.dripDelayS ?? null,
    },
    curve: {
      truncated: !!r.wTruncated,
      timeS: w.map((_, i) => r.wAtMs[i] / 1000),
      weightG: w.map((cg) => cg / 100),
      heldIndices: r.wHeld || [],
      gapBeforeIndices: r.wBreakBefore || [],
      events: {
        firstDrop: event(r.dropS, r.dropCg),
        extended: event(r.extendedS, r.extCg),
        scaleLoss: event(r.atmS, r.atmCg),
        scaleLossClearedS: r.atmClearedS ?? null,
        end: event(r.endS, r.endCg),
      },
    },
    derived: {
      flowGS: w.map((_, i) => n(flow[i])),
      maxFlowGS: n(shotMaxFlowGS(r, m)),
      errorVsTargetG: actual === null || !r.goalG ? null : n(actual - r.goalG),
      errorVsTargetPct:
        actual === null || !r.goalG ? null : n(((actual - r.goalG) / r.goalG) * 100),
      errorVsPlannedStopPct:
        actual === null || !planned ? null : n(((actual - planned) / planned) * 100),
      cut: cut.s == null ? null : { atS: cut.s, weightG: cut.g },
      dripG: n(cut.drip),
    },
    ...(trace && { trace }),
    ...(trace === false && { traceUnavailable: true }),
  };
}
// The curve's samples as the scale weighed coffee: held readings (a hand on
// the cup) left out, as [ms, cg] pairs.
function coffeeSamples(r) {
  const held = new Set(r.wHeld);
  return (r.wCg || []).flatMap((cg, i) => (held.has(i) ? [] : [[r.wAtMs[i], cg, i]]));
}
// One shot in the Gaggiuino format Visualizer.coffee imports. The controller
// weighs only, so pressure, pump flow and water temperature are left out.
function shotGaggiuino(r) {
  const flow = shotFlowCurveGS(r),
    tempC = r.targetTempDeciC > 0 ? r.targetTempDeciC / 10 : undefined,
    start = shotWallTimes(r) && Math.round(r.endedAtUnixSec - r.durationS);
  return {
    id: r.id,
    timestamp: start || 0,
    duration: Math.round(r.durationS * 10),
    datapoints: coffeeSamples(r).map(([ms, cg, i]) => ({
      timeInShot: ms,
      shotWeight: Math.round(cg / 10) / 10,
      weightFlow: Math.round((flow[i] ?? 0) * 10) / 10,
      targetTemperature: tempC,
    })),
    profile: {
      id: r.presetId,
      name: r.presetName || "",
      phases: [],
      globalStopConditions: { weight: r.goalG },
      waterTemperature: tempC,
      recipe: {},
    },
  };
}
// What leaves the page for another app is English, whatever the page's language.
const ENDED_NOTE = {
  fast: "Fast",
  slow: "Slow",
  on_recipe: "On recipe",
  manual: "Manual",
  scale_lost: "Scale-loss backup",
  cup_removed: "Cup removed",
  web_stop: "Stopped in Web UI",
  web_heartbeat: "Web UI disconnected",
  hard_limit: "Auto-stop at 60 s",
  max_time: "Max time",
  relay_safety: "Safety stop",
  weight_anomaly: "Unusual weight",
  sustained_weight: "Scale touched",
  stop_unconfirmed: "Stop not confirmed",
};
// One shot in the Decent JSON shape Visualizer.coffee imports by default: the
// weighed curve, a stage change at the first drop and at the cut, the recipe,
// and as Markdown notes what Visualizer has no field for.
function shotVisualizer(r) {
  const m = R.buildShotSparkModel(r),
    flow = shotFlowCurveGS(r, m),
    s = coffeeSamples(r),
    estimated = r.actualG == null && r.estimatedG != null,
    actual = estimated ? null : shotDisplayActualG(r.actualG, r.wCg),
    cut = shotCut(r, m, actual),
    tempC = r.targetTempDeciC > 0 ? r.targetTempDeciC / 10 : undefined,
    g = (v, sign) => (sign && v >= 0 ? "+" : "") + R.roundTo(v).toFixed(1) + " g",
    error = actual !== null && r.goalG ? actual - r.goalG : null,
    notes = [
      R.sub("Ended: {0}", [ENDED_NOTE[R.shotEndedKind(r.stopDetail, r.verdict)] || "—"]),
      R.sub("Shot: {0} \u00b7 {1} cut", [r.shotType, r.cutType]),
      r.channeling && "Channeling detected",
      error !== null &&
        R.sub("Yield vs target: {0} ({1} %)", [
          g(error, 1),
          (error >= 0 ? "+" : "") + ((error / r.goalG) * 100).toFixed(1),
        ]),
      estimated && R.sub("Yield estimated: {0}", [g(r.estimatedG)]),
      r.scaleLossSource && R.sub("Scale lost, stop by {0}", [r.scaleLossSource]),
      r.firstDropS != null && R.sub("First drop: {0} s", [r.firstDropS.toFixed(1)]),
      cut.s != null && R.sub("Cut at {0} \u00b7 {1} s", [g(cut.g), cut.s.toFixed(1)]),
      cut.drip != null && R.sub("Drip: {0}", [g(cut.drip, 1)]),
      r.scaleName && R.sub("Scale: {0}", [r.scaleName]),
      r.bbwAlgorithm &&
        r.bbwAlgorithm !== "unknown" &&
        R.sub("Brew by weight: {0} v{1}, offset {2}", [
          r.bbwAlgorithm,
          r.bbwAlgorithmVersion,
          g(r.offsetG),
        ]),
      (r.extractionExtended || r.slowExtractionExtended) &&
        (r.slowExtractionExtended
          ? "Shortened by the slow-shot guard"
          : "Extended by the fast-shot guard"),
      r.wTruncated && "Curve truncated",
      R.sub("Exported from Open Brew by Weight {0}", [R.firmwareVersion || ""]).trim(),
    ];
  return {
    version: 2,
    timestamp:
      (shotWallTimes(r) && Math.round(r.endedAtUnixSec - r.durationS)) ||
      Math.round(Date.now() / 1e3),
    elapsed: s.map(([ms]) => ms / 1e3),
    totals: { weight: s.map(([, cg]) => cg / 100) },
    flow: { by_weight: s.map(([, , i]) => Math.round((flow[i] ?? 0) * 100) / 100) },
    temperature: tempC && { goal: s.map(() => tempC) },
    // Visualizer draws a stage line wherever this value changes.
    state_change: s.map(([ms]) =>
      ms < r.firstDropS * 1e3 ? 1 : r.endS != null && ms > r.endS * 1e3 ? 3 : 2,
    ),
    profile: { title: r.presetName || undefined },
    app: {
      app_name: "openbrewbyweight",
      app_version: R.firmwareVersion || undefined,
      data: {
        settings: {
          profile_title: r.presetName || undefined,
          drink_weight: actual ?? r.estimatedG ?? undefined,
          bean_weight: r.doseG > 0 ? r.doseG : undefined,
          final_desired_shot_weight: r.goalG,
          espresso_temperature: tempC,
          espresso_enjoyment: r.rating > 0 ? r.rating * 20 : undefined,
          espresso_notes: notes
            .filter(Boolean)
            .map((l) => "- " + l)
            .join("\n"),
        },
      },
    },
  };
}
// Beanconqueror's brew handoff: the envelope gzipped, then unpadded base64url
// split into 400-character shareBrew<n> parameters behind its total length.
// Its importer stores `flow` as weight only and draws no flow from it, so the
// weight flow travels as a measured metric, its own trace in the brew graph.
async function shotBeanconquerorLink(r) {
  const s = coffeeSamples(r).map(([ms, cg, i]) => [ms, Math.round(cg / 10), i]),
    flow = shotFlowCurveGS(r),
    delta = (k) => s.map((q, i) => q[k] - (i ? s[i - 1][k] : 0)),
    actual = r.actualG ?? r.estimatedG ?? 0,
    envelope = {
      v: 1,
      app: { name: "Open Brew by Weight", version: R.firmwareVersion || undefined },
      brew: {
        date: shotWallTimes(r)?.[0] ?? new Date().toISOString(),
        doseIn: r.doseG > 0 ? { value: r.doseG, unit: "g" } : undefined,
        waterIn: { value: 0, unit: "ml" },
        beverageOut: { value: actual, unit: "g" },
        brewTime: r.durationS,
        temperature: r.targetTempDeciC > 0 ? r.targetTempDeciC / 10 : undefined,
        ratio: r.ratio > 0 ? r.ratio : undefined,
        preparationMethod: "Espresso",
        preparationType: "PORTAFILTER",
        firstDripTime: r.firstDropS ?? undefined,
        rating: r.rating || undefined,
        note: [r.presetName, r.scaleName].filter(Boolean).join(" · "),
      },
      flow: s.length
        ? {
            fidelity: "full",
            t: delta(0),
            weight: delta(1),
            waterDispensed: s.map(() => 0),
          }
        : undefined,
      metrics: s.length
        ? [
            {
              key: "weightFlow",
              name: "Flow",
              unit: "g/s",
              kind: "measured",
              t: s.map(([ms]) => ms),
              v: s.map(([, , i]) => Math.round((flow[i] ?? 0) * 100) / 100),
            },
          ]
        : undefined,
      imported: {
        source: "openbrewbyweight",
        sourceName: "Open Brew by Weight",
        device: location.hostname || undefined,
        schema: 1,
      },
    };
  const gz = new Uint8Array(
    await new Response(
      new Blob([JSON.stringify(envelope)]).stream().pipeThrough(new CompressionStream("gzip")),
    ).arrayBuffer(),
  );
  let bin = "";
  for (const b of gz) bin += String.fromCharCode(b);
  const data = btoa(bin).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
  return (
    "beanconqueror://ADD_BREW?len=" +
    data.length +
    data
      .match(/.{1,400}/g)
      .map((part, i) => `&shareBrew${i}=${part}`)
      .join("")
  );
}
async function openInBeanconqueror(r) {
  try {
    if (typeof CompressionStream !== "function")
      throw new Error(__WEBUI_TEXT__("stats.beanconqueror_unsupported"));
    location.assign(await shotBeanconquerorLink(r));
  } catch (e) {
    R.message(
      R.formatCommandError(__WEBUI_TEXT__("stats.could_not_open_beanconqueror"), e),
      "error",
    );
  }
}
// Shot traces (docs/SHOT_TRACE.md): one immutable binary record per shot,
// fetched on demand and decoded here for the trace view and the diagnostics
// export alike. Names come from the firmware's vocabulary, fetched once per
// firmware; a trace of another vocabulary version gets generic names.
const TRACE_KINDS = [
  "STOP_REQUESTED",
  "STOP_BLOCKED",
  "MACHINE_RUNNING",
  "SLOW_WINDOW_END",
  "OVER_LINE",
  "FINAL_WEIGHT",
  "TRACE_DISCARDED",
];
const TRACE_SNAPSHOT_FLAGS = [
  "autoTare",
  "autoRetare",
  "idleTare",
  "accessoryRetare",
  "touchAvoidance",
  "requireCup",
  "stopIfRemoved",
  "cupProtection",
  "cupPresent",
  "cupTared",
  "emptyPanQualified",
  "idleTareEligible",
  "scaleSupportsTare",
  "laMarzoccoConnected",
];
const TRACE_COUNTERS = [
  "readingsReceived",
  "readingsAccepted",
  "readingsHeld",
  "rejectedInvalid",
  "rejectedRange",
  "rejectedSlew",
  "rejectedRecovery",
  "rejectedPreCycle",
  "rejectedOther",
  "readingGapMinMs",
  "readingGapMeanMs",
  "readingGapMaxMs",
  "packetGaps",
  "staleFrames",
  "undecodableFrames",
  "confirmationResets",
  "loopGapMaxMs",
  "laMarzoccoRxBytes",
  "uiStreamDeferrals",
  "verboseDropped",
  "decisionsDropped",
];
// The names change only with the firmware: asked once per firmware identity.
let traceVocab = null;
// Offline, the vocabulary and the traces come from the copy (records.js).
const shotTrace = (r) => (R.offlineView ? copyTrace(r) : R.fetchShotTrace(r));
function shotTraceVocabulary() {
  if (R.offlineView) return copyVocabulary();
  traceVocab ||= R.api(
    "/api/v1/diagnostic/shot-trace/vocabulary?fw=" + encodeURIComponent(R.SHELL_FW_VERSION),
  ).then(copyVocabulary);
  return traceVocab.catch((e) => {
    traceVocab = null;
    throw e;
  });
}
// The record as the export's `trace`: header, start snapshot, end counters,
// pre-shot entries and events in record order, continuations merged into
// `ext` ([head bits 0-15, a, b]). Section sizes come from the header.
function decodeShotTrace(buffer, vocab) {
  const v = new DataView(buffer),
    bytes = new Uint8Array(buffer),
    u16 = (o) => v.getUint16(o, true),
    u32 = (o) => v.getUint32(o, true),
    text = (o, n) => {
      const b = bytes.subarray(o, o + n),
        end = b.indexOf(0);
      return new TextDecoder().decode(end < 0 ? b : b.subarray(0, end));
    };
  if (
    buffer.byteLength < 88 ||
    u32(0) !== 0x43525453 ||
    u16(4) !== 1 ||
    u32(8) !== buffer.byteLength ||
    u16(78) > u16(84)
  )
    throw new Error(__WEBUI_TEXT__("stats.trace_unreadable"));
  const names = vocab?.version === u16(6) ? vocab : {},
    snap = 88,
    counters = snap + u16(80),
    pre = counters + u16(82),
    first = pre + u16(84) * 16,
    flags = bytes[76],
    snapFlags = u16(snap + 48),
    // 0 in a record from before the lead and the touch backup were captured.
    leadMs = (u16(80) >= 116 && u16(snap + 114)) || null,
    cg = (o) => (v.getInt32(o, true) === -2147483648 ? null : v.getInt32(o, true) / 100),
    kind = (head, a, b) => {
      const code = head >>> 24,
        type = head & 0x800000 ? "debug" : code >= 0xe0 ? "trace" : "profile",
        name =
          type === "debug"
            ? names.debug?.[code]
            : type === "trace"
              ? TRACE_KINDS[code - 0xe0]
              : names.profile?.[code];
      return {
        type,
        code,
        name: name || `${type}_${code}`,
        a,
        b,
        ...(type === "profile" &&
          name === "STATE_CHANGED" && {
            signal: names.signals?.[b & 0x7fff] || `signal_${b & 0x7fff}`,
            initial: !!(b & 0x8000),
          }),
      };
    };
  if (first + u16(72) * 8 !== buffer.byteLength || u16(80) < 108 || u16(82) < 84)
    throw new Error(__WEBUI_TEXT__("stats.trace_unreadable"));
  const events = [];
  for (let o = first; o < buffer.byteLength; o += 8) {
    const head = u32(o),
      a = v.getInt16(o + 4, true),
      b = u16(o + 6);
    if (!(head & 0x800000) && head >>> 24 === 0xff) {
      if (events.length) events.at(-1).ext = [head & 0xffff, a, b];
    } else events.push({ atMs: head & 0x7fffff, ...kind(head, a, b) });
  }
  const preShot = [];
  for (let i = 0, o = pre; i < u16(78); i++, o += 16)
    preShot.push({
      beforeMs: u32(o) & 0x7fffff,
      ...kind(u32(o), v.getInt16(o + 4, true), u16(o + 6)),
      arg1: ((u16(o + 12) << 16) | u16(o + 6)) >>> 0,
      arg2: u32(o + 8),
      repeats: u16(o + 14),
    });
  const counted = Object.fromEntries(
    TRACE_COUNTERS.map((k, i) => [
      k,
      u32(counters + i * 4) === 0xffffffff ? null : u32(counters + i * 4),
    ]),
  );
  return {
    formatVersion: 1,
    vocabularyVersion: u16(6),
    firmware: text(40, 24),
    shotId: u32(16),
    bootId: u32(20),
    anchorMs: u32(24),
    endedAtMs: u32(28),
    endReasonCode: bytes[77],
    endReason: flags & 4 ? null : names.endReasons?.[bytes[77]] || null,
    flags: {
      verboseTruncated: !!(flags & 1),
      decisionsTruncated: !!(flags & 2),
      interrupted: !!(flags & 4),
      tailDropped: !!(flags & 8),
    },
    snapshot: {
      freeHeapBytes: u32(snap),
      freePsramBytes: u32(snap + 4),
      postTareGraceMs: u32(snap + 8),
      retareWindowMs: u32(snap + 12),
      stabilityDurationMs: u32(snap + 16),
      stabilityGapMs: u32(snap + 20),
      stabilitySamples: bytes[snap + 50],
      minimumCupG: cg(snap + 24),
      cupRemovedG: cg(snap + 28),
      stabilityToleranceG: cg(snap + 32),
      emptyReferenceG: cg(snap + 36),
      occupiedReferenceG: cg(snap + 40),
      preTareWeightG: cg(snap + 44),
      paddleMode: bytes[snap + 51],
      noScaleBbwMode: bytes[snap + 52],
      idleEligibility: bytes[snap + 53],
      idleLastReason: bytes[snap + 54],
      wifiRssi: snapFlags & 0x4000 ? v.getInt8(snap + 55) : null,
      scaleName: text(snap + 56, 32),
      scaleProtocol: text(snap + 88, 20),
      // Appended in a later firmware: an older record's snapshot is shorter.
      dripMinWaitMs: u16(80) >= 116 ? u16(snap + 108) : null,
      dripSettleMs: u16(80) >= 116 ? u16(snap + 110) : null,
      dripMaxWaitMs: u16(80) >= 116 ? u16(snap + 112) : null,
      cutLeadMs: leadMs,
      touchBackup: leadMs && !!(snapFlags & 0x8000),
      flags: Object.fromEntries(TRACE_SNAPSHOT_FLAGS.map((k, i) => [k, !!(snapFlags & (1 << i))])),
    },
    counters: counted,
    preShot,
    events,
  };
}
// "CUP_PLACED" and "machine circuit closed" as list names.
function traceName(name) {
  const t = String(name).replace(/_/g, " ").toLowerCase();
  return t.charAt(0).toUpperCase() + t.slice(1);
}
// What one event says, from its raw fields (docs/SHOT_TRACE.md "Event records").
function traceDetail(e, vocab) {
  const g = (dg) => (dg === -32768 ? "—" : R.withUnit(R.num(dg / 10, 1), R.UNIT.g)),
    [x0, x1, x2] = e.ext || [0, 0, 0],
    reason = (n) => traceName(vocab?.endReasons?.[n] || n);
  switch (e.type === "trace" ? e.name : e.type) {
    case "STOP_REQUESTED":
      return [
        reason(e.a),
        e.b & 1 && __WEBUI_TEXT__("stats.trace_web"),
        e.b & 2 && __WEBUI_TEXT__("stats.trace_refused"),
      ]
        .filter(Boolean)
        .join(" · ");
    case "STOP_BLOCKED":
      return [
        e.a ? __WEBUI_TEXT__("stats.trace_blocked") : __WEBUI_TEXT__("stats.trace_released"),
        (e.b & 0xff) === 1
          ? __WEBUI_TEXT__("stats.trace_paddle")
          : __WEBUI_TEXT__("stats.trace_protection"),
        e.b & 0x100 && __WEBUI_TEXT__("stats.trace_stop_pending"),
      ]
        .filter(Boolean)
        .join(" · ");
    case "MACHINE_RUNNING":
      return e.a ? __WEBUI_TEXT__("stats.trace_running") : __WEBUI_TEXT__("stats.trace_stopped");
    case "SLOW_WINDOW_END":
      return [
        R.sub(__WEBUI_TEXT__("stats.trace_line"), [g(e.a), g(e.b), g(x1)]),
        x2 & 1 && __WEBUI_TEXT__("stats.trace_flag_reached"),
        x2 & 2 && __WEBUI_TEXT__("stats.trace_flag_slow"),
        x2 & 4 && __WEBUI_TEXT__("stats.trace_flag_fast"),
        x2 & 8 && __WEBUI_TEXT__("stats.trace_flag_over"),
      ]
        .filter(Boolean)
        .join(" · ");
    case "OVER_LINE":
      return (
        R.sub(__WEBUI_TEXT__("stats.trace_line"), [g(e.a), g(e.b), g(x1)]) +
        " · " +
        R.plural(__WEBUI_TEXT__("stats.trace_confirmations"), x2)
      );
    case "FINAL_WEIGHT":
      return g(e.a) + " · " + traceName(vocab?.weightSources?.[e.b] || e.b);
    case "TRACE_DISCARDED":
      return (
        reason(e.a) + " · " + R.sub(__WEBUI_TEXT__("stats.trace_after"), [R.num(e.b / 1000, 1)])
      );
    case "debug": {
      const a1 = e.ext ? ((x1 & 0xffff) << 16) | (e.a & 0xffff) : e.a,
        a2 = e.ext ? ((x2 << 16) | e.b) >>> 0 : e.b;
      return a1 || a2 ? a1 + " · " + a2 : "";
    }
  }
  if (e.signal)
    return `${traceName(e.signal)} = ${e.a}${e.initial ? " · " + __WEBUI_TEXT__("stats.trace_initial") : ""}`;
  const arg1 = e.arg1 ?? ((x0 << 16) | e.b) >>> 0,
    arg2 = e.arg2 ?? (e.ext ? ((x2 << 16) | (x1 & 0xffff)) >>> 0 : 0);
  // The drip wait and why it ended (firmware dripHoldEndName order).
  if (e.name === "DRIP_HOLD_END")
    return [
      g(e.a),
      R.sub(__WEBUI_TEXT__("stats.trace_drip_wait"), [R.num(arg1 / 1000, 1)]),
      traceName(["waiting", "immediate", "settled", "max_wait", "no_reading"][arg2] || arg2),
    ].join(" · ");
  return [e.a !== -32768 && g(e.a), (arg1 || arg2) && arg1 + " · " + arg2]
    .filter(Boolean)
    .join(" · ");
}
async function openShotTrace(r) {
  try {
    const [vocab, data] = await Promise.all([
      shotTraceVocabulary().catch(() => null),
      shotTrace(r),
    ]);
    if (!data) return R.message(__WEBUI_TEXT__("stats.trace_none"));
    showShotTrace(r, decodeShotTrace(data, vocab), vocab);
  } catch (e) {
    R.message(
      e.code !== "SHOT_TRACE_BUSY"
        ? R.formatCommandError(__WEBUI_TEXT__("stats.trace_failed"), e)
        : R.shotRunning()
          ? __WEBUI_TEXT__("stats.trace_after_shot")
          : __WEBUI_TEXT__("runtime.controller_busy"),
      e.code === "SHOT_TRACE_BUSY" ? "" : "error",
    );
  }
}
// The trace view: the events as a list that the type filter and the search
// narrow, then what happened before the shot, the start snapshot and the
// end counters.
function showShotTrace(r, t, vocab) {
  vocab = vocab?.version === t.vocabularyVersion ? vocab : null;
  const d = $("shotTraceDialog"),
    flags = t.flags,
    facts = (id, o) =>
      $(id).replaceChildren(
        ...Object.entries(o).flatMap(([k, val]) =>
          typeof val === "object" && val
            ? []
            : [
                Object.assign(document.createElement("dt"), {
                  textContent: traceName(k.replace(/([A-Z])/g, "_$1")),
                }),
                Object.assign(document.createElement("dd"), {
                  textContent:
                    val === true
                      ? __WEBUI_TEXT__("runtime.on_2")
                      : val === false
                        ? __WEBUI_TEXT__("runtime.off_2")
                        : (val ?? "—"),
                }),
              ],
        ),
      ),
    item = (e, at) => {
      const li = document.createElement("li");
      li.dataset.type = e.type;
      li.append(
        Object.assign(document.createElement("time"), { textContent: at }),
        Object.assign(document.createElement("b"), { textContent: traceName(e.name) }),
        Object.assign(document.createElement("span"), { textContent: traceDetail(e, vocab) }),
      );
      return li;
    };
  $("shotTraceMeta").textContent = [
    formatShotTime(r),
    t.firmware,
    R.plural(__WEBUI_TEXT__("stats.trace_events"), t.events.length),
  ].join(" · ");
  const notes = [
    flags.interrupted && __WEBUI_TEXT__("stats.trace_interrupted"),
    flags.tailDropped && __WEBUI_TEXT__("stats.trace_tail_dropped"),
    (flags.verboseTruncated || flags.decisionsTruncated) &&
      R.sub(__WEBUI_TEXT__("stats.trace_truncated"), [
        t.counters.verboseDropped,
        t.counters.decisionsDropped,
      ]),
  ].filter(Boolean);
  $("shotTraceFlags").textContent = notes.join(" ");
  $("shotTraceFlags").hidden = !notes.length;
  const events = t.events
      .map((e, i) => ({ e, i, li: item(e, R.withUnit(R.num(e.atMs / 1000, 2), R.UNIT.s)) }))
      .sort((x, y) => x.e.atMs - y.e.atMs || x.i - y.i),
    filter = () => {
      const type = $("shotTraceType").value,
        // Case and accents never hide a match.
        fold = (text) => text.normalize("NFD").replace(/\p{M}/gu, "").toLowerCase(),
        q = fold($("shotTraceSearch").value.trim());
      let shown = 0;
      for (const x of events) {
        x.li.hidden = (type && x.e.type !== type) || (q && !fold(x.li.textContent).includes(q));
        shown += !x.li.hidden;
      }
      R.setEmptyState("shotTraceEmpty", shown ? null : __WEBUI_TEXT__("stats.trace_no_match"));
    };
  $("shotTraceEvents").replaceChildren(...events.map((x) => x.li));
  $("shotTracePre").replaceChildren(
    ...t.preShot.map((e) =>
      item(
        e,
        "−" +
          R.withUnit(R.num(e.beforeMs / 1000, 1), R.UNIT.s) +
          (e.repeats ? " ×" + (e.repeats + 1) : ""),
      ),
    ),
  );
  facts("shotTraceSnapshot", { ...t.snapshot, ...t.snapshot.flags });
  facts("shotTraceCounters", t.counters);
  $("shotTraceType").value = "";
  $("shotTraceSearch").value = "";
  $("shotTraceType").onchange = $("shotTraceSearch").oninput = filter;
  $("shotTraceClose").onclick = () => d.close();
  R.openModal(R.sheetDialog(d));
  filter();
}
const ICON = {
  csv: "M4 5h16v14H4zM4 10h16M4 15h16M10 5v14",
  json: "M8 3H7a2 2 0 0 0-2 2v4a2 2 0 0 1-2 2 2 2 0 0 1 2 2v4a2 2 0 0 0 2 2h1M16 3h1a2 2 0 0 1 2 2v4a2 2 0 0 0 2 2 2 2 0 0 0-2 2v4a2 2 0 0 1-2 2h-1",
  chart: "M3 20h18M4 16l4-6 4 3 4-7 4 5",
  visualizer: "M3 3v18h18M7 15l3-4 3 2 5-7",
  bean: "M17 4c3 3 2 9-2 13s-10 5-13 2 0-9 4-13 8-5 11-2zM15 5c-1 3-3 4-5 6s-3 5-4 8",
  trace: "M3 12h4l3-7 4 14 3-7h4",
  cancel: "M6 6l12 12M18 6L6 18",
};
let shotMenu;
// The pending export window: a second export and scroll paging wait for it
// instead of orphaning it to its timeout.
let statsExportInFlight = null;
function statsFrameWindow(offset, limit, sort, dir, timeoutMs, filter = {}) {
  R.uiState.statsFetchMark = null;
  R.uiState.statsExportRequest = ++R.uiState.statsNextRequest;
  const pending = (statsExportInFlight = new Promise((resolve) => {
    const timer = setTimeout(() => R.uiState.statsExportResolve?.(null), timeoutMs);
    R.uiState.statsExportResolve = (rows) => {
      clearTimeout(timer);
      R.uiState.statsExportResolve = null;
      R.uiState.statsExportRequest = 0;
      resolve(rows);
    };
    R.sendUiOperation({
      op: "stats",
      on: true,
      fetch: true,
      request: R.uiState.statsExportRequest,
      offset,
      limit,
      sort,
      dir,
      filter,
    });
  }));
  pending.then(() => {
    statsExportInFlight = null;
  });
  return pending;
}
// The Stats page rides the owned socket (runtime.js registerStream): the
// standing subscription is session-long once ensured, and these handlers run
// from the runtime's socket callbacks.
const SHOTS_PAGE_SIZE = 10,
  SHOTS_EXPORT_LIMIT = 1000;
let shotsLoaded = false,
  shotFilterReset = () => {};
function applyShotPage(d, mode) {
  shotsLoaded = true;
  const a = d.shots,
    t = d.total;
  R.noteBootId(d.bootId);
  if (d.stats) R.uiState.shotStats = d.stats;
  if (mode === "append" && t) {
    const n = appendRows(R.uiState.shotHistory.shots, a);
    R.uiState.shotHistory.total = t;
    R.uiState.shotHistory.hasMore = !!n && !!d.hasMore;
    return;
  }
  R.uiState.shotHistory = {
    bootId: d.bootId,
    total: t,
    hasMore: !!d.hasMore && !!t,
    shots: t ? a : [],
  };
}
function shotStatsViewActive() {
  if (R.activeView !== "stats" || !R.recordsActive()) return false;
  const view = $("view-stats");
  return !!(view && !view.classList.contains("hidden"));
}
function refreshShots() {
  return shotStatsViewActive() ? startStatsStream(true) : Promise.resolve(false);
}
// Stats pages assemble atomically; request IDs isolate sorting and CSV export.
// statsSynced mirrors historySynced for the shot page cache.
let statsStreamWanted = false,
  statsSynced = false,
  statsStreamBoot = 0,
  statsStreamEpoch = 0,
  statsRequest = 0,
  statsLastSeq = 0,
  statsPage = null,
  statsTag = 0,
  // The preset the controller was last asked to build its header for (null:
  // it follows the active one).
  statsPresetSent = null,
  statsResolve = null;
// The subscribe op: a fresh request id separates its page from older frames.
function statsSubscribeOp() {
  R.uiState.statsFetchMark = null;
  statsPage = null;
  R.uiState.statsExportResolve?.(null);
  statsSynced = false;
  statsRequest = ++R.uiState.statsNextRequest;
  return {
    op: "stats",
    on: true,
    request: statsRequest,
    offset: 0,
    limit: SHOTS_PAGE_SIZE,
    sort: R.uiState.shotSort,
    dir: R.uiState.shotSortDir,
    ...(Object.keys(R.uiState.shotFilter).length && { filter: R.uiState.shotFilter }),
    ...((R.uiState.statsSpan != null || R.uiState.statsWindow !== 10) && statsScope(100)),
    ...(statsTag && { tag: statsTag }),
    ...(statsPresetSent != null && { preset: statsPresetSent }),
  };
}
function statsSendSubscribe() {
  if (R.shotWs?.readyState === 1) R.sendUiOperation(statsSubscribeOp());
}
// The Stats subscription is session-standing, like History above.
function ensureStatsStream(resubscribe) {
  if (resubscribe || !statsStreamWanted) {
    statsStreamWanted = true;
    if (R.shotWs?.readyState === 1) statsSendSubscribe();
  }
}
function startStatsStream(force) {
  if (!R.recordsActive()) return Promise.resolve(false);
  return R.viewReady.then(() => {
    if (!R.recordsActive() || R.activeView !== "stats") return false;
    if (
      !force &&
      statsStreamWanted &&
      statsSynced &&
      shotsLoaded &&
      R.shotWs?.readyState === 1 &&
      !R.shotResync
    ) {
      renderShots();
      R.updateFirmwareFooter();
      R.noteReachOk();
      return true;
    }
    statsResolve?.(false);
    const ready = new Promise((r) => (statsResolve = r));
    ensureStatsStream(force);
    return ready;
  });
}
function statsRowOk(r) {
  if (
    !r ||
    !Number.isInteger(r.id) ||
    r.id <= 0 ||
    !Number.isInteger(r.bootId) ||
    !Number.isInteger(r.endedAtMs) ||
    r.endedAtMs < 0 ||
    typeof r.hasWallTime !== "boolean" ||
    !Number.isInteger(r.endedAtLocalSec) ||
    !Number.isInteger(r.endedAtUnixSec) ||
    typeof r.durationS !== "number" ||
    !Number.isFinite(r.durationS) ||
    !Number.isInteger(r.rating)
  )
    return false;
  if (r.wD !== undefined) {
    const d = r.wRef === undefined && R.decodeCurveDeltas(r.wD);
    if (!d) return false;
    delete r.wD;
    Object.assign(r, d);
  }
  const w = r.wCg,
    a = r.wAtMs;
  if (!Array.isArray(w) || !Array.isArray(a) || w.length !== a.length || w.length > 1201)
    return false;
  for (let i = 0; i < w.length; i++) {
    if (
      !Number.isInteger(w[i]) ||
      w[i] > 32767 ||
      w[i] < -32767 ||
      !Number.isInteger(a[i]) ||
      a[i] < 0 ||
      a[i] > 6e4 ||
      (i && a[i] < a[i - 1])
    )
      return false;
  }
  return (
    Array.isArray(r.wBreakBefore) &&
    r.wBreakBefore.every((v) => Number.isInteger(v) && v > 0 && v < w.length) &&
    Array.isArray(r.wHeld) &&
    r.wHeld.every((v) => Number.isInteger(v) && v >= 0 && v < w.length)
  );
}
function statsStreamFrame(message) {
  if (
    message.v !== 1 ||
    !Number.isInteger(message.boot) ||
    typeof message.snapshot !== "boolean" ||
    !Number.isInteger(message.epoch) ||
    !Number.isInteger(message.request) ||
    !Number.isInteger(message.seq) ||
    !Number.isInteger(message.total) ||
    message.total < 0 ||
    !Number.isInteger(message.offset) ||
    message.offset < 0 ||
    !Number.isInteger(message.limit) ||
    message.limit < 1 ||
    message.limit > SHOTS_EXPORT_LIMIT ||
    typeof message.hasMore !== "boolean" ||
    !Array.isArray(message.rows) ||
    !Number.isInteger(message.rowBase) ||
    message.rowBase < 0 ||
    typeof message.more !== "boolean"
  )
    throw Error();
  if (message.stats !== undefined && (typeof message.stats !== "object" || !message.stats))
    throw Error();
  // Rows are value arrays in the page's column order plus a curve object; the
  // first frame names the columns, continuation frames reuse them.
  const cols = message.rowBase
    ? statsPage?.seq === message.seq && statsPage.cols
    : typeof message.cols === "string" && Number.isInteger(message.tag) && message.cols.split(",");
  if (!cols) throw Error();
  message.cols = cols;
  // Held rows come back as their id, as in History.
  const held = R.uiState.shotHistory?.shots;
  message.rows = message.rows.map((a) => {
    const kept = Number.isInteger(a) && held && held.find((x) => x.id === a && !x._archive);
    if (kept) return kept;
    const c = Array.isArray(a) && a.length === cols.length + 1 && a.at(-1);
    if (!c || typeof c !== "object" || Array.isArray(c)) throw Error();
    return { ...Object.fromEntries(cols.map((k, i) => [k, a[i]])), ...c };
  });
  streamArchive("shots", message, message.rows);
  for (const r of message.rows) if (!statsRowOk(r)) throw Error();
  if (message.offset + message.rowBase + message.rows.length > message.total) throw Error();
  const buffered = statsPage && statsPage.seq === message.seq;
  if (buffered) {
    if (
      message.snapshot ||
      message.boot !== statsPage.boot ||
      message.epoch !== statsPage.epoch ||
      message.request !== statsPage.request ||
      message.rowBase !== statsPage.rows.length ||
      message.total !== statsPage.total ||
      message.offset !== statsPage.offset ||
      message.limit !== statsPage.limit ||
      message.hasMore !== statsPage.hasMore
    )
      throw Error();
  } else {
    if (message.rowBase !== 0 || message.seq <= statsLastSeq) throw Error();
    if (!message.snapshot && message.boot !== statsStreamBoot) throw Error();
  }
  if (
    !message.more &&
    message.hasMore !== message.offset + message.rowBase + message.rows.length < message.total
  )
    throw Error();
  return message;
}
function applyStatsStream(message) {
  if (!statsPage || statsPage.seq !== message.seq) {
    const mode =
      message.request === R.uiState.statsExportRequest
        ? "export"
        : message.request === R.uiState.statsFetchMark?.request
          ? "append"
          : "replace";
    if (mode === "append" && message.epoch !== statsStreamEpoch) {
      statsSendSubscribe();
      return;
    }
    statsPage = {
      seq: message.seq,
      boot: message.boot,
      epoch: message.epoch,
      request: message.request,
      mode,
      total: message.total,
      offset: message.offset,
      limit: message.limit,
      hasMore: message.hasMore,
      stats: message.stats || null,
      good: message.good,
      cols: message.cols,
      tag: message.tag,
      rows: [],
    };
  }
  statsPage.rows.push(...message.rows);
  if (message.more) return;
  const page = statsPage;
  statsPage = null;
  statsLastSeq = page.seq;
  if (page.mode === "export") {
    R.uiState.statsExportResolve?.(page.rows);
    return;
  }
  R.uiState.statsFetchMark = null;
  statsStreamBoot = message.boot;
  statsStreamEpoch = page.epoch;
  applyShotPage(
    {
      bootId: message.boot,
      total: page.total,
      hasMore: page.hasMore,
      stats: page.stats,
      shots: page.rows,
    },
    page.mode,
  );
  if (page.mode === "replace") {
    statsTag = page.tag;
    // Under a filter `good` counts its matches: the stored count stands.
    if (Number.isInteger(page.good) && Object.keys(R.uiState.shotFilter).every((k) => k === "bad"))
      statsGood = page.good;
    // After the page's header, whose presets decide the one to ask for.
    refreshMergedHeader();
  }
  // The model updates on every view; only the hidden view's DOM work and
  // reachability signal wait until Stats is actually open.
  if (shotStatsViewActive()) {
    R.paint(renderShots);
    R.updateFirmwareFooter();
    R.noteReachOk();
  }
  if (page.mode !== "append") {
    statsSynced = true;
    statsResolve?.(true);
  }
}
const statsStream = {
  subscribe: () => (statsStreamWanted ? statsSubscribeOp() : null),
  frame(data) {
    if (
      !statsStreamWanted ||
      ![
        statsRequest,
        R.uiState.statsFetchMark?.request,
        R.uiState.statsExportRequest || -1,
      ].includes(data.request)
    )
      return;
    applyStatsStream(statsStreamFrame(data));
  },
  // A closed socket ends the subscription generation; a resync keeps the
  // request but drops the partial page like the server does.
  reset() {
    statsLastSeq = 0;
    statsResolve?.(false);
    this.resync();
  },
  resync() {
    R.uiState.statsFetchMark = null;
    statsPage = null;
    R.uiState.statsExportResolve?.(null);
    statsSynced = false;
  },
  // Navigation settles a pending cold entry so the poll gate never waits on
  // an abandoned view's page, and closes an open menu sheet.
  leave() {
    R.closeMenuSheet();
    statsResolve?.(false);
    statsResolve = null;
  },
  // The firmware rejected an op: clearing the free-form filters makes the
  // replayed subscription valid.
  rejected() {
    shotFilterReset();
    R.uiState.statsWindow = 10;
    R.uiState.statsSpan = null;
    R.uiState.statsPreset = statsPresetSent = null;
  },
  refresh: refreshShots,
  // Delete follows this screen's Admin unlock.
  admin: () => shotStatsViewActive() && R.paint(renderShots),
};
// Each browser keeps its own chart choices: the window, the preset and the
// band, and Shot history's card detail. A choice is saved only when made, so a
// fallback (a window larger than the shots left, a preset with none) never
// replaces it and it returns once it fits again.
const STATS_CHARTS_KEY = "obbwStatsCharts";
function statsChartsStored() {
  try {
    return JSON.parse(localStorage.getItem(STATS_CHARTS_KEY)) || {};
  } catch {
    return {};
  }
}
function saveStatsChart(k, v) {
  try {
    localStorage.setItem(STATS_CHARTS_KEY, JSON.stringify({ ...statsChartsStored(), [k]: v }));
  } catch {
    // Storage blocked or full: the choice applies to this page only.
  }
}
// Card detail: how much of each card Shot history shows (history.css), Full
// until this browser picks another.
const shotDetails = () => [
  [
    "compact",
    __WEBUI_TEXT__("stats.card_detail_compact"),
    __WEBUI_TEXT__("stats.card_detail_compact_hint"),
  ],
  [
    "basic",
    __WEBUI_TEXT__("stats.card_detail_basic"),
    __WEBUI_TEXT__("stats.card_detail_basic_hint"),
  ],
  ["full", __WEBUI_TEXT__("stats.card_detail_full"), __WEBUI_TEXT__("stats.card_detail_full_hint")],
];
const shotCards = () => [...$("shotRows").rows].filter((r) => !r.classList.contains("histDay"));
const shotKey = (r) => r.dataset.gen + ":" + r.dataset.id;
// The level this browser chose; a card's number tag unfolds that card alone to
// Full and back. The unfolded cards survive a redraw.
let detailBase = "full";
const openShots = new Set();
function showShotDetail(v, cards = shotCards()) {
  for (const r of cards) r.dataset.detail = v;
  $("shotTable").classList.toggle("foldable", detailBase !== "full");
  $("shotDetailButton").querySelector(".t").textContent = shotDetails().find(
    (d) => d[0] === detailBase,
  )[1];
}
// What comes and goes between levels: a card's cells and the charts in its chart cell.
const detailParts = (r) => [...r.cells, ...r.querySelectorAll(".shotSparkCell > *")];
const rendered = (el) => el.getClientRects().length > 0;
const starsAt = (r) => {
  const s = r.querySelector(".starRate").getBoundingClientRect(),
    o = r.getBoundingClientRect();
  return [s.left - o.left, s.top - o.top];
};
let detailSeq = 0,
  detailAnims = [];
// The switch folds or unfolds the cards on screen (or one card, from its tag): what leaves fades first,
// then each card eases to its new height while what arrives fades in and the
// stars glide to their new row. The card whose tag was clicked, else the first
// card below the toolbar, keeps its place on screen throughout. Cards off
// screen, and reduced motion, switch at once.
async function setShotDetail(next, from = null) {
  const rows = from ? [from] : shotCards();
  if (from) openShots[next === "full" ? "add" : "delete"](shotKey(from));
  else {
    detailBase = next;
    openShots.clear();
    saveStatsChart("detail", next);
  }
  if (rows.every((r) => r.dataset.detail === next)) return showShotDetail(next);
  const prev = new Map(rows.map((r) => [r, r.dataset.detail])),
    seq = ++detailSeq,
    root = document.documentElement.style,
    line = $("shotStickySentinel").nextElementSibling.getBoundingClientRect().bottom,
    anchor = from || rows.find((r) => r.getBoundingClientRect().bottom > line + 24),
    anchorTop = anchor?.getBoundingClientRect().top,
    hold = () => {
      const d = anchor?.isConnected ? anchor.getBoundingClientRect().top - anchorTop : 0;
      if (Math.abs(d) > 0.5) scrollBy(0, d);
    },
    near = rows.filter((r) => {
      const b = r.getBoundingClientRect();
      return b.bottom > -120 && b.top < innerHeight + 120;
    }),
    before = new Map(
      near.map((r) => [
        r,
        {
          h: r.getBoundingClientRect().height,
          m: parseFloat(getComputedStyle(r).marginBottom),
          on: new Set(detailParts(r).filter(rendered)),
          stars: starsAt(r),
        },
      ]),
    ),
    fold = { duration: 420, easing: "cubic-bezier(.2,.8,.2,1)" };
  detailAnims.forEach((a) => a.cancel());
  showShotDetail(next, rows);
  if (matchMedia("(prefers-reduced-motion: reduce)").matches) return hold();
  // What the next level hides, read before anything paints, fades out in place.
  const leaving = [...before.values()].flatMap((b) => [...b.on].filter((p) => !rendered(p)));
  if (leaving.length) {
    for (const [r, v] of prev) r.dataset.detail = v;
    detailAnims = leaving.map((p) =>
      p.animate([{ opacity: 1 }, { opacity: 0 }], {
        duration: 140,
        easing: "ease-in",
        fill: "forwards",
      }),
    );
    await Promise.all(detailAnims.map((a) => a.finished)).catch(() => {});
    if (seq !== detailSeq) return;
    showShotDetail(next, rows);
    detailAnims.forEach((a) => a.cancel());
  }
  root.overflowAnchor = "none";
  hold();
  detailAnims = [];
  for (const [r, b] of before) {
    const h = r.getBoundingClientRect().height,
      m = parseFloat(getComputedStyle(r).marginBottom),
      [x, y] = starsAt(r),
      // The clip keeps the corner tag and the actions button on the border.
      clip = `inset(-12px -12px 0 -12px round ${getComputedStyle(r).borderBottomLeftRadius})`;
    if (Math.abs(h - b.h) < 1 && m === b.m) continue;
    detailAnims.push(
      r.animate(
        [
          { height: b.h + "px", marginBottom: b.m + "px", clipPath: clip },
          { height: h + "px", marginBottom: m + "px", clipPath: clip },
        ],
        fold,
      ),
    );
    if (Math.abs(b.stars[0] - x) + Math.abs(b.stars[1] - y) > 1)
      detailAnims.push(
        r
          .querySelector(".shotRateCell")
          .animate(
            [
              { transform: `translate(${b.stars[0] - x}px, ${b.stars[1] - y}px)` },
              { transform: "none" },
            ],
            fold,
          ),
      );
    detailParts(r)
      .filter((p) => rendered(p) && !b.on.has(p))
      .forEach((p, i) =>
        detailAnims.push(
          p.animate(
            [
              { opacity: 0, transform: "translateY(-6px)" },
              { opacity: 1, transform: "none" },
            ],
            {
              duration: 260,
              delay: 110 + Math.min(i, 10) * 18,
              easing: "ease-out",
              fill: "backwards",
            },
          ),
        ),
      );
  }
  const follow = () => {
    if (seq !== detailSeq) return;
    hold();
    if (detailAnims.some((a) => a.playState === "running")) requestAnimationFrame(follow);
    else root.overflowAnchor = "";
  };
  requestAnimationFrame(follow);
}
let ready = false;
export function init() {
  if (ready) return;
  ready = true;
  const saved = statsChartsStored();
  if ([10, 25, 50, 100, 500, 1000].includes(saved.window)) R.uiState.statsWindow = saved.window;
  if (spanOk(saved.span)) R.uiState.statsSpan = saved.span;
  if (Number.isInteger(saved.preset) && saved.preset >= 0) R.uiState.statsPreset = saved.preset;
  if (saved.band === "ewma") R.uiState.statsBand = "ewma";
  detailBase = ["compact", "basic"].includes(saved.detail) ? saved.detail : "full";
  showShotDetail(detailBase);
  // The tag, or anywhere on the card down to its duration and yield figures,
  // unfolds it; the card's own controls keep their clicks.
  $("shotRows").onclick = (e) => {
    const row = e.target.closest("tr"),
      dur = row?.querySelector(".shotDur .shotVal");
    if (
      detailBase !== "full" &&
      dur &&
      !e.target.closest("button, a, input, .starRate") &&
      e.clientY <= dur.getBoundingClientRect().bottom
    )
      setShotDetail(row.dataset.detail === "full" ? detailBase : "full", row);
  };
  R.setStatsRenderers({
    renderShots,
    renderStatsDurChart,
    relayoutCharts: () => chartObserver && layoutChartLabels(),
  });
  R.registerStream("stats", statsStream);
  // The toolbar exports everything whatever the filter, every shot with its
  // trace; a card's menu acts on its own shot only, a bad one included. What
  // reads the firmware waits while a shot runs.
  const afterShot = () => R.shotRunning() && __WEBUI_TEXT__("stats.export_after_shot");
  const exportMenu = actionMenu(__WEBUI_TEXT__("stats.export"), () => {
    const wait = afterShot();
    return exportJob
      ? [
          [
            ICON.cancel,
            __WEBUI_TEXT__("stats.export_cancel"),
            exportJob.progress,
            () => exportJob?.cancel(__WEBUI_TEXT__("stats.export_cancelled")),
          ],
        ]
      : [
          __WEBUI_TEXT__("stats.export_all_shots"),
          [ICON.csv, "CSV", wait || __WEBUI_TEXT__("stats.csv_hint"), exportShotsCsv, false, wait],
          [
            ICON.json,
            "JSON",
            wait || __WEBUI_TEXT__("stats.json_all_hint"),
            exportShotsJson,
            false,
            wait,
          ],
        ];
  });
  $("exportShotsButton").onclick = () => exportMenu.open($("exportShotsButton"));
  shotMenu = actionMenu(__WEBUI_TEXT__("stats.shot_actions"), (r, wait = afterShot()) => [
    [
      ICON.trace,
      __WEBUI_TEXT__("stats.view_trace"),
      wait || __WEBUI_TEXT__("stats.view_trace_hint"),
      () => openShotTrace(r),
      false,
      wait,
    ],
    // Admin → Integrations: Beanconqueror off takes its option away, and so
    // does being offline: it opens through the controller or the companion.
    ...(R.offlineView || R.homeStatusCache()?.config?.integrationBeanconqueror === false
      ? []
      : [
          __WEBUI_TEXT__("stats.open_in"),
          [
            ICON.bean,
            "Beanconqueror",
            __WEBUI_TEXT__("stats.beanconqueror_hint"),
            () => openInBeanconqueror(r),
          ],
        ]),
    __WEBUI_TEXT__("stats.download"),
    [
      ICON.json,
      "JSON",
      wait || __WEBUI_TEXT__("stats.json_shot_hint"),
      () => downloadShotJson(r),
      false,
      wait,
    ],
    [
      ICON.chart,
      "Gaggiuino",
      __WEBUI_TEXT__("stats.gaggiuino_hint"),
      () => downloadJson(`openbrewbyweight-shot-${r.id}-gaggiuino.json`, shotGaggiuino(r)),
    ],
    [
      ICON.visualizer,
      "Visualizer",
      __WEBUI_TEXT__("stats.visualizer_hint"),
      () => downloadJson(`openbrewbyweight-shot-${r.id}-visualizer.json`, shotVisualizer(r)),
    ],
    // Delete, while Admin is unlocked, sits apart after a separator.
    ...deleteItem(
      __WEBUI_TEXT__("stats.delete_shot"),
      () => deleteOneShot(r),
      __WEBUI_TEXT__("runtime.delete_this_shot_record"),
    ).flatMap((item) => [null, item]),
  ]);
  if ($("shotSort")) {
    $("sortDateButton").onclick = () => setShotSort("date");
    $("sortRatingButton").onclick = () => setShotSort("rating");
    syncShotSortButtons();
  }
  // A window drops the date span; a span keeps the window for its return.
  // Asked before the render, which then finds the span's days already sent.
  const pickWindow = (v, span = null) => {
      saveStatsChart("window", (R.uiState.statsWindow = v));
      saveStatsChart("span", (R.uiState.statsSpan = span));
      sendStatsWindow();
      refreshMergedHeader();
      renderShotStats();
    },
    pickBand = (v) => {
      saveStatsChart("band", (R.uiState.statsBand = v));
      renderShotStats();
    },
    menus = {
      statsWindowButton: choiceMenu(__WEBUI_TEXT__("stats.stats_window"), () => {
        const { shown, pressed, merged } = statsWindowState,
          span = R.uiState.statsSpan,
          range = statsRangeForm((v) => {
            menus.statsWindowButton.close();
            pickWindow(R.uiState.statsWindow, v);
          });
        return [
          __WEBUI_TEXT__("stats.window_shots"),
          ...[...shown, ...(merged ? [] : [500, 1000])].map((v) => ({
            text: R.plural(__WEBUI_TEXT__("stats.last_n_shots"), v),
            hint: shown.includes(v) ? "" : __WEBUI_TEXT__("stats.window_needs_companion"),
            on: v === pressed,
            off: !shown.includes(v),
            pick: () => pickWindow(v),
          })),
          __WEBUI_TEXT__("stats.window_dates"),
          ...STATS_SPANS.map((v) => ({
            text:
              v === 1
                ? __WEBUI_TEXT__("runtime.today")
                : R.plural(__WEBUI_TEXT__("stats.last_n_days"), v),
            on: v === span,
            pick: () => pickWindow(R.uiState.statsWindow, v),
          })),
          __WEBUI_TEXT__("stats.custom_dates"),
          range,
        ];
      }),
      statsPresetButton: choiceMenu(__WEBUI_TEXT__("stats.chart_preset"), () =>
        statsPresetItems.map(([v, text]) => ({
          text,
          tag: v && v === statsActivePreset() ? __WEBUI_TEXT__("runtime.active") : "",
          on: v === statsChosenPreset(),
          pick: () => pickStatsPreset(v),
        })),
      ),
      statsBandButton: choiceMenu(__WEBUI_TEXT__("stats.band"), () =>
        [
          [
            "range",
            __WEBUI_TEXT__("stats.band_range"),
            R.plural(__WEBUI_TEXT__("stats.band_range_hint"), SPREAD_SHOTS),
          ],
          ["ewma", __WEBUI_TEXT__("stats.band_ewma"), __WEBUI_TEXT__("stats.band_ewma_hint")],
        ].map(([v, text, hint]) => ({
          text,
          hint,
          on: v === R.uiState.statsBand,
          pick: () => pickBand(v),
        })),
      ),
      shotDetailButton: choiceMenu(__WEBUI_TEXT__("stats.card_detail"), () =>
        shotDetails().map(([v, text, hint]) => ({
          text,
          hint,
          on: v === detailBase,
          pick: () => setShotDetail(v),
        })),
      ),
    };
  for (const [id, menu] of Object.entries(menus)) $(id).onclick = () => menu.open($(id));
  shotFilterReset = R.createFilterMenu(
    "shotFilterButton",
    __WEBUI_TEXT__("history.filter_types"),
    shotFilterGroups,
    (sel) => {
      R.uiState.shotFilter = Object.fromEntries(
        Object.entries(sel)
          .filter(([, v]) => v.length)
          .map(([k, v]) => [k, k === "bad" ? true : k === "result" ? v : v.map(Number)]),
      );
      statsSendSubscribe();
    },
    () => recordCount(R.uiState.shotHistory.total, __WEBUI_TEXT__("stats.filter_count")),
  );
  armListSentinel("shotLogSentinel", loadMoreShots);
  pushedShotRead();
  R.armStickyBar("statsStickySentinel");
  R.armStickyBar("shotStickySentinel");
  renderStatsDurChart();
}
// The out-of-reach overlay opens Shots and History from the offline copy (runtime.js).
export const openOffline = openOfflineCopy;
// The route opens the page: a cold entry subscribes and waits for its page.
export const start = startStatsStream;
// Through the companion the page stands ready before its first visit (app.js).
export const preload = () => ensureStatsStream();
