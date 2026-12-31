/*
 * The cheats' page of the extras (fe_cheats.h): their names, their switches
 * and the drawings on their tiles.
 */
#include <math.h>

#include "fe_cheats.h"
#include "fe_text.h"
#include "fe_ui.h"
#include "nx_settings.h"

enum { BALLS, SAVER, MASTER, CHARGE, COINS, TIMER, BONUS, STAGE };

static const struct
{
    int name, help;
    int *value;
    const char *code;
    unsigned colour;
} kCheats[FE_CHEATS] = {
    [BALLS] = {TX_EREADER_CHEAT_BALLS, TX_EREADER_CHEAT_BALLS_HELP, &gNxSettings.cheatBalls, "BA11 0099", 0xd8404c},
    [SAVER] = {TX_EREADER_CHEAT_SAVER, TX_EREADER_CHEAT_SAVER_HELP, &gNxSettings.cheatSaver, "5AFE 0E10", 0x2f8fd8},
    [MASTER] = {TX_EREADER_CHEAT_MASTER, TX_EREADER_CHEAT_MASTER_HELP, &gNxSettings.cheatMaster, "3A57 E400", 0x8a4fc4},
    [CHARGE] = {TX_EREADER_CHEAT_CHARGE, TX_EREADER_CHEAT_CHARGE_HELP, &gNxSettings.cheatCharge, "C4A6 E025", 0xe8a51c},
    [COINS] = {TX_EREADER_CHEAT_COINS, TX_EREADER_CHEAT_COINS_HELP, &gNxSettings.cheatCoins, "C014 5099", 0x2c9c62},
    [TIMER] = {TX_EREADER_CHEAT_TIMER, TX_EREADER_CHEAT_TIMER_HELP, &gNxSettings.cheatTimer, "71FE 0000", 0x3a8d98},
    [BONUS] = {TX_EREADER_CHEAT_BONUS, TX_EREADER_CHEAT_BONUS_HELP, &gNxSettings.cheatBonus, "B0B5 0063", 0xd9622b},
    [STAGE] = {TX_EREADER_CHEAT_STAGE, TX_EREADER_CHEAT_STAGE_HELP, &gNxSettings.cheatStage, "57A6 E003", 0x4464cf},
};

const char *FeCheats_Name(int cheat)
{
    return FeText(kCheats[cheat].name);
}

const char *FeCheats_Help(int cheat)
{
    return FeText(kCheats[cheat].help);
}

const char *FeCheats_Code(int cheat)
{
    return kCheats[cheat].code;
}

bool FeCheats_IsOn(int cheat)
{
    return *kCheats[cheat].value != 0;
}

bool FeCheats_AnyOn(void)
{
    for (int i = 0; i < FE_CHEATS; i++)
        if (FeCheats_IsOn(i))
            return true;
    return false;
}

void FeCheats_Set(int cheat, bool on)
{
    *kCheats[cheat].value = on;
    NxSettings_MarkChanged();
}

void FeCheats_AllOff(void)
{
    for (int i = 0; i < FE_CHEATS; i++)
        *kCheats[i].value = 0;
    NxSettings_MarkChanged();
}

/* ---------- the drawings, about 100 wide and high round 0, 0 ---------- */

static void MasterBall(float r)
{
    const int n = 24;
    const FeCol ink = FE_HEX(0x14234f, 1), top = FE_HEX(0x9a5bd6, 1);

    FeUi_Disc(0, 0, r + 4, ink), FeUi_Disc(0, 0, r, FE_WHITE);
    for (int i = 0; i < n; i++)
    {
        float a = -FE_PI * i / n, b = -FE_PI * (i + 1) / n;

        FeUi_V(0, 0, top), FeUi_V(cosf(a) * r, sinf(a) * r, top), FeUi_V(cosf(b) * r, sinf(b) * r, top);
    }
    FeUi_Disc(-r * .6f, -r * .48f, r * .2f, FE_HEX(0xf07ac0, 1)), FeUi_Disc(r * .6f, -r * .48f, r * .2f, FE_HEX(0xf07ac0, 1));
    FeUi_Rect(-r, -3, 2 * r, 6, ink);
    FeUi_Disc(0, 0, r * .3f, ink), FeUi_Disc(0, 0, r * .19f, FE_WHITE);
}

