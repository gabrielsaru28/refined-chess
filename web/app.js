/*
 * Refined Chess in the browser.
 *
 * The rules (legal moves, SAN, game status) come from a WebAssembly instance of
 * the engine on this thread; the search runs in a second instance in a Web Worker.
 */
'use strict';

/* ======================================================================== */
/*  Constants shared with the C engine                                      */
/* ======================================================================== */

const WHITE = 0, BLACK = 1;
const PAWN = 0, KNIGHT = 1, BISHOP = 2, ROOK = 3, QUEEN = 4, KING = 5, NO_PIECE = 12;
const FLAG_EP = 1 << 15, FLAG_CASTLE = 1 << 16;
const STATUS_ONGOING = 0, STATUS_CHECKMATE = 1, STATUS_STALEMATE = 2,
      STATUS_DRAW_REPETITION = 3, STATUS_DRAW_FIFTY = 4, STATUS_DRAW_MATERIAL = 5;
const MATE_SCORE = 32000, MATE_BOUND = MATE_SCORE - 512;

const HINT_MS = 1500;
const ANIM_MS = 170;
const PV_MAX_MOVES = 14;
const STORAGE_KEY = 'refined-chess-v1';

const mFrom = m => m & 63;
const mTo = m => (m >> 6) & 63;
const mPromo = m => (m >> 12) & 7;
const fileOf = s => s & 7;
const rankOf = s => s >> 3;
const pColor = p => (p / 6) | 0;
const pType = p => p % 6;
const makePiece = (c, t) => c * 6 + t;

/* ======================================================================== */
/*  Piece artwork (SVG, 100 x 100)                                          */
/* ======================================================================== */

/* f: filled body path, c: filled circle "x y r", d: detail line, e: detail dot "x y r" */
const BASE = ['f:M24 80h52a4 4 0 0 1 4 4v4H20v-4a4 4 0 0 1 4-4Z', 'f:M30 72h40l4 8H26Z'];
const PIECE_SHAPES = [
    /* pawn */
    ['f:M42 47h16q1 14 11 25H31q10-11 11-25Z', 'f:M38 42h24l-3 5H41Z', 'c:50 30 12', ...BASE],
    /* knight */
    ['f:M36 72C36 60 44 54 45 44C40 47 33 50 28 47C23 44 23 38 28 33C34 27 40 22 43 14L48 21L53 15C67 22 76 38 71 72Z',
     'e:40 31 2.8', 'd:M30 42.5l3 -1', ...BASE],
    /* bishop */
    ['f:M43 58h14q2 8 10 14H33q8-6 10-14Z', 'f:M39 52h22l-3 6H42Z',
     'f:M50 16C63 26 66 40 58 52H42C34 40 37 26 50 16Z', 'c:50 12 4.5', 'd:M55 28L47 40', ...BASE],
    /* rook */
    ['f:M35 40h30l3 32H32Z', 'f:M28 18h9v7h6v-7h14v7h6v-7h9v16l-6 6H34l-6-6Z', 'd:M36 40h28', ...BASE],
    /* queen */
    ['f:M32 66h36l2 6H30Z', 'f:M22 31L34 56L37 25L46 51L50 20L54 51L63 25L66 56L78 31L68 66H32Z',
     'c:22 31 4.5', 'c:37 25 4.5', 'c:50 20 4.5', 'c:63 25 4.5', 'c:78 31 4.5', ...BASE],
    /* king */
    ['f:M47 6h6v6h6v6h-6v14h-6v-14h-6v-6h6Z',
     'f:M50 32C40 20 18 26 24 46C27 55 33 60 34 66H66C67 60 73 55 76 46C82 26 60 20 50 32Z',
     'f:M34 66h32l2 6H32Z', 'd:M50 36V60', ...BASE],
];

function pieceSvg(piece) {
    const white = pColor(piece) === WHITE;
    const stroke = white ? '#1d1d1d' : '#0b0b0b';
    const detail = white ? '#1d1d1d' : '#d9d9d9';
    const [g0, g1] = white ? ['#ffffff', '#d9d3c7'] : ['#5a5a5a', '#1a1a1a'];
    /* shapes are listed top to bottom: fill them in reverse so the base is behind, details last */
    const shapes = PIECE_SHAPES[pType(piece)];
    const isFill = s => s[0] === 'f' || s[0] === 'c';
    const ordered = shapes.filter(isFill).reverse().concat(shapes.filter(s => !isFill(s)));
    const parts = ordered.map(s => {
        const kind = s[0], v = s.slice(2);
        if (kind === 'f') return `<path d="${v}" fill="url(#g)" stroke="${stroke}"/>`;
        if (kind === 'c') { const [x, y, r] = v.split(' '); return `<circle cx="${x}" cy="${y}" r="${r}" fill="url(#g)" stroke="${stroke}"/>`; }
        if (kind === 'd') return `<path d="${v}" fill="none" stroke="${detail}"/>`;
        const [x, y, r] = v.split(' ');
        return `<circle cx="${x}" cy="${y}" r="${r}" fill="${detail}" stroke="none"/>`;
    });
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">` +
        `<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="${g0}"/>` +
        `<stop offset="1" stop-color="${g1}"/></linearGradient></defs>` +
        `<g stroke-width="2.6" stroke-linejoin="round" stroke-linecap="round">${parts.join('')}</g></svg>`;
    return 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(svg);
}

