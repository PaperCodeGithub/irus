#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/utils/formatter.h"
#include "core/utils/formatter_config.h"

/* Live settings; defaults are listed in formatter_config.h. */
IRUSFormatterConfig irus_format_config =
{
#define X(name, def) .name = def,
    IRUS_FORMAT_BOOLS(X)
    IRUS_FORMAT_INTS(X)
    IRUS_FORMAT_STRINGS(X)
#undef X
};

#define CFG irus_format_config

#define MAX_DEPTH 16
#define MAX_PENDING_SIZE (1024 * 1024)

typedef struct { char *data; size_t len, cap; int oom; unsigned char depth[4]; } Buf;

struct IRUSFormatter
{
    IRUSFormatCallback callback;
    void *context;
    Buf pending;      /* current unfinished line, already sanitized */
    Buf out;          /* reused output buffer */
    Buf table;        /* rows held until the table ends */
    size_t done;      /* bytes of the current line already printed */
    size_t scan;      /* where the safe-point scan resumes */
    char fence;
    size_t fence_len;
    int in_math;
    char lang[16];    /* language of the open code block */
    int comment;      /* inside a block comment in that code */
    char env[16];     /* open bare \begin{env}, if any */
    int esc;          /* terminal escape state, survives chunk splits */
    int failed;
};

/* ---------- Buffer utilities ---------- */

static int reserve(Buf *b, size_t needed)
{
    if (b->oom) return -1;
    if (needed <= b->cap) return 0;

    size_t cap = b->cap ? b->cap : 256;
    while (cap < needed)
    {
        if (cap > SIZE_MAX / 2) { cap = needed; break; }
        cap *= 2;
    }

    char *p = realloc(b->data, cap);
    if (!p) { b->oom = 1; return -1; }

    b->data = p;
    b->cap = cap;
    return 0;
}

static int put(Buf *b, const char *s, size_t n)
{
    if (b->oom || n > SIZE_MAX - b->len - 1) return -1;
    if (reserve(b, b->len + n + 1) != 0) return -1;

    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 0;
}

static int puts_(Buf *b, const char *s) { return put(b, s, strlen(s)); }

static void reset(Buf *b)
{
    b->len = 0;
    if (b->data) b->data[0] = '\0';
}

static void destroy(Buf *b)
{
    free(b->data);
    memset(b, 0, sizeof(*b));
}

/* ---------- ANSI styles ---------- */

/* Emits a color/style sequence; returns 1 if anything was written. */
static int sgr(Buf *b, const char *params)
{
    if (!CFG.ansi || !*params) return 0;
    puts_(b, "\x1b[");
    puts_(b, params);
    puts_(b, "m");
    return 1;
}

enum { BOLD, ITALIC, UNDERLINE, STRIKE };

/* Counts nesting so an inner "off" never cancels an outer style. */
static void style(Buf *b, int id, int on)
{
    static const char *ON[]  = {"1", "3", "4", "9"};
    static const char *OFF[] = {"22", "23", "24", "29"};
    const int enabled[] = {CFG.bold, CFG.italic, CFG.underline, CFG.strikethrough};

    if (on) { if (!b->depth[id]++ && enabled[id]) sgr(b, ON[id]); }
    else if (!--b->depth[id] && enabled[id]) sgr(b, OFF[id]);
}

static void styles(Buf *b, char mark, size_t k, int on)
{
    if (mark == '~') { style(b, STRIKE, on); return; }
    if (k & 2) style(b, BOLD, on);
    if (k & 1) style(b, ITALIC, on);
}

static const struct { const char *open, *close; int id; } TAGS[] =
{
    {"<u>","</u>",UNDERLINE}, {"<b>","</b>",BOLD}, {"<i>","</i>",ITALIC},
    {"<strong>","</strong>",BOLD}, {"<em>","</em>",ITALIC}
};

#define TAG_COUNT (sizeof TAGS / sizeof *TAGS)

/* ---------- General utilities ---------- */

static int is_word(char c) { return isalnum((unsigned char)c); }
static int is_space(char c) { return c == ' ' || c == '\t' || c == '\n'; }

static size_t run_length(const char *s, size_t n, size_t i)
{
    size_t j = i;
    while (j < n && s[j] == s[i]) j++;
    return j - i;
}

static size_t find(const char *s, size_t n, size_t from, const char *needle)
{
    size_t k = strlen(needle);
    for (size_t i = from; i + k <= n; i++)
        if (memcmp(s + i, needle, k) == 0) return i;
    return n;
}

static size_t match(const char *s, size_t n, size_t i, char open, char close)
{
    int level = 0;
    for (; i < n; i++)
    {
        if (s[i] == '\\') { i++; continue; }
        if (s[i] == open) level++;
        else if (s[i] == close && --level == 0) return i;
    }
    return n;
}

/* ---------- LaTeX conversion ---------- */

static const struct { const char *name, *out; } SYMBOLS[] =
{
    {"alpha","α"}, {"beta","β"}, {"gamma","γ"}, {"delta","δ"},
    {"epsilon","ε"}, {"theta","θ"}, {"lambda","λ"}, {"mu","μ"},
    {"pi","π"}, {"rho","ρ"}, {"sigma","σ"}, {"tau","τ"},
    {"phi","φ"}, {"omega","ω"}, {"Delta","Δ"}, {"Sigma","Σ"},
    {"Omega","Ω"}, {"Gamma","Γ"}, {"Theta","Θ"}, {"Phi","Φ"},
    {"int","∫"}, {"oint","∮"}, {"sum","Σ"}, {"prod","∏"},
    {"partial","∂"}, {"nabla","∇"}, {"infty","∞"}, {"cdot","·"},
    {"times","×"}, {"div","÷"}, {"pm","±"}, {"mp","∓"},
    {"leq","≤"}, {"le","≤"}, {"geq","≥"}, {"ge","≥"},
    {"neq","≠"}, {"ne","≠"}, {"approx","≈"}, {"equiv","≡"},
    {"propto","∝"}, {"to","→"}, {"rightarrow","→"}, {"leftarrow","←"},
    {"Rightarrow","⇒"}, {"implies","⇒"}, {"iff","⇔"}, {"in","∈"},
    {"notin","∉"}, {"subset","⊂"}, {"cup","∪"}, {"cap","∩"},
    {"forall","∀"}, {"exists","∃"}, {"circ","°"}, {"ldots","..."},
    {"cdots","..."}, {"dots","..."}, {"quad"," "}, {"qquad","  "}
};

