// Offline only. Trace the composited GIF frames, including their disposal method.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const sharp = require('sharp');
const clips = require('./expressions.json');

const side = 320, frames = 80, scale = 8;
const colors = [
  0xffffff, 0x0090ff, 0x86caff, 0xbebebe, 0x96b3c9, 0x99d3ff,
  0x7ac5ff, 0x144b76, 0xc4e6fe, 0x67bdff, 0x6491b4,
];
const rgb = colors.map(c => [c >> 16, c >> 8 & 255, c & 255]);
const solids = new Map(colors.map((c,i) => [c,i]));
solids.set(0xbfbfbf, 3);
solids.set(0x79c5ff, 6);
solids.set(0x7ec7ff, 6);

const stride = side + 4, length = stride * stride;
const pixels = new Uint32Array(length).fill(0xffffff);
const labels = new Uint8Array(length), seeds = new Uint8Array(length);
const visited = new Uint8Array(length);
const offsets = [-stride, 1, stride, -1];
const first = stride * 2 + 2, end = first + (side - 1) * stride + side;

// The blends from blue to white also contain pale blues. Only allow those
// intermediate inks near a solid patch of the same color.
function separate(bytes) {
  for (let y = 0, j = 0; y < side; y++) {
    for (let p = first + y * stride, stop = p + side; p < stop; p++, j += 3)
      pixels[p] = bytes[j] << 16 | bytes[j+1] << 8 | bytes[j+2];
  }
  seeds.fill(0);
  for (let p = first; p < end; p++) {
    const c = pixels[p];
    // A pale outline can be barely two pixels wide. An isolated stripe
    // on a blue/white boundary has saturated blue on one side.
    if (c === 0x99d3ff) {
      const near = offsets.map(d => pixels[p+d] >> 16);
      if (Math.max(...near) - Math.min(...near) < 210 &&
          near.some(r => Math.abs(r-153) < 6) &&
          !near.some(r => r === 134)) seeds[p] = 5;
    }
    if (c !== 0xffffff && c !== 0x0090ff && c === pixels[p+1] &&
        c === pixels[p+stride] && c === pixels[p+stride+1]) {
      const id = solids.get(c);
      if (id) seeds[p] = seeds[p+1] = seeds[p+stride] = seeds[p+stride+1] = id;
    }
  }
  for (let p = first; p < end; p++) {
    const c = pixels[p];
    if (c === 0xffffff || c === 0x0090ff || seeds[p]) {
      labels[p] = c === 0xffffff ? 0 : c === 0x0090ff ? 1 : seeds[p];
      continue;
    }
    const r = c >> 16, g = c >> 8 & 255, b = c & 255;
    // Where two solid colors meet, avoid inserting a third color into
    // their antialiased edge just because it occurs a few pixels away.
    if (b >= 250 && (Math.abs((pixels[p-1]>>16)-(pixels[p+1]>>16)) > 230 ||
                     Math.abs((pixels[p-stride]>>16)-(pixels[p+stride]>>16)) > 230)) {
      labels[p] = r >= 128 ? 0 : 1;
      continue;
    }
    // A nearly closed white eyelid can be thinner than a pixel.
    if (r >= 62 && r < 128 && b >= 250 && (pixels[p-stride] >> 16) <= r+8 &&
        (pixels[p+stride] >> 16) <= r+8 && !seeds[p+1] && !seeds[p-1]) {
      labels[p] = 0;
      continue;
    }
    let candidates = 3, best = Infinity;
    for (let y = -2; y <= 2; y++)
      for (let x = -2; x <= 2; x++) candidates |= 1 << seeds[p+y*stride+x];
    for (let k = 0; candidates; k++, candidates >>= 1) {
      if (!(candidates & 1)) continue;
      const ink = rgb[k];
      const d = (r-ink[0])**2 + (g-ink[1])**2 + (b-ink[2])**2;
      if (d < best) { labels[p] = k; best = d; }
    }
  }
}

