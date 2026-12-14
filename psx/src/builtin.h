#ifndef BUILTIN_H
#define BUILTIN_H
#include "model.h"

int builtin_count(void);
const char *builtin_name(int i);
/* which -1: the referee (slot 2) */
void builtin_model(Model *m, int which, int slot);
/* the moves a wrestler with none of his own does */
const MoveDef *default_moves(void);

#endif