static void math(Buf *b, const char *s, size_t n, int depth);

static void next_arg(const char *s, size_t n, size_t *i,
                     const char **arg, size_t *len)
{
    while (*i < n && is_space(s[*i])) (*i)++;

    size_t start = *i;
    if (start >= n) { *arg = s + n; *len = 0; return; }

    size_t end = start + 1;

    if (s[start] == '{')
    {
        end = match(s, n, start, '{', '}');
        if (end == n)
        {
            *arg = s + start; *len = n - start; *i = n;
            return;
        }
        *arg = s + start + 1;
        *len = end - start - 1;
        *i = end + 1;
        return;
    }

    if (s[start] == '\\')
    {
        while (end < n && isalpha((unsigned char)s[end])) end++;
        if (end == start + 1 && end < n) end++;
    }
    else
    {
        while (end < n && ((unsigned char)s[end] & 0xC0) == 0x80) end++;
    }

    *arg = s + start;
    *len = end - start;
    *i = end;
}

static void group(Buf *b, const char *s, size_t n, int depth)
{
    Buf temp = {0};
    math(&temp, s, n, depth + 1);

    int simple = 1;
    for (size_t i = 0; i < temp.len; i++)
    {
        unsigned char c = temp.data[i];
        if (!isalnum(c) && c != '.' && c < 128) simple = 0;
    }

    if (!simple) puts_(b, "(");
    if (temp.data) put(b, temp.data, temp.len);
    if (!simple) puts_(b, ")");

    b->oom |= temp.oom;
    destroy(&temp);
}

static void math(Buf *b, const char *s, size_t n, int depth)
{
    if (depth > MAX_DEPTH) { put(b, s, n); return; }

    size_t i = 0, len;
    const char *arg;

    while (i < n)
    {
        char c = s[i];

        if (c == '{')
        {
            next_arg(s, n, &i, &arg, &len);
            math(b, arg, len, depth + 1);
        }
        else if (c == '}') i++;
        else if (c == '^' || c == '_')
        {
            i++;
            next_arg(s, n, &i, &arg, &len);

            if (c == '^' && len == 5 && !memcmp(arg, "\\circ", 5))
            {
                puts_(b, "°");
                continue;
            }
            put(b, &c, 1);
            group(b, arg, len, depth);
        }
        else if (c == '&')
        {
            /* alignment marker: never double an existing space */
            if (b->len && b->data[b->len - 1] != ' ' &&
                i + 1 < n && s[i + 1] != ' ') puts_(b, " ");
            i++;
        }
        else if (c != '\\') { put(b, &c, 1); i++; }
        else
        {
            size_t start = ++i;
            while (i < n && isalpha((unsigned char)s[i])) i++;

            size_t k = i - start;
            const char *cmd = s + start;

#define IS(x) (k == sizeof(x) - 1 && !memcmp(cmd, x, k))

            if (k == 0)
            {
                if (i >= n) break;
                char e = s[i++];

                if (e == ',' || e == ';' || e == ':' || e == ' ') puts_(b, " ");
                else if (e == '\\')
                {
                    while (b->len && b->data[b->len - 1] == ' ') b->len--;
                    puts_(b, "\n");
                    while (i < n && is_space(s[i])) i++;
                }
                else if (e != '!') put(b, &e, 1);
            }
            else if (IS("frac") || IS("dfrac") || IS("tfrac"))
            {
                next_arg(s, n, &i, &arg, &len);
                group(b, arg, len, depth);
                puts_(b, "/");
                next_arg(s, n, &i, &arg, &len);
                group(b, arg, len, depth);
            }
            else if (IS("sqrt"))
            {
                if (i < n && s[i] == '[')
                {
                    size_t e = match(s, n, i, '[', ']');
                    if (e < n)
                    {
                        math(b, s + i + 1, e - i - 1, depth + 1);
                        i = e + 1;
                    }
                }
                puts_(b, "√");
                next_arg(s, n, &i, &arg, &len);
                group(b, arg, len, depth);
            }
            else if (IS("text") || IS("mathrm") || IS("mathbf") ||
                     IS("mathit") || IS("boxed") || IS("mathbb") ||
                     IS("operatorname"))
            {
                next_arg(s, n, &i, &arg, &len);
                if (IS("text")) put(b, arg, len);
                else math(b, arg, len, depth + 1);
            }
            else if (IS("vec") || IS("hat") || IS("bar"))
            {
                put(b, cmd, k);
                puts_(b, "(");
                next_arg(s, n, &i, &arg, &len);
                math(b, arg, len, depth + 1);
                puts_(b, ")");
            }
            else if (IS("begin") || IS("end"))
            {
                next_arg(s, n, &i, &arg, &len);
            }
            else if (IS("left") || IS("right"))
            {
                if (i < n && s[i] == '.') i++;
            }
            else
            {
                const char *out = NULL;
                for (size_t j = 0; j < sizeof SYMBOLS / sizeof *SYMBOLS; j++)
                {
                    if (strlen(SYMBOLS[j].name) == k &&
                        !memcmp(SYMBOLS[j].name, cmd, k))
                    {
                        out = SYMBOLS[j].out;
                        break;
                    }
                }
                if (out) puts_(b, out);
                else put(b, cmd, k);
            }
#undef IS
        }
    }
}

/* ---------- Code highlighting ---------- */

static const char KEYWORDS[] =
    " if else elif for while do switch case break continue return goto "
    "def class struct enum union typedef import from as include define "
    "int char float double void long short unsigned signed bool size_t "
    "static const extern auto sizeof let var function fn func pub mut use "
    "new delete this self try except catch finally throw raise with yield "
    "lambda async await pass in is not and or True False None true false "
    "null NULL nullptr public private protected package interface type "
    "match impl trait then fi done esac echo export local select where "
    "SELECT FROM WHERE INSERT INTO UPDATE DELETE CREATE TABLE JOIN ON "
    "ORDER GROUP BY AND OR NOT ";

