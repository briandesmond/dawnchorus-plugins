/* Runs inside a product's ui.html (seabed/tools/inpage), for resize.py.

   Drags the window through a list of sizes -- forward, back, and in a
   scrambled order -- the way a host resizes it, and checks after every step:

   - the chassis fits the window and is centred on it, at the scale
     min(w / designW, h / designH);
   - a second resize at the same size changes nothing (no layout that feeds
     on its own previous result, which is how a window starts to shimmer);
   - every size lays out exactly the same however it was reached (no state
     carried from the size before).

   input: { sizes: [[w, h], ...] }. Returns "OK n" or one line per failure. */
function harness(input){
  const stage = document.getElementById("stage") || document.body;
  const plugin = document.getElementById("plugin");
  const all = [...plugin.querySelectorAll("*")];
  const r2 = v => Math.round(v * 100) / 100;
  const root = document.documentElement.style;

  function go(w, h){
    stage.style.width = w + "px"; stage.style.height = h + "px";
    window.dispatchEvent(new Event("resize"));
  }
  function snapshot(){
    const parts = [plugin.style.transform, plugin.style.zoom, plugin.style.left, plugin.style.top,
                   root.getPropertyValue("--gap"), root.getPropertyValue("--pad"),
                   root.getPropertyValue("--hair")];
    for (const el of all){
      const b = el.getBoundingClientRect();
      parts.push(r2(b.left) + "," + r2(b.top) + "," + r2(b.width) + "," + r2(b.height));
    }
    return parts.join("|");
  }
  function firstDiff(a, b){
    const x = a.split("|"), y = b.split("|");
    for (let i = 0; i < x.length; i++) if (x[i] !== y[i]) {
      const el = i < 6 ? ["transform","left","top","--gap","--pad","--hair"][i]
                       : (all[i - 6].id || all[i - 6].className || all[i - 6].tagName);
      return String(el) + ": " + x[i] + " vs " + y[i];
    }
    return "length " + x.length + " vs " + y.length;
  }

  const seq = input.sizes.slice();
  const order = seq.concat(seq.slice().reverse());
  // A fixed scramble, so a failure repeats.
  let s = 12345;
  const shuffled = seq.slice();
  for (let i = shuffled.length - 1; i > 0; i--){
    s = (s * 1103515245 + 12345) >>> 0;
    const j = s % (i + 1); [shuffled[i], shuffled[j]] = [shuffled[j], shuffled[i]];
  }
  order.push(...shuffled);

  const seen = new Map(), bad = [];
  const dW = plugin.offsetWidth, dH = plugin.offsetHeight;
  for (const [w, h] of order){
    go(w, h);
    const a = snapshot();
    go(w, h);
    const b = snapshot();
    const key = w + "x" + h;
    if (a !== b) bad.push(key + " moves on a second resize: " + firstDiff(a, b));

    const k = Math.min(w / dW, h / dH);
    const m = /scale\(([\d.e+-]+)\)/.exec(plugin.style.transform)
           || (plugin.style.zoom ? [0, plugin.style.zoom] : null);
    if (!m || Math.abs(parseFloat(m[1]) - k) > 1e-4)   /* CSS keeps 5 decimals */
      bad.push(key + " scale " + (m && m[1]) + ", expected " + k);
    const pr = plugin.getBoundingClientRect(), sr = stage.getBoundingClientRect();
    const tol = 1 / (window.devicePixelRatio || 1) + 0.01;
    if (pr.left < sr.left - 0.01 || pr.top < sr.top - 0.01 ||
        pr.right > sr.right + 0.01 || pr.bottom > sr.bottom + 0.01)
      bad.push(key + " chassis spills out of the window");
    if (Math.abs((pr.left - sr.left) - (sr.right - pr.right)) > tol ||
        Math.abs((pr.top - sr.top) - (sr.bottom - pr.bottom)) > tol)
      bad.push(key + " chassis not centred");

    if (!seen.has(key)) seen.set(key, a);
    else if (seen.get(key) !== a) bad.push(key + " lays out differently on a later visit: " + firstDiff(seen.get(key), a));
  }
  return bad.length ? bad.slice(0, 20).join("\n") : "OK " + order.length;
}
