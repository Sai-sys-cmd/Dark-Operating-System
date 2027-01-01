// The page around the PC: draws its screen, passes on keys, plays its speaker
// and keeps its disk. The PC itself is in worker.js.

const COLS = 80, ROWS = 25;
const CELL_WIDTH = 9, CELL_HEIGHT = 16; // in pixels, like a real VGA card

const canvas = document.getElementById("screen");
const message = document.getElementById("message");
const typing = document.getElementById("typing");
const soundButton = document.getElementById("sound");

let worker;
let cells = new Uint8Array(COLS * ROWS * 2);
let cursor = -1;
let font;

// ---- Screen -----------------------------------------------------------------

// The 16 colors of VGA text, as 0xAABBGGRR
const PALETTE = [
  0x000000, 0xAA0000, 0x00AA00, 0xAAAA00, 0x0000AA, 0xAA00AA, 0x0055AA, 0xAAAAAA,
  0x555555, 0xFF5555, 0x55FF55, 0xFFFF55, 0x5555FF, 0xFF55FF, 0x55FFFF, 0xFFFFFF,
].map((color) => (color | 0xFF000000) >>> 0);

const picture = new ImageData(COLS * CELL_WIDTH, ROWS * CELL_HEIGHT);
const pixels = new Uint32Array(picture.data.buffer);
const small = new OffscreenCanvas(picture.width, picture.height);
const smallContext = small.getContext("2d");
const context = canvas.getContext("2d");
let cursorVisible = true;

function drawCell(index) {
  const character = cells[index * 2];
  const color = cells[index * 2 + 1];
  const front = PALETTE[color & 15];
  const back = PALETTE[color >> 4 & 7];
  const joined = character >= 0xC0 && character <= 0xDF; // lines and blocks have no gap
  const left = (index % COLS) * CELL_WIDTH;
  const top = Math.floor(index / COLS) * CELL_HEIGHT;

  for (let y = 0; y < CELL_HEIGHT; y++) {
    const bits = font[character * 32 + y];
    const underline = index === cursor && cursorVisible && (y === 13 || y === 14);
    let at = (top + y) * picture.width + left;
    for (let x = 0; x < 8; x++) {
      pixels[at++] = underline || bits & 0x80 >> x ? front : back;
    }
    pixels[at] = underline || (joined && bits & 1) ? front : back;
  }
}

function draw() {
  if (!font) {
    return;
  }
  for (let i = 0; i < COLS * ROWS; i++) {
    drawCell(i);
  }
  smallContext.putImageData(picture, 0, 0);

  // Enlarge to whole pixels, at least as many as the display has. The browser
  // then only has to shrink it a bit, which stays sharp and even.
  const scale = Math.min(6, Math.ceil(canvas.clientWidth * devicePixelRatio / picture.width)) || 1;
  if (canvas.width !== picture.width * scale) {
    canvas.width = picture.width * scale;
    canvas.height = picture.height * scale;
  }
  context.imageSmoothingEnabled = false;
  context.drawImage(small, 0, 0, canvas.width, canvas.height);
}

let drawRequested = false;
function requestDraw() {
  if (!drawRequested) {
    drawRequested = true;
    requestAnimationFrame(() => {
      drawRequested = false;
      draw();
    });
  }
}

new ResizeObserver(requestDraw).observe(canvas);
setInterval(() => {
  cursorVisible = !cursorVisible || document.activeElement !== canvas;
  if (cursor >= 0) {
    requestDraw();
  }
}, 400);

function rowText(row) {
  const characters = cells.slice(row * COLS * 2, (row + 1) * COLS * 2).filter((_, i) => i % 2 === 0);
  return String.fromCharCode(...characters);
}

function screenText() {
  return Array.from({ length: ROWS }, (_, row) => rowText(row).trimEnd()).join("\n");
}

setInterval(() => {
  const text = screenText();
  const element = document.getElementById("text");
  if (element.textContent !== text) {
    element.textContent = text;
  }
}, 500);

// ---- Sound ------------------------------------------------------------------

let audio;
let volume;
let speaker;
let soundOn = true;

// Browsers only allow sound after a click or key press
function allowSound() {
  if (!audio) {
    audio = new AudioContext({ latencyHint: "interactive" });
    volume = new GainNode(audio, { gain: 0 });
    speaker = new OscillatorNode(audio, { type: "square" });
    speaker.connect(volume).connect(audio.destination);
    speaker.start();
  }
  audio.resume();
}