static int in_list(const char *list, const char *w, size_t n)
{
    for (const char *p = list; (p = strchr(p, ' ')) != NULL;)
    {
        p++;
        if (!strncmp(p, w, n) && p[n] == ' ') return 1;
    }
    return 0;
}

static void paint(Buf *b, const char *color, const char *s, size_t n)
{
    int on = CFG.code_highlighting && sgr(b, color);
    put(b, s, n);
    if (on) sgr(b, "39");
}

/* One line of a fenced block. *comment carries an open block comment. */
static void highlight(Buf *b, const char *s, size_t n,
                      const char *lang, int *comment)
{
    if (*lang && in_list(" text txt plaintext output console ", lang, strlen(lang)))
    {
        put(b, s, n);
        return;
    }

    int hash = *lang && in_list(" python py bash sh shell zsh ruby rb yaml yml "
                  "toml make makefile cmake r perl dockerfile ", lang, strlen(lang));
    int dash = *lang && in_list(" sql lua haskell ", lang, strlen(lang));
    int slash = !hash && !dash;
    size_t i = 0;

    while (i < n)
    {
        char c = s[i];
        size_t j = i + 1;

        if (*comment || (slash && c == '/' && i + 1 < n && s[i + 1] == '*'))
        {
            size_t e = find(s, n, *comment ? i : i + 2, "*/");
            *comment = e == n;
            j = e == n ? n : e + 2;
            paint(b, CFG.comment_color, s + i, j - i);
        }
        else if ((slash && c == '/' && i + 1 < n && s[i + 1] == '/') ||
                 (dash && c == '-' && i + 1 < n && s[i + 1] == '-') ||
                 (c == '#' && (hash ? (!i || is_space(s[i - 1]))
                               : (!*lang && i + 1 < n && s[i + 1] == ' '))))
        {
            j = n;
            paint(b, CFG.comment_color, s + i, j - i);
        }
        else if (c == '"' || c == '\'' || c == '`')
        {
            while (j < n && s[j] != c) j += s[j] == '\\' ? 2 : 1;
            if (j < n) { j++; paint(b, CFG.string_color, s + i, j - i); }
            else { j = i + 1; put(b, s + i, 1); }
        }
        else if (isdigit((unsigned char)c))
        {
            while (j < n && (is_word(s[j]) || s[j] == '.' || s[j] == '_')) j++;
            paint(b, CFG.number_color, s + i, j - i);
        }
        else if (is_word(c) || c == '_')
        {
            while (j < n && (is_word(s[j]) || s[j] == '_')) j++;

            if (in_list(KEYWORDS, s + i, j - i)) paint(b, CFG.keyword_color, s + i, j - i);
            else if (j < n && s[j] == '(') paint(b, CFG.function_color, s + i, j - i);
            else put(b, s + i, j - i);
        }
        else put(b, s + i, 1);

        i = j;
    }
}

/* ---------- Inline Markdown ---------- */

static const struct { const char *from, *to; } HTML[] =
{
    {"<br>","\n"}, {"<br/>","\n"}, {"<br />","\n"},
    {"&amp;","&"}, {"&lt;","<"}, {"&gt;",">"},
    {"&quot;","\""}, {"&#39;","'"}, {"&nbsp;"," "}
};

#define HTML_COUNT (sizeof HTML / sizeof *HTML)

/* Returns the end of a backtick span opening at i, or 0 if unclosed. */
static size_t code_end(const char *s, size_t n, size_t i)
{
    size_t t = run_length(s, n, i);
    size_t j = i + t;

    while (j < n && !(s[j] == '`' && run_length(s, n, j) == t)) j++;
    return j < n ? j + t : 0;
}

static size_t closer(const char *s, size_t n, size_t i, char d, size_t k)
{
    while (i < n)
    {
        if (s[i] == '\\') { i += 2; continue; }

        if (s[i] == '`')
        {
            size_t end = code_end(s, n, i);
            i = end ? end : i + run_length(s, n, i);
            continue;
        }

        if (s[i] == d)
        {
            size_t r = run_length(s, n, i);
            if (r == k && i > 0 && !is_space(s[i - 1]) &&
                (i + r >= n || !is_word(s[i + r])))
                return i;
            i += r;
            continue;
        }
        i++;
    }
    return n;
}

static int is_dunder(const char *s, size_t from, size_t to)
{
    for (size_t j = from; j < to; j++)
        if (!is_word(s[j]) && s[j] != '_') return 0;
    return 1;
}

