#ifndef I3DSALLOCTRACE_H
#define I3DSALLOCTRACE_H

// The 3DS allocation trace (cmake -DTSSM_3DS_ALLOCTRACE=ON; a diagnostic
// build, never a release). TSSM_TEST_CHAIN numbers each level it goes to, and
// at each level's start logs the blocks still held from earlier ones, by the
// code that asked for them (arm-none-eabi-addr2line -f -C -e tssm.elf names
// the addresses). Without the option the calls below do nothing.

#ifdef TSSM_3DS_ALLOCTRACE
// Blocks asked for from now on belong to `epoch`.
void iAllocTraceSetEpoch(unsigned epoch);
// Logs the blocks held, by epoch, and the `top` callers holding the most from
// epochs before the current one other than 0.
void iAllocTraceDump(const char* label, unsigned top);
#else
inline void iAllocTraceSetEpoch(unsigned) {}
inline void iAllocTraceDump(const char*, unsigned) {}
#endif

#endif
