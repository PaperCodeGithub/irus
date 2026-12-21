
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "core/utils/formatter.h"

#define MAX_DEPTH 16
#define MAX_PENDING_SIZE (1024 * 1024)

typedef struct
{
    char *data;
    size_t len;
    size_t cap;
    int oom;
} Buf;

struct IRUSFormatter
{
    IRUSFormatCallback callback;
    void *context;

    Buf pending;

    char fence;
    size_t fence_len;

    int in_math;
    int failed;
};


/* ---------- Buffer utilities ---------- */

static int reserve(Buf *b, size_t needed)
{
    if (b->oom)
        return -1;

    if (needed <= b->cap)
        return 0;

    size_t cap = b->cap ? b->cap : 256;

    while (cap < needed)
    {
        if (cap > SIZE_MAX / 2)
        {
            cap = needed;
            break;
        }

        cap *= 2;
    }

    char *p = realloc(b->data, cap);

    if (!p)
    {
        b->oom = 1;
        return -1;
    }

    b->data = p;
    b->cap = cap;

    return 0;
}


static int put(Buf *b, const char *s, size_t n)
{
    if (b->oom || n > SIZE_MAX - b->len - 1)
        return -1;

    if (reserve(b, b->len + n + 1) != 0)
        return -1;

    memcpy(b->data + b->len, s, n);

    b->len += n;
    b->data[b->len] = '\0';

    return 0;
}


static int puts_(Buf *b, const char *s)
{
    return put(b, s, strlen(s));
}


static void reset(Buf *b)
{
    b->len = 0;

    if (b->data)
        b->data[0] = '\0';
}


static void destroy(Buf *b)
{
    free(b->data);
    memset(b, 0, sizeof(*b));
}


/* ---------- General utilities ---------- */

static int is_word(char c)
{
    return isalnum((unsigned char)c);
}


static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n';
}


static size_t run_length(
    const char *s,
    size_t n,
    size_t i
)
{
    size_t j = i;

    while (j < n && s[j] == s[i])
        j++;

    return j - i;
}


static size_t find(
    const char *s,
    size_t n,
    size_t from,
    const char *needle
)
{
    size_t k = strlen(needle);

    for (size_t i = from; i + k <= n; i++)
    {
        if (memcmp(s + i, needle, k) == 0)
            return i;
    }

    return n;
}


static size_t match(
    const char *s,
    size_t n,
    size_t i,
    char open,
    char close
)
{
    int level = 0;

    for (; i < n; i++)
    {
        if (s[i] == '\\')
        {
            i++;
            continue;
        }

        if (s[i] == open)
            level++;
        else if (s[i] == close && --level == 0)
            return i;
    }

    return n;
}


/* ---------- LaTeX conversion ---------- */

static const struct
{
    const char *name;
    const char *out;
} SYMBOLS[] =
{
    {"alpha","α"}, {"beta","β"}, {"gamma","γ"},
    {"delta","δ"}, {"epsilon","ε"}, {"theta","θ"},
    {"lambda","λ"}, {"mu","μ"}, {"pi","π"},
    {"rho","ρ"}, {"sigma","σ"}, {"tau","τ"},
    {"phi","φ"}, {"omega","ω"}, {"Delta","Δ"},
    {"Sigma","Σ"}, {"Omega","Ω"}, {"Gamma","Γ"},
    {"Theta","Θ"}, {"Phi","Φ"}, {"int","∫"},
    {"oint","∮"}, {"sum","Σ"}, {"prod","∏"},
    {"partial","∂"}, {"nabla","∇"}, {"infty","∞"},
    {"cdot","·"}, {"times","×"}, {"div","÷"},
    {"pm","±"}, {"mp","∓"}, {"leq","≤"},
    {"le","≤"}, {"geq","≥"}, {"ge","≥"},
    {"neq","≠"}, {"ne","≠"}, {"approx","≈"},
    {"equiv","≡"}, {"propto","∝"}, {"to","→"},
    {"rightarrow","→"}, {"leftarrow","←"},
    {"Rightarrow","⇒"}, {"implies","⇒"},
    {"iff","⇔"}, {"in","∈"}, {"notin","∉"},
    {"subset","⊂"}, {"cup","∪"}, {"cap","∩"},
    {"forall","∀"}, {"exists","∃"}, {"circ","°"},
    {"ldots","..."}, {"cdots","..."}, {"dots","..."},
    {"quad"," "}, {"qquad","  "}
};