static void inline_md(Buf *b, const char *s, size_t n, int depth)
{
    if (depth > MAX_DEPTH) { put(b, s, n); return; }

    size_t i = 0;

    while (i < n)
    {
        char c = s[i];
        char next = i + 1 < n ? s[i + 1] : '\0';

        if (!CFG.math && c == '\\' && next && strchr("()[]", next))
        {
            put(b, s + i, 2);
            i += 2;
            continue;
        }

        if (CFG.math && c == '\\' && (next == '(' || next == '['))
        {
            size_t e = find(s, n, i + 2, next == '(' ? "\\)" : "\\]");
            if (e < n)
            {
                math(b, s + i + 2, e - i - 2, 0);
                i = e + 2;
                continue;
            }
        }

        if (c == '\\' && next && strchr("\\`*_{}[]()#+-.!$~|>", next))
        {
            put(b, &next, 1);
            i += 2;
            continue;
        }

        if (c == '`')
        {
            size_t t = run_length(s, n, i);
            size_t end = code_end(s, n, i);

            if (end)
            {
                int bg = CFG.inline_code_style && sgr(b, CFG.inline_bg);
                int fg = CFG.inline_code_style && sgr(b, CFG.inline_fg);
                put(b, s + i + t, end - i - 2 * t);
                if (bg) sgr(b, "49");
                if (fg) sgr(b, "39");
                i = end;
            }
            else
            {
                put(b, s + i, t);
                i += t;
            }
            continue;
        }

        if (CFG.links && (c == '[' || (c == '!' && next == '[')))
        {
            size_t a = c == '!' ? i + 1 : i;
            size_t e = match(s, n, a, '[', ']');

            if (e + 1 < n && s[e + 1] == '(')
            {
                size_t q = match(s, n, e + 1, '(', ')');
                if (q < n)
                {
                    const char *url = s + e + 2;
                    size_t ul = q - e - 2, tl = e - a - 1;
                    int same = !tl || (tl == ul && !memcmp(s + a + 1, url, ul));

                    if (!same)
                    {
                        int color = sgr(b, CFG.link_color);
                        style(b, UNDERLINE, 1);
                        inline_md(b, s + a + 1, tl, depth + 1);
                        style(b, UNDERLINE, 0);
                        if (color) sgr(b, "39");
                        puts_(b, " (");
                    }
                    put(b, url, ul);
                    if (!same) puts_(b, ")");
                    i = q + 1;
                    continue;
                }
            }
        }

        if (CFG.math && c == '$')
        {
            if (next == '$')
            {
                size_t e = find(s, n, i + 2, "$$");
                if (e < n)
                {
                    math(b, s + i + 2, e - i - 2, 0);
                    i = e + 2;
                    continue;
                }
            }
            else
            {
                size_t e = find(s, n, i + 1, "$");
                if (e < n && e > i + 1 && !is_space(next) &&
                    !is_space(s[e - 1]) &&
                    (e + 1 >= n || !isdigit((unsigned char)s[e + 1])))
                {
                    math(b, s + i + 1, e - i - 1, 0);
                    i = e + 1;
                    continue;
                }
            }
        }

        if (c == '*' || c == '_' || c == '~')
        {
            size_t k = run_length(s, n, i);

            if (k <= 3 && (c != '~' || k == 2) && i + k < n &&
                !is_space(s[i + k]) && (i == 0 || !is_word(s[i - 1])))
            {
                size_t e = closer(s, n, i + k, c, k);

                if (e < n && !(c == '_' && k == 2 && is_dunder(s, i + k, e)))
                {
                    styles(b, c, k, 1);
                    inline_md(b, s + i + k, e - i - k, depth + 1);
                    styles(b, c, k, 0);
                    i = e + k;
                    continue;
                }
            }
            put(b, s + i, k);
            i += k;
            continue;
        }

        if (c == '<')
        {
            size_t t, e = n, lo = 0, lc = 0;
            for (t = 0; t < TAG_COUNT; t++)
            {
                lo = strlen(TAGS[t].open);
                lc = strlen(TAGS[t].close);
                if (i + lo <= n && !memcmp(s + i, TAGS[t].open, lo)) break;
            }
            if (t < TAG_COUNT) e = find(s, n, i + lo, TAGS[t].close);
            if (e < n)
            {
                style(b, TAGS[t].id, 1);
                inline_md(b, s + i + lo, e - i - lo, depth + 1);
                style(b, TAGS[t].id, 0);
                i = e + lc;
                continue;
            }
        }

        if (c == '<' || c == '&')
        {
            size_t j;
            for (j = 0; j < HTML_COUNT; j++)
            {
                size_t l = strlen(HTML[j].from);
                if (i + l <= n && !memcmp(s + i, HTML[j].from, l))
                {
                    puts_(b, HTML[j].to);
                    i += l;
                    break;
                }
            }
            if (j < HTML_COUNT) continue;
        }

        put(b, &c, 1);
        i++;
    }
}

/* ---------- Safe split points for streaming ---------- */

/*
 * Walks the unfinished line the same way inline_md will and returns the
 * last space where it can be split without changing the output (0 = none).
 * Stops, and later resumes, at anything that is still open.
 */
static size_t safe_cut(const char *s, size_t n, size_t body, size_t *scan)
{
    size_t i = *scan, cut = 0;

    while (i < n)
    {
        char c = s[i];
        char next = i + 1 < n ? s[i + 1] : '\0';

        if (is_space(c))
        {
            if (i > body && !is_space(s[i - 1])) cut = i;
            i++;
        }
        else if (c == '\\')
        {
            if (!next) break;
            if (CFG.math && (next == '(' || next == '['))
            {
                size_t e = find(s, n, i + 2, next == '(' ? "\\)" : "\\]");
                if (e == n) break;
                i = e + 2;
            }
            else i += strchr("\\`*_{}[]()#+-.!$~|>", next) ? 2 : 1;
        }
        else if (c == '`')
        {
            size_t end = code_end(s, n, i);
            if (!end || end >= n) break;
            i = end;
        }
        else if (CFG.links && (c == '[' || (c == '!' && (next == '[' || !next))))
        {
            if (!next && c == '!') break;
            size_t a = c == '!' ? i + 1 : i;
            size_t e = match(s, n, a, '[', ']');
            if (e + 1 >= n) break;

            if (s[e + 1] == '(')
            {
                size_t q = match(s, n, e + 1, '(', ')');
                if (q == n) break;
                i = q + 1;
            }
            else i = a + 1;
        }
        else if (CFG.math && c == '$')
        {
            if (!next) break;
            size_t w = next == '$' ? 2 : 1;
            size_t e = find(s, n, i + w, w == 2 ? "$$" : "$");
            if (e == n || e + w >= n) break;

            if (w == 2) i = e + 2;
            else if (e > i + 1 && !is_space(next) && !is_space(s[e - 1]) &&
                     !isdigit((unsigned char)s[e + 1])) i = e + 1;
            else i++;
        }
        else if (c == '*' || c == '_' || c == '~')
        {
            size_t k = run_length(s, n, i);
            if (i + k >= n) break;

            if (k <= 3 && (c != '~' || k == 2) && !is_space(s[i + k]) &&
                (i == 0 || !is_word(s[i - 1])))
            {
                size_t e = closer(s, n, i + k, c, k);
                if (e == n || e + k >= n) break;

                /* A half-received code span could still hide this closer. */
                size_t j = i + k;
                while (j < e)
                {
                    if (s[j] == '\\') j += 2;
                    else if (s[j] == '`')
                    {
                        size_t end = code_end(s, e, j);
                        if (!end) break;
                        j = end;
                    }
                    else j++;
                }
                if (j < e) break;

                int dunder = c == '_' && k == 2 && is_dunder(s, i + k, e);
                i = dunder ? i + k : e + k;
            }
            else i += k;
        }
        else if (c == '<' || c == '&')
        {
            size_t j, step = 1, t;

            for (t = 0; c == '<' && t < TAG_COUNT; t++)
            {
                size_t l = strlen(TAGS[t].open);
                if (!memcmp(s + i, TAGS[t].open, n - i < l ? n - i : l)) break;
            }
            if (c == '<' && t < TAG_COUNT)
            {
                size_t l = strlen(TAGS[t].open);
                if (n - i < l) break;
                size_t e = find(s, n, i + l, TAGS[t].close);
                if (e == n) break;
                i = e + strlen(TAGS[t].close);
                continue;
            }
            for (j = 0; j < HTML_COUNT; j++)
            {
                size_t l = strlen(HTML[j].from);
                size_t have = n - i < l ? n - i : l;
                if (!memcmp(s + i, HTML[j].from, have))
                {
                    if (have == l) step = l;
                    else step = 0;
                    break;
                }
            }
            if (!step) break;
            i += step;
        }
        else i++;
    }

    *scan = i;
    return cut;
}