/* single quotes: these go inside style="..." attributes (the encoded SVG contains no ') */
const PIECE_URL = [];
for (let p = 0; p < 12; p++) PIECE_URL[p] = `url('${pieceSvg(p)}')`;

/* ======================================================================== */
/*  State                                                                   */
/* ======================================================================== */

let R = null;          /* rules API (WebAssembly, main thread) */
let LEVELS = [];       /* { name, delay } */
let worker = null;

const S = {
    ready: false,
    humanColor: WHITE,
    prefColor: WHITE,
    level: 5,
    flipped: false,
    selected: -1,
    hint: 0,
    promo: null,           /* { from, to, moves } */
    overlayOpen: false,
    result: STATUS_ONGOING,
    legal: [],
    drag: null,
    anim: null,            /* [{ from, to }] to animate on the next render */
    job: null,             /* engine job: { id, mode, start, level, done, timer } */
    thinking: { valid: false, isHint: false, info: null, pv: '', evalWhite: 0, evalKnown: false,
                rootSide: WHITE, lastMoveBook: false },
};

const $ = id => document.getElementById(id);
const el = {
    board: $('board'), squares: $('squares'), pieces: $('pieces'), hintArrow: $('hintArrow'),
    promo: $('promo'), promoOpts: $('promoOpts'), overlay: $('overlay'), ovTitle: $('ovTitle'),
    ovSub: $('ovSub'), loading: $('loading'), loadingText: $('loadingText'),
    evalBar: $('evalBar'), evalFill: $('evalFill'), evalLabel: $('evalLabel'),
    statusDot: $('statusDot'), statusText: $('statusText'), evalBig: $('evalBig'), stats: $('stats'),
    pv: $('pv'), moveList: $('moveList'), playerTop: $('playerTop'), playerBottom: $('playerBottom'),
    btnNew: $('btnNew'), btnUndo: $('btnUndo'), btnFlip: $('btnFlip'), btnHint: $('btnHint'),
    btnWhite: $('btnWhite'), btnBlack: $('btnBlack'), lvlDown: $('lvlDown'), lvlUp: $('lvlUp'),
    lvlName: $('lvlName'),
};

/* ======================================================================== */
/*  Rules wrapper                                                           */
/* ======================================================================== */

function makeRules(M) {
    const c = (name, ret, args) => M.cwrap(name, ret, args);
    return {
        init: c('w_init_rules', null, []),
        newGame: c('w_new_game', null, []),
        legalCount: c('w_legal_count', 'number', []),
        legalAt: c('w_legal_at', 'number', ['number']),
        play: c('w_play', 'number', ['number']),
        undo: c('w_undo', null, []),
        ply: c('w_ply', 'number', []),
        side: c('w_side', 'number', []),
        piece: c('w_piece', 'number', ['number']),
        inCheck: c('w_in_check', 'number', []),
        moveAt: c('w_move_at', 'number', ['number']),
        sanAt: c('w_san_at', 'string', ['number']),
        status: c('w_status', 'number', []),
        moveUci: c('w_move_uci', 'string', ['number']),
        parseUci: c('w_parse_uci', 'number', ['string']),
        moveSan: c('w_move_san', 'string', ['number']),
        lineSan: c('w_line_san', 'string', ['string']),
        numLevels: c('w_num_levels', 'number', []),
        levelName: c('w_level_name', 'string', ['number']),
        levelDelay: c('w_level_delay', 'number', ['number']),
        defaultLevel: c('w_default_level', 'number', []),
    };
}

function refreshRules() {
    const n = R.legalCount();
    S.legal = [];
    for (let i = 0; i < n; i++) S.legal.push(R.legalAt(i));
    S.result = R.status();
}

function uciHistory() {
    const out = [];
    for (let i = 0, n = R.ply(); i < n; i++) out.push(R.moveUci(R.moveAt(i)));
    return out.join(' ');
}

function lastMove() {
    const n = R.ply();
    return n > 0 ? R.moveAt(n - 1) : 0;
}

/* ======================================================================== */
/*  Engine worker                                                           */
/* ======================================================================== */

