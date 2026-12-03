/* --------------------------------------------------------------------------
 * Graph reduction engine, code generation and execution
 *
 * The Hugs 98 system is Copyright (c) Mark P Jones, Alastair Reid, the
 * Yale Haskell Group, and the OGI School of Science & Engineering at OHSU,
 * 1994-2003, All rights reserved.  It is distributed as free software under
 * the license in the file "License", which is included in the distribution.
 * ------------------------------------------------------------------------*/

#include "prelude.h"
#include "storage.h"
#include "connect.h"
#include "errors.h"
#include "opts.h" /* IWYU pragma: keep -- declares debugCode, defined here under DEBUG_CODE */
#if DEBUG_CODE
# include "output.h" /* printExp, for the disassembler's headings */
#endif
#include <setjmp.h>

#if DEBUG_CODE
bool debugCode = false; /* true => print G-code to screen  */
#endif
bool traceEval = false; /* :trace => print each name entered and each
                           instruction run, while it evaluates */

int evalDepth; /* depth of nested eval()'s        */

/* --------------------------------------------------------------------------
 * C stack overflow detection:
 *
 * When stackCheck (storage.h) fails it calls cStackCheck() below, which reports
 * "Control stack overflow" through the usual error path (cupidStackOverflow(),
 * storage.c) instead of letting the recursion run off the end of the stack and
 * segfault.
 *
 * CStackBase (machdep.c) is recorded once, very early in main(); it is
 * also used by the conservative collector.  The usable size of the
 * stack comes from getrlimit(RLIMIT_STACK): read lazily, on the first
 * check, so that a test harness which lowers the limit with setrlimit()
 * before exec (as tests/run-tests does for NAME.stack) is honoured.
 * When the limit is unavailable or unlimited we fall back to a
 * conservative 8 MB, the default stack size on every supported target.
 * All supported targets grow the C stack downward (see STACK_DIRECTION
 * in sysdeps.h), so the limit is the top of the stack minus the usable
 * size.  The top is not CStackBase: the rlimit counts the whole stack,
 * and exec puts the argument and environment strings above main()'s
 * frame (cStackTop below).
 *
 * STACK_MARGIN is headroom kept below the computed limit: room for the
 * deepest primitive that still runs after stackCheck trips, plus the
 * error-reporting path itself (formatting and printing the message,
 * which recurses a little to show the expression being evaluated).
 * 64 KB was chosen empirically: measurements on this build showed under
 * 8 KB of further C stack use between a stackCheck tripping in eval()
 * and the error message reaching the user, so 64 KB leaves a wide
 * safety factor for the deeper recursions in the type checker and
 * compiler passes.
 * ------------------------------------------------------------------------*/
#if HAVE_SYS_RESOURCE_H
# include <sys/resource.h>
extern char **environ;
#endif
#if IS_WINDOWS
# include <windows.h> /* GetCurrentThreadStackLimits */
#endif

#define STACK_MARGIN (64 * 1024)           /* headroom kept below the limit   */
#define FALLBACK_C_STACK (8 * 1024 * 1024) /* used when the rlimit is unknown */

char *cStackLimit = (char *)(-1); /* lowest address considered safe; */
                                  /* see stackCheck in storage.h     */

#if IS_WINDOWS
/* Windows knows the bounds of the thread's stack, fixed when the program
 * was linked, and nothing lies on it above main()'s frame. */
static void initCStackLimit(void) {
    ULONG_PTR low, high;
    GetCurrentThreadStackLimits(&low, &high);
    cStackLimit = (char *)low + STACK_MARGIN;
}
#else
/* The top of the stack, as far as it can be found: the end of the
 * highest environment string, which on Linux, macOS and the BSDs lies
 * above the argument strings and below only the program's path.  The
 * environment can be tens of kilobytes; left out, it is taken from the
 * margin, and a deep recursion then runs off the stack before the check
 * trips.  A string further away than the usable size was moved off the
 * stack by setenv() and does not count. */
static char *cStackTop(unsigned usable) {
    char *base = (char *)CStackBase;
    char *top = base;
# if HAVE_SYS_RESOURCE_H
    for (char **e = environ; e && *e; e++) {
        char *end = *e + strlen(*e) + 1;
        if (end > top && (size_t)(end - base) < usable) {
            top = end;
        }
    }
# endif
    return top;
}

static void initCStackLimit(void) {
    unsigned usable = FALLBACK_C_STACK;
# if HAVE_SYS_RESOURCE_H
    struct rlimit rl;
    if (getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY) {
        usable = (unsigned)rl.rlim_cur;
    }
# endif
    if (usable <= STACK_MARGIN) {     /* absurdly small rlimit; keep */
        usable = STACK_MARGIN + 4096; /* a sliver of headroom anyway */
    }
    cStackLimit = cStackTop(usable) - (usable - STACK_MARGIN);
}
#endif

/* Slow path of stackCheck */
void cStackCheck(void) {
    char here;
    if (cStackLimit == (char *)(-1)) {
        initCStackLimit();
    }
    if (&here <= cStackLimit) {
        cupidStackOverflow();
    }
}

/* mkTuple(n) with n>=NUM_TUPLES */
void tooManyTupleComponents(void) {
    errHead(0);
    errPrintf("Tuples with more than %d components are not supported",
              NUM_TUPLES);
    errFail();
}

/* mkOffset(o) with o>=NUM_OFFSETS */
void tooManyOffsets(void) {
    errHead(0);
    errPrintf("Compiled code too complex");
    errFail();
}

/* --------------------------------------------------------------------------
 * Data structures for machine memory (program storage):
 * ------------------------------------------------------------------------*/

/* The instructions of the abstract machine.  run() has a handler for each,
 * in tables of NUM_INSTRS entries. */
typedef enum {
    iLOAD,
    iCELL,
    iCHAR,
    iINT,
    iDOUBLE,
    iSTRING,
    iMKAP,
    iUPDATE,
    iUPDAP,
    iEVAL,
    iRETURN,
    iTEST,
    iGOTO,
    iSETSTK,
    iROOT,
    iSLIDE,
    iSTAP,
    iTABLE,
    iLEVAL,
    iRUPDAP,
    iRUPDATE,
    iFAIL,
    iALLOC,
    NUM_INSTRS
} Instr;

typedef int Label;

typedef union {
    int mint;
    Float mfloat;
    Cell cell;
    Text text;
    Addr addr;
    Instr instr;
    Label lab;
} MemCell;

typedef MemCell *Memory;
static Memory memory;
/* The code table grows by realloc, so `memory' moves.  Everything that reads
 * code goes through the accessors below, which re-index `memory' on each
 * access; the one exception is run(), which keeps a MemCell * in a register
 * for the whole of a supercombinator.  That is sound only because code is
 * generated exclusively by the load and prompt pipelines -- codeGen and
 * implementCfun, reached from compileDefns, compileExp and checkDefns --
 * and neither can run while the evaluator is on the C stack: run() itself
 * calls only eval(), the heap constructors, evalFails() and the tracer, and
 * every route
 * from eval() to the compiler would have to pass through a primitive.
 * growMemory() checks that invariant. */
DynTable *dynMemory = NULL;

void growMemory(void) {
    /* evalDepth is 0 outside evaluation and >= 1 inside eval().  A nonzero
     * depth here means code is being generated underneath a live run(),
     * whose pc the realloc below would leave dangling. */
    if (evalDepth != 0)
        internal("code generated during evaluation");
    growDynTable(dynMemory);
    memory = (Memory)(dynMemory->data);
    if (memory == 0)
        fatal("Cannot allocate program memory");
}

