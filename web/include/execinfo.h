// The list of calls that led to a crash: only src/sys/sys_unix.c asks for it, on a signal no browser sends.
#ifndef WEB_EXECINFO_H
#define WEB_EXECINFO_H
static inline int backtrace(void **calls, int max)
{
	(void)calls;
	(void)max;
	return 0;
}
static inline void backtrace_symbols_fd(void *const *calls, int count, int file)
{
	(void)calls;
	(void)count;
	(void)file;
}
#endif
