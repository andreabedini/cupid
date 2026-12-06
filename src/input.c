/* --------------------------------------------------------------------------
 * Input functions, lexical analysis parsing etc...
 *
 * The Hugs 98 system is Copyright (c) Mark P Jones, Alastair Reid, the
 * Yale Haskell Group, and the OGI School of Science & Engineering at OHSU,
 * 1994-2003, All rights reserved.  It is distributed as free software under
 * the license in the file "License", which is included in the distribution.
 * ------------------------------------------------------------------------*/

#include "prelude.h"
#include "storage.h"
#include "connect.h"
#include "input.h"
#include "parser.h" /* tokens and yylval, from parser.y */

extern int yyparse(void); /* not in parser.h from older bisons, as 2.3 */
#include "command.h"
#include "errors.h"
#include "script.h"
#include "opts.h"
#include "goal.h"
#include "machdep.h"
#include "char.h"
#include "strutil.h"
#include <ctype.h>

#if HAVE_WINDOWS_H
# include <windows.h>
# undef IN
#endif

/* --------------------------------------------------------------------------
 * Global data:
 * ------------------------------------------------------------------------*/

List tyconDefns = NIL;     /* type constructor definitions    */
List typeInDefns = NIL;    /* type synonym restrictions       */
List kindSigDefns = NIL;   /* kinds declared for tycons/classes */
List valDefns = NIL;       /* value definitions in script     */
List classDefns = NIL;     /* class defns in script           */
List instDefns = NIL;      /* instance defns in script        */
List selDefns = NIL;       /* list of selector lists          */
List genDefns = NIL;       /* list of generated names      */
List primDefns = NIL;      /* primitive definitions           */
List unqualImports = NIL;  /* unqualified import list         */
int foreignCount = 0;      /* count of foreigns in this module*/
List foreignImports = NIL; /* foreign import declarations     */
List foreignExports = NIL; /* foreign export declarations     */
List foreignLabels = NIL;  /* foreign label  declarations     */
List defaultDefns = NIL;   /* default definitions (if any)    */
int defaultLine = 0;       /* line in which default defs occur*/
List evalDefaults = NIL;   /* defaults for evaluator          */

Cell inputExpr = NIL;    /* input expression                */
List inputBinds = NIL;   /* definitions typed at the prompt */
Cell inputContext = NIL; /* input context                   */

char *repeatStr = 0; /* Repeat last expr                */

char *preprocessor = 0;

static bool fileInput(char *, long);
static int nextLine(void);
static bool literateFile(char *);
static void literateLine(void);
static void skip(void);

static void endToken(void);
static Text readOperator(void);
static Text readIdent(void);
static Cell readRadixNumber(int);
static Cell readNumber(void);
static Cell readChar(void);
static Cell readString(void);
static void saveStrChr(Char);
static Cell readAChar(bool);

static bool lazyReadMatches(char *);
static Cell readEscapeChar(bool, bool);
static void skipGap(void);
static Cell readCtrlChar(void);
static Cell readOctChar(void);
static Cell readHexChar(void);
static int readHexDigit(Char);
static Cell readDecChar(void);

static int repeatLast(void);

static void parseInput(int);

/* --------------------------------------------------------------------------
 * Text values for reserved words and special symbols:
 * ------------------------------------------------------------------------*/

/* The reserved words and symbols, and the token yylex returns for each.
 * The highlighter at the prompt reads these tables too, through
 * isReservedWord and isReservedSymbol.  -, +, ! and . are tokens of their
 * own as well, but they are operators, not reserved: yylex checks them
 * separately.                                                          */
struct reserved {
    const char *name;
    int token;
};

static const struct reserved reservedWords[] = {
    {"case", CASEXP},
    {"of", OF},
    {"data", DATA},
    {"type", TYPE},
    {"if", IF},
    {"then", THEN},
    {"else", ELSE},
    {"where", WHERE},
    {"let", LET},
    {"in", IN},
    {"infix", INFIXN},
    {"infixl", INFIXL},
    {"infixr", INFIXR},
    {"primitive", PRIMITIVE},
    {"newtype", TNEWTYPE},
    {"default", DEFAULT},
    {"deriving", DERIVING},
    {"do", DO},
    {"class", TCLASS},
    {"instance", TINSTANCE},
    {"module", TMODULE},
    {"import", IMPORT},
    {"hiding", HIDING},
    {"qualified", QUALIFIED},
    {"as", ASMOD},
    {"needPrims_cupid", NEEDPRIMS},
    {"foreign", FOREIGN},
    {"forall", ALL},
    {"_", '_'},
};

static const struct reserved reservedSymbols[] = {
    {"::", COCO}, {"=", '='},   {"..", UPTO},  {"@", '@'}, {"\\", '\\'},
    {"|", '|'},   {"<-", FROM}, {"->", ARROW}, {"~", '~'}, {"=>", IMPLIES},
};

#define NUM_RESERVED_WORDS (sizeof reservedWords / sizeof reservedWords[0])
#define NUM_RESERVED_SYMBOLS                                                   \
    (sizeof reservedSymbols / sizeof reservedSymbols[0])

static Text reservedWordTexts[NUM_RESERVED_WORDS];
static Text reservedSymbolTexts[NUM_RESERVED_SYMBOLS];

static Text textMinus, textBang, textDot;
static Text textHiding, textQualified, textAsMod;

Text textCCall;      /* ccall                           */
Text textSafe;       /* safe                            */
Text textUnsafe;     /* unsafe                          */
Text textThreadsafe; /* threadsafe                      */
Text textExport;     /* export                          */

/* Platform-specific calling conventions */
#if STDCALL_SUPPORTED
Text textStdcall; /* stdcall                         */
#endif

Text textNum;         /* Num                             */
Text textPrelude;     /* Prelude / Cupid.Prelude          */
Text textUserPrelude; /* Prelude                         */
Text textPlus;        /* (+)                               */

Cell conMain; /* Main                            */

Cell varMinus;     /* (-)                             */
Cell varPlus;      /* (+)                                  */
Cell varBang;      /* (!)                             */
Cell varDot;       /* (.)                                  */
Cell varHiding;    /* hiding                          */
Cell varQualified; /* qualified                       */
Cell varAsMod;     /* as                              */

List imps; /* List of imports to be chased    */

#define FOPEN_MODE "rb"

/* --------------------------------------------------------------------------
 * Single character input routines:
 *
 * At the lowest level of input, characters are read one at a time, with the
 * current character held in c0 and the following (lookahead) character in
 * c1.  The coordinates of c0 within the file are held in (column,row).
 * The input stream is advanced by one character using the skip() function.
 * ------------------------------------------------------------------------*/

#define TABSIZE 8 /* spacing between tabstops         */

#define NOTHING 0    /* what kind of input is being read?*/
#define KEYBOARD 1   /* - keyboard/console?              */
#define SCRIPTFILE 2 /* - script file                    */
#define STRING 3     /* - string buffer?                 */
#define NOKEYBOARD 4 /* - standard input, but not a tty  */

static int reading = NOTHING;

static Target readSoFar;
/* The current line, also used by the parser to report errors, and the layout
 * state the grammar rules consult */
int row;
int column, startColumn;
static int c0, c1;
static FILE *inputStream = 0;
static bool inputIsPipe = false; /* is inputStream a -F filter?          */
static ProcId filterPid;         /* and if so, the filter's process id   */
static char *nextStringChar;     /* next char in string buffer       */

#if USE_ISOCLINE
# include <isocline.h>
#endif

