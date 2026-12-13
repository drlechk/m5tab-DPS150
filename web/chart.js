// Keep the time axis moving between HTTP responses. The offset uses the
// tablet clock and is corrected gradually for variations in network delay.
let offset,
  receivedAt = 0,
  lastDraw = 0;
const scales = [0, 0, 0];
function animate(t) {
  if (!frozen && (state.online || state.pc) && t - receivedAt < 350 && t - lastDraw >= 28) {
    draw();
    lastDraw = t;
  }
  requestAnimationFrame(animate);
}
requestAnimationFrame(animate);
function draw() {
  const canvas = $("canvas"),
    ctx = canvas.getContext("2d"),
    dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth,
    h = canvas.clientHeight;
  if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
  }
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  const dh = (h - 25) / 3;
  const data = frozen || samples,
    latest = data.at(-1)?.[0] || 0,
    elapsed = frozen || offset === undefined ? 0 : (performance.now() + offset - latest) | 0,
    end = (latest + Math.min(350, Math.max(0, elapsed))) >>> 0,
    range = seconds * 1000;
  const visible = data.filter((a) => (end - a[0]) >>> 0 <= range);
  $("#empty").hidden = !!visible.length;
  ctx.font = "12px system-ui";
  const ticks = channels.map(([, unit], k) => {
    const peak = visible.reduce((m, a) => Math.max(m, a[k + 1]), k === 1 ? 0.001 : 0.01);
    if (peak > scales[k] * 0.96 || peak < scales[k] * 0.72) {
      const step = 10 ** (Math.floor(Math.log10(peak)) - 1);
      scales[k] = 4 * Math.ceil((peak * 1.1) / (4 * step)) * step;
    }
    const top = scales[k];
    const milli = top < 0.1;
    const suffix = (milli ? " m" : " ") + unit;
    return Array.from({ length: 5 }, (_, i) => {
      const value = Number((top * i * (milli ? 250 : 0.25)).toPrecision(4));
      return i === 4 ? (visible.length ? value + suffix : unit) : visible.length || !i ? value : "";
    });
  });
  // Keep the three origins aligned and reserve only the space needed by the tick labels.
  const x0 = Math.ceil(Math.max(24, ...ticks.flat().map((label) => ctx.measureText(label).width))) + 8;
  const graph = w - x0 - 1;

  ctx.lineWidth = 1;
  ctx.strokeStyle = "#263c50";
  ctx.fillStyle = "#99aec5";
  for (let j = 0; j <= 4; j++) {
    const x = x0 + (j * graph) / 4;
    ctx.beginPath();
    ctx.moveTo(x, 0);
    ctx.lineTo(x, 3 * dh);
    ctx.stroke();
    ctx.textAlign = j === 4 ? "right" : "center";
    ctx.fillText(((j - 4) * seconds) / 4 + " s", x, h - 4);
  }
  ticks.forEach((labels, k) => {
    const top = scales[k];
    const base = dh * (k + 1);
    ctx.strokeStyle = "#263c50";
    ctx.lineWidth = 1;
    for (let i = 0; i <= 4; i++) {
      const y = base - 3 - ((dh - 6) * i) / 4;
      ctx.beginPath();
      ctx.moveTo(x0, y);
      ctx.lineTo(x0 + graph, y);
      ctx.stroke();
      ctx.fillStyle = i === 4 ? colors[k] : "#99aec5";
      ctx.fillText(labels[i], x0 - 8, i === 4 ? base - dh + 13 : i === 0 ? base - 4 : y + 4);
    }
    ctx.strokeStyle = colors[k];
    ctx.lineWidth = 2;
    ctx.beginPath();
    visible.forEach((a, j) => {
      const x = x0 + graph * (1 - ((end - a[0]) >>> 0) / range),
        y = base - 3 - ((dh - 6) * Math.max(0, a[k + 1])) / top;
      if (!j || (a[0] - visible[j - 1][0]) >>> 0 > 1000) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    });
    ctx.stroke();
  });
  ctx.strokeStyle = "#52718a";
  ctx.lineWidth = 1;
  ctx.beginPath();
  for (const x of [x0, x0 + graph]) {
    ctx.moveTo(x + 0.5, 0);
    ctx.lineTo(x + 0.5, 3 * dh);
  }
  ctx.stroke();
}
document.querySelectorAll("#tools button:not(#hold)").forEach(
  (o) =>
    (o.onclick = () => {
      $("#tools .active").classList.remove("active");
      o.classList.add("active");
      seconds = parseInt(o.textContent);
      scales.fill(0);
      draw();
    }),
);
$("#hold").onclick = () => {
  frozen = frozen ? null : samples.slice();
  $("#hold").textContent = frozen ? t("Weiter", "Resume") : "Pause";
  render();
  draw();
};
new ResizeObserver(draw).observe($(".plot"));
window.addEventListener("resize", draw);
$("#csv").onclick = () => {
  const data = frozen || samples;
  const a = document.createElement("a");
  a.href = URL.createObjectURL(
    new Blob(["ms,V,A,W\n" + data.map((row) => row.join(",")).join("\n")], { type: "text/csv" }),
  );
  a.download = "DPS-150.csv";
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1000);
};
async function poll() {
  try {
    const r = await fetch("/api/state?since=" + (state.seq || 0), {
      cache: "no-store",
      headers: { "X-DPS-Language": en ? "en" : "de" },
      signal: AbortSignal.timeout(1500),
    });
    if (!r.ok) throw Error();
    const s = await r.json();
    if (s.session !== state.session || s.seq < state.seq) {
      samples = [];
      offset = undefined;
      scales.fill(0);
      frozen = null;
      $("#hold").textContent = "Pause";
      dialog.close();
    }
    samples.push(...s.samples);
    if (s.samples.length) {
      receivedAt = performance.now();
      const observed = samples.at(-1)[0] - receivedAt;
      if (offset === undefined || Math.abs(observed - offset) > 350) offset = observed;
      else offset += 0.12 * (observed - offset);
    }
    if (samples.length > 2048) samples.splice(0, samples.length - 2048);
    const previous = state;
    state = s;
    if (
      dialog.open &&
      edit.k < 4 &&
      (s.online !== previous.online ||
        max(edit.k, s) !== max(edit.k, previous) ||
        s.output !== previous.output)
    ) {
      syncSlider();
      updateHint(edit.k);
    }
  } catch {
    state = { session: state.session, seq: state.seq, lost: true };
    dialog.close();
  }
  render();
  setTimeout(poll, 100);
}
render();
draw();
poll();