/* ---------- Block formatting ---------- */

static int only(const char *s, size_t n, const char *set)
{
    for (size_t i = 0; i < n; i++)
        if (!s[i] || !strchr(set, s[i])) return 0;
    return 1;
}

static int is_rule(const char *s, size_t n)
{
    if (n < 3 || !strchr("-*_", s[0])) return 0;

    size_t marks = 0;
    for (size_t i = 0; i < n; i++)
    {
        if (s[i] == s[0]) marks++;
        else if (!is_space(s[i])) return 0;
    }
    return marks >= 3;
}

static int is_table_divider(const char *s, size_t n)
{
    return only(s, n, "|-: \t") && memchr(s, '-', n) && memchr(s, '|', n);
}

/* Prints indentation, quote bars and bullet, and advances past them. */
static void line_prefix(Buf *out, const char *line, size_t ind,
                        const char **ps, size_t *plen)
{
    const char *s = *ps;
    size_t len = *plen;

    put(out, line, ind);
    int quoted = len && *s == '>';

    while (len && *s == '>')
    {
        puts_(out, CFG.quote_bar);
        puts_(out, " ");
        s++; len--;
        if (len && *s == ' ') { s++; len--; }
    }
    while (quoted && len && (*s == ' ' || *s == '\t')) { put(out, s, 1); s++; len--; }

    if (len > 1 && strchr("-*+", *s) && s[1] == ' ')
    {
        s += 2; len -= 2;

        if (len >= 4 && !memcmp(s, "[ ] ", 4))
        {
            puts_(out, CFG.task_open);
            puts_(out, " ");
            s += 4; len -= 4;
        }
        else if (len >= 4 &&
                 (!memcmp(s, "[x] ", 4) || !memcmp(s, "[X] ", 4)))
        {
            puts_(out, CFG.task_done);
            puts_(out, " ");
            s += 4; len -= 4;
        }
        else { puts_(out, CFG.bullet); puts_(out, " "); }
    }

    *ps = s;
    *plen = len;
}

/* 1 once the start of an unfinished line can no longer change its type. */
static int can_stream(const char *s, size_t len)
{
    if (!len) return 0;

    char c = *s;

    if (c == '|' && CFG.tables) return 0;

    if (c == '`' || c == '~')
    {
        size_t r = run_length(s, len, 0);
        if (r >= 3 || r == len) return 0;
    }
    if (c == '$' || c == '\\')
    {
        if (len < 2) return 0;
        if (!memcmp(s, "$$", 2) || !memcmp(s, "\\[", 2) ||
            !memcmp(s, "\\]", 2) ||
            !memcmp(s, "\\begin", len < 6 ? len : 6))
            return 0;
    }
    if (strchr("-*_", c))
    {
        const char set[] = { c, ' ', '\t', '\0' };
        if (only(s, len, set)) return 0;
    }
    if (only(s, len, "|-: \t")) return 0;

    if (c == '#')
    {
        size_t h = run_length(s, len, 0);
        if (h == len || (h <= 6 && (h >= 2 || s[h] == ' '))) return 0;
    }

    int quoted = *s == '>';

    while (len && *s == '>')
    {
        s++; len--;
        if (len && *s == ' ') { s++; len--; }
    }
    while (quoted && len && (*s == ' ' || *s == '\t')) { s++; len--; }
    if (!len) return 0;

    if (strchr("-*+", *s))
    {
        if (len == 1) return 0;
        if (s[1] == ' ' && len - 2 < 4 &&
            (!memcmp(s + 2, "[ ] ", len - 2) ||
             !memcmp(s + 2, "[x] ", len - 2) ||
             !memcmp(s + 2, "[X] ", len - 2)))
            return 0;
    }
    return 1;
}

static void emit(IRUSFormatter *f)
{
    if (f->out.oom) f->failed = 1;
    else if (f->out.len) f->callback(f->out.data, f->out.len, f->context);
    reset(&f->out);
}

/* ---------- Tables ---------- */

#define MAX_COLS 64

/* Terminal columns used by a rendered cell (approximate for emoji). */
static size_t width(const char *s, size_t n)
{
    size_t w = 0, i = 0;

    while (i < n)
    {
        unsigned char c = (unsigned char)s[i++];

        if (c == 0x1B)
        {
            while (i < n && s[i++] != 'm') {}
            continue;
        }

        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        uint32_t u = extra ? c & (0x3F >> extra) : c;
        while (extra-- && i < n) u = (u << 6) | ((unsigned char)s[i++] & 0x3F);

        if ((u >= 0x300 && u <= 0x36F) || (u >= 0xFE00 && u <= 0xFE0F) ||
            u == 0x200D)
            continue;

        int wide = (u >= 0x1F300 && u <= 0x1FAFF) ||
                   (u >= 0x2E80 && u <= 0xA4CF) ||
                   (u >= 0xAC00 && u <= 0xD7A3) ||
                   (u >= 0xFF00 && u <= 0xFF60) ||
                   u == 0x2705 || u == 0x274C || u == 0x2728 ||
                   u == 0x2B50 || u == 0x26A1 || u == 0x2757;
        w += wide ? 2 : 1;
    }
    return w;
}

