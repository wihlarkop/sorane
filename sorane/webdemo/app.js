/* SPDX-License-Identifier: GPL-3.0-or-later */
(function () {
  "use strict";

  /* Follow the website theme, and drop the standalone header/footer when embedded. */
  const root = document.documentElement;
  const lightQuery = window.matchMedia("(prefers-color-scheme: light)");
  function syncTheme() {
    let stored = null;
    try {
      stored = localStorage.getItem("starlight-theme");
    } catch (_) {}
    root.dataset.theme =
      stored === "light" || stored === "dark" ? stored : lightQuery.matches ? "light" : "dark";
  }
  syncTheme();
  lightQuery.addEventListener("change", syncTheme);
  window.addEventListener("storage", syncTheme);
  root.classList.toggle("embedded", window.self !== window.top);

  /* Body colour of the mockup, shared with the website home page. */
  const DISC_KEY = "sorane-disc-color";
  const swatches = document.querySelectorAll("[data-disc-color]");
  function syncDisc() {
    let color = null;
    try {
      color = localStorage.getItem(DISC_KEY);
    } catch (_) {}
    showDisc(["white", "teal", "pink"].includes(color) ? color : "black");
  }
  function showDisc(color) {
    document.documentElement.dataset.disc = color;
    swatches.forEach(function (el) {
      el.setAttribute("aria-pressed", String(el.dataset.discColor === color));
    });
  }
  swatches.forEach(function (el) {
    el.addEventListener("click", function () {
      showDisc(el.dataset.discColor);
      try {
        localStorage.setItem(DISC_KEY, el.dataset.discColor);
      } catch (_) {}
    });
  });
  syncDisc();
  window.addEventListener("storage", syncDisc);

  const STORAGE_PREFIX = "sorane-webdemo-v1:";
  const DEMO_DIR = "/demo";
  const SCR_W = 360;
  const SCR_H = 360;

  const canvas = document.getElementById("screen");
  const maskEl = document.getElementById("screen-mask");
  const loadingEl = document.getElementById("loading-overlay");
  const statusEl = document.getElementById("status-line");
  const resetBtn = document.getElementById("reset-demo-btn");
  const ctx = canvas.getContext("2d");
  const frameData = ctx.createImageData(SCR_W, SCR_H);

  let ready = false;
  let displayOn = true;
  let displayDeg = 0;
  let activePointerId = null;

  function setStatus(msg) {
    if (statusEl) {
      statusEl.textContent = msg;
    }
  }

  function toBase64(bytes) {
    let bin = "";
    for (let i = 0; i < bytes.length; i++) {
      bin += String.fromCharCode(bytes[i]);
    }
    return btoa(bin);
  }

  function fromBase64(str) {
    const bin = atob(str);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) {
      out[i] = bin.charCodeAt(i);
    }
    return out;
  }

  function ensureDir(FS, path) {
    const parts = path.split("/").filter(Boolean);
    let cur = "";
    for (const part of parts) {
      cur += "/" + part;
      try {
        FS.mkdir(cur);
      } catch (_) {
        /* directory already exists */
      }
    }
  }

  function walkDir(FS, dir, out) {
    let entries;
    try {
      entries = FS.readdir(dir);
    } catch (_) {
      return;
    }
    for (const name of entries) {
      if (name === "." || name === "..") {
        continue;
      }
      const full = dir + "/" + name;
      let stat;
      try {
        stat = FS.stat(full);
      } catch (_) {
        continue;
      }
      if (FS.isDir(stat.mode)) {
        walkDir(FS, full, out);
      } else if (FS.isFile(stat.mode)) {
        out.push(full);
      }
    }
  }

  function storageSync(save) {
    const FS = window.Module && window.Module.FS;
    if (!FS || typeof localStorage === "undefined") {
      return;
    }
    try {
      if (save) {
        const files = [];
        walkDir(FS, DEMO_DIR, files);
        const keep = new Set();
        for (const path of files) {
          if (path.endsWith(".new") || path.endsWith(".tmp")) {
            continue;
          }
          const key = STORAGE_PREFIX + path;
          keep.add(key);
          const data = FS.readFile(path);
          localStorage.setItem(key, toBase64(data));
        }
        const stale = [];
        for (let i = 0; i < localStorage.length; i++) {
          const k = localStorage.key(i);
          if (k && k.startsWith(STORAGE_PREFIX) && !keep.has(k)) {
            stale.push(k);
          }
        }
        for (const k of stale) {
          localStorage.removeItem(k);
        }
      } else {
        for (let i = 0; i < localStorage.length; i++) {
          const k = localStorage.key(i);
          if (!k || !k.startsWith(STORAGE_PREFIX)) {
            continue;
          }
          const path = k.slice(STORAGE_PREFIX.length);
          if (!path.startsWith(DEMO_DIR + "/")) {
            continue;
          }
          const slash = path.lastIndexOf("/");
          if (slash > 0) {
            ensureDir(FS, path.slice(0, slash));
          }
          const raw = localStorage.getItem(k);
          if (raw !== null) {
            FS.writeFile(path, fromBase64(raw));
          }
        }
      }
    } catch (_) {
      /* Ignore storage quota or private-mode restrictions. */
    }
  }

  function paint(heapU8, ptr) {
    const dst = frameData.data;
    const total = SCR_W * SCR_H * 4;
    for (let i = 0; i < total; i += 4) {
      const p = ptr + i;
      dst[i] = heapU8[p + 2];
      dst[i + 1] = heapU8[p + 1];
      dst[i + 2] = heapU8[p];
      dst[i + 3] = 255;
    }
    ctx.putImageData(frameData, 0, 0);
  }

  function setDisplay(on, degrees) {
    displayOn = !!on;
    displayDeg = ((degrees % 360) + 360) % 360;
    maskEl.classList.toggle("is-off", !displayOn);
    canvas.style.transform = displayDeg ? "rotate(" + displayDeg + "deg)" : "";
    setStatus(displayOn ? "Ready — click or drag the screen, or use the buttons." : "Screen off — press Power (P) to wake.");
  }

  function mapPoint(clientX, clientY) {
    const rect = maskEl.getBoundingClientRect();
    const vx = ((clientX - rect.left) / rect.width) * SCR_W;
    const vy = ((clientY - rect.top) / rect.height) * SCR_H;
    const dx = vx - SCR_W / 2;
    const dy = vy - SCR_H / 2;
    let lx = vx;
    let ly = vy;
    if (displayDeg === 90) {
      lx = SCR_W / 2 + dy;
      ly = SCR_H / 2 - dx;
    } else if (displayDeg === 180) {
      lx = SCR_W / 2 - dx;
      ly = SCR_H / 2 - dy;
    } else if (displayDeg === 270) {
      lx = SCR_W / 2 - dy;
      ly = SCR_H / 2 + dx;
    }
    return {
      x: Math.max(0, Math.min(SCR_W - 1, Math.round(lx))),
      y: Math.max(0, Math.min(SCR_H - 1, Math.round(ly))),
    };
  }

  function sendPointer(ev, pressed) {
    if (!ready || !displayOn) {
      return;
    }
    const pt = mapPoint(ev.clientX, ev.clientY);
    window.Module._webdemo_pointer(pt.x, pt.y, pressed ? 1 : 0);
  }

  function flashButton(action) {
    const els = document.querySelectorAll('[data-action="' + action + '"]');
    els.forEach(function (el) {
      el.classList.add("is-active");
      setTimeout(function () {
        el.classList.remove("is-active");
      }, 140);
    });
  }

  function triggerAction(action) {
    if (!ready) {
      return;
    }
    flashButton(action);
    window.Module._webdemo_action(action);
  }

  canvas.addEventListener("pointerdown", function (ev) {
    if (!ready || !displayOn || ev.button > 0) {
      return;
    }
    activePointerId = ev.pointerId;
    try {
      canvas.setPointerCapture(ev.pointerId);
    } catch (_) {}
    canvas.focus({ preventScroll: true });
    sendPointer(ev, true);
    ev.preventDefault();
  });

  canvas.addEventListener("pointermove", function (ev) {
    if (activePointerId !== ev.pointerId) {
      return;
    }
    sendPointer(ev, true);
    ev.preventDefault();
  });

  function finishPointer(ev) {
    if (activePointerId !== ev.pointerId) {
      return;
    }
    activePointerId = null;
    sendPointer(ev, false);
    try {
      canvas.releasePointerCapture(ev.pointerId);
    } catch (_) {}
    ev.preventDefault();
  }

  canvas.addEventListener("pointerup", finishPointer);
  canvas.addEventListener("pointercancel", finishPointer);

  canvas.addEventListener(
    "wheel",
    function (ev) {
      if (!ready || !displayOn || !ev.deltaY) {
        return;
      }
      const step = ev.deltaY > 0 ? 1 : -1;
      if (window.Module._webdemo_scroll(step)) {
        ev.preventDefault();
      }
    },
    { passive: false }
  );

  document.querySelectorAll("[data-action]").forEach(function (btn) {
    btn.addEventListener("click", function () {
      const action = parseInt(btn.getAttribute("data-action"), 10);
      if (!Number.isNaN(action)) {
        triggerAction(action);
      }
    });
  });

  if (resetBtn) {
    resetBtn.addEventListener("click", function () {
      try {
        const keys = [];
        for (let i = 0; i < localStorage.length; i++) {
          const k = localStorage.key(i);
          if (k && k.startsWith(STORAGE_PREFIX)) {
            keys.push(k);
          }
        }
        keys.forEach(function (k) {
          localStorage.removeItem(k);
        });
      } catch (_) {}
      window.location.reload();
    });
  }

  const KEY_EDIT = {
    Enter: 1,
    Backspace: 2,
    Delete: 3,
    ArrowLeft: 4,
    ArrowRight: 5,
    Home: 6,
    End: 7,
  };

  document.addEventListener("keydown", function (ev) {
    if (!ready || ev.ctrlKey || ev.metaKey || ev.altKey) {
      return;
    }
    const tag = ev.target && ev.target.tagName;
    if (tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT") {
      return;
    }

    if (ev.key.length === 1) {
      const code = ev.key.charCodeAt(0);
      if (code >= 32 && code <= 126 && window.Module._webdemo_text(code)) {
        ev.preventDefault();
        return;
      }
    }
    if (KEY_EDIT[ev.key] && window.Module._webdemo_key(KEY_EDIT[ev.key])) {
      ev.preventDefault();
      return;
    }

    switch (ev.key) {
      case " ":
        ev.preventDefault();
        triggerAction(1);
        break;
      case "ArrowUp":
      case "+":
      case "=":
        ev.preventDefault();
        triggerAction(2);
        break;
      case "ArrowDown":
      case "-":
        ev.preventDefault();
        triggerAction(3);
        break;
      case "ArrowLeft":
      case "[":
        ev.preventDefault();
        triggerAction(4);
        break;
      case "ArrowRight":
      case "]":
        ev.preventDefault();
        triggerAction(5);
        break;
      case "Escape":
      case "Backspace":
        ev.preventDefault();
        triggerAction(6);
        break;
      case "p":
      case "P":
        ev.preventDefault();
        triggerAction(0);
        break;
      case "l":
      case "L":
        ev.preventDefault();
        triggerAction(12);
        break;
      case "s":
      case "S":
        ev.preventDefault();
        triggerAction(13);
        break;
      case "1":
        ev.preventDefault();
        triggerAction(7);
        break;
      case "2":
        ev.preventDefault();
        triggerAction(8);
        break;
      default:
        break;
    }
  });

  window.addEventListener("pagehide", function () {
    if (ready) {
      window.Module._webdemo_save();
    }
  });

  document.addEventListener("visibilitychange", function () {
    if (ready && document.visibilityState === "hidden") {
      window.Module._webdemo_save();
    }
  });

  window.Module = {
    webdemoStorage: storageSync,
    webdemoPaint: paint,
    webdemoDisplay: setDisplay,
    webdemoReady: function () {
      ready = true;
      if (loadingEl) {
        loadingEl.classList.add("hidden");
      }
      setStatus("Ready — click or drag the screen, or use the buttons.");
    },
    print: function (text) {
      if (text) {
        console.log("[discui]", text);
      }
    },
    printErr: function (text) {
      if (text) {
        console.warn("[discui]", text);
      }
    },
  };
})();