// Estimate the subpixel edge from the combined coverage of two adjacent pixels.
function boundary(p, q) {
  const a = rgb[labels[p]], b = rgb[labels[q]];
  const x = pixels[p], y = pixels[q];
  let dot = 0, norm = 0;
  for (let k = 0, s = 16; k < 3; k++, s -= 8) {
    const d = a[k] - b[k];
    dot += d * ((x >> s & 255) + (y >> s & 255) - a[k] - b[k]);
    norm += d*d;
  }
  return .5 + Math.max(-.5, Math.min(.5, dot/norm));
}

// Douglas-Peucker on a closed outline split at the vertex farthest from the start.
function simplify(points) {
  const output = [];
  function visit(i, j) {
    const a = points[i], b = points[j];
    const dx = b.x-a.x, dy = b.y-a.y, norm = dx*dx + dy*dy;
    let distance = (.24 * scale)**2, split = -1;
    for (let k = i+1; k < j; k++) {
      const x = points[k].x-a.x, y = points[k].y-a.y;
      const t = norm ? Math.max(0, Math.min(1, (x*dx+y*dy)/norm)) : 0;
      const d = (x-t*dx)**2 + (y-t*dy)**2;
      if (d > distance) { split = k; distance = d; }
    }
    if (split < 0) output.push(a);
    else { visit(i, split); visit(split, j); }
  }
  points.push(points[0]);
  visit(0, points.length - 1);
  return output;
}

// Follow pixel edges clockwise. Enclosed components (including white eyes)
// paint over their parent. The exterior white component stays transparent.
function trace(bytes) {
  separate(bytes);
  visited.fill(0);
  const shapes = [];
  for (let start = first; start < end; start++) {
    const color = labels[start];
    if (visited[start] || color === labels[start-stride]) continue;
    const points = [];
    let p = start, dir = 0, area = 0;
    do {
      if (dir === 0) visited[p] = 1;
      const outside = offsets[dir], forward = offsets[(dir+1)&3];
      const x = p % stride - 2, y = Math.floor(p/stride) - 2;
      const other = labels[p+outside];
      // Continue the underpaint into the base to avoid antialiased seams.
      const overlap = color === 1 && (other === 2 || other === 4) ||
                      color === 4 && other === 2 || color === 2 && other === 3;
      const d = boundary(p, p+outside) + (overlap ? .85 : 0);
      points.push({
        x: Math.round(scale * (x+.5 + (dir === 1 ? d : dir === 3 ? -d : 0))),
        y: Math.round(scale * (y+.5 + (dir === 2 ? d : dir === 0 ? -d : 0))),
      });
      if (dir === 0) area -= y;
      if (dir === 2) area += y+1;
      if (labels[p+forward] !== color) dir = (dir+1)&3;
      else {
        p += forward;
        if (labels[p+outside] === color) { p += outside; dir = (dir+3)&3; }
      }
    } while (p !== start || dir !== 0);
    if (area < (color === 0 ? 1 : 2)) continue;
    const vertices = simplify(points);
    if (vertices.length >= 3) shapes.push({color, vertices, area});
  }
  return shapes;
}

// Track the two leads and the quarter-circle highlight. Their centroids span
// almost 190 pixels, so the angle is stable even for nearly upright frames.
function centroid({vertices}) {
  let x = 0, y = 0, sum = 0;
  let a = vertices.at(-1);
  for (const b of vertices) {
    const cross = a.x*b.y - a.y*b.x;
    x += (a.x+b.x)*cross;
    y += (a.y+b.y)*cross;
    sum += cross;
    a = b;
  }
  return {x:x/(3*sum*scale), y:y/(3*sum*scale)};
}