#define intAt(m) memory[m].mint
#define floatAt(m) memory[m].mfloat
#define cellAt(m) memory[m].cell
#define textAt(m) memory[m].text
#define setAddrAt(m, a) memory[m].addr = ((a) - (m))
#define addrAt(m) (memory[m].addr + (m))
#define instrAt(m) memory[m].instr
#define labAt(m) memory[m].lab

typedef struct CodeGen CodeGen;

static void instrNone(CodeGen *, Instr);
static void instrInt(CodeGen *, Instr, int);
static void instrDouble(CodeGen *, Instr, DoublePro);
static void instrCell(CodeGen *, Instr, Cell);
static void instrText(CodeGen *, Instr, Text);
static void instrLab(CodeGen *, Instr, Label);
static void instrCellLab(CodeGen *, Instr, Cell, Label);

static void atLabel(CodeGen *, Label);
static void endLabel(CodeGen *, Label, Label);
static void fixAddr(CodeGen *, Addr);
static void asSTART(CodeGen *);
static Label newLabel(CodeGen *, Label);
static void asEND(CodeGen *);
static void asINTEGER(CodeGen *, int);
static void asDOUBLE(CodeGen *, DoublePro);
static void asSTRING(CodeGen *, Text);
static void asCHAR(CodeGen *, int);
static void asLOAD(CodeGen *, int);
static void asALLOC(CodeGen *, int);
static void asROOT(CodeGen *, int);
static void asSETSTK(CodeGen *, int);
static void asSTAP(CodeGen *);
static void asRETURN(CodeGen *);
static void asCELL(CodeGen *, Cell);
static void asEVAL(CodeGen *);
static void asTEST(CodeGen *, Cell, Label);
static void asSLIDE(CodeGen *, int);
static void asMKAP(CodeGen *, int);
static void asUPDATE(CodeGen *, int);
static void asRUPDATE(CodeGen *);
static void asGOTO(CodeGen *, Label);

typedef struct Listing Listing;
static Addr instrSize(Addr);
static const char *instrOperands(Addr, int *);
static void collectTargets(Listing *, Addr, Addr);
static void dissassemble(Listing *, Addr, Addr);
static Addr dissInstr(Listing *, Addr);
static void printCell(Cell);
static void printTarget(const Listing *, Addr);
static void printListing(Name);

static void build(CodeGen *, Cell, int);
static void buildGuards(CodeGen *, List, int);
static int buildLoc(CodeGen *, List, int);
static void buildBignum(CodeGen *, Bignum);

static void make(CodeGen *, Cell, int, Label, Label);
static void makeCond(CodeGen *, Cell, Cell, Cell, int, Label, Label);
static void makeNumcase(CodeGen *, Triple, int, Label, Label);
static void testGuard(CodeGen *, Pair, int, Label, Label, Label);
static void testCase(CodeGen *, Pair, int, Label, Label, Label);
static void makeTests(CodeGen *,
                      void (*)(CodeGen *, Cell, int, Label, Label, Label), List,
                      int, Label, Label);

static void analyseAp(CodeGen *, Cell);
static void buildAp(CodeGen *, Cell, int, Label, bool);

static void evalString(Cell);

/* --------------------------------------------------------------------------
 * Assembler: (Low level, instruction code storage)
 *
 * Generating code for one supercombinator runs on the state below: one record,
 * which the two entry points make and hand to everything they call, so that
 * the state a function reads and writes is in its signature.
 * ------------------------------------------------------------------------*/

struct CodeGen {
    Addr startInstr;           /* first instruction after START   */
    Addr lastInstr;            /* last instr written (for peephole*/
                               /* optimisations etc.)             */
    bool newBasicBlock;        /* lastInstr ends a basic block    */
                               /* (so no peeping at lastInstr)    */
    int srsp;                  /* simulated runtime stack pointer */
    int offsPosn[NUM_OFFSETS]; /* mapping from logical to physical*/
                               /* offset positions                */
    Label nextLab;             /* next label number to allocate   */
    Addr fixups[NUM_FIXUPS];   /* fixup table maps Label -> Addr  */
    int nonRoots;              /* #args which can't get from root */
    int rootPortion;           /* portion of root used ...        */
    Name definingName;         /* name of func being defined,if any*/
    int definingArity;         /* arity of definingName           */
};

static Addr noMatch; /* address of a single FAIL instr  */

/* Opcode with no operands */
static void instrNone(CodeGen *cg, Instr opc) {
    cg->lastInstr = getMem(1);
    instrAt(cg->lastInstr) = opc;
    cg->newBasicBlock = false;
}

/* Opcode with integer operand */
static void instrInt(CodeGen *cg, Instr opc, int n) {
    cg->lastInstr = getMem(2);
    instrAt(cg->lastInstr) = opc;
    intAt(cg->lastInstr + 1) = n;
    cg->newBasicBlock = false;
}

/* Opcode with Double operand */
static void instrDouble(CodeGen *cg, Instr opc, DoublePro fl) {
    cg->lastInstr = getMem(3);
    instrAt(cg->lastInstr) = opc;
    cellAt(cg->lastInstr + 1) = part1Double(fl);
    cellAt(cg->lastInstr + 2) = part2Double(fl);
    cg->newBasicBlock = false;
}

/* Opcode with Cell operand */
static void instrCell(CodeGen *cg, Instr opc, Cell c) {
    cg->lastInstr = getMem(2);
    instrAt(cg->lastInstr) = opc;
    cellAt(cg->lastInstr + 1) = c;
    cg->newBasicBlock = false;
}

/* Opcode with Text operand */
static void instrText(CodeGen *cg, Instr opc, Text t) {
    cg->lastInstr = getMem(2);
    instrAt(cg->lastInstr) = opc;
    textAt(cg->lastInstr + 1) = t;
    cg->newBasicBlock = false;
}

/* Opcode with label operand */
static void instrLab(CodeGen *cg, Instr opc, Label l) {
    cg->lastInstr = getMem(2);
    instrAt(cg->lastInstr) = opc;
    labAt(cg->lastInstr + 1) = l;
    if (l < 0)
        internal("bad Label");
    cg->newBasicBlock = false;
}

/* Opcode with cell, label operands */
static void instrCellLab(CodeGen *cg, Instr opc, Cell c, Label l) {
    cg->lastInstr = getMem(3);
    instrAt(cg->lastInstr) = opc;
    cellAt(cg->lastInstr + 1) = c;
    labAt(cg->lastInstr + 2) = l;
    if (l < 0)
        internal("bad Label");
    cg->newBasicBlock = false;
}

/* --------------------------------------------------------------------------
 * Main low level assembler control: (includes label assignment and fixup)
 *
 * Labels are used as a simple form of continuation during the code gen:
 *  RUNON    => produce code which does not make jump at end of construction
 *  UPDRET   => produce code which performs RUPDATE at end
 *  VALRET   => produce code which performs RETURN at end
 *  other(d) => produce code which branches to label d at end
 * ------------------------------------------------------------------------*/

#define SHOULDNTFAIL (-1)
#define RUNON (-2)
#define UPDRET (-3)
#define VALRET (-4)

/* Label n is here */
static void atLabel(CodeGen *cg, Label n) {
    cg->newBasicBlock = true;
    cg->fixups[n] = getMem(0);
}

/* L is where code falling out the bottom of a construction lands */
static void endLabel(CodeGen *cg, Label d, Label l) {
    if (d == RUNON)
        atLabel(cg, l);
}

/* Resolve the label at a */
static void fixAddr(CodeGen *cg, Addr a) {
    setAddrAt(a, cg->fixups[labAt(a)]);
}

