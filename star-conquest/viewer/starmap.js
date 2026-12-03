// 星球争夺的星图：把裁判写的录像画成某一时刻的局面（回合之间连续插值），回放页 index.html 和星球争夺视频的页面共用。
// 用法：const map = createStarMap(canvas, 录像对象, 选项); map.draw(位置, {tps, view});
//   位置的单位是回合：第 n 回合的动画占 (n−1, n]，出发、飞行，到 n 时结算。
//   选项：style 'p5'（视频风格）；names、colors 选手名和颜色（数组，或用 ~ 隔开的字符串；颜色可带可不带 #）；
//     title 换标题；hud、glab、flab、nlab 为 false 时不画信息栏、产量、舰队兵力、星球兵力（缩小的星图用）；board {x0, y0, x1, y1} 指定棋盘区；
//     bg 为 false 时不画背景（透明，叠在页面上）。
//   draw 的 tps：当时每秒几回合，战斗特效按它定时长；view：镜头 {cx, cy, z, x, y}，棋盘上的点 (cx, cy) 放大 z 倍落在屏幕 (x, y)。
//   map.R 是整理好的录像（星球在屏幕上的位置 px 等），map.frame(位置) 是那一刻的局面，map.curve(keys) 见下。
// 画布按 1920×1080 的逻辑尺寸画，draw 时按 canvas.width / 1920 缩放。
(function () {
const Q = { get: () => null };
function createStarMap(cv, data, opts = {}) {
const ctx = cv.getContext('2d');
const api = {};
const optList = v => (Array.isArray(v) ? v : String(v || '').split('~')).filter(Boolean);
const showHud = opts.hud !== false, showGrowth = opts.glab !== false, showFleetLab = opts.flab !== false, showShips = opts.nlab !== false;
let pos = 0, tps = 4, sc = 1, view = null, hl = null, dim = 0, marks = [];
const W = 1920, H = 1080;
const BG = '#0a0d13';
const PALETTE = ['#5ab4ff', '#ff8a5c', '#8fd16a', '#c792ea'];
const NEUTRAL = '#6f7789';
const NAME_MAP = { lookahead: '前瞻', greedy: '贪心', random: '随机', ultra: 'Ultra', rival: 'Rival', 'idle.py': '不动', idle: '不动', sample: '示例', 'fuzz.py': '乱发' };
const FONT = '"Avenir Next", "PingFang SC", "Helvetica Neue", sans-serif';
const BOARD2 = { x0: 70, y0: 150, x1: 1850, y1: 985 };   // 两人图的棋盘区；底部留给字幕
// 视频风格（style:p5，设计者 2026-12-02 在实心和描边环两版样帧里选了描边环）：墨色底，星球是深色芯加选手色环，
// 星球和舰队加贴纸白边和硬投影，数字用片子的标题字体
const P5 = opts.style === 'p5';
const INK = '#17151c', WHITE = '#fbfaf7', SHADOW = '#0b0a0e', P5NEUTRAL = '#4a4756';
const TFONT = '"ZCOOL QingKe HuangYou", "PingFang SC", sans-serif';
function tfont(px) { return `400 ${px}px ${TFONT}`; }
if (P5 && document.fonts) document.fonts.load(tfont(40), '第0123456789回合').then(() => { if (api.onFont) api.onFont(); });

// ---------- 小工具 ----------
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
const lerp = (a, b, t) => a + (b - a) * t;
const easeOut = t => 1 - Math.pow(1 - t, 3);
const io = t => t < .5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2;
function hex(c) { c = c.replace('#', ''); return [0, 2, 4].map(k => parseInt(c.slice(k, k + 2), 16)); }
function mix(a, b, t) { const A = hex(a), B = hex(b); return 'rgb(' + A.map((v, k) => Math.round(lerp(v, B[k], t))).join(',') + ')'; }
function rgba(c, al) { const A = hex(c); return `rgba(${A[0]},${A[1]},${A[2]},${al})`; }
function mulberry(seed) { return () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; }; }
const STARS = (() => { const r = mulberry(7), a = []; for (let k = 0; k < 230; k++) a.push([r() * W, r() * H, .4 + r() * 1.3, .08 + r() * .38]); return a; })();

// ---------- 整理录像 ----------
function botName(cmd) {
  const toks = String(cmd).trim().split(/\s+/);
  const base = toks[toks.length - 1].split('/').pop();
  return NAME_MAP[base] || base;
}
function prepare(d) {
  const P = d.planets, n = P.length, seats = d.players.length, rules = d.rules;
  const S = d.turns.map(t => ({ owner: t.owner, ships: t.ships, fleets: t.fleets }));
  S.push({ owner: d.final.owner, ships: d.final.ships, fleets: d.final.fleets });
  const dist = (a, b) => { const dx = P[a].x - P[b].x, dy = P[a].y - P[b].y; return Math.max(1, Math.ceil(Math.sqrt(dx * dx + dy * dy) - 1e-9)); };
  const arrive = (m, v, dd) => {
    const x = v * dd, k = rules.decay_k;
    if (rules.decay === 'exp') return Math.floor(m * Math.pow(1 - k / 1000, x) + 1e-9);
    return Math.floor(m * Math.max(0, 1000 - k * x) / 1000);
  };
  const steps = [];
  for (let i = 0; i < d.turns.length; i++) {
    const s0 = S[i], s1 = S[i + 1], tr = d.turns[i];
    // 本回合新出发的舰队：先在下一帧里找（剩余 = 总回合 − 1），找不到的是当回合就到的
    const pool = new Map();
    for (const f of s1.fleets) if (f[6] - f[7] === 1) { const k = [f[0], f[1], f[2], f[3], f[5]].join(); if (!pool.has(k)) pool.set(k, []); pool.get(k).push(f); }
    const left = s0.ships.slice(), dep = new Array(n).fill(0), launches = [];
    (tr.orders || []).forEach((ords, seat) => {
      for (const o of ords || []) {
        const [a, b, m, v] = o;
        if (!(a >= 0 && a < n && b >= 0 && b < n) || a === b) continue;
        if (s0.owner[a] !== seat + 1 || !rules.speeds.includes(v) || !(m >= 1 && m <= left[a])) continue;
        left[a] -= m; dep[a] += m;
        const l = pool.get([seat + 1, a, b, m, v].join());
        let f;
        if (l && l.length) f = l.shift();
        else { const dd = dist(a, b), T = Math.ceil(dd / v); f = [seat + 1, a, b, m, arrive(m, v, dd), v, T, T - 1]; }
        launches.push([f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[6]]);   // 记成出发前：剩余 = 总回合
      }
    });
    const moving = s0.fleets.concat(launches);
    const arrivals = new Set(moving.filter(f => f[7] === 1).map(f => f[2]));
    const ev = tr.events || [];
    steps.push({ dep, moving, arrivals, battles: ev.filter(e => e.type === 'battle'), elim: ev.filter(e => e.type === 'eliminated').map(e => e.seat) });
  }
  // 选手名和颜色
  let names = optList(opts.names).filter(Boolean);
  if (names.length !== seats) {
    names = d.players.map(botName);
    const cnt = {}; names.forEach(x => cnt[x] = (cnt[x] || 0) + 1);
    const seen = {}; names = names.map(x => cnt[x] > 1 ? `${x} ${seen[x] = (seen[x] || 0) + 1}` : x);
  }
  let colors = optList(opts.colors).map(c => '#' + c.replace('#', ''));
  if (colors.length !== seats) colors = PALETTE.slice(0, seats);
  // 何时出局（第几帧起算出局）
  const outAt = new Array(seats).fill(Infinity);
  steps.forEach((st, i) => st.elim.forEach(s => { outAt[s] = Math.min(outAt[s], i + 1); }));
  // 版面：按星球外接框缩放到 BOARD；三四人时选手信息排在左边一栏，棋盘往右挪、往上提
  // 不画信息栏（hud:0）时棋盘占满整屏，底部仍留给字幕
  // 选项 board {x0, y0, x1, y1} 可以直接指定棋盘区（视频页面自己排版时用）
  const BOARD = opts.board ? opts.board : !showHud ?{ x0: 70, y0: 60, x1: 1850, y1: 985 } : seats > 2 ? { x0: 430, y0: 60, x1: 1850, y1: 985 } : P5 ? { ...BOARD2, y0: 190 } : BOARD2;
  const rUnit = g => .5 + .36 * Math.sqrt(Math.max(0, g));
  let bx0 = 1e9, bx1 = -1e9, by0 = 1e9, by1 = -1e9;
  for (const p of P) { const r = rUnit(p.growth) + .9; bx0 = Math.min(bx0, p.x - r); bx1 = Math.max(bx1, p.x + r); by0 = Math.min(by0, -p.y - r); by1 = Math.max(by1, -p.y + r); }
  const unit = Math.min((BOARD.x1 - BOARD.x0) / (bx1 - bx0), (BOARD.y1 - BOARD.y0) / (by1 - by0));
  const ox = (BOARD.x0 + BOARD.x1) / 2 - unit * (bx0 + bx1) / 2, oy = (BOARD.y0 + BOARD.y1) / 2 - unit * (by0 + by1) / 2;
  const px = P.map(p => ({ x: ox + unit * p.x, y: oy - unit * p.y, r: unit * rUnit(p.growth), g: p.growth }));
  return { d, P, n, seats, rules, S, steps, names, colors, outAt, px, unit, nSteps: steps.length };
}

// ---------- 某一时刻的局面 ----------
function growthOf(owner, N, g) {
  if (!owner || g <= 0) return 0;
  const gr = R.rules.growth || 'linear';
  if (gr !== 'logistic') return g;
  const K = R.rules.capacity * g;
  if (N >= K) return 0;
  return Math.max(1, Math.floor(4 * g * N * (K - N) / (K * K)));
}
function fxDur() { return clamp(.45 * tps, .35, 2.5); }   // 战斗特效持续几回合（约 0.45 秒）

function frame(p) {
  const N = R.nSteps;
  p = clamp(p, 0, N);
  // 停在整数上时插值可能算成 50.99999999999999，会画成上一回合还没结算的样子（中心星来回闪），吸到整数上
  if (Math.abs(p - Math.round(p)) < 1e-6) p = Math.round(p);
  const i = Math.min(Math.floor(p), N), u = p - i;
  const st = i < N ? R.steps[i] : null, s0 = R.S[i], s1 = st ? R.S[i + 1] : null;
  const planets = [];
  for (let k = 0; k < R.n; k++) {
    let c = s0.ships[k];
    if (st) {
      const base = s0.ships[k] - st.dep[k];
      const c0 = lerp(s0.ships[k], base, easeOut(Math.min(1, u / .12)));
      const target = st.arrivals.has(k) ? base + growthOf(s0.owner[k], base, R.px[k].g) : s1.ships[k];
      c = c0 + (target - base) * u;
    }
    planets.push({ owner: s0.owner[k], ships: Math.max(0, Math.round(c)), pop: 0, ring: null });
  }
  // 最近几回合的战斗特效
  const dur = fxDur();
  for (let j = i; j >= 1 && p - j < dur; j--) {
    const e = (p - j) / dur;
    for (const b of R.steps[j - 1].battles) {
      const pl = planets[b.planet];
      const cap = b.owner_before !== b.owner_after;
      pl.ring = { e, owner: b.owner_after, cap };
      if (cap) pl.pop = Math.max(pl.pop, Math.sin(Math.PI * Math.min(1, e * 1.6)) * (1 - e));
      else pl.pop = Math.max(pl.pop, .35 * Math.sin(Math.PI * Math.min(1, e * 2)) * (1 - e));
    }
  }
  const fleets = [];
  const list = st ? st.moving : s0.fleets;
  for (const f of list) {
    const T = f[6], r = f[7];
    const q = clamp((T - r + (st ? u : 0)) / T, 0, 1);
    // 刚出发的舰队和出发星扣兵同步出现
    const grow = st && r === T ? easeOut(Math.min(1, u / .12)) : 1;
    // launch：出发的回合（位置 launch 时离开出发星，q = (位置 − launch) / T），同一支舰队始终不变
    fleets.push({ owner: f[0], a: f[1], b: f[2], q, grow, ships: Math.round(f[3] - (f[3] - f[4]) * q), speed: f[5], T, launch: i - T + r });
  }
  // 产量（被占领后在特效时间里过渡）
  const prodAt = s => { const a = new Array(R.seats + 1).fill(0); s.owner.forEach((o, k) => a[o] += R.P[k].growth); return a; };
  let prod = prodAt(s0);
  if (i >= 1) { const e = clamp((p - i) / dur, 0, 1); const pp = prodAt(R.S[i - 1]); prod = prod.map((v, k) => lerp(pp[k], v, io(e))); }
  const ships = new Array(R.seats + 1).fill(0);
  planets.forEach(pl => ships[pl.owner] += pl.ships);
  fleets.forEach(f => ships[f.owner] += f.ships);
  // 第 t 回合的动画占 (t−1, t]：出发、飞行，到 t 时结算（战斗特效从这里开始），所以标签取 ceil(p)
  const turn = clamp(Math.ceil(p - 1e-6), 1, R.d.result ? R.d.result.turns : N);
  return { p, i, u, turn, planets, fleets, prod, ships, end: p >= N };
}

// ---------- 画 ----------
function seatColor(owner) { return owner ? R.colors[owner - 1] : P5 ? P5NEUTRAL : NEUTRAL; }
// 描边写数字：先用墨色粗描一圈，再填色
function outlinedText(txt, x, y, fs, fill, w) {
  ctx.lineJoin = 'round'; ctx.lineWidth = w; ctx.strokeStyle = INK; ctx.strokeText(txt, x, y);
  ctx.fillStyle = fill; ctx.fillText(txt, x, y);
}
function font(px, w = 700) { return `${w} ${px}px ${FONT}`; }

function drawBackground() {
  if (opts.bg === false) { ctx.clearRect(0, 0, W, H); return; }
  if (P5) {
    ctx.fillStyle = INK; ctx.fillRect(0, 0, W, H);
    ctx.fillStyle = WHITE;
    for (const [x, y, r, a] of STARS) { ctx.globalAlpha = a * .45; ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2); ctx.fill(); }
    ctx.globalAlpha = 1;
    return;
  }
  ctx.fillStyle = BG; ctx.fillRect(0, 0, W, H);
  const g = ctx.createRadialGradient(W / 2, H * .55, 80, W / 2, H * .55, W * .7);
  g.addColorStop(0, 'rgba(40,52,80,.22)'); g.addColorStop(1, 'rgba(10,13,19,0)');
  ctx.fillStyle = g; ctx.fillRect(0, 0, W, H);
  ctx.fillStyle = '#ffffff';
  for (const [x, y, r, a] of STARS) { ctx.globalAlpha = a; ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2); ctx.fill(); }
  ctx.globalAlpha = 1;
}

