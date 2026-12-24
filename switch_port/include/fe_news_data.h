#ifndef FE_NEWS_DATA_H
#define FE_NEWS_DATA_H
/* What each version changed, as scripts/texts.py makes it from texts/news/: see fe_news.h. */
#include "fe_text_ids.h"

enum { FE_NEWS_PC = 1, FE_NEWS_SWITCH = 2, FE_NEWS_ANDROID = 4 };

typedef struct
{
    const char *text[FE_LANGUAGE_COUNT];
    unsigned platforms; /* FE_NEWS_* */
} FeNewsLine;

typedef struct
{
    int version; /* as NxSettings_ThisVersion writes it */
    const char *name;
    int count;
    const FeNewsLine *lines;
} FeNewsVersion;

/* The newest first. */
extern const FeNewsVersion kFeNews[];
extern const int kFeNewsCount;

#endif
