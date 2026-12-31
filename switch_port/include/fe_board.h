#ifndef FE_BOARD_H
#define FE_BOARD_H
/*
 * The frontend's screens over the 3D table (fe_board.c): the moments of a
 * game the GBA shows as banners and panels in its screen, drawn anew from
 * the game's state (read by the bridge each frame, nx_frontend_bridge.c),
 * the game's own logic running them as before. The GBA screen's picture is
 * left out while one shows (NxTableState.hideScreen); its HUD row stays.
 * The shop and the evolution choice go on the machine's own screen, its
 * backglass (NxTable_SetBackglassScreen), when it has one, the camera with them.
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

enum
{
    FE_BOARD_NONE,
    FE_BOARD_SHOP,     /* the Pokémon Mart */
    FE_BOARD_EVO,      /* the evolution choice */
    FE_BOARD_EVOLVING, /* the Pokémon evolves (timer: the game's cutscene frame) */
    FE_BOARD_CAUGHT,   /* "caught!" after a catch (or an evolution) */
    FE_BOARD_SAVED,    /* the ball saved by Latios / Latias */
    FE_BOARD_BONUS,    /* the end of ball bonus */
    FE_BOARD_GAMEOVER, /* the end of the game */
    FE_BOARD_BANNER,   /* a mode starts (catch, evolution, travel, Jirachi, a bumper burst) */
    FE_BOARD_TRAVEL,   /* the zone change: asked, then painted */
    FE_BOARD_BONUSEND, /* a bonus board won (or Spheal's results) */
    FE_BOARD_TIMEUP,   /* a bonus board's time ran out */
    FE_BOARD_BONUSASK, /* the centre hole asks: into the next bonus stage (A) or not (B) */
};

/* How a bonus board ended (FE_BOARD_BONUSEND). */
enum
{
    FE_END_CLEAR,  /* its Pokémon beaten */
    FE_END_CAUGHT, /* the legendary caught */
    FE_END_SPHEAL, /* Spheal's results: the two counts and their total */
};

/* The game's mode banners (its BANNER_MODE_*). */
enum
{
    FE_BANNER_CHINCHOU = 1,
    FE_BANNER_CATCH,
    FE_BANNER_EVOLUTION,
    FE_BANNER_TRAVEL,
    FE_BANNER_JIRACHI,
    FE_BANNER_LOTAD,
    FE_BANNER_SHROOMISH,
};

/* What the pause screen asks of the game (FeBoard_PauseAction). */
enum
{
    FE_PAUSE_NONE,
    FE_PAUSE_CONTINUE,
    FE_PAUSE_SAVE_QUIT, /* the game's "save": to the title, the game kept */
    FE_PAUSE_QUIT,      /* to the title without saving */
};

#define FE_SHOP_ITEMS 8
#define FE_EVO_MAX 16
#define FE_BONUS_LINES 8

typedef struct
{
    int screen; /* FE_BOARD_* */
    int field;  /* 0 Ruby, 1 Sapphire (the colours, Latios or Latias) */
    int step;   /* the game's own step within the screen, and its timer */
    int timer;
    bool paused; /* the pause screen, over whatever shows (any board) */
    bool classic; /* a classic game: only what the original's own picture lacks (FE_BOARD_BONUSASK) */
    struct
    {
        uint64_t score;
        int balls; /* left, this one included */
        bool bonusField;
        bool dimmed; /* the board under it is dark already */
        uint8_t gb;  /* the Game Boy's Red (1) or Blue (2): a saved game is gone on with from its page */
    } pause;
    struct
    {
        int cursor, coins, count;
        int price[FE_SHOP_ITEMS]; /* -1: not on sale (sold out, maxed) */
        int item[FE_SHOP_ITEMS];  /* what each slot sells (the game's prize ids) */
        int ballLevel;            /* the ball now: 0 Poké Ball .. 3 Master Ball */
        bool bought;              /* chosen and paid: its prize plays */
        int boughtFrame;          /* the prize's frame, 0 .. 179 */
        bool ready, closing;      /* it takes keys; it is leaving */
    } shop;
    struct
    {
        int cursor, count;
        int16_t species[FE_EVO_MAX];   /* what evolves */
        int16_t evolvesTo[FE_EVO_MAX]; /* -1: nothing */
        uint8_t flag[FE_EVO_MAX];      /* the Pokédex's on the evolution */
        int chain, chainMax;           /* up / down: the stage looked at */
        int preview, previewFlag;      /* that stage's species and its flag */
        bool ready, closing;
    } evo;
    struct
    {
        int from, to;
    } evolving;
    struct
    {
        int species;    /* the Pokémon caught */
        bool evolution; /* it evolved, not caught */
        bool newInDex;
        int caughtCount; /* before this one */
    } caught;
    struct
    {
        int lines;
        int count[FE_BONUS_LINES];
        uint32_t value[FE_BONUS_LINES]; /* points each */
        int kind[FE_BONUS_LINES];       /* 0 caught, 1 evolved, 2 areas, 3 slots, 4 Pika saver */
        int multiplier;                 /* spent (to 0) while multiplying */
        uint64_t subtotal, total, score;
        bool complete; /* the total is being added */
        bool closing;
        int ball; /* balls left after this one */
    } bonus;
    struct
    {
        uint64_t score;
        int caught;
        int rank; /* the place it would take in the high scores, -1 none */
        bool cheats; /* had one on: no high score */
        uint8_t gb; /* in those of the Game Boy's Red (1) or Blue (2), not field's */
    } over;
    struct
    {
        int kind;              /* FE_BANNER_* */
        int species, evolvesTo; /* its Pokémon (-1 none); the evolution's next stage */
        int flag;               /* the Pokédex's on evolvesTo */
        bool whole;             /* all of it on its card, not its portrait's pose */
        uint8_t side;           /* the travel's, when only one counts: 1 left, 2 right; 0 either */
    } banner;
    struct
    {
        int from, to;  /* areas (the game's AREA_*) */
        bool asking;   /* A travels, B stays (step 0); else on the way (step 1) */
        bool arrived;  /* in the new area: its name shows */
    } travel;
    struct
    {
        int kind;               /* FE_END_* */
        int species;            /* the board's Pokémon */
        uint64_t points;        /* won, before the ball's multiplier */
        int multiplier;         /* the ball's (1 Poké Ball .. 4 Master Ball) */
        int count[2], shown[2]; /* Spheal: in the net, balls in the net (as the game counts them) */
        uint32_t value[2];
        uint64_t score;         /* the game's, as the points go in */
        bool closing;           /* the panel leaves */
    } end;
} FeBoardState;