function fleetGeom(f) {
  const A = R.px[f.a], B = R.px[f.b];
  const dx = B.x - A.x, dy = B.y - A.y, L = Math.hypot(dx, dy) || 1, ux = dx / L, uy = dy / L;
  const sx = A.x + ux * (A.r + 6), sy = A.y + uy * (A.r + 6), ex = B.x - ux * (B.r + 6), ey = B.y - uy * (B.r + 6);
  const l = Math.max(0, Math.hypot(ex - sx, ey - sy));
  return { sx, sy, ex, ey, ux, uy, l, x: sx + ux * l * f.q, y: sy + uy * l * f.q };
}

function drawFleets(F) {
  // 航线：从舰队当前位置到目标的虚线
  ctx.lineWidth = 1.5; ctx.setLineDash([4, 7]);
  for (const f of F.fleets) {
    const g = fleetGeom(f);
    ctx.strokeStyle = rgba(seatColor(f.owner), (P5 ? .3 : .18) * f.grow);
    ctx.beginPath(); ctx.moveTo(g.x, g.y); ctx.lineTo(g.ex, g.ey); ctx.stroke();
  }
  ctx.setLineDash([]);
  if (P5) { drawConvoysP5(F); return; }
  for (const f of F.fleets) {
    const g = fleetGeom(f), col = seatColor(f.owner);
    const e = hl ? +hl(f) || 0 : 0;   // 突出的舰队（视频页面讲到它时）：放大、加白圈、一定标数字；其余按 dim 压暗
    const s = (6 + 2.1 * Math.sqrt(Math.max(1, f.ships))) * (.3 + .7 * f.grow) * (1 + .45 * e);
    ctx.globalAlpha = f.grow * (hl && !e ? 1 - .75 * dim : 1);
    if (P5) { drawFleetP5(f, g, col, s, e); ctx.globalAlpha = 1; continue; }
    // 尾迹
    const tl = Math.min(g.l * f.q, s * 3.2);
    const tg = ctx.createLinearGradient(g.x, g.y, g.x - g.ux * tl, g.y - g.uy * tl);
    tg.addColorStop(0, rgba(col, .45)); tg.addColorStop(1, rgba(col, 0));
    ctx.strokeStyle = tg; ctx.lineWidth = Math.max(2, s * .5); ctx.lineCap = 'round';
    ctx.beginPath(); ctx.moveTo(g.x, g.y); ctx.lineTo(g.x - g.ux * tl, g.y - g.uy * tl); ctx.stroke();
    // 箭头
    ctx.save(); ctx.translate(g.x, g.y); ctx.rotate(Math.atan2(g.uy, g.ux));
    ctx.beginPath(); ctx.moveTo(s, 0); ctx.lineTo(-s * .75, s * .62); ctx.lineTo(-s * .35, 0); ctx.lineTo(-s * .75, -s * .62); ctx.closePath();
    ctx.fillStyle = col; ctx.fill();
    ctx.restore();
    // 兵力，标在航线法向一侧
    // 小股舰队的数字小一号、淡一些，免得满屏数字
    const small = f.ships < 6, nx = -g.uy, ny = g.ux, off = s + (small ? 9 : 11);
    ctx.font = font(small ? 14 : 17, 600); ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    ctx.lineWidth = 4; ctx.strokeStyle = BG; ctx.lineJoin = 'round';
    ctx.strokeText(f.ships, g.x + nx * off, g.y + ny * off);
    ctx.fillStyle = small ? rgba(col, .75) : mix(col, '#ffffff', .35); ctx.fillText(f.ships, g.x + nx * off, g.y + ny * off);
    ctx.globalAlpha = 1;
  }
}

