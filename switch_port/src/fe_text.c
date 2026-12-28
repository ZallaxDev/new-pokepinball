/* The texts in the player's language: see fe_text.h. */
#include <string.h>
#include <strings.h>

#include "fe_text.h"

/* Adds n bytes of s at *at, whole letters only. */
static void Add(char *out, int size, int *at, const char *s, int n)
{
    if (*at + n > size - 1)
    {
        n = size - 1 - *at;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
            n--;
    }
    if (n > 0)
        memcpy(out + *at, s, (size_t)n), *at += n;
}

void FeText_Fill(char *out, int size, int id, const char *const *values)
{
    FeText_FillIn(out, size, FeText(id), values);
}

void FeText_FillIn(char *out, int size, const char *text, const char *const *values)
{
    int at = 0;

    if (size <= 0)
        return;
    for (const char *s = text; *s != 0;)
    {
        int n = (int)strcspn(s, "\1\2\3\4\5\6\7\10");

        Add(out, size, &at, s, n);
        s += n;
        if (*s != 0)
        {
            const char *value = values[*s++ - 1];
            Add(out, size, &at, value, (int)strlen(value));
        }
    }
    out[at] = 0;
}

/* Whether two codes name the same language, or the same country's too. */
static bool Same(const char *a, const char *b, bool country)
{
    size_t n = strcspn(a, "-_.@"), m = strcspn(b, "-_.@");

    if (n != m || strncasecmp(a, b, n) != 0)
        return false;
    if (!country)
        return true;
    a += n, b += m;
    a += *a == '-' || *a == '_', b += *b == '-' || *b == '_';
    n = strcspn(a, "-_.@"), m = strcspn(b, "-_.@");
    return n == m && strncasecmp(a, b, n) == 0;
}

int FeText_FindLanguage(const char *code)
{
    for (int country = 1; code != NULL && country >= 0; country--)
        for (int i = 0; i < FE_LANGUAGE_COUNT; i++)
            if (Same(code, kFeLanguages[i].code, country))
                return i;
    return -1;
}

void FeText_Number(char *out, int size, unsigned long long n)
{
    const char *separator = FeText(TX_FORMAT_THOUSANDS);
    char digits[32];
    int len = snprintf(digits, sizeof(digits), "%llu", n), at = 0;

    if (size <= 0)
        return;
    for (int i = 0; i < len; i++)
    {
        if (i > 0 && (len - i) % 3 == 0)
            Add(out, size, &at, separator, (int)strlen(separator));
        Add(out, size, &at, &digits[i], 1);
    }
    out[at] = 0;
}

void FeText_Tenths(char *out, int size, unsigned tenths)
{
    snprintf(out, (size_t)size, "%u%s%u", tenths / 10, FeText(TX_FORMAT_DECIMAL), tenths % 10);
}

const char *FeText_Capitals(char *out, size_t size, const char *word)
{
    size_t n = 0;

    for (const unsigned char *c = (const unsigned char *)word; *c != 0 && n + 2 < size; c++)
    {
        if (*c == 0xc3 && c[1] == 0x9f)
            out[n++] = 'S', out[n++] = 'S', c++;
        else if (*c == 0xc3 && c[1] != 0)
        {
            c++, out[n++] = (char)0xc3;
            out[n++] = (char)(*c >= 0xa0 && *c <= 0xbe && *c != 0xb7 ? *c - 0x20 : *c);
        }
        else
            out[n++] = (char)(*c >= 'a' && *c <= 'z' ? *c - 0x20 : *c);
    }
    out[n] = 0;
    return out;
}