static void math(Buf *b, const char *s, size_t n, int depth);


static void next_arg(
    const char *s,
    size_t n,
    size_t *i,
    const char **arg,
    size_t *len
)
{
    while (*i < n && is_space(s[*i]))
        (*i)++;

    size_t start = *i;

    if (start >= n)
    {
        *arg = s + n;
        *len = 0;
        return;
    }

    size_t end = start + 1;

    if (s[start] == '{')
    {
        end = match(s, n, start, '{', '}');

        if (end == n)
        {
            *arg = s + start;
            *len = n - start;
            *i = n;
            return;
        }

        *arg = s + start + 1;
        *len = end - start - 1;
        *i = end + 1;

        return;
    }

    if (s[start] == '\\')
    {
        while (end < n && isalpha((unsigned char)s[end]))
            end++;

        if (end == start + 1 && end < n)
            end++;
    }
    else
    {
        while (end < n &&
               ((unsigned char)s[end] & 0xC0) == 0x80)
            end++;
    }

    *arg = s + start;
    *len = end - start;
    *i = end;
}


static void group(
    Buf *b,
    const char *s,
    size_t n,
    int depth
)
{
    Buf temp = {0};

    math(&temp, s, n, depth + 1);

    int simple = 1;

    for (size_t i = 0; i < temp.len; i++)
    {
        unsigned char c = temp.data[i];

        if (!isalnum(c) && c != '.' && c < 128)
            simple = 0;
    }

    if (!simple)
        puts_(b, "(");

    if (temp.data)
        put(b, temp.data, temp.len);

    if (!simple)
        puts_(b, ")");

    b->oom |= temp.oom;

    destroy(&temp);
}