function playSound(frequency) {
  if (audio) {
    if (frequency) {
      speaker.frequency.value = frequency;
    }
    volume.gain.value = frequency && soundOn ? 0.04 : 0;
  }
}

soundButton.onclick = () => {
  soundOn = !soundOn;
  soundButton.textContent = soundOn ? "Sound on" : "Sound off";
  soundButton.setAttribute("aria-pressed", soundOn);
  playSound(0);
  focusScreen();
};

// ---- Keys -------------------------------------------------------------------

// Where characters are on a US keyboard, which is what DarkOS expects
const SHIFT = 0x2A, CTRL = 0x1D, ENTER = 0x1C, BACKSPACE = 0x0E, C = 0x2E, R = 0x13;
const CHARACTERS = {}; // character -> [scancode, needs shift]
for (const [first, plain, shifted] of [
  [0x02, "1234567890-=", "!@#$%^&*()_+"],
  [0x10, "qwertyuiop[]", "QWERTYUIOP{}"],
  [0x1E, "asdfghjkl;'`", "ASDFGHJKL:\"~"],
  [0x2B, "\\zxcvbnm,./", "|ZXCVBNM<>?"],
  [0x39, " ", " "],
]) {
  for (let i = 0; i < plain.length; i++) {
    CHARACTERS[shifted[i]] = [first + i, true];
    CHARACTERS[plain[i]] = [first + i, false];
  }
}
CHARACTERS["\n"] = [ENTER, false];

const OTHER_KEYS = {
  Enter: ENTER, NumpadEnter: ENTER, Backspace: BACKSPACE, Escape: 0x01, Tab: 0x0F,
  ArrowLeft: 0xCB, ArrowRight: 0xCD, ArrowUp: 0xC8, ArrowDown: 0xD0, Home: 0xC7, End: 0xCF,
  PageUp: 0xC9, PageDown: 0xD1, Delete: 0xD3,
  ShiftLeft: SHIFT, ShiftRight: 0x36, ControlLeft: CTRL, ControlRight: 0x9D,
};

const held = new Map(); // key on the real keyboard -> scancode it is holding down

const send = (...keys) => worker?.postMessage({ keys });

// Presses a character, with or without shift, whatever the user's own layout
// and shift key are doing. The key itself stays down.
function pressCharacter(character, shiftHeld) {
  const [scancode, shift] = CHARACTERS[character];
  if (shift === shiftHeld) {
    send([scancode, 1]);
  } else {
    send([SHIFT, shift ? 1 : 0], [0x36, 0], [scancode, 1], [SHIFT, shiftHeld ? 1 : 0]);
  }
  return scancode;
}

function typeText(text) {
  for (const character of text) {
    if (CHARACTERS[character]) {
      send([pressCharacter(character, false), 0]);
    }
  }
}

function keyDown(event) {
  // Leave the browser's own shortcuts alone, except for the ones DarkOS uses
  if (event.metaKey || event.altKey && !CHARACTERS[event.key]
      || event.ctrlKey && event.key.length === 1 && !"acelsux".includes(event.key.toLowerCase())
      || event.key === "Tab" && event.shiftKey) {
    return;
  }

  let scancode;
  if (OTHER_KEYS[event.code]) {
    scancode = OTHER_KEYS[event.code];
    send([scancode, 1]);
  } else if (event.ctrlKey && event.key.length === 1) {
    scancode = CHARACTERS[event.key.toLowerCase()][0];
    send([scancode, 1]);
  } else if (CHARACTERS[event.key]) {
    scancode = pressCharacter(event.key, event.shiftKey);
  } else {
    return;
  }

  held.set(event.code, scancode);
  event.preventDefault();
  allowSound();
}

function keyUp(event) {
  if (held.has(event.code)) {
    send([held.get(event.code), 0]);
    held.delete(event.code);
    event.preventDefault();
  }
}

function releaseAll() {
  for (const scancode of held.values()) {
    send([scancode, 0]);
  }
  held.clear();
}

canvas.addEventListener("keydown", keyDown);
canvas.addEventListener("keyup", keyUp);
canvas.addEventListener("blur", releaseAll);
canvas.addEventListener("pointerdown", allowSound);

function focusScreen() {
  if (document.activeElement !== typing) { // it would close a phone's keyboard
    canvas.focus({ preventScroll: true });
  }
}

// ---- Buttons ----------------------------------------------------------------

