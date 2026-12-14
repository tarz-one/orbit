"use strict";
const $ = id => document.getElementById(id);
const catalog=JSON.parse($("catalog").textContent);
const starters=new Map(catalog.map(item=>[item.id,item]));
for(const item of catalog) {
  const option=new Option(item.title,item.id);
  $("examples").insertBefore(option,$("examples").lastElementChild);
  const button=document.createElement("button"),preview=new Image();
  const label=document.createElement("strong"),hintText=document.createElement("span");
  const type=document.createElement("small");
  preview.src="data:image/png;base64,"+item.preview;preview.alt="";
  label.textContent=item.title;
  type.textContent=item.standalone?"Offline":"Stream";
  hintText.textContent=item.author==="Orbit" ? item.hint : item.hint+" · "+item.author;
  button.append(preview,label,type,hintText);
  button.onclick=()=>{$("examples").value=item.id;$("library").close();choose();};
  $("shelf").append(button);
}
$("examples").value="swarm";
$("collection").onclick=()=>$("library").showModal();
$("close-library").onclick=()=>$("library").close();
$("copy-gallery").onclick=async()=>{
  const url="https://github.com/tarz-one/orbit/tree/main/gallery";
  try {await navigator.clipboard.writeText(url);$("copy-gallery").textContent="Link copied";}
  catch {$("share-text").textContent=url;}
};
let checker, checkTimer, eligible=false, pending=null, submitting=false;
function cancelCheck() {
  if(checker) checker.terminate();
  checker=null; clearTimeout(checkTimer);eligible=false;
  $("capability").textContent="";
}
function checkOffline() {
  cancelCheck();
  const source=$("editor").value;
  if($("data").checked || starters.get($("examples").value)?.standalone===false) {
    $("capability").textContent="Local data needs Stream sketch.";
    return;
  }
  if(new TextEncoder().encode(source).length>16350) {
    $("capability").textContent="Over 16 KB · Stream only";
    return;
  }
  const test=new Worker("/sketch-worker.js");
  checker=test;
  function done(ok,error) {
    if(test!==checker)return;
    cancelCheck();eligible=ok;
    $("capability").textContent=ok ? "Offline compatible" : "Stream only · "+String(error||"Sketch check failed").slice(0,130);
    update();
  }
  $("capability").textContent="Checking display support…";
  test.onmessage=({data})=>done(data?.ok===true,data?.error);
  test.onerror=()=>done(false);
  checkTimer=setTimeout(()=>done(false,"Sketch took too long"),1800);
  test.postMessage({source,check:true});
}
function installState() {
  const rows=status?.deliveries?.filter(r=>r.id)||[];
  const offline=rows.some(r=>r.sync==="offline");
  const anyOld=rows.some(r=>!r.device || r.device.version<12 || !r.device.standalone);
  const anyBusy=rows.some(r=>["queued","confirm","testing"].includes(r.install?.phase));
  $("usb").disabled=!!(session || submitting || !eligible || !worker || !frames || paused ||
    $("data").checked || status?.live || status?.video.active);
  $("install").hidden=!rows.length;
  $("stream").hidden=!session && !status?.targets.length;
  $("install").disabled=!!(session || submitting || offline || anyOld || anyBusy || !eligible || !worker || !frames || paused ||
      !rows.length || $("data").checked || status.live || status.video.active);
  $("install").title="Save the running sketch to the selected display. Confirm by tapping its screen.";
  if(session || !rows.length){$("install-status").textContent="";return;}
  if(pending && (pending.target!==status.target || Date.now()>pending.until))pending=null;
  let message="",error=false;
  const latest=rows.filter(r=>!pending || pending.id===r.install?.id);
  const n=latest.filter(r=>r.install?.phase==="running").length;
  if(offline) {
    message="Waiting for a direct Wi-Fi connection to the selected displays.";
  } else if(pending && n===pending.count) {
    message="Installed on "+n+" display"+(n===1?"":"s")+". You can close Orbit.";
    pending=null;
  } else if(latest.some(r=>["expired","failed","storage"].includes(r.install?.phase))) {
    const partial=n ? n+" of "+rows.length+" installed. " : "";
    const phase=latest.find(r=>["expired","failed","storage"].includes(r.install?.phase)).install.phase;
    message=partial+({expired:"Approval expired. Install again to retry.",failed:"The display stopped the sketch. Check its code or stream it.",storage:"The display could not save this sketch. Check free space."})[phase];
    error=true;
  } else if(anyBusy || pending) {
    const id=pending?.id || latest.find(r=>r.install?.id && r.install.phase!=="running")?.install.id;
    if(latest.some(r=>r.install?.phase==="testing") && !latest.some(r=>r.install?.phase==="confirm")) {
      message="Testing the sketch on the display…";
    } else if(id) {
      message="Match "+id.slice(0,6)+" on "+(rows.length===1?"the display":"each display")+", then tap the center to save. This replaces the installed sketch.";
      if(rows.length>1)message+=" "+n+" of "+rows.length+" installed.";
    }
  } else if(anyOld) message="Update to firmware 12 in Displays to install.";
  else if(status.live || status.video.active)message="Stop Live or streaming to install.";
  else if(n)message="Standalone sketch on "+n+" display"+(n===1?"":"s")+". Hold the glass for 3 seconds to exit.";
  const match=/^Match ([a-f0-9]{6})(.*)$/.exec(message);
  if(match) {
    const code=document.createElement("b");code.textContent=match[1];
    $("install-status").replaceChildren("Match ",code,match[2]);
  } else $("install-status").textContent=message;
  $("install-status").dataset.error=error;
}
$("install").onclick=async()=>{
  if($("install").disabled)return;
  const selection=scope();
  submitting=true;update();
  try {
    const result=await post("sketch/install",{...selection,source:$("editor").value});
    pending={...result,target:selection.destination,until:Date.now()+68000};
    await refresh();
  } catch(e){hint(e.message,true);}
  finally {submitting=false;update();}
};
const ctx = $("art").getContext("2d"), tiny = document.createElement("canvas");
tiny.width = tiny.height = 192;
const small = tiny.getContext("2d", {willReadFrequently:true});
const pointer = {x:96, y:96, pressed:false, tap:false};
const key = "orbit.sketch.draft";
let worker, timeout, next, started, last, paused = false, pausedAt = 0, frames = 0;
let session = "", sending = false, lastSent = 0, remote = null, taps, status, feed = {};
function hint(text, error = false) {
  $("hint").textContent = text;
  $("hint").dataset.error = error;
}
async function post(route, body, token = "") {
  const binary = body instanceof Uint8Array;
  const response = await fetch("/studio/" + route, {method:"POST", headers:{
    "X-Orbit-Studio":"1", "X-Orbit-Sketch":token,
    "Content-Type":binary ? "application/octet-stream" : "application/json"
  }, body:binary ? body : JSON.stringify(body), keepalive:route === "sketch/stop"});
  const result = await response.json();
  if (!response.ok) throw Error(result.error || "Orbit could not start this sketch.");
  return result;
}
function update() {
  $("stream").textContent = session ? "Stop stream" : "Stream sketch";
  $("stream").disabled = !session && !(frames && worker && !paused && status?.targets.length);
  $("target").disabled = !!session || submitting;
  installState();
  $("pause").disabled = !worker;
  $("pause").textContent = paused ? "Resume" : "Pause";
}
function stopStream() {
  if (session) post("sketch/stop", {}, session).catch(() => {});
  session = ""; remote = taps = null;
  $("connection").textContent = "Local preview";
  $("install-status").textContent="";
  update();
}
function unload() {
  cancelCheck();
  if (worker) worker.terminate();
  worker = null; frames = 0; paused = false;
  clearTimeout(timeout); clearTimeout(next);
  stopStream();
}
function fail(error) {
  unload(); hint(error.message || String(error), true);
}
async function sendFrame(token) {
  sending = true;
  try {
    small.drawImage($("art"), 0, 0, 192, 192);
    const rgba = small.getImageData(0,0,192,192).data, out = new Uint8Array(192*192*2);
    for (let i=0,j=0;i<rgba.length;i+=4) {
      const v = ((rgba[i] & 248)<<8) | ((rgba[i+1] & 252)<<3) | (rgba[i+2]>>3);
      out[j++]=v & 255; out[j++]=v>>8;
    }
    const result = await post("sketch/frame",out,token);
    if (session !== token) return;
    remote = result.input;
    if (remote) {
      remote.x *= 191; remote.y *= 191;
      remote.tap = taps != null && taps !== remote.taps;
      taps = remote.taps;
    }
    $("connection").textContent = result.receiving ?
      "Streaming to " + result.receiving + (result.receiving===1 ? " display" : " displays") :
      "Waiting for the display…";
  } catch (error) {
    if (session === token) { stopStream(); hint(error.message,true); }
  } finally { sending = false; }
}
function tick() {
  if (!worker || paused) return;
  const now=performance.now();
  const source = remote && !pointer.pressed && !pointer.tap && (remote.pressed || remote.tap) ? remote : pointer;
  worker.postMessage({input:{x:source.x,y:source.y,pressed:source.pressed,tap:source.tap,
    tiltX:remote?.tiltX ?? 0, tiltY:remote?.tiltY ?? 0,
    time:(now-started)/1000,dt:Math.min(.1,(now-last)/1000),data:$("data").checked ? feed : {}}});
  pointer.tap = false;
  if (remote) remote.tap = false;
  last=now;
  timeout=setTimeout(()=>fail("Sketch took too long. Check loops, then run again."),1800);
}
function run() {
  unload();
  try {
    worker = new Worker("/sketch-worker.js");
    const active=worker;
    worker.onerror = e=>{ if (worker===active) fail(e.message || "Sketch worker unavailable."); };
    worker.onmessage = ({data})=>{
      if (active!==worker) return;
      clearTimeout(timeout);
      if (!(data instanceof ArrayBuffer) || data.byteLength!==384*384*4)
        return fail(String(data?.error || "Invalid sketch frame").slice(0,260));
      ctx.putImageData(new ImageData(new Uint8ClampedArray(data),384,384),0,0);
      if (!frames++) {checkOffline();hint("Running locally. Edit the code and choose Run to restart."); update();}
      const now=performance.now();
      if (session && !sending && now-lastSent>=98) {lastSent=now;sendFrame(session);}
      next=setTimeout(tick, Math.max(1,33-(now-last)));
    };
    worker.postMessage({source:$("editor").value});
    started=last=performance.now(); tick();
  } catch (error) {fail(error);}
}
function restore() {
  try {return localStorage.getItem(key);} catch {return null;}
}
function save() {
  try {
    localStorage.setItem(key,$("editor").value);
    $("examples").lastElementChild.hidden = false;
    $("examples").value = "draft";
    $("save-state").textContent="Draft saved locally";
  } catch {$("save-state").textContent="Copy to keep your edits";}
}
function load(name,code) {
  unload();
  $("editor").value=code;
  $("code-title").textContent=name;
  $("data").checked=false;feed={};
  $("gesture").textContent = name==="Fireflies" ? "Drag to gather the swarm. Tap to scatter it." :
    name==="Usage meter" ? "Tap to change the demo, or connect local data." : "Tap or drag to interact.";
  ctx.clearRect(0,0,384,384);
  hint("Review the code first. Only run sketches you trust.");
}
function choose() {
  if ($("examples").selectedIndex === -1) return;
  const example=$("examples").value;
  load($("examples").selectedOptions[0].textContent, starters.get(example)?.source ?? restore() ?? "");
  $("save-state").textContent=example==="draft" ? "Saved locally" : "Starter sketch";
  if (example!=="draft") {
    $("gesture").textContent=starters.get(example).hint;
    run();
  }
}
$("examples").lastElementChild.hidden = restore()===null;
$("examples").onchange=choose;
$("editor").oninput=()=>{if(worker) unload(); save();hint("Ready to run. Only run sketches you trust.");};
$("open").onclick=()=>$("source").click();
async function imported(file) {
  if (!file) return;
  if (!/\.(js|txt)$/i.test(file.name) || file.size>65536) return hint("Choose a .js or .txt file up to 64 KB.",true);
  try {
    load(file.name,await file.text());
    $("examples").selectedIndex = -1;
    $("save-state").textContent="Imported · edit to save a draft";
  } catch(e){hint(e.message,true);}
}
$("source").onchange=async e=>{await imported(e.target.files[0]);e.target.value="";};
document.addEventListener("dragover",e=>e.preventDefault());
document.addEventListener("drop",e=>{e.preventDefault();imported(e.dataTransfer.files[0]);});
$("copy").onclick=async()=>{
  try {await navigator.clipboard.writeText($("editor").value);hint("Code copied. Save it as a .js file to share.");}
  catch {$("editor").focus();$("editor").select();hint("Code selected. Use Copy to save it.");}
};
$("run").onclick=run;
$("pause").onclick=()=>{
  paused=!paused;
  if(paused){pausedAt=performance.now();clearTimeout(next);stopStream();}
  else {last=performance.now();started+=last-pausedAt;clearTimeout(next);tick();}
  update();
};
function locate(e) {
  const bounds=$("art").getBoundingClientRect();
  pointer.x=Math.min(191,Math.max(0,(e.clientX-bounds.left)*192/bounds.width));
  pointer.y=Math.min(191,Math.max(0,(e.clientY-bounds.top)*192/bounds.height));
}
$("art").onpointerdown=e=>{locate(e);pointer.pressed=pointer.tap=true;$("art").setPointerCapture(e.pointerId);};
$("art").onpointermove=e=>{if(pointer.pressed)locate(e);};
$("art").onlostpointercapture=()=>{pointer.pressed=false;};
$("tap").onclick=()=>Object.assign(pointer,{x:96,y:96,tap:true});
function scope(){return {destination:status.target,previewSource:status.previewSource};}
async function refresh() {
  try {
    if ($("data").checked) feed=(await post("sketch/read",{})).data;
    if (session || document.activeElement===$("target")) return;
    status=await (await fetch("/studio/status")).json();
    $("target").replaceChildren(...status.targets.map(row=>new Option(row.name,row.id)));
    $("target").value=status.target;
    $("target").hidden=!status.targets.length;
    $("connection").textContent=status.targets.length ? "Local preview" : "Use USB for offline sketches · Pair for streaming";
    if(!status.targets.length)$("install-status").textContent="";
    update();
  } catch(e){hint(e.message,true);}
}
$("data").onchange=()=>{feed={};if(worker && frames)checkOffline();update();refresh();};
$("target").onchange=async()=>{
  try {await post("target",{...scope(),target:$("target").value}); $("target").blur(); await refresh();}
  catch(e){hint(e.message,true);}
};
$("stream").onclick=async()=>{
  if(session) return stopStream();
  const current=worker;
  $("stream").disabled=true;
  try {
    const result=await post("sketch/start",scope());
    if(current!==worker || paused) return post("sketch/stop",{},result.session);
    session=result.session;
    hint(result.interactive ? "Touch and tilt on your first display control the sketch." : "Firmware 10 shows the sketch. Update to 11 for touch and tilt.");
  } catch(e){hint(e.message,true);}
  finally {update();}
};
window.addEventListener("pagehide",unload);
window.addEventListener("pageshow",e=>{if(e.persisted)choose();});
choose(); refresh(); setInterval(refresh,1400);

