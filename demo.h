/* demo.h - Demo processes used to show the OS features in the video/viva
 *
 * Owner : 2203142
 */
#ifndef DEMO_H
#define DEMO_H

#include "types.h"

typedef struct {
    const char* name;
    void      (*entry)(uint32_t arg);
    uint32_t    default_arg;
    int         default_prio;
    const char* help;
} demo_t;

extern const demo_t demos[];
extern const int    demo_count;

/* start a demo by name; prio/arg < 0 means "use default". Returns pid. */
int  demo_spawn(const char* name, int prio, int arg);
void demo_list(void);

#endif