const wait = (milliseconds) => new Promise((done) => setTimeout(done, milliseconds));

const atPrompt = () => cursor >= 0
  && /^[^ :]+:\S*\$ $/.test(rowText(Math.floor(cursor / COLS)).slice(0, cursor % COLS));

// Types a command, after getting out of whatever is running
async function runCommand(command) {
  for (let i = 0; i < 40 && !atPrompt(); i++) {
    if (screenText().includes("Press R to restart")) {
      send([R, 1], [R, 0]);
    } else if (i % 5 === 0) {
      send([CTRL, 1], [C, 1], [C, 0], [CTRL, 0]);
    }
    await wait(150);
  }
  if (atPrompt()) {
    typeText(command + "\n");
  }
}

for (const button of document.querySelectorAll("[data-command]")) {
  button.onclick = () => {
    allowSound();
    focusScreen();
    runCommand(button.dataset.command);
  };
}

document.getElementById("fullscreen").onclick = () => {
  document.documentElement.requestFullscreen?.();
  focusScreen();
};
if (!document.fullscreenEnabled) { // iPhones
  document.getElementById("fullscreen").hidden = true;
}

// Keys for phones. They can be held down, for games.
for (const button of document.querySelectorAll("[data-key]")) {
  const scancode = Number(button.dataset.key);
  button.onpointerdown = (event) => {
    event.preventDefault();
    button.setPointerCapture(event.pointerId);
    allowSound();
    send([scancode, 1]);
  };
  button.onpointerup = button.onpointercancel = () => send([scancode, 0]);
}

document.getElementById("keyboard").onclick = () => {
  allowSound();
  typing.focus({ preventScroll: true });
};

// Phone keyboards don't say which key was pressed. They change text, and may
// replace what they already wrote. So look at what changed. The space at the
// start is there so that there is always something to delete.
typing.value = " ";
typing.addEventListener("input", () => {
  const before = typing.dataset.before ?? " ";
  const after = typing.value;
  let same = 0;
  while (same < before.length && before[same] === after[same]) {
    same++;
  }
  for (let i = same; i < before.length; i++) {
    send([BACKSPACE, 1], [BACKSPACE, 0]);
  }
  typeText(after.slice(same));

  if (after === "" || after.includes("\n")) {
    typing.value = " ";
  }
  typing.dataset.before = typing.value;
});

// ---- Disk -------------------------------------------------------------------

// Kept in this browser, so files that were saved are there next time
function openDatabase() {
  return new Promise((resolve, reject) => {
    const request = indexedDB.open("darkos", 1);
    request.onupgradeneeded = () => request.result.createObjectStore("disks");
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
}

async function loadDisk() {
  const database = await openDatabase();
  return new Promise((resolve, reject) => {
    const request = database.transaction("disks").objectStore("disks").get("disk");
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
}

async function saveDisk(disk) {
  const database = await openDatabase();
  database.transaction("disks", "readwrite").objectStore("disks").put(disk, "disk");
}

// ---- Turning it on ----------------------------------------------------------

function showMessage(text, buttonText) {
  message.textContent = text;
  if (buttonText) {
    const button = document.createElement("button");
    button.textContent = buttonText;
    button.onclick = turnOn;
    message.append(button);
    button.focus({ preventScroll: true });
  }
}

async function turnOn() {
  showMessage("Loading DarkOS");
  held.clear();
  let disk;
  try {
    disk = await loadDisk();
  } catch {
    // Private windows may not allow it. DarkOS then starts with an empty disk.
  }

  worker = new Worker("worker.js");
  worker.onerror = () => showMessage("DarkOS couldn't start. This browser may be too old for it.", "Try again");
  worker.onmessage = ({ data }) => {
    if (data.font) {
      font = data.font;
      showMessage("");
      focusScreen();
    }
    if (data.screen) {
      cells = data.screen;
      cursorVisible ||= cursor !== data.cursor;
      cursor = data.cursor;
      requestDraw();
    }
    if (data.sound !== undefined) {
      playSound(data.sound);
    }
    if (data.disk) {
      saveDisk(data.disk).catch(() => {});
    }
    if (data.off || data.failed) {
      worker = null;
      cells = new Uint8Array(cells.length);
      cursor = -1;
      requestDraw();
      playSound(0);
      showMessage(data.off ? "DarkOS is off" : `DarkOS stopped working (${data.failed})`, "Turn it on");
    }
  };
  worker.postMessage({ start: true, disk });
}

turnOn();