let jobCounter = 0;

function spawnWorker() {
    worker = new Worker('engine-worker.js');
    worker.onmessage = onWorkerMessage;
    worker.onerror = e => {
        console.error('engine worker failed', e);
        S.job = null;
        render();
    };
}

function engineBusy() { return S.job !== null; }
function enginePlaying() { return S.job !== null && S.job.mode === 'play'; }

function cancelEngine() {
    const job = S.job;
    if (!job) return;
    S.job = null;
    if (job.done) {
        clearTimeout(job.timer);   /* the search is over, only the reply delay is pending */
    } else {
        worker.terminate();        /* a running search cannot be interrupted: restart the worker */
        spawnWorker();
    }
}

function startEngine(mode) {
    cancelEngine();
    const t = S.thinking;
    t.rootSide = R.side();
    t.isHint = mode === 'hint';
    if (mode === 'play') { t.valid = false; t.pv = ''; }
    const job = { id: ++jobCounter, mode, start: performance.now(), level: S.level, done: false, timer: 0 };
    S.job = job;
    worker.postMessage({
        type: 'think', id: job.id, moves: uciHistory(),
        level: mode === 'play' ? S.level : -1, hintMs: HINT_MS,
        seed: (Math.random() * 4294967296) >>> 0,
    });
}

function onWorkerMessage(e) {
    const d = e.data, job = S.job;
    if (!job || d.id !== job.id) return;   /* stale message from a cancelled job */

    if (d.type === 'info') {
        const t = S.thinking;
        t.info = d;
        t.valid = true;
        t.evalWhite = t.rootSide === WHITE ? d.score : -d.score;
        t.evalKnown = true;
        t.pv = R.lineSan(d.pv.split(' ').slice(0, PV_MAX_MOVES).join(' '));
        renderPanel();
        return;
    }

    if (d.type !== 'done') return;
    if (job.mode === 'hint') {
        S.job = null;
        S.hint = d.move ? R.parseUci(d.move) : 0;
        render();
        return;
    }
    /* weak levels answer instantly, which feels unnatural: wait a little */
    job.done = true;
    const wait = Math.max(0, LEVELS[job.level].delay - (performance.now() - job.start));
    job.timer = setTimeout(() => {
        if (S.job !== job) return;
        S.job = null;
        S.thinking.lastMoveBook = d.book;
        const m = d.move ? R.parseUci(d.move) : 0;
        if (m && S.result === STATUS_ONGOING && R.side() !== S.humanColor) playMove(m, true);
        else render();
    }, wait);
}

/* ======================================================================== */
/*  Game actions                                                            */
/* ======================================================================== */

function humanToMove() {
    return S.ready && S.result === STATUS_ONGOING && R.side() === S.humanColor && !S.promo && !enginePlaying();
}

function animationFor(m) {
    const from = mFrom(m), to = mTo(m);
    const a = [{ from, to }];
    if (m & FLAG_CASTLE) {
        const kingSide = fileOf(to) === 6;
        a.push(kingSide ? { from: to + 1, to: to - 1 } : { from: to - 2, to: to + 1 });
    }
    return a;
}

function playMove(m, animate) {
    const anim = animate ? animationFor(m) : null;
    if (!R.play(m)) return;
    refreshRules();
    S.anim = anim;
    S.selected = -1;
    S.hint = 0;
    if (S.result !== STATUS_ONGOING) S.overlayOpen = true;
    else if (R.side() !== S.humanColor) startEngine('play');
    save();
    render();
}

function movesBetween(from, to) {
    return S.legal.filter(m => mFrom(m) === from && mTo(m) === to);
}

function tryHumanMove(from, to, animate) {
    const candidates = movesBetween(from, to);
    if (candidates.length === 0) return false;
    if (engineBusy()) cancelEngine();   /* a hint search is running */
    if (candidates.length > 1) {        /* promotion: let the player choose */
        S.promo = { from, to, moves: candidates };
        S.selected = -1;
        render();
        return true;
    }
    playMove(candidates[0], animate);
    return true;
}

function choosePromotion(type) {
    const p = S.promo;
    S.promo = null;
    if (p && type >= 0) {
        const m = p.moves.find(x => mPromo(x) === type);
        if (m) { playMove(m, false); return; }
    }
    render();
}

function clearMoveState() {
    S.selected = -1;
    S.promo = null;
    S.hint = 0;
    S.anim = null;
    S.overlayOpen = false;
    const t = S.thinking;
    t.valid = false;
    t.evalKnown = false;
    t.lastMoveBook = false;
    t.pv = '';
}

