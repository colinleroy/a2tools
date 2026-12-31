#include <conio.h>
#include <ctype.h>
#include <string.h>

#include "a2_features.h"
#include "clrzone.h"
#include "simple_serial.h"
#include "path_helper.h"
#include "platform.h"
#include "scrollwindow.h"
#include "zexec.h"

typedef struct _cam_driver {
  char *driver_name;
  char *camera_name;
  uint8 note;
} cam_driver;

static char *notes[] = {
  NULL,
  "Note: Decoding limited to 640x480 JPEG pictures",
  "Note: Decoding limited to TIFF pictures and 640x480 JPEG pictures",
};

static cam_driver cameras[] = {
  {"SRRA.ZX",  "Agfa ePhoto series", 1},
  {"QT1X0.ZX", "Apple Quicktake 100, 150", 0},
  {"FUJI.ZX",  "Apple Quicktake 200", 0},
  {"PS350.ZX", "Canon PowerShot 350", 0},
  {"DY10C.ZX", "Chinon ES-3000", 0},
  {"DY10C.ZX", "Dycam 10-C", 0},
  {"SRRA.ZX",  "Epson PhotoPC series", 1},
  {"FUJI.ZX",  "Fujifilm DS, DX, MX series", 1},
  {"DC50.ZX",  "Kodak DC50 Zoom", 0},
  {"DC2X0.ZX", "Kodak DC200, DC210, DC215", 1},
  {"PS350.ZX", "Konika Q-Mini", 0},
  {"SRRA.ZX",  "Nikon Coolpix 800, 900, 950, 990, 995", 1},
  {"SRRA.ZX",  "Olympus Camedia series", 2},
  {"PS350.ZX", "Panasonic NV-DCF1", 0},
  {"SRRA.ZX",  "Sanyo VPC series", 1},
  {"SRRA.ZX",  "Sierra Imaging SD640", 0},

  {NULL, NULL, 0}
};

static void camera_configure(void) {
  int8 i;
  int8 max_driver_num = 0;
  unsigned char c;

  clrscr();
  for (i = 0; cameras[i].driver_name; i++) {
    gotoxy(2, i); cputs(cameras[i].camera_name);
  }

  max_driver_num = i - 1;

  i = 0;
  goto select;

  while ((c = tolower(cgetc())) != CH_ENTER) {
    gotoxy(0, i);
    cputc(' ');
    switch(c) {
      case CH_CURS_DOWN: i++; break;
      case CH_CURS_UP:   i--; break;
    }
    if (i < 0) {
      i = max_driver_num;
    }
    if (i > max_driver_num) {
      i = 0;
    }
select:
    gotoxy(0, i);
    cputc('>');

    gotoxy(0, 19); clreol();
    if (cameras[i].note) {
      cputs(notes[cameras[i].note]);
    }
  }
  /* Copy the selected driver name to the ser_params struct */
  strcpy(ser_params.extra_parameters, cameras[i].driver_name);
}

static void header(char *str) {
  set_scrollwindow(0, 24);
  clrscr();
  cputs("Quicktake for Apple II - configuration\r\n");
  chline(80);
  cputs(str);
  set_scrollwindow(4, 24);
}

void main(int argc, char *argv) {
  if (!has_128k) {
    cputs("This program requires 128kB of memory.");
    cgetc();
    exit(1);
  }

  register_start_device();

  zxloader_name = "CONFIG.SYSTEM";
#if defined(DEBUG_FLOPPY) && DEBUG_FLOPPY != 0
  zexec("-SLOWTAKE");
#endif
#if defined(DEBUG_HD) && DEBUG_HD != 0
  zexec("-SLOWTAKE");
#endif
#ifdef DEBUG_THUMB
  zexec("-SLOWTAKE");
#endif

#ifdef __CC65__
  try_videomode(VIDEOMODE_80COL);
  if (!has_80cols) {
    cputs("This program requires 80 columns.");
    cgetc();
    exit(1);
  }
#endif

  simple_serial_read_config();

  /* Configure when forced (by param) or no config exists */
  if (argc > 1 || ser_params.extra_parameters[0] == 0) {
    /* Camera selector */
    header("Please select your camera:\r\n");
    camera_configure();

    /* Serial ports configuration */
    header("Please enter your serial ports settings:\r\n");
    simple_serial_configure();

    /* And save ! */
    simple_serial_write_config();
  }
  zexec("-SLOWTAKE");
}
