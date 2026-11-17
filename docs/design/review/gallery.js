(() => {
  const groups = [
    {id:'playback-grid', heading:'Home and playback', assets:[
      ['home--now-playing.svg','Home · Now Playing selected','Home','Icon carousel: Now Playing is centered. Swipe horizontally to browse the four launch destinations.'],
      ['home--library.svg','Home · Library selected','Home','Icon carousel: Library is centered. Swipe horizontally to browse the four launch destinations.'],
      ['home--queue.svg','Home · Queue selected','Home','Icon carousel: Queue is centered. Swipe horizontally to browse the four launch destinations.'],
      ['home--collections.svg','Home · Collections selected','Home','Icon carousel: Collections is centered. Swipe horizontally to browse the four launch destinations.'],
      ['now-playing--playing.svg','Now Playing · playing','Now Playing','Playing state exposes Previous, Pause, and Next; the artwork swipe is optional.'],
      ['now-playing--paused.svg','Now Playing · paused','Now Playing','Paused state exposes Previous, Play, and Next.'],
      ['now-playing--seeking.svg','Now Playing · seeking','Now Playing','Seek is active while playback remains in the playing state; the action icon is Pause.'],
      ['now-playing--long-title.svg','Now Playing · long title','Now Playing','Two-line title stress state retains the complete transport row.'],
      ['artwork-focus--default.svg','Artwork Focus · default','Artwork Focus','Immersive dark treatment; swipe up for Lyrics, left from the right edge to return.'],
      ['artwork-focus--lyrics-hidden.svg','Artwork Focus · lyrics hidden','Artwork Focus','Lyrics stay hidden until an upward artwork swipe.'],
      ['artwork-focus--lyrics-visible.svg','Artwork Focus · lyrics visible','Artwork Focus','Visible lyric state with right-edge return by gesture.'],
      ['lyrics--active.svg','Lyrics · synchronized fixture','Lyrics','Original fictional design fixture; not released track lyrics.'],
      ['lyrics--empty.svg','Lyrics · known empty','Lyrics','Known lyric set with zero lines.'],
      ['lyrics--unavailable.svg','Lyrics · unavailable','Lyrics','Lyrics data absent/unavailable with a clear return path.']
    ]},
    {id:'library-grid', heading:'Library and detail views', assets:[
      ['library--albums.svg','Library · Albums','Library','Continuous album rows use small covers, secondary metadata, and the shared flat-list states.'],
      ['library--artists.svg','Library · Artists','Library','Artist-first flat rows keep category identity and compact catalog counts.'],
      ['library--tracks.svg','Library · Tracks','Library','Flat track rows align duration after title and album/artist context.'],
      ['library--scrub-active.svg','Library · A–Z scrub active','Library','The shared flat rows remain visible beneath the active hold-and-slide alphabet state.'],
      ['library--scrub-cancelled.svg','Library · scrub cancelled','Library','Cancelled scrub restores the selected Library mode and list position.'],
      ['library--scrub-released.svg','Library · scrub released','Library','Released scrub resolves to the chosen populated flat-list bucket.'],
      ['album-detail--selected.svg','Album detail · selected track','Album detail','Album identity stays above flat track rows; edge return restores the originating Library mode.'],
      ['artist-detail--default.svg','Artist detail · default','Artist detail','Artist identity and albums/tracks use the shared flat-row language.'],
      ['library--loading.svg','Library · loading','Library','Loading placeholders respect the list rhythm while the index loads.'],
      ['library--no-matches.svg','Library · no filter matches','Library','No-match state retains the filter recovery path and flat-list context.']
    ]},
    {id:'collections-grid', heading:'Queue and Collections', assets:[
      ['queue--populated.svg','Queue · populated','Queue','Current track is distinct from upcoming flat rows.'],
      ['queue--scrolled.svg','Queue · scrolled','Queue','The scrolled slice retains the same compact row and current-track cues.'],
      ['queue--empty.svg','Queue · empty','Queue','Empty upcoming list retains current-track context.'],
      ['collections--root.svg','Collections · categories','Collections','Favorites, Playlists, and Album Artists share continuous category rows.'],
      ['collections--favorites.svg','Collections · Favorites','Collections','Saved tracks use the shared row, duration, and Playing cues.'],
      ['collections--playlists.svg','Collections · Playlists','Collections','Named playlists keep populated and empty outcomes within the flat-list system.'],
      ['collections--album-artists.svg','Collections · Album Artists','Collections','Album artist groupings use the same content hierarchy and row states.'],
      ['collection-detail--populated.svg','Collection detail · populated','Collection detail','Evening Notes uses the shared flat rows and current-track membership.'],
      ['collection-detail--empty.svg','Collection detail · empty','Collection detail','After the Rain empty state retains its route identity and list spacing.'],
      ['collection-detail--unavailable.svg','Collection detail · unavailable','Collection detail','Unavailable list state preserves its existing recovery route.'],
      ['queue--unavailable.svg','Queue · unavailable','Queue','Retry state retains current-track context and list rhythm.']
    ]},
  ];
  const base = '../mockups/';
  const screen = document.querySelector('#active-screen');
  const stateLabel = document.querySelector('#active-state');
  const screenName = document.querySelector('#active-name');
  const description = document.querySelector('#active-description');
  const svgLink = document.querySelector('#open-svg');
  const routeStatus = document.querySelector('#route-status');
  const transportActions = document.querySelector('#transport-actions');
  const transportButtons = [...transportActions.querySelectorAll('[data-transport]')];
  const playPauseButton = transportActions.querySelector('[data-transport="play-pause"]');
  let current = {file:base+'playback/home--now-playing.svg', title:'Home · Now Playing selected', name:'Home', detail:'Four original destination icons orbit a warm editorial dial.', group:'Home', id:'home--now-playing.svg'};
  let libraryOrigin = null;
  let collectionsOrigin = null;
  let artworkOrigin = null;
  let suppressClickUntil = 0;

  function assetUrl(groupId, file) {
    const sharedFiles = ['library--loading.svg','library--no-matches.svg','queue--unavailable.svg'];
    if (sharedFiles.includes(file)) return base + 'shared/' + file;
    const directory = groupId === 'playback-grid' ? 'playback/' : groupId === 'library-grid' ? 'library/' : groupId === 'collections-grid' ? 'collections/' : 'shared/';
    return base + directory + file;
  }

  function defaultFile(route) {
    const match = groups.flatMap(group => group.assets.map(a => ({group, a}))).find(({a}) => {
      const file = a[0];
      return route === 'home' ? file === 'home--now-playing.svg' :
        route === 'now-playing' ? file === 'now-playing--playing.svg' :
        route === 'library' ? file === 'library--albums.svg' :
        route === 'queue' ? file === 'queue--populated.svg' :
        route === 'collections' ? file === 'collections--root.svg' : false;
    });
    return match ? {file:assetUrl(match.group.id,match.a[0]), title:match.a[1], name:match.a[2], detail:match.a[3], group:match.a[2], id:match.a[0]} : current;
  }
  function setPreview(item, {motion='route'}={}) {
    if (item.group !== 'Artwork Focus' && item.group !== 'Lyrics') artworkOrigin = null;
    current = item;
    screen.classList.remove('slide-from-left','slide-from-right','changing');
    if (motion === 'home-next' || motion === 'home-previous') screen.classList.add(motion === 'home-next' ? 'slide-from-right' : 'slide-from-left');
    else screen.classList.add('changing');
    screen.src = item.file;
    screen.alt = `${item.title}, true circular 360 by 360 mockup`;
    screen.setAttribute('role',item.group==='Home'?'button':'img');
    screen.setAttribute('aria-label',item.group==='Home'?'Open the selected Home destination':`${item.title} screen preview`);
    stateLabel.textContent = item.title;
    screenName.textContent = item.name;
    description.textContent = item.detail;
    svgLink.href = item.file;
    document.querySelectorAll('.state-card').forEach(button => button.setAttribute('aria-current', String(button.dataset.file === item.file)));
    transportActions.hidden = item.group !== 'Now Playing' || !item.id.startsWith('now-playing--');
    playPauseButton.setAttribute('aria-label', item.id === 'now-playing--paused.svg' ? 'Play playback' : 'Pause playback');
    routeStatus.textContent = `Previewing ${item.title}`;
    screen.onload = () => {screen.classList.remove('changing','slide-from-left','slide-from-right');};
    window.setTimeout(()=>screen.classList.remove('changing','slide-from-left','slide-from-right'),260);
  }
  function addGroup(group) {
    const host = document.getElementById(group.id);
    group.assets.forEach(([file,title,name,detail]) => {
      const button = document.createElement('button');
      button.type = 'button'; button.className = 'state-card'; button.dataset.file = assetUrl(group.id,file);
      button.setAttribute('aria-current','false');
      const img = document.createElement('img'); img.className='state-thumb'; img.width=180; img.height=180; img.loading='lazy'; img.src=button.dataset.file; img.alt=`${title} mockup preview`;
      const copy = document.createElement('span'); copy.className='state-copy';
      const label=document.createElement('span'); label.className='state-label'; label.textContent=title;
      const meta=document.createElement('span'); meta.className='state-meta'; meta.textContent='360 × 360 SVG';
      copy.append(label,meta); button.append(img,copy);
      button.addEventListener('click',()=>{
        const item={file:button.dataset.file,title,name,detail,group:name,id:file};
        if (item.group === 'Artwork Focus' || item.group === 'Lyrics') {
          if (current.group === 'Now Playing') artworkOrigin = {...current};
          else if (current.group !== 'Artwork Focus' && current.group !== 'Lyrics') artworkOrigin = null;
        } else artworkOrigin = null;
        if (name==='Album detail' || name==='Artist detail') libraryOrigin=current.group==='Library'&&current.id.startsWith('library--')?current:defaultFile('library');
        if (name==='Collection detail') collectionsOrigin=current.group==='Collections'&&current.id.startsWith('collections--')?current:defaultFile('collections');
        setPreview(item);
      });
      host.append(button);
    });
  }
  groups.forEach(addGroup);

  function moveHome(step) {
    const items=groups[0].assets.slice(0,4);
    const index=items.findIndex(item=>item[0]===current.id);
    const next=items[(index < 0 ? (step > 0 ? 0 : items.length-1) : (index + step + items.length) % items.length)];
    const file=assetUrl('playback-grid',next[0]);
    setPreview({file,title:next[1],name:'Home',detail:next[3],group:'Home',id:next[0]},{motion:step>0?'home-next':'home-previous'});
  }
  function moveLibrary(step) {
    const items=groups[1].assets.filter(a=>['library--albums.svg','library--artists.svg','library--tracks.svg'].includes(a[0]));
    const currentMode=current.id.startsWith('library--')?current.id:'library--albums.svg';
    const index=items.findIndex(a=>a[0]===currentMode);
    const next=items[(index+step+items.length)%items.length];
    setPreview({file:assetUrl('library-grid',next[0]),title:next[1],name:'Library',detail:next[3],group:'Library',id:next[0]},{motion:step>0?'home-next':'home-previous'});
  }
  function openHomeSelection() {
    if (current.group!=='Home') return;
    const route={'home--now-playing.svg':'now-playing','home--library.svg':'library','home--queue.svg':'queue','home--collections.svg':'collections'}[current.id];
    if (route) setPreview(defaultFile(route));
  }

  function togglePlayback(){
    if (!current.id.startsWith('now-playing--')) return;
    const paused=current.id==='now-playing--paused.svg';
    const item=groups[0].assets.find(a=>a[0]===(paused?'now-playing--playing.svg':'now-playing--paused.svg'));
    setPreview({file:assetUrl('playback-grid',item[0]),title:item[1],name:item[2],detail:item[3],group:item[2],id:item[0]});
  }
  transportButtons.forEach(button=>button.addEventListener('click',event=>{
    event.stopPropagation();
    if(button.dataset.transport==='play-pause') togglePlayback();
    else routeStatus.textContent=`${button.dataset.transport==='previous'?'Previous':'Next'} track button tapped · track changes are NOT VERIFIED in this static fixture preview.`;
  }));
  function showArtworkFocus(filename) {
    const item=groups[0].assets.find(a=>a[0]===filename);
    if (item) setPreview({file:assetUrl('playback-grid',item[0]),title:item[1],name:item[2],detail:item[3],group:item[2],id:item[0]});
  }
  function openArtworkFocus() {
    if (current.group !== 'Now Playing') return;
    artworkOrigin = {...current};
    showArtworkFocus('artwork-focus--default.svg');
  }
  function handleBackSwipe() {
    let item;
    if (current.group==='Lyrics') item=groups[0].assets.find(a=>a[0]==='artwork-focus--lyrics-visible.svg');
    else if (current.group==='Artwork Focus') {
      if (artworkOrigin) {
        const origin=artworkOrigin;
        artworkOrigin=null;
        setPreview(origin);
        return;
      }
      item=groups[0].assets.find(a=>a[0]==='now-playing--playing.svg');
    }
    else if (current.group==='Album detail' || current.group==='Artist detail') {
      const origin=libraryOrigin||defaultFile('library');
      libraryOrigin=null;
      setPreview(origin);
      return;
    }
    else if (current.group==='Collection detail') {
      const origin=collectionsOrigin||defaultFile('collections');
      collectionsOrigin=null;
      setPreview(origin);
      return;
    }
    else if (current.group==='Queue') item=groups[0].assets.find(a=>a[0]==='now-playing--playing.svg');
    else if (current.group==='Library') { const home=groups[0].assets.find(a=>a[0]==='home--library.svg'); return setPreview({file:assetUrl('playback-grid',home[0]),title:home[1],name:'Home',detail:home[3],group:'Home',id:home[0]}); }
    else if (current.group==='Collections') { const home=groups[0].assets.find(a=>a[0]==='home--collections.svg'); return setPreview({file:assetUrl('playback-grid',home[0]),title:home[1],name:'Home',detail:home[3],group:'Home',id:home[0]}); }
    else if (current.group==='Now Playing') { const home=groups[0].assets.find(a=>a[0]==='home--now-playing.svg'); return setPreview({file:assetUrl('playback-grid',home[0]),title:home[1],name:'Home',detail:home[3],group:'Home',id:home[0]}); }
    if (item) setPreview({file:assetUrl('playback-grid',item[0]),title:item[1],name:item[2],detail:item[3],group:item[2],id:item[0]});
  }

  const range=document.querySelector('#seek-motion');
  const output=document.querySelector('#seek-current');
  const fmt=value=>`${Math.floor(value/60)}:${String(value%60).padStart(2,'0')}`;
  range.addEventListener('input',()=>{output.value=fmt(Number(range.value)); output.textContent=fmt(Number(range.value)); range.dataset.dragging='true';});
  range.addEventListener('change',()=>{range.dataset.dragging='false';});

  screen.addEventListener('pointerdown',event=>{const rect=screen.getBoundingClientRect();screen.dataset.startY=String(event.clientY-rect.top);screen.dataset.startX=String(event.clientX-rect.left);screen.dataset.width=String(rect.width);if(event.pointerId!==undefined)screen.setPointerCapture(event.pointerId);});
  screen.addEventListener('pointerup',event=>{
    const rect=screen.getBoundingClientRect(); const width=Number(screen.dataset.width)||360; const scale=width/360;
    const startX=Number(screen.dataset.startX), startY=Number(screen.dataset.startY);
    const dx=(event.clientX-rect.left)-startX, dy=(event.clientY-rect.top)-startY;
    if (Math.abs(dx)>=48*scale && Math.abs(dx)>Math.abs(dy)) {
      suppressClickUntil=Date.now()+350;
      const leftEdge=startX<=24*scale;
      const rightEdge=startX>=width-24*scale;
      if (current.group==='Home' && !leftEdge && !rightEdge) moveHome(dx<0?1:-1);
      else if (current.group==='Library' && !current.id.startsWith('library--scrub-') && !leftEdge && !rightEdge) moveLibrary(dx<0?1:-1);
      else if (rightEdge && dx<0) handleBackSwipe();
      return;
    }
    if (Math.abs(dy)>=48*scale && Math.abs(dy)>Math.abs(dx)) {
      suppressClickUntil=Date.now()+350;
      if (dy<0 && current.group==='Artwork Focus') showArtworkFocus('lyrics--active.svg');
      else if (dy>0 && current.group==='Artwork Focus') showArtworkFocus('artwork-focus--lyrics-hidden.svg');
      else if (dy<0 && current.group==='Lyrics') {/* vertical movement scrolls lyric context */}
      return;
    }
  });
  function isArtworkTap(event) {
    if (event.detail === 0) return false;
    const rect=screen.getBoundingClientRect();
    if (!rect.width || !rect.height) return false;
    const x=(event.clientX-rect.left)*360/rect.width;
    const y=(event.clientY-rect.top)*360/rect.height;
    const bounds=current.id==='now-playing--long-title.svg'
      ? {left:144,top:60,right:216,bottom:132}
      : {left:140,top:65,right:220,bottom:144};
    return x>=bounds.left && x<=bounds.right && y>=bounds.top && y<=bounds.bottom;
  }
  function isHomeCenterIconTap(event) {
    if (event.detail === 0) return false;
    const rect=screen.getBoundingClientRect();
    if (!rect.width || !rect.height) return false;
    const x=(event.clientX-rect.left)*360/rect.width;
    const y=(event.clientY-rect.top)*360/rect.height;
    const dx=x-180;
    const dy=y-151;
    return dx*dx+dy*dy<=43*43;
  }
  screen.addEventListener('click',event=>{
    if(Date.now()<suppressClickUntil)return;
    if(current.group==='Home' && isHomeCenterIconTap(event)) openHomeSelection();
    else if(current.group==='Now Playing' && isArtworkTap(event)) openArtworkFocus();
  });
  window.addEventListener('keydown',event=>{
    if ((event.key==='Escape' || event.key==='Backspace') && current.group!=='Home') {event.preventDefault();handleBackSwipe();}
    else if (event.target===screen && event.key==='ArrowLeft' && current.group==='Home') moveHome(-1);
    else if (event.target===screen && event.key==='ArrowRight' && current.group==='Home') moveHome(1);
    else if (event.target===screen && event.key==='ArrowLeft' && current.group==='Library') moveLibrary(-1);
    else if (event.target===screen && event.key==='ArrowRight' && current.group==='Library') moveLibrary(1);
    else if (event.target===screen && event.key==='ArrowLeft' && current.group==='Now Playing') routeStatus.textContent='Previous track keyboard action · track changes are NOT VERIFIED in this static fixture preview.';
    else if (event.target===screen && event.key==='ArrowRight' && current.group==='Now Playing') routeStatus.textContent='Next track keyboard action · track changes are NOT VERIFIED in this static fixture preview.';
    else if (event.target===screen && event.key===' ' && current.group==='Now Playing') {event.preventDefault();togglePlayback();}
    else if (event.target===screen && event.key==='Enter' && current.group==='Home') openHomeSelection();
  });
})();