/* What was typed at the prompt, read whole before the lexer sees any of
 * it: one line, several lines from the line editor (Shift-Tab and Ctrl-J
 * start a new line in isocline), or the lines of a :{ ... :} block
 * joined by newlines.  A newline inside it is an ordinary newline, and
 * the lexer is given one more at its end, then EOF.  A command that stops
 * before the end of its line, such as an unknown one, leaves the rest
 * unread, and the next prompt reads a fresh text.  Kept whole, too, so
 * that a definition can be read again before each later expression.   */
static char *consoleText = 0; /* NULL at the end of the input         */
static char *nextChar;        /* the next character of consoleText    */
static bool consoleAtEnd;     /* has the final newline been given out? */

static Char nextConsoleChar(void) {
    if (*nextChar == '\0') {
        consoleAtEnd = true;
        return '\n';
    }
    return ExtractChar(nextChar);
}

/* A growing string, for the text of a line or a :{ ... :} block */
typedef struct {
    char *text;
    size_t len, max;
} TextBuffer;

static void addBytes(TextBuffer *b, const char *s, size_t n) {
    if (b->len + n + 1 > b->max) {
        size_t max = b->max ? 2 * b->max : 128;
        char *t;
        while (b->len + n + 1 > max)
            max *= 2;
        if (!(t = realloc(b->text, max)))
            fatal("addBytes");
        b->text = t;
        b->max = max;
    }
    memcpy(b->text + b->len, s, n);
    b->len += n;
    b->text[b->len] = '\0';
}

static void addChar(TextBuffer *b, Char c) {
    char buf[8], *p = buf;
    AddChar(c, p);
    addBytes(b, buf, (size_t)(p - buf));
}

/* Read a line from stdin, without its newline, as a malloc'd string, or
 * NULL at the end of the input.  A read interrupted by Ctrl-C ends the
 * line and leaves broken set, for the lexer's allowBreak() to report. */
static char *stdinLine(char *prompt) {
    TextBuffer b = {0, 0, 0};
    Char c;
    Printf("%s", prompt);
    FlushStdout();
    for (;;) {
        c = FGetChar(stdin);
#if HAVE_WINDOWS_H && !CUPID_FOR_WINDOWS
        Sleep(0);
#endif
        if (c == '\n')
            break;
        if (c == EOF) {
            /* On Win32, hitting ctrl-C causes the next getchar to fail,
             * returning "-1": one of the rare cases where "-1" does not
             * mean EOF. */
            if (!feof(stdin) || broken) {
                clearerr(stdin);
                break;
            }
            if (b.len == 0)
                return 0;
            break;
        }
        addChar(&b, c);
    }
    addBytes(&b, "", 0);
    return b.text;
}

bool startsQual(Char c) {
    return isConStart(c);
}

#define LINEBUFFER_SIZE 1000
static ShortChar lineBuffer[LINEBUFFER_SIZE];
static int lineLength = 0;
static int linePtr = 0;
static bool firstLine = false; /* is nextLine to read a file's first? */
static bool atLineStart;       /* does the line buffer start a line? */

/* Literate scripts (Haskell 2010 Report, section 10.4), in the Bird-track
 * form only.  In a file whose name ends in .lhs, a line that begins with
 * '>' is program text, read with the '>' as a space so that the layout
 * keeps its columns, and every other line is commentary, read as a blank
 * line so that line numbers stay those of the file.  A program line next
 * to a non-blank comment line is an error.  \begin{code} blocks are not
 * read.                                                                  */
static bool thisLiterate; /* is the file being read literate?   */
static int litLines;      /* program lines read from it so far  */
static int litLast;       /* the kind of the line before:       */
#define LIT_BLANK 0       /* - blank, or none yet               */
#define LIT_COMMENT 1     /* - commentary                       */
#define LIT_PROGRAM 2     /* - program text                     */

#if USE_ISOCLINE
/* isocline reads its prompt as markup, in which [ starts a style and \
 * escapes; escape both, so that a prompt set with -p shows as it is. */
static char *promptMarkup(char *prompt) {
    static char *markup = 0;
    static size_t size = 0;
    size_t need = 2 * strlen(prompt) + 1;
    char *out;

    if (need > size) {
        char *bigger = realloc(markup, need);
        if (!bigger)
            return prompt;
        markup = bigger;
        size = need;
    }
    for (out = markup; *prompt; prompt++) {
        if (*prompt == '[' || *prompt == '\\')
            *out++ = '\\';
        *out++ = *prompt;
    }
    *out = '\0';
    return markup;
}
#endif

#if USE_ISOCLINE
static void startIsocline(void) {
    static bool started = false;
    if (!started) {
        ic_set_prompt_marker("", ""); /* the prompt has its own "> "    */
        ic_enable_multiline(true);    /* Shift-Tab or Ctrl-J: new line  */
        ic_set_history(NULL, -1);     /* in memory only, as before      */
        /* isocline closes a brace as it is typed, which made :{ the
         * command :{} */
        ic_set_insertion_braces("()[]\"\"''");
        started = true;
    }
}
#endif

/* Read the text of one prompt, with the line editor when stdin is a
 * terminal and there is one: a malloc'd string, or NULL at the end of the
 * input.  *interrupted says whether Ctrl-C abandoned it, which is then
 * reported the way an interrupted evaluation is. */
static char *consoleLine(char *prompt, bool *interrupted) {
    *interrupted = false;
#if USE_ISOCLINE
    if (reading == KEYBOARD) {
        char *edited, *line;
        /* Ctrl-C while editing is a key, not a signal: isocline clears
         * the line and returns it empty, and says that it was cancelled.
         * Ctrl-D on an empty line gives NULL.  isocline adds each line to
         * the history itself.                                           */
        edited = ic_readline(promptMarkup(prompt));
        if (broken) { /* a SIGINT from elsewhere */
            broken = false;
            *interrupted = true;
            if (edited)
                *edited = '\0';
            Printf("{Interrupted!}\n");
        } else if (ic_readline_cancelled())
            *interrupted = true; /* the line is gone: nothing to report */
        line = edited ? strCopy(edited) : 0;
        if (edited)
            ic_free(edited);
        return line;
    }
#endif
    return stdinLine(prompt);
}

/* Is s the word w, give or take spaces and tabs round it? */
static bool lineIs(const char *s, const char *w) {
    size_t n = strlen(w);
    while (*s == ' ' || *s == '\t')
        s++;
    if (strncmp(s, w, n) != 0)
        return false;
    for (s += n; *s == ' ' || *s == '\t'; s++)
        ;
    return *s == '\0';
}

/* The prompt for the lines of a :{ block, as GHCi has: the prompt with
 * the > of a final "> " turned into a | */
static char *continuationPrompt(char *prompt) {
    char *cont = strCopy(prompt);
    size_t n = strlen(cont);
    if (n >= 2 && strcmp(cont + n - 2, "> ") == 0)
        cont[n - 2] = '|';
    return cont;
}

/* Read the lines after a :{, up to a line that is :}, as one text with a
 * newline between lines.  Ctrl-C or the end of the input abandons the
 * block, which leaves an empty text: the prompt then reads again, and
 * finds the end of the input if that is what ended the block. */
static char *consoleBlock(char *prompt) {
    char *cont = continuationPrompt(prompt);
    TextBuffer b = {0, 0, 0};
    for (;;) {
        bool interrupted;
        char *line = consoleLine(cont, &interrupted);
        /* Without the line editor, Ctrl-C ends the line being read and
         * leaves broken set: report it here, as consoleLine does for the
         * editor, rather than read on to the end of the block */
        if (broken) {
            broken = false;
            interrupted = true;
            Printf("{Interrupted!}\n");
        }
        if (!line || interrupted) {
            free(line);
            b.len = 0;
            break;
        }
        if (lineIs(line, ":}")) {
            free(line);
            break;
        }
        if (b.len > 0)
            addBytes(&b, "\n", 1);
        if (b.len > 0 || !lineIs(line, "")) /* drop leading blank lines */
            addBytes(&b, line, strlen(line));
        free(line);
    }
    free(cont);
    addBytes(&b, "", 0);
    b.text[b.len] = '\0';
    return b.text;
}

