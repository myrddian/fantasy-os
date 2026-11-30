#include "ssa.h"

/* Edits of the graph of a lifted function, for the passes of step 3. A variable's parameter
 * (SSA_PHI) holds its values by predecessor index, so it loses the value from a predecessor that
 * goes; a stack parameter (SSA_PARAM) takes each predecessor's exit stack and needs no change. */

/* Removes the entry at index k of the n entries of list. */
static void cut(int *list, int n, int k)
{
    int i;

    for (i = k; i + 1 < n; i++) {
        list[i] = list[i + 1];
    }
}

void ssa_cfg_remove_edge(SsaFunc *f, int b, int s)
{
    SsaBlock *from = &f->blocks[b];
    SsaBlock *to = &f->blocks[s];
    int k;
    int i;

    for (k = 0; k < from->nsuccs && from->succs[k] != s; k++) {
    }
    if (k < from->nsuccs) {
        cut(from->succs, from->nsuccs--, k);
    }
    for (k = 0; k < to->npreds && to->preds[k] != b; k++) {
    }
    if (k == to->npreds) {
        return;
    }
    cut(to->preds, to->npreds--, k);
    for (i = 0; i < to->nparams; i++) {
        SsaOp *phi = &f->ops[to->params[i]];

        if (phi->code == SSA_PHI && k < phi->nargs) {
            cut(phi->args, phi->nargs--, k);
        }
    }
}

void ssa_cfg_refresh(SsaFunc *f)
{
    int b;

    ssa_cfg_number(f);
    for (b = 0; b < f->nblocks; b++) {
        if (f->rpo_index[b] >= 0) {
            continue;
        }
        while (f->blocks[b].nsuccs > 0) {
            ssa_cfg_remove_edge(f, b, f->blocks[b].succs[0]);
        }
        while (f->blocks[b].npreds > 0) {
            ssa_cfg_remove_edge(f, f->blocks[b].preds[0], b);
        }
    }
    ssa_dom_compute(f);
    ssa_loops_find(f);
}
