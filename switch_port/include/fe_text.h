#ifndef FE_TEXT_H
#define FE_TEXT_H
/*
 * The texts the player reads, in the language of the settings. They are in
 * texts/ (one table per language; texts/languages.txt lists them and says how
 * to add one); scripts/texts.py makes the keys (fe_text_ids.h) and the tables.
 *
 *   FeText(TX_SHOP_TITLE)                           shop.title
 *   FeTextf(TX_SHOP_NEED_COINS, buf, size, coins)   a text with {values}
 *
 * A whole sentence is one text: its values go where each language wants them.
 */
#include <stdbool.h>
#include <stddef.h>

#include "fe_text_ids.h"
#include "nx_settings.h"

typedef struct
{
    const char *code; /* es, pt-BR */
    const char *name; /* in its own language */
    bool metric;      /* metres and kilograms */
} FeLanguage;

/* In the order of NxSettings.language. */
extern const FeLanguage kFeLanguages[FE_LANGUAGE_COUNT];
extern const char *const kFeTexts[FE_LANGUAGE_COUNT][TX_COUNT];

static inline const char *FeText(int id) { return kFeTexts[gNxSettings.language][id]; }
/* A text in capitals, into out: ASCII and Latin-1's letters (what the
 * languages with capitals use), ß as SS; returns it. */
const char *FeText_Capitals(char *out, size_t size, const char *text);
/* Into out (cut at a whole letter if it does not fit); the values in the
 * order of the English text, checked by the compiler. */
#define FeTextf(id, out, size, ...) id##_F(out, size, __VA_ARGS__)

/* What a text with values is filled by (its own bytes from 1 are their places). */
void FeText_FillIn(char *out, int size, const char *text, const char *const *values);

/* The Pokédex in the language (texts/dex/): a species' name, category or
 * text, or game's (the ROM's English) where the language has none. */
enum
{
    FE_DEX_NAME,
    FE_DEX_CATEGORY,
    FE_DEX_TEXT,
};
extern const char *const kFeDexTexts[FE_LANGUAGE_COUNT][FE_DEX_TEXTS][3];
static inline const char *FeText_Dex(int species, int field, const char *game)
{
    const char *mine = species >= 0 && species < FE_DEX_TEXTS ? kFeDexTexts[gNxSettings.language][species][field] : NULL;

    return mine != NULL ? mine : game;
}

/* The same for the 151 of the Game Boy's game (texts/dex_gb/; fe_dex_gb.h), by National number from 0. */
extern const char *const kFeDexGbTexts[FE_LANGUAGE_COUNT][FE_DEX_GB_TEXTS][3];
static inline const char *FeText_DexGb(int index, int field, const char *game)
{
    const char *mine = index >= 0 && index < FE_DEX_GB_TEXTS ? kFeDexGbTexts[gNxSettings.language][index][field] : NULL;

    return mine != NULL ? mine : game;
}

static inline bool FeText_Metric(void) { return kFeLanguages[gNxSettings.language].metric; }
/* The language for a system's code ("es_ES.UTF-8", "es-419", "pt-BR"): that
 * one, or the same language of another country, or -1. */
int FeText_FindLanguage(const char *code);

/* n with thousands separators; tenths / 10 with its decimal. */
void FeText_Number(char *out, int size, unsigned long long n);
void FeText_Tenths(char *out, int size, unsigned tenths);

#endif