// 视频风格的舰队。同一条航线上连续派出的舰队（慢档运输队一串一串的）：
// - 箭头不合并，每支画在自己的位置上，都是匀速往前飞，连续派兵就是一串在流动。（原来把挨近的几支合成一个
//   箭头画在最前面那支的位置，最前面那支每回合到站、分组每回合重排，箭头就每回合往回跳一截，像在抽搐；
//   设计者 2026-12-02 发现，小满量过：合并时回合交界处箭头回跳最多 29 px，不合并时 0。）
// - 兵力数字合并：按出发回合固定分段（同一航线每 k 个出发回合一段，k 让一段的跨度不超过 70 px，数字不挤），一段只标一个
//   合计。数字放在这一段出发时间正中的那一点上（那一刻出发的舰队会在的位置），随时间匀速前进，不跟着某一支，
//   所以段里有舰队到站、新出发时都不跳，只是合计变小。
// - 讲解要突出的舰队（hl）按整段的合计判断（f.ships 是段合计）；白圈画在段里兵最多的那支上。
function drawConvoysP5(F) {
  const routes = new Map();
  for (const f of F.fleets) { const k = f.owner + ',' + f.a + ',' + f.b + ',' + f.speed; if (!routes.has(k)) routes.set(k, []); routes.get(k).push(f); }
  for (const list of routes.values()) {
    const f0 = list[0], T = f0.T, col = seatColor(f0.owner), L = fleetGeom(f0).l;
    const k = Math.max(1, Math.floor(70 / Math.max(1e-6, L / T)));
    const segs = new Map();
    for (const f of list) { const b = Math.floor(f.launch / k); if (!segs.has(b)) segs.set(b, []); segs.get(b).push(f); }
    for (const [b, m] of segs) {
      const seg = { owner: f0.owner, a: f0.a, b: f0.b, speed: f0.speed, ships: m.reduce((n, f) => n + f.ships, 0) };
      const e = hl ? +hl(seg) || 0 : 0, fade = hl && !e ? 1 - .75 * dim : 1;
      const main = m.reduce((x, y) => y.ships > x.ships ? y : x);
      m.sort((x, y) => x.q - y.q);
      for (const f of m) {
        const s = (6 + 2.1 * Math.sqrt(Math.max(1, f.ships))) * (.3 + .7 * f.grow) * (1 + .45 * e);
        ctx.globalAlpha = f.grow * fade;
        drawFleetP5(f, fleetGeom(f), col, s, f === main ? e : 0, false);
      }
      // 这一段的数字：标在出发时间正中那一点上
      if (e || (seg.ships >= 6 && showFleetLab)) {
        const qv = clamp((F.p - (b * k + (k - 1) / 2)) / T, 0, 1), g = fleetGeom({ a: f0.a, b: f0.b, q: qv });
        const s = (6 + 2.1 * Math.sqrt(Math.max(1, main.ships))) * (1 + .45 * e), ow = clamp(s * .22, 2.5, 5);
        ctx.globalAlpha = Math.max(...m.map(f => f.grow)) * fade;
        fleetLabelP5(seg.ships, g, s + ow, e);
      }
      ctx.globalAlpha = 1;
    }
  }
}
// 视频风格的舰队兵力：标在航线法向一侧，离点 (g.x, g.y) 半径 r 之外，标题字体
function fleetLabelP5(n, g, r, e = 0) {
  const nx = -g.uy, ny = g.ux, off = r + 14 + 10 * e, fs = Math.round((n >= 50 ? 26 : 22) * (1 + .6 * e));
  ctx.font = tfont(fs); ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
  outlinedText(n, g.x + nx * off, g.y + ny * off, fs, WHITE, 5);
}
// 视频风格的一支舰队：短尾迹 + 白边箭头 + 硬投影；label 为 true 时兵力标在旁边
function drawFleetP5(f, g, col, s, e = 0, label = true) {
  if (e > 0) {   // 突出：一圈白，一圈她的颜色
    ctx.save(); ctx.globalAlpha *= e;
    ctx.lineWidth = 4; ctx.strokeStyle = WHITE; ctx.beginPath(); ctx.arc(g.x, g.y, s * 1.2 + 7, 0, Math.PI * 2); ctx.stroke();
    ctx.lineWidth = 3; ctx.strokeStyle = col; ctx.beginPath(); ctx.arc(g.x, g.y, s * 1.2 + 2, 0, Math.PI * 2); ctx.stroke();
    ctx.restore();
  }
  const tl = Math.min(g.l * f.q, s * 2.6);
  ctx.strokeStyle = rgba(col, .5); ctx.lineWidth = Math.max(2, s * .32); ctx.lineCap = 'round';
  ctx.beginPath(); ctx.moveTo(g.x - g.ux * s * .3, g.y - g.uy * s * .3); ctx.lineTo(g.x - g.ux * tl, g.y - g.uy * tl); ctx.stroke();
  const arrow = () => { ctx.beginPath(); ctx.moveTo(s, 0); ctx.lineTo(-s * .75, s * .62); ctx.lineTo(-s * .35, 0); ctx.lineTo(-s * .75, -s * .62); ctx.closePath(); };
  const ow = clamp(s * .22, 2.5, 5), sh = clamp(s * .25, 2.5, 6);
  ctx.save(); ctx.translate(g.x + sh, g.y + sh); ctx.rotate(Math.atan2(g.uy, g.ux));
  arrow(); ctx.lineJoin = 'round'; ctx.lineWidth = ow * 2; ctx.strokeStyle = SHADOW; ctx.stroke(); ctx.fillStyle = SHADOW; ctx.fill();
  ctx.restore();
  ctx.save(); ctx.translate(g.x, g.y); ctx.rotate(Math.atan2(g.uy, g.ux));
  arrow(); ctx.lineJoin = 'round'; ctx.lineWidth = ow * 2; ctx.strokeStyle = WHITE; ctx.stroke(); ctx.fillStyle = col; ctx.fill();
  ctx.restore();
  if (!label || (!e && (f.ships < 6 || !showFleetLab))) return;   // 小股舰队不标数字；flab:0 时都不标；突出的总标
  fleetLabelP5(f.ships, g, s + ow, e);
}

