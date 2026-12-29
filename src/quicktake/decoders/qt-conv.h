#ifndef __qt_conv_h
#define __qt_conv_h

#include "platform.h"
#include "extended_conio.h"
#include "extrazp.h"

extern uint8 cache[];
extern uint8 *cache_start;
extern uint8 *cache_end;

extern int ifd;

#ifdef __CC65__
/* Can't use zp* as they're used by codecs,
 * but can use serial-reserved ZP vars as
 * we don't do serial */
#define cur_cache_ptr prev_ram_irq_vector
#else
extern uint8 *cur_cache_ptr;
#endif

#define RAW_IMAGE_SIZE ((BAND_HEIGHT) * RAW_WIDTH)

#define QKTK_MAGIC      "qktk"
#define QKTN_MAGIC      "qktn"
#define KDC_MAGIC       "MM\0*"
#define TIFF_MAGIC      "II*\0"
#define JPEG_EXIF_MAGIC "\377\330\377\340"
#define DCT_MAGIC       "Cdcx"

#define PNM_HEADER      "P5\n256 192\n255\n"
#define PNM_HEADER_480  "P5\n640 480\n255\n"
#define PNM_HEADER_240  "P5\n320 240\n255\n"
/* Don't count trailing null byte */
#define PNM_HEADER_SIZE (sizeof(PNM_HEADER)-1)


#define FILE_HEIGHT HGR_HEIGHT

#ifdef __CC65__

//Save temp file to HD instead of RAM when debugging decoders
#ifdef DEBUG_HD
#define TMP_NAME "/HD/GREY"
#else
#define TMP_NAME "/RAM/GREY"
#endif

#define HIST_NAME "/RAM/HIST"
#define THUMBNAIL_NAME "/RAM/THUMBNAIL"
#else
#define TMP_NAME "GREY"
#define HIST_NAME "HIST"
#define THUMBNAIL_NAME "THUMBNAIL"
#endif

extern uint16 height, width;
extern uint8 raw_image[];
extern uint16 raw_width, raw_image_size;

extern char magic[5];
extern char decoder_name[];

/* Figure out height and width, and position cache
 * at the beginning of the data stream */
char qt_setup_decode(void);

/* Decode a band of 20px high to pre-scaling buffer */
uint8 qt_load_raw(uint16 top);

#endif
