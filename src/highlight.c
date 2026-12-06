/* --------------------------------------------------------------------------
 * Syntax highlighting of the line being edited at the prompt.
 *
 * isocline calls the highlighter on every change to the line, with the
 * whole line, and keeps the styles it is given by byte position.  The
 * lexer in input.c can't be called here: the interpreter is inside it,
 * waiting for this very line, and it allocates cells and fails on an
 * unfinished token.  So this is a tokenizer of its own, but it decides
 * what a token is by the lexer's own definitions: the characters are
 * decoded as the lexer decodes the console and classified by char.h,
 * and the reserved words and symbols are the tables in input.c.  An
 * unfinished string, character or comment is coloured to the end of the
 * line.
 *
 * Each kind of token has a named style, defined in defineHighlightStyles
 * from the terminal's own palette, so that it suits light and dark
 * themes.  isocline shows no colour when NO_COLOR is set.
 * ------------------------------------------------------------------------*/
#include "prelude.h"
#include "storage.h"
#include "connect.h"
#include "char.h"
#include "highlight.h"
#include <ctype.h>

#define STYLE_KEYWORD "cupid-keyword"
#define STYLE_CONSTRUCTOR "cupid-constructor"
#define STYLE_NUMBER "cupid-number"
#define STYLE_STRING "cupid-string"
#define STYLE_COMMENT "cupid-comment"
#define STYLE_COMMAND "cupid-command"

void defineHighlightStyles(void) {
    ic_style_def(STYLE_KEYWORD, "ansi-magenta");
    ic_style_def(STYLE_CONSTRUCTOR, "ansi-yellow");
    ic_style_def(STYLE_NUMBER, "ansi-cyan");
    ic_style_def(STYLE_STRING, "ansi-green");
    ic_style_def(STYLE_COMMENT, "ansi-darkgray italic");
    ic_style_def(STYLE_COMMAND, "ansi-blue bold");
}

void highlightCommand(ic_highlight_env_t *henv, long from, long count) {
    ic_highlight(henv, from, count, STYLE_COMMAND);
}

/* --------------------------------------------------------------------------
 * Reading the line: s is the line, and positions are byte offsets in it.
 * ------------------------------------------------------------------------*/

/* The character at position i, decoded, or '\0' at the end */
static Char charAt(const char *s, long i) {
    char *p = (char *)s + i;
    return s[i] == '\0' ? '\0' : ExtractChar(p);
}

/* The position of the character after the one at i.  A byte that does
 * not decode, such as a lone UTF-8 continuation byte pasted into the
 * line, is passed over on its own, so that the scan always moves on. */
static long next(const char *s, long i) {
    char *p = (char *)s + i;
    if (s[i] == '\0')
        return i;
    (void)ExtractChar(p);
    return p == s + i ? i + 1 : (long)(p - s);
}

static bool isSymbolAt(const char *s, long i) {
    return isIn(charAt(s, i), SYMBOL);
}

static bool isIdStartAt(const char *s, long i) {
    Char c = charAt(s, i);
    return c != '\0' && isIdStart(c);
}

static bool isIdContAt(const char *s, long i) {
    Char c = charAt(s, i);
    return c != '\0' && isIdCont(c);
}

static long skipIdent(const char *s, long i) {
    while (isIdContAt(s, i))
        i = next(s, i);
    return i;
}

static long skipSymbols(const char *s, long i) {
    while (isSymbolAt(s, i))
        i = next(s, i);
    return i;
}

/* The end of a string or character literal that starts at i with quote,
 * or of the line if it is not closed */
static long skipLiteral(const char *s, long i, char quote) {
    for (i++; s[i] && s[i] != quote; i++)
        if (s[i] == '\\' && s[i + 1])
            i++;
    return s[i] ? i + 1 : i;
}

/* The end of a block comment that starts at i, counting nested ones */
static long skipBlockComment(const char *s, long i) {
    int depth = 0;
    while (s[i]) {
        if (s[i] == '{' && s[i + 1] == '-') {
            depth++;
            i += 2;
        } else if (s[i] == '-' && s[i + 1] == '}') {
            i += 2;
            if (--depth == 0)
                return i;
        } else
            i++;
    }
    return i;
}

/* The end of a number that starts at i */
static long skipNumber(const char *s, long i) {
    if (s[i] == '0' && s[i + 1] && strchr("xXoObB", s[i + 1]) &&
        isxdigit((unsigned char)s[i + 2])) {
        for (i += 2; isxdigit((unsigned char)s[i]) || s[i] == '_'; i++)
            ;
        return i;
    }
    while (isdigit((unsigned char)s[i]) || s[i] == '_')
        i++;
    if (s[i] == '.' && isdigit((unsigned char)s[i + 1]))
        for (i++; isdigit((unsigned char)s[i]); i++)
            ;
    if ((s[i] == 'e' || s[i] == 'E') &&
        (isdigit((unsigned char)s[i + 1]) ||
         ((s[i + 1] == '+' || s[i + 1] == '-') &&
          isdigit((unsigned char)s[i + 2]))))
        for (i += 2; isdigit((unsigned char)s[i]); i++)
            ;
    return i;
}

/* The end of a name that starts with a constructor at i: the constructor,
 * or a qualified name, as yylex reads them.  *isCon says whether it names
 * a constructor or type (Data.Map.Map) rather than a variable or an
 * operator (Data.List.map, Prelude.+). */
static long skipConName(const char *s, long i, bool *isCon) {
    *isCon = true;
    i = skipIdent(s, i);
    while (s[i] == '.' && (isIdStartAt(s, i + 1) || isSymbolAt(s, i + 1))) {
        i++;
        if (isSymbolAt(s, i)) {
            *isCon = false;
            return skipSymbols(s, i);
        }
        *isCon = isConStart(charAt(s, i));
        i = skipIdent(s, i);
        if (!*isCon)
            return i;
    }
    return i;
}

void highlightHaskell(ic_highlight_env_t *henv, const char *s, long i) {
    while (s[i]) {
        Char c = charAt(s, i);
        long start = i;

        if (c == '{' && s[i + 1] == '-') {
            i = skipBlockComment(s, i);
            ic_highlight(henv, start, i - start, STYLE_COMMENT);
        } else if (c == '"' || c == '\'') {
            /* a quote after an identifier is part of it, so one here
             * starts a literal */
            i = skipLiteral(s, i, (char)c);
            ic_highlight(henv, start, i - start, STYLE_STRING);
        } else if (isIn(c, DIGIT)) {
            i = skipNumber(s, i);
            ic_highlight(henv, start, i - start, STYLE_NUMBER);
        } else if (isConStart(c)) {
            bool isCon;
            i = skipConName(s, i, &isCon);
            if (isCon)
                ic_highlight(henv, start, i - start, STYLE_CONSTRUCTOR);
        } else if (isIdStart(c)) {
            i = skipIdent(s, i);
            if (isReservedWord(s + start, (size_t)(i - start)))
                ic_highlight(henv, start, i - start, STYLE_KEYWORD);
        } else if (isIn(c, SYMBOL)) {
            long end = skipSymbols(s, i);
            bool dashes = end - start >= 2;
            for (long j = start; dashes && j < end; j++)
                dashes = s[j] == '-';
            if (dashes) { /* a line comment */
                i = start + (long)strlen(s + start);
                ic_highlight(henv, start, i - start, STYLE_COMMENT);
            } else {
                i = end;
                if (isReservedSymbol(s + start, (size_t)(i - start)))
                    ic_highlight(henv, start, i - start, STYLE_KEYWORD);
            }
        } else
            i = next(s, i);
    }
}
