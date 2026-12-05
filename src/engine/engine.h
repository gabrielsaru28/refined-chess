/*
 * Refined Chess - public engine interface.
 *
 * This is the only header the GUI and the command-line tool need. Everything
 * else in src/engine/ is internal to the engine.
 */
#ifndef REFINED_ENGINE_H
#define REFINED_ENGINE_H

#include <stdint.h>

typedef uint64_t U64;
typedef int32_t Move;

/* ---------------------------------------------------------------------- */
/*  Colours, pieces, squares                                              */
/* ---------------------------------------------------------------------- */

enum { WHITE = 0, BLACK = 1 };
enum { PAWN = 0, KNIGHT, BISHOP, ROOK, QUEEN, KING };

/* A piece is colour * 6 + type: 0..5 white P N B R Q K, 6..11 black. */
#define NO_PIECE 12
#define MAKE_PIECE(c, t) ((c) * 6 + (t))
#define PTYPE(p)  ((p) % 6)
#define PCOLOR(p) ((p) / 6)

/* Squares are numbered a1 = 0, b1 = 1, ... h8 = 63. */
enum {
    SQ_A1, SQ_B1, SQ_C1, SQ_D1, SQ_E1, SQ_F1, SQ_G1, SQ_H1,
    SQ_A2, SQ_B2, SQ_C2, SQ_D2, SQ_E2, SQ_F2, SQ_G2, SQ_H2,
    SQ_A3, SQ_B3, SQ_C3, SQ_D3, SQ_E3, SQ_F3, SQ_G3, SQ_H3,
    SQ_A4, SQ_B4, SQ_C4, SQ_D4, SQ_E4, SQ_F4, SQ_G4, SQ_H4,
    SQ_A5, SQ_B5, SQ_C5, SQ_D5, SQ_E5, SQ_F5, SQ_G5, SQ_H5,
    SQ_A6, SQ_B6, SQ_C6, SQ_D6, SQ_E6, SQ_F6, SQ_G6, SQ_H6,
    SQ_A7, SQ_B7, SQ_C7, SQ_D7, SQ_E7, SQ_F7, SQ_G7, SQ_H7,
    SQ_A8, SQ_B8, SQ_C8, SQ_D8, SQ_E8, SQ_F8, SQ_G8, SQ_H8,
    NO_SQ
};
#define SQ_FILE(s)        ((s) & 7)
#define SQ_RANK(s)        ((s) >> 3)
#define MAKE_SQ(rank, file) ((rank) * 8 + (file))

/* Castling rights (Position.castle bit set). */
enum {
    CASTLE_WK  = 1,
    CASTLE_WQ  = 2,
    CASTLE_BK  = 4,
    CASTLE_BQ  = 8,
    CASTLE_ALL = 15
};

/* ---------------------------------------------------------------------- */
/*  Moves                                                                 */
/* ---------------------------------------------------------------------- */

/* Encoding: from (6 bits) | to (6) | promotion piece type (3) | flags (3). */
#define MOVE_FROM(m)  ((m) & 63)
#define MOVE_TO(m)    (((m) >> 6) & 63)
#define MOVE_PROMO(m) (((m) >> 12) & 7)   /* 0 = none, else KNIGHT..QUEEN */
#define FLAG_EP       (1 << 15)
#define FLAG_CASTLE   (1 << 16)
#define FLAG_DOUBLE   (1 << 17)           /* two-square pawn push */
#define MAKE_MOVE(f, t, pr, fl) ((Move)((f) | ((t) << 6) | ((pr) << 12) | (fl)))
#define NO_MOVE 0

/* ---------------------------------------------------------------------- */
/*  Limits and scores                                                     */
/* ---------------------------------------------------------------------- */

#define MAX_MOVES 256    /* moves in one position */
#define MAX_PLY   128    /* search depth */
#define MAX_HIST  2048   /* plies of game history kept in a Position */

