/*
 * The Cupid evaluator / command interpreter + support functions.
 *
 * The Hugs 98 system is Copyright (c) Mark P Jones, Alastair Reid, the
 * Yale Haskell Group, and the OGI School of Science & Engineering at OHSU,
 * 1994-2003, All rights reserved.  It is distributed as free software under
 * the license in the file "License", which is included in the distribution.
 *
 */
#include "prelude.h"
#include "storage.h"
#include "connect.h"
#include "errors.h"
#include "script.h"
#include "output.h"
#include "strutil.h"
#include "opts.h"
#include "machdep.h"
#include "evaluator.h"
#include "scc.h"
#include "subst.h"
#include "input.h"
#include "static.h"
#include "char.h"
#include "ffi.h"
#include "prims/builtin.h"

#if HAVE_WINDOWS_H
# include <windows.h>
#endif

/* --------------------------------------------------------------------------
 * Flags and options:
 *
 * Note: definitions here are restricted to interpreter state that's independent
 *       of the UI used.
 *
 * ------------------------------------------------------------------------*/
int hpSize = DEFAULTHEAP; /* Desired heap size               */
char *cupidPath = 0;      /* String for file search path     */
char *cupidSuffixes = 0;  /* Source filename suffixes        */

/* --------------------------------------------------------------------------
 * Evaluator initialization:
 * ------------------------------------------------------------------------*/
void startEvaluator(void) {
    initScripts();

    cupidPath = uniqPath(strCopy(CUPIDPATH));
    cupidSuffixes = strCopy(CUPIDSUFFIXES);
}

/* --------------------------------------------------------------------------
 * Shutdown evaluator.
 * ------------------------------------------------------------------------*/
void stopEvaluator(void) {
    /* Let go of dynamic storage */
    if (cupidPath) {
        free(cupidPath);
        cupidPath = 0;
    }
    if (cupidSuffixes) {
        free(cupidSuffixes);
        cupidSuffixes = 0;
    }
    if (prompt) {
        free(prompt);
        prompt = 0;
    }
    if (repeatStr) {
        free(repeatStr);
        repeatStr = 0;
    }
}

/* --------------------------------------------------------------------------
 * Compiling and running an expression:
 *
 * The prompt and running a file both take an expression, check it against the
 * module it is to run in and build its graph; what they do with the result
 * is where they differ, so the three steps they share are here.
 * ------------------------------------------------------------------------*/

/* Prepare to read input to check in module m */
static void startInput(Module m) {
    setCurrModule(m);
    scriptFile = 0;
    startNewScript(0); /* Enables recovery of storage      */
                       /* allocated during evaluation      */
}

/* Check inputExpr, read in the current module, whose outermost promptLets
 * lets are definitions made at the prompt */
static Type checkInputExpr(int promptLets) {
    checkExp();
    defaultDefns = evalDefaults;
    return typeCheckExp(true, promptLets);
}

/* Check the expression waiting in the input buffer, in module m */
static Type typeInputExpr(Module m) {
    startInput(m);
    parseExp();
    return checkInputExpr(0);
}

static int numWrapped = 0; /* lets withPromptDefns() put round inputExpr */

/* --------------------------------------------------------------------------
 * The variables an expression at the prompt uses, read from its syntax as
 * the parser left it, before scopes are analysed.  This errs only one
 * way: a form not taken apart below is searched whole, as if every
 * variable in it were free, which at worst keeps a definition the
 * expression does not need; a variable taken for bound when it is not
 * would leave out one that it does need.
 * ------------------------------------------------------------------------*/

static List freeVarsIn(Cell, List, List);

/* Add v to vs, unless it is in bound or already in vs */
static List addVar(Cell v, List bound, List vs) {
    if (isNull(varIsMember(textOf(v), bound)) &&
        isNull(varIsMember(textOf(v), vs)))
        vs = cons(v, vs);
    return vs;
}

/* Add to vs the variables that the pattern p binds: every variable in it,
 * except a field name in C {f = p} and what is in the type of p :: t */