// 视频风格的星球：硬投影 → 白边 → 选手色环和深色芯 → 数字
function drawPlanetP5(pl, P, col, r) {
  const own = !!pl.owner;
  const ow = clamp(r * .13, 4, 8), sh = clamp(r * .16, 5, 11);
  if (pl.ring) {
    const e = pl.ring.e, rc = seatColor(pl.ring.owner), rr = r * (1 + (pl.ring.cap ? 1 : .55) * easeOut(e)) + ow;
    ctx.lineWidth = (pl.ring.cap ? 7 : 4) * (1 - e) + 1.5;
    ctx.strokeStyle = rgba('#fbfaf7', (1 - e) * (pl.ring.cap ? .95 : .55)); ctx.beginPath(); ctx.arc(P.x, P.y, rr + 5, 0, Math.PI * 2); ctx.stroke();
    ctx.strokeStyle = rgba(rc, (1 - e) * (pl.ring.cap ? .95 : .55)); ctx.beginPath(); ctx.arc(P.x, P.y, rr, 0, Math.PI * 2); ctx.stroke();
  }
  const disc = (x, y, rad, fill) => { ctx.beginPath(); ctx.arc(x, y, rad, 0, Math.PI * 2); ctx.fillStyle = fill; ctx.fill(); };
  disc(P.x + sh, P.y + sh, r + ow, SHADOW);
  disc(P.x, P.y, r + ow, own ? WHITE : '#cfcdd3');
  disc(P.x, P.y, r, own ? col : P5NEUTRAL);
  disc(P.x, P.y, r * .7, own ? mix(col, INK, .72) : '#2a2832');
  if (pl.pop > 0 && pl.ring && pl.ring.cap) disc(P.x, P.y, r, `rgba(255,255,255,${.35 * pl.pop})`);
  const fs = Math.round(clamp(r * .78, 22, 64) * (1 + .15 * pl.pop));
  ctx.font = tfont(fs); ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
  if (showShips) outlinedText(pl.ships, P.x, P.y + fs * .05, fs, own ? WHITE : '#e4e2e8', Math.max(5, fs * .2));
  if (showGrowth) {
    ctx.font = tfont(19); ctx.fillStyle = own ? mix(col, WHITE, .35) : 'rgba(251,250,247,.5)';
    ctx.fillText('+' + P.g, P.x, P.y + r + ow + 17);
  }
}

