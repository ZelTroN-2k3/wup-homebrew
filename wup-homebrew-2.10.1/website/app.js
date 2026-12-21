/* app.js — Live Releases + 9-Folder Store (freelance-addons.net/wup), 5-language switcher, theme toggle & lightbox */
(() => {
  const BASE = 'https://freelance-addons.net/wup';
  let storeBase = BASE + '/store/';
  const fetchJson = async (rel, abs) => {
    if (location.protocol.startsWith('http')) {
      try { const r = await fetch(rel, { cache: 'no-cache' }); if (r.ok) return { data: await r.json(), local: true }; } catch {}
    }
    const r = await fetch(abs);
    if (!r.ok) throw new Error('HTTP ' + r.status);
    return { data: await r.json(), local: false };
  };

  const FOLDERS = [
    { name: 'Games',      key: 'f_Games',      color: '#2563eb', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="2" y="6" width="20" height="12" rx="4"/><path d="M6 12h4M8 10v4"/><circle cx="15" cy="11" r="1" fill="currentColor"/><circle cx="18" cy="13" r="1" fill="currentColor"/></svg>' },
    { name: 'Mini-games', key: 'f_Minigames',  color: '#8b5cf6', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="3" width="18" height="18" rx="3"/><circle cx="8.5" cy="8.5" r="1.2" fill="currentColor"/><circle cx="15.5" cy="8.5" r="1.2" fill="currentColor"/><circle cx="12" cy="12" r="1.2" fill="currentColor"/><circle cx="8.5" cy="15.5" r="1.2" fill="currentColor"/><circle cx="15.5" cy="15.5" r="1.2" fill="currentColor"/></svg>' },
    { name: 'Shareware',  key: 'f_Shareware',  color: '#f97316', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polygon points="13 2 3 14 12 14 11 22 21 10 12 10 13 2"/></svg>' },
    { name: 'Softwares',  key: 'f_Softwares',  color: '#6366f1', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="4" width="18" height="16" rx="2"/><path d="M3 9h18M8 9v11"/></svg>' },
    { name: 'Utilities',  key: 'f_Utilities',  color: '#06b6d4', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9"/><polyline points="12 7 12 12 15 15"/></svg>' },
    { name: 'System',     key: 'f_System',     color: '#ef4444', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="6" y="6" width="12" height="12" rx="2"/><path d="M9 1v5M15 1v5M9 18v5M15 18v5M1 9h5M1 15h5M18 9h5M18 15h5"/></svg>' },
    { name: 'Dev-Tools',  key: 'f_DevTools',   color: '#eab308', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="4 17 10 11 4 5"/><line x1="12" y1="19" x2="20" y2="19"/></svg>' },
    { name: 'Multimedia', key: 'f_Multimedia', color: '#ec4899', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18V5l12-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="18" cy="16" r="3"/></svg>' },
    { name: 'Freeware',   key: 'f_Freeware',   color: '#10b981', svg: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 2l3.09 6.26L22 9.27l-5 4.87L18.18 22 12 18.56 5.82 22 7 14.14l-5-4.87 6.91-1.01L12 2z"/></svg>' }
  ];
  const FCOLOR = Object.fromEntries(FOLDERS.map(f => [f.name.toLowerCase(), f.color]));

  let lang = localStorage.getItem('wup_lang') || 'fr';
  if (!window.WUP_I18N || !window.WUP_I18N[lang]) lang = 'fr';
  const T = k => (window.WUP_I18N?.[lang]?.[k]) || (window.WUP_I18N?.fr?.[k]) || k;

  let allApps = [];
  let activeFolder = 'ALL';
  let searchQuery = '';
  let allReleases = [];
  let shotsMap = {};
  let shotsBase = 'img/apps/';
  let modalApp = null;
  let modalIdx = 0;

  const IFIXIT_ID = '57150';
  const IFIXIT_HOST = { fr: 'fr.ifixit.com', en: 'www.ifixit.com', it: 'it.ifixit.com', zh: 'zh.ifixit.com', ru: 'ru.ifixit.com' };
  const IFIXIT_URL = {
    fr: 'https://fr.ifixit.com/Tutoriel/Remplacement+de+la+carte+m%C3%A8re+du+Wii+U+GamePad/57150#steps-container',
    en: 'https://www.ifixit.com/Guide/Wii+U+GamePad+Motherboard+Replacement/57150#steps-container',
    it: 'https://it.ifixit.com/Guida/Sostituzione+della+scheda+madre+del+Wii+U+GamePad/57150#steps-container',
    zh: 'https://zh.ifixit.com/Guide/Wii+U+GamePad+Motherboard+Replacement/57150#steps-container',
    ru: 'https://ru.ifixit.com/Guide/Wii+U+GamePad+Motherboard+Replacement/57150#steps-container'
  };
  function syncIfixit(forceLoad = false) {
    const host = IFIXIT_HOST[lang] || 'www.ifixit.com';
    const embedSrc = `https://${host}/Guide/embed/${IFIXIT_ID}`;
    const extUrl = IFIXIT_URL[lang] || IFIXIT_URL.en;
    document.querySelectorAll('[data-ifixit-link]').forEach(a => { a.href = extUrl; });
    document.querySelectorAll('iframe[data-ifixit-embed]').forEach(frame => {
      const panel = frame.closest('details');
      const deferred = frame.dataset.defer === '1';
      const isOpen = !panel || panel.open;
      if (deferred && !isOpen && !forceLoad) return;
      if (frame.getAttribute('src') !== embedSrc) frame.setAttribute('src', embedSrc);
    });
  }
  document.querySelectorAll('details.ifixit-panel').forEach(d => {
    d.addEventListener('toggle', () => { if (d.open) syncIfixit(true); });
  });

  /* ---- Topbar SVG icons (monochrome stroke), vector flags & crisp Sun/Moon theme icon ---- */
  const NAV_ICONS = {
    nav_home: '<svg class="nav-ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M3 10.5 12 3l9 7.5"/><path d="M5 9.5V20a1 1 0 0 0 1 1h4.5v-6h3v6H18a1 1 0 0 0 1-1V9.5"/></svg>',
    nav_install: '<svg class="nav-ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M12 3v12"/><path d="m7 10 5 5 5-5"/><path d="M4 17v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-2"/></svg>',
    nav_apps: '<svg class="nav-ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><rect x="3" y="3" width="7.5" height="7.5" rx="1.8"/><rect x="13.5" y="3" width="7.5" height="7.5" rx="1.8"/><rect x="3" y="13.5" width="7.5" height="7.5" rx="1.8"/><rect x="13.5" y="13.5" width="7.5" height="7.5" rx="1.8"/></svg>',
    nav_stream: '<svg class="nav-ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M2 8V6a2 2 0 0 1 2-2h16a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2h-6"/><path d="M2 12a9 9 0 0 1 8 8"/><path d="M2 16a5 5 0 0 1 4 4"/><circle cx="2.5" cy="19.5" r="1" fill="currentColor" stroke="none"/></svg>',
    nav_help: '<svg class="nav-ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><circle cx="12" cy="12" r="9.5"/><path d="M9.4 9.3a2.8 2.8 0 0 1 5.3 1c0 1.8-2.7 2.2-2.7 3.7"/><circle cx="12" cy="17.2" r=".9" fill="currentColor" stroke="none"/></svg>',
    nav_dev: '<svg class="nav-ico" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><rect x="2.5" y="4" width="19" height="16" rx="2.5"/><path d="m7.5 9.5 3 2.5-3 2.5"/><path d="M12.5 14.5h4"/></svg>'
  };
  const LANG_FLAGS = {
    fr: '<svg class="flag-ico" viewBox="0 0 21 15" aria-hidden="true"><rect width="7" height="15" fill="#0055A4"/><rect x="7" width="7" height="15" fill="#FFF"/><rect x="14" width="7" height="15" fill="#EF4135"/></svg>',
    en: '<svg class="flag-ico" viewBox="0 0 21 15" aria-hidden="true"><rect width="21" height="15" fill="#012169"/><path d="M0 0 21 15M21 0 0 15" stroke="#FFF" stroke-width="2.6"/><path d="M0 0 21 15M21 0 0 15" stroke="#C8102E" stroke-width="1.2"/><path d="M10.5 0v15M0 7.5h21" stroke="#FFF" stroke-width="4.2"/><path d="M10.5 0v15M0 7.5h21" stroke="#C8102E" stroke-width="2.4"/></svg>',
    it: '<svg class="flag-ico" viewBox="0 0 21 15" aria-hidden="true"><rect width="7" height="15" fill="#009246"/><rect x="7" width="7" height="15" fill="#FFF"/><rect x="14" width="7" height="15" fill="#CE2B37"/></svg>',
    zh: '<svg class="flag-ico" viewBox="0 0 21 15" aria-hidden="true"><rect width="21" height="15" fill="#DE2910"/><polygon points="5.2,2.4 6.1,5.1 3.8,3.4 6.6,3.4 4.3,5.1" fill="#FFDE00"/><circle cx="9.2" cy="2.6" r=".65" fill="#FFDE00"/><circle cx="10.4" cy="4.2" r=".65" fill="#FFDE00"/><circle cx="10.4" cy="6.2" r=".65" fill="#FFDE00"/><circle cx="9.2" cy="7.6" r=".65" fill="#FFDE00"/></svg>',
    ru: '<svg class="flag-ico" viewBox="0 0 21 15" aria-hidden="true"><rect width="21" height="5" fill="#FFF"/><rect y="5" width="21" height="5" fill="#0039A6"/><rect y="10" width="21" height="5" fill="#D52B1E"/></svg>'
  };
  const LANG_META = {
    fr: { code: 'FR', name: 'Français' },
    en: { code: 'EN', name: 'English' },
    it: { code: 'IT', name: 'Italiano' },
    zh: { code: '中文', name: '中文' },
    ru: { code: 'RU', name: 'Русский' }
  };
  const ICO_CHEV = '<svg class="lang-chev" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="m6 9 6 6 6-6"/></svg>';
  const ICO_SUN = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><circle cx="12" cy="12" r="4"/><path d="M12 2v2.2M12 19.8V22M4.9 4.9l1.6 1.6M17.5 17.5l1.6 1.6M2 12h2.2M19.8 12H22M4.9 19.1l1.6-1.6M17.5 6.5l1.6-1.6"/></svg>';
  const ICO_MOON = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M20.5 14.5A8.5 8.5 0 1 1 9.5 3.5a7 7 0 0 0 11 11z"/></svg>';
  const ICO_MENU = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" aria-hidden="true"><path d="M4 7h16M4 12h16M4 17h16"/></svg>';
  const ICO_X = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" aria-hidden="true"><path d="M6 6l12 12M18 6L6 18"/></svg>';

  document.querySelectorAll('header nav a[data-i18n]').forEach(a => {
    const k = a.getAttribute('data-i18n');
    const ico = NAV_ICONS[k];
    if (!ico) return;
    const txt = a.textContent;
    a.removeAttribute('data-i18n');
    a.innerHTML = `${ico}<span data-i18n="${k}">${txt}</span>`;
  });

  /* Mobile collapsible navigation drawer (<= 768px) */
  const hdrEl = document.querySelector('header');
  const navEl = document.querySelector('header nav');
  const hdrTools = document.querySelector('header .hdr-tools');
  let navToggle = null;
  const setNavOpen = open => {
    if (!hdrEl || !navToggle) return;
    hdrEl.classList.toggle('nav-open', open);
    navToggle.setAttribute('aria-expanded', open ? 'true' : 'false');
    navToggle.innerHTML = open ? ICO_X : ICO_MENU;
  };
  if (hdrEl && navEl && hdrTools) {
    navToggle = document.createElement('button');
    navToggle.type = 'button';
    navToggle.className = 'nav-toggle';
    navToggle.setAttribute('aria-label', 'Menu');
    navToggle.setAttribute('aria-expanded', 'false');
    navToggle.innerHTML = ICO_MENU;
    hdrTools.appendChild(navToggle);
    navToggle.addEventListener('click', e => {
      e.stopPropagation();
      const willOpen = !hdrEl.classList.contains('nav-open');
      if (willOpen && langDrop && langDrop.classList.contains('open')) {
        langDrop.classList.remove('open');
        if (langTrigger) langTrigger.setAttribute('aria-expanded', 'false');
      }
      setNavOpen(willOpen);
    });
    navEl.querySelectorAll('a').forEach(a => a.addEventListener('click', () => setNavOpen(false)));
    document.addEventListener('click', e => {
      if (hdrEl.classList.contains('nav-open') && !hdrEl.contains(e.target)) setNavOpen(false);
    });
    document.addEventListener('keydown', e => {
      if (e.key === 'Escape' && hdrEl.classList.contains('nav-open')) setNavOpen(false);
    });
    window.addEventListener('resize', () => {
      if (window.innerWidth > 768 && hdrEl.classList.contains('nav-open')) setNavOpen(false);
    });
  }

  /* Transform .lang-bar into a compact accordion dropdown button on the right of the topbar */
  let langDrop = null, langTrigger = null;
  const oldLangBar = document.querySelector('header .lang-bar');
  if (oldLangBar) {
    langDrop = document.createElement('div');
    langDrop.className = 'lang-drop';
    langTrigger = document.createElement('button');
    langTrigger.type = 'button';
    langTrigger.className = 'lang-trigger';
    langTrigger.setAttribute('aria-haspopup', 'true');
    langTrigger.setAttribute('aria-expanded', 'false');
    const menu = document.createElement('div');
    menu.className = 'lang-menu';
    menu.setAttribute('role', 'menu');
    oldLangBar.querySelectorAll('.lang-btn[data-lang]').forEach(b => {
      const code = b.dataset.lang;
      const m = LANG_META[code] || { code: code.toUpperCase(), name: b.textContent };
      const f = LANG_FLAGS[code] || '';
      b.setAttribute('role', 'menuitem');
      b.innerHTML = `<span class="lang-left">${f}<span>${m.name}</span></span><span class="lang-code">${m.code}</span>`;
      menu.appendChild(b);
    });
    langDrop.appendChild(langTrigger);
    langDrop.appendChild(menu);
    oldLangBar.replaceWith(langDrop);

    const setDropOpen = open => {
      langDrop.classList.toggle('open', open);
      langTrigger.setAttribute('aria-expanded', open ? 'true' : 'false');
    };
    langTrigger.addEventListener('click', e => {
      e.stopPropagation();
      if (!langDrop.classList.contains('open')) setNavOpen(false);
      setDropOpen(!langDrop.classList.contains('open'));
    });
    document.addEventListener('click', e => {
      if (langDrop.classList.contains('open') && !langDrop.contains(e.target)) setDropOpen(false);
    });
    document.addEventListener('keydown', e => {
      if (e.key === 'Escape' && langDrop.classList.contains('open')) setDropOpen(false);
    });
  }
  const syncLangTrigger = l => {
    if (!langTrigger) return;
    const m = LANG_META[l] || { code: l.toUpperCase(), name: l };
    const f = LANG_FLAGS[l] || '';
    langTrigger.innerHTML = `${f}<span>${m.code}</span>${ICO_CHEV}`;
  };

  /* ---- Theme toggle ---- */
  const savedTheme = localStorage.getItem('wup_theme');
  if (savedTheme === 'dark' || savedTheme === 'light') {
    document.documentElement.setAttribute('data-theme', savedTheme);
  }
  const isDark = () => {
    const t = document.documentElement.getAttribute('data-theme');
    if (t) return t === 'dark';
    return window.matchMedia && window.matchMedia('(prefers-color-scheme: dark)').matches;
  };
  const syncThemeBtn = () => {
    const b = document.getElementById('themeBtn');
    if (b) b.innerHTML = isDark() ? ICO_SUN : ICO_MOON;
  };

  /* ---- i18n apply ---- */
  function applyLang(l) {
    if (!window.WUP_I18N?.[l]) return;
    lang = l;
    localStorage.setItem('wup_lang', l);
    document.documentElement.lang = l === 'zh' ? 'zh-CN' : l;
    document.querySelectorAll('[data-i18n]').forEach(el => {
      const k = el.getAttribute('data-i18n');
      const v = T(k);
      if (v) el.textContent = v;
    });
    document.querySelectorAll('[data-i18n-html]').forEach(el => {
      const k = el.getAttribute('data-i18n-html');
      const v = T(k);
      if (v) el.innerHTML = v;
    });
    document.querySelectorAll('[data-i18n-ph]').forEach(el => {
      const k = el.getAttribute('data-i18n-ph');
      const v = T(k);
      if (v) el.setAttribute('placeholder', v);
    });
    document.querySelectorAll('.lang-btn').forEach(b => b.classList.toggle('active', b.dataset.lang === l));
    syncLangTrigger(l);
    if (langDrop) { langDrop.classList.remove('open'); if (langTrigger) langTrigger.setAttribute('aria-expanded', 'false'); }
    renderFolders();
    renderApps();
    renderReleases();
    syncIfixit();
    syncHeroCaps();
  }

  /* ---- Header tools wiring ---- */
  document.querySelectorAll('.lang-btn').forEach(b => {
    b.addEventListener('click', () => applyLang(b.dataset.lang));
  });
  const themeBtn = document.getElementById('themeBtn');
  if (themeBtn) {
    syncThemeBtn();
    themeBtn.addEventListener('click', () => {
      const next = isDark() ? 'light' : 'dark';
      document.documentElement.setAttribute('data-theme', next);
      localStorage.setItem('wup_theme', next);
      syncThemeBtn();
    });
  }

  /* ---- Copy Store URL ---- */
  document.querySelectorAll('[data-copy-store]').forEach(btn => {
    btn.addEventListener('click', () => {
      navigator.clipboard?.writeText(BASE + '/store').catch(() => {});
      const prev = btn.textContent;
      btn.textContent = T('copied');
      setTimeout(() => { btn.textContent = T('copy_btn') || prev; }, 1600);
    });
  });

  /* ---- Screenshot Lightbox ---- */
  const lb = document.createElement('div');
  lb.className = 'lightbox';
  const lbImg = document.createElement('img');
  lb.appendChild(lbImg);
  lb.addEventListener('click', () => lb.classList.remove('open'));
  document.body.appendChild(lb);
  function openLightbox(src, alt) {
    lbImg.src = src;
    lbImg.alt = alt || '';
    lb.classList.add('open');
  }
  document.querySelectorAll('img.screen, .shot img').forEach(img => {
    img.addEventListener('click', () => openLightbox(img.currentSrc || img.src, img.alt));
  });

  /* ---- Studio Wii U GamePad Hero Carousel ---- */
  const heroUpdaters = [];
  function syncHeroCaps() { heroUpdaters.forEach(fn => fn()); }
  document.querySelectorAll('[data-hero-carousel]').forEach(root => {
    const slides = Array.from(root.querySelectorAll('.pad-slide'));
    if (!slides.length) return;
    const capEl = root.querySelector('[data-pad-cap]');
    const dotsBox = root.querySelector('[data-pad-dots]');
    const prevBtn = root.querySelector('.pad-prev');
    const nextBtn = root.querySelector('.pad-next');
    const lcd = root.querySelector('.pad-lcd');
    let idx = 0, timer = 0, paused = false;

    const dots = slides.map((s, i) => {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'pad-dot' + (i === 0 ? ' active' : '');
      b.setAttribute('aria-label', s.alt || ('Slide ' + (i + 1)));
      b.addEventListener('click', () => { go(i); restart(); });
      if (dotsBox) dotsBox.appendChild(b);
      return b;
    });

    function syncCap() {
      if (!capEl) return;
      const s = slides[idx];
      const k = s.dataset.capKey;
      capEl.textContent = (k && T(k) !== k) ? T(k) : (s.dataset.cap || s.alt || '');
    }
    heroUpdaters.push(syncCap);

    function go(n) {
      idx = (n + slides.length) % slides.length;
      slides.forEach((s, i) => s.classList.toggle('active', i === idx));
      dots.forEach((d, i) => d.classList.toggle('active', i === idx));
      syncCap();
    }
    function restart() {
      clearInterval(timer);
      timer = setInterval(() => {
        if (!paused && !lb.classList.contains('open') && !modal.classList.contains('open')) go(idx + 1);
      }, 4500);
    }

    if (prevBtn) prevBtn.addEventListener('click', () => { go(idx - 1); restart(); });
    if (nextBtn) nextBtn.addEventListener('click', () => { go(idx + 1); restart(); });
    if (lcd) {
      lcd.addEventListener('click', () => {
        const cur = slides[idx];
        openLightbox(cur.currentSrc || cur.src, cur.alt);
      });
      let sx = 0;
      lcd.addEventListener('touchstart', e => { sx = e.touches[0].clientX; }, { passive: true });
      lcd.addEventListener('touchend', e => {
        const dx = e.changedTouches[0].clientX - sx;
        if (Math.abs(dx) > 36) { go(idx + (dx < 0 ? 1 : -1)); restart(); }
      }, { passive: true });
    }
    root.addEventListener('mouseenter', () => { paused = true; });
    root.addEventListener('mouseleave', () => { paused = false; });
    go(0);
    restart();
  });

  /* ---- Pro App Detail Modal & 3-Screenshot Carousel ---- */
  const modal = document.createElement('div');
  modal.className = 'app-modal';
  modal.setAttribute('role', 'dialog');
  modal.setAttribute('aria-modal', 'true');
  modal.innerHTML = `
    <div class="app-dialog">
      <div class="am-head">
        <div class="am-ico"></div>
        <div class="am-title">
          <h2></h2>
          <div class="am-meta"></div>
        </div>
        <button type="button" class="am-close" aria-label="Fermer">✕</button>
      </div>
      <div class="am-stage">
        <img alt="">
        <button type="button" class="am-nav am-prev" aria-label="Précédent">‹</button>
        <button type="button" class="am-nav am-next" aria-label="Suivant">›</button>
        <span class="am-count"></span>
      </div>
      <div class="am-thumbs"></div>
      <p class="am-desc"></p>
      <div class="am-foot">
        <span class="am-hint"></span>
        <div class="tile-acts">
          <a class="button" data-am-dl download></a>
        </div>
      </div>
    </div>`;
  document.body.appendChild(modal);

  function closeAppModal() {
    modal.classList.remove('open');
    document.body.style.overflow = '';
    modalApp = null;
  }
  function getAppShots(slug) {
    const n = shotsMap[slug] || 0;
    const arr = [];
    for (let i = 1; i <= n; i++) arr.push(`${shotsBase}${encodeURIComponent(slug)}/${i}.webp`);
    return arr;
  }
  function renderAppModalSlide() {
    if (!modalApp) return;
    const shots = getAppShots(modalApp.name);
    const stage = modal.querySelector('.am-stage');
    const thumbs = modal.querySelector('.am-thumbs');
    if (!shots.length) {
      stage.style.display = 'none';
      thumbs.style.display = 'none';
      return;
    }
    stage.style.display = '';
    thumbs.style.display = '';
    modalIdx = ((modalIdx % shots.length) + shots.length) % shots.length;
    const mainImg = stage.querySelector('img');
    mainImg.src = shots[modalIdx];
    mainImg.alt = `${modalApp.title} — ${modalIdx + 1}/${shots.length}`;
    stage.querySelector('.am-count').textContent = `${modalIdx + 1} / ${shots.length}`;
    thumbs.querySelectorAll('.am-thumb').forEach((b, i) => b.classList.toggle('active', i === modalIdx));
  }
  function openAppModal(app, startIdx = 0) {
    modalApp = app;
    modalIdx = startIdx;
    const icoWrap = modal.querySelector('.am-ico');
    icoWrap.innerHTML = '';
    const img = document.createElement('img');
    img.alt = app.title;
    img.src = storeBase + 'packages/' + app.name + '/icon.png';
    img.onerror = () => { const ic = document.createElement('i'); ic.textContent = (app.title || '?')[0]; img.replaceWith(ic); };
    icoWrap.appendChild(img);

    const catColor = FCOLOR[(app.category || '').toLowerCase()] || '#0284c7';
    modal.querySelector('.am-title h2').textContent = app.title;
    modal.querySelector('.am-meta').innerHTML =
      `<span class="tag cat" style="background:${catColor}"></span><span class="tag"></span><span></span>`;
    modal.querySelector('.am-meta .tag.cat').textContent = app.category || 'Games';
    modal.querySelectorAll('.am-meta .tag')[1].textContent = 'v' + (app.version || '1.0');
    modal.querySelector('.am-meta span:last-child').textContent = `${app.author || 'wup-homebrew'} • ${fmtKb(app.filesize || 0)}`;
    modal.querySelector('.am-desc').textContent = app.description || '';
    modal.querySelector('.am-hint').textContent = T('modal_hint');
    modal.querySelector('.am-close').setAttribute('aria-label', T('modal_close'));
    modal.querySelector('.am-prev').setAttribute('aria-label', T('modal_prev'));
    modal.querySelector('.am-next').setAttribute('aria-label', T('modal_next'));
    const dl = modal.querySelector('[data-am-dl]');
    dl.href = `${storeBase}zips/${encodeURIComponent(app.name)}.zip`;
    dl.textContent = `${T('dl_zip')} (${fmtKb(app.filesize || 0)})`;

    const shots = getAppShots(app.name);
    const thumbs = modal.querySelector('.am-thumbs');
    thumbs.innerHTML = '';
    shots.forEach((src, i) => {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'am-thumb';
      b.innerHTML = `<img src="${src}" alt="${app.title} ${i + 1}" loading="lazy">`;
      b.addEventListener('click', () => { modalIdx = i; renderAppModalSlide(); });
      thumbs.appendChild(b);
    });
    renderAppModalSlide();
    modal.classList.add('open');
    document.body.style.overflow = 'hidden';
  }

  modal.addEventListener('click', e => { if (e.target === modal) closeAppModal(); });
  modal.querySelector('.am-close').addEventListener('click', closeAppModal);
  modal.querySelector('.am-prev').addEventListener('click', () => { modalIdx--; renderAppModalSlide(); });
  modal.querySelector('.am-next').addEventListener('click', () => { modalIdx++; renderAppModalSlide(); });
  modal.querySelector('.am-stage img').addEventListener('click', e => openLightbox(e.target.src, e.target.alt));

  let touchStartX = 0;
  modal.querySelector('.am-stage').addEventListener('touchstart', e => { touchStartX = e.touches[0].clientX; }, { passive: true });
  modal.querySelector('.am-stage').addEventListener('touchend', e => {
    const dx = e.changedTouches[0].clientX - touchStartX;
    if (Math.abs(dx) > 40) { modalIdx += dx < 0 ? 1 : -1; renderAppModalSlide(); }
  }, { passive: true });

  document.addEventListener('keydown', e => {
    if (e.key === 'Escape') {
      if (lb.classList.contains('open')) lb.classList.remove('open');
      else if (modal.classList.contains('open')) closeAppModal();
    } else if (modal.classList.contains('open') && !lb.classList.contains('open')) {
      if (e.key === 'ArrowLeft') { modalIdx--; renderAppModalSlide(); }
      else if (e.key === 'ArrowRight') { modalIdx++; renderAppModalSlide(); }
    }
  });

  /* ---- Render 9 Folders ---- */
  function fmtKb(kb) {
    return kb >= 1024 ? (kb / 1024).toFixed(1) + ' Mo' : kb + ' Ko';
  }
  function renderFolders() {
    const grid = document.querySelector('[data-folders]');
    if (!grid) return;
    const counts = {};
    allApps.forEach(a => {
      const c = (a.category || 'Games').toLowerCase();
      counts[c] = (counts[c] || 0) + 1;
    });
    grid.innerHTML = '';
    FOLDERS.forEach(f => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'fcard' + (activeFolder === f.name ? ' active' : '');
      btn.style.setProperty('--fc', f.color);
      btn.innerHTML = `<div class="ficon">${f.svg}</div><div class="fmeta"><div class="fname">${f.name}</div><div class="fdesc">${T(f.key)}</div></div><span class="fbadge">${counts[f.name.toLowerCase()] || 0}</span>`;
      btn.addEventListener('click', () => {
        activeFolder = (activeFolder === f.name) ? 'ALL' : f.name;
        renderFolders();
        renderApps();
      });
      grid.appendChild(btn);
    });
  }

  /* ---- Render Apps ---- */
  function renderApps() {
    const box = document.querySelector('[data-apps]');
    if (!box) return;
    const q = searchQuery.trim().toLowerCase();
    const limit = parseInt(box.dataset.limit || '0', 10);
    let list = allApps.filter(a => {
      if (activeFolder !== 'ALL' && (a.category || '').toLowerCase() !== activeFolder.toLowerCase()) return false;
      if (q && !(a.title + ' ' + a.description + ' ' + a.category + ' ' + a.author).toLowerCase().includes(q)) return false;
      return true;
    });
    if (limit > 0 && activeFolder === 'ALL' && !q) list = list.slice(0, limit);
    box.innerHTML = '';
    if (!list.length) {
      box.innerHTML = `<p class="small">${allApps.length ? '0 résultat.' : 'Chargement du catalogue…'}</p>`;
      return;
    }
    list.forEach(a => {
      const d = document.createElement('div');
      d.className = 'tile';
      const shotCount = shotsMap[a.name] || 0;
      const inner = document.createElement('div');
      inner.className = 'tile-inner';
      const img = document.createElement('img');
      img.alt = a.title;
      img.loading = 'lazy';
      img.src = storeBase + 'packages/' + a.name + '/icon.png';
      img.onerror = () => {
        const ic = document.createElement('i');
        ic.textContent = (a.title || '?')[0];
        img.replaceWith(ic);
      };
      const catColor = FCOLOR[(a.category || '').toLowerCase()] || '#0284c7';
      const body = document.createElement('div');
      body.className = 'tile-body';
      body.innerHTML = `
        <div class="tile-top">
          <h3></h3>
          <span class="tag cat" style="background:${catColor}"></span>
          <span class="tag"></span>
        </div>
        <p></p>`;
      const h3 = body.querySelector('h3');
      h3.textContent = a.title;
      if (shotCount > 0) h3.addEventListener('click', () => openAppModal(a, 0));
      body.querySelector('.tag.cat').textContent = a.category || 'Games';
      body.querySelectorAll('.tag')[1].textContent = 'v' + (a.version || '1.0');
      body.querySelector('p').textContent = a.description || '';
      inner.append(img, body);
      d.appendChild(inner);

      if (shotCount > 0) {
        const shotBtn = document.createElement('button');
        shotBtn.type = 'button';
        shotBtn.className = 'tile-shot';
        shotBtn.innerHTML = `<img src="${shotsBase}${encodeURIComponent(a.name)}/1.webp" width="854" height="480" loading="lazy" alt="${a.title}"><span class="tile-shot-badge">📷 ${shotCount} ${T('shots_lbl')}</span>`;
        shotBtn.addEventListener('click', () => openAppModal(a, 0));
        d.appendChild(shotBtn);
      }

      const foot = document.createElement('div');
      foot.className = 'tile-foot';
      foot.innerHTML = `
        <span></span>
        <div class="tile-acts">
          ${shotCount > 0 ? `<button type="button" class="tile-btn">📷 ${T('shots_btn')}</button>` : ''}
          <a class="tile-dl" href="${storeBase}zips/${encodeURIComponent(a.name)}.zip">${T('dl_zip')}</a>
        </div>`;
      foot.querySelector('span').textContent = `${a.author || 'wup-homebrew'} • ${fmtKb(a.filesize || 0)}`;
      if (shotCount > 0) foot.querySelector('.tile-btn').addEventListener('click', () => openAppModal(a, 0));
      d.appendChild(foot);
      box.appendChild(d);
    });
  }

  /* ---- Render Releases ---- */
  function renderReleases() {
    const box = document.querySelector('[data-releases]');
    if (!box || !allReleases.length) return;
    const limit = parseInt(box.dataset.limit || '0', 10);
    const list = limit > 0 ? allReleases.slice(0, limit) : allReleases;
    box.innerHTML = '';
    list.forEach((rel, idx) => {
      const asset = (rel.assets && rel.assets[0]) || {};
      const kb = asset.size ? Math.round(asset.size / 1024) : 0;
      const date = (rel.published_at || '').slice(0, 10);
      const card = document.createElement('div');
      card.className = 'rel-card';
      card.innerHTML = `
        <div class="rel-head">
          <span class="rel-tag"></span>
          ${idx === 0 ? `<span class="rel-latest">${T('latest_lbl')}</span>` : ''}
          <strong></strong>
          <span class="small" style="margin-left:auto">${date}${kb ? ' • ' + fmtKb(kb) : ''}</span>
          ${asset.browser_download_url ? `<a class="tile-dl" href="${asset.browser_download_url}">.zip</a>` : ''}
        </div>
        <p class="rel-body"></p>`;
      card.querySelector('.rel-tag').textContent = rel.tag_name || '';
      card.querySelector('strong').textContent = rel.name || '';
      card.querySelector('.rel-body').textContent = rel.body || '';
      box.appendChild(card);
    });
  }

  const searchIn = document.getElementById('storeSearch');
  if (searchIn) {
    searchIn.addEventListener('input', e => { searchQuery = e.target.value; renderApps(); });
  }
  const allBtn = document.getElementById('allFoldersBtn');
  if (allBtn) {
    allBtn.addEventListener('click', () => { activeFolder = 'ALL'; renderFolders(); renderApps(); });
  }

  /* ---- Fetch Live Data (local dist-web first when served over HTTP, else freelance-addons.net/wup) ---- */
  fetchJson('./releases.json', BASE + '/releases.json')
    .then(({ data: list }) => {
      if (!Array.isArray(list) || !list.length) return;
      allReleases = list;
      const latest = list[0];
      document.querySelectorAll('[data-version]').forEach(el => {
        el.textContent = ' ' + latest.tag_name;
      });
      if (latest.assets && latest.assets[0]?.browser_download_url) {
        document.querySelectorAll('[data-latest-dl]').forEach(a => {
          a.href = latest.assets[0].browser_download_url;
        });
      }
      renderReleases();
    }).catch(() => {});

  if (document.querySelector('[data-apps]') || document.querySelector('[data-folders]')) {
    fetchJson('./img/apps/shots.json', BASE + '/img/apps/shots.json')
      .then(({ data: s, local }) => {
        if (s && typeof s === 'object') {
          shotsMap = s;
          shotsBase = local ? './img/apps/' : (BASE + '/img/apps/');
          if (allApps.length) renderApps();
        }
      }).catch(() => {});

    fetchJson('./store/repo.json', BASE + '/store/repo.json')
      .then(({ data: j, local }) => {
        if (!j || !Array.isArray(j.packages)) return;
        storeBase = local ? './store/' : (BASE + '/store/');
        allApps = j.packages.slice().sort((a, b) => a.title.localeCompare(b.title));
        renderFolders();
        renderApps();
      }).catch(() => {
        const box = document.querySelector('[data-apps]');
        if (box) box.innerHTML = `<p class="small">Catalogue disponible dans + Store sur le GamePad (${BASE}/store).</p>`;
      });
  }

  applyLang(lang);
})();
