// Boot the Phase 3 Linux images on the JS emulator under Node.
// Usage: node tools/boot-linux-node.mjs [--max-seconds 600] [--log boot.log]
// Feeds in-guest commands once the BusyBox shell prompt appears and
// verifies each expected output marker. Exit 0 only if ALL pass.
import { readFileSync, writeFileSync, appendFileSync, existsSync } from 'node:fs';
import { Machine } from '../emulator-js/machine.js';

const args = process.argv.slice(2);
const opt = (name, def) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : def;
};
const maxSeconds = Number(opt('--max-seconds', 600));
const logPath = opt('--log', 'boot-linux.log');
const root = new URL('..', import.meta.url).pathname.replace(/\/$/, '');
const need = [
  `${root}/firmware/build/fw-shim.elf`,
  `${root}/kernel/build/Image`,
  `${root}/kernel/build/virt.dtb`,
  `${root}/rootfs/build/initramfs.cpio.gz`,
];
for (const f of need) {
  if (!existsSync(f)) { console.error(`missing image: ${f} (run scripts/build-linux-images.sh)`); process.exit(2); }
}

writeFileSync(logPath, '');
const m = new Machine({ ramSize: 256 * 1024 * 1024 });
const entry = m.loadElf(readFileSync(need[0]));       // M-shim at 0x80000000
m.loadRaw(readFileSync(need[1]), 0x80200000n);        // kernel Image
m.loadRaw(readFileSync(need[3]), 0x83000000n);        // initramfs
m.loadRaw(readFileSync(need[2]), 0x88000000n);        // DTB
m.cpu.pc = entry;                                     // loadRaw moved pc; restore shim entry

const COMMANDS = [
  { feed: 'uname -a\n', expect: 'Linux' },
  { feed: 'cat /proc/cpuinfo\n', expect: 'processor' },
  { feed: 'cat /proc/meminfo\n', expect: 'MemTotal' },
  { feed: 'cat /proc/interrupts\n', expect: 'CPU0' },
  { feed: 'ls /\n', expect: 'proc' },
  { feed: 'free\n', expect: 'Mem:' },
];
let stage = 0;
let seen = 0;
const started = Date.now();
let totalSteps = 0;

function drain() {
  const fresh = m.output.slice(seen);
  seen = m.output.length;
  if (fresh) appendFileSync(logPath, fresh);
  return fresh;
}

while ((Date.now() - started) / 1000 < maxSeconds) {
  const before = m.output.length;
  const n = m.run(2000000);
  totalSteps += n;
  const fresh = drain();
  if (fresh) process.stdout.write(fresh);
  if (m.cpu.halted) {
    console.log(`\n::HALTED:: ${JSON.stringify(m.cpu.haltInfo)}`);
    break;
  }
  if (stage < COMMANDS.length) {
    const all = m.output;
    const ready = stage === 0 ? /\/ # $/m.test(all) || /# $/m.test(all) : all.slice(-4000).includes(COMMANDS[stage - 1].expect);
    // first command waits for a shell prompt; later ones gate on the
    // previous command's expected output having appeared *after* it ran
    if (ready && (stage === 0 || m.output.length > before)) {
      // ensure the expect string for the previous stage appeared in new output
      if (stage === 0 || fresh.includes(COMMANDS[stage - 1].expect)) {
        console.log(`\n>> feeding: ${COMMANDS[stage].feed.trim()}`);
        m.feedString(COMMANDS[stage].feed);
        stage++;
        continue;
      }
    }
  } else if (m.output.slice(seen - 2000).includes(COMMANDS[COMMANDS.length - 1].expect) || m.output.includes('Mem:')) {
    break;
  }
  if (n === 0) break;
}

const ok = COMMANDS.every((c) => m.output.includes(c.expect));
console.log(`\n::VERDICT:: ${ok ? 'PASS' : 'FAIL'} steps=${totalSteps} seconds=${((Date.now() - started) / 1000).toFixed(1)}`);
console.log(`transcript: ${logPath}`);
process.exit(ok ? 0 : 1);