function drawPlanets(F) {
  F.planets.forEach((pl, k) => {
    if (P5) {
      const P = R.px[k], m = marks.find(x => x[0] === k);
      if (m && m[1] > 0) {   // 讲到的星球：外面一圈白虚线，慢慢转
        ctx.save(); ctx.globalAlpha = m[1]; ctx.lineWidth = 5; ctx.strokeStyle = WHITE; ctx.setLineDash([14, 10]); ctx.lineDashOffset = -pos * 6;
        ctx.beginPath(); ctx.arc(P.x, P.y, P.r * 1.35 + 16, 0, Math.PI * 2); ctx.stroke(); ctx.restore();
      }
      drawPlanetP5(pl, P, seatColor(pl.owner), P.r * (1 + .2 * pl.pop)); return;
    }
    const P = R.px[k], col = seatColor(pl.owner), r = P.r * (1 + .2 * pl.pop);
    // 特效圈
    if (pl.ring) {
      const e = pl.ring.e, rc = seatColor(pl.ring.owner);
      ctx.strokeStyle = rgba(rc, (1 - e) * (pl.ring.cap ? .9 : .5));
      ctx.lineWidth = (pl.ring.cap ? 5 : 3) * (1 - e) + 1;
      ctx.beginPath(); ctx.arc(P.x, P.y, P.r * (1 + (pl.ring.cap ? .9 : .5) * easeOut(e)), 0, Math.PI * 2); ctx.stroke();
    }
    if (pl.owner) {
      const hg = ctx.createRadialGradient(P.x, P.y, r * .8, P.x, P.y, r * 2.1);
      hg.addColorStop(0, rgba(col, .22)); hg.addColorStop(1, rgba(col, 0));
      ctx.fillStyle = hg; ctx.beginPath(); ctx.arc(P.x, P.y, r * 2.1, 0, Math.PI * 2); ctx.fill();
    }
    ctx.beginPath(); ctx.arc(P.x, P.y, r, 0, Math.PI * 2);
    ctx.fillStyle = pl.owner ? mix(col, BG, .7) : '#151a24'; ctx.fill();
    if (pl.pop > 0 && pl.ring && pl.ring.cap) { ctx.fillStyle = `rgba(255,255,255,${.3 * pl.pop})`; ctx.fill(); }
    ctx.lineWidth = pl.owner ? 3.5 : 2; ctx.strokeStyle = pl.owner ? col : '#4a5163'; ctx.stroke();
    // 驻军
    const fs = Math.round(clamp(P.r * .62, 19, 46) * (1 + .2 * pl.pop));
    ctx.font = font(fs, 700); ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    ctx.fillStyle = pl.owner ? '#ffffff' : '#b9bfcc';
    if (showShips) ctx.fillText(pl.ships, P.x, P.y + fs * .04);
    if (showGrowth) {
      ctx.font = font(15, 600); ctx.fillStyle = pl.owner ? rgba(col, .8) : 'rgba(150,158,176,.6)';
      ctx.fillText('+' + P.g, P.x, P.y + P.r + 15);
    }
  });
}

