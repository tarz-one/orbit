"""Run the exact inline controller with Node.js. No browser, packages or network."""
from pathlib import Path
from shutil import which
import subprocess


def check():
    node = which("node")
    if not node:
        raise SystemExit("Tests need Node.js 18+ on PATH. The demo only needs a browser.")
    html = Path(__file__).with_name("index.html").read_text(encoding="utf-8")
    if html.count('<script id="engine">') != 1:
        raise SystemExit("Missing or duplicate engine")
    core = html.split('<script id="engine">', 1)[1].split("</script>", 1)[0]
    result = subprocess.run([node, "--input-type=commonjs", "-"],
                            input=(core + TESTS).encode("utf-8"), timeout=30)
    raise SystemExit(result.returncode)


TESTS = r"""
const assert = require("node:assert/strict");
assert.deepEqual(touch(1,-12,500),{side:1,x:0,y:255,age:0});
assert.equal(phase(18400),0);
const wave=touch(0,233,160);
const near=resonance(0,.5,wave);
const far=resonance(0,.5,{...wave,age:1300});
assert.equal(near.length,13);
assert.ok(near[0].every((p,i)=>i===0 || p.x>near[0][i-1].x));
assert.ok(near[0].find(p=>p.spark>.9).x<466);
assert.ok(far[0].find(p=>p.spark>.5).x>550);
assert.deepEqual(resonance(0,.5,{...wave,age:3600}),resonance(0,.5,null));
for(const side of [0,1]){
  const pulse=touch(side,233,100);
  assert.equal(totality(side,0,pulse).flare[0].x,side?153:313);
  pulse.age=1680;
  const other=totality(1-side,0,pulse);
  assert.equal(other.flare.at(-1).x,side?313:153);
  assert.ok(other.react>0);
  pulse.age=3600;
  assert.equal(totality(side,0,pulse).flare.length,0);
}
// Integer display coordinates from the original C++ drawing commands.
const pulse={age:1240,side:0,x:128,y:88};
const strings=resonance(1520,.5,pulse);
assert.deepEqual([[0,1],[5,16],[2,38],[12,56]].map(([j,i])=>Math.round(strings[j][i].y)),
  [151,332,137,230]);
const flare=totality(1,1520,pulse).flare.at(-1);
assert.deepEqual([Math.round(flare.x),Math.round(flare.y)],[51,155]);
const fixture=new Gravity();
fixture.kick(121,235);
for(let i=0;i<12;i++)fixture.step(1/60,.24,.45,{x:210,y:200});
assert.deepEqual(fixture.balls.map(p=>[Math.round(p.x+233),Math.round(p.y+233)]),[
 [349,258],[285,301],[348,143],[337,323],[241,171],[383,196],[262,379],[257,72],
 [391,304],[169,374],[357,109],[311,401],[146,68],[428,221],[173,418],[274,43],
 [392,367],[62,240],[400,123],[253,425]]);
function trial(){
  const g=new Gravity(),untouched=new Gravity();
  assert.equal(g.balls.length,20);
  const first=g.balls[0];
  g.kick(first.x+233,first.y+233);
  assert.ok(first.vx>500);
  assert.deepEqual(untouched.balls,new Gravity().balls);
  for(let i=0;i<300;i++){
    if(i%47===0)g.kick(44+i,175);
    g.step(i%5===0?.18:.016,Math.sin(i/40),.65,i%3?{x:i,y:314}:null);
    for(const p of g.balls){
      assert.ok(Math.hypot(p.x,p.y)+p.r<=218.00001);
      assert.ok(Number.isFinite(p.vx+p.vy));
    }
  }
  return g.balls;
}
assert.deepEqual(trial(),trial());
const a={x:0,y:0,r:10,vx:80,vy:0,inv:1/100}, b={x:28,y:0,r:20,vx:-40,vy:0,inv:1/400};
collide(a,b,.78);
assert.ok(a.vx<0 && b.vx>0 && b.x-a.x>29.98);
assert.ok(Math.abs(a.vx*100+b.vx*400+8000)<1e-7);
console.log("Orbit PASS - propagation, both flare directions, C++ fixtures, collisions and replay");
"""


if __name__ == "__main__":
    check()
