// Rebuild the embedded WebAssembly after changing the renderer or the art.
// The generated HTML stays self-contained and works directly from file://.
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const {execFileSync} = require('node:child_process');
const {gzipSync} = require('node:zlib');
const assert = require('node:assert/strict');
const clips = require('./expressions.json');

const page = path.join(__dirname, '../preview/index.html');
const include = path.join(__dirname, '../../../src');
const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'xiaodeng-'));
const output = path.join(temp, 'preview.wasm');
const zig = process.argv[2] || 'zig';
try {
  execFileSync(zig, [
    'c++', '-target', 'wasm32-wasi', '-mexec-model=reactor', '-std=c++17',
    '-Os', '-s', '-fno-rtti', '-fno-exceptions', '-ffp-contract=off', '-I'+include,
    ...['voice.cpp', 'motion.cpp', 'emotions.cpp'].map(file => path.join(include, file)),
    path.join(__dirname, 'viewer.cpp'), '-o', output,
  ], {stdio:'inherit', windowsHide:true});
  const bytes = fs.readFileSync(output);
  assert.equal(WebAssembly.Module.imports(new WebAssembly.Module(bytes)).length, 0);
  assert(clips.every(c => Number.isInteger(c.still) && c.still >= 0 && c.still < 80));
  const data = gzipSync(bytes, {level:9}).toString('base64');
  // Use the same 16 kHz mono dialogue as the hardware without requiring a server.
  const audio = fs.readFileSync(path.join(__dirname, '../../shared/BlueVoiceClips.h'), 'utf8');
  const bytes2 = /uint8_t dp2\[\] = \{([^}]+)\}/.exec(audio);
  assert(bytes2, 'Missing dp2 voice clip');
  const demo = Buffer.from(bytes2[1].split(',').map(s => s.trim()).filter(Boolean).map(Number));
  const template = fs.readFileSync(page, 'utf8');
  assert(/^const demoData='.*';$/m.test(template));
  assert(/^const clips=.*;$/m.test(template) && /^const modelData='.*';$/m.test(template));
  const html = template
    .replace(/^const clips=.*;$/m, () => 'const clips='+JSON.stringify(clips)+';')
    .replace(/^const demoData='.*';$/m, () => "const demoData='"+demo.toString('base64')+"';")
    .replace(/^const modelData='.*';$/m, () => "const modelData='"+data+"';");
  fs.writeFileSync(page, html);
  console.log('Updated', page);
} finally {
  if (fs.existsSync(output)) fs.unlinkSync(output);
  fs.rmdirSync(temp);
}