/* Initialise assembler */
static void asSTART(CodeGen *cg) {
    cg->fixups[0] = noMatch;
    cg->nextLab = 1;
    cg->startInstr = getMem(0);
    cg->lastInstr = cg->startInstr - 1;
    cg->newBasicBlock = true;
    cg->srsp = 0;
    cg->offsPosn[0] = 0;
    cg->nonRoots = 0;
    cg->rootPortion = 0;
    cg->definingName = NIL;
    cg->definingArity = 0;
}

/* Allocate new label */
static Label newLabel(CodeGen *cg, Label d) {
    if (d == RUNON) {
        if (cg->nextLab >= NUM_FIXUPS) {
            errHead(0);
            errPrintf("Compiled code too complex");
            errFail();
        }
        return cg->nextLab++;
    }
    return d;
}

/* Fix addresses in assembled code */
static void asEND(CodeGen *cg) {
    Addr pc = cg->startInstr;

    while (pc <= cg->lastInstr)
        switch (instrAt(pc)) {
        case iEVAL: /* opcodes taking no arguments      */
        case iFAIL:
        case iSTAP:
        case iRUPDATE:
        case iRUPDAP:
        case iRETURN:
            pc++;
            break;

        case iGOTO:
            fixAddr(cg, pc + 1); /* opcodes taking one argument      */
        case iSETSTK:
        case iALLOC:
        case iSLIDE:
        case iROOT:
        case iLOAD:
        case iLEVAL:
        case iCELL:
        case iCHAR:
        case iINT:
        case iSTRING:
        case iMKAP:
        case iUPDATE:
        case iUPDAP:
            pc += 2;
            break;

        case iDOUBLE:
            pc += 3;
            break;

        case iTEST:
            fixAddr(cg, pc + 2);
            pc += 3;
            break;

        default:
            internal("fixAddrs");
        }
}

/* --------------------------------------------------------------------------
 * Assembler Opcodes: (includes simple peephole optimisations)
 *
 * Each of these emits one instruction and says what it does to the
 * simulated runtime stack pointer.
 * ------------------------------------------------------------------------*/

static void asINTEGER(CodeGen *cg, int n) {
    instrInt(cg, iINT, n);
    cg->srsp++;
}

static void asDOUBLE(CodeGen *cg, DoublePro fl) {
    instrDouble(cg, iDOUBLE, fl);
    cg->srsp++;
}

static void asSTRING(CodeGen *cg, Text t) {
    instrText(cg, iSTRING, t);
    cg->srsp++;
}

static void asCHAR(CodeGen *cg, int n) {
    instrInt(cg, iCHAR, n);
    cg->srsp++;
}

static void asLOAD(CodeGen *cg, int n) {
    instrInt(cg, iLOAD, n);
    cg->srsp++;
}

static void asALLOC(CodeGen *cg, int n) {
    instrInt(cg, iALLOC, n);
    cg->srsp += n;
}

static void asROOT(CodeGen *cg, int n) {
    instrInt(cg, iROOT, n);
    cg->srsp++;
}

static void asSETSTK(CodeGen *cg, int n) {
    instrInt(cg, iSETSTK, n);
    cg->srsp = n;
}

static void asSTAP(CodeGen *cg) {
    instrNone(cg, iSTAP);
    cg->srsp--;
}

static void asRETURN(CodeGen *cg) {
    instrNone(cg, iRETURN);
}

static void asCELL(CodeGen *cg, Cell c) {
    instrCell(cg, iCELL, c);
    cg->srsp++;
}

/* Peephole optimisations are unsafe if we're at the start of a new
   'basic block' (newBasicBlock is true) -- e.g.,

        f a b = if (if a then True else b) then foo else bar

   After having emitted the code for the conditional, we want to evaluate
   it, BUT we better _not_ look at the last instruction of the code
   comprising the conditional expression and decide whether or not to
   peephole the EVAL into an LEVAL.
*/

/* Load and eval stack element */
static void asEVAL(CodeGen *cg) {
    if (!cg->newBasicBlock && instrAt(cg->lastInstr) == iLOAD)
        /* Peephole optimisation:          */
        instrAt(cg->lastInstr) = iLEVAL; /* LOAD n; EVAL ===> LEVAL n       */
    else
        instrNone(cg, iEVAL);
    cg->srsp--;
}

/* Test whnf and branch on mismatch */
static void asTEST(CodeGen *cg, Cell c, Label l) {
    switch (whatIs(c)) {
    case TUPLE:
        return; /* typing guarantees that tags will*/
        /* match without further tests     */
    case NAME:
        if (isCfun(c) && cfunOf(c) == 0)
            return;
    default:
        break;
    }
    instrCellLab(cg, iTEST, c, l);
}

/* Slide results down stack */
static void asSLIDE(CodeGen *cg, int n) {
    if (!cg->newBasicBlock && instrAt(cg->lastInstr) == iSLIDE)
        /* Peephole optimisation:          */
        intAt(cg->lastInstr + 1) += n; /* SLIDE n;SLIDE m ===> SLIDE (n+m)*/
    else
        instrInt(cg, iSLIDE, n);
    cg->srsp -= n;
}

/* Make application nodes ... */
static void asMKAP(CodeGen *cg, int n) {
    if (!cg->newBasicBlock && instrAt(cg->lastInstr) == iMKAP)
        /* Peephole optimisation:          */
        intAt(cg->lastInstr + 1) += n; /* MKAP n; MKAP m  ===> MKAP (n+m) */
    else
        instrInt(cg, iMKAP, n);
    cg->srsp -= n;
}

/* Update node ... */
static void asUPDATE(CodeGen *cg, int n) {
    if (!cg->newBasicBlock && instrAt(cg->lastInstr) == iMKAP) {
        int m = intAt(cg->lastInstr + 1); /* Peephole optimisations:     */
        nextInstr(cg->lastInstr);
        if (m == 1) /* MKAP 1; UPDATE p ===> UPDAP p   */
            instrInt(cg, iUPDAP, n);
        else {                          /* MKAP m; UPDATE p            */
            instrInt(cg, iMKAP, m - 1); /*   ===> MKAP (m-1); UPDAP p  */
            instrInt(cg, iUPDAP, n);
        }
    } else
        instrInt(cg, iUPDATE, n);
    cg->srsp--;
}

/* Update node and return ... */
static void asRUPDATE(CodeGen *cg) {
    if (!cg->newBasicBlock && instrAt(cg->lastInstr) == iMKAP) {
        int m = intAt(cg->lastInstr + 1); /* Peephole optimisations:     */
        nextInstr(cg->lastInstr);
        if (m == 1) /* MKAP 1; RUPDATE ===> RUPDAP     */
            instrNone(cg, iRUPDAP);
        else {                          /* MKAP m; RUPDATE                 */
            instrInt(cg, iMKAP, m - 1); /*       ===> MKAP (m-1); RUPDAP   */
            instrNone(cg, iRUPDAP);
        }
    } else
        instrNone(cg, iRUPDATE);
}

/* End evaluation of expr in manner indicated by l */
static void asGOTO(CodeGen *cg, Label l) {
    switch (l) { /* inaccurate srsp */
    case UPDRET:
        asRUPDATE(cg);
        break;
    case VALRET:
        asRETURN(cg);
    case RUNON:
        break;
    default:
        instrLab(cg, iGOTO, l);
        break;
    }
}

/* --------------------------------------------------------------------------
 * Constructor function tables:
 *
 * Tables of constructor functions for enumerated types are needed to
 * produce derived instances.
 * ------------------------------------------------------------------------*/