static List patVarsIn(Cell p, List vs) {
    while (isPair(p)) {
        switch (whatIs(p)) {
        case VARIDCELL:
        case VAROPCELL:
            return addVar(p, NIL, vs);
        case ESIGN:
            p = fst(snd(p));
            break;
        case CONFLDS: { /* each field is f = p, or a pun f, which binds f */
            List fs = snd(snd(p));
            for (; nonNull(fs); fs = tl(fs))
                vs = patVarsIn(isVar(hd(fs)) ? hd(fs) : snd(hd(fs)), vs);
            return vs;
        }
        default:
            if (isBoxTag(fst(p)))
                return vs;
            vs = patVarsIn(fst(p), vs);
            p = snd(p);
            break;
        }
    }
    return vs;
}

/* Add to bound the variables that the declarations ds define */
static List definedBy(List ds, List bound) {
    for (; nonNull(ds); ds = tl(ds)) {
        Cell d = hd(ds);
        if (fst(d) == FUNBIND) {
            Cell f = getHead(fst(snd(d)));
            if (isVar(f))
                bound = addVar(f, NIL, bound);
        } else if (fst(d) == PATBIND)
            bound = patVarsIn(fst(snd(d)), bound);
    }
    return bound;
}

/* Add to vs the variables that the declarations ds use and that are not
 * in bound, which holds those the declarations define */
static List declsUse(List ds, List bound, List vs) {
    for (; nonNull(ds); ds = tl(ds)) {
        Cell d = hd(ds);
        if (fst(d) == FUNBIND) /* the arguments are bound in the rhs */
            vs = freeVarsIn(snd(snd(d)), patVarsIn(fst(snd(d)), bound), vs);
        else if (fst(d) == PATBIND)
            vs = freeVarsIn(snd(snd(d)), bound, vs);
        else
            vs = freeVarsIn(d, bound, vs);
    }
    return vs;
}

/* Add to vs the variables that the qualifiers qs of a list comprehension
 * or a do, followed by e, use and that are not in bound */
static List qualsUse(List qs, Cell e, List bound, List vs) {
    for (; nonNull(qs); qs = tl(qs)) {
        Cell q = hd(qs);
        switch (whatIs(q)) {
        case FROMQUAL: /* p <- e binds p in what follows */
            vs = freeVarsIn(snd(snd(q)), bound, vs);
            bound = patVarsIn(fst(snd(q)), bound);
            break;
        case QWHERE: /* let ds */
            bound = definedBy(snd(q), bound);
            vs = declsUse(snd(q), bound, vs);
            break;
        default:
            vs = freeVarsIn(q, bound, vs);
            break;
        }
    }
    return freeVarsIn(e, bound, vs);
}

/* Add to vs the variables free in e that are not in bound */
static List freeVarsIn(Cell e, List bound, List vs) {
    while (isPair(e)) {
        switch (whatIs(e)) {
        case VARIDCELL:
        case VAROPCELL:
            return addVar(e, bound, vs);
        case LAMBDA: /* \ps -> e, as (ps, (line, e)) */
            bound = patVarsIn(fst(snd(e)), bound);
            e = snd(snd(snd(e)));
            break;
        case CASE: { /* case e of alts, each alt (p, rhs) */
            List alts = snd(snd(e));
            vs = freeVarsIn(fst(snd(e)), bound, vs);
            for (; nonNull(alts); alts = tl(alts))
                vs = freeVarsIn(snd(hd(alts)), patVarsIn(fst(hd(alts)), bound),
                                vs);
            return vs;
        }
        case LETREC: /* let ds in e, or e where ds */
            bound = definedBy(fst(snd(e)), bound);
            vs = declsUse(fst(snd(e)), bound, vs);
            e = snd(snd(e));
            break;
        case DOCOMP:
        case COMP: /* (e, qualifiers) */
            return qualsUse(snd(snd(e)), fst(snd(e)), bound, vs);
        default:
            if (isBoxTag(fst(e)))
                return vs;
            vs = freeVarsIn(fst(e), bound, vs);
            e = snd(e);
            break;
        }
    }
    return vs;
}

