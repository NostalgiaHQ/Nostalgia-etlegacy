// A real server on a real map: fetches the game's files from Splash Damage, starts our server with bots, asks it how it
// is, changes the map and stops it. Node 24 runs it as it is: node .github/live-server.ts <etlded-*.tar.gz> <empty folder>
// The game's files stay in that folder. They belong to id Software and Splash Damage and are never passed on.
import { spawn, spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import { createSocket } from "node:dgram";
import fs from "node:fs";
import path from "node:path";
import { pipeline } from "node:stream/promises";
import { Readable, Transform } from "node:stream";
import { createInflateRaw } from "node:zlib";

const ARCHIVE = "https://cdn.splashdamage.com/downloads/games/wet/et260b.x86_full.zip";
const ARCHIVE_SHA256 = "2a8fef8e8558efffcad658bb9a8b12df8740418b3514142350eba3b7641eb3e0";
const PACKS = ["pak0.pk3", "pak1.pk3", "pak2.pk3", "mp_bin.pk3"];
const PORT = 27960;
const BOTS = 8;
const PASSWORD = "only-for-this-test";

const [engineArchive, folder] = process.argv.slice(2).map((it) => path.resolve(it));
if (!engineArchive || !folder) throw new Error("node live-server.ts <etlded-*.tar.gz> <empty folder>");
const windows = process.platform === "win32";
const started = Date.now();
const say = (...words: unknown[]) => console.log(`${((Date.now() - started) / 1000).toFixed(1)} s`, ...words);
const sleep = (ms: number) => new Promise((done) => setTimeout(done, ms));
const check = (right: boolean, what: string) => {
  say(right ? "ok  " : "FAIL", what);
  if (!right) throw new Error(what);
};

function untar(archive: string, into: string, ...members: string[]) {
  fs.mkdirSync(into, { recursive: true });
  // Git's own tar on Windows takes C: for another computer.
  const tar = windows ? "C:\\Windows\\System32\\tar.exe" : "tar";
  const run = spawnSync(tar, ["-xf", archive, "-C", into, ...members], { encoding: "utf8" });
  check(run.status === 0, `unpack ${path.basename(archive)} ${run.stderr.slice(0, 300)}`);
}

async function download(to: string) {
  const answer = await fetch(ARCHIVE);
  check(answer.ok && answer.body !== null, `Splash Damage answers ${answer.status}`);
  const hash = createHash("sha256");
  const count = new Transform({
    transform(bytes, _, done) {
      hash.update(bytes);
      done(null, bytes);
    },
  });
  await pipeline(Readable.fromWeb(answer.body as never), count, fs.createWriteStream(to));
  check(hash.digest("hex") === ARCHIVE_SHA256, "the archive is the one we know");
}

/** Writes the file of a zip whose name ends in `end` to `to`. Splash Damage's holds the installer and a readme. */
async function unzipOne(zip: string, end: string, to: string) {
  const size = fs.statSync(zip).size;
  const file = fs.openSync(zip, "r");
  const read = (at: number, length: number) => {
    const bytes = Buffer.alloc(length);
    fs.readSync(file, bytes, 0, length, at);
    return bytes;
  };
  const tail = read(Math.max(0, size - 4096), Math.min(size, 4096));
  const last = tail.lastIndexOf(Buffer.from("PK\x05\x06", "latin1"));
  check(last >= 0, "the zip has its list of files");
  const list = read(tail.readUInt32LE(last + 16), tail.readUInt32LE(last + 12));
  const found = [];
  for (let at = 0; at + 46 <= list.length; ) {
    const name = list.toString("latin1", at + 46, at + 46 + list.readUInt16LE(at + 28));
    const [method, packed, local] = [list.readUInt16LE(at + 10), list.readUInt32LE(at + 20), list.readUInt32LE(at + 42)];
    say(`in the zip: ${name}, method ${method} (0 stored, 8 packed), ${packed} bytes`);
    if (name.endsWith(end)) found.push({ method, packed, local });
    at += 46 + name.length + list.readUInt16LE(at + 30) + list.readUInt16LE(at + 32);
  }
  check(found.length === 1, `one ${end} in the zip`);
  const { method, packed, local } = found[0]!;
  const head = read(local, 30);
  const from = local + 30 + head.readUInt16LE(26) + head.readUInt16LE(28);
  fs.closeSync(file);
  const source = fs.createReadStream(zip, { start: from, end: from + packed - 1 });
  if (method === 0) await pipeline(source, fs.createWriteStream(to));
  else await pipeline(source, createInflateRaw(), fs.createWriteStream(to));
}

/** The installer is a shell script with an archive behind it. The script is never run. */
async function unpackInstaller(run: string, into: string) {
  const file = fs.openSync(run, "r");
  const head = Buffer.alloc(65536);
  fs.readSync(file, head, 0, head.length, 0);
  fs.closeSync(file);
  const from = head.indexOf(Buffer.from([0x0a, 0x1f, 0x8b, 0x08])) + 1;
  check(from > 0, `the installer's archive starts at byte ${from}, after ${head.subarray(0, from).toString("latin1").split("\n").length - 1} lines`);
  const rest = run + ".tar.gz";
  await pipeline(fs.createReadStream(run, { start: from }), fs.createWriteStream(rest));
  untar(rest, into);
  fs.rmSync(rest);
}

function ask(text: string, wait = 1500): Promise<string> {
  return new Promise((done) => {
    const socket = createSocket("udp4");
    let answer = "";
    const finish = () => {
      clearTimeout(limit);
      socket.close();
      done(answer);
    };
    const limit = setTimeout(finish, wait);
    socket.on("error", finish);
    socket.on("message", (bytes) => {
      answer += bytes.subarray(4).toString("latin1");
      if (text === "getstatus") finish();
    });
    socket.send(Buffer.from(`\xff\xff\xff\xff${text}`, "latin1"), PORT, "127.0.0.1");
  });
}
const command = (text: string) => ask(`rcon ${PASSWORD} ${text}`, 700);

async function until(what: string, seconds: number, test: () => Promise<boolean>) {
  const from = Date.now();
  while (Date.now() - from < seconds * 1000) {
    if (server.exitCode !== null || server.signalCode !== null) break;
    if (await test()) return check(true, `${what} (${((Date.now() - from) / 1000).toFixed(1)} s)`);
    await sleep(250);
  }
  check(false, what);
}
const onMap = (map: string) => async () => {
  const lines = (await ask("getstatus")).split("\n").filter(Boolean);
  return new RegExp(`\\\\mapname\\\\${map}(\\\\|$)`, "i").test(lines[1] ?? "") && lines.length - 2 >= BOTS;
};

fs.mkdirSync(folder, { recursive: true });
const game = path.join(folder, "game");
if (!fs.existsSync(path.join(game, "etmain", "pak0.pk3"))) {
  const zip = path.join(folder, "et.zip");
  const run = path.join(folder, "et.run");
  await download(zip);
  await unzipOne(zip, ".run", run);
  fs.rmSync(zip);
  await unpackInstaller(run, game);
  fs.rmSync(run);
}
for (const pack of PACKS) {
  const bytes = fs.readFileSync(path.join(game, "etmain", pack));
  say(pack, bytes.length, createHash("sha256").update(bytes).digest("hex"));
}
say("the licence:", fs.readdirSync(game, { recursive: true }).map(String).filter((it) => /eula|licen[cs]e/i.test(it)).join(", "));

// As Nostalgia's server app lays it out: the game's files apart, the program and its home folder together.
const engine = path.join(folder, "engine");
const home = path.join(engine, "home");
untar(engineArchive, engine);
fs.mkdirSync(home, { recursive: true });
fs.renameSync(path.join(engine, "legacy"), path.join(home, "legacy"));
const settings = {
  rconpassword: PASSWORD, g_customConfig: "", g_doWarmup: 0, g_warmup: 5, match_minplayers: 0, sv_allowDownload: 0,
  g_complaintlimit: 0, vote_allow_kick: 0, bots_count: BOTS, bots_skill: "1 5", bots_report: 1,
};
fs.writeFileSync(path.join(home, "legacy", "live.cfg"), Object.entries(settings).map(([name, value]) => `set ${name} "${value}"\n`).join(""));
const set = {
  dedicated: 1, fs_basepath: game, fs_homepath: home, fs_game: "legacy", net_ip: "127.0.0.1", net_port: PORT,
  sv_maxclients: 20, g_gametype: 2, sv_pure: 1, com_ansiColor: 0, sv_master1: "", sv_master2: "",
};
const args = Object.entries(set).flatMap(([name, value]) => ["+set", name, String(value)]);
const program = path.join(engine, windows ? "etlded.exe" : "etlded");
const server = spawn(program, [...args, "+exec", "live.cfg", "+map", "oasis"], { cwd: engine, stdio: ["pipe", "pipe", "pipe"] });
let log = "";
for (const stream of [server.stdout, server.stderr]) stream.on("data", (bytes) => (log += bytes.toString("latin1")));
let failed = false;
try {
  await until("on Oasis, with every bot in the game", 90, onMap("oasis"));
  await until("the bots know the map", 60, async () => log.includes("way finder ready"));
  await until("somebody was hit", 120, async () => /Kill: \d+/.test(log));
  // Each of these ended the server before upstream's fix. The last one ends the match.
  for (const ref of ["referee", "unreferee", "surrender", "surrender allies"]) await command(`ref ${ref}`);
  await until("still there after a referee's commands", 5, async () => (await ask("getstatus")).includes("statusResponse"));
  await command("map battery");
  await until("on Battery, with every bot in the game", 90, onMap("battery"));
  if (!windows) {
    server.stdin.write("echo a pipe works\n");
    await until("it takes commands from a pipe", 5, async () => log.includes("a pipe works"));
  }
  const stopping = Date.now();
  await command("quit");
  for (let i = 0; i < 40 && server.exitCode === null && server.signalCode === null; i++) await sleep(250);
  check(server.exitCode === 0, `stops by itself: code ${server.exitCode}, ${Date.now() - stopping} ms`);
  say("kept:", fs.readdirSync(path.join(home, "legacy"), { recursive: true }).join(", "));
} catch (error) {
  failed = true;
  console.log(String(error));
} finally {
  if (server.exitCode === null && server.signalCode === null) server.kill("SIGKILL");
  const lines = log.split("\n").filter((line) => !/Userinfo: |bots: /.test(line));
  const trouble = lines.filter((line) => /error|couldn't|failed|warning|not found|unknown/i.test(line));
  console.log(`\n${trouble.length} lines that tell of trouble:\n${[...new Set(trouble)].slice(0, 40).join("\n")}`);
  if (failed) console.log(`\nThe last lines:\n${lines.slice(-60).join("\n")}`);
}
process.exit(failed ? 1 : 0);