/* A game starts (or one saved goes on): nothing of the one before shows,
 * neither its last screen nor its pause, still fading where it left them. */
void FeBoard_NewGame(void);

/* The moment's screen over out's picture (the table, drawn). */
void FeBoard_Draw(NxGfxTexture *out, int width, int height, const FeBoardState *state);

/* ---- the game's side (nx_frontend_bridge.c) ---- */

/* false: no board, or nothing of the frontend's to show. */
bool NxFrontend_BoardState(FeBoardState *out);
/* The game the title plays by itself when left alone is on the board: it asks
 * for START as the title does, and any key or touch leaves it. */
bool NxFrontend_DemoShown(void);
/* The mode's countdown (the GBA's corner digits, drawn anew): false, none. */
typedef struct
{
    int seconds, tenths; /* left */
    int level;           /* 0, 1 running low (the GBA's yellow), 2 the last seconds (its red) */
} FeBoardClock;
bool NxFrontend_BoardClock(FeBoardClock *out);
/* The moment's GBA screen parts are drawn anew (the board leaves them out). */
bool NxFrontend_BoardHidesScreen(void);
/* A species' name and its portrait (48 x 32 RGBA), coloured by flag (the
 * Pokédex's: 0 unseen gives none, 1 seen a silhouette, 4 caught). */
const char *FeDex_Name(int species);
int FeDex_Number(int species); /* the Pokédex's own number, 0: none */
bool NxFrontend_MonPortrait(int species, int flag, uint8_t rgba[48 * 32 * 4]);
/* An area's painting, as the board's display shows it: Ruby's forest,
 * Sapphire's, their plains, harbour and beach, caves, the safari zone, the
 * volcano, the lake, the desert, the ruins. */
#define FE_AREA_PICTURES 13
bool NxFrontend_AreaPicture(int picture, uint8_t rgba[48 * 32 * 4]);

/* Touch on the board's screens, in picture pixels: phase 0 down, 1 move,
 * 2 up. Taking: the screen shown takes touches (not the flippers). The
 * keys a touch means go to keys (GBA bits, pressed one after another). */
bool FeBoard_TakesTouch(void);
/* One of its screens, or the pause, is on the board (or leaving it). */
bool FeBoard_Showing(void);
int FeBoard_Touch(int phase, float x, float y, uint16_t *keys, int max);
/* The shop's or the evolution's card a touch chose (-1: none): the game's
 * cursor is walked there a step at a time, as the game takes its keys. */
int FeBoard_CursorGoal(void);
/* The shop's or the evolution's cards can be seen, if one of them is open:
 * until then its keys are kept from the game. */
bool FeBoard_ChoiceSeen(void);
/* The game is paused and its pause screen is this one, not the original's. */
bool NxFrontend_PauseShown(void);
bool FeBoard_PauseShown(void);   /* the pause screen takes the keys */
int FeBoard_PauseAction(void);   /* FE_PAUSE_*, once */

#endif