void consoleInput(char *prompt) {
    bool interrupted;
    reading = KEYBOARD;
    c0 = c1 = ' ';
    column = (-1);
    row = 0;
    consoleAtEnd = false;
#if HAVE_ISATTY && USE_ISOCLINE
    if (!isatty(fileno(stdin))) /* not reading from a tty: */
        reading = NOKEYBOARD;   /* don't use the editor    */
#endif
#if USE_ISOCLINE
    startIsocline();
#endif
    free(consoleText);
    consoleText = consoleLine(prompt, &interrupted);
    if (consoleText && lineIs(consoleText, ":{")) {
        free(consoleText);
        consoleText = consoleBlock(prompt);
    }
    nextChar = consoleText;
    if (!consoleText)
        c0 = c1 = EOF;
}

/* Prepare to input characters from named file (specified length is used to set
 * target for reading) */
static bool fileInput(char *nm, long len) {
    if (pathIsDirectory(nm)) { /* fopen would succeed and read as empty */
        errHead(0);
        errPrintf("\"%s\" is a directory, not a module file", nm);
        return false;
    }
    if (!readable(nm, false)) { /* file not there */
        inputStream = NULL;
    } else if (preprocessor) {
        /* nm is a file name and so not trustworthy, but as one word of an
         * argv it is one argument whatever punctuation it contains, and no
         * shell is there to read anything into it. */
        Argv cmd;
        argvInit(&cmd);
        argvWords(&cmd, preprocessor);
        argvWord(&cmd, nm);
        inputStream = argvOpen(&cmd, &filterPid);
        inputIsPipe = (inputStream != NULL);
        argvFree(&cmd);
    } else {
        inputStream = fopen(nm, FOPEN_MODE);
        inputIsPipe = false;
    }
    if (inputStream) {
        reading = SCRIPTFILE;
        c0 = ' ';
        c1 = '\n';
        column = 1;
        row = 0;

        linePtr = 0;
        lineLength = 0;
        firstLine = true;
        atLineStart = true;

        thisLiterate = literateFile(nm);
        litLines = 0;
        litLast = LIT_BLANK;

        readSoFar = 0;
        setGoal("Parsing", (Target)len);
    } else {
        errHead(0);
        errPrintf("Unable to open file \"%s\"", nm);

        return false;
    }
    return true;
}

void stringInput(char *s) {
    reading = STRING;
    c0 = EOF;
    c1 = EOF;
    if (*s)
        c0 = ExtractChar(s);
    if (*s)
        c1 = ExtractChar(s);
    column = 1;
    row = 1;

    nextStringChar = s;
    if (!charTabBuilt)
        initCharTab();
}

/* Returns line length (including \n) or 0 upon EOF. */
static int nextLine(void) {
    int ch;

    for (lineLength = 0; lineLength < LINEBUFFER_SIZE - 1; lineLength++) {
        lineBuffer[lineLength] = (ch = FGetChar(inputStream));
        if (ch == EOF)
            break;
        if ((char)ch == '\r') {
            ch = fgetc(inputStream);
            /* ToDo: verify that this behaves correctly re EOF */
            if ((char)ch != '\n')
                ungetc(ch, inputStream);
            lineBuffer[lineLength] = '\n';
            lineLength++;
            break;
        } else if ((char)ch == '\n') {
            lineLength++;
            break;
        }
    }
    lineBuffer[lineLength] = '\0';

    if (lineLength <= 0) { /* EOF or IO error */
        if (thisLiterate && litLines == 0) {
            thisLiterate = false; /* report it once                  */
            errHead(0);
            errPrintf("No program lines in literate script: they begin "
                      "with `>', and \\begin{code} blocks are not read");
            errFail();
        }
        return lineLength;
    }
    bool startsLine = atLineStart;
    atLineStart = lineBuffer[lineLength - 1] == '\n';
    if (firstLine && lineLength >= 2 && lineBuffer[0] == '#' &&
        lineBuffer[1] == '!') {
        lineBuffer[0] = '\n'; /* a script's #! line: pretend it's blank */
        lineBuffer[1] = '\0';
        lineLength = 1;
    } else if (thisLiterate && startsLine) {
        literateLine();
    }
    firstLine = false;
    return lineLength;
}

static bool literateFile(char *nm) {
    size_t n = strlen(nm);
    return n >= 4 && filenamecmp(nm + n - 4, ".lhs") == 0;
}

/* Read the line just put in the line buffer as a line of a literate
 * script: keep program text, with its '>' as a space, and blank out
 * commentary, reading the rest of a comment line that did not fit.     */
static void literateLine(void) {
    int kind;
    if (lineBuffer[0] == '>') {
        kind = LIT_PROGRAM;
        lineBuffer[0] = ' ';
        litLines++;
    } else {
        bool blank = true;
        for (int i = 0; i < lineLength; i++)
            if (lineBuffer[i] != '\n' && !isIn(lineBuffer[i], SPACE))
                blank = false;
        if (!atLineStart) { /* the line goes on past the buffer */
            int ch;
            while ((ch = FGetChar(inputStream)) != EOF && ch != '\n') {
                if (ch == '\r') {
                    ch = fgetc(inputStream);
                    if ((char)ch != '\n')
                        ungetc(ch, inputStream);
                    break;
                }
                if (!isIn(ch, SPACE))
                    blank = false;
            }
            atLineStart = true;
        }
        kind = blank ? LIT_BLANK : LIT_COMMENT;
        lineBuffer[0] = '\n';
        lineBuffer[1] = '\0';
        lineLength = 1;
    }
    if ((kind == LIT_PROGRAM && litLast == LIT_COMMENT) ||
        (kind == LIT_COMMENT && litLast == LIT_PROGRAM)) {
        errHead(row + 1);
        errPrintf("Program line next to comment: put a blank line "
                  "between them");
        errFail();
    }
    litLast = kind;
}

static void skip(void) {
    if (c0 != EOF) {
        if (c0 == '\n') { /* Adjusting cursor coords as nec. */
            row++;
            column = 1;
            if (reading == SCRIPTFILE)
                soFar(readSoFar);
        } else if (c0 == '\t')
            column += TABSIZE - ((column - 1) % TABSIZE);
        else
            column++;

        c0 = c1;
        readSoFar++;

        if (c0 == EOF) {
            column = 0;
            if (reading == SCRIPTFILE)
                done();
            closeAnyInput();
        } else if (reading == KEYBOARD || reading == NOKEYBOARD) {
            if (reading == KEYBOARD)
                allowBreak();
            c1 = c0 == '\n' && consoleAtEnd ? EOF : nextConsoleChar();
        } else if (reading == STRING) {
            c1 = ExtractChar(nextStringChar);
            if (c1 == '\0')
                c1 = EOF;
        } else {
            if (lineLength <= 0 || linePtr == lineLength) {
                /* Current line, exhausted - get new one */
                if (nextLine() <= 0) { /* EOF */
                    c1 = EOF;
                } else {
                    linePtr = 0;
                    c1 = lineBuffer[linePtr++];
                }
            } else {
                c1 = lineBuffer[linePtr++];
            }
        }
    }
}

/* Close input stream, if open, or skip to end of console line */
void closeAnyInput(void) {
    switch (reading) {
    case SCRIPTFILE:
        if (inputStream) {
            if (inputIsPipe) {
                argvClose(inputStream, filterPid);
            } else {
                fclose(inputStream);
            }
            inputStream = 0;
            inputIsPipe = false;
        }
        break;
    case KEYBOARD:
        while (c0 != EOF)
            skip();
        break;
    default:
        break;
    }
    reading = NOTHING;
}

