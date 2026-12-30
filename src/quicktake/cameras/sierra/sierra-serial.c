#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "a2_features.h"
#include "platform.h"
#include "extended_conio.h"
#include "progress_bar.h"
#include "simple_serial.h"
#include "sierra.h"
#include "sierra-read-packet.h"
#include "../pc-debug.h"
#include "../qt-serial.h"
#include "../../decoders/qt-conv.h"
#include "../../ui/ui.h"

#pragma code-name(push, "SIERRA")
#pragma rodata-name(push, "SIERRA")
#pragma data-name(push, "SIERRA")
#pragma bss-name(push, "SIERRA")

/* Camera features */
#define sierra_features 0b0000000011011111
//                                ||||||||_ SET_CAMERA_NAME
//                                |||||||__ SET_CAMERA_TIME
//                                ||||||___ SET_QUALITY,
//                                |||||____ SET_FLASH,
//                                ||||_____ TAKE_PICTURE,
//                                |||______ GET_THUMBNAIL,
//                                ||_______ DELETE_PICTURES,
//                                |________ RESERVED,

/* Camera callbacks definitions */
static uint8 sierra_wakeup(CamSpeed speed);
static uint8 sierra_set_speed(CamSpeed speed);

/* Camera settings functions */
static uint8 sierra_get_information(void);

/* Camera pictures functions */
static uint8 sierra_get_picture(uint8 n_pic, int fd, off_t avail);
static void sierra_get_filename(uint8 n_pic, char *dirname, char *filename);

/* Other functions, that this driver doesn't implement
 * but must exist and return -1
 */
static uint8 sierra_set_camera_name(const char *name);
static uint8 sierra_set_camera_time(uint8 day, uint8 month, uint8 year, uint8 hour, uint8 minute, uint8 second);
static uint8 sierra_set_quality(uint8 quality);
static uint8 sierra_set_flash(uint8 mode);
static uint8 sierra_take_picture(void);
static uint8 sierra_delete_pictures(void);

/* Modes strings */
static const char *sierra_get_quality_str(uint8 is_pic, uint8 mode);
static const char *sierra_get_flash_str(uint8 is_pic, uint8 mode);

/* Camera callbacks */
void *sierra_callbacks[] = {
  /* FEATURES */        (void *)sierra_features,
  /* WAKEUP */          sierra_wakeup,
  /* SET_SPEED */       sierra_set_speed,
  /* SET_CAMERA_NAME */ sierra_set_camera_name,
  /* SET_CAMERA_TIME */ sierra_set_camera_time,
  /* GET_INFORMATION */ sierra_get_information,
  /* SET_QUALITY */     sierra_set_quality,
  /* SET_FLASH */       sierra_set_flash,
  /* TAKE_PICTURE */    sierra_take_picture,
  /* GET_PICTURE */     sierra_get_picture,
  /* GET_THUMBNAIL */   NULL,
  /* DELETE_PICTURES */ sierra_delete_pictures,
  /* GET_FILENAME */    sierra_get_filename,
  /* THUMB_HISTOGRAM */ NULL,
  /* THUMB_LOAD_DATA */ NULL,
  /* GET_QUALITY_STR */ sierra_get_quality_str,
  /* GET_FLASH_STR */   sierra_get_flash_str,
};

extern camera_info cam_info;
extern thumb_info th_info;

uint16 sierra_response_len;
uint8 sierra_response_continues;
uint8 sierra_packet_type;
uint8 resetting = 0;
uint8 header[3], footer[2];

uint8 sierra_model = SIERRA_GENERIC;
uint8 max_quality_mode = 2;

/* cam-specific info */
uint8 image_resolution;

/* Helper for stupid cameras that want us to send slow. */
static void sierra_putc_slow(uint8 c) {
  platform_msleep(2);
  simple_serial_putc(c);
}

uint8 first_packet = 1;