// 视频风格的信息栏：斜切色块标签（P5 式），选手标签用选手色，回合数是白底墨字
const LEAN = Math.tan(12 * Math.PI / 180);
function skewBox(x, y, w, h, fill, shadow) {
  const o = h * LEAN;
  const path = (dx, dy) => { ctx.beginPath(); ctx.moveTo(x + o + dx, y + dy); ctx.lineTo(x + w + o + dx, y + dy); ctx.lineTo(x + w + dx, y + h + dy); ctx.lineTo(x + dx, y + h + dy); ctx.closePath(); };
  if (shadow) { path(8, 7); ctx.fillStyle = SHADOW; ctx.fill(); }
  path(0, 0); ctx.fillStyle = fill; ctx.fill();
}
function onColor(c) { const [r, g, b] = hex(c); return (r * .299 + g * .587 + b * .114) > 165 ? INK : WHITE; }
function drawHudP5(F) {
  const two = R.seats === 2, title = opts.title || R.d.map || '';
  ctx.textBaseline = 'middle';
  // 回合数
  const tw = two ? 300 : 260, tx = two ? W / 2 - tw / 2 : 70, ty = two ? 34 : 40;
  skewBox(tx, ty, tw, 64, WHITE, true);
  ctx.textAlign = 'center'; ctx.font = tfont(42); ctx.fillStyle = INK;
  ctx.fillText(`第 ${F.turn} 回合`, tx + tw / 2 + 6, ty + 34);
  if (title) { ctx.font = tfont(24); ctx.fillStyle = 'rgba(251,250,247,.55)'; ctx.textAlign = two ? 'center' : 'left'; ctx.fillText(title, two ? W / 2 : tx + 14, ty + 96); }
  // 产量条：斜切的分段，两人时左右拔河
  const total = F.prod.reduce((a, b) => a + b, 0) || 1;
  const order = two ? [1, 0, 2] : [...Array(R.seats).keys()].map(s => s + 1).concat([0]);
  const bw = two ? 760 : 300, bh = 16, bx = two ? W / 2 - bw / 2 : 70, by = two ? 142 : 158;
  let x = bx;
  for (const o of order) {
    const w = bw * F.prod[o] / total;
    if (w > .5) skewBox(x, by, w - 3, bh, o ? seatColor(o) : '#3a3744', false);
    x += w;
  }
  // 选手
  const ranks = R.d.result && R.d.result.ranks;
  for (let s = 0; s < R.seats; s++) {
    const out = F.p >= R.outAt[s], col = R.colors[s];
    const tag = F.end && ranks ? (ranks[s] === 1 ? '胜' : two ? '' : `第${ranks[s]}`) : out ? '出局' : '';
    ctx.font = tfont(two ? 44 : 38);
    const nw = ctx.measureText(R.names[s]).width + 56;
    let ax, ay;
    if (two) { ax = s === 0 ? 70 : W - 70 - nw - 20; ay = 34; }
    else { ax = 70; ay = 250 + s * 120; }
    ctx.globalAlpha = out ? .4 : 1;
    skewBox(ax, ay, nw, two ? 64 : 56, col, true);
    ctx.textAlign = 'center'; ctx.fillStyle = onColor(col);
    ctx.fillText(R.names[s], ax + nw / 2 + 6, ay + (two ? 34 : 30));
    if (tag) {
      ctx.font = tfont(30); const gw = ctx.measureText(tag).width + 30;
      const gx = two && s === 1 ? ax - gw - 10 : ax + nw + 14;
      skewBox(gx, ay + 8, gw, 46, WHITE, false); ctx.fillStyle = INK; ctx.fillText(tag, gx + gw / 2 + 4, ay + 32);
    }
    ctx.font = tfont(26); ctx.fillStyle = 'rgba(251,250,247,.8)';
    ctx.textAlign = two && s === 1 ? 'right' : 'left';
    ctx.fillText(`产量 ${Math.round(F.prod[s + 1])}　兵力 ${F.ships[s + 1]}`, two && s === 1 ? ax + nw : ax + 8, ay + (two ? 96 : 84));
    ctx.globalAlpha = 1;
  }
}