// The native dialog keeps the editor and destination fixed throughout an offer.
{
  const dialog=$("usb-dialog"), port=$("usb-port"), send=$("usb-send"), close=$("usb-close");
  let checked, busy=false, generation=0;
  function message(text,error=false) {
    $("usb-message").textContent=text;
    $("usb-message").dataset.error=error;
  }
  function lock(active) {
    busy=active;
    port.disabled=active || !port.options.length;
    $("usb-refresh").disabled=active;
    send.disabled=active || !port.value || $("usb").disabled;
  }
  function reset() {
    checked=null;
    $("usb-code").textContent="";
    send.textContent="Check display";
    message("Check the selected port before sending your sketch.");
  }
  async function scan() {
    reset();
    port.replaceChildren();
    lock(true);
    close.disabled=true;
    message("Looking for USB displays…");
    try {
      const response=await fetch("/firmware/status",{cache:"no-store"});
      if (!response.ok) throw Error("Could not check USB. Try again.");
      const info=await response.json();
      if (info.ports.length>1) port.add(new Option("Choose one display…",""));
      for (const p of info.ports) port.add(new Option(p.name+" · "+p.port.split("usbmodem").pop(),p.port));
      if (port.options.length) reset();
      else message(info.state==="working" ? "Wait for flashing to finish, then refresh." : "No display found. Connect a USB data cable, then refresh.");
    } catch(e) { message(e.message,true); }
    finally { close.disabled=false; lock(false); }
  }
  $("usb").onclick=()=>{if (!busy) { dialog.showModal(); scan(); }};
  dialog.oncancel=e=>{if (close.disabled) e.preventDefault();};
  close.onclick=()=>dialog.close();
  dialog.onclose=()=>{generation++;reset();send.hidden=false;lock(false);};
  port.onchange=()=>{reset();lock(false);};
  $("usb-refresh").onclick=scan;
  send.onclick=async()=>{
    if (busy || !port.value || $("usb").disabled) return;
    const target={port:port.value};
    const seq=++generation;
    lock(true);
    close.disabled=true;
    try {
      if (!checked) {
        message("Checking Orbit firmware…");
        const result=await post("usb/status",target);
        if (result.setup) throw Error("Hold the glass for 3 seconds to leave Wi-Fi setup, then check again.");
        if (["confirm","testing"].includes(result.phase)) throw Error("Finish the previous install on the display first.");
        checked=result.device;
        send.textContent="Send sketch";
        message("Firmware "+result.firmware+" · "+(result.panel||"Connected")+". Ready to send “"+$("code-title").textContent+"”.");
        return;
      }
      target.device=checked;
      message("Sending sketch… Keep USB connected.");
      const {id}=await post("usb/install",{...target,source:$("editor").value});
      close.disabled=false;
      send.hidden=true;
      $("usb-code").textContent=id.slice(0,6);
      message("If this code matches the glass, tap the center within 45 seconds.");
      const until=Date.now()+60000;
      while (Date.now()<until) {
        await new Promise(resolve=>setTimeout(resolve,650));
        if (generation!==seq) return;
        const state=await post("usb/status",target);
        if (generation!==seq) return;
        if (state.id!==id) throw Error("The install stopped. Check the display and try again.");
        if (state.phase==="confirm") continue;
        $("usb-code").textContent="";
        if (state.phase==="testing") {message("Testing on the display…");continue;}
        if (state.phase==="running") {
          message("Running on the display. You can close Orbit. Keep the display powered. Hold the glass for 3 seconds to exit.");
          send.hidden=true;
          return;
        }
        throw Error(({expired:"Approval expired. Send again when ready.",storage:"The display could not save this sketch.",
          failed:"The sketch stopped. If you flashed before Studio 0.13.2, update the firmware in Displays. Otherwise try a smaller sketch or stream it."})[state.phase] || "Install stopped. Check the display.");
      }
      throw Error("No final reply. Check the display before retrying.");
    } catch(e) { if (generation===seq) {send.hidden=false;reset();message(e.message,true);} }
    finally { if (generation===seq) {close.disabled=false;lock(false);} }
  };
}

// Fit the circular logical surface inside a proposed panel. Pointer coordinates
// are calculated from the canvas bounds, including when letterboxed.
{
  const rim=document.querySelector(".rim"), glass=rim.querySelector(".glass");
  function size() {
    const rect=$("shape").value==="rect";
    $("ph").hidden=$("by").hidden=!rect;
    const w=$("pw").valueAsNumber,h=rect ? $("ph").valueAsNumber : w;
    if (![w,h].every(n=>Number.isInteger(n) && n>=64 && n<=4096)) {
      $("fit").textContent="Enter whole pixels from 64 to 4096.";return;
    }
    const d=Math.min(w,h);
    rim.classList.toggle("custom",rect);
    rim.style.width=rect ? "min(94%, "+(50*w/h)+"vh, 470px)" : "";
    glass.style.aspectRatio=w+" / "+h;
    $("art").style.width=(100*d/w)+"%";
    $("fit").textContent=d+" px circle · "+Math.floor((w-d)/2)+" px left · "+Math.floor((h-d)/2)+" px top";
  }
  for (const id of ["shape","pw","ph"]) $(id).oninput=size;
  $("reset-size").onclick=()=>{$("shape").value="round";$("pw").value=$("ph").value="466";size();};
  size();
}
