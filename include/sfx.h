#ifndef SFX_H
#define SFX_H

typedef enum {
    SFX_CURSOR = 0,
    SFX_SELECT,
    SFX_CANCEL,
    SFX_FILL,
    SFX_MARK_X,
    SFX_ERASE,
    SFX_LINE_DONE,
    SFX_MISTAKE,
    SFX_HINT,
    SFX_CLEAR
} SfxId;

void sfx_init(void);
void sfx_play(SfxId id);
void sfx_update(void);

#endif // SFX_H
