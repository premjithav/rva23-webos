// Headless Chrome CDP verification of browser/public/linux-console.html
// served over a plain headerless HTTP server (no COOP/COEP).
import http from 'node:http';
import { readFileSync, writeFileSync, mkdtempSync, rmSync, existsSync } from 'node:fs';
import { spawn } from 'node:child_process';
import { join, extname } from 'node:path';
import { tmpdir } from 'node:os';
import { createHash } from 'node:crypto';
import net from 'node:net';

const root = new URL('..', import.meta.url).pathname.replace(/\/$/, '');
const pubDir = join(root, 'browser', 'public');
const outPng = join(root, 'docs', 'evidence', 'phase5-gui-browser.png');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.wasm': 'application/wasm',
  '.bin': 'application/octet-stream',
  '.elf': 'application/octet-stream',
  '.dtb': 'application/octet-stream',
  '.gz': 'application/gzip',
};

const server = http.createServer((req, res) => {
  const urlPath = (req.url || '/').split('?')[0];
  const filePath = join(pubDir, urlPath === '/' ? 'linux-console.html' : urlPath);
  if (!existsSync(filePath)) { res.writeHead(404); res.end('not found'); return; }
  const data = readFileSync(filePath);
  res.writeHead(200, { 'Content-Type': MIME[extname(filePath)] || 'application/octet-stream' });
  res.end(data);
});

await new Promise((r) => server.listen(0, '127.0.0.1', r));
const port = server.address().port;

const userDir = mkdtempSync(join(tmpdir(), 'rva23-chrome-'));
const chrome = spawn('google-chrome', [
  '--headless=new', '--no-sandbox', '--disable-gpu',
  '--remote-debugging-port=0', `--user-data-dir=${userDir}`,
  'about:blank',
], { stdio: ['ignore', 'pipe', 'pipe'] });

const wsUrl = await new Promise((resolve, reject) => {
  const timer = setTimeout(() => reject(new Error('Chrome CDP timeout')), 10000);
  const onData = (chunk) => {
    const m = chunk.toString().match(/DevTools listening on (ws:\/\/[^\s]+)/);
    if (m) { clearTimeout(timer); resolve(m[1]); }
  };
  chrome.stderr.on('data', onData);
  chrome.stdout.on('data', onData);
});

const targets = await (await fetch(`http://127.0.0.1:${new URL(wsUrl).port}/json/list`)).json();
const pageWsUrl = targets[0].webSocketDebuggerUrl;

function connectWs(urlStr) {
  const u = new URL(urlStr);
  return new Promise((resolve, reject) => {
    const sock = net.connect(Number(u.port), u.hostname, () => {
      const key = createHash('sha1').update(String(Math.random())).digest('base64');
      sock.write(`GET ${u.pathname} HTTP/1.1\r\nHost: ${u.host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ${key}\r\nSec-WebSocket-Version: 13\r\n\r\n`);
    });
    let buf = Buffer.alloc(0);
    let upgraded = false;
    const handlers = new Map();
    const events = [];
    sock.on('data', (chunk) => {
      buf = Buffer.concat([buf, chunk]);
      if (!upgraded) {
        const idx = buf.indexOf('\r\n\r\n');
        if (idx < 0) return;
        upgraded = true;
        buf = buf.subarray(idx + 4);
        resolve({
          send(method, params = {}) {
            const id = Math.floor(Math.random() * 1e9);
            const payload = Buffer.from(JSON.stringify({ id, method, params }));
            const mask = Buffer.from([1, 2, 3, 4]);
            let hdr;
            if (payload.length < 126) {
              hdr = Buffer.from([0x81, 0x80 | payload.length]);
            } else if (payload.length < 65536) {
              hdr = Buffer.alloc(4);
              hdr[0] = 0x81; hdr[1] = 0x80 | 126; hdr.writeUInt16BE(payload.length, 2);
            } else {
              hdr = Buffer.alloc(10);
              hdr[0] = 0x81; hdr[1] = 0x80 | 127; hdr.writeBigUInt64BE(BigInt(payload.length), 2);
            }
            const masked = Buffer.alloc(payload.length);
            for (let i = 0; i < payload.length; i++) masked[i] = payload[i] ^ mask[i & 3];
            sock.write(Buffer.concat([hdr, mask, masked]));
            return new Promise((res) => handlers.set(id, res));
          },
          close() { sock.destroy(); },
        });
      }
      while (buf.length >= 2) {
        let len = buf[1] & 0x7f;
        let off = 2;
        if (len === 126) { if (buf.length < 4) break; len = buf.readUInt16BE(2); off = 4; }
        else if (len === 127) { if (buf.length < 10) break; len = Number(buf.readBigUInt64BE(2)); off = 10; }
        if (buf.length < off + len) break;
        const msg = JSON.parse(buf.subarray(off, off + len).toString());
        buf = buf.subarray(off + len);
        if (msg.id && handlers.has(msg.id)) { handlers.get(msg.id)(msg); handlers.delete(msg.id); }
        else events.push(msg);
      }
    });
    sock.on('error', reject);
  });
}