/* Add a constructor fun table to constructors for tycon tc */
void addCfunTable(Tycon tc) {
    if (isTycon(tc) && tyconRec(tc)->what == DATATYPE) {
        List cs = tyconRec(tc)->defn;
        if (hasCfun(cs) && hasCfun(tl(cs)) && nameRec(hd(cs))->code <= 0) {
            int l = length(cs);
            Addr a = getMem(2 + l);
            instrAt(a) = iTABLE;
            intAt(a + 1) = l;
            for (l = 0; nonNull(cs); l++, cs = tl(cs)) {
                cellAt(a + l + 2) = hd(cs);
                nameRec(hd(cs))->code = a;
            }
        }
    }
}

/* Get next constructor in sequence or NIL, if none */
Name succCfun(Name n) {
    if (cfunOf(n) == 0)
        return NIL;
    else {
        int d = cfunOf(n) + 1;
        Addr a = nameRec(n)->code;
        return (d > intAt(a + 1)) ? NIL : cellAt(a + d + 1);
    }
}

/* Get next constructor in series or NIL, if none */
Name nextCfun(Name n1, Name n2) {
    if (cfunOf(n1) == 0) /* For product constructors, the   */
        return n1;       /* only possibility is n1 == n2    */
    else {
        int d = 2 * cfunOf(n2) - cfunOf(n1);
        Addr a = nameRec(n1)->code;
        return (d <= 0 || d > intAt(a + 1)) ? NIL : cellAt(a + d + 1);
    }
}

/* Get ith constructor (0<=i<m) for enumerated datatype with a representative
 * cfun n */
Name cfunByNum(Name n, int i) {
    if (cfunOf(n) == 0)
        return i == 0 ? n : NIL;
    else {
        Addr a = nameRec(n)->code;
        return (i >= 0 && i < intAt(a + 1)) ? cellAt(a + i + 2) : NIL;
    }
}

/* --------------------------------------------------------------------------
 * Disassembler:
 *
 * A listing comes in two forms.  +D, in a checks build, prints each
 * instruction at its address as the code is generated.  :code prints the
 * code of a function as the documentation quotes it: a jump target is a
 * label, L1, L2, ..., numbered by first use, and a jump to the shared FAIL
 * instruction (noMatch) says FAIL.
 * ------------------------------------------------------------------------*/

/* What operands an instruction has, after its opcode */
enum {
    OPS_NONE,      /* none                                  */
    OPS_INT,       /* an Int                                */
    OPS_DOUBLE,    /* a Double, in two words                */
    OPS_CELL,      /* a Cell                                */
    OPS_TEXT,      /* a Text                                */
    OPS_ADDR,      /* a jump target                         */
    OPS_CELL_ADDR, /* a constructor and the target to try next */
    OPS_TABLE,     /* a count n and n constructors          */
};

struct Listing {
    bool labelled; /* labels for addresses, as :code prints */
    Addr *targets; /* when labelled, the jump targets in order of first use */
    int numTargets;
};

static Listing rawListing = {false, NULL, 0}; /* for run()'s trace */

/* The name of the instruction at pc, with the kind of its operands in *ops */
static const char *instrOperands(Addr pc, int *ops) {
    switch (instrAt(pc)) {
    case iLOAD:
        *ops = OPS_INT;
        return "LOAD";
    case iLEVAL:
        *ops = OPS_INT;
        return "LEVAL";
    case iCELL:
        *ops = OPS_CELL;
        return "CELL";
    case iCHAR:
        *ops = OPS_INT;
        return "CHAR";
    case iINT:
        *ops = OPS_INT;
        return "INT";
    case iDOUBLE:
        *ops = OPS_DOUBLE;
        return "DOUBLE";
    case iSTRING:
        *ops = OPS_TEXT;
        return "STRING";
    case iMKAP:
        *ops = OPS_INT;
        return "MKAP";
    case iUPDATE:
        *ops = OPS_INT;
        return "UPDATE";
    case iRUPDATE:
        *ops = OPS_NONE;
        return "RUPDATE";
    case iUPDAP:
        *ops = OPS_INT;
        return "UPDAP";
    case iRUPDAP:
        *ops = OPS_NONE;
        return "RUPDAP";
    case iEVAL:
        *ops = OPS_NONE;
        return "EVAL";
    case iSTAP:
        *ops = OPS_NONE;
        return "STAP";
    case iRETURN:
        *ops = OPS_NONE;
        return "RETURN";
    case iTEST:
        *ops = OPS_CELL_ADDR;
        return "TEST";
    case iGOTO:
        *ops = OPS_ADDR;
        return "GOTO";
    case iSETSTK:
        *ops = OPS_INT;
        return "SETSTK";
    case iALLOC:
        *ops = OPS_INT;
        return "ALLOC";
    case iSLIDE:
        *ops = OPS_INT;
        return "SLIDE";
    case iROOT:
        *ops = OPS_INT;
        return "ROOT";
    case iFAIL:
        *ops = OPS_NONE;
        return "FAIL";
    case iTABLE:
        *ops = OPS_TABLE;
        return "TABLE";
    default:
        internal("unknown instruction");
    }
}

/* The number of words the instruction at pc takes */
static Addr instrSize(Addr pc) {
    int ops;
    instrOperands(pc, &ops);
    switch (ops) {
    case OPS_NONE:
        return 1;
    case OPS_DOUBLE:
    case OPS_CELL_ADDR:
        return 3;
    case OPS_TABLE:
        return 2 + intAt(pc + 1);
    default:
        return 2;
    }
}

/* Record the jump targets of the code from pc to end, in order of first use */
static void collectTargets(Listing *l, Addr pc, Addr end) {
    for (; pc <= end; pc += instrSize(pc)) {
        int ops, i;
        Addr target;
        instrOperands(pc, &ops);
        if (ops == OPS_ADDR)
            target = addrAt(pc + 1);
        else if (ops == OPS_CELL_ADDR)
            target = addrAt(pc + 2);
        else
            continue;
        if (target == noMatch)
            continue;
        for (i = 0; i < l->numTargets && l->targets[i] != target; i++)
            ;
        if (i == l->numTargets)
            l->targets[l->numTargets++] = target;
    }
}

/* Print disassembly of code */
static void dissassemble(Listing *l, Addr pc, Addr end) {
    while (pc <= end) {
        if (!l->labelled)
            Printf("0x%04X\t", pc);
        pc = dissInstr(l, pc);
    }
}

/* Print disassembly of instruction */
static Addr dissInstr(Listing *l, Addr pc) {
    int ops;
    const char *name = instrOperands(pc, &ops);
    bool operands = ops != OPS_NONE && ops != OPS_TABLE;
    /* +D separates fields with tabs; :code pads them as the docs do */
    const char *sep = l->labelled ? "  " : "\t";

    if (l->labelled) {
        char label[16] = "";
        int i;
        for (i = 0; i < l->numTargets; i++)
            if (l->targets[i] == pc)
                snprintf(label, sizeof label, "L%d:", i + 1);
        Printf("%-8s", label);
        if (operands)
            Printf("%-8s", name);
        else
            Printf("%s", name);
    } else
        Printf("%s%s", name, operands ? "\t" : "");

    switch (ops) {
    case OPS_INT:
        Printf("%d", intAt(pc + 1));
        break;
    case OPS_DOUBLE:
        Printf("%s",
               doubleToString(doubleFromParts(cellAt(pc + 1), cellAt(pc + 2))));
        break;
    case OPS_CELL:
        printCell(cellAt(pc + 1));
        break;
    case OPS_TEXT:
        Printf("%s", textToStr(textAt(pc + 1)));
        break;
    case OPS_ADDR:
        printTarget(l, addrAt(pc + 1));
        break;
    case OPS_CELL_ADDR:
        printCell(cellAt(pc + 1));
        Printf("%s", sep);
        printTarget(l, addrAt(pc + 2));
        break;
    default:
        break;
    }
    Putchar('\n');
    return pc + instrSize(pc);
}

