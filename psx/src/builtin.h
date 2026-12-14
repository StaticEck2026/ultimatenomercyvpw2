#ifndef BUILTIN_H
#define BUILTIN_H
#include "model.h"

int builtin_count(void);
const char *builtin_name(int i);
void builtin_model(Model *m, int which, int slot);

#endif