/* --------------------------------------------------------------------------
 * Single token input routines:
 *
 * The following routines read the values of particular kinds of token given
 * that the first character of the token has already been located in c0 on
 * entry to the routine.
 * ------------------------------------------------------------------------*/

#define MAX_TOKEN 4000
#define startToken() tokPtr = tokenStr
#define saveTokenChar(c)                                                       \
    if (tokPtr <= tokenStr + MAX_TOKEN - MAX_CHAR_ENCODING)                    \
        saveChar(c);                                                           \
    else                                                                       \
        ++tokPtr
#define saveChar(c) AddChar((c), tokPtr)
#define overflows(n, b, d, m) (n > ((m) - (d)) / (b))

static char tokenStr[MAX_TOKEN + 1]; /* token buffer                     */
static char *tokPtr;                 /* input position in buffer         */
static int identType;                /* identifier type: CONID / VARID   */
static int opType;                   /* operator type  : CONOP / VAROP   */

/* Check for token overflow */
static void endToken(void) {
    if (tokPtr > tokenStr + MAX_TOKEN) {
        errHead(row);
        errPrintf("Maximum token length (%d) exceeded", MAX_TOKEN);
        errFail();
    }
    *tokPtr = '\0';
}

static Text readOperator(void) {
    startToken();
    do {
        saveTokenChar(c0);
        skip();
    } while (isLatin1(c0) && isIn(c0, SYMBOL));
    opType = (tokenStr[0] == ':' ? CONOP : VAROP);
    endToken();
    return findText(tokenStr);
}

static Text readIdent(void) {
    Char first = c0; /* remember the decoded first char */
    startToken();
    do {
        saveTokenChar(c0);
        skip();
    } while (isIdCont(c0));
    endToken();
    identType = isConStart(first) ? CONID : VARID;
    return findText(tokenStr);
}

/* Read literal in specified radix from input of the form 0c{digs} */
static Cell readRadixNumber(int r) {
    int d;
    skip(); /* skip leading zero                */
    if ((d = readHexDigit(c1)) < 0 ||
        d >= r)          /* Special case; no digits, lex as  */
        return mkInt(0); /* if it had been written "0 c..."  */
    else {
        int n = 0;
        Cell big = NIL;
        skip();
        do {
            if (nonNull(big))
                big = bigShift(big, d, r);
            else if (overflows(n, r, d, MAXPOSINT))
                big = bigShift(bigInt(n), d, r);
            else
                n = r * n + d;
            skip();
            d = readHexDigit(c0);
        } while (d >= 0 && d < r);
        return nonNull(big) ? big : mkInt(n);
    }
}

static Cell readNumber(void) {
    int n = 0;
    bool intTooLarge = false;
    bool floatingPt = false; /* floating point literal?         */

    if (c0 == '0') {
        if (c1 == 'x' || c1 == 'X') /* Maybe a hexadecimal literal?    */
            return readRadixNumber(16);
        if (c1 == 'o' || c1 == 'O') /* Maybe an octal literal?         */
            return readRadixNumber(8);
    }

    startToken();
    do {
        if (overflows(n, 10, (c0 - '0'), MAXPOSINT))
            intTooLarge = true;
        /* n is discarded (in favour of bigStr(tokenStr)) once intTooLarge is
         * set, but it keeps accumulating regardless, which would overflow
         * signed int (undefined behaviour); do it in Unsigned instead.     */
        n = (int)(10 * (unsigned)n + (unsigned)(c0 - '0'));
        saveTokenChar(c0);
        skip();
    } while (isLatin1(c0) && isIn(c0, DIGIT));

    if (c0 == '.' && isLatin1(c1) && isIn(c1, DIGIT)) { /* decimal part */
        floatingPt = true;
        saveTokenChar(c0); /* save decimal point          */
        skip();
        do { /* process fractional part ... */
            saveTokenChar(c0);
            skip();
        } while (isLatin1(c0) && isIn(c0, DIGIT));
    }

    /* Look for exponent part.  BUG: since we don't use 2 characters of
     * lookahead, we mis-scan things like 9e+a and 9.0e+a.
     */
    if ((c0 == 'e' || c0 == 'E') && isLatin1(c1) &&
        (isIn(c1, DIGIT) || c1 == '-' || c1 == '+')) {
        floatingPt = true;
        saveTokenChar('e');
        skip();
        if (c0 == '-') {
            saveTokenChar('-');
            skip();
        } else if (c0 == '+')
            skip();

        if (!isLatin1(c0) || !isIn(c0, DIGIT)) {
            errHead(row);
            errPrintf("Missing digits in exponent");
            errFail();
        } else {
            do {
                saveTokenChar(c0);
                skip();
            } while (isLatin1(c0) && isIn(c0, DIGIT));
        }
    }

    endToken();

    if (floatingPt) {
        return mkDouble(stringToDouble(tokenStr));
    } else if (intTooLarge) {
        return bigStr(tokenStr);
    } else
        return mkInt(n);
}

static Cell readChar(void) {
    Cell charRead;

    skip(/* '\'' */);
    if (c0 == '\'' || c0 == '\n' || c0 == EOF) {
        errHead(row);
        errPrintf("Illegal character constant");
        errFail();
    }

    charRead = readAChar(false);

    if (c0 == '\'')
        skip(/* '\'' */);
    else {
        errHead(row);
        errPrintf("Improperly terminated character constant");
        errFail();
    }
    return charRead;
}

static Cell readString(void) {
    Cell c;

    startToken();
    skip(/* '\"' */);
    while (c0 != '\"' && c0 != '\n' && c0 != EOF) {
        c = readAChar(true);
        if (nonNull(c))
            saveStrChr(charOf(c));
    }

    if (c0 == '\"')
        skip(/* '\"' */);
    else {
        errHead(row);
        errPrintf("Improperly terminated string");
        errFail();
    }
    endToken();
    return mkStr(findText(tokenStr));
}

static void saveStrChr(Char c) {
#if UNICODE_CHARS && !CHAR_ENCODING_UTF8
    if (!charIsRepresentable(c)) {
        /* Kludge piled on kludge (using the external encoding for strings):
         * Such Chars are coded as \\ followed by a sequence of 7-bit
         * chunks, least significant first, with all but the last having
         * their top bit set.
         */
        if (tokPtr < tokenStr + MAX_TOKEN - 6) {
            *tokPtr++ = '\\';
            while (c > 0x7f) {
                *tokPtr++ = 0x80 | (c & 0x7f);
                c >>= 7;
            }
            *tokPtr++ = c;
        }
    } else
#endif
        if (c != '\0' && c != '\\') { /* save non null char as single char*/
        saveTokenChar(c);
    } else { /* save null char as TWO null chars */
        if (tokPtr < tokenStr + MAX_TOKEN - 1) {
            saveChar('\\');
            if (c == '\\')
                saveChar('\\');
            else
                saveChar('0');
        }
    }
}

/* Extract a Char from a string built with saveStrChr(), advancing the ptr */
Char getStrChr(char **sp) {
    Char c = ExtractChar(*sp);
    if (c == '\\') {
#if UNICODE_CHARS && !CHAR_ENCODING_UTF8
        int b;
        b = *(*sp)++;
        if ((b & 0x80) == 0)
            c = b;
        else {
            int shift = 0;
            c = b & 0x7f;
            while ((b & 0x80) != 0) {
                c |= (b & 0x7f) << shift;
                b = *(*sp)++;
                shift += 7;
            }
            c |= b << shift;
        }
#else
        c = ExtractChar(*sp);
#endif
        if (c == '0')
            c = '\0';
    }
    return c;
}