/* Printable representation of Cell: a name, a tuple constructor as it is
 * written, and anything else, such as the digits of a bignum, as a number */
static void printCell(Cell c) {
    if (isName(c))
        Printf("%s", textToStr(nameRec(c)->text));
    else if (isTuple(c)) {
        int i;
        Putchar('(');
        for (i = 1; i < tupleOf(c); i++)
            Putchar(',');
        Putchar(')');
    } else
        Printf("$%d", c);
}

/* Print a jump target */
static void printTarget(const Listing *l, Addr a) {
    int i;
    if (!l->labelled) {
        Printf("0x%04X", a);
        return;
    }
    if (a == noMatch) {
        Printf("FAIL");
        return;
    }
    for (i = 0; i < l->numTargets && l->targets[i] != a; i++)
        ;
    Printf("L%d", i + 1);
}

/* Print the code codeGen made for n, with labels */
static void printListing(Name n) {
    Addr start = nameRec(n)->code;
    Addr end = nameRec(n)->codeEnd;
    Listing l = {true, NULL, 0};

    l.targets = malloc((size_t)(end - start + 1) * sizeof *l.targets);
    if (l.targets == NULL)
        fatal("Cannot allocate a listing");
    collectTargets(&l, start, end);
    Printf("%s, arity %d\n", textToStr(nameRec(n)->text), nameRec(n)->arity);
    dissassemble(&l, start, end);
    free(l.targets);
}

/* Print the code of n, and then the code of each local function lifted out
 * of it, in the order they were defined; false if n has no code of its own
 * (a primitive, a constructor or a class method) */
bool listCode(Name n) {
    Name nm;
    if (nameRec(n)->codeEnd == 0)
        return false;
    printListing(n);
    for (nm = NAMEMIN; nm < nameMax(); nm++)
        if (nm != n && nameRec(nm)->parent == n && nameRec(nm)->codeEnd != 0) {
            Putchar('\n');
            printListing(nm);
        }
    return true;
}

/* --------------------------------------------------------------------------
 * Compile expression to code which will build expression without any
 * evaluation.
 * ------------------------------------------------------------------------*/

/* Generate code which will build instance of given expression but perform no
 * evaluation */
static void build(CodeGen *cg, Cell e, int co) {
    int n;

    stackCheck();
    switch (whatIs(e)) {

    case LETREC:
        n = buildLoc(cg, fst(snd(e)), co);
        build(cg, snd(snd(e)), co + n);
        asSLIDE(cg, n);
        break;

    case FATBAR:
        build(cg, snd(snd(e)), co);
        build(cg, fst(snd(e)), co);
        asCELL(cg, nameFatbar);
        asMKAP(cg, 2);
        break;

    case COND:
        build(cg, thd3(snd(e)), co);
        build(cg, snd3(snd(e)), co);
        build(cg, fst3(snd(e)), co);
        asCELL(cg, nameIf);
        asMKAP(cg, 3);
        break;

    case GUARDED:
        buildGuards(cg, snd(e), co);
        break;

    case AP:
        buildAp(cg, e, co, SHOULDNTFAIL, false);
        break;

    case TUPLE:
    case NAME:
        asCELL(cg, e);
        break;

    case ZERONUM:
    case POSNUM:
    case NEGNUM:
        buildBignum(cg, e);
        break;

    case INTCELL:
        asINTEGER(cg, intOf(e));
        break;

    case DOUBLECELL:
        asDOUBLE(cg, doubleOf(e));
        break;

    case STRCELL:
        asSTRING(cg, textOf(e));
        break;

    case CHARCELL:
        asCHAR(cg, charOf(e));
        break;

    case OFFSET:
        asLOAD(cg, cg->offsPosn[offsetOf(e)]);
        break;

    default:
        internal("build");
    }
}

/* Generate code to compile list of guards to a conditional expr without
 * evaluation */
static void buildGuards(CodeGen *cg, List gs, int co) {
    if (isNull(gs)) {
        asCELL(cg, nameFail);
    } else {
        buildGuards(cg, tl(gs), co);
        build(cg, snd(hd(gs)), co);
        build(cg, fst(hd(gs)), co);
        asCELL(cg, nameIf);
        asMKAP(cg, 3);
    }
}

/* Generate code to build local var bindings on stack, with no eval */
static int buildLoc(CodeGen *cg, List vs, int co) {
    int n = length(vs);
    int i;

    for (i = 1; i <= n; i++)
        cg->offsPosn[co + i] = cg->srsp + i;
    asALLOC(cg, n);
    for (i = 1; i <= n; i++) {
        build(cg, hd(vs), co + n);
        asUPDATE(cg, cg->offsPosn[co + i]);
        vs = tl(vs);
    }
    return n;
}

/* Generate code to build bignum */
static void buildBignum(CodeGen *cg, Bignum b) {
    if (b == ZERONUM) {
        asCELL(cg, ZERONUM);
    } else {
        List rs = snd(b) = rev(snd(b));
        asCELL(cg, NIL);
        for (; nonNull(rs); rs = tl(rs)) {
            asCELL(cg, hd(rs));
            asMKAP(cg, 1);
        }
        snd(b) = rev(snd(b)); /* put digits back in order        */
        asCELL(cg, fst(b));
        asMKAP(cg, 1);
    }
}

/* --------------------------------------------------------------------------
 * Compile expression to code which will build expression evaluating guards
 * and testing cases to avoid building complete graph.
 * ------------------------------------------------------------------------*/

/* Code for a list of alternatives, ct being what compiles one of them:
 * each but the last lands on the next one when its test fails.
 */
static void makeTests(CodeGen *cg,
                      void (*ct)(CodeGen *, Cell, int, Label, Label, Label),
                      List tests, int co, Label f, Label d) {
    Label l1 = newLabel(cg, d);
    List xs = tests;
    while (nonNull(tl(xs))) {
        Label l2 = newLabel(cg, RUNON);
        int savesp = cg->srsp;
        ct(cg, hd(xs), co, f, l2, l1);
        atLabel(cg, l2);
        cg->srsp = savesp;
        xs = tl(xs);
    }
    ct(cg, hd(xs), co, f, f, d);
    endLabel(cg, d, l1);
}

/* Construct code to build e, given current offset co, and branch to f on
 * failure, d on completion */
