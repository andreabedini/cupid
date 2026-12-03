/* --------------------------------------------------------------------------
 * Interpreter command structure
 *
 * The Hugs 98 system is Copyright (c) Mark P Jones, Alastair Reid, the
 * Yale Haskell Group, and the OGI School of Science & Engineering at OHSU,
 * 1994-2003, All rights reserved.  It is distributed as free software under
 * the license in the file "LICENSE", which is included in the distribution.
 * ------------------------------------------------------------------------*/
#ifndef __COMMAND_H__
#define __COMMAND_H__

#include "prelude.h"

typedef int Command;

struct cmd {
    char *cmdString;
    Command cmdCode;
};

extern Command readCommand(struct cmd *, Char, Char);
extern const char *commandWord(void);

#define EDIT 0
#define FIND 1
#define LOAD 2
#define ADD 3
#define RELOAD 4
#define EVAL 5
#define TYPEOF 6
#define HELP 7
#define NAMES 8
#define BADCMD 9
#define SET 10
#define QUIT 11
#define SYSTEM 12
#define CHGDIR 13
#define INFO 14
#define COLLECT 15
#define SETMODULE 16
#define BROWSE 17
#define XPLAIN 18
#define PNTVER 19
#define NOCMD 20
#define MAIN 22
#define SHOW 23
#define CODE 24
#define TRACE 25

/*-------------------------------------------------------------------------*/

#endif /* __COMMAND_H__ */