/* Read single char constant; isStrLit => enable \& and gaps */
static Cell readAChar(bool isStrLit) {
    Cell c = mkChar(c0);

    if (c0 == '\\') { /* escape character?                */
        return readEscapeChar(isStrLit, true);
    }
    skip(); /* normal character?                */
    return c;
}

/* --------------------------------------------------------------------------
 * Character escape code sequences:
 * ------------------------------------------------------------------------*/

static struct { /* table of special escape codes    */
    char *codename;
    int codenumber;
} escapes[] = {
    {"a", 7},     {"b", 8},     {"f", 12},    {"n", 10}, /* common escapes  */
    {"r", 13},    {"t", 9},     {"\\", '\\'}, {"\"", '\"'},
    {"\'", '\''}, {"v", 11},    {"NUL", 0},   {"SOH", 1},
    {"STX", 2},   {"ETX", 3}, /* ascii codenames */
    {"EOT", 4},   {"ENQ", 5},   {"ACK", 6},   {"BEL", 7},
    {"BS", 8},    {"HT", 9},    {"LF", 10},   {"VT", 11},
    {"FF", 12},   {"CR", 13},   {"SO", 14},   {"SI", 15},
    {"DLE", 16},  {"DC1", 17},  {"DC2", 18},  {"DC3", 19},
    {"DC4", 20},  {"NAK", 21},  {"SYN", 22},  {"ETB", 23},
    {"CAN", 24},  {"EM", 25},   {"SUB", 26},  {"ESC", 27},
    {"FS", 28},   {"GS", 29},   {"RS", 30},   {"US", 31},
    {"SP", 32},   {"DEL", 127}, {0, 0}};

static int alreadyMatched;   /* Record portion of input stream   */
static char alreadyRead[10]; /* that has been read w/o a match   */

/* Compare input stream with string possibly using characters that have already
 * been read */
static bool lazyReadMatches(char *s) {
    int i;

    for (i = 0; i < alreadyMatched; ++i)
        if (alreadyRead[i] != s[i])
            return false;

    while (s[i] && s[i] == c0) {
        alreadyRead[alreadyMatched++] = (char)c0;
        skip();
        i++;
    }

    return s[i] == '\0';
}

static Cell readEscapeChar(bool isStrLit, bool skipEsc) {
    int i = 0;

    if (skipEsc)
        skip(/* '\\' */);
    switch (c0) {
    case '&':
        if (isStrLit) {
            skip();
            return NIL;
        }
        errHead(row);
        errPrintf("Illegal use of `\\&' in character constant");
        errFail();
        break; /*NOTREACHED*/

    case '^':
        return readCtrlChar();

    case 'o':
        return readOctChar();
    case 'x':
        return readHexChar();

    default:
        if (!isLatin1(c0)) {
            errHead(row);
            errPrintf("Illegal escape sequence");
            errFail();
        } else if (isIn(c0, SPACE)) {
            if (isStrLit) {
                skipGap();
                return NIL;
            }
            errHead(row);
            errPrintf("Illegal use of gap in character constant");
            errFail();
            break;
        } else if (isIn(c0, DIGIT))
            return readDecChar();
    }

    for (alreadyMatched = 0; escapes[i].codename; i++)
        if (lazyReadMatches(escapes[i].codename))
            return mkChar(escapes[i].codenumber);

    alreadyRead[alreadyMatched++] = (char)c0;
    alreadyRead[alreadyMatched++] = '\0';
    errHead(row);
    errPrintf("Illegal character escape sequence \"\\%s\"", alreadyRead);
    errFail();
    return NIL; /*NOTREACHED*/
}

static void skipGap(void) {
    do
        skip();
    while (isLatin1(c0) && isIn(c0, SPACE));
    if (c0 != '\\') {
        errHead(row);
        errPrintf("Missing `\\' terminating string literal gap");
        errFail();
    }
    skip(/* '\\' */);
}

/* Read escape sequence \^x */
static Cell readCtrlChar(void) {
    static char *controls = "@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_";
    char *which;

    skip(/* '^' */);
    if ((which = strchr(controls, c0)) == NULL) {
        errHead(row);
        errPrintf("Unrecognised escape sequence `\\^%c'", c0);
        errFail();
    }
    skip();
    return mkChar((int)(which - controls));
}

static Cell readOctChar(void) {
    int n = 0;
    int d;

    skip(/* 'o' */);
    if ((d = readHexDigit(c0)) < 0 || d >= 8) {
        errHead(row);
        errPrintf("Empty octal character escape");
        errFail();
    }
    do {
        if (overflows(n, 8, d, MAXCHARVAL)) {
            errHead(row);
            errPrintf("Octal character escape out of range");
            errFail();
        }
        n = 8 * n + d;
        skip();
    } while ((d = readHexDigit(c0)) >= 0 && d < 8);

    return mkChar(n);
}

static Cell readHexChar(void) {
    int n = 0;
    int d;

    skip(/* 'x' */);
    if ((d = readHexDigit(c0)) < 0) {
        errHead(row);
        errPrintf("Empty hexadecimal character escape");
        errFail();
    }
    do {
        if (overflows(n, 16, d, MAXCHARVAL)) {
            errHead(row);
            errPrintf("Hexadecimal character escape out of range");
            errFail();
        }
        n = 16 * n + d;
        skip();
    } while ((d = readHexDigit(c0)) >= 0);

    return mkChar(n);
}

static int readHexDigit(Char c) {
    if ('0' <= c && c <= '9')
        return c - '0';
    if ('A' <= c && c <= 'F')
        return 10 + (c - 'A');
    if ('a' <= c && c <= 'f')
        return 10 + (c - 'a');
    return -1;
}

static Cell readDecChar(void) {
    int n = 0;

    do {
        if (overflows(n, 10, (c0 - '0'), MAXCHARVAL)) {
            errHead(row);
            errPrintf("Decimal character escape out of range");
            errFail();
        }
        n = 10 * n + (c0 - '0');
        skip();
    } while (c0 != EOF && isIn(c0, DIGIT));

    return mkChar(n);
}

/* --------------------------------------------------------------------------
 * Produce printable representation of character:
 * ------------------------------------------------------------------------*/

/* Return string representation of character... protect quote character */
char *unlexChar(Char c, Char quote) {
    static char buffer[12];

    assert(c >= 0);
    if (isascii(c) && isIn(c, PRINT)) { /* normal printable character       */
        if (c == quote || c == '\\') {  /* look for quote of approp. kind   */
            buffer[0] = '\\';
            buffer[1] = (char)c;
            buffer[2] = '\0';
        } else {
            buffer[0] = (char)c;
            buffer[1] = '\0';
        }
    } else { /* look for escape code             */
        int escs;
        for (escs = 0; escapes[escs].codename; escs++)
            if (escapes[escs].codenumber == c) {
                snprintf(buffer, sizeof buffer, "\\%s", escapes[escs].codename);
                return buffer;
            }
        snprintf(buffer, sizeof buffer, "\\%d",
                 c); /* otherwise use numeric escape     */
    }
    return buffer;
}

/* Print string s, using quotes and escapes if any parts need them */
void printString(char *s) {
    if (s) {
        char *t = s;
        Char c;
        while ((c = *t) != 0 && isLatin1(c) && isIn(c, PRINT) && c != '"' &&
               !isIn(c, SPACE)) {
            t++;
        }
        if (*t) {
            Putchar('"');
            for (t = s; *t;)
                Printf("%s", unlexChar(ExtractChar(t), '"'));
            Putchar('"');
        } else
            Printf("%s", s);
    }
}

/* -------------------------------------------------------------------------
 * Handle special types of input for use in interpreter:
 * -----------------------------------------------------------------------*/

