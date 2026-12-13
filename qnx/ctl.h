/* Operator commands, shared by atpctl (shell) and dmi (dashboard).
 * Each returns 0, or an errno value describing why it was refused. */
#ifndef CTL_H
#define CTL_H

#include "atp_types.h"

int ctl_reset(void);                     /* driver reset, standstill only */
int ctl_restart(atp_mode_t mode);        /* new simulated run in this mode */
int ctl_fault(const char *name);         /* inject a sensor fault by name */
int ctl_ai(const char *value);           /* on | off | clean | relax | nan */
int ctl_mode(atp_mode_t mode);           /* change mode, standstill only */

#endif