static void math(Buf *b, const char *s, size_t n, int depth)
{
    if (depth > MAX_DEPTH)
    {
        put(b, s, n);
        return;
    }

    size_t i = 0;
    size_t len;
    const char *arg;

    while (i < n)
    {
        char c = s[i];

        if (c == '{')
        {
            next_arg(s, n, &i, &arg, &len);
            math(b, arg, len, depth + 1);
        }
        else if (c == '}')
        {
            i++;
        }
        else if (c == '^' || c == '_')
        {
            i++;

            next_arg(s, n, &i, &arg, &len);

            if (c == '^' && len == 5 &&
                !memcmp(arg, "\\circ", 5))
            {
                puts_(b, "°");
                continue;
            }

            put(b, &c, 1);
            group(b, arg, len, depth);
        }
        else if (c == '&')
        {
            puts_(b, " ");
            i++;
        }
        else if (c != '\\')
        {
            put(b, &c, 1);
            i++;
        }
        else
        {
            size_t start = ++i;

            while (i < n && isalpha((unsigned char)s[i]))
                i++;

            size_t k = i - start;
            const char *cmd = s + start;

#define IS(x) (k == sizeof(x) - 1 && !memcmp(cmd, x, k))

            if (k == 0)
            {
                if (i >= n)
                    break;

                char e = s[i++];

                if (e == ',' || e == ';' || e == ':' || e == ' ')
                    puts_(b, " ");
                else if (e == '\\')
                    puts_(b, "; ");
                else if (e != '!')
                    put(b, &e, 1);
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
            else if (
                IS("text") || IS("mathrm") || IS("mathbf") ||
                IS("mathit") || IS("boxed") || IS("mathbb") ||
                IS("operatorname")
            )
            {
                next_arg(s, n, &i, &arg, &len);

                if (IS("text"))
                    put(b, arg, len);
                else
                    math(b, arg, len, depth + 1);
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
                if (i < n && s[i] == '.')
                    i++;
            }
            else
            {
                const char *out = NULL;

                for (size_t j = 0;
                     j < sizeof SYMBOLS / sizeof *SYMBOLS;
                     j++)
                {
                    if (strlen(SYMBOLS[j].name) == k &&
                        !memcmp(SYMBOLS[j].name, cmd, k))
                    {
                        out = SYMBOLS[j].out;
                        break;
                    }
                }

                if (out)
                    puts_(b, out);
                else
                    put(b, cmd, k);
            }

#undef IS
        }
    }
}


/* ---------- Inline Markdown ---------- */

static const struct
{
    const char *from;
    const char *to;
} HTML[] =
{
    {"<br>","\n"}, {"<br/>","\n"}, {"<br />","\n"},
    {"&amp;","&"}, {"&lt;","<"}, {"&gt;",">"},
    {"&quot;","\""}, {"&#39;","'"}, {"&nbsp;"," "}
};


static size_t closer(
    const char *s,
    size_t n,
    size_t i,
    char d,
    size_t k
)
{
    while (i < n)
    {
        if (s[i] == '\\')
        {
            i += 2;
            continue;
        }

        if (s[i] == '`')
        {
            size_t t = run_length(s, n, i);
            size_t j = i + t;

            while (j < n &&
                   !(s[j] == '`' && run_length(s, n, j) == t))
                j++;

            i = j < n ? j + t : i + t;
            continue;
        }

        if (s[i] == d)
        {
            size_t r = run_length(s, n, i);

            if (r == k &&
                i > 0 &&
                !is_space(s[i - 1]) &&
                (i + r >= n || !is_word(s[i + r])))
                return i;

            i += r;
            continue;
        }

        i++;
    }

    return n;
}


static void inline_md(
    Buf *b,
    const char *s,
    size_t n,
    int depth
)
{
    if (depth > MAX_DEPTH)
    {
        put(b, s, n);
        return;
    }

    size_t i = 0;

    while (i < n)
    {
        char c = s[i];
        char next = i + 1 < n ? s[i + 1] : '\0';

        if (c == '\\' && (next == '(' || next == '['))
        {
            size_t e = find(
                s, n, i + 2,
                next == '(' ? "\\)" : "\\]"
            );

            if (e < n)
            {
                math(b, s + i + 2, e - i - 2, 0);
                i = e + 2;
                continue;
            }
        }

        if (c == '\\' && next &&
            strchr("\\`*_{}[]()#+-.!$~|>", next))
        {
            put(b, &next, 1);
            i += 2;
            continue;
        }

        if (c == '`')
        {
            size_t t = run_length(s, n, i);
            size_t j = i + t;

            while (j < n &&
                   !(s[j] == '`' && run_length(s, n, j) == t))
                j++;

            if (j < n)
            {
                put(b, s + i + t, j - i - t);
                i = j + t;
            }
            else
            {
                put(b, s + i, t);
                i += t;
            }

            continue;
        }

        if (c == '$')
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

                if (e < n && e > i + 1 &&
                    !is_space(next) &&
                    !is_space(s[e - 1]) &&
                    (e + 1 >= n ||
                     !isdigit((unsigned char)s[e + 1])))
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

            if (k <= 3 &&
                (c != '~' || k == 2) &&
                i + k < n &&
                !is_space(s[i + k]) &&
                (i == 0 || !is_word(s[i - 1])))
            {
                size_t e = closer(s, n, i + k, c, k);

                int dunder = c == '_' && k == 2;

                for (size_t j = i + k;
                     dunder && j < e && e < n;
                     j++)
                {
                    if (!is_word(s[j]) && s[j] != '_')
                        dunder = 0;
                }

                if (e < n && !dunder)
                {
                    inline_md(
                        b,
                        s + i + k,
                        e - i - k,
                        depth + 1
                    );

                    i = e + k;
                    continue;
                }
            }

            put(b, s + i, k);
            i += k;
            continue;
        }

        if (c == '<' || c == '&')
        {
            size_t j;

            for (j = 0; j < sizeof HTML / sizeof *HTML; j++)
            {
                size_t l = strlen(HTML[j].from);

                if (i + l <= n &&
                    !memcmp(s + i, HTML[j].from, l))
                {
                    puts_(b, HTML[j].to);
                    i += l;
                    break;
                }
            }

            if (j < sizeof HTML / sizeof *HTML)
                continue;
        }

        put(b, &c, 1);
        i++;
    }
}


