/* A short log of what went wrong in real use, so nobody has to reproduce it:
 * sound that broke off, a card that was too slow, crashes. Kept next to the
 * settings as "faults.log" (and one older "faults.old"). */
#ifndef PLAYER_FAULTS_H
#define PLAYER_FAULTS_H

void faults_init(void);            /* also catches crashes */
void faults_tick(long now_ms);     /* from the main loop; writes only on news */

#endif
