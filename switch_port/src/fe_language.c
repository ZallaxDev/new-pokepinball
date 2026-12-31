/* The first run's language list: see fe_language.h. */
#include <string.h>

#include "fe_language.h"
#include "nx_settings.h"

/* The languages in the order they are listed. One without a line in
 * texts/languages.txt yet is shown, but cannot be chosen. */
static const struct
{
    const char *code, *name;
} kRows[] = {
    {"en", "English"},  {"es", "Español"},  {"fr", "Français"},
    {"de", "Deutsch"},  {"it", "Italiano"}, {"pt-BR", "Português (Brasil)"},
    {"ja", "日本語"},    {"zh-CN", "简体中文"},
};
#define ROWS ((int)(sizeof(kRows) / sizeof(kRows[0])))

static struct
{
    bool active;
    int system;      /* the system's language (settings' number), -1: not there */
    float at;        /* where the blue box is, in rows, easing to the chosen */
    unsigned frames;
} S;

/* A row's language as the settings number it, or -1. */
static int Language(int row)
{
    for (int i = 0; i < FE_LANGUAGE_COUNT; i++)
        if (strcmp(kFeLanguages[i].code, kRows[row].code) == 0)
            return i;
    return -1;
}

static int Chosen(void)
{
    for (int row = 0; row < ROWS; row++)
        if (Language(row) == gNxSettings.language)
            return row;
    return 0;
}

void FeLanguage_Open(void)
{
    memset(&S, 0, sizeof(S));
    S.active = true;
    S.system = NxSettings_SystemLanguage();
    S.at = (float)Chosen();
}

bool FeLanguage_Active(void)
{
    return S.active;
}

void FeLanguage_Pick(int row)
{
    if (row >= 0 && row < ROWS && Language(row) >= 0)
        gNxSettings.language = Language(row);
}

FeStepResult FeLanguage_Update(uint16_t pressed)
{
    int step = ((pressed & FE_STEP_DOWN) != 0) - ((pressed & FE_STEP_UP) != 0);

    if ((pressed & FE_STEP_B) != 0)
    {
        S.active = false;
        return FE_STEP_QUIT;
    }
    if ((pressed & (FE_STEP_A | FE_STEP_START)) != 0)
    {
        S.active = false;
        NxSettings_KeepLanguage();
        return FE_STEP_DONE;
    }
    if (step != 0)
    {
        int row = Chosen();

        do
            row = (row + step + ROWS) % ROWS;
        while (Language(row) < 0);
        FeLanguage_Pick(row);
    }
    return FE_STEP_GOING;
}

/* The row's word at its right, in a small box of its own. */
static void Tag(const char *word, float right, float y, FeCol box, FeCol c)
{
    float size = FeUi_FitSize(word, 260, 20, FE_FONT_BLACK), w = FeUi_TextWidth(word, size, FE_FONT_BLACK) + 32;

    FeUi_Box(FeUi_T(right - w / 2, y), w, 40, 20, box, box, box, 0, 1);
    FeUi_Text(word, FE_ID, right - w / 2, y, size, FE_FONT_BLACK, c, .5f, 1);
}

static void Draw(void)
{
    const int buttons[] = {FE_BTN_UPDOWN, FE_BTN_B, FE_BTN_A};
    const char *words[] = {FeText(TX_HINT_CHOOSE), FeText(TX_HINT_QUIT), FeText(TX_HINT_CONTINUE)};
    FeStepCard c = FeStep_Card(FeText(TX_LANGUAGE_BADGE), 1, FeText(TX_LANGUAGE_STEP), 780, 1080);
    /* Keep the rows and their touch targets between the title and the note,
     * even on a 4:3 tablet where the portrait card is shorter. */
    float cx = c.cx, w = gFeUi.land ? 800 : c.cw - 120;
    float scale = c.ch / 1080, gap = gFeUi.land ? 8 : 12 * scale;
    float top = c.top + (gFeUi.land ? 112 : 160 * scale), bottom = c.bottom - (gFeUi.land ? 92 : 120 * scale);
    float step = (bottom - top + gap) / ROWS, h = step - gap;
    float size = gFeUi.land ? 34 : fminf(40, h * .6f), left = cx - w / 2 + 40, right = cx + w / 2 - 30;
    float title = c.top + (gFeUi.land ? 64 : 90 * scale), first = top + h / 2;
    int chosen = Chosen();

    S.at = gNxSettings.reduceMotion ? (float)chosen : FeUi_Approach(S.at, (float)chosen, .06f);
    FeStep_Line(FeText(TX_LANGUAGE_TITLE), cx, title, gFeUi.land ? 46 : 50, FE_FONT_BLACK, FE_NAVY, c.cw - 120);

    for (int row = 0; row < ROWS; row++)
        FeUi_Box(FeUi_T(cx, first + row * step), w, h, h / 2, FE_WHITE, FE_WHITE, FE_HEX(0xd5dff0, 1), 3,
                 Language(row) < 0 ? .5f : 1);
    FeUi_Selected(FeUi_T(cx, first + S.at * step), w, h, h / 2, 1);
    for (int row = 0; row < ROWS; row++)
    {
        float y = first + row * step, on = FeUi_Clamp01(1 - fabsf(S.at - row));
        int language = Language(row);

        FeUi_Text(language < 0 ? kRows[row].name : kFeLanguages[language].name, FE_ID, left, y, size, FE_FONT_LANGUAGE,
                  FeUi_Mix(language < 0 ? FE_HEX(0xa3aec4, 1) : FE_NAVY, FE_WHITE, on), 0, 1);
        if (language < 0)
            Tag(FeText(TX_LANGUAGE_SOON), right, y, FE_HEX(0xeef2f9, 1), FE_HEX(0x8592ad, 1));
        else if (language == S.system)
            Tag(FeText(TX_LANGUAGE_SYSTEM), right, y, FeUi_Mix(FE_HEX(0xe3ebf9, 1), FE_WHITE, on), FE_BLUE_BOTTOM);
        FeUi_Hit(FE_HIT_ROW, row, cx, y, w, step);
    }
    FeStep_Line(FeText(TX_LANGUAGE_LATER), cx, c.bottom - (gFeUi.land ? 44 : 56 * scale), 28, FE_FONT_BOLD, FE_STEP_PALE,
                c.cw - 100);
    FeUi_Prompts(buttons, words, 3, 1);
}

void FeLanguage_Draw(NxGfxTexture *out, int width, int height)
{
    FeStep_Frame(out, width, height, S.frames++, Draw);
}
