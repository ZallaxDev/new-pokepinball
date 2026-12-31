/* make PLATFORM=host ROM_DATA=import check-wrap */
#include <assert.h>
#include <string.h>

#include "fe_ui.h"

NxSettings gNxSettings;

/* Stand in for the controller's icons. Count each as a square. */
const char *FeUi_FindIcon(const char *s)
{
    return strstr(s, "\xee\x80");
}

float FeUi_IconWidth(const char *icon, float size)
{
    (void)icon;
    return size;
}

static void Check(const char *text, float width, const char *first, const char *rest)
{
    char line[64];
    const char *tail = FeUi_BreakLine(text, width, 28, FE_FONT_BOLD, line, sizeof(line));

    assert(strcmp(line, first) == 0 && strcmp(tail, rest) == 0);
}

int main(void)
{
    char small[4], longText[600] = "";
    const char *tail = "简体中文";

    for (int i = 0; i < FE_LANGUAGE_COUNT; i++)
    {
        gNxSettings.language = i;
        assert(FeUi_TextWidth("简体中文", 28, FE_FONT_LANGUAGE) == 4 * 28);
        assert(FeUi_TextWidth("日本語", 28, FE_FONT_LANGUAGE) == 3 * 28);
    }
    gNxSettings.language = FE_LANGUAGE_JA;
    Check("日本語。", 84, "日本", "語。");
    gNxSettings.language = FE_LANGUAGE_ZH_CN;
    Check("简体中文。", 112, "简体中", "文。");
    Check("图鉴“中文”", 84, "图鉴", "“中文”");
    /* A filename fits exactly, but the full stop cannot stand alone. */
    Check("AI_DISCLOSURE.md。", FeUi_TextWidth("AI_DISCLOSURE.md", 28, FE_FONT_BOLD) + .1f,
          "AI_DISCLOSURE.m", "d。");

    /* The byte limit must never split or skip a character. */
    for (int i = 0; i < 4; i++)
    {
        const char *next = FeUi_BreakLine(tail, 500, 28, FE_FONT_BOLD, small, sizeof(small));
        assert(next == tail + 3 && strlen(small) == 3 && memcmp(tail, small, 3) == 0);
        tail = next;
    }
    for (int i = 0; i < 190; i++)
        strcat(longText, "中");
    strcat(longText, "\xee\x80\xa0文");
    assert(FeUi_TextWidth(longText, 28, FE_FONT_BOLD) == 192 * 28);
    return 0;
}