/* Read a command at the start of an input line; start is the character that
 * introduces a command, and sys the one for a shell escape */
Command readCommand(struct cmd *cmds, Char start, Char sys) {
    while (c0 == ' ' || c0 == '\t')
        skip();

    if (c0 == '\n') /* look for blank command lines     */
        return NOCMD;
    if (c0 == EOF) /* look for end of input stream     */
        return QUIT;
    if (c0 == sys) { /* single character system escape   */
        skip();
        return SYSTEM;
    }
    if (c0 == start && c1 == sys) { /* two character system escape      */
        skip();
        skip();
        return SYSTEM;
    }

    /* All cmds start with start but default (usually EVAL), which is empty */
    startToken();
    if (c0 == start)
        do {
            saveTokenChar(c0);
            skip();
        } while (c0 != EOF && !isIn(c0, SPACE));
    endToken();

    /* Only the whole name: an abbreviation would stop meaning the same
     * command once another is added with the same start */
    for (; cmds->cmdString; ++cmds)
        if (strcmp((cmds->cmdString), tokenStr) == 0)
            return (cmds->cmdCode);
    return BADCMD;
}

/* The word readCommand read last: after BADCMD, what was typed */
const char *commandWord(void) {
    return tokenStr;
}

/* Read filename from input (if any) */
char *readFilename(void) {
    while (c0 == ' ' || c0 == '\t')
        skip();

    if (c0 == '\n' || c0 == EOF) /* return null string at end of line*/
        return 0;

    startToken();
    while (c0 != EOF && !isIn(c0, SPACE)) {
        if (c0 == '"') {
            skip();
            while (c0 != EOF && c0 != '\"') {
                Cell c;
                /* Permit and treat an escaped space as legal character
                   in a filename. Some environments include these when
                   pasting filenames (MacOS X one, according to reports).
                   
                   Also, we no longer support the full array of escape chars
                   in filename / option strings; apart from '\ ', only '\"'
                   and '\\' are recognised. This is done to have lone backslashes
                   (as is common in filenames on certain platforms) be interpreted
                   as just that. As was, such backslashes would either cause
                   the interpreter to fall over (and fail to start up) or
                   be interpreted as some (unintended) escaped character.
                */
                if (c0 == '\\') {
                    skip();
                    if (c0 == '"' || c0 == ' ' || c0 == '\\') {
                        saveTokenChar(c0);
                        skip();
                        continue;
                    } else {
                        saveTokenChar('\\');
                        continue;
                    }
                } else {
                    c = readAChar(true);
                }
                if (nonNull(c)) {
                    saveTokenChar(charOf(c));
                }
            }
            if (c0 == '"')
                skip();
            else {
                errHead(row);
                errPrintf("a closing quote, '\"', was expected");
                errFail();
            }
        } else {
            int savedChar = c0;
            skip();
            /* Handle escaped spaces - see above comment. */
            if (savedChar == '\\' && c0 == ' ') {
                saveTokenChar(' ');
                skip();
            } else {
                saveTokenChar(savedChar);
            }
        }
    }
    endToken();
    return tokenStr;
}

char *readLine(void) {
    while (c0 == ' ' || c0 == '\t') /* skip leading whitespace */
        skip();

    startToken();
    while (c0 != '\n' && c0 != EOF) {
        saveTokenChar(c0);
        skip();
    }
    endToken();

    return tokenStr;
}

/* --------------------------------------------------------------------------
 * This lexer supports the Haskell layout rule:
 *
 * - Layout area bounded by { ... }, with `;'s in between.
 * - A `{' is a HARD indentation and can only be matched by a corresponding
 *   HARD '}'
 * - Otherwise, if no `{' follows the keywords WHERE/LET or OF, a SOFT `{'
 *   is inserted with the column number of the first token after the
 *   WHERE/LET/OF keyword.
 * - When a soft indentation is uppermost on the indentation stack with
 *   column col' we insert:
 *    `}'  in front of token with column<col' and pop indentation off stack,
 *    `;'  in front of token with column==col'.
 * ------------------------------------------------------------------------*/

#define MAXINDENT 100             /* maximum nesting of layout rule   */
static int layout[MAXINDENT + 1]; /* indentation stack                */
#define HARD (-1)                 /* indicates hard indentation       */
static int indentDepth = (-1);    /* current indentation nesting      */

/* What is typed at the prompt (anything read from EXPR) has a layout
 * context of its own, like a module's body, at the column of its first
 * token, so that definitions on separate lines are separate.  It has no
 * braces: the lexer inserts the semicolons, and the end of the input ends
 * it.  Only a token that starts a line gets one, since after :type the
 * column can be one that a later token on a line reaches.  0 when not
 * reading from EXPR, -1 until the first token is read. */
static int promptColumn = 0;
static int promptRow; /* the line of the token before          */

void goOffside(int col) {
    if (indentDepth >= MAXINDENT) {
        errHead(row);
        errPrintf("Too many levels of program nesting");
        errFail();
    }
    layout[++indentDepth] = col;
}

void unOffside(void) {
    indentDepth--;
}

bool canUnOffside(void) {
    return indentDepth >= 0 && layout[indentDepth] != HARD;
}

/* --------------------------------------------------------------------------
 * Main tokeniser:
 * ------------------------------------------------------------------------*/

static bool allDashes(char *s) {
    char *ptr = s;
    while (*ptr != '\0') {
        if (*ptr != '-')
            return false;
        ptr++;
    }
    return true;
}

static bool foundDashedOp = false;

/*
 * "--" only starts a one-line comment if it isn't followed by symbol chars
 * other than "-".  So tokenise anything that starts with "--" as an operator
 * and check whether the lexeme consists of all dashes or not.
 */
static void skipWhitespaceTok(void) {
    for (;;)           /* Strictly speaking, this code is  */
        if (c0 == EOF) /* a little more liberal than the   */
            return;    /* report allows ...                */
        else if (isIn(c0, SPACE))
            skip();
        else if (c0 == '{' &&
                 c1 == '-') { /* (potentially) nested comment     */
            int nesting = 1;
            int origRow = row; /* Save original row number         */
            skip();
            skip();
            while (nesting > 0 && c0 != EOF)
                if (c0 == '{' && c1 == '-') {
                    skip();
                    skip();
                    nesting++;
                } else if (c0 == '-' && c1 == '}') {
                    skip();
                    skip();
                    nesting--;
                } else
                    skip();
            if (nesting > 0) {
                errHead(origRow);
                errPrintf("Unterminated nested comment {- ...");
                errFail();
            }
        } else if (c0 == '-' && c1 == '-') { /* One line comment...   */
            /* ..possibly, could also be the start of an operator, so 
               tokenise the operator symbol & check whether it
               consists of all dashes or not. */
            readOperator();
            if (!allDashes(tokenStr)) {
                /* Yep, return (with the operator in the token buffer). */
                foundDashedOp = true;
                return;
            } else {
                /* Reset token buffer */
                startToken();
            }

            while (c0 != '\n' && c0 != EOF) {
                skip();
            }
            if (c0 == '\n')
                skip();
        } else
            return;
}

static bool firstToken;  /* Set to true for first token      */
static int firstTokenIs; /* ... with token value stored here */

/* The token of the reserved word or symbol t, or 0 if it is not one */
static int reservedToken(const struct reserved *table, const Text *texts,
                         size_t n, Text t) {
    for (size_t i = 0; i < n; i++)
        if (texts[i] == t)
            return table[i].token;
    return 0;
}

static bool isReserved(const struct reserved *table, size_t n, const char *s,
                       size_t len) {
    for (size_t i = 0; i < n; i++)
        if (strlen(table[i].name) == len && strncmp(table[i].name, s, len) == 0)
            return true;
    return false;
}