/* Put inputExpr inside the definitions made at the prompt that it uses,
 * directly or through other definitions, the newest innermost so that it
 * hides the older.  Leaving out the rest keeps a pattern binding, whose
 * type the monomorphism restriction leaves open, from adding its
 * constraints to every expression typed after it. */
void withPromptDefns(void) {
    List dss = readPromptDefns(); /* newest first */
    List used = freeVarsIn(inputExpr, NIL, NIL);
    List keep = NIL;
    for (; nonNull(dss); dss = tl(dss)) {
        List defined = definedBy(hd(dss), NIL);
        List us = NIL;
        bool needed = false;
        /* What a definition is used for comes from it, not from the older
         * definitions of its name, which it hides */
        for (; nonNull(used); used = tl(used))
            if (nonNull(varIsMember(textOf(hd(used)), defined)))
                needed = true;
            else
                us = cons(hd(used), us);
        if (needed) {
            used = declsUse(hd(dss), defined, us);
            keep = cons(hd(dss), keep);
        } else
            used = us;
    }
    numWrapped = 0;
    for (keep = rev(keep); nonNull(keep); keep = tl(keep)) {
        inputExpr = ap(LETREC, pair(hd(keep), inputExpr));
        numWrapped++;
    }
}

/* How many lets withPromptDefns() put round inputExpr */
int numPromptLets(void) {
    return numWrapped;
}

/* The checked expression e as it was typed, without the lets
 * withPromptDefns() put round it, nor the dictionary parameters
 * typeCheckExp() added round those */
Cell withoutPromptDefns(Cell e) {
    int n = numWrapped;
    if (n > 0 && whatIs(e) == LAMBDA && whatIs(snd(snd(snd(e)))) == LETREC)
        e = snd(snd(snd(e)));
    for (; n > 0 && whatIs(e) == LETREC; n--)
        e = snd(snd(e));
    return e;
}

/* Check the definitions just read at the prompt, as the bindings of a let
 * whose body is (), and keep them if they pass */
static void definePrompt(void) {
    inputExpr = ap(LETREC, pair(inputBinds, nameUnit));
    withPromptDefns();
    Type type = checkInputExpr(numWrapped + 1);
    if (isPolyType(type))
        type = monotypeOf(type);
    if (whatIs(type) == QUAL) { /* a constraint no default resolves */
        errHead(0);
        errPrintf("Unresolved overloading in definition");
        errPrintf("\n*** Requires     : ");
        errContext(fst(snd(type)));
        errPrintf("\n");
        errFail();
    }
    keepPromptDefns();
}

/* Compile the checked expression and build the graph to reduce */
static void buildInputGraph(void) {
    inputExpr = ap(nameIORun, inputExpr);
    compileExp();
    clearStack();
    run(inputCode, sp);
}

/* Reset the counters before reducing */
static void startEval(void) {
    numCells = 0;
    numReductions = 0;
    numGcs = 0;
    printing = true;
    consGC = false;
}

/* Run main in module m and return the exit code the program asked for */
int runProgram(Module m) {
    Cell temp = NIL;
    int exitCode = 0;

    stringInput("main >> return () :: IO ()");
    typeInputExpr(m);
    buildInputGraph();
    startEval();

    if (nonNull(temp = evalWithNoError(pop())))
        abandon("Program execution", temp);
    if (whnfHead == nameLeft) { /* Left n  => the program exited with n */
        if (nonNull(temp = evalWithNoError(pop())))
            abandon("Program execution", temp);
        exitCode = whnfInt;
    } else /* Right () => it ran to the end        */
        drop();
    stopAnyPrinting();
    return exitCode;
}

/* After cupidIORun has given Left n, with n on the stack: n */
static int exitCodeOnStack(void) {
    Cell temp;

    if (nonNull(temp = evalWithNoError(pop())))
        abandon("Program execution", temp);
    return whnfInt;
}

