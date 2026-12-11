/*
 * A headless platform layer for VM Labs' NUON port of Doom, for timing the
 * code a compiler makes of the game: it takes the place of the port's
 * i_main.c, i_system.c, merl_video.c and merl_sound.c.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * The program plays demo1 with -timedemo for PERF_FRAMES frames, with no
 * sound and no display; the timer counts frames, so a run does the same
 * work whatever its speed. It reads doom1.wad from memory (wad.s), and the
 * drawing requests go into a checksum (below).
 *
 * The marks, as the harness of the other tests has them: two back to back
 * that measure a mark's cost, then main to the end of the first frame
 * (start-up, the level's set-up and a frame), then the frames after it.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "d_net.h"
#include "g_game.h"
#include "i_sound.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "r_local.h"
#include "v_video.h"
#include "w_wad.h"

#ifndef PERF_FRAMES
#define PERF_FRAMES 200
#endif

extern void kprintf(const char *fmt, ...);
void perf_mark(int n);
void perf_done(void);

static unsigned int checksum = 2166136261u, first;
static int frames;

int merl_dslightlevel, merl_dclightlevel;

/* ------------------------------------------------------------------ */
/* Drawing                                                             */
/* ------------------------------------------------------------------ */

/* On a NUON the port's helper MPEs draw the columns and spans the
   renderer asks for, from their own code (blit.s): MPE 3 only sends the
   requests. Here each request goes into the checksum, with the first and
   last texels it would draw, which costs MPE 3 about what sending it
   would. With PERF_DRAW, MPE 3 draws them itself instead, into an 8-bit
   frame buffer with the WAD's colour maps as the PC version does, to look
   at (the stores go down columns and miss the data cache at almost every
   pixel, which no compiler changes). */
#define MIX(v) (checksum = (checksum ^ (unsigned int)(v)) * 16777619u)

void BlitWait(void) {}

#ifdef PERF_DRAW
unsigned char fb[SCREENWIDTH * SCREENHEIGHT];

/* The colour map of a light level of 0 (dark) to 255. */
static unsigned char *lightmap(int shade)
{
  if (shade < 0)
    shade = 0;
  if (shade > 255)
    shade = 255;
  return colormaps + ((255 - shade) >> 3) * 256;
}

void BlitToVideo(unsigned char *image, int imgwidth, int srcx, int srcy,
                 int width, int height, int destx, int desty)
{
  int y;
  if (width <= 0 || height <= 0)
    return;
  for (y = 0; y < height; y++)
    memcpy(fb + (desty + y) * SCREENWIDTH + destx,
           image + (srcy + y) * imgwidth + srcx, width);
}

void BlitColumn(unsigned char *image, int srcy, int srcystep, int count,
                int destx, int desty, int shade)
{
  unsigned char *dest = fb + desty * SCREENWIDTH + destx;
  unsigned char *map;
  if (shade < 0) {
    /* The spectre's fuzz: darkens what is there. */
    map = colormaps + 6 * 256;
    while (count-- > 0) {
      *dest = map[*dest];
      dest += SCREENWIDTH;
    }
    return;
  }
  map = lightmap(shade);
  while (count-- > 0) {
    *dest = map[image[(srcy >> FRACBITS) & 127]];
    dest += SCREENWIDTH;
    srcy += srcystep;
  }
}

void BlitSpan(unsigned char *image, int srcx, int srcy, int srcxstep,
              int srcystep, int count, int destx, int desty, int shade)
{
  unsigned char *dest = fb + desty * SCREENWIDTH + destx;
  unsigned char *map = lightmap(shade);
  while (count-- > 0) {
    *dest++ = map[image[((srcy >> (FRACBITS - 6)) & (63 * 64)) +
                        ((srcx >> FRACBITS) & 63)]];
    srcx += srcxstep;
    srcy += srcystep;
  }
}

void BlitClear(int color, int destx, int desty, int width, int height)
{
  int y;
  for (y = 0; y < height; y++)
    memset(fb + (desty + y) * SCREENWIDTH + destx, color, width);
}

static void frame_done(void)
{
  const unsigned int *p = (const unsigned int *)fb;
  int i;
  for (i = 0; i < SCREENWIDTH * SCREENHEIGHT / 4; i++)
    MIX(p[i]);
}
#else
void BlitToVideo(unsigned char *image, int imgwidth, int srcx, int srcy,
                 int width, int height, int destx, int desty)
{
  if (width <= 0 || height <= 0)
    return;
  MIX(imgwidth);
  MIX(srcx);
  MIX(srcy);
  MIX((width << 16) | destx);
  MIX((height << 16) | desty);
  MIX(image[srcy * imgwidth + srcx]);
  MIX(image[(srcy + height - 1) * imgwidth + srcx + width - 1]);
}

void BlitColumn(unsigned char *image, int srcy, int srcystep, int count,
                int destx, int desty, int shade)
{
  MIX(srcy);
  MIX(srcystep);
  MIX((count << 16) | destx);
  MIX((desty << 16) | (shade & 0xffff));
  if (shade >= 0 && count > 0) {
    MIX(image[(srcy >> FRACBITS) & 127]);
    MIX(image[((srcy + (count - 1) * srcystep) >> FRACBITS) & 127]);
  }
}