function fitLamp(shapes) {
  const leads = shapes.filter(p => p.color === 3 && p.area > 500);
  const shine = shapes.find(p => p.color === 5 && Math.abs(p.area-525) < 25);
  const shell = shapes.find(p => p.color === 1 && p.area > 10000);
  assert(leads.length === 2 && shine && shell, 'Missing lamp landmarks');
  const [a,b,h] = [...leads,shine].map(centroid);
  const x = (a.x+b.x)/2, y = (a.y+b.y)/2;
  assert(Math.abs(Math.hypot(h.x-x,h.y-y)-190.5) < 1);
  const angle = Math.atan2(h.y-y, h.x-x) - Math.atan2(-189.67,-18.2);
  const c = Math.cos(angle), s = Math.sin(angle);
  const cx = x+s*52.8125, cy = y-c*52.8125;
  const local = p => {
    const u = p.x/scale-cx, v = p.y/scale-cy;
    return [c*u+s*v, c*v-s*u];
  };
  // The high bit marks complete artwork with overlapping lamps or gestures.
  // These frames still need the main lamp's pose for a smooth change of clip.
  const shared = shapes.filter(p => p.color === 3).length === 2 &&
    Math.abs(shell.area-14715) <= 135 && shell.vertices.every(p => {
      const [dx, y] = local(p), dy = Math.min(0, y+118.125);
      return dx*dx+dy*dy <= 53.5*53.5;
    });
  const transform = [cx*64,cy*64,c*16384,s*16384].map(x => Math.round(x) & 65535);
  assert(transform[0] < 0x8000);
  if (!shared) transform[0] |= 0x8000;
  const details = shared ? shapes.filter(p => p !== shell && p !== shine &&
    p.color !== 2 && p.color !== 3 && p.color !== 4) : shapes;

  // Tag the whites and pupils so they can close along the lamp's local Y axis.
  for (const part of details) {
    if (part.color > 1 || part.area > 1800) continue;
    const center = centroid(part);
    const y = c*(center.y-cy) - s*(center.x-cx);
    if (y < -70 && part.vertices.every(p => {
      const [x,y] = local(p);
      return Math.abs(x) < 52 && y > -120 && y < -55;
    })) part.color += 11;
  }
  return {transform, details};
}

// Dimensions measured in the original 320 px artwork, relative to the collar.
function body() {
  const paths = [];
  function add(color, points) {
    paths.push({color, vertices: points.map(([x,y]) =>
      ({x:Math.round(x*scale), y:Math.round(y*scale)}))});
  }
  function box(ink,x1,y1,x2,y2) { add(ink, [[x1,y1],[x2,y1],[x2,y2],[x1,y2]]); }
  function arc(cx,r,n) {
    return Array.from({length:n+1}, (_,i) => {
      const a = i*Math.PI/40;
      return [cx-r*Math.cos(a), -118.125-r*Math.sin(a)];
    });
  }
  add(1, [...arc(0,52.5,40), [52.5,-12], [-52.5,-12]]);
  add(5, [...arc(.625,35,20), ...arc(.625,23.5,20).reverse()]);
  for (const x of [-23.125,23.125]) {
    box(4,x-5.625,-38.75,x+5.625,-12);
    box(3,x-5.625,12,x+5.625,91.875);
  }
  box(2,-61.875,-13.75,62.5,13.75);
  return encode(paths);
}

function encode(shapes, fit = false) {
  const lamp = fit && fitLamp(shapes);
  const words = lamp ? lamp.transform : [];
  if (lamp) shapes = lamp.details;
  for (const {color, vertices} of shapes) {
    assert(vertices.length < 4096);
    words.push((color << 12) | vertices.length);
    if (color === 15) {
      // Keep the animated mouth in place when live Speech drives its size.
      const xs = vertices.map(p => p.x), ys = vertices.map(p => p.y);
      for (const axis of [xs,ys]) {
        const lo = Math.min(...axis), hi = Math.max(...axis);
        assert(hi > lo);
        words.push(Math.round((hi+lo)/2), hi-lo);
      }
    }
    let prev;
    for (const pt of vertices) {
      assert(Math.abs(pt.x) <= side*scale && Math.abs(pt.y) <= side*scale);
      if (prev) {
        const dx = pt.x - prev.x, dy = pt.y - prev.y;
        if (dx >= -128 && dx < 128 && dy >= -128 && dy < 128 && (dx || dy)) {
          words.push((dx & 255) | ((dy & 255) << 8));
          prev = pt;
          continue;
        }
        words.push(0);
      }
      words.push(pt.x & 65535, pt.y & 65535);
      prev = pt;
    }
  }
  words.push(0);
  return words;
}

