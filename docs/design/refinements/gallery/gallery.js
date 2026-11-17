const systems = [
  {
    id: "d2", name: "D2 / Tokyo Editorial", note: "Editorial serif hierarchy, vermilion marks, shortcut board and album folios.",
    colors: [["Paper", "#F1EDDF"], ["Ink", "#171714"], ["Accent", "#D84132"], ["Rule", "#C9C1AF"]],
    type: ["Georgia", "A restrained 25 px headline over compact 11-12 px sans labels."],
    components: ["Square ruled folios", "Vermilion index marks", "Editorial ledger"],
    motion: ["Folio shift", "210 ms / cubic ease-out", "Selected index follows a short arc"],
    screens: [["home", "Home"], ["now-playing", "Now Playing"], ["library", "Library"], ["artwork-focus", "Artwork Focus"]]
  },
  {
    id: "e2", name: "E2 / Warm Analog", note: "Walnut, amber, tactile transport and a four-stop circular dial.",
    colors: [["Paper", "#F4EBDD"], ["Walnut", "#30241D"], ["Amber", "#B56D2B"], ["Raised", "#E9DDC8"]],
    type: ["Georgia + Arial", "Warm book face with larger route labels and tabular time."],
    components: ["Rounded dial stops", "Raised playback knobs", "Paired album rows"],
    motion: ["Dial focus", "180 ms / ease-out", "Focus ring advances to the next stop"],
    screens: [["home", "Home"], ["now-playing", "Now Playing"], ["library", "Library"], ["artwork-focus", "Artwork Focus"]]
  },
  {
    id: "de-hybrid", name: "DE Hybrid / Editorial Dial", note: "D's type and organized album folios with E's warm palette, orbit and tactile playback.",
    colors: [["Paper", "#F4EBDD"], ["Walnut", "#30241D"], ["Amber", "#B56D2B"], ["Focus", "#171714"]],
    type: ["Georgia + Arial", "Editorial title scale and folio numerals; sans labels remain legible."],
    components: ["Numbered orbit", "Amber playback knobs", "Three album folios"],
    motion: ["Orbit selection", "210 ms / cubic ease-out", "Active folio moves 5 px; route crossfades"],
    screens: [["home", "Home"], ["now-playing", "Now Playing"], ["library", "Library"], ["artwork-focus", "Artwork Focus"]]
  }
];

const componentExamples = {
  d2: `<div class="component-pair editorial-pair"><div class="component-button"><b>01</b><span>NOW PLAYING</span></div><div class="component-row"><i></i><span>Still Between</span><small>4:32</small></div></div>`,
  e2: `<div class="component-pair analog-pair"><div class="component-button"><b>01</b><span>LIBRARY</span></div><div class="component-row"><i></i><span>Still Between</span><small>4:32</small></div></div>`,
  "de-hybrid": `<div class="component-pair hybrid-pair"><div class="component-button"><b>01</b><span>QUEUE</span></div><div class="component-row"><i></i><span>Still Between</span><small>4:32</small></div></div>`
};

const screensRoot = document.querySelector("#candidates");
for (const [index, system] of systems.entries()) {
  const section = document.createElement("article");
  section.className = `candidate candidate-${system.id}`;
  section.dataset.system = system.id;
  section.innerHTML = `<header class="candidate-head"><span class="candidate-number">${String(index + 1).padStart(2, "0")}</span><div><h2>${system.name}</h2><p>${system.note}</p></div></header><div class="screen-grid">${system.screens.map(([slug, label]) => `<figure class="screen-card" data-screen="${slug}"><figcaption>${label}</figcaption><a href="../mockups/${system.id}/${slug}.svg" target="_blank" rel="noreferrer" aria-label="Open editable ${system.name} ${label} SVG"><img src="../mockups/${system.id}/${slug}.svg" alt="${system.name} ${label} screen shown in a true circular 360 by 360 viewport" width="360" height="360"></a><a class="asset-link" href="../mockups/${system.id}/${slug}.svg" download>Editable SVG</a></figure>`).join("")}</div><div class="design-samples"><div><h3>Tokens</h3><div class="swatches">${system.colors.map(([name, value]) => `<span title="${name} ${value}" style="--swatch:${value}"><i></i><small>${name}</small></span>`).join("")}</div></div><div><h3>Type and components</h3><div class="type-example"><p class="type-display">Still Between</p><p class="type-meta">MIRA SOL / SOFT TIDES / 1:42</p><p class="type-family">${system.type[0]}</p></div><p>${system.type[1]}</p><ul>${system.components.map(item => `<li>${item}</li>`).join("")}</ul>${componentExamples[system.id]}</div><div class="motion-sample"><h3>Motion preview</h3><div class="motion-track"><i></i><b></b></div><p><strong>${system.motion[0]}</strong> / ${system.motion[1]}</p><p>${system.motion[2]}</p></div></div>`;
  screensRoot.append(section);
}

const tokenRoot = document.querySelector("#tokens");
for (const system of systems) {
  tokenRoot.insertAdjacentHTML("beforeend", `<article class="token-card"><h3>${system.name}</h3><div class="swatches">${system.colors.map(([name, value]) => `<span title="${name} ${value}" style="--swatch:${value}"><i></i><small>${name}</small></span>`).join("")}</div><p class="type-sample">${system.type[0]}</p><p>${system.components.join(" / ")}</p></article>`);
}

const motionRoot = document.querySelector("#motion");
for (const system of systems) {
  motionRoot.insertAdjacentHTML("beforeend", `<article class="motion-card motion-${system.id}"><h3>${system.name}</h3><div class="motion-demo"><span class="orbit"></span><i class="marker"></i><b class="marker second"></b></div><p><strong>${system.motion[0]}</strong> / ${system.motion[1]}</p><p>${system.motion[2]}</p></article>`);
}

document.querySelectorAll(".screen-nav button").forEach(button => {
  button.addEventListener("click", () => {
    document.querySelectorAll(".screen-nav button").forEach(item => item.classList.toggle("active", item === button));
    const screen = button.dataset.screen;
    document.querySelectorAll(".screen-card").forEach(card => card.hidden = screen !== "all" && card.dataset.screen !== screen);
  });
});
