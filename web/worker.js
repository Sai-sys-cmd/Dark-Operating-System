// Runs the PC, away from the page so neither can hold up the other.
//
// The page sends { start, disk } and { keys }. It gets back { screen }
// whenever that changes, { sound }, { disk } when files were saved, { font }
// once, and { off } or { failed } at the end.

importScripts("bochs.js");

const SLICE = 10; // milliseconds the PC runs for between looking at the keyboard
const DISK_SIZE = 1024 * 1024;

let pc;
let keys = [];     // [scancode, pressed], still to be handed to the PC
let behind = 0;    // how many milliseconds the PC has to catch up
let last;          // when it last ran
let lastFrame = 0;
let lastSound = 0;
let savedDisk;     // what the page already has
let turnedOff = false;

onmessage = async ({ data }) => {
  if (data.start) {
    try {
      await start(data.disk);
      setInterval(checkDisk, 500);
      loop();
    } catch (error) {
      postMessage({ failed: String(error) });
    }
  }
  if (data.keys) {
    keys.push(...data.keys);
  }
};

async function download(name) {
  const response = await fetch(name);
  if (!response.ok) {
    throw new Error(`${name}: ${response.status}`);
  }
  return new Uint8Array(await response.arrayBuffer());
}

function emptyDisk() {
  const disk = new Uint8Array(DISK_SIZE);
  disk.set(new TextEncoder().encode("DARKFS01")); // tells DarkOS it may use it
  return disk;
}

async function start(disk) {
  const files = ["bios.bin", "vgabios.bin", "kernel.iso"];
  const [module, ...contents] = await Promise.all([
    createBochs({
      print() {},
      printErr(text) { turnedOff ||= text.includes("soft power off"); },
    }),
    ...files.map(download),
  ]);
  pc = module;
  files.forEach((name, i) => pc.FS.writeFile("/" + name, contents[i]));
  savedDisk = disk ?? emptyDisk();
  pc.FS.writeFile("/disk.img", savedDisk);
  pc.FS.writeFile("/bochsrc", `
    display_library: nogui
    cpu: model=corei5_lynnfield_750, ips=40000000
    megs: 32
    romimage: file=/bios.bin
    vgaromimage: file=/vgabios.bin
    vga: extension=vbe, update_freq=60, realtime=0
    ata0: enabled=1, ioaddr1=0x1f0, ioaddr2=0x3f0, irq=14
    ata1: enabled=1, ioaddr1=0x170, ioaddr2=0x370, irq=15
    ata0-master: type=disk, path=/disk.img, mode=flat
    ata1-master: type=cdrom, path=/kernel.iso, status=inserted
    boot: cdrom
    clock: sync=none, time0=${Math.floor(Date.now() / 1000)}
    speaker: enabled=1, mode=gui
    log: /dev/null
    panic: action=report
  `.replace(/^ +/gm, ""));

  try {
    pc.callMain(["-q", "-f", "/bochsrc"]);
  } catch (error) {
    if (error !== "unwind") { // that one means it's ready, see build.sh
      throw error;
    }
  }
}

function screen() {
  const start = pc._darkos_screen();
  return pc.HEAPU8.slice(start, start + 80 * 25 * 2);
}

// Before DarkOS appears there is nothing to see or do, so don't wait for the
// clock and start as fast as possible.
function isStarting() {
  const text = screen().filter((_, i) => i % 2 === 0);
  return !String.fromCharCode(...text).includes("DarkOS");
}

function loop() {
  const now = performance.now();
  behind = Math.min(behind + now - (last ?? now), 100); // e.g. the tab was hidden
  last = now;

  try {
    if (isStarting()) {
      while (performance.now() - now < 30) {
        pc._darkos_run(SLICE * 1000);
      }
      behind = 0;
    }
    while (behind >= SLICE) {
      // Not all at once, because the keyboard only remembers a few
      for (const [scancode, pressed] of keys.splice(0, 2)) {
        pc._darkos_key(scancode, pressed);
      }
      pc._darkos_run(SLICE * 1000);
      behind -= SLICE;

      const sound = pc._darkos_sound();
      if (sound !== lastSound) {
        postMessage({ sound });
        lastSound = sound;
      }
      if (performance.now() - now > 50) {
        behind = 0; // this device can't keep up, so let the PC run slower
      }
    }
  } catch (error) {
    checkDisk();
    postMessage(turnedOff ? { off: true } : { failed: String(error) });
    close();
    return;
  }

  if (pc._darkos_frame() !== lastFrame) {
    if (!lastFrame) {
      const font = pc._darkos_font();
      postMessage({ font: pc.HEAPU8.slice(font, font + 256 * 32) });
    }
    lastFrame = pc._darkos_frame();
    postMessage({ screen: screen(), cursor: pc._darkos_cursor() });
  }
  setTimeout(loop, SLICE / 2);
}

function checkDisk() {
  const disk = pc.FS.readFile("/disk.img");
  if (disk.some((byte, i) => byte !== savedDisk[i])) {
    savedDisk = disk;
    postMessage({ disk });
  }
}
