(() => {
  const $ = id => document.getElementById(id);
  const port = $("firmware-port"), model = $("firmware-board"), status = $("firmware-status");
  const panel = $("firmware-confirm"), confirm = $("firmware-model"), risk = $("experimental-risk");
  let boards = [], busy = false, running = false, chosen;
  const profile = () => boards.find(b => b.model === model.value);
  function controls() {
    const locked = busy || running;
    port.disabled = locked || !port.value;
    model.disabled = locked || !boards.length;
    $("firmware-refresh").disabled = locked;
    $("firmware-update").disabled = locked || !port.value || !profile()?.available;
    $("usb-check").disabled = $("usb-setup").disabled = locked || !port.value;
    $("firmware-progress").hidden = !running;
    $("firmware-install").disabled = locked || !chosen || !confirm.checked ||
      (profile()?.experimental && !risk.checked);
  }
  function cancel() {
    chosen = null;
    panel.hidden = true;
    confirm.checked = risk.checked = false;
    const board = profile();
    $("board-note").dataset.risk = !!board?.experimental;
    $("board-note").textContent = !board ? "Use only an exact match. Leave other models unplugged." :
      board.experimental ? "Experimental · USB power only. Untested on hardware. Excludes the 1.75C." :
      "Hardware tested · CO5300 revision. Excludes the 1.43C.";
    controls();
  }
  async function post(route, data) {
    const response = await fetch(route, {method:"POST",
      headers:{"Content-Type":"application/json","X-Orbit-Studio":"1"},body:JSON.stringify(data)});
    const result = await response.json();
    if (!response.ok) throw Error(result.error);
    return result;
  }
  async function refresh() {
    if (busy) return;
    busy = true;
    cancel();
    try {
      const response = await fetch("/firmware/status", {cache:"no-store"});
      if (!response.ok) throw Error();
      const d = await response.json();
      running = d.state === "working";
      const before = port.value, selection = model.value;
      boards = d.boards;
      model.replaceChildren(new Option("Choose exact model…", ""));
      for (const b of boards) {
        const option = new Option(b.model + (b.experimental ? " · Experimental" : " · Tested"), b.model);
        option.disabled = !b.available;
        model.add(option);
      }
      if (boards.some(b => b.model === selection && b.available)) model.value = selection;
      port.replaceChildren(...d.ports.map(p => new Option(p.name + " · " + p.port.split("usbmodem").pop(), p.port)));
      if (!d.ports.length) port.add(new Option(running ? "Updating…" : "No USB display found", ""));
      if (d.ports.some(p => p.port === before)) port.value = before;
      status.textContent = d.state === "idle" && d.available ?
        (port.value ? "Test existing Orbit firmware or choose a model to flash." : "Plug in a display, then choose Check USB.") : d.message;
    } catch {
      port.replaceChildren(new Option("USB unavailable", ""));
      status.textContent = "Could not check USB. Try again.";
    } finally {
      busy = false;
      cancel();
    }
  }
  $("firmware-refresh").onclick = refresh;
  port.onchange = () => {status.textContent = "Ready to test this connection."; cancel();};
  model.onchange = $("firmware-cancel").onclick = cancel;
  $("firmware-update").onclick = () => {
    if (!port.value || busy || running || !profile()?.available) return;
    chosen = {port:port.value, model:model.value};
    $("firmware-device").textContent = chosen.port;
    $("exact-model").textContent = chosen.model;
    $("risk-label").hidden = !profile().experimental;
    panel.hidden = false;
    confirm.focus();
  };
  confirm.onchange = risk.onchange = controls;
  $("firmware-install").onclick = async () => {
    if ($("firmware-install").disabled || chosen?.port !== port.value || chosen.model !== model.value) return;
    busy = true;
    controls();
    try {
      await post("/firmware/update", {...chosen, experimental:risk.checked, confirm:"replace-display-firmware"});
      running = true;
    } catch (e) { status.textContent = e.message; }
    finally { busy = false; cancel(); if (running) refresh(); }
  };
  async function check(setup) {
    if (busy || running || !port.value) return;
    busy = true;
    cancel();
    status.textContent = "Checking Orbit firmware…";
    try {
      const target = {port:port.value};
      const result = await post("/studio/usb/status", target);
      if (setup) {
        await post("/studio/usb/setup", {...target, device:result.device});
        status.textContent = "Wi-Fi setup is open. Follow the instructions on the glass.";
      } else {
        status.textContent = "Orbit firmware " + result.firmware + " · " + (result.panel || "USB connected") +
          (result.setup ? " · Hold the glass for 3 seconds to leave setup." : " · Ready for USB sketches.");
      }
    } catch (e) { status.textContent = e.message; }
    finally { busy = false; controls(); }
  }
  $("usb-check").onclick = () => check(false);
  $("usb-setup").onclick = () => check(true);
  document.querySelectorAll("[data-form]").forEach(button => button.onclick = async () => {
    const url = "https://github.com/tarz-one/orbit/issues/new?template=" + button.dataset.form + ".yml";
    try { await navigator.clipboard.writeText(url); $("board-link").textContent = "GitHub link copied. Paste it in your browser."; }
    catch { $("board-link").textContent = url; }
  });
  refresh();
  setInterval(() => { if (running) refresh(); }, 2000);
})();