/* Is the len bytes at s a reserved word, or a reserved symbol?  These
 * read only the tables, so they are safe while the lexer is busy */
bool isReservedWord(const char *s, size_t len) {
    return isReserved(reservedWords, NUM_RESERVED_WORDS, s, len);
}

bool isReservedSymbol(const char *s, size_t len) {
    return isReserved(reservedSymbols, NUM_RESERVED_SYMBOLS, s, len);
}

int yylex(void) {
    static bool insertOpen = false;
    static bool insertClose = false;
    static bool insertedToken = false;
    static bool inADo = false;
    static Text textRepeat;
    bool readingRepeat =
        repeatStr &&
        (reading == KEYBOARD || reading == NOKEYBOARD || reading == STRING);

#define lookAhead(t)                                                           \
    {                                                                          \
        skipWhitespaceTok();                                                   \
        insertOpen = (c0 != '{');                                              \
        inADo = (t == DO);                                                     \
        return t;                                                              \
    }

    if (firstToken) { /* Special case for first token     */
        indentDepth = (-1);
        firstToken = false;
        insertOpen = false;
        insertedToken = false;
        inADo = false;
        promptColumn = firstTokenIs == EXPR ? -1 : 0;
        if (readingRepeat)
            textRepeat = findText(repeatStr);
        return firstTokenIs;
    }

    if (insertOpen) { /* insert `soft' opening brace      */
        insertOpen = false;
        insertedToken = true;
        /* If the indentation of a nested layout context is
           not more indented than the current/enclosing, 
           empty braces are inserted.
           
           cf. Section B.3 (note 2) of the Haskell98 report.

           Extension: adopt GHC's special (and useful) handling of
           the following (comment straight out of ghc/compiler/parser/Lex.lhs):
           
           There's also a special hack in here to deal with

               do
                ....
                e $ do
                blah

           i.e. the inner context is at the same indentation level as the outer
           context.  This is strictly illegal according to Haskell 98, but
           there's a lot of existing code using this style and it doesn't make
           any sense to disallow it, since empty 'do' lists don't make sense.
        */
        {
            int outer = indentDepth >= 0 ? layout[indentDepth] : promptColumn;
            insertClose = (indentDepth >= 0 || promptColumn > 0) &&
                          (inADo ? column < outer : column <= outer);
        }
        if (!insertClose) {
            goOffside(column);
        }
        push(yylval = mkInt(row));
        return '{';
    }

    if (insertClose) {
        insertOpen = false;
        insertClose = false;
        insertedToken = false;
        push(yylval = mkInt(row));
        return '}';
    }

    /* ----------------------------------------------------------------------
     * Skip white space, and insert tokens to support layout rules as reqd.
     * --------------------------------------------------------------------*/

    if (!foundDashedOp)      /* lookAhead may have read one already, and    */
        skipWhitespaceTok(); /* skipping again would overwrite it        */
    startColumn = column;
    push(yylval = mkInt(row)); /* default token value is line no.  */
    /* subsequent changes to yylval must also set top() to the same value  */

    if (indentDepth >= 0) {        /* layout rule(s) active ?          */
        if (insertedToken) {       /* avoid inserting multiple `;'s    */
            insertedToken = false; /* or putting `;' after `{'         */
        } else if (layout[indentDepth] != HARD) {
            if (column < layout[indentDepth]) {
                unOffside();
                return '}';
            } else if (column == layout[indentDepth] && c0 != EOF) {
                insertedToken = true;
                return ';';
            }
        }
    } else if (promptColumn < 0) { /* the first token at the prompt     */
        promptColumn = column;
    } else if (promptColumn > 0) { /* a line that starts in its column  */
        if (insertedToken) {
            insertedToken = false;
        } else if (column == promptColumn && row != promptRow && c0 != EOF) {
            insertedToken = true;
            return ';';
        }
    }
    promptRow = row;

    /* ----------------------------------------------------------------------
     * Now try to identify token type:
     * --------------------------------------------------------------------*/

    if (foundDashedOp) {
        /* as it turns out, skipping whitespace turned up an operator. */
        top() = yylval = ap(VAROPCELL, findText(tokenStr));
        foundDashedOp = false;
        return VAROP;
    }

    switch (c0) {
    case EOF:
        return 0; /* End of file/input       */

    case '(':
        skip();
        return '(';
    case ')':
        skip();
        return ')';
    case ',':
        skip();
        return ',';
    case ';':
        skip();
        return ';';
    case '[':
        skip();
        return '[';
    case ']':
        skip();
        return ']';
    case '`':
        skip();
        return '`';
    case '{':
        goOffside(HARD);
        skip();
        return '{';
    case '}':
        if (indentDepth < 0) {
            errHead(row);
            errPrintf("Misplaced `}'");
            errFail();
        }
        if (layout[indentDepth] == HARD) /* skip over hard }*/
            skip();
        unOffside(); /* otherwise, we have to insert a }*/
        return '}';  /* to (try to) avoid an error...   */

    /* Character and string literals                                   */
    case '\'':
        top() = yylval = readChar();
        return CHARLIT;

    case '\"':
        top() = yylval = readString();
        return STRINGLIT;
    default:
        break;
    }

    if (isConStart(c0)) {      /* Look for qualified name         */
        Text it = readIdent(); /* No keyword begins with LARGE ...*/
        if (c0 == '.' && (isIdStart(c1) || isIn(c1, SYMBOL))) {
            Text it2 = NIL;
        loop:
            skip();                 /* Skip qualifying dot             */
            if (isIn(c0, SYMBOL)) { /* Qualified operator */
                it2 = readOperator();
                if (opType == CONOP) {
                    top() = yylval = mkQConOp(it, it2);
                    return QCONOP;
                } else {
                    top() = yylval = mkQVarOp(it, it2);
                    return QVAROP;
                }
            } else { /* Qualified identifier */
                it2 = readIdent();
                if (identType == CONID) {
                    top() = yylval = mkQCon(it, it2);
                    if (c0 == '.' && isIn(c0, (SMALL | LARGE | SYMBOL))) {
                        it = mkNestedQual(yylval);
                        goto loop;
                    }
                    return QCONID;
                } else {
                    top() = yylval = mkQVar(it, it2);
                    return QVARID;
                }
            }
        } else {
            top() = yylval = mkCon(it);
            return identType;
        }
    }
    if (isIdStart(c0)) {
        Text it = readIdent();

        int token = reservedToken(reservedWords, reservedWordTexts,
                                  NUM_RESERVED_WORDS, it);
        if (token == OF || token == WHERE || token == LET || token == DO)
            lookAhead(token);
        if (token != 0)
            return token;

        if (it == textRepeat && readingRepeat)
            return repeatLast();

        top() = yylval = ap((identType == CONID ? CONIDCELL : VARIDCELL), it);
        return identType;
    }

    if (isIn(c0, SYMBOL)) {
        Text it = readOperator();

        int token = reservedToken(reservedSymbols, reservedSymbolTexts,
                                  NUM_RESERVED_SYMBOLS, it);
        if (token != 0)
            return token;
        if (it == textMinus)
            return '-';
        if (it == textPlus)
            return '+';
        if (it == textBang)
            return '!';
        if (it == textDot)
            return '.';
        if (it == textRepeat && readingRepeat)
            return repeatLast();

        top() = yylval = ap((opType == CONOP ? CONOPCELL : VAROPCELL), it);
        return opType;
    }

    if (isIn(c0, DIGIT)) {
        top() = yylval = readNumber();
        return NUMLIT;
    }

    errHead(row);
    errPrintf("Unrecognised character `\\%d' in column %d", ((int)c0), column);
    errFail();
    return 0; /*NOTREACHED*/
}

