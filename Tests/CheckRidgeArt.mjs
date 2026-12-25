import { readFileSync } from 'node:fs'
import assert from 'node:assert/strict'

// Match the game's two-character XPM reader, including the transparent key.
const file = new URL('../RawAssets/Flora/EmberRidge.xpm', import.meta.url)
const [magic, header, ...lines] = readFileSync(file,'utf8').trimEnd().split(/\r?\n/)
const [width,height,count,cpp] = header.split(' ').map(Number)
assert.equal(magic,'! XPM2')
assert.deepEqual([width,height,cpp],[192,192,2])
assert.ok(count>1 && count<=4096)
assert.equal(lines.length,count+height)
const palette = new Map()
for (const row of lines.slice(0,count)) {
  assert.match(row,/^[\w-]{2} c (None|#[\da-fA-F]{6})$/)
  palette.set(row.slice(0,2),row.endsWith('None'))
}
assert.equal(palette.size,count)
const cells = Array.from({length:16},()=>[])
for (const [y,row] of lines.slice(count).entries()) {
  assert.equal(row.length,width*cpp)
  for (let x=0;x<width;x++) {
    const key = row.slice(x*cpp,x*cpp+cpp)
    assert.ok(palette.has(key),'Missing '+key+' at '+x+','+y)
    cells[Math.floor(y/48)*4+Math.floor(x/48)].push(key)
  }
}
for (const cell of cells) {
  assert.ok(cell.some(key=>palette.get(key)), 'Missing transparency')
  assert.ok(cell.some(key=>!palette.get(key)), 'Empty cell')
}
assert.equal(new Set(cells.map(cell=>cell.join(''))).size,16)
console.log('16 distinct transparent flora cells validated')