const cdp = await connectWs(pageWsUrl);
const evalJs = async (expression) => {
  const r = await cdp.send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  return r?.result?.result?.value;
};

try {
  await cdp.send('Emulation.setDeviceMetricsOverride', { width: 1360, height: 780, deviceScaleFactor: 1, mobile: false });
  await cdp.send('Page.navigate', { url: `http://127.0.0.1:${port}/linux-console.html` });

  for (let i = 0; i < 50; i++) {
    if (await evalJs('Boolean(window.__rvaReady)')) break;
    await new Promise((r) => setTimeout(r, 100));
  }
  await evalJs('document.getElementById("btnStart").click()');

  const readTerm = () => evalJs(`(() => {
    const b = window.__rvaTerm.buffer.active;
    const lines = [];
    for (let i = 0; i < b.length; i++) {
      const l = b.getLine(i);
      if (l) lines.push(l.translateToString(true));
    }
    return lines.join('\\n');
  })()`);

  let text = '';
  for (let i = 0; i < 120; i++) {
    text = (await readTerm()) || '';
    if (text.includes('~ #')) break;
    await new Promise((r) => setTimeout(r, 250));
  }
  if (!text.includes('~ #')) {
    const st = await evalJs('document.getElementById("statusText")?.textContent');
    const stats = await evalJs('document.getElementById("statsText")?.textContent');
    const ready = await evalJs('window.__rvaReady');
    throw new Error(`Timed out waiting for shell prompt (ready=${ready} status=${st} stats=${stats}):\n` + text.slice(-500));
  }

  const sendLine = async (line) => {
    await cdp.send('Input.insertText', { text: line });
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13, nativeVirtualKeyCode: 13, text: '\r' });
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyUp', key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13, nativeVirtualKeyCode: 13 });
  };
  await sendLine('uname -a');
  for (let i = 0; i < 40; i++) {
    text = (await readTerm()) || '';
    if (text.includes('riscv64 GNU/Linux')) break;
    await new Promise((r) => setTimeout(r, 150));
  }
  await sendLine('free');
  for (let i = 0; i < 40; i++) {
    text = (await readTerm()) || '';
    if (text.includes('Mem:')) break;
    await new Promise((r) => setTimeout(r, 150));
  }

  await sendLine('ps');
  for (let i = 0; i < 40; i++) {
    text = (await readTerm()) || '';
    if (text.includes('rva23-desktop')) break;
    await new Promise((r) => setTimeout(r, 150));
  }
  /* Click "+ New" inside Files window on the 640x480 canvas (approx canvas x=440, y=72) */
  const rect = await evalJs('(() => { const r = document.getElementById("fbCanvas").getBoundingClientRect(); return { left: r.left, top: r.top, w: r.width, h: r.height }; })()');
  const cx = Math.round(rect.left + (440 / 640) * rect.w);
  const cy = Math.round(rect.top + (72 / 480) * rect.h);
  await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: cx, y: cy });
  await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: cx, y: cy, button: 'left', clickCount: 1 });
  await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: cx, y: cy, button: 'left', clickCount: 1 });
  await new Promise((r) => setTimeout(r, 500));

  await sendLine('ls /root');
  for (let i = 0; i < 40; i++) {
    text = (await readTerm()) || '';
    if (text.includes('note-2.txt')) break;
    await new Promise((r) => setTimeout(r, 150));
  }

  const px = await evalJs('Array.from(document.getElementById("fbCanvas").getContext("2d").getImageData(20, 10, 1, 1).data)');
  const stats = await evalJs('document.getElementById("statsText").textContent');
  const status = await evalJs('document.getElementById("statusText").textContent');
  const shot = await cdp.send('Page.captureScreenshot', { format: 'png' });
  writeFileSync(outPng, Buffer.from(shot.result.data, 'base64'));

  if (!text.includes('riscv64 GNU/Linux') || !text.includes('rva23-desktop') || !text.includes('note-2.txt')) {
    throw new Error('Missing expected Phase 5 GUI outputs:\n' + text.slice(-800));
  }
  if (!px || px[3] !== 255) {
    throw new Error('Canvas pixel unexpected: ' + JSON.stringify(px));
  }
  console.log('BROWSER GUI VERIFY: PASS');
  console.log('Canvas topbar pixel (20,10):', px);
  console.log('Status:', status);
  console.log('Stats:', stats);
  console.log('Screenshot:', outPng);
} finally {
  cdp.close();
  chrome.kill('SIGKILL');
  server.close();
  await new Promise((r) => setTimeout(r, 250));
  try { rmSync(userDir, { recursive: true, force: true }); } catch {}
}
