// vi's undo, one level. Every change to the buffer calls UndoRecord just before it touches the
// lines, so that undo can keep them and the cursor. Until undo exists the record is dropped.
#ifndef VI_UNDO_HC
#define VI_UNDO_HC

#include "buffer.HC"

// Records a change about to be made, which replaces lines first to first + count - 1, numbered as
// the buffer is at this call, with lines of its own: count 0 is a change that only puts lines
// before first, or after the last when first is the count. line and col are the cursor that undo
// puts back, the one from before the whole change.
//
// more is false for a change of its own, which ends the change before it. It is true for a further
// part of the change the last call with more false began: an insert session, from i, a or o to
// Escape, is one change, so its first edit calls with more false and each later one with more
// true. The lines a further part names are numbered as the buffer is at that call, after the
// earlier parts moved them, and may reach outside the lines named before, as a Backspace at column
// 0 joins the line above. A change that then fails for no memory leaves its record, which restores
// the lines as they are.
static U0 UndoRecord(U32 first, U32 count, U32 line, U32 col, Bool more)
{
}

#endif