static void sierra_write_packet(void) {
  uint16 i, len, chksum;
  sierra_putc_slow(buffer[0]);
  if (buffer[0] == SIERRA_PACKET_COMMAND) {
    buffer[1] = (first_packet ? SIERRA_SUBPACKET_CMD_FIRST : SIERRA_SUBPACKET_CMD);
    sierra_putc_slow(buffer[1]);
    first_packet = 0;

    sierra_putc_slow(buffer[2]);
    sierra_putc_slow(buffer[3]);
    len = ((buffer[2])|(buffer[3] << 8)) + 4; /* header length */

    chksum = 0;
    for (i = 4; i < len; i++) {
      sierra_putc_slow(buffer[i]);
      chksum += buffer[i];
    }
    buffer[len] = chksum & 0xFF;
    sierra_putc_slow(chksum & 0xFF);
    buffer[len+1] = (chksum >> 8);
    sierra_putc_slow(chksum >> 8);
  }
}

#define sierra_write_ack() do { sierra_putc_slow(SIERRA_PACKET_ACK); } while (0)

static void sierra_build_packet(uint8 type, uint16 length, uint8 op, uint8 reg) {
  buffer[PACKET_TYPE]     = type;
  buffer[PACKET_LENGTH]   = length & 0xFF;
  buffer[PACKET_LENGTH+1] = length >> 8;

  buffer[PACKET_OPERATION]= op;
  buffer[PACKET_REGISTER] = reg;
}

static uint8 sierra_write_int(uint8 reg, uint32 value) {
try_again:
  sierra_build_packet(SIERRA_PACKET_COMMAND, 6, OP_SET_INT, reg);

  buffer[PACKET_VALUE]    = value         & 0xFF;
  buffer[PACKET_VALUE+1]  = (value >> 8)  & 0xFF;
  buffer[PACKET_VALUE+2]  = (value >> 16) & 0xFF;
  buffer[PACKET_VALUE+3]  = (value >> 24) & 0xFF;

  sierra_write_packet();
  PC_DEBUG_BUFFER("write_int sent: ", buffer, 6+6);

  if (sierra_read_packet() != 0) {
    if (sierra_packet_type == SIERRA_PACKET_RETRY_INTERNAL) {
      PC_DEBUG_PRINTF("trying again\n");
      goto try_again;
    }
    return -1;
  }
  PC_DEBUG_PRINTF("write_int reply: %d\n", sierra_packet_type);
  if (sierra_packet_type == SIERRA_PACKET_ENQ|| sierra_packet_type == SIERRA_PACKET_ACK) {
    return 0;
  }
  return -1;
}

#if 0
static void dump_packet(void) {
  uint16 i, l;
  cprintf("packet: %02X %02X %02X %02X\r\n",
          sierra_packet_type, header[0], header[1], header[2]);
  l = sierra_response_len;
  if (l > 25) l = 25;
  for (i = 0; i < l; i++) {
    cprintf("%02X ", buffer[i]);
  }
  cprintf("\r\n%02X %02X\r\n", footer[0], footer[1]);
}
#endif

static uint8 sierra_read_int(uint8 reg) {
  uint8 r;
try_again:
  sierra_build_packet(SIERRA_PACKET_COMMAND, 2, OP_GET_INT, reg);
  sierra_write_packet();
  PC_DEBUG_BUFFER("read_int sent: ", buffer, 6+6);
  r = sierra_read_packet();
  // dump_packet();
  if (r == 0) {
    PC_DEBUG_PRINTF("read_int reply OK: %d\n", sierra_packet_type);
    PC_DEBUG_BUFFER("read_int details: ", buffer, 6);
    sierra_write_ack();
    return 0;
  } else if (sierra_packet_type == SIERRA_PACKET_RETRY_INTERNAL) {
    goto try_again;
  }
  PC_DEBUG_BUFFER("read_int reply NOK: ", buffer, 6);
  return -1;
}