function newGame() {
    if (!S.ready) return;
    cancelEngine();
    R.newGame();
    refreshRules();
    worker.postMessage({ type: 'newgame' });
    S.humanColor = S.prefColor;
    clearMoveState();
    S.flipped = S.humanColor === BLACK;
    if (R.side() !== S.humanColor) startEngine('play');
    save();
    render();
}

function canTakeBack() {
    const n = R.ply();
    if (n === 0) return false;
    if (S.humanColor === BLACK && n <= 1) return false;   /* only the engine's first move */
    return true;
}

function undo() {
    if (!S.ready || !canTakeBack()) return;
    cancelEngine();
    do { R.undo(); } while (R.ply() > 0 && R.side() !== S.humanColor);
    refreshRules();
    clearMoveState();
    if (S.result === STATUS_ONGOING && R.side() !== S.humanColor) startEngine('play');
    save();
    render();
}

function requestHint() {
    if (!humanToMove() || engineBusy()) return;
    S.hint = 0;
    startEngine('hint');
    render();
}

function flip() {
    S.flipped = !S.flipped;
    save();
    render();
}

function setPreferredColor(color) {
    if (!S.ready) return;
    S.prefColor = color;
    /* switch sides right away when no game is in progress */
    const n = R.ply();
    const untouched = n === 0 || (n === 1 && S.humanColor === BLACK);
    if (untouched || S.result !== STATUS_ONGOING) newGame();
    else { save(); render(); }
}

function changeLevel(delta) {
    const level = S.level + delta;
    if (level >= 0 && level < LEVELS.length) S.level = level;
    save();
    render();
}

function cancelInteraction() {
    S.selected = -1;
    S.promo = null;
    S.overlayOpen = false;
    render();
}

/* ======================================================================== */
/*  Saving                                                                  */
/* ======================================================================== */

function save() {
    try {
        localStorage.setItem(STORAGE_KEY, JSON.stringify({
            level: S.level, prefColor: S.prefColor, humanColor: S.humanColor,
            flipped: S.flipped, moves: uciHistory(),
        }));
    } catch (e) { /* storage unavailable: nothing to do */ }
}

function restore() {
    let data = null;
    try { data = JSON.parse(localStorage.getItem(STORAGE_KEY)); } catch (e) { data = null; }
    if (!data) return false;
    if (Number.isInteger(data.level) && data.level >= 0 && data.level < LEVELS.length) S.level = data.level;
    if (data.prefColor === WHITE || data.prefColor === BLACK) S.prefColor = data.prefColor;
    if (data.humanColor === WHITE || data.humanColor === BLACK) S.humanColor = data.humanColor;
    else S.humanColor = S.prefColor;
    S.flipped = !!data.flipped;
    if (typeof data.moves === 'string') {
        for (const u of data.moves.split(' ')) {
            if (!u) continue;
            const m = R.parseUci(u);
            if (!m || !R.play(m)) break;
        }
    }
    refreshRules();
    return true;
}

/* ======================================================================== */
/*  Board geometry                                                          */
/* ======================================================================== */

/* display row and column (0..7, top-left origin) of a square */
function displayPos(sq) {
    const f = fileOf(sq), r = rankOf(sq);
    return S.flipped ? { row: r, col: 7 - f } : { row: 7 - r, col: f };
}

function squareAt(row, col) {
    return S.flipped ? row * 8 + (7 - col) : (7 - row) * 8 + col;
}

function squareFromPoint(clientX, clientY) {
    const rect = el.board.getBoundingClientRect();
    const x = clientX - rect.left, y = clientY - rect.top;
    if (x < 0 || y < 0 || x >= rect.width || y >= rect.height) return -1;
    return squareAt(Math.floor(y / rect.height * 8), Math.floor(x / rect.width * 8));
}

/* ======================================================================== */
/*  Rendering                                                               */
/* ======================================================================== */

let piecesKey = '';
let moveListKey = '';

function render() {
    if (!R) return;
    renderBoard();
    renderPanel();
}

function checkedKingSquare() {
    if (!R.inCheck()) return -1;
    const king = makePiece(R.side(), KING);
    for (let s = 0; s < 64; s++) if (R.piece(s) === king) return s;
    return -1;
}