static void Drawing(int cheat, FeMat m, float alpha)
{
    const FeCol ink = FE_HEX(0x14234f, 1), gold = FE_HEX(0xffd23c, 1), dark = FE_HEX(0xd99413, 1);

    switch (cheat)
    {
    case BALLS:
        FeUi_Pokeball(FeUi_Mul(m, FeUi_T(-46, 8)), 25, alpha), FeUi_Pokeball(FeUi_Mul(m, FeUi_T(46, 8)), 25, alpha);
        FeUi_Pokeball(m, 36, alpha);
        break;
    case SAVER: /* a ball that comes back up */
        FeUi_Arc(0, -4, 47, 10, FE_PI * .55f, FE_PI * 1.45f, FE_WHITE);
        FeUi_V(-62, 4, FE_WHITE), FeUi_V(-30, 4, FE_WHITE), FeUi_V(-46, -20, FE_WHITE);
        FeUi_Flush(m, alpha);
        FeUi_Pokeball(FeUi_Mul(m, FeUi_T(0, -8)), 30, alpha);
        break;
    case MASTER:
        MasterBall(42);
        break;
    case CHARGE:
        for (int pass = 0; pass < 2; pass++)
        {
            const float g = pass == 0 ? 1.0f : 0;
            const FeCol c = pass == 0 ? ink : gold;

            FeUi_V(14 + 2 * g, -48 - 8 * g, c), FeUi_V(-32 - 9 * g, 9 + 4 * g, c), FeUi_V(5 + 3 * g, 9 + 4 * g, c);
            FeUi_V(-14 - 2 * g, 48 + 8 * g, c), FeUi_V(32 + 9 * g, -9 - 4 * g, c), FeUi_V(-5 - 3 * g, -9 - 4 * g, c);
        }
        break;
    case COINS:
        for (int i = 0; i < 3; i++)
        {
            const float x = i == 0 ? -34 : i == 1 ? 34 : 0, y = i < 2 ? 13 : -12;

            FeUi_Disc(x, y, 31, ink), FeUi_Disc(x, y, 27, gold), FeUi_Ring(x, y, 19, 4, dark);
            FeUi_Rect(x - 3.5f, y - 10, 7, 20, dark);
        }
        break;
    case TIMER:
        FeUi_Rect(-8, -54, 16, 12, ink);
        FeUi_Disc(0, 2, 44, ink), FeUi_Disc(0, 2, 37, FE_WHITE);
        FeUi_Rect(-15, -15, 10, 34, FE_HEX(0xe8574a, 1)), FeUi_Rect(5, -15, 10, 34, FE_HEX(0xe8574a, 1));
        break;
    case STAGE:
        FeUi_Star(0, 2, 58, 0, ink), FeUi_Star(0, 2, 47, 0, gold);
        FeUi_Flush(m, alpha);
        FeUi_Pokeball(FeUi_Mul(m, FeUi_T(0, 4)), 19, alpha);
        break;
    default:
        FeUi_Text("x99", m, 0, 0, 66, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
        break;
    }
    FeUi_Flush(m, alpha);
}

void FeCheats_Tile(int cheat, float x, float y, float w, float h, float alpha)
{
    const float k = w / 262, words = h * .25f;
    const FeCol c = FE_HEX(kCheats[cheat].colour, 1), low = FeUi_Mix(c, FE_HEX(0x0e1838, 1), .38f);

    FeUi_Box(FeUi_T(x, y), w, h, w * .05f, c, low, FE_HEX(0x14234f, 1), 4 * k, alpha);
    FeUi_Box(FeUi_T(x, y + h / 2 - words / 2 - 5 * k), w - 10 * k, words, w * .035f, FE_HEX(0x0e1838, .9f), FE_HEX(0x0e1838, .9f), FE_WHITE, 0, alpha);
    FeUi_TextFit(FeCheats_Name(cheat), FE_ID, x, y + h / 2 - words / 2 - 5 * k, 25 * k, FE_FONT_BLACK, FE_WHITE, .5f, alpha, w - 26 * k);
    Drawing(cheat, FeUi_TRS(x, y - words / 2 + 1 * k, 0, k, k), alpha);
}
