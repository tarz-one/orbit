const $ = (id) => document.getElementById(id),
  canvas = $("simulation"),
  ctx = canvas.getContext("2d");
const names = ["Usage", "Nucleus", "Liquid", "Sigil", "Entity", "Organism", "Gravity", "GIF"];
const ids = names.map((x) => x.toLowerCase());
names[7] = "Media";
const descriptions = {
  nucleus: "Tap to flare the eclipse. Drag to tilt the disk.",
  liquid: "Flowing contours. Tap to ripple or drag to stir.",
  sigil: "Tap either side to spin the rosette, or drag to turn it.",
  entity: "A watchful eye. Tap for a startled blink or drag to move its gaze.",
  organism: "Tap to open the bloom. Drag to pull the seeds into a spiral.",
  gravity: "Tilt to roll the marbles. Drag to push them or tap to scatter them.",
};
const paletteColors = [
  [0, 0, 0],
  [0xff3824, 0x6465ff, 0x13d7d2],
  [0x00e9ff, 0xee7c45, 0x92e7c1],
  [0xffb842, 0x38c7e6, 0xf37d9b],
  [0x20ffe6, 0xff8b37, 0x825aee],
  [0x48ffab, 0xeaa045, 0x9e6bed],
  [0xfd569c, 0x5aa8f2, 0x44d6a3],
  [0, 0, 0],
];
function currentColor() {
  return draft.accent || paletteColors[ids.indexOf(draft.mode)]?.[draft.palette] || 0x609bff;
}
const character = {
  nucleus: ["Orbit bands", "Core size", "Disk tilt"],
  liquid: ["Layers", "Lobes", "Twist"],
  sigil: ["Petals", "Arc width", "Counterspin"],
  entity: ["Iris fibers", "Pupil size", "Gaze range"],
  organism: ["Seeds", "Stem length", "Sway"],
  gravity: ["Tap force", "Vortex", "Trails"],
};
const ranges = [
  ["speed", "Speed", 0.25, 2, 0.05, "×"],
  ["scale", "Size", 0.6, 1.2, 0.02, "×"],
  ["intensity", "Glow", 0.25, 1.5, 0.05, "×"],
  ["ballSize", "Ball size", 0.7, 1.6, 0.05, "×"],
  ["gravity", "Weight", 0.25, 2, 0.05, "×"],
  ["bounce", "Bounce", 0, 0.98, 0.02, ""],
];
let data = null,
  draft = {},
  pending = {},
  timer = null,
  commit = Promise.resolve(),
  previewPaused = matchMedia("(prefers-reduced-motion: reduce)").matches,
  pointer = { x: 233, y: 233, touch: 0, gx: 0, gy: 0.35 },
  tap = false,
  downAt = 0,
  downPoint = null,
  frameBusy = false,
  gif = null,
  gifId = "",
  gifElapsed = 0,
  lastGifTime = performance.now(),
  pendingJob = null,
  lastMode = "",
  controlsMode = "",
  gifEditId = "";
const isGifs = document.body.dataset.page === "gifs";
let switchingTarget = false;
let previewEpoch = 0,
  pendingScope = null;
let gifDrag = null;
let uploadingGifs = false;
const importStorageKey = "orbit.gifImport";
let importBatch = null;
try {
  importBatch = JSON.parse(sessionStorage.getItem(importStorageKey));
  for (const item of importBatch || []) {
    if (!item.id && !item.error) item.error = "Choose this file again to finish importing it.";
  }
} catch {
  importBatch = null;
}
function error(message) {
  $("editor-error").hidden = !message;
  $("editor-error").textContent = message || "";
}
function editorScope() {
  return data ? { destination: data.target, previewSource: data.previewSource } : {};
}
async function request(path, value) {
  if (
    data &&
    [
      "/studio/config",
      "/studio/pulse",
      "/studio/send",
      "/studio/live",
      "/studio/target",
      "/studio/edit-gif",
    ].includes(path)
  )
    value = { ...editorScope(), ...value };
  const response = await fetch(path, {
    method: "POST",
    headers: { "Content-Type": "application/json", "X-Orbit-Studio": "1" },
    body: JSON.stringify(value),
  });
  const result = await response.json();
  if (!response.ok) throw Error(result.error || "Orbit could not save this change.");
  return result;
}
let editEpoch = 0,
  writes = 0,
  refreshId = 0;