function renderBoard() {
    const last = lastMove();
    const checkSq = checkedKingSquare();
    const human = humanToMove();
    const targets = new Map();   /* destination square -> is capture */
    if (S.selected >= 0 && human) {
        for (const m of S.legal) {
            if (mFrom(m) !== S.selected) continue;
            const to = mTo(m);
            targets.set(to, R.piece(to) !== NO_PIECE || (m & FLAG_EP) !== 0);
        }
    }

    /* squares */
    let html = '';
    for (let row = 0; row < 8; row++) {
        for (let col = 0; col < 8; col++) {
            const sq = squareAt(row, col);
            const cls = ['sq', (rankOf(sq) + fileOf(sq)) & 1 ? 'l' : 'd'];
            if (last && (sq === mFrom(last) || sq === mTo(last))) cls.push('last');
            if (sq === S.selected) cls.push('sel');
            if (sq === checkSq) cls.push('check');
            if (targets.has(sq)) cls.push('target');
            const p = R.piece(sq);
            if (human && p !== NO_PIECE && pColor(p) === S.humanColor) cls.push('mine');
            let inner = '';
            if (col === 0) inner += `<span class="coord rank">${rankOf(sq) + 1}</span>`;
            if (row === 7) inner += `<span class="coord file">${'abcdefgh'[fileOf(sq)]}</span>`;
            if (targets.has(sq)) inner += targets.get(sq) ? '<span class="ring"></span>' : '<span class="dot"></span>';
            html += `<div class="${cls.join(' ')}">${inner}</div>`;
        }
    }
    el.squares.innerHTML = html;

    /* pieces: rebuilt only when the position changes, so running animations are not cut */
    let key = S.flipped ? 'f' : 'n';
    for (let s = 0; s < 64; s++) key += String.fromCharCode(65 + R.piece(s));
    if (key !== piecesKey || S.anim) {
        piecesKey = key;
        let ph = '';
        for (let s = 0; s < 64; s++) {
            const p = R.piece(s);
            if (p === NO_PIECE) continue;
            const { row, col } = displayPos(s);
            ph += `<div class="piece" data-sq="${s}" style="left:${col * 12.5}%;top:${row * 12.5}%;background-image:${PIECE_URL[p]}"></div>`;
        }
        el.pieces.innerHTML = ph;
        if (S.anim) {
            for (const a of S.anim) {
                const node = el.pieces.querySelector(`[data-sq="${a.to}"]`);
                if (!node) continue;
                const f = displayPos(a.from), t = displayPos(a.to);
                node.style.transition = 'none';
                node.style.transform = `translate(${(f.col - t.col) * 100}%, ${(f.row - t.row) * 100}%)`;
                void node.offsetWidth;   /* commit the start position */
                node.style.transition = `transform ${ANIM_MS}ms ease-out`;
                node.style.transform = '';
            }
            S.anim = null;
        }
    }

    /* hint arrow */
    if (S.hint && human) {
        const f = displayPos(mFrom(S.hint)), t = displayPos(mTo(S.hint));
        const x1 = f.col + .5, y1 = f.row + .5, x2 = t.col + .5, y2 = t.row + .5;
        const len = Math.hypot(x2 - x1, y2 - y1), k = (len - .32) / len;   /* leave room for the head */
        el.hintArrow.setAttribute('x1', x1);
        el.hintArrow.setAttribute('y1', y1);
        el.hintArrow.setAttribute('x2', x1 + (x2 - x1) * k);
        el.hintArrow.setAttribute('y2', y1 + (y2 - y1) * k);
        el.hintArrow.setAttribute('visibility', 'visible');
    } else {
        el.hintArrow.setAttribute('visibility', 'hidden');
    }

    /* promotion picker */
    if (S.promo) {
        const color = R.side();
        const { row, col } = displayPos(S.promo.to);
        const opts = el.promoOpts;
        opts.style.left = `${col * 12.5}%`;
        opts.style.top = row === 0 ? '0' : '';
        opts.style.bottom = row === 0 ? '' : '0';
        const order = row === 0 ? [QUEEN, KNIGHT, ROOK, BISHOP] : [BISHOP, ROOK, KNIGHT, QUEEN];
        opts.innerHTML = order.map(t =>
            `<button data-type="${t}" aria-label="${['', 'Knight', 'Bishop', 'Rook', 'Queen'][t]}" style="background-image:${PIECE_URL[makePiece(color, t)]}"></button>`
        ).join('');
        el.promo.hidden = false;
    } else {
        el.promo.hidden = true;
    }

    /* game over card */
    if (S.overlayOpen && S.result !== STATUS_ONGOING) {
        const r = resultText();
        el.ovTitle.textContent = r.title;
        el.ovTitle.style.color = r.color;
        el.ovSub.textContent = r.subtitle;
        el.overlay.hidden = false;
    } else {
        el.overlay.hidden = true;
    }
}

function resultText() {
    if (S.result === STATUS_CHECKMATE) {
        const loser = R.side();
        const won = loser !== S.humanColor;
        return {
            title: won ? 'Victory!' : 'Defeat',
            color: won ? 'var(--accent)' : 'var(--danger)',
            subtitle: loser === WHITE ? 'Black wins by checkmate' : 'White wins by checkmate',
        };
    }
    const sub = {
        [STATUS_STALEMATE]: 'Stalemate',
        [STATUS_DRAW_REPETITION]: 'Threefold repetition',
        [STATUS_DRAW_FIFTY]: 'Fifty-move rule',
        [STATUS_DRAW_MATERIAL]: 'Insufficient material',
    }[S.result] || 'Move limit reached';
    return { title: 'Draw', color: 'var(--amber)', subtitle: sub };
}

