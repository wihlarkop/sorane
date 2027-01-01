/* SPDX-License-Identifier: GPL-3.0-or-later */
(() => {
  "use strict";

  const MAX_LINES = 2000;
  const MAX_BYTES = 65536;
  const MAX_UNDO = 64;
  const MAX_MS = 359999990;
  const NUDGE_MS = 200;
  const META_KEYS = new Set([
    "ar", "ti", "al", "au", "by", "re", "ve", "length", "offset",
    "id", "hash", "la", "lang", "kana", "sign", "qq", "total", "tool", "#",
  ]);

  const $ = (id) => document.getElementById(id);
  const encoder = new TextEncoder();

  function pad2(n) {
    return n < 10 ? `0${n}` : String(n);
  }

  function formatStampBody(ms) {
    const totalCs = Math.max(0, Math.min(35999999, Math.round(ms / 10)));
    const cs = totalCs % 100;
    const totalSec = Math.floor(totalCs / 100);
    const sec = totalSec % 60;
    const min = Math.floor(totalSec / 60);
    return `${pad2(min)}:${pad2(sec)}.${pad2(cs)}`;
  }

  function formatStamp(ms) {
    return `[${formatStampBody(ms)}]`;
  }

  function formatDur(sec) {
    const s = Math.max(0, Math.floor(Number(sec) || 0));
    return `${pad2(Math.floor(s / 60))}:${pad2(s % 60)}`;
  }

  function parseStampToken(body) {
    const m = /^(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?$/.exec(body);
    if (!m) return null;
    const min = Number(m[1]);
    const sec = Number(m[2]);
    if (sec >= 60) return null;
    let msFrac = 0;
    if (m[3] !== undefined) {
      const f = Number(m[3]);
      msFrac = m[3].length === 1 ? f * 100 : m[3].length === 2 ? f * 10 : f;
    }
    const ms = (min * 60 + sec) * 1000 + msFrac;
    return ms <= MAX_MS ? ms : null;
  }

  function parseTimeInput(raw) {
    const s = raw.trim().replace(/^\[/, "").replace(/\]$/, "").trim();
    if (!s) return null;
    const mmss = parseStampToken(s);
    if (mmss !== null) return mmss;
    const secMatch = /^(\d{1,5})(?:[.:](\d{1,3}))?$/.exec(s);
    if (!secMatch) return Number.NaN;
    const sec = Number(secMatch[1]);
    let msFrac = 0;
    if (secMatch[2] !== undefined) {
      const f = Number(secMatch[2]);
      msFrac = secMatch[2].length === 1 ? f * 100 : secMatch[2].length === 2 ? f * 10 : f;
    }
    const ms = sec * 1000 + msFrac;
    return ms <= MAX_MS ? ms : Number.NaN;
  }

  function cleanText(raw) {
    return String(raw || "")
      .replace(/^\ufeff/, "")
      .replace(/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/g, "");
  }

  function stripInlineStamps(text) {
    return text
      .replace(/<\d{1,3}:\d{1,2}(?:[.:]\d{1,3})?(?:-\d+)?>/g, "")
      .replace(/\[\d{1,3}:\d{1,2}(?:[.:]\d{1,3})?(?:-\d+)?\]/g, "");
  }

  function parseLyricsText(raw, stripTimestamps) {
    const normalized = cleanText(raw).replace(/\r\n/g, "\n").replace(/\r/g, "\n");
    const rawLines = normalized.split("\n");
    if (rawLines.length > 1 && rawLines[rawLines.length - 1] === "") {
      rawLines.pop();
    }

    const lines = [];
    const metaLines = [];
    let offsetMs = 0;
    let truncated = false;

    for (const rawLine of rawLines) {
      if (lines.length >= MAX_LINES) {
        truncated = true;
        break;
      }
      const trimmed = rawLine.trim();
      const metaMatch = /^\[([a-zA-Z#]+):([^\]]*)\]$/.exec(trimmed);
      if (metaMatch && META_KEYS.has(metaMatch[1].toLowerCase())) {
        if (metaMatch[1].toLowerCase() === "offset") {
          const parsedOff = Number.parseInt(metaMatch[2].trim(), 10);
          if (Number.isFinite(parsedOff)) offsetMs = parsedOff;
        } else if (!stripTimestamps && metaLines.length < 32) {
          metaLines.push(trimmed);
        }
        continue;
      }

      if (stripTimestamps) {
        const cleaned = stripInlineStamps(rawLine).replace(/^\s+/, "").replace(/\s+$/, "");
        lines.push({ ms: null, text: cleaned });
        continue;
      }

      let pos = 0;
      const stamps = [];
      while (pos < rawLine.length) {
        while (pos < rawLine.length && (rawLine[pos] === " " || rawLine[pos] === "\t")) {
          pos++;
        }
        if (rawLine[pos] !== "[") break;
        const close = rawLine.indexOf("]", pos + 1);
        if (close < 0) break;
        const token = rawLine.slice(pos + 1, close);
        const dashSplit = token.split("-")[0];
        const ms = parseStampToken(dashSplit);
        if (ms === null) break;
        stamps.push(ms);
        pos = close + 1;
      }

      const rest = stripInlineStamps(rawLine.slice(pos)).replace(/^\s+/, "").replace(/\s+$/, "");
      if (stamps.length > 0) {
        for (const sMs of stamps) {
          if (lines.length >= MAX_LINES) {
            truncated = true;
            break;
          }
          lines.push({ ms: Math.max(0, Math.min(MAX_MS, sMs - offsetMs)), text: rest });
        }
      } else {
        lines.push({ ms: null, text: rest });
      }
    }

    return { lines, metaLines, truncated };
  }

  function safeFilenameFromUri(uri) {
    const base = uri ? uri.split("/").pop() || "lyrics" : "lyrics";
    const dot = base.lastIndexOf(".");
    const stem = dot > 0 ? base.slice(0, dot) : base;
    const safe = stem.replace(/[\\/:*?"<>|\x00-\x1f]/g, "_").replace(/^\.+/, "");
    return `${safe || "lyrics"}.lrc`;
  }

  function init(bridge) {
    const studio = {
      lines: [],
      metaLines: [],
      selected: -1,
      editing: -1,
      activePlay: -1,
      preview: false,
      dirty: false,
      boundUri: "",
      boundTitle: "",
      undoStack: [],
      pendingSave: null,
      pendingLoadAction: null,
      rowEls: [],
      tickTimer: 0,
    };

    function setStatus(msg, isError) {
      const el = $("studio-status");
      if (!msg) {
        el.hidden = true;
        return;
      }
      el.textContent = msg;
      el.classList.toggle("error", Boolean(isError));
      el.hidden = false;
    }

    function pushUndo(entry) {
      if (studio.undoStack.length >= MAX_UNDO) studio.undoStack.shift();
      studio.undoStack.push(entry);
      $("studio-undo").disabled = false;
    }

    function serializeLrc() {
      const out = [];
      for (const m of studio.metaLines) out.push(m);
      let stampedCount = 0;
      let skippedUnstamped = 0;
      for (const line of studio.lines) {
        if (line.ms !== null) {
          out.push(`${formatStamp(line.ms)}${line.text}`);
          stampedCount++;
        } else if (line.text.length > 0) {
          skippedUnstamped++;
        }
      }
      const text = out.join("\n") + (out.length ? "\n" : "");
      const bytes = encoder.encode(text);
      return { text, bytes, stampedCount, skippedUnstamped };
    }

    function updateMetaBar() {
      const { bytes, stampedCount, skippedUnstamped } = serializeLrc();
      const total = studio.lines.length;
      const kb = `${bytes.length} B / 64 KB`;
      let info = `${kb} · ${stampedCount}/${total} stamped`;
      if (skippedUnstamped > 0) info += ` (${skippedUnstamped} unstamped)`;
      const bytesEl = $("studio-bytes");
      bytesEl.textContent = info;
      bytesEl.classList.toggle("is-over", bytes.length > MAX_BYTES);

      const d = bridge.getState();
      const hasSong = Boolean(d && d.song);
      $("studio-export").disabled = total === 0 || bytes.length === 0;
      $("studio-save").disabled = !hasSong || stampedCount === 0 || bytes.length === 0 || bytes.length > MAX_BYTES;
    }

    function updateMismatchBanner() {
      const d = bridge.getState();
      const song = d && d.song ? d.song : null;
      const box = $("studio-mismatch");
      if (!studio.dirty || !studio.boundUri || (song && song.uri === studio.boundUri)) {
        box.hidden = true;
        return;
      }
      const currentName = song ? song.title || song.uri : "nothing";
      $("studio-mismatch-text").textContent =
        `Unsaved lyrics belong to "${studio.boundTitle || studio.boundUri}", while Disc is on "${currentName}".`;
      $("studio-rebind").hidden = !song;
      box.hidden = false;
    }

    function updateControls() {
      const hasLines = studio.lines.length > 0;
      const sel = studio.selected >= 0 && studio.selected < studio.lines.length ? studio.lines[studio.selected] : null;
      const stamped = Boolean(sel && sel.ms !== null);
      const d = bridge.getState();
      const hasSong = Boolean(d && d.song);

      $("studio-stamp").disabled = !hasLines;
      $("studio-skip").disabled = !hasLines || studio.selected >= studio.lines.length - 1;
      $("studio-nudge-back").disabled = !stamped;
      $("studio-nudge-fwd").disabled = !stamped;
      $("studio-seek-line").disabled = !stamped || !hasSong;
      $("studio-undo").disabled = studio.undoStack.length === 0;

      const previewLabel = $("studio-stamp-next");
      if (!hasLines) {
        previewLabel.textContent = "Space · Load lyrics first";
      } else if (!sel) {
        previewLabel.textContent = "Space · Select a line";
      } else {
        const snippet = sel.text ? sel.text.slice(0, 42) : "♪ (blank / cue)";
        previewLabel.textContent = `Space · #${studio.selected + 1}: ${snippet}`;
      }
    }

    function findActivePlayIndex(elapsedMs) {
      let bestIdx = -1;
      let bestMs = -1;
      for (let i = 0; i < studio.lines.length; i++) {
        const ms = studio.lines[i].ms;
        if (ms !== null && ms <= elapsedMs && ms >= bestMs) {
          bestMs = ms;
          bestIdx = i;
        }
      }
      return bestIdx;
    }

    function updateLivePlaybackUi() {
      const d = bridge.getState();
      const hasSong = Boolean(d && d.song);
      const elapsedMs = hasSong ? bridge.getElapsedMs() : 0;
      $("studio-elapsed").textContent = formatStampBody(elapsedMs);
      $("studio-duration").textContent = formatDur(hasSong ? d.duration : 0);

      const nextActive = hasSong ? findActivePlayIndex(elapsedMs) : -1;
      if (nextActive !== studio.activePlay) {
        if (studio.activePlay >= 0 && studio.rowEls[studio.activePlay]) {
          studio.rowEls[studio.activePlay].classList.remove("active-play");
        }
        studio.activePlay = nextActive;
        if (nextActive >= 0 && studio.rowEls[nextActive]) {
          studio.rowEls[nextActive].classList.add("active-play");
          if (studio.preview && bridge.getView() === "lyrics") {
            studio.rowEls[nextActive].scrollIntoView({ block: "nearest", behavior: "smooth" });
          }
        }
      }

      if (studio.preview) {
        const prev = nextActive > 0 ? studio.lines[nextActive - 1] : null;
        const cur = nextActive >= 0 ? studio.lines[nextActive] : null;
        const next = nextActive >= 0 && nextActive + 1 < studio.lines.length
          ? studio.lines[nextActive + 1]
          : nextActive < 0 && studio.lines.length > 0
          ? studio.lines[0]
          : null;
        $("studio-prev-line").textContent = prev ? prev.text || "♪" : "";
        $("studio-cur-line").textContent = cur ? cur.text || "♪ (instrumental / break)" : "Waiting for timestamp...";
        $("studio-next-line").textContent = next ? next.text || "♪" : "";
      }
    }

    function selectLine(idx, shouldScroll) {
      if (studio.lines.length === 0) {
        studio.selected = -1;
        updateControls();
        return;
      }
      const clamped = Math.max(0, Math.min(studio.lines.length - 1, idx));
      if (studio.selected >= 0 && studio.rowEls[studio.selected]) {
        studio.rowEls[studio.selected].classList.remove("selected");
      }
      studio.selected = clamped;
      const row = studio.rowEls[clamped];
      if (row) {
        row.classList.add("selected");
        if (shouldScroll) row.scrollIntoView({ block: "nearest", behavior: "smooth" });
      }
      updateControls();
    }

    function renderLines() {
      const list = $("studio-lines");
      list.replaceChildren();
      studio.rowEls = [];
      $("studio-empty").hidden = studio.lines.length > 0;

      for (let i = 0; i < studio.lines.length; i++) {
        const line = studio.lines[i];
        const li = bridge.el("li", "studio-row");
        if (i === studio.selected) li.classList.add("selected");
        if (i === studio.activePlay) li.classList.add("active-play");
        if (!line.text) li.classList.add("cue");

        li.appendChild(bridge.el("span", "studio-ln", String(i + 1)));

        if (studio.editing === i) {
          const form = bridge.el("form", "studio-ts-edit");
          const input = bridge.el("input", "input studio-ts-input");
          input.type = "text";
          input.value = line.ms !== null ? formatStampBody(line.ms) : "";
          input.placeholder = "mm:ss.xx";
          input.setAttribute("aria-label", `Edit timestamp for line ${i + 1}`);
          const okBtn = bridge.el("button", "btn btn-sm btn-primary", "Set");
          okBtn.type = "submit";
          const cancelBtn = bridge.el("button", "btn btn-sm", "×");
          cancelBtn.type = "button";
          cancelBtn.setAttribute("aria-label", "Cancel time edit");

          form.addEventListener("submit", (e) => {
            e.preventDefault();
            const parsed = parseTimeInput(input.value);
            if (Number.isNaN(parsed)) {
              setStatus("Invalid time. Use mm:ss.xx (or leave blank to clear).", true);
              input.focus();
              return;
            }
            setStatus("");
            pushUndo({ kind: "line", index: i, prevMs: line.ms, prevSelected: studio.selected });
            line.ms = parsed;
            studio.dirty = true;
            studio.editing = -1;
            renderLines();
            updateMetaBar();
            updateControls();
            updateMismatchBanner();
            $("studio-lines").focus();
          });
          cancelBtn.addEventListener("click", () => {
            studio.editing = -1;
            renderLines();
            $("studio-lines").focus();
          });
          input.addEventListener("keydown", (e) => {
            if (e.key === "Escape") {
              e.preventDefault();
              studio.editing = -1;
              renderLines();
              $("studio-lines").focus();
            }
          });
          form.appendChild(input);
          form.appendChild(okBtn);
          form.appendChild(cancelBtn);
          li.appendChild(form);
          setTimeout(() => {
            input.focus();
            input.select();
          }, 0);
        } else {
          const tsBtn = bridge.el(
            "button",
            line.ms !== null ? "studio-ts stamped" : "studio-ts",
            line.ms !== null ? formatStamp(line.ms) : "[--:--.--]"
          );
          tsBtn.type = "button";
          tsBtn.title = "Tap to edit timestamp";
          tsBtn.setAttribute("aria-label", `Edit timestamp for line ${i + 1}`);
          tsBtn.addEventListener("click", () => {
            studio.selected = i;
            studio.editing = i;
            renderLines();
            updateControls();
          });
          li.appendChild(tsBtn);
        }

        const textBtn = bridge.el(
          "button",
          "studio-text",
          line.text ? line.text : "♪ (instrumental / break)"
        );
        textBtn.type = "button";
        textBtn.addEventListener("click", () => {
          selectLine(i, false);
          if (studio.preview && line.ms !== null) {
            seekToMs(line.ms);
          }
          $("studio-lines").focus();
        });
        li.appendChild(textBtn);

        if (line.ms !== null && studio.editing !== i) {
          const clrBtn = bridge.el("button", "studio-row-clear", "×");
          clrBtn.type = "button";
          clrBtn.title = "Clear timestamp";
          clrBtn.setAttribute("aria-label", `Clear timestamp on line ${i + 1}`);
          clrBtn.addEventListener("click", () => {
            pushUndo({ kind: "line", index: i, prevMs: line.ms, prevSelected: studio.selected });
            line.ms = null;
            studio.dirty = true;
            studio.selected = i;
            renderLines();
            updateMetaBar();
            updateControls();
            updateMismatchBanner();
          });
          li.appendChild(clrBtn);
        }

        list.appendChild(li);
        studio.rowEls.push(li);
      }

      updateLivePlaybackUi();
    }

    function applyParsedLyrics(raw, stripTimestamps, opts) {
      const parsed = parseLyricsText(raw, stripTimestamps);
      studio.lines = parsed.lines;
      studio.metaLines = parsed.metaLines;
      studio.selected = parsed.lines.length > 0 ? 0 : -1;
      studio.editing = -1;
      studio.activePlay = -1;
      studio.undoStack = [];
      studio.pendingSave = null;
      $("studio-confirm").hidden = true;

      const d = bridge.getState();
      const song = d && d.song ? d.song : null;
      if (opts && opts.fromDisc && song) {
        studio.boundUri = song.uri;
        studio.boundTitle = song.title || song.uri;
        studio.dirty = false;
      } else {
        studio.boundUri = song ? song.uri : "";
        studio.boundTitle = song ? song.title || song.uri : "";
        studio.dirty = parsed.lines.length > 0 && !(opts && opts.clean);
      }

      renderLines();
      updateMetaBar();
      updateControls();
      updateMismatchBanner();

      if (parsed.truncated) {
        setStatus(`Loaded first ${MAX_LINES} lines (Disc limit).`, true);
      } else if (opts && opts.statusMsg) {
        setStatus(opts.statusMsg, false);
      } else {
        setStatus("");
      }
      if (parsed.lines.length > 0) $("studio-lines").focus();
    }

    function guardDiscard(action) {
      if (!studio.dirty || studio.lines.length === 0) {
        action();
        return;
      }
      studio.pendingLoadAction = action;
      $("studio-discard-confirm").hidden = false;
    }

    async function loadFromDisc() {
      const d = bridge.getState();
      if (!d || !d.song) {
        setStatus("Play a song on the Disc first to load its .lrc.", true);
        return;
      }
      const song = d.song;
      const qs = new URLSearchParams({
        id: String(song.id),
        uri: song.uri,
        target: "auto",
      });
      setStatus("Loading .lrc from Disc...", false);
      try {
        const res = await bridge.api(`/api/lyrics?${qs.toString()}`);
        if (res.status === 404) {
          $("studio-input-panel").hidden = false;
          $("studio-toggle-input").setAttribute("aria-expanded", "true");
          setStatus("No existing .lrc found on Disc. Paste plain lyrics or import a file to start syncing.", false);
          return;
        }
        if (!res.ok) {
          setStatus(await bridge.errorText(res), true);
          return;
        }
        const data = await res.json();
        const text = typeof data.text === "string" ? data.text : "";
        $("studio-raw").value = text;
        if (data.target === "track" || data.target === "lyrics") {
          $("studio-target").value = data.target;
        }
        applyParsedLyrics(text, false, {
          fromDisc: true,
          statusMsg: `Loaded ${data.file || ".lrc"} from Disc (${data.target || "track"}).`,
        });
      } catch (err) {
        setStatus(`Load failed: ${err.message || "network error"}.`, true);
      }
    }

    function stampSelected() {
      if (studio.lines.length === 0) return;
      if (studio.selected < 0) studio.selected = 0;
      const idx = studio.selected;
      const line = studio.lines[idx];
      const d = bridge.getState();
      const rawMs = d && d.song ? bridge.getElapsedMs() : 0;
      const stampedMs = Math.max(0, Math.min(MAX_MS, Math.round(rawMs)));

      pushUndo({ kind: "line", index: idx, prevMs: line.ms, prevSelected: idx });
      line.ms = stampedMs;
      studio.dirty = true;
      studio.editing = -1;
      if (idx + 1 < studio.lines.length) {
        studio.selected = idx + 1;
      }
      renderLines();
      updateMetaBar();
      updateControls();
      updateMismatchBanner();
      if (studio.rowEls[studio.selected]) {
        studio.rowEls[studio.selected].scrollIntoView({ block: "nearest", behavior: "smooth" });
      }
    }

    function undo() {
      const entry = studio.undoStack.pop();
      if (!entry) return;
      if (entry.kind === "bulk") {
        for (let i = 0; i < studio.lines.length && i < entry.stamps.length; i++) {
          studio.lines[i].ms = entry.stamps[i];
        }
      } else if (entry.index >= 0 && entry.index < studio.lines.length) {
        studio.lines[entry.index].ms = entry.prevMs;
      }
      studio.selected = Math.max(0, Math.min(studio.lines.length - 1, entry.prevSelected));
      studio.editing = -1;
      studio.dirty = true;
      renderLines();
      updateMetaBar();
      updateControls();
      updateMismatchBanner();
      if (studio.rowEls[studio.selected]) {
        studio.rowEls[studio.selected].scrollIntoView({ block: "nearest", behavior: "smooth" });
      }
    }

    function nudgeSelected(deltaMs) {
      if (studio.selected < 0 || studio.selected >= studio.lines.length) return;
      const idx = studio.selected;
      const line = studio.lines[idx];
      if (line.ms === null) return;
      const next = Math.max(0, Math.min(MAX_MS, line.ms + deltaMs));
      if (next === line.ms) return;
      pushUndo({ kind: "line", index: idx, prevMs: line.ms, prevSelected: idx });
      line.ms = next;
      studio.dirty = true;
      renderLines();
      updateMetaBar();
      updateControls();
      updateMismatchBanner();
    }

    async function seekToMs(ms) {
      const d = bridge.getState();
      if (!d || !d.song) return;
      const dur = Math.max(0, Number(d.duration) || 0);
      const sec = Math.max(0, Math.min(dur > 0 ? dur : Math.floor(ms / 1000), Math.floor(ms / 1000)));
      await bridge.sendAction({ name: "seek", id: String(d.song.id), value: String(sec) });
    }

    function seekSelected() {
      if (studio.selected < 0 || studio.selected >= studio.lines.length) return;
      const line = studio.lines[studio.selected];
      if (line.ms === null) return;
      seekToMs(line.ms);
    }

    function exportLocal() {
      const { text, stampedCount, skippedUnstamped } = serializeLrc();
      if (!text) {
        setStatus("Nothing to export.", true);
        return;
      }
      const d = bridge.getState();
      const uri = studio.boundUri || (d && d.song ? d.song.uri : "");
      const filename = safeFilenameFromUri(uri);
      const blob = new Blob([text], { type: "text/plain;charset=utf-8" });
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = filename;
      document.body.appendChild(a);
      a.click();
      document.body.removeChild(a);
      setTimeout(() => URL.revokeObjectURL(url), 1000);
      let msg = `Exported ${filename} (${stampedCount} stamped lines).`;
      if (skippedUnstamped > 0) msg += ` ${skippedUnstamped} unstamped lines omitted.`;
      setStatus(msg, false);
    }

    async function postLyrics(pending, confirmToken) {
      const qs = new URLSearchParams({
        id: String(pending.id),
        uri: pending.uri,
        name: pending.name,
        target: pending.target,
      });
      if (confirmToken) qs.set("confirm", confirmToken);

      $("studio-save").disabled = true;
      $("studio-replace").disabled = true;
      try {
        const res = await bridge.api(`/api/lyrics?${qs.toString()}`, {
          method: "POST",
          headers: { "Content-Type": "application/octet-stream" },
          body: pending.bytes,
        });
        if (res.status === 204) {
          studio.pendingSave = null;
          studio.dirty = false;
          studio.boundUri = pending.uri;
          $("studio-confirm").hidden = true;
          let msg = `Saved ${pending.name} to Disc.`;
          if (pending.skippedUnstamped > 0) {
            msg += ` (${pending.skippedUnstamped} unstamped lines omitted.)`;
          }
          setStatus(msg, false);
          updateMismatchBanner();
          bridge.showToast("Lyrics saved to Disc");
          return;
        }
        if (res.status === 409) {
          const ctype = res.headers.get("Content-Type") || "";
          if (ctype.includes("application/json")) {
            const data = await res.json();
            if (data.confirm) {
              studio.pendingSave = Object.assign({}, pending, { confirm: data.confirm });
              $("studio-confirm-text").textContent =
                `${data.file || pending.name} already exists on Disc. Replace it?`;
              $("studio-confirm").hidden = false;
              setStatus("Confirmation needed before replacing existing .lrc. Your edits are preserved.", false);
              return;
            }
          }
        }
        $("studio-confirm").hidden = true;
        const errMsg = await bridge.errorText(res);
        setStatus(`Save failed: ${errMsg}. Your edits are still in the editor — retry or Export .lrc.`, true);
      } catch (err) {
        $("studio-confirm").hidden = true;
        setStatus(
          `Save failed: ${err.message || "offline"}. Your edits are still in the editor — retry or Export .lrc.`,
          true
        );
      } finally {
        $("studio-replace").disabled = false;
        updateMetaBar();
      }
    }

    function saveToDisc() {
      setStatus("");
      $("studio-confirm").hidden = true;
      const d = bridge.getState();
      if (!d || !d.song) {
        setStatus("Play a song on the Disc to save lyrics for it (or Export .lrc locally).", true);
        return;
      }
      const song = d.song;
      if (studio.dirty && studio.boundUri && studio.boundUri !== song.uri) {
        setStatus(
          `Editor holds unsaved lyrics for "${studio.boundTitle || studio.boundUri}". Click "Bind to current track" above or Export .lrc first.`,
          true
        );
        return;
      }
      const { bytes, stampedCount, skippedUnstamped } = serializeLrc();
      if (stampedCount === 0) {
        setStatus("Stamp at least one line before saving to Disc.", true);
        return;
      }
      if (bytes.length === 0 || bytes.length > MAX_BYTES) {
        setStatus("Lyrics exceed the 64 KB Disc limit. Shorten or export locally.", true);
        return;
      }
      postLyrics({
        id: song.id,
        uri: song.uri,
        name: safeFilenameFromUri(song.uri),
        target: $("studio-target").value,
        bytes,
        skippedUnstamped,
      });
    }

    $("studio-play").addEventListener("click", () => bridge.sendAction({ name: "play-pause" }));
    $("studio-back5").addEventListener("click", () => {
      const d = bridge.getState();
      if (!d || !d.song) return;
      seekToMs(Math.max(0, bridge.getElapsedMs() - 5000));
    });
    $("studio-fwd5").addEventListener("click", () => {
      const d = bridge.getState();
      if (!d || !d.song) return;
      seekToMs(bridge.getElapsedMs() + 5000);
    });

    $("studio-preview-btn").addEventListener("click", () => {
      studio.preview = !studio.preview;
      $("studio-preview-btn").setAttribute("aria-pressed", String(studio.preview));
      $("studio-preview-btn").classList.toggle("active", studio.preview);
      $("studio-preview-box").hidden = !studio.preview;
      updateLivePlaybackUi();
    });

    $("studio-load-disc").addEventListener("click", () => guardDiscard(loadFromDisc));

    $("studio-import-btn").addEventListener("click", () => {
      $("studio-import-file").value = "";
      $("studio-import-file").click();
    });

    $("studio-import-file").addEventListener("change", async () => {
      const file = $("studio-import-file").files && $("studio-import-file").files[0];
      if (!file) return;
      if (file.size === 0 || file.size > MAX_BYTES) {
        setStatus("Imported file must be between 1 byte and 64 KB.", true);
        return;
      }
      try {
        const text = await file.text();
        guardDiscard(() => {
          $("studio-raw").value = text;
          const strip = false;
          applyParsedLyrics(text, strip, {
            statusMsg: `Imported ${file.name}.`,
          });
        });
      } catch (err) {
        setStatus(`Could not read file: ${err.message || "error"}.`, true);
      }
    });

    $("studio-toggle-input").addEventListener("click", () => {
      const panel = $("studio-input-panel");
      panel.hidden = !panel.hidden;
      $("studio-toggle-input").setAttribute("aria-expanded", String(!panel.hidden));
      if (!panel.hidden) $("studio-raw").focus();
    });

    $("studio-apply-text").addEventListener("click", () => {
      const raw = $("studio-raw").value;
      if (!raw.trim()) {
        setStatus("Paste lyrics in the text box first.", true);
        return;
      }
      const strip = $("studio-strip-ts").checked;
      applyParsedLyrics(raw, strip, {
        statusMsg: strip ? "Loaded lyrics (existing timestamps stripped)." : "Loaded lyrics into Sync List.",
      });
      $("studio-input-panel").hidden = true;
      $("studio-toggle-input").setAttribute("aria-expanded", "false");
    });

    $("studio-clear-stamps").addEventListener("click", () => {
      if (studio.lines.length === 0) return;
      pushUndo({
        kind: "bulk",
        stamps: studio.lines.map((l) => l.ms),
        prevSelected: studio.selected,
      });
      for (const l of studio.lines) l.ms = null;
      studio.dirty = true;
      studio.selected = 0;
      renderLines();
      updateMetaBar();
      updateControls();
      setStatus("Cleared all timestamps (Undo available).", false);
    });

    $("studio-clear-all").addEventListener("click", () => {
      guardDiscard(() => {
        $("studio-raw").value = "";
        applyParsedLyrics("", false, { clean: true, statusMsg: "Editor cleared." });
      });
    });

    $("studio-discard-ok").addEventListener("click", () => {
      $("studio-discard-confirm").hidden = true;
      const fn = studio.pendingLoadAction;
      studio.pendingLoadAction = null;
      if (fn) fn();
    });

    $("studio-discard-cancel").addEventListener("click", () => {
      studio.pendingLoadAction = null;
      $("studio-discard-confirm").hidden = true;
    });

    $("studio-rebind").addEventListener("click", () => {
      const d = bridge.getState();
      if (!d || !d.song) return;
      studio.boundUri = d.song.uri;
      studio.boundTitle = d.song.title || d.song.uri;
      updateMismatchBanner();
      setStatus(`Bound editor lyrics to "${studio.boundTitle}".`, false);
    });

    $("studio-stamp").addEventListener("click", stampSelected);
    $("studio-undo").addEventListener("click", undo);
    $("studio-nudge-back").addEventListener("click", () => nudgeSelected(-NUDGE_MS));
    $("studio-nudge-fwd").addEventListener("click", () => nudgeSelected(NUDGE_MS));
    $("studio-skip").addEventListener("click", () => {
      if (studio.selected < studio.lines.length - 1) {
        selectLine(studio.selected + 1, true);
      }
    });
    $("studio-seek-line").addEventListener("click", seekSelected);
    $("studio-export").addEventListener("click", exportLocal);
    $("studio-save").addEventListener("click", saveToDisc);

    $("studio-replace").addEventListener("click", () => {
      if (!studio.pendingSave) return;
      postLyrics(studio.pendingSave, studio.pendingSave.confirm);
    });

    $("studio-cancel").addEventListener("click", () => {
      studio.pendingSave = null;
      $("studio-confirm").hidden = true;
      setStatus("Replace cancelled. Your edits are preserved.", false);
    });

    document.addEventListener("keydown", (e) => {
      if (!bridge.isPaired() || bridge.getView() !== "lyrics") return;
      if (e.ctrlKey || e.metaKey || e.altKey) return;

      const target = e.target;
      const tag = target && target.tagName ? target.tagName : "";
      if (tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT" || (target && target.isContentEditable)) {
        return;
      }
      if (studio.lines.length === 0) return;

      if (e.key === " " || e.code === "Space") {
        if ((tag === "BUTTON" && target.id !== "studio-stamp") || tag === "A" || tag === "SUMMARY") {
          return;
        }
        e.preventDefault();
        if (!e.repeat) stampSelected();
        return;
      }
      if (e.key === "Backspace" || e.key === "z" || e.key === "Z") {
        e.preventDefault();
        if (!e.repeat) undo();
        return;
      }
      if (e.key === "ArrowUp") {
        e.preventDefault();
        selectLine(studio.selected - 1, true);
        return;
      }
      if (e.key === "ArrowDown") {
        e.preventDefault();
        selectLine(studio.selected + 1, true);
        return;
      }
      if (e.key === "[") {
        e.preventDefault();
        nudgeSelected(-NUDGE_MS);
        return;
      }
      if (e.key === "]") {
        e.preventDefault();
        nudgeSelected(NUDGE_MS);
        return;
      }
      if (e.key === "Enter") {
        if (tag === "BUTTON" || tag === "A" || tag === "SUMMARY") return;
        e.preventDefault();
        if (!e.repeat) seekSelected();
      }
    });

    function startTicker() {
      if (studio.tickTimer) return;
      studio.tickTimer = setInterval(() => {
        if (!bridge.isPaired() || bridge.getView() !== "lyrics") return;
        updateLivePlaybackUi();
      }, 100);
    }

    function stopTicker() {
      if (!studio.tickTimer) return;
      clearInterval(studio.tickTimer);
      studio.tickTimer = 0;
    }

    function onState(d) {
      const song = d && d.song ? d.song : null;
      const trackEl = $("studio-track");
      if (song) {
        const who = song.artist ? ` — ${song.artist}` : "";
        trackEl.textContent = `Target track: ${song.title || song.uri}${who}`;
        if (!studio.boundUri && !studio.dirty) {
          studio.boundUri = song.uri;
          studio.boundTitle = song.title || song.uri;
        }
      } else {
        trackEl.textContent = "Play a song on the Disc to sync and save lyrics.";
      }

      const playing = d && d.playback === "playing";
      const paused = d && d.playback === "paused";
      const psEl = $("studio-playstate");
      psEl.textContent = playing ? "Playing" : paused ? "Paused" : "Stopped";
      psEl.className = "pill";
      if (playing) psEl.classList.add("pill-ok");

      const playBtn = $("studio-play");
      playBtn.textContent = playing ? "⏸" : "▶";
      playBtn.setAttribute("aria-label", playing ? "Pause" : "Play");
      playBtn.disabled = !song;
      $("studio-back5").disabled = !song;
      $("studio-fwd5").disabled = !song;
      $("studio-load-disc").disabled = !song;

      updateMetaBar();
      updateControls();
      updateMismatchBanner();
      updateLivePlaybackUi();
    }

    function onViewChange(view) {
      if (view === "lyrics" && bridge.isPaired()) {
        startTicker();
        updateLivePlaybackUi();
      } else {
        stopTicker();
      }
    }

    function onPairChange(paired) {
      if (paired && bridge.getView() === "lyrics") {
        startTicker();
      } else {
        stopTicker();
      }
    }

    updateMetaBar();
    updateControls();

    return { onState, onViewChange, onPairChange };
  }

  window.DiscLyricStudio = { init };
})();
