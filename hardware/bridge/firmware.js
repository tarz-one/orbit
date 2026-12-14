(() => {
  const $ = (id) => document.getElementById(id);
  const port = $("firmware-port"),
    status = $("firmware-status"),
    panel = $("firmware-confirm");
  const confirm = $("firmware-model"),
    install = $("firmware-install");
  let busy = false,
    scanning = false,
    running = false,
    chosen = "";
  function cancel() {
    chosen = "";
    panel.hidden = true;
    confirm.checked = false;
    install.disabled = true;
  }
  async function refresh() {
    if (busy || scanning) return;
    scanning = true;
    $("firmware-refresh").disabled = true;
    try {
      const r = await fetch("/firmware/status", { cache: "no-store" });
      if (!r.ok) throw Error();
      const d = await r.json();
      running = d.state === "working";
      $("firmware-progress").hidden = !running;
      const previous = port.value;
      port.replaceChildren(
        ...d.ports.map((p) => new Option(p.name + " · " + p.port.split("usbmodem").pop(), p.port)),
      );
      if (!d.ports.length) port.add(new Option(running ? "Updating…" : "No USB display found", ""));
      if (d.ports.some((p) => p.port === previous)) port.value = previous;
      if (chosen !== port.value || running) cancel();
      status.textContent =
        d.ports.length && d.state === "idle" && d.available
          ? "Check the model printed on your board before flashing."
          : d.message;
      port.disabled = running || !d.ports.length;
      $("firmware-update").disabled = running || !d.available || !port.value;
    } catch {
      status.textContent = "Could not check USB. Try again.";
    } finally {
      scanning = false;
      $("firmware-refresh").disabled = running;
    }
  }
  $("firmware-refresh").onclick = refresh;
  port.onchange = cancel;
  $("firmware-update").onclick = () => {
    if (!port.value || busy || running || scanning) return;
    chosen = port.value;
    $("firmware-device").textContent = chosen;
    panel.hidden = false;
    confirm.focus();
  };
  $("firmware-cancel").onclick = cancel;
  confirm.onchange = () => {
    install.disabled = !confirm.checked;
  };
  install.onclick = async () => {
    if (busy || running || !confirm.checked || !chosen || chosen !== port.value) return;
    busy = true;
    install.disabled = true;
    try {
      const response = await fetch("/firmware/update", {
        method: "POST",
        headers: { "Content-Type": "application/json", "X-Orbit-Studio": "1" },
        body: JSON.stringify({
          port: chosen,
          model: "ESP32-S3-Touch-AMOLED-1.43",
          confirm: "replace-display-firmware",
        }),
      });
      const result = await response.json();
      if (!response.ok) throw Error(result.error);
      running = true;
    } catch (err) {
      status.textContent = err.message;
    } finally {
      busy = false;
      cancel();
      if (running) refresh();
    }
  };
  refresh();
  setInterval(() => {
    if (running) refresh();
  }, 2000);
})();