function formatEval(scoreWhite) {
    if (scoreWhite >= MATE_BOUND) return `M${Math.floor((MATE_SCORE - scoreWhite + 1) / 2)}`;
    if (scoreWhite <= -MATE_BOUND) return `-M${Math.floor((MATE_SCORE + scoreWhite + 1) / 2)}`;
    const v = scoreWhite / 100;
    return (v >= 0 ? '+' : '') + v.toFixed(2);
}

function formatCount(v) {
    if (v >= 1e9) return (v / 1e9).toFixed(2) + 'G';
    if (v >= 1e6) return (v / 1e6).toFixed(1) + 'M';
    if (v >= 1e3) return (v / 1e3).toFixed(1) + 'k';
    return String(Math.round(v));
}

function escapeHtml(s) {
    return s.replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
}

const START_COUNT = [8, 2, 2, 2, 1];
const PIECE_VALUE = [1, 3, 3, 5, 9];

function playerHtml(color) {
    const counts = [[0, 0, 0, 0, 0, 0], [0, 0, 0, 0, 0, 0]];
    for (let s = 0; s < 64; s++) {
        const p = R.piece(s);
        if (p !== NO_PIECE) counts[pColor(p)][pType(p)]++;
    }
    const opp = 1 - color;
    let material = [0, 0];
    for (let c = 0; c < 2; c++) for (let t = 0; t < 5; t++) material[c] += counts[c][t] * PIECE_VALUE[t];

    /* the opponent's pieces this side has captured, most valuable first */
    let caps = '', firstGroup = true;
    for (const t of [QUEEN, ROOK, BISHOP, KNIGHT, PAWN]) {
        const n = Math.max(0, START_COUNT[t] - counts[opp][t]);
        for (let i = 0; i < n; i++) {
            const gap = i === 0 && !firstGroup ? ' gap' : '';
            caps += `<span class="cap${gap}" style="background-image:${PIECE_URL[makePiece(opp, t)]}"></span>`;
        }
        if (n) firstGroup = false;
    }
    const adv = material[color] - material[opp];
    if (adv > 0) caps += `<span class="adv">+${adv}</span>`;

    const isHuman = color === S.humanColor;
    const name = isHuman ? 'You' : 'Refined';
    const sub = isHuman ? (color === WHITE ? 'White' : 'Black')
                        : `${color === WHITE ? 'White' : 'Black'} · ${LEVELS[S.level].name}`;
    const avatar = `<span class="avatar ${color === WHITE ? 'w' : 'b'}" style="background-image:${PIECE_URL[makePiece(color, KING)]}"></span>`;
    return `${avatar}<div><div class="name">${name}</div><div class="sub">${sub}</div></div><div class="material">${caps}</div>`;
}