static uint8 sierra_write_string(uint8 reg, const char *value, uint16 len) {
try_again:
  sierra_build_packet(SIERRA_PACKET_COMMAND, len+2, OP_SET_STRING, reg);

  /* FIXME doesn't handle packets longer than max packet size */
  memcpy(buffer+6, value, len);

  sierra_write_packet();
  PC_DEBUG_BUFFER("write_string sent: ", buffer, 6+6);

  if (sierra_read_packet() != 0) {
    if (sierra_packet_type == SIERRA_PACKET_RETRY_INTERNAL) {
      goto try_again;
    }
    return -1;
  }
  PC_DEBUG_PRINTF("write_string reply: %d\n", sierra_packet_type);
  if (sierra_packet_type == SIERRA_PACKET_ENQ|| sierra_packet_type == SIERRA_PACKET_ACK) {
    return 0;
  }
  return -1;
}

static uint8 sierra_read_string(uint8 reg) {
  uint8 r;
try_again:
  sierra_build_packet(SIERRA_PACKET_COMMAND, 2, OP_GET_STRING, reg);
  sierra_write_packet();
  PC_DEBUG_BUFFER("read_string sent: ", buffer, 2+6);
  r = sierra_read_packet();
  // dump_packet();

  if (r == 0) {
    PC_DEBUG_PRINTF("packet type %02X length %d\n", sierra_packet_type, sierra_response_len);
    PC_DEBUG_BUFFER("read_string reply OK: ", buffer, sierra_response_len);
    sierra_write_ack();
    return 0;
  } else if (sierra_packet_type == SIERRA_PACKET_RETRY_INTERNAL) {
    goto try_again;
  }
  PC_DEBUG_BUFFER("read_string reply NOK: ", buffer, 2+6);
  return -1;
}


static uint8 sierra_action(uint8 action, uint8 sub_action) {
  uint8 got_ack = 0;
try_again:
  sierra_build_packet(SIERRA_PACKET_COMMAND, 3, OP_ACTION, action);
  buffer[PACKET_SUBACTION] = sub_action;

  sierra_write_packet();
  PC_DEBUG_BUFFER("action sent: ", buffer, 2+6);
wait_again:
  if (sierra_read_packet() == 0) {
    PC_DEBUG_PRINTF("packet type %02X length %d\n", sierra_packet_type, sierra_response_len);
    PC_DEBUG_BUFFER("action reply OK: ", buffer, sierra_response_len);
    if (!got_ack) {
      got_ack = 1;
      /* Wait for the second packet indicating end of action. */
      goto wait_again;
    }
    return 0;
  } else if (sierra_packet_type == SIERRA_PACKET_RETRY_INTERNAL) {
    goto try_again;
  } else {
    PC_DEBUG_PRINTF("action: %02X\n", sierra_packet_type);
    goto wait_again;
  }
}

static CamSpeed my_speed;

static char speed_set_packet[] = {SIERRA_PACKET_COMMAND, SIERRA_SUBPACKET_CMD_FIRST, 0x06, 0x00, 0x00,
                                  SIERRA_REG_SPEED, SIERRA_SPEED_19200, 0x00, 0x00,
                                  0x00, SIERRA_REG_SPEED+SIERRA_SPEED_19200, 0x00};