/* Renders the cell starting at *i into out and moves past its '|'. */
static void cell(Buf *out, const char *s, size_t n, size_t *i, int last)
{
    size_t a = *i, b = a;

    while (b < n && (s[b] != '|' || last))
    {
        if (s[b] == '\\') b += 2;
        else if (s[b] == '`')
        {
            size_t end = code_end(s, n, b);
            b = end ? end : b + 1;
        }
        else b++;
    }
    if (b > n) b = n;
    *i = b < n ? b + 1 : n;

    while (a < b && is_space(s[a])) a++;
    while (b > a && is_space(s[b - 1])) b--;
    if (last && b > a && s[b - 1] == '|') b--;

    reset(out);
    inline_md(out, s + a, b - a, 0);

    for (size_t j = 0; j < out->len; j++)
        if (out->data[j] == '\n' || out->data[j] == '\t') out->data[j] = ' ';
}

static void flush_table(IRUSFormatter *f)
{
    if (!f->table.len) return;

    const char *t = f->table.data, *end = t + f->table.len;
    size_t wide[MAX_COLS] = {0}, cols = 0;
    Buf c = {0};
    Buf *out = &f->out;
    int header = 0;

    /* Pass 0 measures the columns, pass 1 prints them. */
    for (int pass = 0; pass < 2; pass++)
    {
        size_t row = 0;

        for (const char *p = t; p < end; row++)
        {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            size_t n = (size_t)(nl - p), i = 1, k = 0;

            if (is_table_divider(p, n))
            {
                if (row == 1) header = 1;
                if (pass)
                {
                    for (size_t x = 0; x < cols; x++)
                    {
                        if (x)
                        {
                            puts_(out, CFG.table_horizontal);
                            puts_(out, CFG.table_cross);
                            puts_(out, CFG.table_horizontal);
                        }
                        for (size_t y = 0; y < wide[x]; y++) puts_(out, CFG.table_horizontal);
                    }
                    puts_(out, "\n");
                }
            }
            else
            {
                while (i < n)
                {
                    cell(&c, p, n, &i, k == MAX_COLS - 1);
                    size_t w = width(c.data, c.len);

                    if (!pass)
                    {
                        if (w > wide[k]) wide[k] = w;
                    }
                    else
                    {
                        if (k)
                        {
                            puts_(out, " ");
                            puts_(out, CFG.table_vertical);
                            puts_(out, " ");
                        }
                        if (header && !row) style(out, BOLD, 1);
                        put(out, c.data ? c.data : "", c.len);
                        if (header && !row) style(out, BOLD, 0);
                        while (w++ < wide[k]) puts_(out, " ");
                    }
                    k++;
                }
                if (!pass && k > cols) cols = k;
                if (pass) puts_(out, "\n");
            }
            p = nl + 1;
        }
    }

    if (c.oom) f->failed = 1;
    destroy(&c);
    reset(&f->table);
    emit(f);
}

/* Prints whatever part of the unfinished line is already safe. */
static void stream_partial(IRUSFormatter *f)
{
    if (!CFG.streaming || f->fence || f->in_math || f->env[0] || !f->pending.len) return;

    const char *line = f->pending.data;
    size_t n = f->pending.len, ind = 0;

    while (ind < n && is_space(line[ind])) ind++;

    const char *s = line + ind;
    size_t len = n - ind;

    if (!f->done)
    {
        if (!can_stream(s, len)) return;
        flush_table(f);
    }

    Buf prefix = {0};
    line_prefix(&prefix, line, ind, &s, &len);
    size_t body = (size_t)(s - line);

    if (f->scan < body) f->scan = body;

    size_t cut = safe_cut(line, n, body, &f->scan);

    if (cut > f->done && cut > body)
    {
        size_t from = f->done ? f->done : body;

        if (!f->done && prefix.len) put(&f->out, prefix.data, prefix.len);
        inline_md(&f->out, line + from, cut - from, 0);
        f->done = cut;
        emit(f);
    }

    if (prefix.oom) f->failed = 1;
    destroy(&prefix);
}

static void math_line(IRUSFormatter *f, const char *s, size_t n)
{
    Buf *out = &f->out;
    math(out, s, n, 0);

    size_t i = 0;
    while (out->len && is_space(out->data[out->len - 1])) out->len--;
    while (i < out->len && is_space(out->data[i])) i++;
    if (i == out->len) reset(out);          /* e.g. a bare \begin line */
    else puts_(out, "\n");
    emit(f);
}

/* Models often send \begin{equation} with no $$ around it. */
static int open_env(IRUSFormatter *f, const char *s, size_t n)
{
    static const char *ENVS[] = {"equation", "align", "gather", "multline",
                                 "cases", "matrix", "pmatrix", "bmatrix"};

    if (n < 8 || memcmp(s, "\\begin{", 7)) return 0;

    const char *end = memchr(s + 7, '}', n - 7);
    if (!end) return 0;

    size_t len = (size_t)(end - s - 7);
    size_t base = len && s[6 + len] == '*' ? len - 1 : len;

    for (size_t j = 0; j < sizeof ENVS / sizeof *ENVS; j++)
        if (strlen(ENVS[j]) == base && !memcmp(ENVS[j], s + 7, base) &&
            len < sizeof f->env)
        {
            memcpy(f->env, s + 7, len);
            f->env[len] = '\0';
            return 1;
        }
    return 0;
}

static int closes_env(const IRUSFormatter *f, const char *s, size_t n)
{
    size_t l = strlen(f->env);

    for (size_t i = 0; i + 6 + l <= n; i++)
        if (!memcmp(s + i, "\\end{", 5) && !memcmp(s + i + 5, f->env, l) &&
            s[i + 5 + l] == '}')
            return 1;
    return 0;
}