function array(type, name, values) {
  const lines = ['inline constexpr std::'+type+' '+name+'[] = {'];
  for (let i = 0; i < values.length; i += 20)
    lines.push('    '+values.slice(i, i+20).join(',')+',');
  return lines.join('\n')+'\n};\n';
}

async function build(root) {
  const data = [], index = [], seen = new Map();
  let maxVertices = 42; // The shared body includes two 21-point arcs.
  // Numeric IDs follow the expression list, independent of directory layout.
  const files = new Map();
  for (const file of fs.readdirSync(root, {recursive: true})) {
    if (!/\.gif$/i.test(file)) continue;
    const match = /^\d+-(.+)\.gif$/i.exec(path.basename(file));
    assert(match && !files.has(match[1]), 'Expected a unique NN-name.gif: ' + file);
    files.set(match[1], file);
  }
  const names = clips.map(c => c.name), keys = clips.map(c => c.key);
  assert.equal(files.size, clips.length);
  assert.equal(new Set(names).size, clips.length);
  assert.equal(new Set(keys).size, clips.length);
  assert(keys.every(k => /^[a-z][a-z0-9_]*$/.test(k)));
  for (const [i, {name}] of clips.entries()) {
    assert(files.has(name), 'Missing GIF: ' + name);
    const gif = sharp(path.join(root, files.get(name)), {animated: true});
    const meta = await gif.metadata();
    assert(meta.width === side && meta.pageHeight === side && meta.pages === frames);
    assert(meta.delay.length === frames && meta.delay.every(ms => ms === 40));
    const bytes = await gif.removeAlpha().raw().toBuffer();
    const step = side * side * 3;
    assert.equal(bytes.length, step * frames);
    for (let j = 0; j < frames; j++) {
      const shapes = trace(bytes.subarray(j*step, (j+1)*step));
      if (name === '说话') {
        const mouths = shapes.filter(s => s.color === 0 && centroid(s).y > 145);
        assert.equal(mouths.length, 1);
        mouths[0].color = 15;
      }
      maxVertices = Math.max(maxVertices, ...shapes.map(s => s.vertices.length));
      const words = encode(shapes,true), key = String.fromCharCode(...words);
      if (!seen.has(key)) {
        seen.set(key, data.length);
        data.push(...words);
      }
      index.push(seen.get(key));
    }
    console.log(i+1, name, data.length*2, maxVertices);
  }
  assert.equal(names[16], '目移');
  assert.equal(names[42], '说话');
  const to565 = ([r,g,b]) => Math.round(r*31/255)<<11 | Math.round(g*63/255)<<5 | Math.round(b*31/255);
  const header = [
    '// Generated by extras/pack.cjs. Coordinates are in eighths of a pixel.',
    '#pragma once', '#include <cstdint>', 'namespace nice_gfx_avatar::xiao_deng::art {',
    'inline constexpr int MaxVertices = '+maxVertices+';',
    ...[['Names',names], ['Keys',keys]].flatMap(([label, values]) => [
      'inline constexpr const char* '+label+'[] = {',
      ...Array.from({length: Math.ceil(values.length/8)}, (_,i) =>
        '    '+values.slice(i*8,i*8+8).map(n => JSON.stringify(n)).join(', ')+','),
      '};',
    ]),
    array('uint16_t','Palette',rgb.map(to565)),
    array('uint16_t','Body',body()),
    array('uint32_t','Offsets',index),
    array('uint16_t','Paths',data),
    '}',
  ].join('\n');
  fs.writeFileSync(path.join(__dirname, '../src/model/paths.h'), header+'\n');
  console.log(seen.size, 'unique frames,', data.length*2 + index.length*4, 'bytes of paths and offsets');
}

if (process.argv.length !== 3) {
  console.error('Usage: node pack.cjs <assistant-faces>');
  process.exitCode = 1;
} else {
  build(process.argv[2]).catch(e => { console.error(e); process.exitCode = 1; });
}
