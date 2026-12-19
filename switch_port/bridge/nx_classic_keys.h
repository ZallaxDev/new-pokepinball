/* Classic mode's keys: the GBA's own, and which of them each of the
 * original's screens waits for. Those are the buttons the touch controls show
 * (nx_touch.c), only while they do something; whenever none is, the bottom
 * corners are the flippers. Included by nx_game_bridge.c. */

static bool8 ShopTakesKeys(const struct PinballGame *g)
{
    return g->portraitDisplayState == PORTRAIT_DISPLAY_MODE_SHOP && gMain.shopPanelActive && !g->prizeSelected
           && g->catchModeEventTimer == 0;
}

static bool8 OnShop(const struct PinballGame *g)
{
    return ShopTakesKeys(g) && !g->evolutionShopActive;
}

static bool8 OnEvolution(const struct PinballGame *g)
{
    return ShopTakesKeys(g) && g->evolutionShopActive;
}

static bool8 OnEvolutionOfMany(const struct PinballGame *g)
{
    return OnEvolution(g) && g->evolvablePartySize > 1;
}

// Up and down: the later forms of the one chosen.
static bool8 OnEvolutionBefore(const struct PinballGame *g)
{
    return OnEvolution(g) && g->evoChainPosition < g->evoChainMaxStage;
}

static bool8 OnEvolutionAfter(const struct PinballGame *g)
{
    return OnEvolution(g) && g->evoChainPosition > 0;
}

// "Start?": the travel's, and the next bonus board's.
static bool8 OnQuestion(const struct PinballGame *g)
{
    return gMain.selectedField < MAIN_FIELD_COUNT && gMain.modeChangeFlags == MODE_CHANGE_NONE
           && ((g->boardState == MAIN_BOARD_STATE_TRAVEL_MODE
                && g->boardSubState == TRAVEL_SUBSTATE_CONFIRMATION_AND_TRAVEL_CUTSCENE)
               || (g->boardState == MAIN_BOARD_STATE_BOSS_HOLE_ACTIVE
                   && g->boardSubState == BOSS_HOLE_SUBSTATE_AWAIT_CONFIRMATION))
           && g->modeAnimTimer >= 145;
}

static bool8 OnBallBonus(const struct PinballGame *g)
{
    return (gMain.modeChangeFlags & MODE_CHANGE_END_OF_BALL) && gMain.animationTimer > 50 && gMain.animationTimer < 180;
}

static bool8 OnGameOver(const struct PinballGame *g)
{
    return (gMain.modeChangeFlags & MODE_CHANGE_END_OF_GAME) != 0;
}

static bool8 OnSphealResults(const struct PinballGame *g)
{
    return gMain.selectedField == FIELD_SPHEAL && g->boardState == SPHEAL_BOARD_STATE_SCORE_DISPLAY
           && g->stageTimer > 189 && g->stageTimer < 540;
}

static const struct
{
    bool8 (*on)(const struct PinballGame *g);
    u16 keys;
} kClassicButtons[] = {
    {OnShop, DPAD_LEFT | DPAD_RIGHT | A_BUTTON | B_BUTTON},
    {OnEvolution, A_BUTTON},
    {OnEvolutionOfMany, DPAD_LEFT | DPAD_RIGHT},
    {OnEvolutionBefore, DPAD_UP},
    {OnEvolutionAfter, DPAD_DOWN},
    {OnQuestion, A_BUTTON | B_BUTTON},
    {OnBallBonus, A_BUTTON},
    {OnGameOver, A_BUTTON},
    {OnSphealResults, A_BUTTON},
};

static u16 ClassicButtons(void)
{
    const struct PinballGame *g = gCurrentPinballGame;
    u16 keys = 0;

    if (!gNxClassic || gMain.mainState != STATE_GAME_MAIN || g == NULL || gMain.gameExitState != 0
        || (gMain.modeChangeFlags & MODE_CHANGE_PAUSE)) // the frontend's screen, over any of these
        return 0;
    for (size_t i = 0; i < sizeof(kClassicButtons) / sizeof(kClassicButtons[0]); i++)
        if (kClassicButtons[i].on(g))
            keys |= kClassicButtons[i].keys;
    return keys;
}

// The GBA's keys as they are, and the port's own (ZL and ZR, the right stick,
// B for a nudge) through the button setup, except where a screen asks: there
// the flippers' are the D-pad's left and A.
static u16 ClassicKeys(u16 keys, u16 buttons)
{
    u16 out = keys & KEYS_MASK;

    if (buttons & (DPAD_ANY | B_BUTTON))
        return out;
    out &= ~B_BUTTON;
    if (keys & NX_KEY_ZL)
        out |= InputKeys(PINBALL_INPUT_LEFT_FLIPPER);
    if (keys & NX_KEY_ZR)
        out |= InputKeys(PINBALL_INPUT_RIGHT_FLIPPER);
    if (keys & B_BUTTON)
        out |= InputKeys(PINBALL_INPUT_TILT_UP);
    if (keys & NX_KEY_STICK_LEFT)
        out |= InputKeys(PINBALL_INPUT_TILT_LEFT);
    if (keys & NX_KEY_STICK_RIGHT)
        out |= InputKeys(PINBALL_INPUT_TILT_RIGHT);
    return out;
}
