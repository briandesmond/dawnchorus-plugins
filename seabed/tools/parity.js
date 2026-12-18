/* The other half: the same table, from the JavaScript mirror the interface
   actually runs. Anything the two disagree about is a control that behaves
   one way in the engine and draws another way on screen. */
const fs = require("fs");
const path = require("path");
const src = fs.readFileSync(path.join(__dirname, "..", "ui", "core.js"), "utf8");
const Seabed = eval(src + "; Seabed");
const out = [];
out.push("WEYL_A " + Seabed.WEYL_A.toPrecision(17).replace(/0+$/, "").replace(/\.$/, ""));
out.push("WEYL_B " + Seabed.WEYL_B.toPrecision(17).replace(/0+$/, "").replace(/\.$/, ""));
const streams = [0, 1, 2, 3, 7, 16, 24, 31, 48, 63];
const poss = [0, 1, 7, 63, 255, 65535, 65536, 1048575, 1048576, 4194304];
const f15 = x => x.toFixed(15);
for (const s of streams)
  for (const p of poss) {
    const idx = Seabed.weylIndex(s, p);
    out.push(`idx ${s} ${p} = ${idx}`);
    out.push(`w ${s} ${p} = ${f15(Seabed.weyl01(Seabed.WEYL_A, idx))} ${f15(Seabed.weyl01(Seabed.WEYL_B, idx))}`);
  }
for (let n = 1; n <= 32; n++)
  for (let k = 0; k <= n; k++) {
    const f = Seabed.euclid(k, n);
    out.push(`euclid ${k} ${n} = ${f.map(b => (b ? 1 : 0)).join("")} pop ${Seabed.popcount(f)}`);
    for (let step = 0; step <= n; step += (n > 8 ? 5 : 1))
      out.push(`hitsBefore ${k} ${n} ${step} = ${Seabed.hitsBefore(f, step)}`);
  }
for (let k = 2; k <= 16; k++)
  for (let n = 1; n < k; n++) {
    let row = "";
    for (let pos = 0; pos < k; pos++) row += Seabed.nestedChosen(n, k, pos) ? "1" : "0";
    out.push(`nestedChosen ${n} ${k} = ${row}`);
  }
for (let k = 1; k <= 32; k++) {
  let row = `nestedPlace ${k} =`;
  for (let p = 0; p < k; p++) row += ` ${Seabed.nestedPlace(p, k)}`;
  out.push(row);
}
for (let pct = 0; pct <= 60; pct += 3) {
  let row = `share ${pct} =`;
  for (let n = 0; n <= 32; n++) row += ` ${Seabed.shareOf(pct, n)}`;
  out.push(row);
}
for (let k = 1; k <= 20; k++)
  for (let n = 0; n <= k; n++) {
    let row = `muted/take ${n} ${k} =`;
    for (let o = 0; o < k; o++)
      row += ` ${Seabed.nestedMuted(n, k, o) ? 1 : 0}${Seabed.nestedTake(n, k, o, Math.floor(k / 3), x => x % 3 !== 1) ? 1 : 0}`;
    row += ' ';
    for (let o = 0; o < k; o++) row += Seabed.nestedTakeBack(n, k, o, x => x % 4 !== 2) ? 1 : 0;
    out.push(row);
  }
for (let k = 0; k <= 32; k++)
  for (let pct = 0; pct <= 100; pct += 7) {
    let row = `amount ${pct} ${k} = ${Seabed.amountKeep(pct, k)}`;
    for (let o = 0; o < k; o++) row += (o ? "" : " ") + (Seabed.amountKept(pct, k, o) ? 1 : 0);
    out.push(row);
  }
process.stdout.write(out.join("\n") + "\n");