static void make(CodeGen *cg, Cell e, int co, Label f, Label d) {
    stackCheck();
    switch (whatIs(e)) {

    case LETREC: {
        int n = buildLoc(cg, fst(snd(e)), co);
        if (d == UPDRET || d == VALRET)
            make(cg, snd(snd(e)), co + n, f, d);
        else {
            make(cg, snd(snd(e)), co + n, f, RUNON);
            asSLIDE(cg, n);
            asGOTO(cg, d);
        }
    } break;

    case FATBAR: {
        Label l1 = newLabel(cg, RUNON);
        Label l2 = newLabel(cg, d);
        int savesp = cg->srsp;

        make(cg, fst(snd(e)), co, l1, l2);

        atLabel(cg, l1);
        cg->srsp = savesp;
        asSETSTK(cg, cg->srsp);
        make(cg, snd(snd(e)), co, f, l2);

        endLabel(cg, d, l2);
    } break;

    case COND:
        makeCond(cg, fst3(snd(e)), snd3(snd(e)), thd3(snd(e)), co, f, d);
        break;

    case NUMCASE:
        makeNumcase(cg, snd(e), co, f, d);
        break;

    case CASE:
        make(cg, fst(snd(e)), co, SHOULDNTFAIL, RUNON);
        asEVAL(cg);
        makeTests(cg, testCase, snd(snd(e)), co, f, d);
        break;

    case GUARDED:
        makeTests(cg, testGuard, snd(e), co, f, d);
        break;

    case AP: {
        Cell h = getHead(e);
        if (h == nameAnd && argCount == 2) {
            /* x && y ==> if x then y else False      */
            makeCond(cg, arg(fun(e)), arg(e), nameFalse, co, f, d);
            break;
        } else if (h == nameOr && argCount == 2) {
            /* x || y ==> if x then True else y       */
            makeCond(cg, arg(fun(e)), nameTrue, arg(e), co, f, d);
            break;
        }
    }
        buildAp(cg, e, co, f, true);
        asGOTO(cg, d);
        break;

    case TUPLE:
    case NAME:
        asCELL(cg, e);
        asGOTO(cg, d);
        break;

    case ZERONUM:
    case POSNUM:
    case NEGNUM:
        buildBignum(cg, e);
        asGOTO(cg, d);
        break;

    case INTCELL:
        asINTEGER(cg, intOf(e));
        asGOTO(cg, d);
        break;

    case DOUBLECELL:
        asDOUBLE(cg, doubleOf(e));
        asGOTO(cg, d);
        break;

    case STRCELL:
        asSTRING(cg, textOf(e));
        asGOTO(cg, d);
        break;

    case CHARCELL:
        asCHAR(cg, charOf(e));
        asGOTO(cg, d);
        break;

    case OFFSET:
        asLOAD(cg, cg->offsPosn[offsetOf(e)]);
        asGOTO(cg, d);
        break;

    default:
        internal("make");
    }
}

/* Build code for conditional */
static void makeCond(CodeGen *cg, Cell i, Cell t, Cell e, int co, Label f,
                     Label d) {
    Label l1 = newLabel(cg, RUNON);
    Label l2 = newLabel(cg, d);
    int savesp;

    make(cg, i, co, f, RUNON);
    asEVAL(cg);

    savesp = cg->srsp;
    asTEST(cg, nameTrue, l1);
    make(cg, t, co, f, l2);

    cg->srsp = savesp;
    atLabel(cg, l1);
    make(cg, e, co, f, (d == RUNON ? d : l2));

    endLabel(cg, d, l2);
}

/* Build code for numcase */
static void makeNumcase(CodeGen *cg, Triple nc, int co, Label f, Label d) {
    Cell discr = snd3(nc);
    Cell h = getHead(discr);
    make(cg, fst3(nc), co, SHOULDNTFAIL, RUNON);
    switch (whatIs(h)) {
    case NAME:
        if (h == nameFromInt) {
            asINTEGER(cg, intOf(arg(discr)));
            make(cg, arg(fun(discr)), co, SHOULDNTFAIL, RUNON);
            asCELL(cg, namePmInt);
        } else if (h == nameFromInteger) {
            buildBignum(cg, arg(discr));
            make(cg, arg(fun(discr)), co, SHOULDNTFAIL, RUNON);
            asCELL(cg, namePmInteger);
        } else if (h == nameFromDouble) {
            asDOUBLE(cg, doubleOf(arg(discr)));
            make(cg, arg(fun(discr)), co, SHOULDNTFAIL, RUNON);
            asCELL(cg, namePmFlt);
        }
        asMKAP(cg, 3);
        asEVAL(cg);
        asTEST(cg, nameTrue, f);
        make(cg, thd3(nc), co, f, d);
        break;
    default:
        break;
    }
}

/* Produce code for guard */
static void testGuard(CodeGen *cg, Pair g, int co, Label f, Label cf, Label d) {
    if (fst(g) != nameTrue) {
        make(cg, fst(g), co, SHOULDNTFAIL, RUNON);
        asEVAL(cg);
        asTEST(cg, nameTrue, cf);
    }
    make(cg, snd(g), co, f, d);
}

/* Produce code for a case alternative: f is where to go if the match succeeds
 * but the rest fails, cf if this match fails. */
static void testCase(CodeGen *cg, Pair c, int co, Label f, Label cf, Label d) {
    int n = discrArity(fst(c));
    int i;
    asTEST(cg, fst(c), cf);
    for (i = 1; i <= n; i++)
        cg->offsPosn[co + i] = ++cg->srsp;
    make(cg, snd(c), co + n, f, d);
}

/* --------------------------------------------------------------------------
 * We frequently encounter functions which call themselves recursively with
 * a number of initial arguments preserved:
 * e.g.  (map f) []     = []
 *       (map f) (x:xs) = f x : (map f) xs
 * Lambda lifting, in particular, is likely to introduce such functions.
 * Rather than reconstructing a new instance of the recursive function and
 * its arguments, we can extract the relevant portion of the root of the
 * current redex.
 *
 * The following functions implement this optimisation.
 * ------------------------------------------------------------------------*/

/* Determine if any portion of an application can be built using a portion of
 * the root */
static void analyseAp(CodeGen *cg, Cell e) {
    if (isAp(e)) {
        analyseAp(cg, fun(e));
        if (cg->nonRoots == 0 && cg->rootPortion > 1 && isOffset(arg(e)) &&
            offsetOf(arg(e)) == cg->rootPortion - 1)
            cg->rootPortion--;
        else
            cg->nonRoots++;
    } else if (e == cg->definingName)
        cg->rootPortion = cg->definingArity + 1;
    else
        cg->rootPortion = 0;
}

/* Build application, making use of root optimisation if poss. */
static void buildAp(CodeGen *cg, Cell e, int co, Label f, bool str) {
    int nr, rp, i;

    cg->nonRoots = 0;
    analyseAp(cg, e);
    nr = cg->nonRoots;
    rp = cg->rootPortion;

    for (i = 0; i < nr; ++i) {
        build(cg, arg(e), co);
        e = fun(e);
    }

    if (0 < rp && rp <= cg->definingArity) {
        asROOT(cg, rp - 1);
    } else if (str)
        make(cg, e, co, f, RUNON);
    else
        build(cg, e, co);

    if (nr > 0) {
        asMKAP(cg, nr);
    }
}

/* --------------------------------------------------------------------------
 * Code generator entry points:
 * ------------------------------------------------------------------------*/

/* Generate code for expression e, treating return value of CAFs differently to
 * functs with args */
Addr codeGen(Name n, int arity, Cell e) {
    CodeGen state;
    CodeGen *cg = &state;

#if DEBUG_CODE
    if (debugCode) {
        Printf("------------------\n");
        if (nonNull(n))
            Printf("name=%s\n", textToStr(nameRec(n)->text));
        Printf("Arity   = %d\n", arity);
        Printf("codeGen = ");
        printExp(stdout, e);
        Putchar('\n');
    }
#endif
    asSTART(cg);
    cg->definingName = n;
    cg->definingArity = arity;
    if (nonNull(n)) {
        int i;
        for (i = 1; i <= arity; i++)
            cg->offsPosn[i] = ++cg->srsp;
        make(cg, e, arity, noMatch, (arity > 0 ? UPDRET : VALRET));
    } else {
        build(cg, e, 0);
        asRETURN(cg);
    }
    asEND(cg);
    if (nonNull(n))
        nameRec(n)->codeEnd = cg->lastInstr;
#if DEBUG_CODE
    if (debugCode) {
        Listing l = {false, NULL, 0};
        if (nonNull(n))
            Printf("name=%s\n", textToStr(nameRec(n)->text));
        dissassemble(&l, cg->startInstr, cg->lastInstr);
        Printf("------------------\n");
    }
#endif
    return cg->startInstr;
}

