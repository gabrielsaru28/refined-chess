# Refined Chess

A complete chess program written in C: a strong alpha-beta engine and a polished native Windows interface.
It has no external dependencies. Everything, including the anti-aliased renderer, is written from scratch.

## Play in the browser

The engine also runs in the browser, compiled to WebAssembly. The search runs in a Web Worker on your own
machine; there is no server. The web version lives in `web/` (with the C bindings in `src/web/api.c`) and is
deployed to GitHub Pages by `.github/workflows/pages.yml` on every push to `main`.

To build it yourself, install [Emscripten](https://emscripten.org) and run:

```
sh build-web.sh
python -m http.server -d web 8000     # then open http://localhost:8000
```

## Build

Requires Visual Studio 2019/2022 (or Build Tools) with **Desktop development with C++**.

```
build.bat
```

This produces:

| File               | What it is                                                     |
|--------------------|----------------------------------------------------------------|
| `RefinedChess.exe` | The game                                                       |
| `refined-cli.exe`  | Test suite, benchmark, self-play, and a UCI engine for other chess GUIs |

## Playing

- **Move**: click a piece, then click a target square, or drag and drop. Legal moves are shown as dots and rings.
- **Promotion**: a picker appears with Queen, Knight, Rook and Bishop.
- **Buttons**: New Game · Undo · Flip · Hint · play as White/Black · strength level (− / +).
- **Keyboard**: `Ctrl+N`/`F2` new game · `Ctrl+Z`/`Backspace` undo · `F` flip · `H` hint · `Esc` cancel.
- The panel shows the evaluation bar, search depth, nodes, speed, the principal variation, the move list (SAN),
  material balance, and check / checkmate / draw detection (stalemate, threefold repetition, fifty-move rule,
  insufficient material).

### Strength levels

| Level | Name         | Search                         |
|-------|--------------|--------------------------------|
| 1     | Beginner     | depth 1, heavy evaluation noise |
| 2     | Casual       | depth 2, evaluation noise       |
| 3     | Intermediate | depth 4, light noise, book      |
| 4     | Advanced     | depth 6 / 1 s                   |
| 5     | Expert       | 2 s per move                    |
| 6     | **Master** (default) | 4 s per move            |
| 7     | Grandmaster  | 10 s per move                   |

At Master level the engine searches about 3 million positions per second and typically reaches depth 18–22 in the
middlegame. That is far beyond the level of casual and club players.

## Engine

- Bitboard board representation, pseudo-legal generation with legality check, incremental Zobrist hashing
- Negamax principal variation search, iterative deepening, aspiration windows
- 64 MB transposition table with mate-score adjustment
- Null-move pruning, reverse futility pruning, razoring, futility pruning, late-move pruning,
  late-move reductions, internal iterative reduction, check extension, mate-distance pruning
- Move ordering: hash move, SEE + MVV/LVA captures, killer moves, counter-moves, history heuristic with gravity
- Quiescence search with SEE and delta pruning, full check evasions
- Tapered evaluation: PeSTO piece-square tables, passed pawns (with king proximity), isolated and doubled pawns,
  mobility, king safety (attack units and pawn shield), knight outposts, rooks on open files and the 7th rank,
  bishop pair, drawish-endgame scaling, and mop-up for converting won endgames
- Draw contempt, repetition and fifty-move detection inside the search
- Built-in opening book of mainstream lines for variety

## Verification

```
refined-cli perft          # 37 move-generation tests (818M nodes), hash and FEN round-trip checks
refined-cli bench 3000     # search speed and tactical test positions
refined-cli selfplay 6 6 3 # 6 games, level 6 vs level 3 (optional 4th number: ms per move)
```

All perft results match the published reference values, including castling, en passant, promotion and
pinned-piece edge cases.

## Source layout

```
src/engine/            the chess engine (portable C11, no Windows code except the clock)
  engine.h             public API: the only header the GUI and CLI include
  bitboard.h/.c        bit tricks, attack tables, sliding attacks
  position.h/.c        Zobrist hashing, FEN, make/unmake, attack detection
  movegen.h/.c         pseudo-legal and legal move generation, perft, SEE
  notation.c           UCI and SAN move notation
  rules.c              checkmate, stalemate and draw rules
  eval.h/.c            tapered evaluation and its parameters
  tt.h/.c              transposition table
  search.h/.c          iterative deepening, PVS, pruning, move ordering, quiescence
  book.c               opening book
  levels.h/.c          the seven strength levels (shared by GUI and CLI)
  engine.c             initialisation and platform clock

src/gui/               the Windows application
  main.c               window procedure, mouse and keyboard input, entry point
  app.h/.c             UI state and actions (new game, move, undo, hint, engine results)
  game.h/.c            the game record: position, SAN list, result (no UI code)
  worker.h/.c          engine thread and its messages to the window
  view.h/.c            layout, painting and hit-testing
  canvas.h/.c          back buffer and anti-aliased drawing primitives
  sprites.h/.c         piece images generated from font glyphs
  theme.h              colours

src/cli/               the command-line tool
  main.c               argument handling
  tests.c              perft, hash and FEN test suite
  bench.c              benchmark and self-play
  uci.c                UCI protocol

build.bat              build script (MSVC)
```

Dependencies only point downwards: `gui` and `cli` use `engine.h` (and `levels.h`), and the engine never
includes anything from the GUI or the CLI.
