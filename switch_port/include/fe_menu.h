#ifndef FE_MENU_H
#define FE_MENU_H
/*
 * The remastered title screen, main menu and field select (fe_menu.c).
 *
 * The game's own screens keep running (src/titlescreen.c, field_select.c:
 * their input, timing, sounds, save writes and hidden key combos); only
 * their picture is new. Each frame the bridge (nx_frontend_bridge.c, the
 * side that sees the game's headers) fills an FeMenuState from the game's
 * state, and the platform draws that instead of the GBA picture.
 */
#include <stdbool.h>
#include <stdint.h>
typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

enum
{
    FE_MENU_NONE,
    FE_MENU_TITLE,
    FE_MENU_FIELD_SELECT,
    FE_MENU_SCORES, /* the high score table, and the name entry after a game (fe_scores.c) */
    FE_MENU_POKEDEX, /* fe_dex.c */
    FE_MENU_OPTIONS, /* fe_options.c */
};

#define FE_DEX_COUNT 205

/* src/titlescreen.c's sub-states, as the game numbers them. */
enum
{
    FE_TITLE_LOAD,
    FE_TITLE_WAIT_START,
    FE_TITLE_START_PRESSED,
    FE_TITLE_MENU_SLIDE_IN,
    FE_TITLE_MENU_INPUT,
    FE_TITLE_MENU_INPUT_SAVED,
    FE_TITLE_MENU_CLOSE,
    FE_TITLE_ITEM_CHOSEN,
    FE_TITLE_ITEM_CHOSEN_SAVED,
    FE_TITLE_DELETE_SAVE,
    FE_TITLE_EXEC,
    FE_TITLE_FADE_TO_ACTION,
};

/* The title menu's actions (gTitleMenuStateTable's order). */
enum
{
    FE_ACTION_CONTINUE,
    FE_ACTION_FIELD_SELECT,
    FE_ACTION_POKEDEX,
    FE_ACTION_OPTIONS,
    FE_ACTION_SCORES,
};

/* src/field_select.c's states. */
enum
{
    FE_FIELD_CHOOSE,
    FE_FIELD_CHANGING,
    FE_FIELD_BALL_SPEED,
    FE_FIELD_CONFIRMED,
};

typedef struct
{
    int screen;   /* FE_MENU_* */
    int subState; /* the game's sub-state of that screen */
    float white;  /* the game's fade: 0 none .. 1 all white */

    /* Title */
    int cursor;
    bool hasSave; /* the menu has CONTINUE (5 items, not 4) */
    bool menuVisible;
    bool deleteWindow;
    int menuAction;

    /* Field select */
    int field; /* 0 Ruby, 1 Sapphire */
    int fieldState;
    int ballSpeed; /* 0 normal, 1 slow */
    bool speedVisible;
    bool toTitle; /* leaving back to the title (B) */
    uint64_t best[2]; /* each field's best score */

    /* High scores (src/high_scores.c), as the game holds them. */
    struct
    {
        float scroll;   /* 0 the Ruby page .. 1 the Sapphire page */
        bool afterGame; /* reached after a game (else from the title) */
        bool idle;      /* the attract mode's show */
        int field;      /* the field of the game just played */
        int newIndex;   /* its row (-1: not in the table) */
        int nameIndex;  /* the letter being entered (0..3) */
        int nameChar;   /* its character (as names[] hold them) */
        int popup;      /* -1 none, else the game's popup type (4: delete question) */
        bool banner;    /* the Pokédex completed banner */
        /* Characters 0-25 A-Z, 26-35 0-9, 36 ·, 37 ., 38 ♥, 39 !, 40 -, 41 space. */
        uint8_t names[2][8][4];
        uint64_t scores[2][8];
    } hs;

    /* The Pokédex (src/pokedex.c). */
    struct
    {
        int selected; /* the species index (the game's list order) */
        int count;    /* entries listed: 201 .. 205 (the bonus ones once met) */
        bool detail;  /* the entry's text is open (its window sliding in or shown) */
        int popup;    /* -1 none, else the game's popup type (4: delete question) */
        int seen, owned;
        /* 0 unseen, 1 seen, 2 known by link, 3 known by link and seen, 4 caught */
        uint8_t flags[FE_DEX_COUNT];
    } dex;
} FeMenuState;

/* The bridge: false when no remastered screen is up (the GBA picture is
 * drawn then). PINBALL_MENU=original keeps the game's own screens. */
bool NxFrontend_MenuState(FeMenuState *out);
/* The high score name entry's letter set at once (the touch keyboard). */
void NxFrontend_SetNameChar(int c);
/* The Pokédex's entry chosen at once (the touch list). */
void NxFrontend_DexSelect(int species);
/* A species' Pokédex portrait (48 x 32) as RGBA, coloured as the game shows
 * it for what is known of it (false: unseen). */
bool NxFrontend_DexPortrait(int species, uint8_t rgba[48 * 32 * 4]);

/* What is under a point of the last frame drawn (picture pixels, y down):
 * for the touch controls. Items are the title menu's rows (index: the row,
 * as the game's cursor counts them), the field cards (index: the field),
 * the ball speed choices (index: the speed), and the A/B hints and the
 * delete question's answers (A, B). */
enum
{
    FE_HIT_NONE,
    FE_HIT_ITEM,
    FE_HIT_CARD,
    FE_HIT_SPEED,
    FE_HIT_MODE, /* the next game new (index 0) or classic (1) */
    FE_HIT_A,
    FE_HIT_B,
    /* The game screens (fe_ui.h): */
    FE_HIT_BUTTON, /* a prompt: index FE_BTN_* */
    FE_HIT_TAB,    /* a tab or page: index it */
    FE_HIT_ROW,    /* a list row: index it */
    FE_HIT_KEY,    /* an on-screen keyboard key: index the character, -1 delete, -2 done */
    FE_HIT_SLOT,   /* a name entry letter: index its position */
};
typedef struct
{
    int kind, index;
} FeMenuHit;
/* Picture pixels per design unit in the last frame drawn. */
float FeMenu_Unit(void);
FeMenuHit FeMenu_HitTest(float x, float y);

/* Reads the menus' pictures for up to about micros (a piece at a time, in
 * the frames before the menus); true once all are there. */
bool FeMenu_Preload(unsigned micros);

/* One frame of the screen in state, into out (width x height). */
void FeMenu_Draw(NxGfxTexture *out, int width, int height, const FeMenuState *state);
void FeMenu_Shutdown(void);

#endif