/* Read a line at the prompt: evaluate an expression and print its value,
 * or keep definitions for the expressions that follow.  Return the exit
 * code an expression asked for, 1 after an uncaught exception and 0 when
 * it ran to the end */
int evaluator(Module m) {
    Type type, bd, t;
    Kinds ks = NIL;
    Cell temp = NIL;
    int exitCode = 0;

    startInput(m);
    parsePromptInput();
    if (nonNull(inputBinds)) {
        definePrompt();
        return 0;
    }
    if (isNull(inputExpr)) /* let {}: a group of no definitions */
        return 0;
    withPromptDefns();
    type = checkInputExpr(numWrapped);
    if (isPolyType(type)) {
        ks = polySigOf(type);
        bd = monotypeOf(type);
    } else
        bd = type;

    if (whatIs(bd) == QUAL) {
        errHead(0);
        errPrintf("Unresolved overloading");
        errPrintf("\n*** Type       : ");
        errType(type);
        errPrintf("\n*** Expression : ");
        errExpr(withoutPromptDefns(inputExpr));
        errPrintf("\n");
        errFail();
    }

#if PROFILING
    if (profiling)
        profilerLog("profile.hp");
    numReductions = 0;
    garbageCollect();
#endif

    if ((t = getProgType(ks, type)) != 0) {
        if (displayIO) {
            Cell printer = namePrint;
            if (useShow) {
                Cell d = resolvePred(ks, ap(classShow, t));
                if (isNull(d)) {
                    printing = false;
                    errHead(0);
                    errPrintf("Cannot find \"show\" function for IO result:");
                    errPrintf("\n*** Expression : ");
                    errExpr(withoutPromptDefns(inputExpr));
                    errPrintf("\n*** Of type    : ");
                    errType(type);
                    errPrintf("\n");
                    errFail();
                }
                printer = ap(nameShowsPrec, d);
            }
            printer = ap(ap(nameFlip, ap(printer, mkInt(MIN_PREC))), nameNil);
            printer = ap(ap(nameComp, namePutStr), printer);
            inputExpr = ap(ap(nameIOBind, inputExpr), printer);
        }
    } else {
        Cell printer = namePrint;
        if (useShow) {
            Cell d = resolvePred(ks, ap(classShow, bd));
            if (isNull(d)) {
                printing = false;
                errHead(0);
                errPrintf("Cannot find \"show\" function for:");
                errPrintf("\n*** Expression : ");
                errExpr(withoutPromptDefns(inputExpr));
                errPrintf("\n*** Of type    : ");
                errType(type);
                errPrintf("\n");
                errFail();
            }
            printer = ap(nameShowsPrec, d);
        }
        inputExpr = ap(ap(ap(printer, mkInt(MIN_PREC)), inputExpr), nameNil);
        inputExpr = ap(namePutStr, inputExpr);
    }
    buildInputGraph();
#if DEBUG_CODE
    if (debugCode) {
        Printf("evaluator() builds: ");
        printExp(stdout, top());
        Putchar('\n');
    }
#endif
    startEval();
    if (nonNull(type) && addType) {
        onto(NIL);
        pushed(0) = pushed(1);
        pushed(1) = type;
        if (nonNull(temp = evalWithNoError(pop()))) {
            abandon("Program execution", temp);
        }
        if (whnfHead == nameRight) {
            drop();
            Printf(" :: ");
            printType(stdout, pop());
        } else
            exitCode = exitCodeOnStack();
    } else {
        if (nonNull(temp = evalWithNoError(pop()))) {
            abandon("Program execution", temp);
        }
        if (whnfHead == nameLeft)
            exitCode = exitCodeOnStack();
    }
    stopAnyPrinting();
    return exitCode;
}

/* --------------------------------------------------------------------------
 * Read in prelude module(s):
 * ------------------------------------------------------------------------*/