static void format_line(IRUSFormatter *f, const char *line, size_t n)
{
    Buf *out = &f->out;

    if (f->done)   /* first part already printed: finish the rest */
    {
        while (n > f->done && is_space(line[n - 1])) n--;
        inline_md(out, line + f->done, n - f->done, 0);
        puts_(out, "\n");
        emit(f);
        return;
    }

    size_t ind = 0;
    while (ind < n && is_space(line[ind])) ind++;

    const char *s = line + ind;
    size_t len = n - ind;
    while (len && is_space(s[len - 1])) len--;

    size_t ticks = len && (*s == '`' || *s == '~') ? run_length(s, len, 0) : 0;

    if (CFG.tables && !f->fence && !f->in_math && !f->env[0] && len && *s == '|')
    {
        if (f->table.len + len >= MAX_PENDING_SIZE ||
            put(&f->table, s, len) != 0 || put(&f->table, "\n", 1) != 0)
            f->failed = 1;
        return;
    }
    flush_table(f);

    if (f->fence)
    {
        if (len && *s == f->fence && ticks >= f->fence_len && ticks == len)
            f->fence = 0;
        else
        {
            int bg = CFG.line_highlight && sgr(out, CFG.code_bg);
            for (int k = 0; k < CFG.code_indent && k < 32; k++) puts_(out, " ");
            highlight(out, line, n, f->lang, &f->comment);
            if (bg) puts_(out, "\x1b[K\x1b[0m");   /* K: fill the row */
            puts_(out, "\n");
        }
        emit(f);
        return;
    }

    if (!len)
    {
        f->in_math = 0;          /* never let unclosed math eat the reply */
        f->env[0] = '\0';
        puts_(out, "\n");
        emit(f);
        return;
    }

    if (f->env[0])
    {
        int closed = closes_env(f, s, len);
        math_line(f, s, len);
        if (closed) f->env[0] = '\0';
        return;
    }

    int open = CFG.math && len >= 2 && (!memcmp(s, "$$", 2) || !memcmp(s, "\\[", 2));
    int close = CFG.math && len >= 2 && (!memcmp(s + len - 2, "$$", 2) ||
                             !memcmp(s + len - 2, "\\]", 2));

    if (f->in_math)
    {
        if (close) { f->in_math = 0; len -= 2; }
        math_line(f, s, len);
        return;
    }

    if (len == 2 && (open || close))        /* lone $$, \[ or \] */
    {
        f->in_math = 1;
        return;
    }

    /* "$$x = 1" opened here and closed on a later line */
    if (open && find(s, len, 2, *s == '$' ? "$$" : "\\]") == len)
    {
        f->in_math = 1;
        math_line(f, s + 2, len - 2);
        return;
    }

    if (CFG.math && open_env(f, s, len))
    {
        int closed = closes_env(f, s, len);
        math_line(f, s, len);
        if (closed) f->env[0] = '\0';
        return;
    }

    if (ticks >= 3 && (*s == '~' || !memchr(s + ticks, '`', len - ticks)))
    {
        f->fence = *s;
        f->fence_len = ticks;
        f->comment = 0;

        size_t a = ticks, l = 0;
        while (a < len && is_space(s[a])) a++;
        while (a < len && !is_space(s[a]) && s[a] != '{' &&
               l + 1 < sizeof f->lang)
            f->lang[l++] = (char)tolower((unsigned char)s[a++]);
        f->lang[l] = '\0';
        return;
    }

    if (is_rule(s, len))
    {
        for (int k = 0; k < CFG.rule_width && k < 500; k++) puts_(out, CFG.rule_char);
    }
    else if (is_table_divider(s, len)) return;
    else
    {
        size_t h = *s == '#' ? run_length(s, len, 0) : 0;

        if (h >= 1 && h <= 6 && h < len && (h >= 2 || s[h] == ' '))
        {
            while (h < len && s[h] == ' ') h++;

            size_t end = len;
            while (end > h && s[end - 1] == '#') end--;
            if (end < len && end > h && s[end - 1] != ' ') end = len;
            while (end > h && s[end - 1] == ' ') end--;

            int color = sgr(out, CFG.heading_color);
            if (CFG.headings_bold) style(out, BOLD, 1);
            if (CFG.headings_underline) style(out, UNDERLINE, 1);
            inline_md(out, s + h, end - h, 0);
            if (CFG.headings_underline) style(out, UNDERLINE, 0);
            if (CFG.headings_bold) style(out, BOLD, 0);
            if (color) sgr(out, "39");
        }
        else
        {
            line_prefix(out, line, ind, &s, &len);
            inline_md(out, s, len, 0);
        }
    }

    puts_(out, "\n");
    emit(f);
}

static void end_line(IRUSFormatter *f)
{
    format_line(f, f->pending.data ? f->pending.data : "", f->pending.len);
    reset(&f->pending);
    f->done = f->scan = 0;
}

/* ---------- Streaming formatter API ---------- */

IRUSFormatter *formatter_create(IRUSFormatCallback callback, void *context)
{
    if (!callback) return NULL;

    IRUSFormatter *f = calloc(1, sizeof(*f));
    if (!f) return NULL;

    f->callback = callback;
    f->context = context;
    return f;
}

int formatter_write(IRUSFormatter *f, const char *chunk, size_t length)
{
    if (!f || !chunk || f->failed) return -1;

    for (size_t i = 0; i < length && !f->failed; i++)
    {
        unsigned char c = (unsigned char)chunk[i];

        /* Terminal sanitization */
        if (f->esc == 1)
        {
            f->esc = c == '[' ? 2 : 0;
            if (f->esc) continue;
        }
        else if (f->esc == 2 && c != '\n')
        {
            if (c >= 0x40 && c <= 0x7E) f->esc = 0;
            continue;
        }

        if (c == 0x1B) { f->esc = 1; continue; }

        if (c == '\n')
        {
            f->esc = 0;
            end_line(f);
        }
        else if ((c >= 32 && c != 127) || c == '\t')
        {
            if (f->pending.len >= MAX_PENDING_SIZE ||
                put(&f->pending, chunk + i, 1) != 0)
                f->failed = 1;
        }
    }

    if (!f->failed) stream_partial(f);

    return f->failed ? -1 : 0;
}

int formatter_finish(IRUSFormatter *f)
{
    if (!f || f->failed) return -1;
    if (f->pending.len) end_line(f);
    flush_table(f);
    return f->failed ? -1 : 0;
}

void formatter_destroy(IRUSFormatter *f)
{
    if (!f) return;
    destroy(&f->pending);
    destroy(&f->out);
    destroy(&f->table);
    free(f);
}

/* ---------- Backward-compatible complete formatter ---------- */

static void collect_output(const char *output, size_t length, void *context)
{
    put(context, output, length);
}

char *format_llm_output(const char *raw)
{
    if (!raw) return NULL;

    Buf output = {0};
    IRUSFormatter *f = formatter_create(collect_output, &output);
    if (!f) return NULL;

    int result = formatter_write(f, raw, strlen(raw));
    if (result == 0) result = formatter_finish(f);
    formatter_destroy(f);

    if (result != 0 || output.oom)
    {
        destroy(&output);
        return NULL;
    }
    return output.data ? output.data : calloc(1, 1);
}

