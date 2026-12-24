import { readFileSync } from 'node:fs'
import assert from 'node:assert/strict'
const assets = [
  "RawAssets/Icons/bash.xpm",
  "RawAssets/Icons/intercept.xpm",
  "RawAssets/Icons/cleave.xpm",
  "RawAssets/Icons/iron.xpm",
  "RawAssets/Icons/rush.xpm",
  "RawAssets/Icons/breakarmor.xpm",
  "RawAssets/Icons/sentinel.xpm",
  "RawAssets/Icons/split.xpm",
  "RawAssets/Icons/lionheart.xpm",
  "RawAssets/Icons/leap.xpm",
  "RawAssets/Icons/mend.xpm",
  "RawAssets/Icons/purify.xpm",
  "RawAssets/Icons/protect.xpm",
  "RawAssets/Icons/shell.xpm",
  "RawAssets/Icons/radiance.xpm",
  "RawAssets/Icons/hallow.xpm",
  "RawAssets/Icons/veil.xpm",
  "RawAssets/Icons/rebirth.xpm",
  "RawAssets/Icons/judgment.xpm",
  "RawAssets/Icons/daybreak.xpm",
  "RawAssets/Icons/eternal.xpm",
  "RawAssets/Icons/heavenfall.xpm",
  "RawAssets/Icons/wrath.xpm",
  "RawAssets/Icons/seraph.xpm",
  "RawAssets/Icons/celestial.xpm",
  "RawAssets/Icons/revelation.xpm",
  "RawAssets/Icons/shatter.xpm",
  "RawAssets/Icons/firestorm.xpm",
  "RawAssets/Icons/thunderclap.xpm",
  "RawAssets/Icons/impact.xpm",
  "RawAssets/Icons/sacred.xpm",
  "RawAssets/Icons/cathedral.xpm",
  "RawAssets/Icons/execution.xpm",
  "RawAssets/Icons/trinity.xpm",
  "RawAssets/Icons/valor.xpm",
  "RawAssets/Icons/mercy.xpm",
  "RawAssets/CutIns/eternal.xpm",
  "RawAssets/CutIns/heavenfall.xpm",
  "RawAssets/CutIns/wrath.xpm",
  "RawAssets/CutIns/seraph.xpm",
  "RawAssets/CutIns/celestial.xpm",
  "RawAssets/CutIns/revelation.xpm",
  "RawAssets/CutIns/knight.xpm",
  "RawAssets/CutIns/cleric.xpm"
]
for (const path of assets) {
  const [magic, header, ...lines] = readFileSync(path,'utf8').trimEnd().split(/\r?\n/)
  assert.equal(magic,'! XPM2')
  const [w,h,n,cpp] = header.split(' ').map(Number)
  assert.equal(cpp,2)
  assert.ok(w>0 && w<=2048 && h>0 && h<=2048 && n>0 && n<=4096)
  assert.equal(lines.length,n+h)
  const palette = new Set()
  for (const line of lines.slice(0,n)) {
    assert.match(line,/^[a-zA-Z0-9]{2} c #[a-f0-9]{6}$/)
    palette.add(line.slice(0,2))
  }
  assert.equal(palette.size,n)
  for (const line of lines.slice(n)) {
    assert.equal(line.length,w*2)
    for (let i=0;i<line.length;i+=2) assert.ok(palette.has(line.slice(i,i+2)))
  }
}
console.log(assets.length+' paintings validated')
