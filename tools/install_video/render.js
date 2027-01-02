// Frames a..b of the video: node render.js <folder with capture.js's pictures> <es|en> <out folder> <part> <parts> [seconds for a contact sheet: 1,5,...]
const {chromium} = require('playwright'), path = require('path'), http = require('http'), fs = require('fs');
const [,, shots, lang, out, part, parts, only] = process.argv, root = path.resolve(__dirname, '../..'), FPS = 25;
(async () => {
  const srv = http.createServer((q, r) => { // (the pictures of capture.js lie elsewhere)
    const u = decodeURIComponent(q.url.split('?')[0]), own = path.join(shots, path.basename(u)), f = fs.existsSync(own) ? own : path.join(root, path.normalize(u));
    if (!fs.existsSync(f)) return r.writeHead(404).end();
    r.writeHead(200, {'Content-Type': {'.html': 'text/html', '.js': 'text/javascript', '.svg': 'image/svg+xml', '.png': 'image/png'}[path.extname(f)] || 'image/jpeg'}).end(fs.readFileSync(f));
  }).listen(0, '127.0.0.1');
  await new Promise(r => srv.once('listening', r));
  const b = await chromium.launch(), p = await b.newPage({viewport: {width: 1280, height: 720}, deviceScaleFactor: 1.5});
  p.on('pageerror', e => { console.error(String(e)); process.exitCode = 1; });
  await p.goto(`http://127.0.0.1:${srv.address().port}/tools/install_video/video.html?l=${lang}`, {waitUntil: 'networkidle'});
  const n = Math.round(await p.evaluate('TOTAL') * FPS), list = only ? only.split(',').map(s => Math.round(s * FPS)) : Array.from({length: n}, (_, i) => i).slice(Math.floor(n * part / parts), Math.floor(n * (+part + 1) / parts));
  for (const i of list) { await p.evaluate(t => seek(t), i / FPS); await p.screenshot({path: `${out}/${String(i).padStart(5, '0')}.jpg`, type: 'jpeg', quality: 93}); }
  console.log(lang, part, list.length); await b.close(); srv.close();
})();