uint8 sierra_reset(void) {
  static uint8 first_reset = 1;
  uint8 i;
  uint8 tries = 0;

  resetting = 1;
  PC_DEBUG_PRINTF("Resetting camera\n");

try_again:
  /* Parity first because resets speed to 9600 on PC, a bug in
   * my lib that I don't want to investigate right now. */
  if (do_debug) cputs("Setting 19200 bps, 8n1\r\n");
  simple_serial_set_parity(SER_PAR_NONE);
  simple_serial_set_speed(SER_BAUD_19200);

  if (first_reset) {
    if (do_debug) cputs("Flushing port\r\n");
    simple_serial_flush();
    first_reset = 0;
  }

  /* Do the reset without interfering with buffer, so that we can reset anytime. */
  i = 2;
  if (do_debug) cputs("Sending 0x00\r\n");
  sierra_putc_slow(0x00);
  while (i--) {
    if (simple_serial_read_no_irq((char *)&sierra_packet_type, 1) == 0) {
      if (sierra_packet_type == 0) {
        if (do_debug) cputs("Got 0x00, still waiting for answer\r\n");
        PC_DEBUG_PRINTF("Skip NUL\n");
      } else if (sierra_packet_type == SIERRA_PACKET_NAK) {
        if (do_debug) cputs("Got expected answer\r\n");
        PC_DEBUG_PRINTF("Got answer\n");
        break;
      } else if (do_debug)  {
        cprintf("Got %02X, still waiting\r\n", sierra_packet_type);
      }
    } else if (do_debug) {
      cputs("No response.\r\n");
    }
  }
  if (sierra_packet_type == SIERRA_PACKET_NAK) {
    uint8 sierra_speed, i;
    /* PCDC001 can't do better reliably */
    switch(my_speed) {
    case SER_BAUD_9600:   sierra_speed = SIERRA_SPEED_9600;   break;
    case SER_BAUD_19200:  sierra_speed = SIERRA_SPEED_19200;  break;
    case SER_BAUD_57600:  sierra_speed = SIERRA_SPEED_57600;  break;
    case SER_BAUD_115200: sierra_speed = SIERRA_SPEED_115200; break;
    }
    speed_set_packet[6]  = sierra_speed;
    /* Checksum */
    speed_set_packet[10] = SIERRA_REG_SPEED+sierra_speed;
    if (do_debug) cputs("Sending speed set command\r\n");
    for (i = 0; i < sizeof speed_set_packet; i++) {
      sierra_putc_slow(speed_set_packet[i]);
    }
    PC_DEBUG_BUFFER("Reset: sent ", speed_set_packet, sizeof speed_set_packet);
    if (simple_serial_read_no_irq((char *)&sierra_packet_type, 1) == 0
     && sierra_packet_type == SIERRA_PACKET_ACK) {
      simple_serial_set_speed(my_speed);
      platform_msleep(100);
      first_packet = 0;
      resetting = 0;
      if (do_debug) cputs("Got ACK\r\n");
      PC_DEBUG_PRINTF("Reset done (got %d)\n", sierra_packet_type);
      return 0;
    } else {
      if (do_debug) cprintf("Got unexpected answer 0x%02X\r\n", sierra_packet_type);
      sierra_packet_type = SIERRA_PACKET_SESSION_END;
    }
  }
  if (sierra_packet_type == SIERRA_PACKET_SESSION_END && tries++ < 3) {
    if (do_debug) cputs("Trying again...\r\n");
    platform_msleep(500);
    goto try_again;
  }
  if (do_debug) {
    cputs("Reset failed. Press a key to continue.\r\n");
    cgetc();
  }
  resetting = 0;
  return -1;
}

#pragma warn(unused-param, push, off)
/* Wakeup and detect a Sierra camera
 * Returns 0 if successful, -1 otherwise
 */
static uint8 sierra_wakeup(CamSpeed speed) {
  cputs("Pinging Sierra camera... ");

  /* Sierra cams at 115200bps throw framing errors
   * on ACIA 6551. Still, try it */
  my_speed = speed;
  if (sierra_reset() == 0 && sierra_get_information() == 0) {
    return QT_MODEL_SIERRA;
  }

  /* Fallback to 19200. */
  my_speed = SER_BAUD_19200;
  if (sierra_reset() == 0) {
    return QT_MODEL_SIERRA;
  }
  return QT_MODEL_UNKNOWN;
}

/* Done at reset time */
static uint8 sierra_set_speed(CamSpeed speed) {
  return 0;
}
#pragma warn(unused-param, pop)

