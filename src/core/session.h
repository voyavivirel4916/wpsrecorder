// session.h: Synchronous session with a joined capture worker. Created 2026-12-02.
#ifndef REC_SESSION_H
#define REC_SESSION_H
#include "types.h"
#include "control.h"
namespace rec
{
RECReport Record(const RECConfig &config);
RECReport RecordControlled(const RECConfig &config, RECControl &control);
}
#endif
