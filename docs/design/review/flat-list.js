(() => {
  const screens = {
    albums: { title: 'Library — Albums', note: 'Approved folio rows compared with the promoted 48 px flat rows; useful album art stays at a small scale.', before: '../archive/flat-list-before/mockups/library/library--albums.svg', after: '../mockups/list-comparison/library--albums.svg' },
    artists: { title: 'Library — Artists', note: 'Artist names and compact catalog counts take priority; the playing artist gets one restrained marker.', before: '../archive/flat-list-before/mockups/library/library--artists.svg', after: '../mockups/list-comparison/library--artists.svg' },
    tracks: { title: 'Library — Tracks', note: 'Title, artist and album share each row while duration stays aligned at the trailing edge.', before: '../archive/flat-list-before/mockups/library/library--tracks.svg', after: '../mockups/list-comparison/library--tracks.svg' },
    queue: { title: 'Queue — Populated', note: 'The current track stays distinct without turning every upcoming item into a bordered card.', before: '../archive/flat-list-before/mockups/collections/queue--populated.svg', after: '../mockups/list-comparison/queue--populated.svg' },
    'album-detail': { title: 'Album Detail — Soft Tides', note: 'The album identity remains above its ordered tracks; the track list becomes a compact flat list.', before: '../archive/flat-list-before/mockups/library/album-detail--selected.svg', after: '../mockups/list-comparison/album-detail--soft-tides.svg' }
  };
  const title = document.querySelector('#screen-title');
  const note = document.querySelector('#screen-note');
  const before = document.querySelector('#before-image');
  const after = document.querySelector('#after-image');
  const beforeLink = document.querySelector('#before-link');
  const afterLink = document.querySelector('#after-link');
  document.querySelectorAll('[data-screen]').forEach(button => button.addEventListener('click', () => {
    const item = screens[button.dataset.screen];
    if (!item) return;
    title.textContent = item.title;
    note.textContent = item.note;
    before.src = item.before; before.alt = `Archived card design: ${item.title}, 360 by 360 circular mockup`;
    after.src = item.after; after.alt = `Approved flat-list design: ${item.title}, 360 by 360 circular mockup`;
    beforeLink.href = item.before; afterLink.href = item.after;
    document.querySelectorAll('[data-screen]').forEach(other => other.setAttribute('aria-pressed', String(other === button)));
  }));
})();
