// SPDX-License-Identifier: MIT
// 12-Step Program installer page, as steps: 1 choose (SID, ZX or tank), 2 connect, 3 prepare, 4 restart, 5 install, done.
//   M-VAVE firmware   3 writes the installer over Web MIDI (pocketinstall.js), 4 the power cycle, 5 DFU
//   12-Step Program   3 restarts it into the bootloader (Web Serial, 1200-baud touch), 5 DFU
//   bootloader        straight to 5
// DFU is smcpad.js's engine (window.SMCPAD).
import { prepare, findStock, InstallError } from "./pocketinstall.js";

const SMCPAD = window.SMCPAD;
const VID = 0x1209, PID_DFU = 0x0002, PID_APP = 0x0003;
const $ = (s, root = document) => root.querySelector(s);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const steps = [1, 2, 3, 4, 5, 6].map((n) => $(`#s${n}`));
// The flavours' images, by the radio's value; files.app is the chosen one.
const FLAVOURS = { sid: { key: "app_sid", name: "12-Step Program SID" }, zx: { key: "app_zx", name: "12-Step Program ZX" },
                   tank: { key: "app", name: "12-Step Program Tank" } };
let files = null, apps = {}, midi = null, mode = null, stock = null, flavour = "sid", version = "";

function step(n, state, summary = "") {
  const el = steps[n - 1];
  el.dataset.state = state;
  $(".sum", el).textContent = summary;
}
function open(n) {
  steps.forEach((el, i) => { if (el.dataset.state === "active" && i !== n - 1) el.dataset.state = "pending"; });
  step(n, "active");
  steps[n - 1].scrollIntoView({ block: "nearest", behavior: "smooth" });
}
function msg(n, text, kind = "") {
  const m = $(".msg", steps[n - 1]);
  m.textContent = text;
  m.className = "msg" + (kind ? " " + kind : "");
}
function bar(n, pct) {
  const b = $(".bar", steps[n - 1]);
  b.hidden = pct === null;
  if (pct !== null) b.firstElementChild.style.width = `${pct}%`;
}
const guard = (e) => { e.preventDefault(); e.returnValue = ""; };
function busy(on, ...buttons) {
  buttons.forEach((b) => { b.disabled = on; });
  if (on) window.addEventListener("beforeunload", guard);
  else window.removeEventListener("beforeunload", guard);
}
function fail(n, e) {
  if (e && e.name === "NotFoundError") return msg(n, "Nothing picked. Press the button again.", "bad");
  msg(n, (e instanceof InstallError ? e.message : `Unexpected error: ${e && e.message}`) + " Try again, or reload the page.", "bad");
}

async function sha256(bytes) {
  const d = new Uint8Array(await crypto.subtle.digest("SHA-256", bytes));
  return [...d].map((b) => b.toString(16).padStart(2, "0")).join("");
}

async function load() {
  for (let n = 1; n <= 6; n++) step(n, n === 1 ? "active" : "pending");
  try {
    if (!navigator.requestMIDIAccess || !navigator.usb) throw new Error("This browser cannot reach the Pocket. Use desktop Chrome, Edge or Opera.");
    if (!window.isSecureContext) throw new Error("Open this page over https.");
    const meta = await (await fetch("firmware/latest.json", { cache: "no-store" })).json();
    const got = {};
    for (const [key, f] of Object.entries(meta.files)) {
      const r = await fetch(`firmware/${f.file}`, { cache: "no-store" });
      if (!r.ok) throw new Error(`${f.file}: HTTP ${r.status}`);
      got[key] = new Uint8Array(await r.arrayBuffer());
      if ((await sha256(got[key])) !== f.sha256) throw new Error("The firmware did not download intact. Reload the page.");
    }
    for (const [name, f] of Object.entries(FLAVOURS)) {
      if (!got[f.key]) continue;
      const v = SMCPAD.validateAppArea(got[f.key], meta.files[f.key].file);
      if (!v.ok) throw new Error(`The firmware file is not valid: ${v.reason}.`);
      apps[name] = got[f.key].subarray(0, v.size);
    }
    if (!apps.tank) throw new Error("The firmware is missing. Reload the page.");
    // A site without a flavour's image yet offers the others only.
    for (const name of Object.keys(FLAVOURS)) {
      if (apps[name]) continue;
      const radio = $(`input[name="flavour"][value="${name}"]`);
      radio.disabled = true;
      radio.closest(".flavour").setAttribute("aria-disabled", "true");
    }
    files = { app: apps.tank, install: got.install, bootArea: got.boot };
    version = meta.version;
    $("#fw").textContent = `Firmware: 12-Step Program ${version}.`;
    $("#connect").disabled = !$("#agree").checked;
  } catch (e) {
    msg(1, e.message, "bad");
    $("#choose").disabled = true;
  }
}

const dfuGranted = async () => (await navigator.usb.getDevices()).find((d) => d.vendorId === VID && d.productId === PID_DFU) || null;
const appPort = () => midi && [...midi.inputs.values()].some((p) => /12-step program|pocket drums/i.test(p.name || ""));

