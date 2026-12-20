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
    if (b) b.textContent = isDark() ? '☀' : '🌙';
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
    renderFolders();
    renderApps();
    renderReleases();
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
  document.addEventListener('keydown', e => { if (e.key === 'Escape') lb.classList.remove('open'); });
  document.body.appendChild(lb);
  document.querySelectorAll('img.screen, .shot img').forEach(img => {
    img.addEventListener('click', () => {
      lbImg.src = img.currentSrc || img.src;
      lbImg.alt = img.alt || '';
      lb.classList.add('open');
    });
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
        <p></p>
        <div class="tile-foot">
          <span></span>
          <a class="tile-dl" href="${storeBase}zips/${encodeURIComponent(a.name)}.zip">${T('dl_zip')}</a>
        </div>`;
      body.querySelector('h3').textContent = a.title;
      body.querySelector('.tag.cat').textContent = a.category || 'Games';
      body.querySelectorAll('.tag')[1].textContent = 'v' + (a.version || '1.0');
      body.querySelector('p').textContent = a.description || '';
      body.querySelector('.tile-foot span').textContent = `${a.author || 'wup-homebrew'} • ${fmtKb(a.filesize || 0)}`;
      d.append(img, body);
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
