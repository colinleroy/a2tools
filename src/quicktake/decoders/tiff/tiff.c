/*
   TIFF (uncompressed) decoding algorithm
   Copyright 2026, Colin Leroy-Mira <colin@colino.net>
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

/* data_offset updated to mirror position in file, so we spare
 * 192 GET_MARK MLI calls (1s)
 */
extern uint32 data_offset;
uint16 read_size;
uint16 skip_sequence[8];
uint8 *cache_start = cache;

extern uint8 cache[CACHE_SIZE];
extern uint8 raw_image[BAND_HEIGHT * RAW_WIDTH];
extern uint8 orig_x_offset[256];
extern uint8 special_x_orig_offset[256];
#ifndef __CC65__
extern uint16 histogram[256];
#else
extern uint8 histogram_low[256];
extern uint8 histogram_high[256];
#endif

uint8 qt_load_raw(uint16 top) {
  uint8 *cur;
  uint8 *cur_orig_x;
  uint8 s, i;
  uint16 x_len;
  uint8 *dst_ptr = raw_image;

  for (i = s = 0; i < BAND_HEIGHT*192UL/480; i++) {
    uint8 xoff;

    data_offset += read(ifd, cache, read_size);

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
    data_offset += skip_sequence[s];
    lseek(ifd, data_offset, SEEK_SET);
    s++;
    s %= 8;
  }
  return 0;
}
