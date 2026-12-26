/**CFile****************************************************************

  FileName    [snProfile.h]

  SystemName  [ABC: Logic synthesis and verification system.]

  PackageName [New word-level design interface.]

  Synopsis    [Command-local phase timing and progress for SN operations.]

  Author      [Alan Mishchenko]

  Affiliation [UC Berkeley]

  Date        [Ver. 1.0. Started - June 20, 2005.]

  Revision    [$Id: snProfile.h,v 1.00 2005/06/20 00:00:00 alanmi Exp $]

***********************************************************************/

#ifndef ABC__base__sn__snProfile_h
#define ABC__base__sn__snProfile_h

#include "sn.h"

ABC_NAMESPACE_HEADER_START

// A single command owns these counters. Standalone SN callers can omit the
// profile entirely. The timer returns monotonic nanoseconds.
typedef struct sn_profile_t
{
    FILE* out;
    const char* command;
    bool compact;
    int64_t (*now)(void);
    int64_t start, stamp, last, pass_start;
    const char* pass;
    const char* keys[16];
    int64_t times[16];
    unsigned count, current;
} sn_profile_t;

static inline const char* sn_profile_prefix(const sn_profile_t* p)
{
    return p && p->compact ? "[snprofile] " : "";
}

// Report only at safe checkpoints. A single indivisible operation can delay
// the next update. A counted pass can span several timed phases. A phase
// update without units shares the reporting interval but leaves the pass clock alone.
static inline void sn_profile_progress(sn_profile_t* p, const char* name, const char* units,
                                       uint64_t done, uint64_t total)
{
    if (!p || !p->now) return;
    int64_t now = p->now();
    if (units && (!p->pass || strcmp(p->pass, name)))
    {
        p->pass = name;
        p->pass_start = now;
    }
    if (now - p->last < INT64_C(30000000000)) return;
    fprintf(p->out, "%s%s progress %s=%s elapsed_s=%.2f", sn_profile_prefix(p), p->command,
            units ? "pass" : "phase", name, (now - p->start) * 1e-9);
    if (units)
    {
        fprintf(p->out, " %s=%llu", units, (unsigned long long)done);
        if (total) fprintf(p->out, "/%llu", (unsigned long long)total);
        if (done && now > p->pass_start)
            fprintf(p->out, " rate_per_s=%.2f", done * 1e9 / (now - p->pass_start));
    }
    fputc('\n', p->out);
    fflush(p->out);
    p->last = now;
}

// Repeated phases (for example parsing successive libraries) share a
// counter. Phase names are fixed literals, never paths or design names.
static inline void sn_profile_phase(sn_profile_t* p, const char* name)
{
    if (!p) return;
    int64_t now = p->now();
    if (p->count)
    {
        p->times[p->current] += now - p->stamp;
        if (now - p->last >= INT64_C(30000000000))
            sn_profile_progress(p, p->keys[p->current], NULL, 0, 0);
    }
    p->stamp = now;
    for (unsigned i = 0; i < p->count; ++i)
        if (!strcmp(name, p->keys[i]))
        {
            p->current = i;
            return;
        }
    assert(p->count < sizeof(p->keys) / sizeof(p->keys[0]));
    if (p->count == sizeof(p->keys) / sizeof(p->keys[0])) return;
    p->current = p->count++;
    p->keys[p->current] = name;
}

static inline void sn_profile_finish(sn_profile_t* p, bool ok)
{
    if (!p || !p->count) return;
    int64_t end = p->now();
    p->times[p->current] += end - p->stamp;
    fprintf(p->out, "%s%s phases (s)", sn_profile_prefix(p), p->command);
    for (unsigned i = 0; i < p->count; ++i)
        fprintf(p->out, " %s=%.6f", p->keys[i], p->times[i] * 1e-9);
    fprintf(p->out, " total=%.6f status=%d\n", (end - p->start) * 1e-9, !ok);
    fflush(p->out);
}

ABC_NAMESPACE_HEADER_END
#endif