function renderPanel() {
    if (!R) return;
    const busy = engineBusy(), mode = S.job ? S.job.mode : '';
    const t = S.thinking;

    /* players */
    const bottomColor = S.flipped ? BLACK : WHITE;
    el.playerBottom.innerHTML = playerHtml(bottomColor);
    el.playerTop.innerHTML = playerHtml(1 - bottomColor);
    const ongoing = S.result === STATUS_ONGOING;
    el.playerBottom.classList.toggle('to-move', ongoing && R.side() === bottomColor);
    el.playerTop.classList.toggle('to-move', ongoing && R.side() !== bottomColor);

    /* status */
    let status, dot = 'var(--accent)', pulse = false;
    if (!S.ready) {
        status = 'Loading engine…';
        dot = 'var(--amber)';
        pulse = true;
    } else if (S.result !== STATUS_ONGOING) {
        dot = 'var(--danger)';
        if (S.result === STATUS_CHECKMATE)
            status = R.side() === S.humanColor ? 'Checkmate — the engine wins' : 'Checkmate — you win!';
        else status = 'Game drawn';
    } else if (S.promo) {
        status = 'Choose a piece to promote to';
        dot = 'var(--amber)';
    } else if (busy && mode === 'play') {
        status = 'Engine is thinking…';
        dot = 'var(--amber)';
        pulse = true;
    } else if (busy && mode === 'hint') {
        status = 'Looking for a good move…';
        dot = 'var(--amber)';
        pulse = true;
    } else if (R.side() === S.humanColor) {
        if (R.inCheck()) {
            status = 'Your move — you are in check!';
            dot = 'var(--danger)';
        } else if (S.hint) {
            status = `Hint: ${R.moveSan(S.hint)}`;
        } else {
            status = 'Your move';
        }
    } else {
        status = 'Waiting…';
    }
    el.statusText.textContent = status;
    el.statusDot.style.background = dot;
    el.statusDot.classList.toggle('pulse', pulse);

    el.evalBig.textContent = t.evalKnown ? formatEval(t.evalWhite) : '—';
    let stats;
    if (t.valid && t.info) {
        const it = t.info;
        const nps = it.time ? it.nodes * 1000 / it.time : 0;
        stats = `${t.isHint ? 'hint · ' : ''}depth ${it.depth}/${it.seldepth} · ${formatCount(it.nodes)} nodes · ${formatCount(nps)}/s`;
    } else if (t.lastMoveBook && !busy) {
        stats = 'engine played an opening book move';
    } else if (busy && mode === 'play') {
        stats = S.ready && R.ply() < 30 && S.level >= 2 ? 'consulting opening book…' : 'searching…';
    } else {
        stats = "evaluation (White's view)";
    }
    el.stats.textContent = stats;
    el.pv.textContent = t.pv;

    /* evaluation bar */
    let frac = 0.5;
    if (t.evalKnown) {
        const e = t.evalWhite;
        if (e >= MATE_BOUND) frac = 1;
        else if (e <= -MATE_BOUND) frac = 0;
        else frac = 1 / (1 + Math.exp(-e / 250));
        frac = Math.min(0.97, Math.max(0.03, frac));
        if (e >= MATE_BOUND) frac = 1;
        if (e <= -MATE_BOUND) frac = 0;
    }
    el.evalFill.style.height = `${frac * 100}%`;
    el.evalBar.classList.toggle('flipped', S.flipped);
    el.evalLabel.textContent = t.evalKnown ? formatEval(t.evalWhite).replace(/^\+/, '') : '';
    /* the label sits at the end of the side that is ahead */
    const whiteAhead = !t.evalKnown || t.evalWhite >= 0;
    el.evalLabel.classList.toggle('top', whiteAhead === S.flipped);
    el.evalLabel.style.color = whiteAhead ? '#333' : '#ddd';

    /* move list */
    const n = R.ply();
    const listKey = `${n}:${n ? R.moveAt(n - 1) : 0}`;
    if (listKey !== moveListKey) {
        moveListKey = listKey;
        if (n === 0) {
            el.moveList.innerHTML = '<div class="empty">No moves yet</div>';
        } else {
            let html = '';
            for (let i = 0; i < n; i += 2) {
                const cur = k => (k === n - 1 ? ' cur' : '');
                const black = i + 1 < n ? `<span class="mv${cur(i + 1)}">${escapeHtml(R.sanAt(i + 1))}</span>` : '<span></span>';
                html += `<div class="row"><span class="num">${i / 2 + 1}.</span>` +
                        `<span class="mv${cur(i)}">${escapeHtml(R.sanAt(i))}</span>${black}</div>`;
            }
            el.moveList.innerHTML = html;
            el.moveList.scrollTop = el.moveList.scrollHeight;
        }
    }

    /* controls */
    el.btnNew.disabled = !S.ready;
    el.btnUndo.disabled = !S.ready || !canTakeBack();
    el.btnFlip.disabled = !S.ready;
    el.btnHint.disabled = !humanToMove() || busy;
    el.btnWhite.classList.toggle('active', S.prefColor === WHITE);
    el.btnBlack.classList.toggle('active', S.prefColor === BLACK);
    el.btnWhite.disabled = el.btnBlack.disabled = !S.ready;
    el.lvlName.textContent = LEVELS.length ? LEVELS[S.level].name : '';
    el.lvlDown.disabled = !S.ready || S.level <= 0;
    el.lvlUp.disabled = !S.ready || S.level >= LEVELS.length - 1;
}

/* ======================================================================== */
/*  Input                                                                   */
/* ======================================================================== */

function pieceNode(sq) {
    return el.pieces.querySelector(`[data-sq="${sq}"]`);
}

el.board.addEventListener('pointerdown', e => {
    if (e.button !== 0 || e.target.closest('.promo, .overlay, .loading')) return;
    if (!humanToMove()) return;
    const sq = squareFromPoint(e.clientX, e.clientY);
    if (sq < 0) return;
    e.preventDefault();

    if (S.selected >= 0 && sq !== S.selected && movesBetween(S.selected, sq).length) {
        tryHumanMove(S.selected, sq, true);
        return;
    }
    const p = R.piece(sq);
    if (p !== NO_PIECE && pColor(p) === S.humanColor) {
        const wasSelected = S.selected === sq;
        S.selected = sq;
        S.drag = { from: sq, x0: e.clientX, y0: e.clientY, moved: false, wasSelected, pointerId: e.pointerId };
        el.board.setPointerCapture(e.pointerId);
        renderBoard();
        return;
    }
    S.selected = -1;
    renderBoard();
});