function drawHud(F) {
  if (P5) return drawHudP5(F);
  const title = opts.title || R.d.map || '';
  const two = R.seats === 2;
  // 两人：标题和产量条在上方正中，选手在左右两角；三四人：全部排在左边一栏
  const tx = two ? W / 2 : 80, ty = two ? 58 : 76;
  const bw = two ? 820 : 300, bh = 10, bx = two ? W / 2 - bw / 2 : 80, by = two ? 82 : 98;
  ctx.textBaseline = 'alphabetic';
  ctx.textAlign = two ? 'center' : 'left';
  ctx.font = font(22, 600); ctx.fillStyle = '#8a93a6';
  ctx.fillText(two ? `${title}${title ? '　' : ''}第 ${F.turn} 回合` : `第 ${F.turn} 回合`, tx, ty);
  if (!two && title) { ctx.font = font(17, 500); ctx.fillStyle = '#5f6779'; ctx.fillText(title, tx, ty - 32); }
  // 产量条：两人时左右拔河，中立在中间；多人时按座位排，中立在最后
  const total = F.prod.reduce((a, b) => a + b, 0) || 1;
  const order = two ? [1, 0, 2] : [...Array(R.seats).keys()].map(s => s + 1).concat([0]);
  let x = bx;
  ctx.save(); ctx.beginPath(); ctx.roundRect(bx, by, bw, bh, 5); ctx.clip();
  for (const o of order) { const w = bw * F.prod[o] / total; ctx.fillStyle = o ? seatColor(o) : '#2a3140'; ctx.fillRect(x, by, w + .5, bh); x += w; }
  ctx.restore();
  // 选手
  const ranks = R.d.result && R.d.result.ranks;
  for (let s = 0; s < R.seats; s++) {
    let ax, ay, align;
    if (two) { ax = s === 0 ? 80 : W - 80; ay = 62; align = s === 0 ? 'left' : 'right'; }
    else { ax = 80; ay = 200 + s * 104; align = 'left'; }
    const out = F.p >= R.outAt[s];
    ctx.globalAlpha = out ? .38 : 1;
    ctx.textAlign = align;
    ctx.font = font(two ? 34 : 30, 700); ctx.fillStyle = R.colors[s];
    let name = R.names[s];
    const tag = F.end && ranks ? (ranks[s] === 1 ? '胜' : two ? '' : `第 ${ranks[s]}`) : out ? '出局' : '';
    if (tag) name = align === 'right' ? tag + ' · ' + name : name + ' · ' + tag;
    ctx.fillText(name, ax, ay);
    ctx.font = font(19, 500); ctx.fillStyle = '#9aa3b5';
    ctx.fillText(`产量 ${Math.round(F.prod[s + 1])}　兵力 ${F.ships[s + 1]}`, ax, ay + 34);
    ctx.globalAlpha = 1;
  }
}

