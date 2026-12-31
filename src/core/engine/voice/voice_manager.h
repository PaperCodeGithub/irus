#ifndef VOICE_MANAGER_H
#define VOICE_MANAGER_H

/* Returns 0 on success, -1 on failure. */
int voice_init(const char *kbd_path, const char *model_dir, float gain);

/* Blocks for one push-to-talk. Caller must free() the result.
   Empty string: nothing recognised. NULL: device error. */
char *voice_listen(void);

void voice_close(void);

#endif
