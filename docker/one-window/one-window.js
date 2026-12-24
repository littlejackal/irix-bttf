// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 littlejackal
// The SGI shows one window. A second one would cover the first, with no way back that a
// user would find, so move its tabs into the first: Ctrl+N, links, pop-ups, torn-off tabs.
async function merge() {
  const windows = (await chrome.windows.getAll({populate: true})).sort((a, b) => a.id - b.id);
  const first = windows.find(w => w.type === "normal");
  let left = false;
  for (const w of windows) {
    if (!first || w.id === first.id || w.incognito !== first.incognito) continue;
    const tabs = w.tabs.map(t => t.id);
    try {
      if (!tabs.length) throw 0;  // it isn't there yet
      await chrome.tabs.move(tabs, {windowId: first.id, index: -1});
      await chrome.tabs.update(tabs[tabs.length - 1], {active: true});
    } catch { left = true; }
  }
  return left;
}
// It fails while a tab is being dragged, so try for a while.
async function keep() {
  for (let i = 0; i < 50 && await merge(); i++)
    await new Promise(done => setTimeout(done, 200));
}
chrome.windows.onCreated.addListener(keep);
chrome.runtime.onStartup.addListener(keep);