/* Build implementation for constr fun c. scs lists integers (1..) in incr
 * order of strict comps. */
void implementCfun(Name c, List scs) {
    int a = nameRec(c)->arity;
    if (a == 0 || isNull(scs))
        nameRec(c)->defn = c; /* Name ==> no special imp.        */
    else {
        CodeGen state;
        CodeGen *cg = &state;
        Name n = newName(inventText(), c);
        int i = 1;
        nameRec(c)->defn = pair(scs, n); /* (scs,n) => strict components    */
        nameRec(n)->arity = a;           /* Initialize name data as approp. */

        asSTART(cg); /* inaccurate cg->srsp doesn't matter  */
        asCELL(cg, c);
        for (; i <= a; i++)
            if (nonNull(scs) && intOf(hd(scs)) == i) {
                asSTAP(cg);
                scs = tl(scs);
            } else
                asMKAP(cg, 1);
        asRUPDATE(cg);
        asEND(cg);
        nameRec(n)->code = cg->startInstr;
        nameRec(n)->codeEnd = cg->lastInstr;
#if DEBUG_CODE
        if (debugCode) {
            Printf("Implement constructor ");
            printExp(stdout, c);
            Printf(" using ");
            printExp(stdout, n);
            Listing l = {false, NULL, 0};
            Printf(" with code:\n");
            dissassemble(&l, cg->startInstr, cg->lastInstr);
            Printf("------------------\n");
        }
#endif
    }
}

/* --------------------------------------------------------------------------
 * Evaluator:
 * ------------------------------------------------------------------------*/

int whnfArgs;       /* number of arguments of whnf term*/
Cell whnfHead;      /* head cell of term in whnf       */
int whnfInt;        /* value of INTCELL (in whnf)      */
Float whnfFloat;    /* value of FLOATCELL (in whnf)    */
Double whnfDouble;  /* value of DOUBLECELL (in whnf)   */
long numReductions; /* number of reductions counted    */
#if PROFILING
# define saveProducer(n)                                                       \
     {                                                                         \
         Name old = producer;                                                  \
         producer = n
# define restoreProducer()                                                     \
     producer = old;                                                           \
     if ((numReductions % profInterval) == 0)                                  \
         garbageCollect();                                                     \
     }
#else
# define saveProducer(n)   /* nothing */
# define restoreProducer() /* nothing */
#endif

static Cell exception;         /* Exception thrown                */
static jmp_buf *evalError = 0; /* jump buffer for eval errors     */

/* Whether eval() and run() print what they do: for :trace, and for +D in a
 * checks build */
static bool tracing(void) {
#if DEBUG_CODE
    return __builtin_expect(traceEval || debugCode, 0);
#else
    return __builtin_expect(traceEval, 0);
#endif
}

/* Print that eval() is entering or leaving n, indented by the height of the
 * stack below it; out of line, so the untraced path stays short */
[[gnu::cold, gnu::noinline]] static void traceName(const char *what, Name n,
                                                   StackPtr base) {
    Printf("%*s%s %s\n", base, "", what, textToStr(nameRec(n)->text));
}

/* Graph reduction evaluator.  It is compiled twice, from evalAs: once with
 * trace false, for the hot path, and once with trace true, for :trace. */
[[gnu::always_inline]] static inline void evalAs(Cell n, bool trace) {
    StackPtr base = sp;
    int ar;

    stackCheck();
    if (++evalDepth >= MAX_EVAL_DEPTH)
        cupidStackOverflow();

unw:
    switch (whatIs(n)) { /* unwind spine of application     */

    case AP:
        push(n);
        n = fun(n);
        goto unw;

    case INDIRECT:
        n = arg(n);
        allowBreak();
        goto unw;

    case NAME:
        allowBreak();
        {
            Name saveName = n;
            if (trace)
                traceName("Entering", n, base);
            if (!isCfun(n) && (ar = nameRec(n)->arity) <= (sp - base)) {
                if (ar > 0) { /* fn with args*/
                    StackPtr root;

                    push(NIL); /* rearrange   */
                    root = sp;
                    do {
                        stack(root) = arg(stack(root - 1));
                        --root;
                    } while (--ar > 0);

                    saveProducer(n);
                    if (nameRec(n)->primDef) /* reduce      */
                        (*nameRec(n)->primDef)(root);
                    else
                        run(nameRec(n)->code, root);
                    numReductions++;
                    restoreProducer();

                    sp = root; /* continue... */
                    n = pop();
                } else {                            /* CAF         */
                    if (isNull(nameRec(n)->defn)) { /* build CAF   */
                        StackPtr root = sp;
                        push(n); /* save CAF    */
                        saveProducer(n);
                        if (nameRec(n)->primDef)
                            (*nameRec(n)->primDef)(sp);
                        else
                            run(nameRec(n)->code, sp);
                        numReductions++;
                        restoreProducer();
                        nameRec(n)->defn = top();
                        sp = root; /* drop CAF    */
                    }
                    n = nameRec(n)->defn; /*already built*/
                    if (sp > base)
                        fun(top()) = n;
                }
                if (trace)
                    traceName("Leaving", saveName, base);
                goto unw;
            }
        }
        break;

    case INTCELL:
        whnfInt = intOf(n);
        break;

    case FLOATCELL:
        whnfFloat = (Float)floatOf(n);
        break;

    case DOUBLECELL:
        whnfDouble = (Double)doubleOf(n);
        break;

    case STRCELL:
        evalString(n);
        goto unw;
    default:
        break;
    }

    whnfHead = n;         /* rearrange components of term on  */
    whnfArgs = sp - base; /* stack, now in whnf ...           */
    for (ar = whnfArgs; ar > 0; ar--) {
        fun(stack(base + ar)) = n;
        n = stack(base + ar);
        stack(base + ar) = arg(n);
    }
    evalDepth--;
}

/* eval() under :trace: out of line, so that it costs the hot path nothing */
[[gnu::cold, gnu::noinline]] static void evalTraced(Cell n) {
    evalAs(n, true);
}

/* Reduce n to weak head normal form */
void eval(Cell n) {
    if (tracing())
        evalTraced(n);
    else
        evalAs(n, false);
}

/* Unwind spine of application; like eval except that we always treat the
 * expression n as if it were already in whnf. */
void unwind(Cell n) {
    whnfArgs = 0;

unw:
    switch (whatIs(n)) {
    case AP:
        push(arg(n));
        whnfArgs++;
        n = fun(n);
        goto unw;

    case INDIRECT:
        n = arg(n);
        allowBreak();
        goto unw;

    case INTCELL:
        whnfInt = intOf(n);
        break;

    case FLOATCELL:
        whnfFloat = (Float)floatOf(n);
        break;

    case DOUBLECELL:
        whnfDouble = (Double)doubleOf(n);
        break;

    case STRCELL:
        evalString(n);
        goto unw;
    default:
        break;
    }
    whnfHead = n;
}

/* Expand STRCELL at node n */
static void evalString(Cell n) {
    Text t = textOf(n);
    char *s = textToStr(t);
    Char c;
    if (*s == 0) {
        fst(n) = INDIRECT;
        snd(n) = nameNil;
        return;
    }
    c = getStrChr(&s);
    push(n); /* protect n during mkStr           */
    fst(n) = consChar(c);
    snd(n) = mkStr(t + (Text)(s - textToStr(t)));
    drop();
}

/* Overwrite node t with an indirection to r, or to what r is itself an
 * indirection to */