/* ---------- Configuration ---------- */

static int parse_bool(const char *v, int *out)
{
    if (!strcmp(v, "true") || !strcmp(v, "1")) *out = 1;
    else if (!strcmp(v, "false") || !strcmp(v, "0")) *out = 0;
    else return -1;
    return 0;
}

static int parse_int(const char *v, int *out)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (!*v || *end || n < 0 || n > 500) return -1;
    *out = (int)n;
    return 0;
}

static int parse_string(const char *key, const char *v, char *out)
{
    size_t n = strlen(v);
    int color = strstr(key, "_color") || strstr(key, "_bg") || strstr(key, "_fg");

    if (n >= IRUS_FORMAT_VALUE_SIZE) return -1;

    for (size_t i = 0; i < n; i++)
    {
        unsigned char c = (unsigned char)v[i];
        /* never let a config file inject terminal escape sequences */
        if (c < 32 || c == 127 || (color && !isdigit(c) && c != ';')) return -1;
    }
    memcpy(out, v, n + 1);
    return 0;
}

int formatter_config_set(const char *key, const char *value)
{
    if (!key || !value) return -1;

#define X(name, def) if (!strcmp(key, #name)) return parse_bool(value, &CFG.name);
    IRUS_FORMAT_BOOLS(X)
#undef X
#define X(name, def) if (!strcmp(key, #name)) return parse_int(value, &CFG.name);
    IRUS_FORMAT_INTS(X)
#undef X
#define X(name, def) if (!strcmp(key, #name)) return parse_string(key, value, CFG.name);
    IRUS_FORMAT_STRINGS(X)
#undef X
    return -1;
}

/* Small JSON reader: applies the "formatter" object, skips everything else. */

static void json_space(const char **p)
{
    while (**p && isspace((unsigned char)**p)) (*p)++;
}

/* Reads a string; anything past cap-1 is dropped and reported via *cut. */
static int json_string(const char **p, char *out, size_t cap, int *cut)
{
    size_t n = 0;
    if (*(*p)++ != '"') return -1;
    *cut = 0;

    while (**p != '"')
    {
        unsigned u = (unsigned char)*(*p)++;
        char bytes[3];
        size_t len = 1;

        if (!u) return -1;
        bytes[0] = (char)u;

        if (u == '\\')
        {
            char e = *(*p)++;
            if (e == '"' || e == '\\' || e == '/') bytes[0] = e;
            else if (e == 'n') bytes[0] = '\n';
            else if (e == 't') bytes[0] = '\t';
            else if (e == 'r') bytes[0] = '\r';
            else if (e == 'b') bytes[0] = '\b';
            else if (e == 'f') bytes[0] = '\f';
            else if (e == 'u')
            {
                char hex[5] = {0};
                for (int i = 0; i < 4; i++)
                {
                    if (!isxdigit((unsigned char)**p)) return -1;
                    hex[i] = *(*p)++;
                }
                u = (unsigned)strtoul(hex, NULL, 16);
                if (!u) { bytes[0] = 1; }          /* rejected later */
                else if (u < 0x80) bytes[0] = (char)u;
                else if (u < 0x800)
                {
                    len = 2;
                    bytes[0] = (char)(0xC0 | (u >> 6));
                    bytes[1] = (char)(0x80 | (u & 0x3F));
                }
                else
                {
                    len = 3;
                    bytes[0] = (char)(0xE0 | (u >> 12));
                    bytes[1] = (char)(0x80 | ((u >> 6) & 0x3F));
                    bytes[2] = (char)(0x80 | (u & 0x3F));
                }
            }
            else return -1;
        }

        if (n + len < cap) { memcpy(out + n, bytes, len); n += len; }
        else *cut = 1;
    }

    (*p)++;
    out[n] = '\0';
    return 0;
}

/* Parses one value. With apply set, the members of this object are settings. */
static int json_value(const char **p, const char *key, int apply,
                      int depth, int *bad)
{
    char text[128];
    int cut = 0;

    json_space(p);
    if (depth > MAX_DEPTH) return -1;

    if (**p == '{' || **p == '[')
    {
        char open = *(*p)++, close = open == '{' ? '}' : ']';
        json_space(p);
        if (**p == close) { (*p)++; return 0; }

        for (;;)
        {
            char name[64] = "";

            if (open == '{')
            {
                json_space(p);
                if (json_string(p, name, sizeof name, &cut)) return -1;
                json_space(p);
                if (*(*p)++ != ':') return -1;
            }

            int settings = depth == 0 && !strcmp(name, "formatter");
            json_space(p);

            if (apply && (**p == '{' || **p == '[')) (*bad)++;
            if (json_value(p, apply && open == '{' ? name : NULL,
                           settings, depth + 1, bad))
                return -1;

            json_space(p);
            char c = *(*p)++;
            if (c == close) return 0;
            if (c != ',') return -1;
        }
    }

    if (**p == '"')
    {
        if (json_string(p, text, sizeof text, &cut)) return -1;
    }
    else                                   /* number, true, false, null */
    {
        size_t n = strcspn(*p, ",}] \t\r\n");
        if (!n || n >= sizeof text) return -1;
        memcpy(text, *p, n);
        text[n] = '\0';
        *p += n;

        char *end;
        (void)strtod(text, &end);
        if (strcmp(text, "true") && strcmp(text, "false") &&
            strcmp(text, "null") && *end)
            return -1;
    }

    if (key && (cut || formatter_config_set(key, text) != 0)) (*bad)++;
    return 0;
}

int formatter_config_load(const char *path)
{
    FILE *file = path ? fopen(path, "rb") : NULL;
    if (!file) return -1;

    static const size_t CAP = 64 * 1024;
    char *data = malloc(CAP);
    size_t n = data ? fread(data, 1, CAP, file) : 0;
    int readable = data && !ferror(file) && n < CAP;
    fclose(file);

    if (!readable) { free(data); return -1; }
    data[n] = '\0';

    IRUSFormatterConfig before = CFG;
    const char *p = data;
    int bad = 0;
    int result = json_value(&p, NULL, 0, 0, &bad);

    json_space(&p);
    if (result || *p)        /* broken JSON: keep the old settings */
    {
        CFG = before;
        bad = -1;
    }

    free(data);
    return bad;
}