/* Load in the Prelude module(s).
 *
 * Returns false, having printed why, when there is no search path or
 * either Prelude script is not on it; what to do then is the program's
 * decision.  An error inside a Prelude script is reported like any other
 * script error, by errFail returning to the caller's handler. */
bool loadPrelude(void) {
    char *prelLocation;
    bool listFlg;

    if (!cupidPath) {
        Printf("Cupid search path not defined\n");
        return false;
    }

    if (!(prelLocation = findMPathname(STD_PRELUDE_CUPID))) {
        Printf("%s not found on current path: \"%s\"\n", STD_PRELUDE_CUPID,
               cupidPath);
        return false;
    }
    addScriptName(prelLocation, false);

    /* add the H98 Prelude module to the stack */
    if (!(prelLocation = findMPathname(STD_PRELUDE))) {
        Printf("%s not found on current path: \"%s\"\n", STD_PRELUDE,
               cupidPath);
        return false;
    }
    addScriptName(prelLocation, false);

    installSubsystems();

    /* Hack to temporarily turn off 'listScripts' feature. */
    listFlg = listScripts;
    listScripts = false;
    readScripts(0);
    listScripts = listFlg;
    return true;
}

/* --------------------------------------------------------------------------
 * The interpreter's lifecycle: one row per subsystem, naming its hook for
 * each of the five phases; a null hook means nothing to do in that phase.
 * Every phase runs the rows in this order.  The order matters for install:
 * builtIn, for one, predefines its names in modulePrelude, which the type
 * checker's install hook creates.
 * ------------------------------------------------------------------------*/
static const Subsystem subsystems[] = {
    {"machdep", installMachdep, resetMachdep, NULL, exitMachdep, exitMachdep},
    {"storage", installStorage, resetStorage, markStorage, exitStorage, NULL},
    {"substitution", installSubstitution, resetSubstitution, markSubstitution,
     exitSubstitution, NULL},
    {"scc", installScc, resetScc, NULL, NULL, NULL},
    {"input", installInput, resetInput, NULL, NULL, breakInput},
    {"staticAnalysis", installStaticAnalysis, resetStaticAnalysis, NULL, NULL,
     NULL},
    {"typeChecker", installTypeChecker, resetTypeChecker, markTypeChecker, NULL,
     NULL},
    {"compiler", installCompiler, resetCompiler, NULL, NULL, NULL},
    {"machine", installMachine, resetMachine, NULL, exitMachine, NULL},
    {"charOps", installCharOps, NULL, markCharOps, exitCharOps, NULL},
    {"builtIn", installBuiltIn, resetBuiltIn, NULL, NULL, NULL},
    {"controlFuns", installControlFuns, resetControlFuns, markControlFuns,
     exitControlFuns, breakControlFuns},
    {"ffi", installFfi, resetFfi, NULL, NULL, NULL},
    {"script", NULL, NULL, NULL, exitScript, NULL},
};

#define NUM_SUBSYSTEMS (sizeof(subsystems) / sizeof(subsystems[0]))

void installSubsystems(void) {
    size_t i;
    for (i = 0; i < NUM_SUBSYSTEMS; i++)
        if (subsystems[i].install)
            subsystems[i].install();
}

void resetSubsystems(void) {
    size_t i;
    for (i = 0; i < NUM_SUBSYSTEMS; i++)
        if (subsystems[i].reset)
            subsystems[i].reset();
}

void markSubsystems(void) {
    size_t i;
    for (i = 0; i < NUM_SUBSYSTEMS; i++)
        if (subsystems[i].gcMark)
            subsystems[i].gcMark();
}

void exitSubsystems(void) {
    size_t i;
    for (i = 0; i < NUM_SUBSYSTEMS; i++)
        if (subsystems[i].atExit)
            subsystems[i].atExit();
}

void breakSubsystems(void) {
    size_t i;
    for (i = 0; i < NUM_SUBSYSTEMS; i++)
        if (subsystems[i].onBreak)
            subsystems[i].onBreak();
}