static void indirect(Cell t, Cell r) {
    while (isPair(r) && fst(r) == INDIRECT)
        r = snd(r);
    fst(t) = INDIRECT;
    snd(t) = r;
}

/* The application node n steps up the spine from t, the root of the current
 * call, looking through indirections: what ROOT n pushes */
static Cell spineNode(Cell t, int n) {
    while (fst(t) == INDIRECT) {
        allowBreak();
        t = arg(t);
    }
    while (0 < n--) {
        t = fun(t);
        while (fst(t) == INDIRECT) {
            allowBreak();
            t = arg(t);
        }
    }
    return t;
}

/* Print the instruction at pc, indented by the height of the stack at the
 * root of its call */
static void traceInstr(Addr pc, StackPtr root) {
    Printf("%*s0x%04X: ", root, "", pc);
    dissInstr(&rawListing, pc);
}

/* Execute the code at start, for the call whose root is stack(root).
 *
 * Each handler reads its operands at pc[1], pc[2], ..., moves pc past
 * them, or to a jump target, which is relative to the word that holds it,
 * and jumps to the handler of the next instruction through `next`.  When
 * tracing, `next` is a table that sends every instruction to `trace`
 * first, so the untraced path pays only for the choice of table. */
void run(Addr start, StackPtr root) {
    static void *const plain[NUM_INSTRS] = {
        [iLOAD] = &&load,   [iCELL] = &&cell,      [iCHAR] = &&char_,
        [iINT] = &&int_,    [iDOUBLE] = &&double_, [iSTRING] = &&string,
        [iMKAP] = &&mkap,   [iUPDATE] = &&update,  [iUPDAP] = &&updap,
        [iEVAL] = &&eval_,  [iRETURN] = &&return_, [iTEST] = &&test,
        [iGOTO] = &&goto_,  [iSETSTK] = &&setstk,  [iROOT] = &&root_,
        [iSLIDE] = &&slide, [iSTAP] = &&stap,      [iTABLE] = &&fail,
        [iLEVAL] = &&leval, [iRUPDAP] = &&rupdap,  [iRUPDATE] = &&rupdate,
        [iFAIL] = &&fail,   [iALLOC] = &&alloc,
    };
    static void *const traced[NUM_INSTRS] = {
        [0 ... NUM_INSTRS - 1] = &&trace,
    };
    void *const *next = tracing() ? traced : plain;
    const MemCell *pc = memory + start;
    Cell t;

    goto *next[pc->instr];

trace:
    traceInstr((Addr)(pc - memory), root);
    goto *plain[pc->instr];

load:
    push(stack(root + pc[1].mint));
    pc += 2;
    goto *next[pc->instr];

cell:
    push(pc[1].cell);
    pc += 2;
    goto *next[pc->instr];

char_:
    push(mkChar(pc[1].mint));
    pc += 2;
    goto *next[pc->instr];

int_:
    push(mkInt(pc[1].mint));
    pc += 2;
    goto *next[pc->instr];

double_:
    push(mkDouble(doubleFromParts(pc[1].cell, pc[2].cell)));
    pc += 3;
    goto *next[pc->instr];

string:
    push(mkStr(pc[1].text));
    pc += 2;
    goto *next[pc->instr];

mkap:
    for (int i = pc[1].mint; i > 0; i--) {
        pushed(1) = ap(pushed(0), pushed(1));
        drop();
    }
    pc += 2;
    goto *next[pc->instr];

update:
    indirect(stack(root + pc[1].mint), pop());
    pc += 2;
    goto *next[pc->instr];

updap:
    t = stack(root + pc[1].mint);
    fst(t) = pop();
    snd(t) = pop();
    pc += 2;
    goto *next[pc->instr];

rupdate:
    indirect(stack(root), top());
    return;

rupdap:
    t = stack(root);
    fst(t) = pop();
    snd(t) = top();
    return;

return_:
    return;

eval_:
    eval(pop());
    pc += 1;
    goto *next[pc->instr];

leval:
    eval(stack(root + pc[1].mint));
    pc += 2;
    goto *next[pc->instr];

stap:
    eval(pushed(1));
    sp -= whnfArgs;
    pushed(1) = ap(top(), pushed(1));
    drop();
    pc += 1;
    goto *next[pc->instr];

test:
    if (whnfHead == pc[1].cell)
        pc += 3;
    else
        pc += 2 + pc[2].addr;
    goto *next[pc->instr];

goto_:
    pc += 1 + pc[1].addr;
    goto *next[pc->instr];

setstk:
    sp = root + pc[1].mint;
    pc += 2;
    goto *next[pc->instr];

alloc:
    chkStack(pc[1].mint);
    for (int i = pc[1].mint; i > 0; i--)
        onto(ap(NIL, NIL));
    pc += 2;
    goto *next[pc->instr];

root_:
    push(spineNode(stack(root), pc[1].mint));
    pc += 2;
    goto *next[pc->instr];

slide:
    pushed(pc[1].mint) = top();
    sp -= pc[1].mint;
    pc += 2;
    goto *next[pc->instr];

fail:                /* TABLE is data, never executed */
    evalFails(root); /* throws: does not return */
}

/* Evaluate expression, returning NIL if successful, Exception value if not... */
Cell evalWithNoError(Cell e) {
    Cell caughtEx;
    jmp_buf *oldCatch = evalError;
    /* throwException() longjmps past eval(), which adjusts evalDepth and sp only
     * on normal return, so a caught exception restores both. */
    int savedDepth = evalDepth;
    StackPtr savedSp = sp;

    jmp_buf catcherr[1];
    evalError = catcherr;
    if (setjmp(catcherr[0]) == 0) {
        eval(e);
        caughtEx = NIL;
    } else
        caughtEx = exception;
    evalError = oldCatch;
    if (nonNull(caughtEx)) {
        evalDepth = savedDepth;
        sp = savedSp;
    }
    return caughtEx;
}

/* Eval of current redex fails */
void evalFails(StackPtr root) {
    Cell errorRedex = stack(root); /* get error & bypass indirections */
    while (isPair(errorRedex) && fst(errorRedex) == INDIRECT)
        errorRedex = snd(errorRedex);
    throwException(
        ap(namePatternMatchFail,
           ap(ap(ap(nameNPrint, mkInt(MIN_PREC)), errorRedex), nameNil)));
}

void throwException(Cell ex) {
    exception = ex;
    if (evalError)
        longjmp(*evalError, 1);
    else
        internal("uncaught exception");
}

/* --------------------------------------------------------------------------
 * Machine control:
 * ------------------------------------------------------------------------*/

/* Allocate the program memory and write out the FAIL every failing
 * match branches to; done once, before the Prelude is read. */
void installMachine(void) {
    /* sizes.h defines NUM_ADDRS; 0 is the upper bound (=> unbounded.) */
    /* the elements are MemCells, not pointers to them */
    dynMemory = allocDynTable(sizeof(MemCell), NUM_ADDRS, 0, "memory");
    memory = (Memory)(dynMemory->data);
    if (memory == 0)
        fatal("Cannot allocate program memory");
    /* the FAIL that every failing match branches to; it belongs to no
     * code generation run, so it is written straight out             */
    noMatch = getMem(1);
    instrAt(noMatch) = iFAIL;
}

/* Clear the exception jump buffer and the evaluator's recursion depth. */
void resetMachine(void) {
    evalError = 0;
    evalDepth = 0;
    traceEval = false; /* an error or an interrupt ends a :trace */
}

/* Free the program memory. */
void exitMachine(void) {
    if (dynMemory)
        freeDynTable(dynMemory);
}

/* ------------------------------------------------------------------------*/