function draw() {
  ctx.setTransform(sc, 0, 0, sc, 0, 0);
  drawBackground();
  if (!R) return;
  const F = frame(pos);
  if (view) {   // 镜头：棋盘上的点 (cx, cy) 放大 z 倍后落在屏幕的 (x, y)
    const z = view.z || 1;
    ctx.translate(view.x ?? W / 2, view.y ?? H / 2); ctx.scale(z, z); ctx.translate(-(view.cx ?? W / 2), -(view.cy ?? H / 2));
  }
  drawFleets(F);
  drawPlanets(F);
  ctx.setTransform(sc, 0, 0, sc, 0, 0);
  if (showHud) drawHud(F);
  return F;
}


const R = prepare(data);
Object.assign(api, {
  R, frame, seatColor,
  // o.hl：舰队 → 0..1，讲到的舰队突出（f 有 owner、a、b、speed、ships）；o.dim：其余舰队压暗多少（0..1）；
  // o.marks：[[星球, 0..1], ...]，讲到的星球外面加一圈白
  draw(p, o = {}) { pos = p; if (o.tps) tps = o.tps; view = o.view || null; hl = o.hl || null; dim = o.dim || 0; marks = o.marks || [];
    sc = o.scale || cv.width / W; return draw(); },
});
return api;
}

// 变速：keys 是 [[秒, 位置], ...]（或 '秒_位置~秒_位置' 字符串），关键帧之间单调三次插值（速度连续、不回退）。
// 返回 t => {p: 位置, v: 每秒几回合}。
function starCurve(keys) {
  const K = (Array.isArray(keys) ? keys : String(keys || '').split('~').filter(Boolean).map(s => s.split('_').map(Number)))
    .filter(k => k.length === 2 && k.every(isFinite));
  const n = K.length;
  if (n < 2) return null;
  const x = K.map(k => k[0]), y = K.map(k => k[1]);
  const d = [], m = new Array(n);
  for (let k = 0; k < n - 1; k++) d.push((y[k + 1] - y[k]) / (x[k + 1] - x[k]));
  m[0] = d[0]; m[n - 1] = d[n - 2];
  // 内部节点的斜率取两边斜率的加权调和平均（Fritsch–Carlson），保证单调、不回退；有一边是 0 就停住
  for (let k = 1; k < n - 1; k++)
    m[k] = d[k - 1] * d[k] <= 0 ? 0 : 3 * (d[k - 1] + d[k]) / ((2 * d[k] + d[k - 1]) / d[k - 1] + (d[k] + 2 * d[k - 1]) / d[k]);
  return t => {
    if (t <= x[0]) return { p: y[0], v: m[0] };
    if (t >= x[n - 1]) return { p: y[n - 1], v: m[n - 1] };
    let k = 0; while (t > x[k + 1]) k++;
    if (y[k] === y[k + 1]) return { p: y[k], v: 0 };   // 停住的一段精确地停住
    const h = x[k + 1] - x[k], s = (t - x[k]) / h, s2 = s * s, s3 = s2 * s;
    const p = (2 * s3 - 3 * s2 + 1) * y[k] + (s3 - 2 * s2 + s) * h * m[k] + (-2 * s3 + 3 * s2) * y[k + 1] + (s3 - s2) * h * m[k + 1];
    const v = (6 * s2 - 6 * s) / h * y[k] + (3 * s2 - 4 * s + 1) * m[k] + (-6 * s2 + 6 * s) / h * y[k + 1] + (3 * s2 - 2 * s) * m[k + 1];
    return { p, v };
  };
}
window.createStarMap = createStarMap;
window.starCurve = starCurve;
})();