function queue(patch, timing = "soon") {
  if (!pendingScope) pendingScope = editorScope();
  if ("gifX" in patch || "gifY" in patch) pendingScope.editingAsset = draft.asset;
  Object.assign(draft, patch);
  Object.assign(pending, patch);
  editEpoch++;
  if (timing !== "soon") {
    clearTimeout(timer);
    timer = null;
  }
  if (timing !== "release" && !timer)
    timer = setTimeout(
      () => flush().catch((e) => error(e.message)),
      timing === "debounce" ? 350 : 100,
    );
}
async function flush() {
  clearTimeout(timer);
  timer = null;
  const patch = pending,
    scope = pendingScope;
  if (!Object.keys(patch).length) {
    await commit;
    return;
  }
  pending = {};
  pendingScope = null;
  writes++;
  commit = commit
    .catch(() => {})
    .then(() => request("/studio/config", { ...patch, ...scope }))
    .finally(() => {
      writes--;
      editEpoch++;
    });
  await commit;
}
function format(value, suffix) {
  if (suffix === "%") return Math.round(Number(value) * 100) + "%";
  return (
    Number(value)
      .toFixed(suffix === "×" ? 2 : 2)
      .replace(/0$/, "")
      .replace(/\.0$/, "") + suffix
  );
}
function renderControls() {
  const mode = draft.mode;
  const visible = ranges.filter(
    ([key]) => mode === "gravity" || !["ballSize", "gravity", "bounce"].includes(key),
  );
  if (character[mode]) {
    ["detail", "form", "motion"].forEach((key, i) =>
      visible.push([key, character[mode][i], 0, 1, 0.01, "%"]));
  }
  if (controlsMode !== mode) {
    controlsMode = mode;
    $("sliders").replaceChildren();
    for (const [key, label, min, max, step, suffix] of visible) {
      const field = document.createElement("label"),
        row = document.createElement("span");
      field.className = "range-field";
      row.append(document.createTextNode(label));
      const out = document.createElement("output");
      out.id = "value-" + key;
      row.append(out);
      const input = document.createElement("input");
      Object.assign(input, { type: "range", min, max, step, id: "setting-" + key });
      input.setAttribute("aria-label", label);
      input.oninput = () => {
        out.textContent = format(input.value, suffix);
        queue({ [key]: Number(input.value) });
      };
      field.append(row, input);
      $("sliders").append(field);
    }
  }
  for (const [key, , , , , suffix] of visible) {
    $("setting-" + key).value = draft[key];
    $("value-" + key).textContent = format(draft[key], suffix);
  }
  $("palette").value = draft.palette;
  $("accent").value = "#" + currentColor().toString(16).padStart(6, "0");
  $("mode-description").textContent = descriptions[mode] || "";
}
function renderLibrary() {
  const existing = $("gif-library");
  const signature =
    JSON.stringify(data.assets.map((a) => [a.id, a.hash, a.name])) +
    "|" +
    draft.asset +
    "|" +
    draft.mode;
  if (existing.dataset.signature === signature) return;
  existing.dataset.signature = signature;
  existing.replaceChildren();
  if (!data.assets.length) {
    const empty = document.createElement("p");
    empty.className = "gif-empty";
    empty.textContent = "Select a video or GIF to preview the round crop.";
    existing.append(empty);
  }
  for (const asset of data.assets) {
    const button = document.createElement("button");
    button.className = "gif-item";
    button.setAttribute("aria-pressed", draft.mode === "gif" && asset.id === draft.asset);
    const name = document.createElement("span");
    name.textContent = asset.name;
    const length = document.createElement("small");
    length.textContent = asset.duration.toFixed(1) + "s";
    button.append(name, length);
    button.onclick = () => chooseGif(asset.id);
    existing.append(button);
  }
  const current = data.assets.find((a) => a.id === draft.asset);
  $("gif-edit").hidden = !current || draft.mode !== "gif";
  if (current && gifEditId !== current.id) {
    gifEditId = current.id;
    $("gif-title").textContent = current.name;
    $("gif-info").textContent =
      current.frames +
      " frames · " +
      current.duration.toFixed(1) +
      "s · " +
      (current.bytes / 1048576).toFixed(1) +
      " MB";
    $("gif-fit").value = current.fit;
    $("gif-start").max = Math.max(0, current.sourceDuration - 0.25);
    $("gif-start").value = current.start;
    $("gif-duration").max = Math.min(6, current.sourceDuration - current.start);
    $("gif-duration").value = current.duration;
    updateTrimLabels();
  }
}
const receiptLabels = {
  offline: "Waiting for connection",
  loading: "Waiting for loop playback",
  update_required: "Display update needed",
  syncing: "Waiting for display",
  device_changed: "Changed on display",
  canvas: "Showing shared canvas",
  standalone: "Sketch on display",
  setup: "Wi-Fi setup",
  partial: "Waiting for displays",
  live: "On display",
};
function receiptLabel(row) {
  if (row.sync === "live" && row.config.mode === "gif" && row.device?.presented?.face === 7)
    return row.config.paused ? "Loop paused" : "Playing loop";
  return receiptLabels[row.sync] || "Checking display";
}
function destinations() {
  const picker = $("destination"),
    options = data.targets || [];
  const signature = JSON.stringify(options);
  if (picker.dataset.options !== signature) {
    picker.replaceChildren(...options.map((item) => new Option(item.name, item.id)));
    picker.dataset.options = signature;
  }
  picker.value = data.target;
  $("destination-label").hidden = !options.length;
  const rows = data.deliveries || [],
    both = rows.length > 1;
  const results = $("delivery-results");
  results.hidden = !both;
  const summary = rows
    .map((row) => {
      if (!data.mixedTargets) return row.name + " · " + receiptLabel(row);
      const look =
        row.config.mode === "gif"
          ? data.assets.find((asset) => asset.id === row.config.asset)?.name
          : names[ids.indexOf(row.config.mode)];
      return [row.name, row.sync==="standalone" ? "" : look, row.sync === "live" ? "" : receiptLabel(row)]
        .filter(Boolean)
        .join(" · ");
    })
    .join("     /     ");
  if (results.textContent !== summary) results.textContent = summary;
  let status = receiptLabels[data.sync] || "Checking display";
  if (!data.targets.length) status = "Local preview";
  else if (data.previewEdited) status = "Preview has unsent edits";
  else if (data.mixedTargets)
    status = "Previewing " + rows.find((row) => row.id === data.previewSource).name.toLowerCase();
  else if (data.sync === "live" && data.dirty) status = "Preview has unsent edits";
  else if (data.sync === "live" && rows[0]?.device?.presented?.face === 7)
    status =
      (rows[0].config.paused ? "Paused on " : "Playing on ") +
      (both ? rows.length + " displays" : rows[0].name.toLowerCase());
  $("sync-state").textContent = status;
  $("sync-state").dataset.state = data.sync === "live" && !data.dirty ? "online" : "";
}
function render() {
  if (!data) return;
  const ready = !!(data.targets?.length || data.device?.version >= 2);
  $("live").checked = data.live;
  $("live").disabled = switchingTarget || !ready || (isGifs && draft.mode !== "gif");
  $("send").disabled = switchingTarget || !ready || (isGifs && draft.mode !== "gif");
  $("send").textContent =
    data.deliveries.length > 1
      ? "Send to " + data.deliveries.length
      : ready && data.sync === "offline"
        ? "Send when online"
        : "Send to display";
  destinations();
  $("editing-status").textContent = data.live
    ? "Live · edits go to " +
      (data.deliveries.length > 1 ? data.deliveries.length + " displays" : "the selected display")
    : "Edits stay on this Mac";
  $("delivery-note").textContent = !ready
    ? "Connect a display to use Send and Live."
    : data.live
      ? "Every adjustment is sent over Wi-Fi. Turn Live off to explore privately."
      : data.dirty
        ? "Your preview has changes that haven’t been sent."
        : "Preview first. Send when it feels right.";
  const scene = ids.indexOf(draft.mode);
  $("mode-name").textContent = isGifs ? "Media" : names[scene] || "Preview";
  $("scene-index").textContent = isGifs || scene === 7 ? "GIF · MP4 · MOV"
    : scene > 0 ? "Scene 0" + scene + " / 06" : "Display";
  $("editing-status").hidden = !ready;

  $("mode-controls").hidden = isGifs || draft.mode === "usage" || draft.mode === "gif";
  $("gif-controls").hidden = !isGifs && draft.mode !== "gif";
  $("sim-tools").hidden = isGifs || draft.mode === "usage" || draft.mode === "gif";
  const previewRow = data.deliveries?.find((row) => row.id === data.previewSource);
  $("sim-hint").textContent =
    previewRow?.sync === "canvas"
      ? "Showing the solo face. Open Canvas to preview the shared artwork."
      : previewRow?.sync === "setup"
        ? "Showing the solo face while the display is in Wi-Fi setup."
        : previewRow?.id && previewRow?.sync === "offline"
          ? "Last saved settings for this display."
          : draft.mode === "gif"
            ? "Drag to position. Use the arrow keys to nudge."
            : draft.mode === "usage"
              ? "Switch to a visual mode."
              : isGifs
                ? "Choose a clip to try it on this display."
                : "Tap or drag the glass to interact.";
  $("gif-position").hidden = draft.mode !== "gif";
  canvas.dataset.positionable = String(draft.mode === "gif");
  canvas.setAttribute(
    "aria-label",
    draft.mode === "gif"
      ? "Clip preview. Drag to position, or use arrow keys to nudge."
      : "Round display simulation. Tap or drag to interact; use Pulse for a keyboard-accessible reaction.",
  );
  $("play").textContent = previewPaused ? "Play preview" : "Pause preview";
  $("play").hidden = (isGifs && draft.mode !== "gif") || (!isGifs && draft.mode === "usage");
  renderControls();
  renderLibrary();
  for (const button of $("mode-list").children)
    button.setAttribute("aria-pressed", button.dataset.mode === draft.mode);
  renderStream();
  renderGifJobs(true);
  if (draft.mode === "gif") syncGifScale();
  window.paintSliders();
  if (data.device?.version === 2 && draft.mode === "gravity") {
    $("delivery-note").textContent =
      "To see the new Gravity glow on your screen, install the update in Display setup.";
  } else if (data.device?.version === 2 && draft.mode === "gif") {
    $("delivery-note").textContent +=
      " This display receives a resized clip when you send a new scale.";
  }
}
function showStatus(next) {
  const changedScope =
    !data || data.target !== next.target || data.previewSource !== next.previewSource;
  const changedFace =
    changedScope || draft.mode !== next.draft.mode || draft.asset !== next.draft.asset;
  if (
    pendingScope &&
    (pendingScope.destination !== next.target ||
      pendingScope.previewSource !== next.previewSource ||
      (pendingScope.editingAsset &&
        (pendingScope.editingAsset !== next.draft.asset || next.draft.mode !== "gif")))
  ) {
    pending = {};
    pendingScope = null;
    clearTimeout(timer);
    timer = null;
  }
  if (changedScope || data?.draft.paused !== next.draft.paused) {
    previewPaused =
      next.draft.paused || (changedScope && matchMedia("(prefers-reduced-motion: reduce)").matches);
  }
  if (changedFace) {
    gifDrag = null;
    previewEpoch++;
    lastRevision = -1;
    lastMode = "";
    pointer.touch = 0;
    tap = false;
    gifEditId = "";
    delete $("gif-library").dataset.signature;
    gifElapsed = 0;
    lastGifTime = performance.now();
    if (next.draft.mode !== "gif" || gifId !== next.draft.asset || !gif) {
      gif = null;
      gifId = "";
    }
    clear();
  }
  data = next;
  draft = { ...data.draft, ...pending };
  if (changedFace && draft.mode === "gif") {
    $("gif-x").value = draft.gifX ?? 0;
    $("gif-y").value = draft.gifY ?? 0;
  }
  render();
  if (changedFace && draft.mode === "gif") drawGif();
  if (draft.mode === "gif" && draft.asset !== gifId) void loadGif(draft.asset);
}
async function refresh() {
  const ticket = ++refreshId,
    epoch = editEpoch;
  try {
    const response = await fetch("/studio/status", { cache: "no-store" });
    if (!response.ok) throw Error("Orbit is reconnecting.");
    const next = await response.json();
    if (ticket === refreshId && epoch === editEpoch && !writes) showStatus(next);
  } catch (e) {
    if (ticket === refreshId) error(e.message);
  }
}
let deliveryAction = Promise.resolve();
function dispatch(action, useReturnedStatus = false) {
  const scope = editorScope();
  deliveryAction = deliveryAction
    .then(async () => {
      await flush();
      const result = await action(scope);
      error("");
      if (useReturnedStatus) {
        refreshId++;
        showStatus(result);
      } else await refresh();
    })
    .catch(async (e) => {
      await refresh();
      error(e.message);
    });
  return deliveryAction;
}
function choose(mode) {
  return dispatch((scope) => request("/studio/config", { mode, ...scope }));
}
function chooseGif(id) {
  return dispatch((scope) => request("/studio/config", { mode: "gif", asset: id, ...scope }));
}
for (let i = 1; i <= 6; i++) {
  const b = document.createElement("button");
  b.className = "mode-choice";
  b.dataset.mode = ids[i];
  const sample = document.createElement("canvas");
  sample.width = sample.height = 144;
  sample.setAttribute("aria-hidden", "true");
  b.append(sample, document.createTextNode(names[i]));
  b.setAttribute("aria-pressed", "false");
  b.onclick = () => choose(ids[i]);
  $("mode-list").append(b);
}
$("mode-list").hidden = isGifs;
async function drawSamples() {
  const response = await fetch("/studio/thumbnails");
  if (!response.ok) throw new Error("Missing thumbnails");
  const buffer = await response.arrayBuffer();
  const view = new DataView(buffer);
  let offset = 0;
  for (const sample of $("mode-list").querySelectorAll("canvas")) {
    const end = offset + 2 + 16 * view.getUint16(offset, true);
    const context = sample.getContext("2d");
    context.scale(sample.width / 466, sample.height / 466);
    drawOrbitFrame(context, buffer.slice(offset, end));
    offset = end;
  }
}
if (!isGifs) drawSamples().catch(() => {
  for (const sample of $("mode-list").querySelectorAll("canvas")) sample.hidden = true;
});
$("palette").onchange = () => {
  queue({ palette: Number($("palette").value), accent: 0 });
  $("accent").value = "#" + currentColor().toString(16).padStart(6, "0");
};
$("accent").oninput = () => queue({ accent: parseInt($("accent").value.slice(1), 16) });
$("reset-color").onclick = () => {
  queue({ accent: 0 });
  $("accent").value = "#" + currentColor().toString(16).padStart(6, "0");
};
$("reset-mode").onclick = async () => {
  try {
    previewPaused = false;
    queue({
      speed: 1,
      scale: 1,
      intensity: 1,
      ballSize: 1,
      gravity: 1,
      bounce: 0.78,
      detail: 0.5, form: 0.5, motion: 0.5,
      palette: 0,
      accent: 0,
      paused: false,
    });
    await flush();
    controlsMode = "";
    await refresh();
  } catch (e) {
    error(e.message);
  }
};
$("play").onclick = () => {
  previewPaused = !previewPaused;
  queue({ paused: previewPaused });
  $("play").textContent = previewPaused ? "Play preview" : "Pause preview";
};
function triggerPulse() {
  return dispatch((scope) => request("/studio/pulse", scope));
}
$("pulse").onclick = triggerPulse;
$("tilt").oninput = () => {
  pointer.gx = Number($("tilt").value);
  pointer.gy = 0.5 * Math.sqrt(1 - pointer.gx * pointer.gx);
};
function switchDestination(target) {
  switchingTarget = true;
  const workspace = document.querySelector(".studio-workspace");
  workspace.inert = true;
  $("destination").disabled = true;
  $("send").disabled = true;
  $("live").disabled = true;
  refreshId++;
  return dispatch((scope) => request("/studio/target", { target, ...scope }), true).finally(() => {
    switchingTarget = false;
    workspace.inert = false;
    $("destination").disabled = false;
    render();
  });
}
$("destination").onchange = () => switchDestination($("destination").value);
$("send").onclick = () => dispatch((scope) => request("/studio/send", scope));
$("live").onchange = () => {
  const enabled = $("live").checked;
  return dispatch((scope) => request("/studio/live", { enabled, ...scope }));
};
function position(event) {
  const r = canvas.getBoundingClientRect();
  pointer.x = Math.max(0, Math.min(465, ((event.clientX - r.left) * 466) / r.width));
  pointer.y = Math.max(0, Math.min(465, ((event.clientY - r.top) * 466) / r.height));
}
function setGifPosition(x, y) {
  if (draft.mode !== "gif") return;
  x = Math.max(-288, Math.min(288, Math.round(x)));
  y = Math.max(-288, Math.min(288, Math.round(y)));
  if (x === (draft.gifX ?? 0) && y === (draft.gifY ?? 0)) return;
  queue({ gifX: x, gifY: y }, "release");
  syncGifScale();
  drawGif();
}
function commitPosition() {
  if ("gifX" in pending || "gifY" in pending) flush().catch((e) => error(e.message));
}
function dragGif(event) {
  const d = gifDrag;
  if (!d || d.id !== event.pointerId) return;
  setGifPosition(
    d.x + ((event.clientX - d.clientX) * 192) / d.width,
    d.y + ((event.clientY - d.clientY) * 192) / d.height,
  );
}
canvas.onpointerdown = (e) => {
  if (e.isPrimary === false || e.button !== 0) return;
  if (draft.mode === "gif") {
    const r = canvas.getBoundingClientRect();
    if (!r.width || !r.height) return;
    canvas.focus({ preventScroll: true });
    gifDrag = {
      id: e.pointerId,
      clientX: e.clientX,
      clientY: e.clientY,
      width: r.width,
      height: r.height,
      x: draft.gifX ?? 0,
      y: draft.gifY ?? 0,
    };
  } else {
    position(e);
    pointer.touch = 1;
    downAt = performance.now();
    downPoint = [pointer.x, pointer.y];
  }
  canvas.setPointerCapture(e.pointerId);
};
canvas.onpointermove = (e) => {
  if (gifDrag) dragGif(e);
  else if (pointer.touch) position(e);
};
canvas.onpointerup = (e) => {
  if (gifDrag) {
    if (gifDrag.id === e.pointerId) {
      dragGif(e);
      gifDrag = null;
      commitPosition();
    }
    return;
  }
  if (!pointer.touch || !downPoint) return;
  position(e);
  pointer.touch = 0;
  if (
    performance.now() - downAt < 400 &&
    Math.hypot(pointer.x - downPoint[0], pointer.y - downPoint[1]) < 20
  ) {
    tap = true;
    triggerPulse();
  }
};
canvas.onlostpointercapture = canvas.onpointercancel = (e) => {
  pointer.touch = 0;
  if (gifDrag?.id === e.pointerId) {
    gifDrag = null;
    commitPosition();
  }
};
const gifNudges = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] };
canvas.onkeydown = (e) => {
  const nudge = gifNudges[e.key];
  if (draft.mode !== "gif" || !nudge || e.metaKey || e.ctrlKey || e.altKey) return;
  e.preventDefault();
  const step = e.shiftKey ? 10 : 1;
  setGifPosition((draft.gifX ?? 0) + nudge[0] * step, (draft.gifY ?? 0) + nudge[1] * step);
};
canvas.onkeyup = (e) => {
  if (gifNudges[e.key]) commitPosition();
};
canvas.onblur = commitPosition;
for (const [id, key] of [
  ["gif-x", "gifX"],
  ["gif-y", "gifY"],
]) {
  const field = $(id);
  field.oninput = () => {
    if (field.value === "" || !field.validity.valid) return;
    const v = field.valueAsNumber;
    setGifPosition(key === "gifX" ? v : (draft.gifX ?? 0), key === "gifY" ? v : (draft.gifY ?? 0));
  };
  field.onchange = () => {
    if (draft.mode !== "gif") return;
    if (Number.isFinite(field.valueAsNumber)) {
      const v = field.valueAsNumber;
      setGifPosition(
        key === "gifX" ? v : (draft.gifX ?? 0),
        key === "gifY" ? v : (draft.gifY ?? 0),
      );
    }
    field.value = draft[key] ?? 0;
    commitPosition();
  };
  field.onblur = () => {
    field.value = draft[key] ?? 0;
    commitPosition();
  };
  field.onkeydown = (e) => {
    if (e.key === "Enter") {
      e.preventDefault();
      field.blur();
    }
  };
}
$("gif-center").onclick = () => {
  setGifPosition(0, 0);
  commitPosition();
};
function clear() {
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, 466, 466);
}
function drawCommands(buffer) {
  drawOrbitFrame(ctx, buffer);
}
async function loadGif(id) {
  if (!id) return;
  const epoch = previewEpoch;
  gifId = id;
  gif = null;
  try {
    const response = await fetch("/asset/" + id);
    if (!response.ok) throw Error("The clip is still preparing.");
    const bytes = await response.arrayBuffer(),
      v = new DataView(bytes);
    if (gifId !== id || epoch !== previewEpoch) return;
    if (v.getUint32(0, true) !== 0x4742524f) throw Error("This clip preview could not be read.");
    const w = v.getUint16(4, true),
      h = v.getUint16(6, true),
      frames = v.getUint16(8, true),
      fps = v.getUint16(10, true);
    if (
      w !== 192 ||
      h !== 192 ||
      frames < 1 ||
      frames > 72 ||
      fps !== 12 ||
      bytes.byteLength !== 12 + w * h * 2 * frames
    )
      throw Error("Invalid clip preview.");
    const backing = document.createElement("canvas");
    backing.width = w;
    backing.height = h;
    gif = {
      bytes: v,
      w,
      h,
      frames,
      fps,
      image: ctx.createImageData(w, h),
      canvas: backing,
      context: backing.getContext("2d"),
      frame: -1,
    };
    gifElapsed = 0;
    lastGifTime = performance.now();
    lastRevision = -1;
    // WebKit can suspend animation callbacks while the Mac window is covered.
    if (draft.mode === "gif" && draft.asset === id) drawGif();
  } catch (e) {
    if (gifId === id && epoch === previewEpoch) {
      error(e.message);
      gifId = "";
    }
  }
}
function gifAxis(size, percent, shift) {
  const extent = size * percent;
  return Int16Array.from({ length: size }, (_, p) => {
    const u = extent + (2 * (p - shift) + 1 - size) * 100;
    return u < 0 || u >= 2 * extent ? -1 : Math.floor((u * size) / (2 * extent));
  });
}
function drawGif() {
  clear();
  if (!gif || draft.mode !== "gif") {
    ctx.fillStyle = "#a9b9dc";
    ctx.font = "16px OrbitDisplay";
    ctx.textAlign = "center";
    ctx.fillText(
      draft.mode === "gif"
        ? "Loading clip…"
        : data?.assets.length
          ? "Choose a clip to preview"
          : "Import a file to begin",
      233,
      233,
    );
    return;
  }
  const n = Math.floor((gifElapsed * gif.fps) / 1000) % gif.frames;
  const x = draft.gifX ?? 0,
    y = draft.gifY ?? 0,
    scale = draft.gifScale ?? 100;
  const positioned = x !== 0 || y !== 0;
  const placement = positioned ? [scale, x, y].join("/") : "center";
  if (gif.placement !== placement) {
    gif.placement = placement;
    gif.xMap = gifAxis(gif.w, positioned ? scale : 100, x);
    gif.yMap = gifAxis(gif.h, positioned ? scale : 100, y);
    gif.frame = -1;
  }
  if (n !== gif.frame) {
    const offset = 12 + n * gif.w * gif.h * 2,
      pixels = gif.image.data;
    let i = 0;
    for (const sy of gif.yMap) {
      for (const sx of gif.xMap) {
        const color =
          sx < 0 || sy < 0 ? 0 : gif.bytes.getUint16(offset + (sy * gif.w + sx) * 2, true);
        pixels[i++] = (((color >> 11) & 31) * 255) / 31;
        pixels[i++] = (((color >> 5) & 63) * 255) / 63;
        pixels[i++] = ((color & 31) * 255) / 31;
        pixels[i++] = 255;
      }
    }
    gif.context.putImageData(gif.image, 0, 0);
    gif.frame = n;
  }
  const side = positioned ? canvas.width : (canvas.width * scale) / 100;
  const origin = (canvas.width - side) / 2;
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(gif.canvas, origin, origin, side, side);
}
function syncGifScale() {
  const rate = draft.gifSpeed ?? 100;
  const asset = data?.assets?.find((a) => a.id === draft.asset);
  const fps = ((asset?.fps ?? 12) * rate) / 100;
  if (asset) {
    const positioned = Boolean(draft.gifX || draft.gifY);
    const samePlacement =
      data.draft?.asset === draft.asset &&
      ["gifScale", "gifX", "gifY"].every((k) => data.draft[k] === draft[k]);
    const displayed = samePlacement
      ? (data.deliveries || []).filter(
          (row) => row.device?.asset === row.previewAsset && row.device?.gifLoad,
        )
      : [];
    const bytes = positioned ? displayed[0]?.device.gifLoad.wireBytes : asset.wireBytes;
    const size =
      bytes >= 1000000 ? (bytes / 1000000).toFixed(2) + " MB" : Math.ceil(bytes / 1000) + " KB";
    const saved = displayed.filter((row) => row.device.gifLoad.cached);
    const cacheLabel =
      saved.length === 2
        ? "Cached on both displays"
        : saved.length
          ? "Cached on " + saved[0].name.toLowerCase()
          : "";
    $("gif-info").textContent = [
      asset.frames + " frames",
      asset.duration.toFixed(1) + "s",
      bytes ? size + " transfer" : "",
      cacheLabel,
    ]
      .filter(Boolean)
      .join(" · ");
  }
  $("gif-speed").value = rate;
  $("gif-speed-value").textContent = rate / 100 + "× · " + fps + " fps";
  $("gif-speed").setAttribute(
    "aria-valuetext",
    rate / 100 + " times speed, " + fps + " frames per second",
  );
  $("gif-speed-reset").disabled = rate === 100;
  const size = draft.gifScale ?? 100;
  $("gif-scale").value = size;
  $("gif-scale").setAttribute("aria-valuetext", size + "%");
  $("gif-scale-value").textContent = size + "%";
  $("gif-scale-reset").disabled = size === 100;
  for (const [id, key] of [
    ["gif-x", "gifX"],
    ["gif-y", "gifY"],
  ]) {
    if (document.activeElement !== $(id)) $(id).value = draft[key] ?? 0;
  }
  $("gif-center").disabled = !(draft.gifX || draft.gifY);
}
function changeGifScale(size) {
  if (draft.mode !== "gif") return;
  const timing =
    draft.gifX || draft.gifY
      ? "release"
      : data?.live && data?.device?.version === 2
        ? "debounce"
        : "soon";
  queue({ gifScale: size }, timing);
  syncGifScale();
  drawGif();
}
$("gif-scale").oninput = () => changeGifScale(Number($("gif-scale").value));
$("gif-scale").onchange = () => flush().catch((e) => error(e.message));
$("gif-scale-reset").onclick = () => {
  changeGifScale(100);
  flush().catch((e) => error(e.message));
};
function changeGifSpeed(percent) {
  if (draft.mode !== "gif") return;
  queue({ gifSpeed: percent });
  syncGifScale();
}
$("gif-speed").oninput = () => changeGifSpeed(Number($("gif-speed").value));
$("gif-speed").onchange = () => flush().catch((e) => error(e.message));
$("gif-speed-reset").onclick = () => {
  changeGifSpeed(100);
  flush().catch((e) => error(e.message));
};
let lastDraw = 0,
  lastRevision = -1;