el.board.addEventListener('pointermove', e => {
    const d = S.drag;
    if (!d || e.pointerId !== d.pointerId) return;
    if (!d.moved && Math.hypot(e.clientX - d.x0, e.clientY - d.y0) < 4) return;
    const node = pieceNode(d.from);
    if (!node) return;
    d.moved = true;
    const rect = el.board.getBoundingClientRect();
    const size = rect.width / 8;
    const { row, col } = displayPos(d.from);
    const dx = e.clientX - rect.left - (col + .5) * size;
    const dy = e.clientY - rect.top - (row + .5) * size;
    node.classList.add('dragging');
    node.style.transition = 'none';
    node.style.transform = `translate(${dx}px, ${dy}px) scale(1.08)`;
});

function endDrag(e, cancelled) {
    const d = S.drag;
    if (!d || e.pointerId !== d.pointerId) return;
    S.drag = null;
    if (el.board.hasPointerCapture(e.pointerId)) el.board.releasePointerCapture(e.pointerId);
    if (d.moved) {
        piecesKey = '';   /* redraw the pieces so the dragged one leaves the pointer */
        const target = cancelled ? -1 : squareFromPoint(e.clientX, e.clientY);
        if (target >= 0 && target !== d.from && tryHumanMove(d.from, target, false)) return;
    } else if (d.wasSelected) {
        S.selected = -1;  /* a second click on the selected piece deselects it */
    }
    render();
}

el.board.addEventListener('pointerup', e => endDrag(e, false));
el.board.addEventListener('pointercancel', e => endDrag(e, true));

el.promo.addEventListener('pointerdown', e => {
    e.stopPropagation();
    const b = e.target.closest('button[data-type]');
    choosePromotion(b ? Number(b.dataset.type) : -1);
});

$('ovNew').addEventListener('click', newGame);
$('ovClose').addEventListener('click', () => { S.overlayOpen = false; render(); });
el.btnNew.addEventListener('click', newGame);
el.btnUndo.addEventListener('click', undo);
el.btnFlip.addEventListener('click', flip);
el.btnHint.addEventListener('click', requestHint);
el.btnWhite.addEventListener('click', () => setPreferredColor(WHITE));
el.btnBlack.addEventListener('click', () => setPreferredColor(BLACK));
el.lvlDown.addEventListener('click', () => changeLevel(-1));
el.lvlUp.addEventListener('click', () => changeLevel(1));

document.addEventListener('keydown', e => {
    if (!S.ready || e.altKey || e.metaKey) return;
    const k = e.key.toLowerCase();
    if ((e.ctrlKey && k === 'n') || e.key === 'F2') { e.preventDefault(); newGame(); }
    else if ((e.ctrlKey && k === 'z') || e.key === 'Backspace') { e.preventDefault(); undo(); }
    else if (e.ctrlKey) return;
    else if (k === 'f') flip();
    else if (k === 'h') requestHint();
    else if (e.key === 'Escape') cancelInteraction();
});

/* ======================================================================== */
/*  Start-up                                                                */
/* ======================================================================== */

function setSourceLink() {
    /* on GitHub Pages (user.github.io/repo/) link back to the repository */
    const host = location.hostname.match(/^([^.]+)\.github\.io$/i);
    const repo = location.pathname.split('/').filter(Boolean)[0];
    if (host && repo) {
        const a = $('sourceLink');
        a.href = `https://github.com/${host[1]}/${repo}`;
        a.hidden = false;
    }
}

function setFavicon() {
    $('favicon').href = pieceSvg(makePiece(WHITE, KNIGHT));
}

async function start() {
    setFavicon();
    setSourceLink();
    render();
    if (typeof createRefined !== 'function') {
        el.loadingText.textContent = 'Could not load the engine (refined.js is missing).';
        return;
    }
    let M;
    try {
        M = await createRefined();
    } catch (err) {
        console.error(err);
        el.loadingText.textContent = 'Could not start the engine. Try a recent browser.';
        return;
    }
    R = makeRules(M);
    R.init();
    LEVELS = [];
    for (let i = 0, n = R.numLevels(); i < n; i++) LEVELS.push({ name: R.levelName(i), delay: R.levelDelay(i) });
    S.level = R.defaultLevel();
    spawnWorker();

    const restored = restore();
    if (!restored) {
        S.humanColor = S.prefColor;
        refreshRules();
    }
    S.ready = true;
    el.loading.hidden = true;
    if (S.result === STATUS_ONGOING && R.side() !== S.humanColor) startEngine('play');
    render();
}

start();
