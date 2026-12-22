// Smoke test for the browser build in headless Chromium (Playwright).
//
//   node web/smoke/smoke.cjs <url> <out-dir> [--phone]
//
// Checks: the page starts with no page errors and shows How to play on a first
// visit; the canvas draws the cabin (not one flat colour); walking moves the
// player (W on a desktop, the stick on the phone profile) and looking turns
// them; a tool can be taken (a number key, or a tap on the tool bar); a save
// survives a reload (IndexedDB). Writes PNGs to <out-dir>.
'use strict';
const path = require('path');
// The harness around these checks (the command line, Chromium, fail, open,
// status, until, colourCount and the loading shell's checks) is the Strata
// web kit's smoke/, vendored in web/strata-kit/smoke/ (web/strata-kit/SOURCES).
const { startSmoke } = require('../strata-kit/smoke/service.cjs');

(async () => {
  const smoke = await startSmoke({ playwright: require('playwright'), game: 'kindling' });
  const { page, context, phone, outDir, fail, open, status, until, colourCount } = smoke;
  await open();

  if (!(await page.locator('#help').isVisible())) await fail('How to play was not shown on a first visit');
  await page.locator('#helpClose').click();
  let s = await status();
  console.log(`ready: step ${s.step}, tool ${s.tool}, at (${s.x}, ${s.z})`);
  if (s.step !== 'Survey') await fail('a first visit should start at Survey, not ' + s.step);
  if (s.tools.length !== 10) await fail('expected 10 tools, got ' + s.tools.length);

  await page.waitForTimeout(1500);
  const shot = await page.screenshot({ path: path.join(outDir, 'kindling.png'), timeout: 180000 });
  const colours = colourCount(shot);
  console.log(`screenshot: ${colours} distinct colours`);
  if (colours < 12) await fail('the canvas looks blank (' + colours + ' colours)');

  const start = { x: s.x, z: s.z, yaw: s.yaw };
  const box = await page.locator('#canvas').boundingBox({ timeout: 180000 });
  if (phone) {
    if (!(await page.locator('#panel').isVisible())) await fail('the checklist panel is not shown on a narrow page');
    const panel = await page.locator('#panel').innerText();
    if (!/STEP: Survey/.test(panel)) await fail('the checklist panel does not show the step: ' + panel);
    // Walk: hold the stick forward on the left half.
    const cdp = await context.newCDPSession(page);
    const sx = box.x + box.width * 0.2, sy = box.y + box.height * 0.6;
    const touch = (type, pts) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: pts });
    await touch('touchStart', [{ x: sx, y: sy, id: 1 }]);
    for (let i = 1; i <= 6; i++) await touch('touchMove', [{ x: sx, y: sy - 10 * i, id: 1 }]);
    s = await until((st) => Math.hypot(st.x - start.x, st.z - start.z) > 0.3);
    await touch('touchEnd', []);
    console.log(`after the stick: at (${s.x}, ${s.z})`);
    if (Math.hypot(s.x - start.x, s.z - start.z) <= 0.3) await fail('the stick did not walk the player');
    // Look: drag on the right half.
    const lx = box.x + box.width * 0.75, ly = box.y + box.height * 0.4;
    await touch('touchStart', [{ x: lx, y: ly, id: 2 }]);
    for (let i = 1; i <= 5; i++) await touch('touchMove', [{ x: lx + 12 * i, y: ly, id: 2 }]);
    await touch('touchEnd', []);
    s = await until((st) => Math.abs(st.yaw - start.yaw) > 0.05);
    if (Math.abs(s.yaw - start.yaw) <= 0.05) await fail('a drag on the right half did not turn the view');
    // A tool from the tool bar (after the drag's touch has ended, or the tap
    // reads as a second finger and makes no click).
    await page.waitForTimeout(400);
    await page.locator('#tools [data-tool="1"]').tap();
    s = await until((st) => st.tool === 1);
    if (s.tool !== 1) await fail('tapping the Broom did not take it: tool ' + s.tool);
    await page.locator('#work').dispatchEvent('pointerdown');
    await page.waitForTimeout(500);
    await page.locator('#work').dispatchEvent('pointerup');
  } else {
    await page.keyboard.down('KeyW');
    s = await until((st) => Math.hypot(st.x - start.x, st.z - start.z) > 0.3);
    await page.keyboard.up('KeyW');
    console.log(`after W: at (${s.x}, ${s.z})`);
    if (Math.hypot(s.x - start.x, s.z - start.z) <= 0.3) await fail('W did not walk the player');
    await page.keyboard.press('Digit2');
    s = await until((st) => st.tool === 2);
    if (s.tool !== 2) await fail('2 did not take the scrub brush: tool ' + s.tool);
    // Closing How to play took the pointer lock: the mouse now looks.
    s = await until((st) => st.captured, 10000);
    if (!s.captured) await fail('the pointer lock was not taken when How to play closed');
    // Headless Chromium fakes movement under the lock (it jumps to the cursor
    // and back), which the page drops as spikes: look through the same call
    // the page's mouse handler makes.
    await page.evaluate(() => window.kindling.look(200, 0));
    s = await until((st) => Math.abs(st.yaw - start.yaw) > 0.1);
    console.log(`after looking: yaw ${start.yaw} -> ${s.yaw}`);
    if (Math.abs(s.yaw - start.yaw) <= 0.1) await fail('looking did not turn the view');
    // Esc's job in a browser: give the mouse back, as the page's buttons need it.
    await page.evaluate(() => document.exitPointerLock());
    s = await until((st) => !st.captured, 10000);
    if (s.captured) await fail('releasing the pointer lock did not reach the game');
    if (!(await page.locator('#clickToPlay').isVisible())) await fail('"Click to play" is not shown without the lock');
  }
  await page.screenshot({ path: path.join(outDir, 'kindling-moved.png'), timeout: 180000 });

  // Save, reload, and the player is where they were.
  // The note may already say "Saved in this browser" from an autosave (every
  // two minutes of play, so on a slow runner before this point): clear it, so
  // that the wait below is for this save's own flush to IndexedDB, not an
  // earlier one, and the reload cannot outrun it.
  await page.evaluate(() => { document.getElementById('saveNote').textContent = ''; });
  await page.locator('#saveBtn').click();
  // The click saves at once (the flush to IndexedDB follows): what was saved
  // is what the game shows now.
  const saved = await status();
  await page.waitForFunction(() => /Saved in this browser/.test(document.getElementById('saveNote').textContent), null,
    { timeout: 20000 }).catch(() => {});
  const note = await page.locator('#saveNote').innerText();
  if (!/Saved in this browser/.test(note) && !phone) await fail('the save note did not confirm: ' + note);
  await open();
  const back = await status();
  console.log(`after a reload: at (${back.x}, ${back.z}), tool ${back.tool}; message "${back.message}"`);
  if (Math.hypot(back.x - saved.x, back.z - saved.z) > 0.25) await fail('the save did not survive a reload');
  if (back.tool !== saved.tool) await fail('the held tool did not survive a reload');
  if (await page.locator('#help').isVisible()) await fail('How to play came back after it was closed once');

  // The loading shell finished; and without WebGL 2 it shows the trailer (or
  // its still) and says why, and the engine never downloads (a started
  // .wasm request is cancelled).
  await smoke.loaderChecks();

  await smoke.finish();
})().catch((e) => {
  console.error(e);
  process.exit(1);
});
