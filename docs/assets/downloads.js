// The HTML contains tested direct links for offline manuals and API outages.
// The plugin and Thor app have independent release tags. Resolve each file
// separately so a Mac-only update cannot displace a working Windows download.
(async () => {
  const page = document.querySelector('[data-repository]');
  if (!page || !/^https?:$/.test(location.protocol)) return;
  const repo = page.dataset.repository;
  try {
    const response = await fetch('https://api.github.com/repos/' + repo + '/releases?per_page=100');
    if (!response.ok) return;
    const releases = await response.json();
    if (!Array.isArray(releases)) return;
    const compare = new Intl.Collator('en', { numeric: true });
    const stable = releases.filter(r => !r.draft && !r.prerelease && r.published_at &&
      /^(plugin-)?v\d+\.\d+(\.\d+)?$/.test(r.tag_name) && Array.isArray(r.assets));
    stable.sort((a, b) => compare.compare(b.tag_name, a.tag_name));
    for (const row of page.querySelectorAll('[data-tag]')) {
      const current = row.dataset.tag;
      const prefix = current.startsWith('plugin-') ? 'plugin-v' : 'v';
      const version = current.slice(prefix.length);
      const filename = selector => row.querySelector(selector).href.split('/').pop();
      const file = filename('.download-file');
      const checksum = filename('.checksum');
      for (const release of stable) {
        const tag = release.tag_name;
        if (!tag.startsWith(prefix) || compare.compare(tag, current) <= 0) continue;
        const next = tag.slice(prefix.length);
        const asset = name => release.assets.find(a =>
          a.name === name.replace(version, next) && a.state === 'uploaded' && a.size > 0);
        const download = asset(file);
        if (!download || !asset(checksum)) continue;
        // Use only the known GitHub URL patterns already present on this page.
        for (const link of row.querySelectorAll('a[data-release]')) {
          link.href = link.href.replaceAll(version, next);
        }
        row.querySelector('.release-version').textContent = next;
        row.querySelector('.release-size').textContent = download.size < 1e6
          ? Math.round(download.size / 1000) + ' kB'
          : (download.size / 1e6).toFixed(1) + ' MB';
        row.dataset.tag = tag;
        break;
      }
    }
  } catch {
    // Keep the published links when GitHub is unavailable.
  }
})();
