// The real pages the video shows: node capture.js <out folder> (needs playwright)
const {chromium} = require('playwright'), out = process.argv[2];
(async () => {
  const b = await chromium.launch(process.env.HTTPS_PROXY ? {proxy: {server: process.env.HTTPS_PROXY}} : {});
  const open = async (url, scheme) => {
    const p = await b.newPage({viewport: {width: 1280, height: 660}, deviceScaleFactor: 1.5, colorScheme: scheme});
    await p.goto(url, {timeout: 40000}); await p.waitForTimeout(1500); return p;
  };
  const spots = {};
  for (const [l, u] of [['es', ''], ['en', 'en/']]) {
    const p = await open('https://felixayram.github.io/Feditor-OMSI-2/' + u, 'dark');
    await p.screenshot({path: `${out}/web_${l}.png`});
    spots['web_' + l] = await p.locator('.btn-main').first().boundingBox();
  }
  const p = await open('https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest', 'dark');
  for (let y = 0; y < 5000; y += 500) { await p.evaluate(y => scrollTo(0, y), y); await p.waitForTimeout(250); }
  await p.waitForSelector('a[href*="/releases/download/"]'); await p.waitForTimeout(800);
  await p.evaluate(() => scrollTo(0, 0));
  for (const [k, s] of [['zip', 'a[href*="/releases/download/"][href$=".zip"]'], ['apk', 'a[href$=".apk"]'], ['src', 'a[href*="/archive/"]']])
    spots[k] = await p.locator(s).first().boundingBox();
  spots.height = await p.evaluate(() => document.documentElement.scrollHeight);
  await p.screenshot({path: `${out}/gh.png`, fullPage: true});
  require('fs').writeFileSync(`${out}/spots.js`, 'const SPOTS=' + JSON.stringify(spots));
  console.log(spots); await b.close();
})();
