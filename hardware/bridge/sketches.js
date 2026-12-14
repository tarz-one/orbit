"use strict";
const $ = id => document.getElementById(id);
const starters = {
  swarm: `// Drag the light. Tap to release a wave.
const {time, x, y, pressed, tap, tiltX, tiltY} = input;
if (tap) state.start = time;
const wave = Math.exp(-3 * (time - (state.start ?? -10)));
ctx.globalCompositeOperation = "lighter";
for (let i = 0; i < 138; i++) {
  const a = i * 2.4 + time * .46;
  const r = Math.sqrt(i / 138) * (pressed ? 48 : 79)
    + wave * 60 + 9 * Math.sin(4 * a - time * 3);
  const u = (pressed ? x : 96 + tiltX * 42) + r * Math.cos(a);
  const v = (pressed ? y : 96 + tiltY * 42) + r * Math.sin(a);
  ctx.fillStyle = "hsl(" + (190 + i * .74) + ",95%,65%)";
  for (const size of [5, 1.6]) {
    ctx.globalAlpha = size > 2 ? .09 : .96;
    ctx.beginPath();
    ctx.arc(u, v, size, 0, 2 * Math.PI);
    ctx.fill();
  }
}`,
  meter: `// Connect your own tracker with Local data.
// Post {data: {value: 72, label: "REMAINING"}} from a script.
const {tap, data, time} = input;
if (tap) state.demo = ((state.demo ?? 62) + 10) % 101;
const value = Math.max(0, Math.min(100,
  Number(data.value ?? state.demo ?? 62)));
for (let i = 0; i < 100; i++) {
  const a = i * .062832 - Math.PI / 2;
  ctx.strokeStyle = i < value
    ? "hsl(" + (169 + i) + ",90%,68%)" : "#202738";
  ctx.lineWidth = 3;
  ctx.beginPath();
  for (const r of [69, i % 10 ? 78 : 84])
    ctx.lineTo(96 + r * Math.cos(a), 96 + r * Math.sin(a));
  ctx.stroke();
}
ctx.fillStyle = "white";
ctx.textAlign = "center";
ctx.font = "bold 35px sans-serif";
ctx.fillText(Math.round(value) + "%", 96, 100);
ctx.font = "10px monospace";
ctx.fillStyle = "#9eb2db";
ctx.fillText(String(data.label ?? "DEMO").slice(0, 16), 96, 122);`,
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
  $("target").disabled = !!session;
  $("pause").disabled = !worker;
  $("pause").textContent = paused ? "Resume" : "Pause";
}
function stopStream() {
  if (session) post("sketch/stop", {}, session).catch(() => {});
  session = ""; remote = taps = null;
  $("connection").textContent = "Local preview";
  update();
}
function unload() {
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
      if (!frames++) {hint("Running locally. Edit the code and choose Run to restart."); update();}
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
  load($("examples").selectedOptions[0].textContent, starters[example] ?? restore() ?? "");
  $("save-state").textContent=example==="draft" ? "Saved locally" : "Starter sketch";
  if (example!=="draft") run();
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
    $("connection").textContent=status.targets.length ? "Local preview" : "Connect a display to stream";
    update();
  } catch(e){hint(e.message,true);}
}
$("data").onchange=()=>{feed={};refresh();};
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
