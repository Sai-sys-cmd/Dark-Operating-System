// Runs the browser version without a browser: the real worker.js, with Node
// standing in for the page. Used by `make test-web`.

const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vm = require("vm");

const site = path.resolve(process.argv[2]);
const wait = (milliseconds) => new Promise((done) => setTimeout(done, milliseconds));

let cells;
let cursor;
let disk;
let ended;
const sounds = [];

// What a worker has in a browser
globalThis.importScripts = (name) => { globalThis.createBochs = require(path.join(site, name)); };
globalThis.close = () => {};
globalThis.fetch = async (name) => new Response(fs.readFileSync(path.join(site, name)));
globalThis.postMessage = (message) => {
  if (message.screen) {
    cells = message.screen;
    cursor = message.cursor;
  }
  if (message.sound) {
    sounds.push(Math.round(message.sound));
  }
  disk = message.disk ?? disk;
  ended = message.off || message.failed ? message : ended;
};
const send = (data) => globalThis.onmessage({ data });

const text = () => cells ? String.fromCharCode(...cells.filter((_, i) => i % 2 === 0)) : "";

async function waitFor(what) {
  for (let i = 0; i < 1500; i++) {
    if (typeof what === "string" ? text().includes(what) : what()) {
      return;
    }
    await wait(10);
  }
  throw new Error(`never saw ${what} in:\n${text().replace(/.{80}/g, "$&\n")}`);
}

async function type(line) {
  for (const character of line + "\n") {
    const scancode = "\0\x001234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ".indexOf(character);
    send({ keys: [[scancode, 1], [scancode, 0]] });
  }
}

async function main() {
  vm.runInThisContext(fs.readFileSync(path.join(site, "worker.js"), "utf8"));

  send({ start: true });
  await waitFor("darkos:/home$ ");
  assert(cursor >= 0, "the cursor should be visible");
  const clock = Date.parse(text().match(/\d{4}-\d\d-\d\d \d\d:\d\d:\d\d/)[0].replace(" ", "T"));
  assert(Math.abs(clock - Date.now()) < 10000, "the clock is wrong");

  await type("selftest");
  await waitFor("All tests passed.");

  await type("touch kept");
  await type("sync");
  await waitFor("Saved.");
  await waitFor(() => disk);
  assert(Buffer.from(disk).includes("kept"), "the file should be on the disk");

  await type("intruder");
  await waitFor("isn't its memory");

  await type("pong");
  await waitFor("P O N G");
  const start = Date.now();
  send({ keys: [[0x02, 1], [0x02, 0]] });
  await waitFor(() => sounds.length > 0);
  assert(Date.now() - start > 1000, "Pong is too fast"); // the ball waits a second before it moves
  send({ keys: [[0x01, 1], [0x01, 0]] });
  await waitFor(() => !text().includes("P1:"));

  await type("crash null");
  await waitFor("Press R to restart");
  send({ keys: [[0x13, 1], [0x13, 0]] });
  await waitFor("Type 'help'");
  await waitFor("darkos:/home$ ");
  await type("ls");
  await waitFor("kept");

  await type("shutdown");
  await waitFor(() => ended);
  assert.deepStrictEqual(ended, { off: true });
  console.log("The browser version works.");
  process.exit(0);
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