document.addEventListener("visibilitychange", () => {
  lastGifTime = performance.now();
  if (!document.hidden) lastRevision = -1;
});
async function frame(now) {
  requestAnimationFrame(frame);
  if (!previewPaused && !document.hidden && draft.mode === "gif" && gif) {
    gifElapsed += (Math.max(0, now - lastGifTime) * (draft.gifSpeed ?? 100)) / 100;
  }
  lastGifTime = now;
  if (!data || switchingTarget || document.hidden || now - lastDraw < 50 || frameBusy) return;
  if (previewPaused && lastMode === draft.mode && lastRevision === draft.revision) return;
  lastDraw = now;
  lastMode = draft.mode;
  lastRevision = draft.revision;
  if (draft.mode === "gif") {
    drawGif();
    return;
  }
  const mode = draft.mode,
    epoch = previewEpoch,
    revision = draft.revision;
  frameBusy = true;
  try {
    const q = new URLSearchParams({
      ...pointer,
      destination: data.target,
      pulse: tap ? 1 : 0,
      freeze: previewPaused ? 1 : 0,
    });
    if (data.previewSource) q.set("previewSource", data.previewSource);
    tap = false;
    const response = await fetch("/studio/frame?" + q);
    if (response.ok) {
      const buffer = await response.arrayBuffer();
      if (
        !switchingTarget &&
        previewEpoch === epoch &&
        draft.mode === mode &&
        draft.revision === revision
      )
        drawCommands(buffer);
    }
  } catch {
  } finally {
    frameBusy = false;
  }
}
function rememberImport(batch) {
  try {
    if (batch) sessionStorage.setItem(importStorageKey, JSON.stringify(batch));
    else sessionStorage.removeItem(importStorageKey);
  } catch {}
}
function renderGifJobs(fresh = false) {
  if (!data) return;
  const working = data.job.state === "working";
  const results = new Map((data.gifResults || []).map((job) => [job.id, job]));
  const ready = new Set(data.assets.map((asset) => asset.id));
  const batch = importBatch || [];
  let changed = false;
  for (const item of batch) {
    if (!item.id || item.done || item.error) continue;
    const result = results.get(item.id);
    if (result?.state === "error") item.error = result.message;
    else if (ready.has(item.id)) item.done = true;
    else if (fresh && !uploadingGifs && !working)
      item.error = "Import was interrupted. Choose this file again.";
    else continue;
    changed = true;
  }
  const added = batch.filter((item) => item.done).length;
  const failed = batch.filter((item) => item.error);
  const pendingCount = batch.length - added - failed.length;
  if (changed) rememberImport(pendingCount ? batch : null);
  let message = data.job.message || "";
  if (batch.length) {
    if (pendingCount)
      message =
        "Importing clips · " + (added + failed.length) + " of " + batch.length + " processed";
    else
      message =
        added +
        (added === 1 ? " clip added" : " clips added") +
        (failed.length ? " · " + failed.length + " failed" : "");
  }
  const status = $("gif-job");
  if (status.textContent !== message) status.textContent = message;
  const problems = $("gif-failures");
  const signature = JSON.stringify(failed.map((item) => [item.name, item.error]));
  if (problems.dataset.signature !== signature) {
    problems.replaceChildren(
      ...failed.map((item) => {
        const line = document.createElement("li");
        line.textContent = item.name + " — " + item.error;
        return line;
      }),
    );
    problems.dataset.signature = signature;
    problems.hidden = !failed.length;
  }
  const busy = uploadingGifs || pendingCount > 0 || working;
  $("import-gif").disabled = busy;
  $("prepare-gif").disabled = busy;
  if (!fresh || !pendingJob) return;
  const job = pendingJob,
    result = results.get(job.id);
  if (!ready.has(job.id) && !result) return;
  pendingJob = null;
  if (result?.state === "error") {
    if (!batch.length) error(result.message);
    return;
  }
  if (
    job.target === data.target &&
    job.previewSource === data.previewSource &&
    job.source === draft.asset &&
    job.mode === draft.mode
  ) {
    dispatch(async () => {
      if (
        !switchingTarget &&
        job.target === data.target &&
        job.previewSource === data.previewSource &&
        job.source === draft.asset &&
        job.mode === draft.mode
      )
        await request("/studio/config", {
          mode: "gif",
          asset: job.id,
          destination: job.target,
          previewSource: job.previewSource,
        });
    });
  }
}
$("import-gif").onclick = () => $("gif-file").click();
$("gif-file").onchange = async (event) => {
  const files = Array.from(event.target.files);
  event.target.value = "";
  if (!files.length || uploadingGifs || !data) return;
  const selection = {
    source: draft.asset,
    mode: draft.mode,
    target: data.target,
    previewSource: data.previewSource,
  };
  const batch = files.map((file) => ({ name: file.name }));
  importBatch = batch;
  uploadingGifs = true;
  rememberImport(batch);
  error("");
  renderGifJobs();
  try {
    for (const [index, file] of files.entries()) {
      const item = batch[index];
      try {
        if (file.size > 64 * 1024 * 1024) throw Error("Choose a file up to 64 MB.");
        const response = await fetch("/studio/import", {
          method: "POST",
          headers: {
            "Content-Type": "application/octet-stream",
            "X-Orbit-Studio": "1",
            "X-Orbit-Filename": encodeURIComponent(file.name),
          },
          body: file,
        });
        const result = await response.json();
        if (!response.ok) throw Error(result.error || "Could not import this clip.");
        item.id = result.id;
        if (files.length === 1) pendingJob = { ...selection, id: item.id };
      } catch (e) {
        item.error = e.message;
      }
      rememberImport(batch);
    }
  } finally {
    uploadingGifs = false;
    if (batch.every((item) => item.error || item.done)) rememberImport(null);
    await refresh();
  }
};
function updateTrimLabels() {
  $("start-value").textContent = Number($("gif-start").value).toFixed(1) + "s";
  $("duration-value").textContent =
    Number($("gif-duration").value).toFixed(2).replace(/0$/, "") + "s";
}
$("gif-start").oninput = () => {
  const asset = data.assets.find((a) => a.id === draft.asset);
  if (asset)
    $("gif-duration").max = Math.min(6, asset.sourceDuration - Number($("gif-start").value));
  updateTrimLabels();
};
$("gif-duration").oninput = updateTrimLabels;
$("prepare-gif").onclick = async () => {
  const source = draft.asset,
    mode = draft.mode,
    scope = editorScope();
  try {
    await flush();
    const job = await request("/studio/edit-gif", {
      id: source,
      start: Number($("gif-start").value),
      duration: Number($("gif-duration").value),
      fit: $("gif-fit").value,
      ...scope,
    });
    importBatch = null;
    rememberImport(null);
    pendingJob = {
      id: job.id,
      source,
      mode,
      target: scope.destination,
      previewSource: scope.previewSource,
    };
    error("");
    await refresh();
  } catch (e) {
    error(e.message);
  }
};
function renderStream() {
  const video = data.video,
    active = video.active;
  const asset = data.assets.find((item) => item.id === draft.asset && item.kind === "video");
  const show = active || (asset && draft.mode === "gif");
  $("stream-tools").hidden = !show;
  if (!show) return;
  const ready = data.deliveries.every(
    (row) =>
      row.device?.version >= 10 &&
      row.device.connection === "wifi" &&
      Date.now() / 1000 - row.device.at < 5,
  );
  $("stream").textContent = active ? "Stop stream" : "Stream video";
  $("stream").disabled = !active && (!ready || data.live || switchingTarget);
  $("stream-state").textContent = active
    ? video.message +
      " · " +
      Math.floor(video.elapsed) +
      "s / " +
      Math.ceil(video.duration) +
      "s · " +
      video.receiving +
      " of " +
      video.targets.length +
      " requesting frames"
    : !ready
      ? "Use direct Wi-Fi and firmware 10 to stream a full video."
      : data.live
        ? "Turn off Live edits to stream a video."
        : video.message ||
          "Play the full video once with Fit or Fill. Trim, position, scale and speed apply to Send only.";
  if (active) {
    $("sync-state").textContent = "Streaming video";
    $("editing-status").textContent = "Preview shows the loop. Send or Live ends the stream.";
  }
}
$("stream").onclick = () => {
  const enabled = !data.video.active,
    asset = draft.asset;
  $("stream").disabled = true;
  return dispatch((scope) => request("/studio/stream", { enabled, asset, ...scope }));
};
refresh();
setInterval(() => {
  if (!switchingTarget) refresh();
}, 1000);
requestAnimationFrame(frame);
