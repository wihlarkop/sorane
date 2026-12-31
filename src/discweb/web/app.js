/* SPDX-License-Identifier: GPL-3.0-or-later */
(() => {
  "use strict";

  const $ = (id) => document.getElementById(id);

  const state = {
    view: "playing",
    paired: false,
    revision: 0,
    libraryRevision: 0,
    queueVersion: -1,
    data: null,
    artKey: "",
    elapsedAtFetch: 0,
    fetchedAt: 0,
    fetchedMono: 0,
    seeking: false,
    volDragging: false,
    queueOffset: 0,
    queueMore: false,
    libDir: "",
    libQuery: "",
    libOffset: 0,
    libMore: false,
    pendingLrc: null,
    eventAbort: null,
    toastTimer: 0,
    pollBackoff: 1000,
    running: false,
  };

  function el(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined && text !== null) node.textContent = String(text);
    return node;
  }

  function formatTime(sec) {
    const s = Math.max(0, Math.floor(Number(sec) || 0));
    const m = Math.floor(s / 60);
    const r = s % 60;
    return `${m}:${r < 10 ? "0" : ""}${r}`;
  }

  function showToast(msg, isError) {
    const box = $("toast");
    box.textContent = msg;
    box.classList.toggle("error", Boolean(isError));
    box.hidden = false;
    clearTimeout(state.toastTimer);
    state.toastTimer = setTimeout(() => {
      box.hidden = true;
    }, 3200);
  }

  function setConn(text, kind) {
    const pill = $("conn-pill");
    pill.textContent = text;
    pill.className = "pill";
    if (kind === "ok") pill.classList.add("pill-ok");
    else if (kind === "err") pill.classList.add("pill-err");
  }

  let studio = null;

  function getElapsedMs() {
    if (!state.data || !state.data.song) return 0;
    const baseMs = Math.max(0, Number(state.data.elapsed) || 0);
    const durMs = Math.max(0, (Number(state.data.duration) || 0) * 1000);
    if (state.data.playback !== "playing") {
      return durMs > 0 ? Math.min(durMs, baseMs) : baseMs;
    }
    const cur = baseMs + (performance.now() - state.fetchedMono);
    return durMs > 0 ? Math.min(durMs, cur) : cur;
  }

  function setPaired(on) {
    state.paired = on;
    $("pair-view").hidden = on;
    $("main-view").hidden = !on;
    $("desktop-nav").hidden = !on;
    $("mobile-nav").hidden = !on;
    if (!on) {
      state.running = false;
      if (state.eventAbort) {
        state.eventAbort.abort();
        state.eventAbort = null;
      }
      setConn("Not paired", "err");
      $("pin-input").focus();
    }
    if (studio && studio.onPairChange) studio.onPairChange(on);
  }

  function switchView(name) {
    state.view = name;
    document.querySelectorAll(".view").forEach((v) => {
      const active = v.id === `view-${name}`;
      v.hidden = !active;
      v.classList.toggle("active", active);
    });
    document.querySelectorAll(".nav-btn").forEach((b) => {
      b.classList.toggle("active", b.dataset.view === name);
    });
    if (!state.paired) return;
    if (name === "queue") loadQueue(false);
    else if (name === "library") loadLibrary(false);
    else if (name === "eq") loadEq();
    if (studio && studio.onViewChange) studio.onViewChange(name);
  }

  async function api(path, opts) {
    const res = await fetch(path, Object.assign({ credentials: "same-origin", cache: "no-store" }, opts));
    if (res.status === 401 && path !== "/api/pair") {
      setPaired(false);
      throw new Error("Pair to continue");
    }
    return res;
  }

  async function errorText(res) {
    try {
      const t = await res.text();
      return t.trim() || `Request failed (${res.status})`;
    } catch {
      return `Request failed (${res.status})`;
    }
  }

  function updateArt(song) {
    const img = $("cover-img");
    const empty = $("cover-empty");
    if (!song || !song.uri) {
      state.artKey = "";
      img.hidden = true;
      empty.hidden = false;
      return;
    }
    const key = `${song.id}:${song.uri}`;
    if (key === state.artKey) return;
    state.artKey = key;
    const qs = new URLSearchParams({ id: String(song.id), uri: song.uri });
    img.hidden = true;
    empty.hidden = false;
    img.src = `/api/art?${qs.toString()}`;
  }

  $("cover-img").addEventListener("load", () => {
    $("cover-img").hidden = false;
    $("cover-empty").hidden = true;
  });

  $("cover-img").addEventListener("error", () => {
    $("cover-img").hidden = true;
    $("cover-empty").hidden = false;
  });

  function renderState(d) {
    const prevLib = state.libraryRevision;
    const prevQ = state.queueVersion;
    state.data = d;
    state.revision = d.revision || 0;
    state.libraryRevision = d.libraryRevision || 0;
    state.queueVersion = d.queueVersion ?? -1;
    state.elapsedAtFetch = (d.elapsed || 0) / 1000;
    state.fetchedAt = Date.now();
    state.fetchedMono = performance.now();

    const song = d.song;
    $("np-title").textContent = song ? song.title || "Untitled" : "Nothing playing";
    $("np-artist").textContent = song ? song.artist || "Unknown artist" : "—";
    $("np-album").textContent = song && song.album ? song.album : "";
    updateArt(song);

    const dur = Math.max(0, Number(d.duration) || 0);
    const seek = $("seek-range");
    seek.max = String(dur);
    seek.disabled = !song || dur <= 0;
    if (!state.seeking) {
      seek.value = String(Math.min(dur, Math.floor(state.elapsedAtFetch)));
      $("time-cur").textContent = formatTime(state.elapsedAtFetch);
    }
    $("time-dur").textContent = formatTime(dur);

    const playBtn = $("btn-play");
    const playing = d.playback === "playing";
    playBtn.textContent = playing ? "⏸" : "▶";
    playBtn.setAttribute("aria-label", playing ? "Pause" : "Play");

    const shuf = $("btn-shuffle");
    shuf.classList.toggle("active", Boolean(d.shuffle));
    shuf.setAttribute("aria-pressed", String(Boolean(d.shuffle)));

    const rep = $("btn-repeat");
    rep.classList.toggle("active", Boolean(d.repeat));
    rep.setAttribute("aria-pressed", String(Boolean(d.repeat)));

    const vol = $("vol-range");
    const maxVol = Math.max(1, Math.min(100, Number(d.maxVolume) || 100));
    vol.max = String(maxVol);
    if (d.volume >= 0) {
      vol.disabled = false;
      const shown = Math.min(maxVol, Number(d.volume));
      if (!state.volDragging) {
        vol.value = String(shown);
        $("vol-val").textContent = `${shown}%`;
      }
    } else {
      vol.disabled = true;
      $("vol-val").textContent = "—";
    }
    const cap = $("vol-cap");
    if (maxVol < 100) {
      cap.textContent = `Volume limit: ${maxVol}%`;
      cap.hidden = false;
    } else {
      cap.hidden = true;
    }

    const lrcSong = $("lrc-song");
    if (song) {
      const who = song.artist ? ` — ${song.artist}` : "";
      lrcSong.textContent = `Target track: ${song.title || song.uri}${who}`;
    } else {
      lrcSong.textContent = "Play a song on the Disc to upload synced lyrics for it.";
    }
    $("lrc-upload").disabled = !song;

    if (studio && studio.onState) studio.onState(d);

    if (state.view === "queue" && prevQ !== state.queueVersion) loadQueue(false);
    if (state.view === "library" && prevLib !== 0 && prevLib !== state.libraryRevision) loadLibrary(false);
  }

  async function refreshState() {
    const res = await api("/api/state");
    if (!res.ok) throw new Error(await errorText(res));
    const data = await res.json();
    renderState(data);
    setConn("Connected", "ok");
  }

  async function eventLoop() {
    if (state.running) return;
    state.running = true;
    while (state.running && state.paired) {
      const ctrl = new AbortController();
      state.eventAbort = ctrl;
      try {
        const res = await api(`/api/events?since=${encodeURIComponent(String(state.revision))}`, {
          signal: ctrl.signal,
        });
        if (!res.ok) throw new Error(await errorText(res));
        await res.json();
        await refreshState();
        state.pollBackoff = 1000;
      } catch (err) {
        if (!state.running || !state.paired) break;
        if (err && err.name === "AbortError") break;
        setConn("Reconnecting", "err");
        await new Promise((r) => setTimeout(r, state.pollBackoff));
        state.pollBackoff = Math.min(10000, state.pollBackoff * 2);
        try {
          if (state.paired) await refreshState();
        } catch {
          // Next loop iteration retries.
        }
      }
    }
    state.running = false;
  }

  async function sendAction(params, bodyText) {
    const qs = new URLSearchParams(params).toString();
    const opts = { method: "POST" };
    if (bodyText !== undefined) {
      opts.headers = { "Content-Type": "text/plain" };
      opts.body = bodyText;
    }
    try {
      const res = await api(`/api/action?${qs}`, opts);
      if (!res.ok) {
        showToast(await errorText(res), true);
        return false;
      }
      await refreshState();
      return true;
    } catch (err) {
      showToast(err.message || "Action failed", true);
      return false;
    }
  }

  function renderSongList(listEl, items, isQueue, append) {
    if (!append) listEl.replaceChildren();
    const activeId = state.data && state.data.song ? state.data.song.id : -1;
    for (const item of items) {
      const li = el("li", "list-row");
      const main = el("button", "row-main");
      main.type = "button";
      const subParts = [];
      if (item.artist) subParts.push(item.artist);
      if (item.album) subParts.push(item.album);
      main.appendChild(el("span", "row-title", item.kind === "folder" ? `📁 ${item.title}` : item.title || item.uri));
      if (item.kind === "track" && subParts.length) {
        main.appendChild(el("span", "row-sub", subParts.join(" · ")));
      }
      if (isQueue) {
        if (item.id === activeId) li.classList.add("active");
        main.addEventListener("click", () => sendAction({ name: "play-id", id: String(item.id) }));
        const del = el("button", "row-act", "×");
        del.type = "button";
        del.title = "Remove from queue";
        del.setAttribute("aria-label", `Remove ${item.title || "track"}`);
        del.addEventListener("click", async () => {
          if (await sendAction({ name: "remove-id", id: String(item.id) })) loadQueue(false);
        });
        li.appendChild(main);
        li.appendChild(del);
      } else if (item.kind === "folder") {
        main.addEventListener("click", () => {
          state.libDir = item.uri;
          state.libQuery = "";
          $("lib-search").value = "";
          $("lib-clear").hidden = true;
          loadLibrary(false);
        });
        li.appendChild(main);
      } else {
        main.addEventListener("click", async () => {
          if (await sendAction({ name: "add" }, item.uri)) {
            showToast(`Added: ${item.title || item.uri}`);
          }
        });
        const addBtn = el("button", "row-act", "+");
        addBtn.type = "button";
        addBtn.title = "Add to queue";
        addBtn.setAttribute("aria-label", `Add ${item.title || "track"}`);
        addBtn.addEventListener("click", async () => {
          if (await sendAction({ name: "add" }, item.uri)) {
            showToast(`Added: ${item.title || item.uri}`);
          }
        });
        li.appendChild(main);
        li.appendChild(addBtn);
      }
      listEl.appendChild(li);
    }
  }

  async function loadQueue(append) {
    const offset = append ? state.queueOffset : 0;
    try {
      const res = await api(`/api/queue?offset=${offset}`);
      if (!res.ok) {
        showToast(await errorText(res), true);
        return;
      }
      const data = await res.json();
      const items = Array.isArray(data.items) ? data.items : [];
      renderSongList($("queue-list"), items, true, append);
      state.queueOffset = offset + items.length;
      state.queueMore = Boolean(data.more);
      $("queue-empty").hidden = state.queueOffset > 0;
      $("queue-more").hidden = !state.queueMore;
    } catch (err) {
      showToast(err.message || "Could not load queue", true);
    }
  }

  async function loadLibrary(append) {
    const offset = append ? state.libOffset : 0;
    const qs = new URLSearchParams({
      dir: state.libDir,
      q: state.libQuery,
      offset: String(offset),
    });
    $("lib-crumb").textContent = state.libQuery
      ? `Search: "${state.libQuery}"${state.libDir ? ` in /${state.libDir}` : ""}`
      : state.libDir
      ? `/${state.libDir}`
      : "/";
    $("lib-up").hidden = !state.libDir;
    try {
      const res = await api(`/api/library?${qs.toString()}`);
      if (!res.ok) {
        showToast(await errorText(res), true);
        return;
      }
      const data = await res.json();
      const items = Array.isArray(data.items) ? data.items : [];
      renderSongList($("lib-list"), items, false, append);
      state.libOffset = offset + items.length;
      state.libMore = Boolean(data.more);
      $("lib-empty").hidden = state.libOffset > 0;
      $("lib-more").hidden = !state.libMore;
    } catch (err) {
      showToast(err.message || "Could not load library", true);
    }
  }

  async function loadEq() {
    try {
      const res = await api("/api/eq");
      if (!res.ok) {
        showToast(await errorText(res), true);
        return;
      }
      const data = await res.json();
      $("eq-output").textContent = (data.output || "—").toUpperCase();
      const list = $("eq-list");
      list.replaceChildren();
      const presets = [{ id: "", name: "Off" }].concat(Array.isArray(data.presets) ? data.presets : []);
      for (const p of presets) {
        const li = el("li");
        const btn = el("button", "preset-btn");
        btn.type = "button";
        const active = (data.active || "") === p.id;
        if (active) btn.classList.add("active");
        btn.appendChild(el("span", "", p.name));
        if (active) btn.appendChild(el("span", "", "Active"));
        btn.addEventListener("click", async () => {
          const opts = { method: "POST" };
          if (p.id) {
            opts.headers = { "Content-Type": "text/plain" };
            opts.body = p.id;
          }
          const r = await api("/api/eq", opts);
          if (!r.ok) {
            showToast(await errorText(r), true);
            return;
          }
          showToast(`EQ: ${p.name}`);
          loadEq();
        });
        li.appendChild(btn);
        list.appendChild(li);
      }
      $("eq-empty").hidden = presets.length > 1;
    } catch (err) {
      showToast(err.message || "Could not load equalizer", true);
    }
  }

  function showLrcStatus(msg, isError) {
    const s = $("lrc-status");
    s.textContent = msg;
    s.classList.toggle("error", Boolean(isError));
    s.hidden = false;
  }

  async function doLrcUpload(pending, confirmToken) {
    const qs = new URLSearchParams({
      id: String(pending.id),
      uri: pending.uri,
      name: pending.name,
      target: pending.target,
    });
    if (confirmToken) qs.set("confirm", confirmToken);
    const res = await api(`/api/lyrics?${qs.toString()}`, {
      method: "POST",
      headers: { "Content-Type": "application/octet-stream" },
      body: pending.bytes,
    });
    if (res.status === 204) {
      state.pendingLrc = null;
      $("lrc-confirm").hidden = true;
      $("lrc-file").value = "";
      showLrcStatus("Lyrics uploaded.", false);
      showToast("Lyrics uploaded");
      return;
    }
    if (res.status === 409) {
      const ctype = res.headers.get("Content-Type") || "";
      if (ctype.includes("application/json")) {
        const data = await res.json();
        if (data.confirm) {
          state.pendingLrc = Object.assign({}, pending, { confirm: data.confirm });
          $("lrc-confirm-text").textContent = `${data.file || "Lyrics file"} already exists. Replace it?`;
          $("lrc-confirm").hidden = false;
          $("lrc-status").hidden = true;
          return;
        }
      }
    }
    $("lrc-confirm").hidden = true;
    showLrcStatus(await errorText(res), true);
  }

  $("pair-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const pin = $("pin-input").value.trim();
    const errEl = $("pair-error");
    errEl.hidden = true;
    if (!/^\d{6}$/.test(pin)) {
      errEl.textContent = "Enter the 6-digit PIN shown on the Disc.";
      errEl.hidden = false;
      return;
    }
    $("pair-submit").disabled = true;
    try {
      const res = await api("/api/pair", {
        method: "POST",
        headers: { "Content-Type": "text/plain" },
        body: pin,
      });
      if (!res.ok) {
        errEl.textContent = await errorText(res);
        errEl.hidden = false;
        return;
      }
      $("pin-input").value = "";
      setPaired(true);
      await refreshState();
      switchView(state.view);
      eventLoop();
    } catch (err) {
      errEl.textContent = err.message || "Pairing failed";
      errEl.hidden = false;
    } finally {
      $("pair-submit").disabled = false;
    }
  });

  document.querySelectorAll(".nav-btn").forEach((b) => {
    b.addEventListener("click", () => switchView(b.dataset.view));
  });

  $("btn-play").addEventListener("click", () => sendAction({ name: "play-pause" }));
  $("btn-prev").addEventListener("click", () => sendAction({ name: "previous" }));
  $("btn-next").addEventListener("click", () => sendAction({ name: "next" }));
  $("btn-shuffle").addEventListener("click", () => {
    const next = state.data && state.data.shuffle ? "0" : "1";
    sendAction({ name: "shuffle", value: next });
  });
  $("btn-repeat").addEventListener("click", () => {
    const next = state.data && state.data.repeat ? "0" : "1";
    sendAction({ name: "repeat", value: next });
  });

  $("seek-range").addEventListener("input", () => {
    state.seeking = true;
    $("time-cur").textContent = formatTime($("seek-range").value);
  });
  $("seek-range").addEventListener("change", () => {
    state.seeking = false;
    if (!state.data || !state.data.song) return;
    sendAction({ name: "seek", id: String(state.data.song.id), value: $("seek-range").value });
  });

  $("vol-range").addEventListener("input", () => {
    state.volDragging = true;
    $("vol-val").textContent = `${$("vol-range").value}%`;
  });
  $("vol-range").addEventListener("change", () => {
    state.volDragging = false;
    sendAction({ name: "volume", value: $("vol-range").value });
  });

  $("queue-refresh").addEventListener("click", () => loadQueue(false));
  $("queue-more").addEventListener("click", () => loadQueue(true));

  $("lib-up").addEventListener("click", () => {
    const idx = state.libDir.lastIndexOf("/");
    state.libDir = idx >= 0 ? state.libDir.slice(0, idx) : "";
    loadLibrary(false);
  });
  $("lib-search-form").addEventListener("submit", (e) => {
    e.preventDefault();
    state.libQuery = $("lib-search").value.trim();
    $("lib-clear").hidden = !state.libQuery;
    loadLibrary(false);
  });
  $("lib-clear").addEventListener("click", () => {
    state.libQuery = "";
    $("lib-search").value = "";
    $("lib-clear").hidden = true;
    loadLibrary(false);
  });
  $("lib-more").addEventListener("click", () => loadLibrary(true));

  $("lrc-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    $("lrc-status").hidden = true;
    $("lrc-confirm").hidden = true;
    if (!state.data || !state.data.song) {
      showLrcStatus("No song is currently playing.", true);
      return;
    }
    const file = $("lrc-file").files && $("lrc-file").files[0];
    if (!file) {
      showLrcStatus("Choose a .lrc file first.", true);
      return;
    }
    if (!/\.lrc$/i.test(file.name)) {
      showLrcStatus("Only .lrc files are accepted.", true);
      return;
    }
    if (file.size === 0 || file.size > 65536) {
      showLrcStatus("File must be between 1 byte and 64 KB.", true);
      return;
    }
    try {
      const bytes = new Uint8Array(await file.arrayBuffer());
      await doLrcUpload({
        id: state.data.song.id,
        uri: state.data.song.uri,
        name: file.name,
        target: $("lrc-target").value,
        bytes,
      });
    } catch (err) {
      showLrcStatus(err.message || "Upload failed.", true);
    }
  });

  $("lrc-replace").addEventListener("click", async () => {
    if (!state.pendingLrc) return;
    try {
      await doLrcUpload(state.pendingLrc, state.pendingLrc.confirm);
    } catch (err) {
      showLrcStatus(err.message || "Replace failed.", true);
    }
  });

  $("lrc-cancel").addEventListener("click", () => {
    state.pendingLrc = null;
    $("lrc-confirm").hidden = true;
  });

  // Smooth local progress clock while playing (does not poll the server).
  setInterval(() => {
    if (!state.paired || !state.data || state.data.playback !== "playing" || state.seeking) return;
    const dur = Number(state.data.duration) || 0;
    const cur = state.elapsedAtFetch + (Date.now() - state.fetchedAt) / 1000;
    const shown = dur > 0 ? Math.min(dur, cur) : cur;
    $("time-cur").textContent = formatTime(shown);
    if (dur > 0) $("seek-range").value = String(Math.floor(shown));
  }, 500);

  if (window.DiscLyricStudio) {
    studio = window.DiscLyricStudio.init({
      api,
      errorText,
      showToast,
      sendAction,
      getState: () => state.data,
      getView: () => state.view,
      isPaired: () => state.paired,
      getElapsedMs,
      el,
    });
  }

  (async () => {
    try {
      await refreshState();
      setPaired(true);
      eventLoop();
    } catch {
      setPaired(false);
    }
  })();
})();
