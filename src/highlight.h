/* --------------------------------------------------------------------------
 * Syntax highlighting of the line being edited at the prompt; see
 * highlight.c.
 * ------------------------------------------------------------------------*/
#ifndef __HIGHLIGHT_H__
#define __HIGHLIGHT_H__

#if USE_ISOCLINE
# include <isocline.h>

/* Define the named styles the highlighter uses */
extern void defineHighlightStyles(void);

/* Highlight the Haskell in line from byte position from to the end */
extern void highlightHaskell(ic_highlight_env_t *, const char *line, long from);

/* Highlight count bytes from position from as a command name */
extern void highlightCommand(ic_highlight_env_t *, long from, long count);
#endif

#endif /* __HIGHLIGHT_H__ */