/* ---------- Terminal sanitization ---------- */

static char *sanitize(const char *raw)
{
    if (!raw)
        return NULL;

    char *out = malloc(strlen(raw) + 1);

    if (!out)
        return NULL;

    char *w = out;

    for (const unsigned char *r = (const unsigned char *)raw;
         *r;
         r++)
    {
        if (*r == 0x1B)
        {
            if (r[1] == '[')
            {
                r += 2;

                while (*r && !(*r >= 0x40 && *r <= 0x7E))
                    r++;

                if (!*r)
                    break;
            }

            continue;
        }

        if ((*r >= 32 && *r != 127) ||
            *r == '\n' || *r == '\t')
            *w++ = (char)*r;
    }

    *w = '\0';

    return out;
}


/* ---------- Block formatting ---------- */

static int is_rule(const char *s, size_t n)
{
    if (n < 3 || !strchr("-*_", s[0]))
        return 0;

    size_t marks = 0;

    for (size_t i = 0; i < n; i++)
    {
        if (s[i] == s[0])
            marks++;
        else if (!is_space(s[i]))
            return 0;
    }

    return marks >= 3;
}


static int is_table_divider(const char *s, size_t n)
{
    int dash = 0;
    int pipe = 0;

    for (size_t i = 0; i < n; i++)
    {
        if (!strchr("|-: \t", s[i]))
            return 0;

        dash |= s[i] == '-';
        pipe |= s[i] == '|';
    }

    return dash && pipe;
}


static void format_line(
    IRUSFormatter *f,
    const char *line,
    size_t n
)
{
    Buf out = {0};

    size_t ind = 0;

    while (ind < n && is_space(line[ind]))
        ind++;

    const char *s = line + ind;
    size_t len = n - ind;

    while (len && is_space(s[len - 1]))
        len--;

    size_t ticks = len &&
        (*s == '`' || *s == '~')
        ? run_length(s, len, 0)
        : 0;

    if (f->fence)
    {
        if (*s == f->fence &&
            ticks >= f->fence_len &&
            ticks == len)
        {
            f->fence = 0;
        }
        else
        {
            puts_(&out, "    ");
            put(&out, line, n);
            puts_(&out, "\n");
        }

        goto emit;
    }

    if (!len)
    {
        puts_(&out, "\n");
        goto emit;
    }

    if (len == 2 &&
        (!memcmp(s, "$$", 2) ||
         !memcmp(s, "\\[", 2) ||
         !memcmp(s, "\\]", 2)))
    {
        f->in_math = !f->in_math;
        goto emit;
    }

    if (ticks >= 3 &&
        (*s == '~' || !memchr(s + ticks, '`', len - ticks)))
    {
        f->fence = *s;
        f->fence_len = ticks;
        goto emit;
    }

    if (f->in_math)
    {
        math(&out, s, len, 0);
    }
    else if (is_rule(s, len))
    {
        puts_(&out, "────────────────────");
    }
    else if (is_table_divider(s, len))
    {
        goto emit;
    }
    else
    {
        size_t h = *s == '#'
            ? run_length(s, len, 0)
            : 0;

        if (h >= 1 && h <= 6 &&
            h < len && s[h] == ' ')
        {
            while (h < len && s[h] == ' ')
                h++;

            size_t end = len;

            while (end > h && s[end - 1] == '#')
                end--;

            if (end < len && end > h &&
                s[end - 1] != ' ')
                end = len;

            while (end > h && s[end - 1] == ' ')
                end--;

            puts_(&out, "=== ");
            inline_md(&out, s + h, end - h, 0);
            puts_(&out, " ===");
        }
        else
        {
            put(&out, line, ind);

            while (len && *s == '>')
            {
                puts_(&out, "│ ");
                s++;
                len--;

                if (len && *s == ' ')
                {
                    s++;
                    len--;
                }
            }

            if (len > 1 &&
                strchr("-*+", *s) &&
                s[1] == ' ')
            {
                s += 2;
                len -= 2;

                if (len >= 4 && !memcmp(s, "[ ] ", 4))
                {
                    puts_(&out, "☐ ");
                    s += 4;
                    len -= 4;
                }
                else if (len >= 4 &&
                         (!memcmp(s, "[x] ", 4) ||
                          !memcmp(s, "[X] ", 4)))
                {
                    puts_(&out, "☑ ");
                    s += 4;
                    len -= 4;
                }
                else
                {
                    puts_(&out, "• ");
                }
            }

            inline_md(&out, s, len, 0);
        }
    }

    puts_(&out, "\n");

emit:
    if (!out.oom && out.len)
        f->callback(out.data, out.len, f->context);
    else if (out.oom)
        f->failed = 1;

    destroy(&out);
}