#define MATE_SCORE 32000
#define MATE_BOUND (MATE_SCORE - 512)   /* scores beyond this are mates */
#define INF_SCORE  32500

#define START_FEN "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"

/* ---------------------------------------------------------------------- */
/*  Position                                                              */
/* ---------------------------------------------------------------------- */

typedef struct {
    Move move;
    int captured;
    int castle;
    int ep;
    int halfmove;
    U64 key;
} Undo;

typedef struct {
    U64 bb[12];        /* one bitboard per piece */
    U64 occ[2];        /* occupancy per colour */
    U64 all;           /* all occupied squares */
    int sq[64];        /* piece on each square or NO_PIECE */
    int side;          /* side to move */
    int ep;            /* en-passant target square or NO_SQ */
    int castle;        /* CASTLE_* bits */
    int halfmove;      /* plies since the last capture or pawn move */
    int fullmove;
    U64 key;           /* Zobrist hash */
    int hply;          /* number of entries in hist */
    Undo hist[MAX_HIST];
} Position;

enum {
    STATUS_ONGOING = 0,
    STATUS_CHECKMATE,
    STATUS_STALEMATE,
    STATUS_DRAW_REPETITION,
    STATUS_DRAW_FIFTY,
    STATUS_DRAW_MATERIAL
};

/* ---------------------------------------------------------------------- */
/*  Search                                                                */
/* ---------------------------------------------------------------------- */

typedef struct {
    int depth;
    int seldepth;
    int score;         /* from the point of view of the side to move at the root */
    U64 nodes;
    int time_ms;
    int pvlen;
    Move pv[MAX_PLY];
} IterInfo;

typedef struct {
    int max_depth;              /* 0 = unlimited */
    int time_ms;                /* 0 = unlimited (then max_depth or stop must end the search) */
    int noise;                  /* evaluation noise in centipawns (weak levels) */
    int contempt;               /* centipawns the engine dislikes draws by */
    volatile int *stop;         /* external stop flag, may be NULL */
    void (*on_iter)(void *ctx, const IterInfo *info);   /* called after every finished depth */
    void *ctx;
} SearchLimits;

/* ---------------------------------------------------------------------- */
/*  API                                                                   */
/* ---------------------------------------------------------------------- */

/* setup */
void engine_init(void);         /* call once before anything else */
void engine_new_game(void);     /* clears the hash table and move-ordering history */

/* position */
int  pos_set_fen(Position *p, const char *fen);   /* returns 1 on success, leaves p untouched on failure */
void pos_get_fen(const Position *p, char *out);   /* out needs at least 100 bytes */
U64  pos_compute_key(const Position *p);          /* hash from scratch (for verification) */

/* moves */
int  gen_legal(Position *p, Move *list);          /* returns the number of legal moves */
int  make_move(Position *p, Move m);              /* returns 0 (and undoes it) if the move is illegal */
void unmake_move(Position *p);
int  in_check(const Position *p, int side);
int  is_capture(const Position *p, Move m);
U64  perft(Position *p, int depth);

/* notation */
void move_to_uci(Move m, char *out);              /* "e2e4", "e7e8q"; out needs 6 bytes */
Move parse_uci_move(Position *p, const char *s);  /* NO_MOVE if not legal here */
void move_to_san(Position *p, Move m, char *out); /* "Nbd7", "exd8=Q+", "O-O"; out needs 16 bytes */

/* game state */
int  game_status(Position *p);                    /* STATUS_* */
int  insufficient_material(const Position *p);

/* evaluation in centipawns, from the side to move's point of view */
int  evaluate(const Position *p);

/* search: returns the best move (NO_MOVE only when there are no legal moves) */
Move search_best_move(Position *root, const SearchLimits *lim, IterInfo *result);

/* opening book: returns NO_MOVE when out of book.
 * The game history in p must start from START_FEN. */
Move book_move(Position *p, unsigned seed);

/* milliseconds from a monotonic clock */
int64_t now_ms(void);

#endif
