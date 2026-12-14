#ifndef SOUND_H
#define SOUND_H

enum { SFX_PUNCH, SFX_SLAM, SFX_WHOOSH, SFX_GRAB, SFX_ROPE, SFX_COUNT, SFX_BELL, SFX_MENU, SFX_CROWD };

void sound_init(void);
void sfx(int which);
void sound_crowd(int level);     /* 0 .. 127: the crowd's roar (a looping noise voice) */

#endif