/* ---------- Streaming formatter API ---------- */

IRUSFormatter *formatter_create(
    IRUSFormatCallback callback,
    void *context
)
{
    if (!callback)
        return NULL;

    IRUSFormatter *f = calloc(1, sizeof(*f));

    if (!f)
        return NULL;

    f->callback = callback;
    f->context = context;

    return f;
}


int formatter_write(
    IRUSFormatter *f,
    const char *chunk,
    size_t length
)
{
    if (!f || !chunk || f->failed)
        return -1;

    if (length > MAX_PENDING_SIZE ||
        f->pending.len > MAX_PENDING_SIZE - length)
    {
        f->failed = 1;
        return -1;
    }

    if (put(&f->pending, chunk, length) != 0)
    {
        f->failed = 1;
        return -1;
    }

    size_t start = 0;

    for (size_t i = 0; i < f->pending.len; i++)
    {
        if (f->pending.data[i] != '\n')
            continue;

        char *line = malloc(i - start + 1);

        if (!line)
        {
            f->failed = 1;
            return -1;
        }

        memcpy(line, f->pending.data + start, i - start);
        line[i - start] = '\0';

        char *clean = sanitize(line);

        free(line);

        if (!clean)
        {
            f->failed = 1;
            return -1;
        }

        format_line(f, clean, strlen(clean));

        free(clean);

        if (f->failed)
            return -1;

        start = i + 1;
    }

    if (start)
    {
        size_t remaining = f->pending.len - start;

        memmove(
            f->pending.data,
            f->pending.data + start,
            remaining
        );

        f->pending.len = remaining;
        f->pending.data[remaining] = '\0';
    }

    return f->failed ? -1 : 0;
}


int formatter_finish(IRUSFormatter *f)
{
    if (!f || f->failed)
        return -1;

    if (f->pending.len)
    {
        char *clean = sanitize(f->pending.data);

        if (!clean)
        {
            f->failed = 1;
            return -1;
        }

        format_line(f, clean, strlen(clean));

        free(clean);
        reset(&f->pending);
    }

    return f->failed ? -1 : 0;
}


void formatter_destroy(IRUSFormatter *f)
{
    if (!f)
        return;

    destroy(&f->pending);
    free(f);
}


/* ---------- Backward-compatible complete formatter ---------- */

typedef struct
{
    Buf output;
} StringContext;


static void collect_output(
    const char *output,
    size_t length,
    void *context
)
{
    StringContext *c = context;
    put(&c->output, output, length);
}


char *format_llm_output(const char *raw)
{
    if (!raw)
        return NULL;

    StringContext context = {0};

    IRUSFormatter *f = formatter_create(
        collect_output,
        &context
    );

    if (!f)
        return NULL;

    int result = formatter_write(f, raw, strlen(raw));

    if (result == 0)
        result = formatter_finish(f);

    formatter_destroy(f);

    if (result != 0 || context.output.oom)
    {
        destroy(&context.output);
        return NULL;
    }

    if (!context.output.data)
    {
        context.output.data = calloc(1, 1);

        if (!context.output.data)
            return NULL;
    }

    return context.output.data;
}