/* Get information from the camera */
static uint8 sierra_get_information(void) {
  time_t cam_date;
  struct tm *tm_time;

  if (sierra_read_string(SIERRA_REG_NAME) != 0) {
    goto out_err;
  }
  strcpy(cam_info.name, (char *)buffer);

  if (sierra_read_string(SIERRA_REG_MODEL) == 0) {
    if (!strcmp((char *)buffer, "SR882")) {
      sierra_model = SIERRA_NIKON_COOLPIX900;
      max_quality_mode = 6;
    }
  }

  if (sierra_read_int(SIERRA_REG_NUM_PICS) != 0) {
    goto out_err;
  }
  cam_info.num_pics = buffer[0]; /* Ignore +1/2/3 */

  if (sierra_read_int(SIERRA_REG_LEFT_PICS) != 0) {
    goto out_err;
  }
  cam_info.left_pics = buffer[0]; /* Ignore +1/2/3 */

  if (sierra_read_int(SIERRA_REG_FLASH_MODE) != 0) {
    goto out_err;
  }
  cam_info.flash_mode = buffer[0]; /* Ignore +1/2/3 */

  if (sierra_read_int(SIERRA_REG_RESOLUTION) != 0) {
    goto out_err;
  }
  cam_info.quality_mode = buffer[0]; /* Ignore +1/2/3 */

  if (sierra_read_int(SIERRA_REG_BATTERY) != 0) {
    goto out_err;
  }
  cam_info.battery_level = (buffer[0]*100)/256; /* Ignore +1/2/3 */

  if (sierra_read_int(SIERRA_REG_DATE) != 0) {
    goto out_err;
  }
#ifndef __CC65__
  cam_date     =  buffer[0]
               + (buffer[1] << 8)
               + (buffer[2] << 16)
               + (buffer[3] << 24);
#else
  /* Get size (24 bits little endian)*/
  ((unsigned char *)&cam_date)[0] = buffer[0];
  ((unsigned char *)&cam_date)[1] = buffer[1];
  ((unsigned char *)&cam_date)[2] = buffer[2];
  ((unsigned char *)&cam_date)[3] = buffer[3];
#endif
  tm_time = localtime(&cam_date);
  cam_info.date.year   = tm_time->tm_year + 1900;
  cam_info.date.month  = tm_time->tm_mon + 1;
  cam_info.date.day    = tm_time->tm_mday;
  cam_info.date.hour   = tm_time->tm_hour;
  cam_info.date.minute = tm_time->tm_min;

  return 0;
out_err:
  return -1;
}

static void sierra_get_filename(uint8 n_pic, char *dirname, char *filename) {
  sprintf(filename, "%s%sIMAGE%d.JPG",
        IS_NOT_NULL(dirname)?dirname:"",
        IS_NOT_NULL(dirname)?"/":"", n_pic);
}

static uint8 sierra_get_picture_data(uint8 n_pic, int fd, off_t avail, uint8 full_size) {
  off_t pic_size;
  uint8 n_blocks, cur_block;

  ui_get_image_header_str();

  if (sierra_write_int(SIERRA_REG_PIC_NUM , n_pic) != 0
   || sierra_read_int(full_size ? SIERRA_REG_PIC_SIZE : SIERRA_REG_THUMB_SIZE) != 0) {
    goto out_err;
  }

#ifndef __CC65__
  pic_size     =  buffer[0]
               + (buffer[1] << 8)
               + (buffer[2] << 16)
               + (buffer[3] << 24);
#else
  /* Get size (24 bits big endian)*/
  ((unsigned char *)&pic_size)[0] = buffer[0];
  ((unsigned char *)&pic_size)[1] = buffer[1];
  ((unsigned char *)&pic_size)[2] = buffer[2];
  ((unsigned char *)&pic_size)[3] = buffer[3];
#endif

  if (full_size) {
    if (pic_size > avail) {
      errno = ENOSPC;
      goto out_err;
    }
    ui_get_image_str(640, 480, pic_size);
  } else {
    ui_get_thumbnail_str(n_pic);
  }

  n_blocks = (pic_size >> 11) + 1;
  progress_bar(2, wherey(), scrw - 2, 0, n_blocks);

  sierra_build_packet(SIERRA_PACKET_COMMAND, 2, OP_GET_STRING,
                      full_size ? SIERRA_REG_PIC_DATA : SIERRA_REG_THUMB_DATA);
  sierra_write_packet();
  PC_DEBUG_PRINTF("packet type %02X length %d\n", sierra_packet_type, sierra_response_len);
  PC_DEBUG_BUFFER("read_string reply OK: ", buffer, sierra_response_len);

  do {
    if (sierra_read_packet() != 0) {
      PC_DEBUG_PRINTF("Read string failed\n");
    goto out_err;
    }
    PC_DEBUG_PRINTF("Received %d bytes\n", sierra_response_len);
    write(fd, buffer, sierra_response_len);
    progress_bar(2, wherey(), scrw - 2, ++cur_block, n_blocks);

    sierra_write_ack();
  } while (sierra_response_continues);
  PC_DEBUG_PRINTF("done\n");
  return 0;
out_err:
  return -1;
}

