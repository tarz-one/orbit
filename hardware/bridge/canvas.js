(() => {
  const el = (id) => document.getElementById(id);
  const sides = ["left", "right"];
  const contexts = sides.map((side) =>
    el(side + "-dial")
      .querySelector("canvas")
      .getContext("2d"),
  );
  const works = [
    {
      title: "Comet relay",
      hint: "Tap either sky to send the comet across the gap.",
      verb: "Launch the comet",
      color: "#8ab5ff",
    },
    {
      title: "Murmuration",
      hint: "Tap near the flock. The birds scatter around your fingertip, then fold back together.",
      verb: "Startle the flock",
      knob: "Flock size",
      color: "#8ee7ce",
    },
    {
      title: "Resonance",
      hint: "Pluck high or low on the glass. The strings carry the wave into the other circle.",
      verb: "Pluck the strings",
      knob: "Tension",
      color: "#c3a3ff",
    },
    {
      title: "Totality",
      hint: "Tap either eclipse to send a flare across the gap. Watch the other sun bloom.",
      verb: "Send a solar flare",
      knob: "Corona",
      color: "#ffb37d",
    },
  ];
  const choices = [...document.querySelectorAll("[data-work]")];
  let state = null,
    near = true,
    paused = matchMedia("(prefers-reduced-motion: reduce)").matches;
  let phase = 600,
    stamp = performance.now(),
    drawing = false,
    edited = false,
    busy = false;
  let work = 0,
    clock = 9900,
    age = 3600,
    source = 0,
    touchX = 128,
    touchY = 128;
  let pendingSend = false,
    sending = false,
    forceDraw = true,
    editId = 0,
    statusId = 0,
    liveTimer = 0;
  let alignSession = null,
    alignBusy = false,
    alignTimer = 0,
    alignQueue = Promise.resolve(),
    alignOrder = false;
  let sharePair = null;
  const note = (text) => {
    el("note").textContent = text;
  };
  async function api(path, data) {
    const options =
      data === undefined
        ? {}
        : {
            method: "POST",
            headers: { "Content-Type": "application/json", "X-Orbit-Studio": "1" },
            body: JSON.stringify(data),
          };
    const response = await fetch(path, options),
      value = await response.json();
    if (!response.ok) throw Error(value.error || "Orbit could not reach the display.");
    return value;
  }
  const linked = () => !!(state?.left && state?.right);
  function showWork(id) {
    if (work !== id) age = 3600;
    work = id;
    const art = works[id];
    choices.forEach((button, i) => button.setAttribute("aria-pressed", String(i === id)));
    document.querySelector(".canvas-page").style.setProperty("--art-color", art.color);
    el("work-title").textContent = art.title;
    el("art-hint").textContent = art.hint;
    el("tuning-row").hidden = !art.knob;
    el("tuning-name").textContent = art.knob || "";
    sides.forEach((side) =>
      el(side + "-dial").setAttribute("aria-label", art.verb + " on the " + side + " preview"),
    );
    geometry();
  }
  function updateDelivery() {
    const lead = state?.devices.find((d) => d.mac === state.left);
    const old = lead && (lead.version < 6 || (lead.fresh && lead.peerWork < 0));
    const needsGallery = !!old && (work !== 0 || Number(el("tuning").value) !== state.tuning);
    const faces = (state?.devices || []).filter(
      (d) => d.mac === state.left || d.mac === state.right,
    );
    const solo = faces.filter((d) => d.version >= 8 && d.face !== undefined && d.face !== 8);
    const confirmed =
      lead?.joined &&
      lead.mode === state.mode &&
      lead.gap === state.gap &&
      (lead.version < 8 || (faces.length === 2 && faces.every((d) => d.face === 8))) &&
      (lead.version < 6
        ? state.work === 0
        : lead.artRevision === state.artRevision &&
          lead.work === state.work &&
          lead.peerWork === state.work &&
          lead.tuning === state.tuning &&
          lead.peerTuning === state.tuning);
    el("send").disabled = !linked() || needsGallery;
    el("live").disabled = !linked() || needsGallery || !state?.mode;
    el("send").textContent = state?.mode ? "Send to displays" : "Pair & send artwork";
    el("pair-mode").disabled = busy || sending || !linked() || !!alignSession;
    el("pair-mode").checked = !!state?.mode;
    el("range-row").hidden = !state?.mode;
    if (el("live").disabled) el("live").checked = false;
    el("work-help").hidden = !(state?.mode && lead?.version >= 6 && lead?.peerWork >= 0);
    el("delivery").textContent = !linked()
      ? "Preview locally until both displays are assigned."
      : needsGallery
        ? "Preview on this Mac. Update both displays to send this artwork."
        : edited
          ? el("live").checked
            ? "Sending your edit…"
            : "Preview only. Send when you’re ready."
          : confirmed
            ? "Both displays are showing " + works[state.work].title + "."
            : state.mode === 0
              ? "Independent mode. Each display keeps its own face."
              : solo.length
                ? "Send to displays to return " +
                  (solo.length === 2 ? "both screens" : "the solo screen") +
                  " to " +
                  works[state.work].title +
                  "."
                : "Waiting for the displays to confirm the canvas.";
  }
  function renderStatus(value) {
    state = value;
    sides.forEach((side, index) => {
      const slot = state.swapped ? 1 - index : index;
      const mac = state[sides[slot]],
        other = state[sides[1 - slot]];
      const seen = state.devices.find((d) => d.mac === mac);
      const relay = state.devices.find((d) => d.mac === other && d.fresh && d.peer === mac);
      el(side + "-name").textContent =
        (index ? "Right" : "Left") + " display" + (mac ? " · " + mac.slice(-4).toUpperCase() : "");
      el(side + "-state").textContent = !mac
        ? "Awaiting USB assignment"
        : seen?.connection
          ? (seen.connection === "wifi" ? "Direct Wi-Fi" : "Via partner") +
            (seen.guide
              ? " · Alignment guide"
              : seen.face === 8
                ? " · Shared artwork"
                : " · Independent face")
          : seen
            ? seen.fresh
              ? (seen.joined ? "Canvas joined" : "Peer in range") + " · " + seen.rssi + " dBm"
              : "Online · waiting for peer"
            : relay
              ? (relay.joined ? "Canvas joined" : "Peer in range") + " · heard by partner"
              : "Assigned · awaiting radio report";
      const motion = seen?.motion || relay?.peerMotion;
      const refs = [
        "Waiting for motion sensor",
        "Flat · initial heading",
        "Gyro tracking",
        "Gravity aligned",
      ];
      el(side + "-motion").textContent = motion
        ? refs[motion.source] + (motion.source ? " · " + Math.round(motion.degrees) + "°" : "")
        : "";
    });
    el("motion-help").hidden =
      (!state.mode && !alignSession) || !state.devices.some((d) => d.motion || d.peerMotion);
    const left = state.devices.find((d) => d.mac === state.left);
    const wifi = state.homeWifi,
      awaiting = wifi === "connecting";
    el("home-wifi").hidden = !linked() || wifi === "independent";
    if (
      sharePair &&
      (sharePair.from !== state.left ||
        sharePair.to !== state.right ||
        awaiting ||
        wifi === "independent")
    )
      sharePair = null;
    el("wifi-confirm").hidden = !sharePair;
    el("share-wifi").hidden = !!sharePair || awaiting;
    el("share-wifi").disabled = !["ready", "expired"].includes(wifi);
    el("wifi-progress").textContent = awaiting
      ? "Waiting for the companion to join home Wi-Fi…"
      : wifi === "expired"
        ? "The one-time transfer expired. You can start a new one."
        : wifi === "waiting"
          ? "Wi-Fi sharing is available when both updated displays are nearby."
          : "";
    const guideBoard = left || state.usb.find((d) => d.mac === state.left);
    el("align").disabled =
      alignBusy || !!alignSession || !linked() || !guideBoard?.fresh || !guideBoard?.peerAlignment;
    el("gap").max = guideBoard?.peerAlignment || (!guideBoard && state.gap > 140) ? 255 : 140;
    if (alignSession && left)
      el("align-feedback").textContent =
        left.guide && left.peerGuide && left.peerAligned
          ? "Both displays confirm the guides."
          : "Waiting for both displays to show the guides…";
    const needsUpdate = left && (!left.layout || (left.fresh && !left.peerLayout));
    el("swap").disabled =
      busy || !!alignSession || !linked() || !!needsUpdate || state.pendingSwap != null;
    el("link-info").textContent = !linked()
      ? "Assign each display once over USB. Either one can then run on external power."
      : needsUpdate
        ? "Update both displays to enable swipe and Swap sides."
        : state.pendingSwap != null
          ? "Waiting for the displays to confirm their new order…"
          : !state.mode
            ? "Choose either screen in GIFs or Modes. Pair for shared artwork to use both as one canvas."
            : "After moving the displays, swipe on either one toward its partner to set the order.";
    if (!edited) {
      const id = state.work ?? 0,
        tuning = state.tuning ?? 50;
      if (
        work !== id ||
        Number(el("tuning").value) !== tuning ||
        (state.mode && Number(el("mode").value) !== state.mode) ||
        Number(el("gap").value) !== state.gap
      ) {
        el("tuning").value = tuning;
        if (state.mode) el("mode").value = String(state.mode);
        el("gap").value = state.gap;
        showWork(id);
      }
    }
    updateDelivery();
    const select = el("usb"),
      selected = select.value;
    if (JSON.stringify(state.usb.map((d) => [d.port, d.mac, d.side])) !== select.dataset.list) {
      select.dataset.list = JSON.stringify(state.usb.map((d) => [d.port, d.mac, d.side]));
      select.replaceChildren(
        ...state.usb.map(
          (d) =>
            new Option(
              d.mac ? "Orbit · " + d.mac.slice(-4).toUpperCase() : "ESP32 · update required",
              d.port,
            ),
        ),
      );
      if ([...select.options].some((o) => o.value === selected)) select.value = selected;
    }
    el("usb-tools").hidden = !state.usb.length;
    usbButtons();
  }
  function usbButtons() {
    const d = state?.usb.find((u) => u.port === el("usb").value);
    for (const side of sides)
      el("assign-" + side).disabled =
        busy ||
        !d?.mac ||
        state?.[sides[1 - sides.indexOf(side)]] === d.mac ||
        !!(state?.[side] && state[side] !== d.mac);
    el("remove").disabled = busy || !d?.mac || d.side < 0;
  }
  function geometry() {
    window.paintSliders();
    const gap = Number(el("gap").value);
    el("gap-value").textContent = gap + " px";
    const tuning = Number(el("tuning").value);
    el("tuning-value").textContent =
      work === 1 ? 48 + Math.floor((78 * tuning) / 100) + " birds" : tuning + "%";
    el("tuning").setAttribute("aria-valuetext", el("tuning-value").textContent);
    el("world").style.setProperty("--world-gap", (100 * gap) / (932 + gap) + "%");
    forceDraw = true;
  }
  async function sync() {
    if (document.hidden || busy || sending) return;
    const id = ++statusId;
    try {
      const result = await api("/canvas/status");
      if (id === statusId && !sending && !busy) renderStatus(result);
    } catch (e) {
      note(e.message);
    }
  }
  async function send() {
    clearTimeout(liveTimer);
    if (el("send").disabled || !linked()) return;
    pendingSend = true;
    if (sending) return;
    sending = true;
    ++statusId;
    try {
      while (pendingSend) {
        pendingSend = false;
        const id = editId,
          request = {
            mode: Number(el("mode").value),
            gap: Number(el("gap").value),
            work,
            tuning: Number(el("tuning").value),
          };
        const v = await api("/studio/canvas/apply", request);
        if (id === editId) edited = false;
        if (!pendingSend) renderStatus(v);
      }
    } catch (e) {
      note(e.message);
    } finally {
      sending = false;
    }
  }
  function change(immediate) {
    ++editId;
    edited = true;
    geometry();
    updateDelivery();
    clearTimeout(liveTimer);
    if (el("live").checked) {
      if (immediate) send();
      else liveTimer = setTimeout(send, 180);
    }
  }
  function choose(id) {
    if (work !== id) {
      showWork(id);
      change(true);
    }
  }
  choices.forEach((button, i) => {
    button.onclick = () => choose(i);
  });
  for (const input of [el("gap"), el("tuning")]) {
    input.oninput = () => change(false);
    input.onchange = () => change(true);
  }
  el("mode").onchange = () => change(true);
  el("pair-mode").onchange = async () => {
    const enabled = el("pair-mode").checked;
    clearTimeout(liveTimer);
    busy = true;
    ++statusId;
    el("pair-mode").disabled = true;
    if (!enabled) el("live").checked = false;
    try {
      const next = await api("/studio/canvas/pair-mode", { enabled });
      edited = false;
      renderStatus(next);
    } catch (e) {
      note(e.message);
    } finally {
      busy = false;
      await sync();
    }
  };
  el("share-wifi").onclick = () => {
    sharePair = { from: state.left, to: state.right };
    el("wifi-prompt").textContent =
      "Share the saved Wi-Fi name and password directly from display " +
      state.left.slice(-4).toUpperCase() +
      " to " +
      state.right.slice(-4).toUpperCase() +
      " once?";
    renderStatus(state);
  };
  el("wifi-cancel").onclick = () => {
    sharePair = null;
    renderStatus(state);
  };
  el("wifi-allow").onclick = async () => {
    if (!sharePair) return;
    el("wifi-allow").disabled = true;
    try {
      await api("/studio/canvas/share-wifi", { ...sharePair, confirm: "share-home-wifi-once" });
      sharePair = null;
      await sync();
    } catch (e) {
      note(e.message);
    } finally {
      el("wifi-allow").disabled = false;
    }
  };
  el("send").onclick = send;
  el("live").onchange = () => {
    if (el("live").checked) send();
    else clearTimeout(liveTimer);
  };
  function proximity(value) {
    near = value;
    el("near").setAttribute("aria-pressed", String(value));
    el("apart").setAttribute("aria-pressed", String(!value));
    forceDraw = true;
  }
  el("near").onclick = () => proximity(true);
  el("apart").onclick = () => proximity(false);
  const alignSliders = ["angle-left", "angle-right", "height", "align-gap"];
  function alignValues() {
    const [left, right, shift, gap] = alignSliders.map((id) => Number(el(id).value));
    return { a: alignOrder ? right : left, b: alignOrder ? left : right, shift, gap };
  }
  function alignLabels() {
    window.paintSliders();
    for (const side of sides) {
      const id = "angle-" + side,
        txt = (Number(el(id).value) / 10).toFixed(1) + "°";
      el(id + "-value").textContent = txt;
      el(id).setAttribute("aria-valuetext", txt);
    }
    const h = Number(el("height").value),
      g = Number(el("align-gap").value);
    el("height-value").textContent = h ? Math.abs(h) + " px " + (h > 0 ? "down" : "up") : "0 px";
    el("height").setAttribute("aria-valuetext", el("height-value").textContent);
    el("align-gap-value").textContent = g + " px";
  }
  function closeGuide() {
    clearTimeout(alignTimer);
    alignSession = null;
    alignBusy = false;
    el("alignment-controls").hidden = true;
    el("align").setAttribute("aria-expanded", "false");
    el("align-save").disabled = false;
    el("align-cancel").disabled = false;
    sync();
  }
  function guideRequest(action) {
    if (!alignSession) return Promise.resolve();
    const session = alignSession,
      values = alignValues();
    alignQueue = alignQueue
      .then(async () => {
        if (session !== alignSession) return;
        const result = await api("/studio/canvas/align", { action, session, ...values });
        if (!result.session) {
          if (action === "save") {
            el("gap").value = result.values.gap;
            geometry();
          }
          closeGuide();
          el("align").focus();
        }
      })
      .catch((error) => {
        note(error.message);
        if (error.message.includes("session ended")) closeGuide();
        alignBusy = false;
        el("align-save").disabled = false;
        el("align-cancel").disabled = false;
      });
    return alignQueue;
  }
  el("align").onclick = async () => {
    if (alignBusy || alignSession) return;
    alignBusy = true;
    el("align").disabled = true;
    try {
      const result = await api("/studio/canvas/align", { action: "start" });
      alignSession = result.session;
      alignOrder = state.swapped;
      const v = result.values;
      el("angle-left").value = alignOrder ? v.b : v.a;
      el("angle-right").value = alignOrder ? v.a : v.b;
      el("height").value = v.shift;
      el("align-gap").value = v.gap;
      alignLabels();
      el("alignment-controls").hidden = false;
      el("align").setAttribute("aria-expanded", "true");
      el("align-feedback").textContent = "Showing the guides on both displays…";
      el("angle-left").focus();
      el("alignment-controls").scrollIntoView({ block: "nearest" });
      note("");
    } catch (error) {
      note(error.message);
    } finally {
      alignBusy = false;
    }
  };
  for (const id of alignSliders) {
    el(id).oninput = () => {
      alignLabels();
      clearTimeout(alignTimer);
      alignTimer = setTimeout(() => guideRequest("adjust"), 100);
    };
    el(id).onchange = () => {
      clearTimeout(alignTimer);
      guideRequest("adjust");
    };
  }
  for (const action of ["save", "cancel"])
    el("align-" + action).onclick = () => {
      clearTimeout(alignTimer);
      alignBusy = true;
      el("align-save").disabled = true;
      el("align-cancel").disabled = true;
      guideRequest(action);
    };
  setInterval(() => {
    if (alignSession && !alignBusy && !document.hidden) guideRequest("keep");
  }, 3500);
  function launch(i, x = 128, y = 128) {
    source = i;
    touchX = x;
    touchY = y;
    phase = i * 2300;
    age = paused ? 550 : 0;
    stamp = performance.now();
    forceDraw = true;
  }
  sides.forEach((side, i) => {
    const dial = el(side + "-dial");
    let start = null;
    dial.onpointerdown = (e) => {
      if (e.button !== 0) return;
      start = { x: e.clientX, y: e.clientY };
      dial.setPointerCapture(e.pointerId);
    };
    dial.onpointercancel = () => {
      start = null;
    };
    dial.onpointerup = (e) => {
      if (!start) return;
      const dx = e.clientX - start.x,
        dy = e.clientY - start.y;
      start = null;
      if (Math.abs(dy) > dial.clientWidth * 0.2 && Math.abs(dy) > Math.abs(dx) * 1.3)
        choose((work + (dy < 0 ? 1 : 3)) % 4);
      else if (Math.abs(dx) > dial.clientWidth * 0.14 && Math.abs(dx) > Math.abs(dy) * 1.3)
        launch(dx < 0 ? 1 : 0);
      else if (Math.hypot(dx, dy) < dial.clientWidth * 0.08) {
        const rect = dial.getBoundingClientRect();
        const coord = (n) => Math.round(Math.max(0, Math.min(1, n)) * 255);
        launch(
          i,
          coord((e.clientX - rect.left) / rect.width),
          coord((e.clientY - rect.top) / rect.height),
        );
      }
    };
    dial.onclick = (e) => {
      if (e.detail === 0) launch(i);
    };
  });
  function pauseText() {
    el("pause").textContent = paused ? "Play preview" : "Pause preview";
  }
  el("pause").onclick = () => {
    paused = !paused;
    stamp = performance.now();
    pauseText();
  };
  async function hardware(action, extra = {}) {
    if (busy) return;
    busy = true;
    usbButtons();
    el("find").disabled = true;
    note(action === "scan" ? "Looking for Orbit displays on USB…" : "Waiting for the USB display…");
    try {
      const v = await api("/studio/canvas/" + action, extra);
      renderStatus(v);
      note(
        action === "scan"
          ? v.usb.length
            ? "Choose the side this USB display will occupy."
            : "Connect a display with a USB data cable, then try again."
          : action === "remove"
            ? "Assignment removed."
            : "The display confirmed its side.",
      );
    } catch (e) {
      note(e.message);
    } finally {
      busy = false;
      el("find").disabled = false;
      usbButtons();
    }
  }
  el("find").onclick = () => hardware("scan");
  el("swap").onclick = async () => {
    if (!linked() || busy) return;
    busy = true;
    el("swap").disabled = true;
    usbButtons();
    note("");
    try {
      renderStatus(await api("/studio/canvas/swap", { swapped: !state.swapped }));
    } catch (e) {
      note(e.message);
    } finally {
      busy = false;
      if (state) renderStatus(state);
    }
  };
  el("usb").onchange = usbButtons;
  for (const side of sides)
    el("assign-" + side).onclick = () => {
      const d = state.usb.find((u) => u.port === el("usb").value);
      if (d) hardware("assign", { side, port: d.port, mac: d.mac });
    };
  el("remove").onclick = () => {
    const d = state.usb.find((u) => u.port === el("usb").value);
    if (d) hardware("remove", { port: d.port, mac: d.mac });
  };
  async function frame(now) {
    requestAnimationFrame(frame);
    if (document.hidden || drawing || (!forceDraw && paused) || (!forceDraw && now - stamp < 32))
      return;
    if (!paused) {
      const elapsed = Math.max(0, now - stamp);
      phase = (phase + elapsed) % 4600;
      clock = (clock + elapsed) % 18400;
      age = Math.min(3600, age + elapsed);
    }
    stamp = now;
    drawing = true;
    forceDraw = false;
    try {
      const merged = (near || el("mode").value === "2") && el("mode").value !== "0";
      const query = new URLSearchParams({
        phase: Math.floor(phase),
        gap: el("gap").value,
        near: Number(merged),
        work,
        tuning: el("tuning").value,
        clock: Math.floor(clock),
        age: Math.floor(age),
        from: source,
        x: touchX,
        y: touchY,
      });
      const response = await fetch("/canvas/frame?" + query);
      if (!response.ok) throw Error("The shared preview could not draw.");
      const b = await response.arrayBuffer(),
        v = new DataView(b);
      if (forceDraw) return;
      let offset = 0;
      for (const ctx of contexts) {
        const len = 2 + 16 * v.getUint16(offset, true);
        drawOrbitFrame(ctx, b.slice(offset, offset + len));
        offset += len;
      }
    } catch (e) {
      note(e.message);
      paused = true;
      pauseText();
    } finally {
      drawing = false;
    }
  }
  document.addEventListener("visibilitychange", () => {
    stamp = performance.now();
    if (!document.hidden) {
      forceDraw = true;
      sync();
    }
  });
  pauseText();
  showWork(0);
  sync();
  setInterval(sync, 1500);
  requestAnimationFrame(frame);
})();
