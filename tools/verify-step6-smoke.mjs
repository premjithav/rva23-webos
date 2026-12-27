// Step 6 smoke test: host features (missions/tour/CPU-peek elements),
// guest neofetch, canvas pixel sanity. Complements
// tools/verify-browser-linux.mjs (which owns the boot+GUI click checks).
// Usage: node tools/verify-step6-smoke.mjs
import http from 'node:http';
import { readFileSync, existsSync, mkdtempSync, rmSync } from 'node:fs';
import { spawn } from 'node:child_process';
import { join, extname } from 'node:path';
import { tmpdir } from 'node:os';
import { createHash } from 'node:crypto';
import net from 'node:net';

const root = new URL('..', import.meta.url).pathname.replace(/\/$/, '');
const pubDir = join(root, 'browser', 'public');
const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.wasm': 'application/wasm', '.gz': 'application/gzip' };
const server = http.createServer((req, res) => {
  const urlPath = (req.url || '/').split('?')[0];
  const filePath = join(pubDir, urlPath === '/' ? 'linux-console.html' : urlPath);
  if (!existsSync(filePath)) { res.writeHead(404); res.end('not found'); return; }
  res.writeHead(200, { 'Content-Type': MIME[extname(filePath)] || 'application/octet-stream' });
  res.end(readFileSync(filePath));
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const port = server.address().port;
const userDir = mkdtempSync(join(tmpdir(), 'rva23-smoke-'));
const chrome = spawn('google-chrome', ['--headless=new', '--no-sandbox', '--disable-gpu', '--remote-debugging-port=0', `--user-data-dir=${userDir}`, 'about:blank'], { stdio: ['ignore', 'pipe', 'pipe'] });
const wsUrl = await new Promise((resolve, reject) => {
  const timer = setTimeout(() => reject(new Error('Chrome CDP timeout')), 10000);
  const onData = (c) => { const m = c.toString().match(/DevTools listening on (ws:\/\/[^\s]+)/); if (m) { clearTimeout(timer); resolve(m[1]); } };
  chrome.stderr.on('data', onData); chrome.stdout.on('data', onData);
});
const targets = await (await fetch(`http://127.0.0.1:${new URL(wsUrl).port}/json/list`)).json();

function connectWs(urlStr) {
  const u = new URL(urlStr);
  return new Promise((resolve, reject) => {
    const sock = net.connect(Number(u.port), u.hostname, () => {
      const key = createHash('sha1').update(String(Math.random())).digest('base64');
      sock.write(`GET ${u.pathname} HTTP/1.1\r\nHost: ${u.host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ${key}\r\nSec-WebSocket-Version: 13\r\n\r\n`);
    });
    let buf = Buffer.alloc(0); let upgraded = false; const handlers = new Map();
    sock.on('data', (chunk) => {
      buf = Buffer.concat([buf, chunk]);
      if (!upgraded) {
        const idx = buf.indexOf('\r\n\r\n'); if (idx < 0) return;
        upgraded = true; buf = buf.subarray(idx + 4);
        resolve({
          send(method, params = {}) {
            const id = Math.floor(Math.random() * 1e9);
            const payload = Buffer.from(JSON.stringify({ id, method, params }));
            const mask = Buffer.from([1, 2, 3, 4]); let hdr;
            if (payload.length < 126) hdr = Buffer.from([0x81, 0x80 | payload.length]);
            else if (payload.length < 65536) { hdr = Buffer.alloc(4); hdr[0] = 0x81; hdr[1] = 0x80 | 126; hdr.writeUInt16BE(payload.length, 2); }
            else { hdr = Buffer.alloc(10); hdr[0] = 0x81; hdr[1] = 0x80 | 127; hdr.writeBigUInt64BE(BigInt(payload.length), 2); }
            const masked = Buffer.alloc(payload.length);
            for (let i = 0; i < payload.length; i++) masked[i] = payload[i] ^ mask[i & 3];
            sock.write(Buffer.concat([hdr, mask, masked]));
            return new Promise((res) => handlers.set(id, res));
          },
          close() { sock.destroy(); },
        });
      }
      while (buf.length >= 2) {
        let len = buf[1] & 0x7f; let off = 2;
        if (len === 126) { if (buf.length < 4) break; len = buf.readUInt16BE(2); off = 4; }
        else if (len === 127) { if (buf.length < 10) break; len = Number(buf.readBigUInt64BE(2)); off = 10; }
        if (buf.length < off + len) break;
        const msg = JSON.parse(buf.subarray(off, off + len).toString());
        buf = buf.subarray(off + len);
        if (msg.id && handlers.has(msg.id)) { handlers.get(msg.id)(msg); handlers.delete(msg.id); }
      }
    });
    sock.on('error', reject);
  });
}

const cdp = await connectWs(targets[0].webSocketDebuggerUrl);
const ev = async (e) => (await cdp.send('Runtime.evaluate', { expression: e, returnByValue: true, awaitPromise: true }))?.result?.result?.value;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const failures = [];
const check = (name, ok, detail = '') => { console.log(`${ok ? 'PASS' : 'FAIL'} ${name}${detail ? ' — ' + detail : ''}`); if (!ok) failures.push(name); };

try {
  await cdp.send('Emulation.setDeviceMetricsOverride', { width: 1360, height: 1000, deviceScaleFactor: 1, mobile: false });
  await cdp.send('Page.navigate', { url: `http://127.0.0.1:${port}/linux-console.html` });
  for (let i = 0; i < 50; i++) { if (await ev('Boolean(window.__rvaReady)')) break; await sleep(100); }

  const readTerm = () => ev(`(() => { const b = window.__rvaTerm.buffer.active; const L = []; for (let i = 0; i < b.length; i++) { const l = b.getLine(i); if (l) L.push(l.translateToString(true)); } return L.join('\\n'); })()`);
  let text = '';
  for (let i = 0; i < 150; i++) { text = (await readTerm()) || ''; if (text.includes('~ #')) break; await sleep(250); }
  check('shell prompt reached', text.includes('~ #'));

  await cdp.send('Input.insertText', { text: 'neofetch' });
  await cdp.send('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13, text: '\r' });
  for (let i = 0; i < 40; i++) { text = (await readTerm()) || ''; if (text.includes('RV64GC (RV64IMAFDC')) break; await sleep(200); }
  check('guest neofetch output', text.includes('RV64GC (RV64IMAFDC'));

  const dom = await ev(`JSON.stringify({
    missions: !!document.getElementById('missionsCard'),
    cpuPeek: !!document.getElementById('cpuPeek'),
    tourBtn: !!document.getElementById('btnTour'),
    shotBtn: !!document.getElementById('btnShot'),
    kbdHidden: document.getElementById('kbd')?.hidden,
    xp: document.getElementById('xpText')?.textContent || ''
  })`);
  const d = JSON.parse(dom || '{}');
  check('missions card present', d.missions);
  check('cpu peek present', d.cpuPeek);
  check('tour button present', d.tourBtn);
  check('screenshot button present', d.shotBtn);
  check('on-screen keyboard hidden initially', d.kbdHidden === true);
  const xpNum = parseInt((d.xp || '0').match(/\d+/)?.[0] || '0', 10);
  check('XP awarded for boot+prompt (>=20)', xpNum >= 20, d.xp);

  await ev(`document.getElementById('btnTour').click()`);
  await sleep(300);
  check('tour opens', await ev(`!document.getElementById('tourCard').hidden`) === true);
  await ev(`document.getElementById('tourClose').click()`);
  await sleep(200);
  check('tour closes', await ev(`document.getElementById('tourCard').hidden`) === true);

  const px = await ev(`Array.from(document.getElementById('fbCanvas').getContext('2d').getImageData(20, 10, 1, 1).data)`);
  check('canvas non-blank pixel (20,10)', Array.isArray(px) && px.reduce((a, b) => a + b, 0) > 30, JSON.stringify(px));
} catch (err) {
  console.log('ERROR', err.message);
  failures.push('exception');
} finally {
  cdp.close(); chrome.kill('SIGKILL'); server.close();
  try { rmSync(userDir, { recursive: true, force: true }); } catch { /* chrome may still be exiting */ }
}
console.log(failures.length ? `STEP6 SMOKE: FAIL (${failures.join(', ')})` : 'STEP6 SMOKE: PASS');
process.exit(failures.length ? 1 : 0);
