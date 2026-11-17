(() => {
  const screens = {
    home: {name:'Home', file:'home.svg', description:'Four named destinations orbit the current listening selection.'},
    'now-playing': {name:'Now Playing', file:'now-playing.svg', description:'E2-inspired tactile transport with clear track identity and legible time.'},
    library: {name:'Library', file:'library.svg', description:'An organized album folio with six shared tracks and generous row spacing.'},
    'artwork-focus': {name:'Artwork Focus', file:'artwork-focus.svg', description:'Dark, immersive artwork with a clear Lyrics transition.'},
    lyrics: {name:'Lyrics', file:'lyrics.svg', description:'Lyrics unavailable for this track; the state is explicit and returns to Artwork Focus.'}
  };
  const route = ['home', 'now-playing', 'artwork-focus', 'lyrics'];
  const image = document.querySelector('#preview-screen');
  const name = document.querySelector('#preview-name');
  const description = document.querySelector('#preview-description');
  const download = document.querySelector('#download-current');
  const back = document.querySelector('#flow-back');
  const next = document.querySelector('#flow-next');
  const status = document.querySelector('#flow-status');
  let current = 'home';
  const buttons = [...document.querySelectorAll('[data-screen]')];

  function show(id) {
    if (!screens[id]) return;
    current = id;
    const screen = screens[id];
    image.classList.add('changing');
    image.src = `../mockups/${screen.file}`;
    image.alt = `${screen.name} screen mockup inside a true circular 360 by 360 viewport`;
    name.textContent = screen.name;
    description.textContent = screen.description;
    download.href = `../mockups/${screen.file}`;
    download.textContent = `Download editable ${screen.name} SVG`;
    buttons.forEach(button => {
      const selected = button.dataset.screen === id;
      button.classList.toggle('active', selected);
      button.setAttribute('aria-pressed', String(selected));
    });
    const routeIndex = route.indexOf(id);
    back.disabled = routeIndex <= 0;
    next.disabled = routeIndex < 0 || routeIndex >= route.length - 1;
    next.textContent = id === 'home' ? 'Open Now Playing' : id === 'now-playing' ? 'Open Artwork Focus' : id === 'artwork-focus' ? 'Open Lyrics' : 'End of route';
    if (routeIndex >= 0) status.textContent = route.slice(0, routeIndex + 1).map(x => screens[x].name).join('  →  ') + (routeIndex < route.length - 1 ? '  →  ' + route.slice(routeIndex + 1).map(x => screens[x].name).join('  →  ') : '');
    else status.textContent = 'Direct screen preview; select Home, Now Playing, Artwork Focus, or Lyrics to follow the route.';
    image.onload = () => image.classList.remove('changing');
  }
  buttons.forEach(button => button.addEventListener('click', () => show(button.dataset.screen)));
  back.addEventListener('click', () => {
    const index = route.indexOf(current);
    if (index > 0) show(route[index - 1]);
  });
  next.addEventListener('click', () => {
    const index = route.indexOf(current);
    if (index >= 0 && index < route.length - 1) show(route[index + 1]);
  });
})();
