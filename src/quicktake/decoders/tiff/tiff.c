/*
   QKTK (QuickTake 100) decoding algorithm
   Copyright 2023, Colin Leroy-Mira <colin@colino.net>

   Heavily based on dcraw.c -- Dave Coffin's raw photo decoder
   Copyright 1997-2018 by Dave Coffin, dcoffin a cybercom o net

   Welcome to pointer arithmetic hell - you can refer to dcraw's
   quicktake_100_load_raw() is you prefer array hell
 */

/* Handle pic by horizontal bands for memory constraints reasons.
 * Bands need to be a multiple of 4px high for compression reasons
 * on QT 150/200 pictures,
 * and a multiple of 5px for nearest-neighbor scaling reasons.
 * (480 => 192 = *0.4, 240 => 192 = *0.8)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include "progress_bar.h"
#include "../qt-conv.h"

/* Shared with qt-conv.c */
char decoder_name[] = "TIFF";

uint8 cache[CACHE_SIZE];
uint8 *cache_start = cache;

uint8 raw_image[BAND_HEIGHT * RAW_WIDTH];

uint16 read_size;
uint16 skip_sequence[4];

extern uint8 orig_x_offset[256];
extern uint8 special_x_orig_offset[256];
#ifndef __CC65__
extern uint16 histogram[256];
#else
extern uint8 histogram_low[256];
extern uint8 histogram_high[256];
#endif

static uint16 pgbar_state;

uint8 qt_load_raw(uint16 top) {
  uint8 *cur_out = raw_image;
  uint8 *cur;
  uint8 *cur_orig_x;
  uint8 s, i;
  uint16 x_len;
  uint8 *dst_ptr = raw_image;

  printf("loading top %d, cur_out %d\n", top, raw_image-cur_out);

  for (i = s = 0; i < BAND_HEIGHT*192UL/480; i++) {
    uint8 *cur_in = cache;
    uint8 xoff;

    read(ifd, cache, read_size);

    /* Handle my *width* pixels */
    cur_orig_x = orig_x_offset + 0;
    cur = cache;
    x_len = FILE_WIDTH;
    goto first_col;
    do {
      if (*cur_orig_x == 0) {
        cur += 256;
        xoff = special_x_orig_offset[256-x_len];
      } else {
first_col:
        xoff = *cur_orig_x;
      }
      *dst_ptr = *(cur + xoff);
#ifndef __CC65__
      histogram[*dst_ptr]++;
#else
      if (histogram_low[*dst_ptr] == 255) {
        histogram_high[*dst_ptr]++;
      }
      histogram_low[*dst_ptr]++;
#endif
      cur_orig_x++;
      dst_ptr++;
    } while (--x_len);

    /* Skip */
    lseek(ifd, skip_sequence[s], SEEK_CUR);
    s++;
    s %= 4;
  }
  return 0;
}
