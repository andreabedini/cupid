// Search over the documentation, with the index Zola builds
// (build_search_index in config.toml).  The box in the header is hidden
// until this script runs, so a reader without JavaScript sees no dead
// control.  The index is large, so it is fetched only when the box is
// first used.
(function () {
  "use strict";

  const box = document.querySelector(".search");
  if (!box) return;
  const input = box.querySelector("input");
  const panel = box.querySelector(".search-results");
  const status = box.querySelector(".search-status");
  const list = box.querySelector("ol");

  // The index records each page under its published URL.  Pages link
  // relative to themselves (see base.html), so results do too.
  const site = box.dataset.site;
  const root = box.dataset.root;
  const href = (url) => (url.startsWith(site) ? root + url.slice(site.length) : url);

  const MAX_RESULTS = 10;
  const SNIPPET = 160;

  // Zola stores titles and text HTML-escaped (`=&gt;`); undo that for display.
  const decode = (s) => new DOMParser().parseFromString(s, "text/html").documentElement.textContent;

  let index = null;
  let loading = null;

  function loadScript(src) {
    return new Promise((resolve, reject) => {
      const s = document.createElement("script");
      s.src = src;
      s.onload = resolve;
      s.onerror = () => reject(new Error("cannot load " + src));
      document.head.appendChild(s);
    });
  }

  function load() {
    loading ??= loadScript(root + "elasticlunr.min.js")
      .then(() => loadScript(root + "search_index.en.js"))
      .then(() => { index = elasticlunr.Index.load(window.searchIndex); });
    return loading;
  }

  // The part of a page's text around the first query word it contains,
  // with each occurrence of a query word marked.
  function snippet(body, words) {
    const lower = body.toLowerCase();
    let at = -1;
    for (const w of words) {
      const i = lower.indexOf(w);
      if (i >= 0 && (at < 0 || i < at)) at = i;
    }
    let start = Math.max(0, at - SNIPPET / 4);
    if (start > 0) start = body.indexOf(" ", start) + 1;
    let text = body.slice(start, start + SNIPPET);
    const p = document.createElement("p");
    if (start > 0) text = "…" + text;
    if (start + SNIPPET < body.length) text += "…";

    const pattern = new RegExp(
      "(" + words.map((w) => w.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")).join("|") + ")",
      "gi");
    text.split(pattern).forEach((part, i) => {
      if (i % 2) {
        const m = document.createElement("mark");
        m.textContent = part;
        p.appendChild(m);
      } else {
        p.appendChild(document.createTextNode(part));
      }
    });
    return p;
  }

  function show(query) {
    list.replaceChildren();
    query = query.trim();
    if (!query) {
      panel.hidden = true;
      return;
    }
    const results = index.search(query, {
      bool: "AND",
      expand: true,
      fields: { title: { boost: 2 }, body: { boost: 1 } },
    });
    const words = query.toLowerCase().split(/\s+/).filter((w) => w.length > 1);
    for (const r of results.slice(0, MAX_RESULTS)) {
      const doc = index.documentStore.getDoc(r.ref);
      const li = document.createElement("li");
      const a = document.createElement("a");
      a.href = href(r.ref);
      a.textContent = decode(doc.title);
      li.appendChild(a);
      if (doc.body) li.appendChild(snippet(decode(doc.body), words));
      list.appendChild(li);
    }
    status.textContent =
      results.length === 0 ? "No pages match." :
      results.length > MAX_RESULTS ? `The first ${MAX_RESULTS} of ${results.length} pages.` :
      results.length === 1 ? "One page." : `${results.length} pages.`;
    panel.hidden = false;
  }

  let timer = 0;
  input.addEventListener("input", () => {
    clearTimeout(timer);
    timer = setTimeout(() => {
      load().then(() => show(input.value), (e) => {
        status.textContent = "Search is unavailable: " + e.message;
        panel.hidden = false;
      });
    }, 150);
  });
  input.addEventListener("focus", () => { load().catch(() => {}); }, { once: true });

  input.addEventListener("keydown", (e) => {
    if (e.key === "Enter") {
      const first = list.querySelector("a");
      if (first) location.href = first.href;
    } else if (e.key === "Escape") {
      input.value = "";
      panel.hidden = true;
    }
  });

  // Close the results when focus or a click goes elsewhere on the page.
  document.addEventListener("click", (e) => {
    if (!box.contains(e.target)) panel.hidden = true;
  });
  box.addEventListener("focusout", (e) => {
    if (!box.contains(e.relatedTarget)) panel.hidden = true;
  });
  input.addEventListener("focus", () => {
    if (input.value.trim() && index) panel.hidden = false;
  });

  // "/" anywhere outside a text field jumps to the box.
  document.addEventListener("keydown", (e) => {
    const t = e.target;
    if (e.key === "/" && !(t.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName))) {
      e.preventDefault();
      input.focus();
    }
  });

  box.hidden = false;
})();
