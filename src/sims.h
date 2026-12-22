/* The simulations main.c can run. Each opens its own window, runs until closed,
 * and returns the program's exit status. */
#ifndef SIMS_H
#define SIMS_H

int demo_run(char **const argv);   /* argv, to restart itself with */
int real_water_run(void);
int hopf_run(void);
int klein_run(void);
int spring_run(void);
int cone_run(void);
int waterfall_run(void);

#endif