bool isModuleId(char *s) {
    Char c;
    do {
        c = ExtractChar(s);
        if (!isConStart(c))
            return false;
        do {
            c = ExtractChar(s);
        } while (isIdCont(c));
    } while (c == '.');
    return (c == '\0');
}

/* Obtain last expression entered */
static bool usedRepeat = false; /* has the input used repeatStr?   */

static int repeatLast(void) {
    usedRepeat = true;
    if (isNull(yylval = getLastExpr())) {
        errHead(row);
        errPrintf("Cannot use %s without any previous input", repeatStr);
        errFail();
    }
    return REPEAT;
}

Syntax defaultSyntax(Text t) {
    char *s = textToStr(t);
    Char c = ExtractChar(s);
    return isIn(c, SYMBOL) ? DEF_OPSYNTAX : APPLIC;
}

Syntax syntaxOf(Name n) {
    if (nameRec(n)->syntax == NO_SYNTAX) /* Return default if no syntax set */
        return defaultSyntax(nameRec(n)->text);
    return nameRec(n)->syntax;
}

/* --------------------------------------------------------------------------
 * main entry points to parser/lexer:
 * ------------------------------------------------------------------------*/

/* Parse input with given first tok, determining whether to read a script or an
 * expression */
static void parseInput(int startWith) {
    firstToken = true;
    firstTokenIs = startWith;

    clearStack();
    /* This can only be parser overflow, as all syntax errors are caught in the
     * parser */
    if (yyparse()) {
        errHead(row);
        errPrintf("Parser overflow");
        errFail();
    }
    drop();
    if (!stackEmpty()) /* stack should now be empty        */
        internal("parseInput");
}

void parseScriptString(char *buf) {
    resetInput();
    stringInput(buf);
    parseInput(SCRIPT);
}

/* Read the script nm; len sets the target for the progress report */
bool parseScript(char *nm, long len) {
    resetInput();
    if (fileInput(nm, len)) {
        /* File successfully located, change 'scriptFile' so that error messages
        * are reported relative to this file.
        */
        scriptFile = nm;
        parseInput(SCRIPT);
        return true;
    }
    return false;
}

void parseExp(void) {
    inputExpr = NIL;
    inputBinds = NIL;
    parseInput(EXPR);
    if (nonNull(inputBinds) || isNull(inputExpr)) { /* or let {} */
        errHead(row);
        errPrintf("Expected an expression, not a definition");
        errFail();
    }
    setLastExpr(inputExpr);
}

/* --------------------------------------------------------------------------
 * Definitions typed at the prompt:
 *
 * The prompt reads either an expression or definitions, which it keeps as
 * their source text.  An expression is read inside the ones it uses, as
 * if written let d1 in let d2 in ... in e (see withPromptDefns), so a
 * later definition of a name hides an earlier one, as in GHCi, and each
 * expression evaluates the definitions afresh.  Text, not cells, because
 * the names and strings read at the prompt are dropped with the rest of
 * its storage before the next line is read.
 * ------------------------------------------------------------------------*/

static char **promptDefns = 0; /* source of each, oldest first      */
static int numDefns = 0;
static int maxDefns = 0;
static List promptDecls = NIL; /* promptDefns read again            */

/* Read the console line, an expression into inputExpr or definitions into
 * inputBinds */
void parsePromptInput(void) {
    inputExpr = NIL;
    inputBinds = NIL;
    usedRepeat = false;
    parseInput(EXPR);
    if (nonNull(inputExpr))
        setLastExpr(inputExpr);
    else if (usedRepeat) {
        errHead(row);
        errPrintf("Cannot use %s in a definition", repeatStr);
        errFail();
    }
}

/* Keep the definitions just read from the console */
void keepPromptDefns(void) {
    if (numDefns == maxDefns) {
        int max = maxDefns ? 2 * maxDefns : 16;
        char **ds = realloc(promptDefns, (size_t)max * sizeof(char *));
        if (!ds)
            fatal("keepPromptDefns");
        promptDefns = ds;
        maxDefns = max;
    }
    promptDefns[numDefns++] = strCopy(consoleText ? consoleText : "");
}

/* Read the definitions kept from the prompt again: a list of lists of
 * equations, the newest first.  Each is read as it was typed, which
 * cannot fail, since the scope it was checked in is the scope it is read
 * in: forgetPromptDefns() drops them when the current module changes. */
List readPromptDefns(void) {
    int i;
    promptDecls = NIL;
    for (i = 0; i < numDefns; i++) {
        stringInput(promptDefns[i]);
        inputBinds = NIL;
        parseInput(EXPR);
        promptDecls = cons(inputBinds, promptDecls);
    }
    inputBinds = NIL;
    return promptDecls;
}

void forgetPromptDefns(void) {
    while (numDefns > 0)
        free(promptDefns[--numDefns]);
    promptDecls = NIL;
}

int numPromptDefns(void) {
    return numDefns;
}

const char *promptDefn(int i) {
    return promptDefns[i];
}

void parseContext(void) {
    parseInput(CTXT);
}

static Cell *const inputRoots[] = {
    &tyconDefns,   &typeInDefns,   &kindSigDefns,   &valDefns,
    &classDefns,   &instDefns,     &selDefns,       &genDefns,
    &primDefns,    &unqualImports, &foreignImports, &foreignExports,
    &defaultDefns, &evalDefaults,  &inputExpr,      &inputBinds,
    &promptDecls,  &varMinus,      &varPlus,        &varBang,
    &varDot,       &varHiding,     &varQualified,   &varAsMod,
    &conMain,      &imps,
};

void installInput(void) {
    registerRoots(inputRoots);
    /* findText only reads the names */
    for (size_t i = 0; i < NUM_RESERVED_WORDS; i++)
        reservedWordTexts[i] = findText((char *)reservedWords[i].name);
    for (size_t i = 0; i < NUM_RESERVED_SYMBOLS; i++)
        reservedSymbolTexts[i] = findText((char *)reservedSymbols[i].name);
    textMinus = findText("-");
    textPlus = findText("+");
    textBang = findText("!");
    textDot = findText(".");
    textPrelude = findText(STD_PRELUDE_CUPID);
    textUserPrelude = findText(STD_PRELUDE);
    textNum = findText("Num");
    textHiding = findText("hiding");
    textQualified = findText("qualified");
    textExport = findText("export");
    textCCall = findText("ccall");
    textSafe = findText("safe");
    textUnsafe = findText("unsafe");
    textThreadsafe = findText("threadsafe");
#if STDCALL_SUPPORTED
    textStdcall = findText("stdcall");
#endif
    textAsMod = findText("as");
    varMinus = mkVar(textMinus);
    varPlus = mkVar(textPlus);
    varBang = mkVar(textBang);
    varDot = mkVar(textDot);
    varHiding = mkVar(textHiding);
    varQualified = mkVar(textQualified);
    varAsMod = mkVar(textAsMod);
    conMain = mkCon(findText("Main"));
    evalDefaults = NIL;

    resetInput();
}

void resetInput(void) {
    tyconDefns = NIL;
    typeInDefns = NIL;
    kindSigDefns = NIL;
    valDefns = NIL;
    classDefns = NIL;
    instDefns = NIL;
    selDefns = NIL;
    genDefns = NIL;
    primDefns = NIL;
    unqualImports = NIL;
    foreignCount = 0;
    foreignImports = NIL;
    foreignExports = NIL;
    defaultDefns = NIL;
    defaultLine = 0;
    inputExpr = NIL;
    imps = NIL;
    closeAnyInput();
}

/* Force the lexer to see end-of-file, so an interrupted keyboard read
 * unwinds instead of blocking. */
void breakInput(void) {
    if (reading == KEYBOARD)
        c0 = EOF;
}

/*-------------------------------------------------------------------------*/