static uint8 sierra_get_picture(uint8 n_pic, int fd, off_t avail) {
  return sierra_get_picture_data(n_pic, fd, avail, 1);
}

#if 0
static uint8 sierra_get_thumbnail(uint8 n_pic, int fd) {
  th_info.flash_mode   = 0xFF;
  th_info.quality_mode = 0xFF;
  return sierra_get_picture_data(n_pic, fd, 0, 0);
}
#endif

#pragma warn(unused-param, push, off)
static uint8 sierra_set_camera_name(const char *name) {
  return sierra_write_string(SIERRA_REG_NAME, name, strlen(name));
}

static uint8 sierra_set_camera_time(uint8 day, uint8 month, uint8 year, uint8 hour, uint8 minute, uint8 second) {
  struct tm date;

  date.tm_mday = day;
  date.tm_mon  = month-1;
  date.tm_year = year+100;
  date.tm_hour = hour;
  date.tm_min  = minute;
  date.tm_sec  = second;

  return sierra_write_int(SIERRA_REG_DATE, mktime(&date));
}

static uint8 sierra_set_quality(uint8 quality) {
  if (quality > max_quality_mode) {
    quality = 1;
  }
  if (sierra_model == SIERRA_NIKON_COOLPIX900) {
    if (cam_info.quality_mode < 4 && quality > 3) {
      quality -= 3;
    }
    if (cam_info.quality_mode > 3 && quality < 4) {
      quality += 3;
    }
  }
  return sierra_write_int(SIERRA_REG_RESOLUTION, quality);
}

static uint8 sierra_set_flash(uint8 mode) {
  return sierra_write_int(SIERRA_REG_FLASH_MODE, mode % 3);
}

static uint8 sierra_take_picture(void) {
  return sierra_action(SIERRA_ACTION_CAPTURE, 0);
}

static uint8 sierra_delete_pictures(void) {
  return sierra_action(SIERRA_ACTION_DELETE_ALL, 0);
}

static const char *sierra_get_quality_str(uint8 is_pic, uint8 mode) {
  if (mode == 0xFF) {
    return "unknown";
  }
  if (mode > max_quality_mode) {
    mode = 1;
  }
  if (sierra_model == SIERRA_NIKON_COOLPIX900) {
    switch(mode) {
    case 1:  return "basic (VGA)";
    case 2:  return "normal (VGA)";
    case 3:  return "fine (VGA)";
    case 4:  return "basic (1280)";
    case 5:  return "normal (1280)";
    case 6:  return "fine (1280)";
    }
  } else {
    switch(mode) {
    case 2:  return "high";
    case 1:  return "low";
    }
  }

  #ifndef __CC65__
  return "unknown";
  #endif
}

static const char *sierra_get_flash_str(uint8 is_pic, uint8 mode) {
  if (mode == 0xFF) {
    return "unknown";
  }
  switch(mode % 3) {
  case 0:  return "automatic";
  case 1:  return "forced";
  case 2:  return "off";
  }
  #ifndef __CC65__
  return "unknown";
  #endif
}

#pragma warn(unused-param, pop)