function choose() {
  flavour = $('input[name="flavour"]:checked').value;
  if (!apps[flavour]) return msg(1, "That firmware is not on this site yet.", "bad");
  files.app = apps[flavour];
  const name = FLAVOURS[flavour].name;
  $("#fw").textContent = `Firmware: ${name} ${version}.`;
  $("#flavour-done").textContent = name;
  msg(1, "");
  step(1, "done", { sid: "SID", zx: "ZX", tank: "Tank" }[flavour]);
  open(2);
}

async function connect() {
  const btn = $("#connect");
  busy(true, btn);
  msg(2, "Looking…");
  try {
    if (!midi) {
      try { midi = await navigator.requestMIDIAccess({ sysex: true }); } catch {
        throw new InstallError("midi", "MIDI access was refused. Allow it in the site settings, then reload.");
      }
    }
    if (stock) { stock.link.close(); stock = null; }
    if (await dfuGranted()) mode = "boot";
    else if ((stock = await findStock(midi))) mode = "stock";
    else if (appPort()) mode = "app";
    else throw new InstallError("none", "No Pocket found. Is it on, with a data cable, and no other MIDI app open?");
    msg(2, "");
    if (mode === "stock") {
      step(2, "done", "M-VAVE firmware");
      $(".title", steps[2]).textContent = "Prepare";
      $(".what", steps[2]).textContent = "Writes a small installer to the Pocket. About 30 seconds.";
      open(3);
    } else if (mode === "app") {
      step(2, "done", "12-Step Program, to update");
      $(".title", steps[2]).textContent = "Update mode";
      $(".what", steps[2]).textContent = "Restarts the Pocket into update mode. Pick its port in the list.";
      open(3);
    } else {
      step(2, "done", "waiting for the firmware");
      step(3, "skipped", "not needed");
      step(4, "skipped", "not needed");
      open(5);
    }
  } catch (e) {
    fail(2, e);
  }
  busy(false, btn);
}

async function stepTwo() {
  const btn = $("#prepare");
  busy(true, btn);
  try {
    if (mode === "stock") {
      bar(3, 0);
      await prepare(stock.link, files, (k, a) => {
        if (k === "check") msg(3, "Reading the Pocket…");
        if (k === "write") { msg(3, `Writing ${a}%`); bar(3, a); }
        if (k === "verify") msg(3, "Checking…");
        if (k === "sector0") msg(3, "Finishing…");
      });
      stock.link.close();
      stock = null;
      bar(3, null);
      msg(3, "");
      step(3, "done", "installer written");
      open(4);
    } else {
      if (!navigator.serial) throw new InstallError("serial", "This browser has no Web Serial. Use desktop Chrome or Edge.");
      const port = await navigator.serial.requestPort({ filters: [{ usbVendorId: VID, usbProductId: PID_APP }] });
      msg(3, "Restarting…");
      await SMCPAD.touch1200(port);
      let dev = null;
      for (let i = 0; i < 40 && !(dev = await dfuGranted()); i++) await sleep(250);
      msg(3, "");
      step(3, "done", "in update mode");
      step(4, "skipped", "not needed");
      open(5);
      if (dev) await flash(dev);
    }
  } catch (e) {
    fail(3, e);
  }
  busy(false, btn);
}

async function pick() {
  return (await dfuGranted()) || (await navigator.usb.requestDevice({ filters: [{ vendorId: VID, productId: PID_DFU }] }));
}

async function stepThree() {
  const btn = $("#continue");
  busy(true, btn);
  try {
    const dev = await pick();
    msg(4, "");
    step(4, "done", "Pocket found");
    open(5);
    await flash(dev);
  } catch (e) {
    fail(steps[3].dataset.state === "active" ? 4 : 5, e);
  }
  busy(false, btn);
}

async function stepFour() {
  const btn = $("#write");
  busy(true, btn);
  try {
    await flash(await pick());
  } catch (e) {
    fail(5, e);
  }
  busy(false, btn);
}

async function flash(device) {
  const s = steps[4];
  $("#write", s).hidden = true;
  $(".hint", s).hidden = true;
  try {
    msg(5, "Writing… keep the Pocket connected.");
    bar(5, 0);
    const dfu = new SMCPAD.Dfu(device);
    try {
      await dfu.open();
      await dfu.download(0, files.app, {
        block: (n, total) => { const p = Math.round((100 * n) / total); bar(5, p); msg(5, `Writing ${p}%`); },
        manifest: () => msg(5, "Checking…"),
      });
    } finally {
      await dfu.close();
    }
    msg(5, "Starting…");
    for (let i = 0; i < 60 && !appPort(); i++) await sleep(250);
    bar(5, null);
    msg(5, "");
    step(5, "done", "firmware written");
    open(6);
    if (!appPort()) $(".sum", steps[5]).textContent = "if the pads stay dark, switch it off and on";
  } catch (e) {
    bar(5, null);
    $("#write", s).hidden = false;
    $(".hint", s).hidden = false;
    throw e;
  }
}

$("#agree").addEventListener("change", (e) => { $("#connect").disabled = !files || !e.target.checked; });
$("#choose").addEventListener("click", choose);
$("#connect").addEventListener("click", connect);
$("#prepare").addEventListener("click", stepTwo);
$("#continue").addEventListener("click", stepThree);
$("#write").addEventListener("click", stepFour);
load();