void BlitSpan(unsigned char *image, int srcx, int srcy, int srcxstep,
              int srcystep, int count, int destx, int desty, int shade)
{
  MIX(srcx);
  MIX(srcy);
  MIX(srcxstep);
  MIX(srcystep);
  MIX((count << 16) | destx);
  MIX((desty << 16) | shade);
  if (count > 0) {
    srcx += (count - 1) * srcxstep;
    srcy += (count - 1) * srcystep;
    MIX(image[((srcy >> (FRACBITS - 6)) & (63 * 64)) +
              ((srcx >> FRACBITS) & 63)]);
  }
}

void BlitClear(int color, int destx, int desty, int width, int height)
{
  MIX(color);
  MIX((destx << 16) | desty);
  MIX((width << 16) | height);
}

static void frame_done(void) {}
#endif

/* ------------------------------------------------------------------ */
/* Video                                                               */
/* ------------------------------------------------------------------ */

void I_InitGraphics(int what) {}
void I_ShutdownGraphics(void) {}
void I_StartFrame(void) {}
void I_StartTic(void) {}
void I_UpdateNoBlit(void) {}
void I_ReadScreen(byte *scr) {}
void I_SetPalette(byte *palette) {}

void I_FinishUpdate(void)
{
  frame_done();
  if (++frames == 1) {
    first = checksum;
    perf_mark(2);
    perf_mark(3);
  } else if (frames == PERF_FRAMES) {
    perf_mark(4);
    kprintf("PERF %08x %08x\n", first, checksum);
    perf_done();
    for (;;)
      ;
  }
}

/* ------------------------------------------------------------------ */
/* System                                                              */
/* ------------------------------------------------------------------ */

int mb_used = 4;
ticcmd_t emptycmd;

void I_Tactile(int on, int off, int total) {}
ticcmd_t *I_BaseTiccmd(void) { return &emptycmd; }
int I_GetHeapSize(void) { return mb_used * 1024 * 1024; }

byte *I_ZoneBase(int *size)
{
  *size = mb_used * 1024 * 1024;
  return (byte *)malloc(*size);
}

/* A tic a frame: -timedemo runs a tic for each frame anyway. */
int I_GetTime(void) { return frames; }

void I_Init(void) {}
void I_WaitVBL(int count) {}
void I_BeginRead(void) {}
void I_EndRead(void) {}

byte *I_AllocLow(int length)
{
  byte *mem = (byte *)malloc(length);
  memset(mem, 0, length);
  return mem;
}

static void stop(void)
{
  kprintf("PERF stopped after %d frames\n", frames);
  perf_done();
  for (;;)
    ;
}

void I_Quit(void) { stop(); }

void I_Error(char *error, ...)
{
  static char buf[256];
  va_list ap;
  va_start(ap, error);
  vsprintf(buf, error, ap);
  va_end(ap);
  kprintf("Error: %s\n", buf);
  stop();
}

/* ------------------------------------------------------------------ */
/* Files: doom1.wad, linked in at _doom_wad (wad.s)                    */
/* ------------------------------------------------------------------ */

extern unsigned char doom_wad[], doom_wad_end[];
static int wad_pos = -1;

int open(const char *path, int access, ...)
{
  if (strcmp(path, "doom1.wad") || wad_pos >= 0)
    return -1;
  wad_pos = 0;
  return 3;
}

int close(int fd)
{
  wad_pos = -1;
  return 0;
}

int read(int fd, void *buf, unsigned long size)
{
  int left = doom_wad_end - doom_wad - wad_pos;
  if (fd != 3 || wad_pos < 0)
    return -1;
  if (size > (unsigned long)left)
    size = left;
  memcpy(buf, doom_wad + wad_pos, size);
  wad_pos += size;
  return size;
}

long lseek(int fd, long offset, int whence)
{
  long end = doom_wad_end - doom_wad;
  if (fd != 3 || wad_pos < 0)
    return -1;
  if (whence == SEEK_CUR)
    offset += wad_pos;
  else if (whence == SEEK_END)
    offset += end;
  if (offset < 0)
    offset = 0;
  if (offset > end)
    offset = end;
  wad_pos = offset;
  return offset;
}

/* ------------------------------------------------------------------ */
/* Sound                                                               */
/* ------------------------------------------------------------------ */

void I_InitSound(void) {}
void I_UpdateSound(void) {}
void I_SubmitSound(void) {}
void I_ShutdownSound(void) {}
void I_SetChannels(void) {}
void I_SetSfxVolume(int volume) {}
void I_SetMusicVolume(int volume) {}

int I_GetSfxLumpNum(sfxinfo_t *sfx)
{
  char name[16];
  sprintf(name, "ds%s", sfx->name);
  return W_GetNumForName(name);
}

int I_StartSound(int id, int vol, int sep, int pitch, int priority)
{
  return id;
}

void I_StopSound(int handle) {}
int I_SoundIsPlaying(int handle) { return 0; }
void I_UpdateSoundParams(int handle, int vol, int sep, int pitch) {}
void I_InitMusic(void) {}
void I_ShutdownMusic(void) {}
void I_PauseSong(int handle) {}
void I_ResumeSong(int handle) {}
int I_RegisterSong(void *data) { return 1; }
void I_PlaySong(int handle, int looping) {}
void I_StopSong(int handle) {}
void I_UnRegisterSong(int handle) {}
int I_QrySongPlaying(int handle) { return 0; }

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

static char *args[] = {"doom", "-timedemo", "demo1", 0};

int main(int argc, char **argv)
{
  perf_mark(0);
  perf_mark(1);
  myargc = 3;
  myargv = args;
  D_DoomMain();
  return 0;
}
