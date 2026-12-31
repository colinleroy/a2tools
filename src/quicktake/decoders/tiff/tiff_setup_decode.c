#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <arpa/inet.h>

#include "../qt-conv.h"

#define EXIF_ENTRY_SIZE 12

uint8 bpp = 3;
uint8 compression = 1;
uint8 be;

static uint32 read32(uint16 offset) {
#ifndef __CC65__
  if (be) {
    return ((cache[offset]<<24)
            |(cache[offset+1]<<16)
            |(cache[offset+2]<<8)
            |(cache[offset+3]));
  } else {
    return ((cache[offset+3]<<24)
            |(cache[offset+2]<<16)
            |(cache[offset+1]<<8)
            |(cache[offset]));
  }
#else
  uint32 value;
  if (be) {
    ((unsigned char *)&value)[0] = cache[offset+3];
    ((unsigned char *)&value)[1] = cache[offset+2];
    ((unsigned char *)&value)[2] = cache[offset+1];
    ((unsigned char *)&value)[3] = cache[offset+0];
  } else {
    ((unsigned char *)&value)[0] = cache[offset+0];
    ((unsigned char *)&value)[1] = cache[offset+1];
    ((unsigned char *)&value)[2] = cache[offset+2];
    ((unsigned char *)&value)[3] = cache[offset+3];
  }
  return value;
#endif
}

static uint16 read16(uint16 offset) {
#ifndef __CC65__
  if (be) {
    return (cache[offset]<<8)
           |(cache[offset+1]);
  } else {
    return (cache[offset+1]<<8)
           |(cache[offset]);
  }
#else
  uint16 value;
  if (be) {
    ((unsigned char *)&value)[0] = cache[offset+1];
    ((unsigned char *)&value)[1] = cache[offset+0];
  } else {
    ((unsigned char *)&value)[0] = cache[offset+0];
    ((unsigned char *)&value)[1] = cache[offset+1];
  }
  return value;
#endif
}

static void fill_cache_from(uint32 offset) {
  lseek(ifd, offset, SEEK_SET);
  read(ifd, cache, CACHE_SIZE);
}

#define CHUNKY 1
#define PLANAR 2

uint32 data_offset;
static uint16 planar_conf = CHUNKY;
extern uint16 read_size;
extern uint16 skip_sequence[8];

static void tiff_get_parameters(void) {
  uint32 ifd_offset;
  uint16 num_entries;
  uint16 cur_entry, count;
  uint8 entry_ifd_offset;
  /* Default values */
  width = 0;
  height = 0;

  ifd_offset = read32(4);
  if (ifd_offset > 512) {
    fill_cache_from(ifd_offset);
    entry_ifd_offset = 0;
  } else {
    entry_ifd_offset = ifd_offset;
  }

  num_entries = read16(entry_ifd_offset);
  // printf("ifd offset %lu, num_entries %u\n", ifd_offset, num_entries);

  for (cur_entry = 0; cur_entry < num_entries; cur_entry++) {
    uint32 entry_offset = entry_ifd_offset + sizeof(num_entries) + (EXIF_ENTRY_SIZE*cur_entry);
    uint16 tag;

    tag = read16(entry_offset);
    // printf("tag %04X at offset %d\n", tag, entry_offset);

    switch(tag) {
      case 0x0100: width = read16(entry_offset+8);
                   // printf("W %d\n", width);
                   break;
      case 0x0101: height = read16(entry_offset+8);
                   // printf("H %d\n", height);
                   break;
      case 0x0103: compression = read16(entry_offset+8);
                   // printf("C %d\n", compression);
                   break;
      case 0x0111: count = read32(entry_offset+4);
                   // printf("count %d\n", count);
                   if (count == 1) {
                     /* Single StripOffset, get value */
                     data_offset = read32(entry_offset+8);
                   } else {
                     /* Array of StripOffsets, get offset to array */
                     entry_offset = read32(entry_offset+8);
                     // printf("StripOffsets at %d\n", entry_offset);
                     /* And get first value, only seeking/reading if needed */
                     if (entry_ifd_offset == 0 || entry_offset > INITIAL_CACHE_READ-4) {
                       // printf("Seeking to %d\n", entry_offset);
                       lseek(ifd, entry_offset, SEEK_SET);
                       read(ifd, cache, 4);
                       data_offset = read32(0);
                       fill_cache_from(ifd_offset);
                     } else {
                       data_offset = read32(entry_offset);
                     }
                   }
                   // printf("data_offset %d\n", data_offset);
                   break;
      case 0x0115: bpp = read16(entry_offset+8);
                   // printf("bpp %d\n", planar_conf);
                   break;
      case 0x011c: planar_conf = read16(entry_offset+8);
                   // printf("planar_conf %d\n", planar_conf);
                   break;
    }
  }
}

char qt_setup_decode(void) {

  if (!memcmp (cache_start, TIFF_MAGIC_BE, 4) || !memcmp (cache_start, TIFF_MAGIC_LE, 4)) {
    be = !memcmp (cache_start, TIFF_MAGIC_BE, 4);
    // printf("BE %d\n", be);
    tiff_get_parameters();
    if (planar_conf == PLANAR) {
      bpp = 1;
    }

    if (compression != 1) {
      cputs("Compression ");
      goto err_out;
    }

    /* Compute which rows to read, and which to skip. */
    switch(width) {
      case 640:   read_size = (640*bpp);
                  skip_sequence[0] =
                  skip_sequence[2] =
                  skip_sequence[4] =
                  skip_sequence[6] = (640*bpp);
                  skip_sequence[1] =
                  skip_sequence[3] =
                  skip_sequence[5] =
                  skip_sequence[7] = (1280*bpp);
                  break;

      case 800:   read_size = (800*bpp);
                  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] =
                  skip_sequence[3] =
                  skip_sequence[4] =
                  skip_sequence[5] =
                  skip_sequence[6] = (1600*bpp);
                  skip_sequence[7] = (2400*bpp);
                  break;

      case 1024:  read_size = 1024*bpp;
                  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] =
                  skip_sequence[3] =
                  skip_sequence[4] =
                  skip_sequence[5] =
                  skip_sequence[6] =
                  skip_sequence[7] = 3072*bpp;
                  break;

      case 1280:  read_size = (1280*bpp);
                  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] =
                  skip_sequence[3] =
                  skip_sequence[4] =
                  skip_sequence[5] =
                  skip_sequence[6] =
                  skip_sequence[7] = (5120*bpp);
                  break;

      case 1600:  read_size = (1600*bpp);
                  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[4] =
                  skip_sequence[5] =
                  skip_sequence[2] = (8000*bpp);
                  skip_sequence[3] =
                  skip_sequence[7] = (9600*bpp);
                  break;

      case 2048:  read_size = 2048*bpp;
                  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] =
                  skip_sequence[3] =
                  skip_sequence[4] =
                  skip_sequence[5] =
                  skip_sequence[6] =
                  skip_sequence[7] = (uint16)14336*bpp;
                  break;
      default:    cputs("Dimensions ");
                  goto err_out;
    }
  } else {
    cputs("File type ");
err_out:
    cputs("unsupported.\r\n");
    return -1;
  }
  // printf("%dx%d Seek to %u\n", width, height, data_offset);
  lseek(ifd, data_offset, SEEK_SET);

  return 0;
}
