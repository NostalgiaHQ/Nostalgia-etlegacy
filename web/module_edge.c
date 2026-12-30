// Marks where the variables of a linked-in module begin and end (web/modules.c). Compiled with EDGE as the mark's name.
#define PASTE(a, b) a ## b
#define NAME(a, b) PASTE(a, b)
int NAME(EDGE, _data)[4] = { 1, 1, 1, 1 };
int NAME(EDGE, _bss)[4];
