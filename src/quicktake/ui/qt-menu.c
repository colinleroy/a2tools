#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/statvfs.h>

#include "dget_text.h"
#include "extended_conio.h"
#include "file_select.h"
#include "hgr.h"
#include "path_helper.h"
#include "progress_bar.h"
#include "scrollwindow.h"
#include "simple_serial.h"
#include "clrzone.h"
#include "splash.h"
#include "../decoders/qt-conv.h"
#include "../cameras/qt-serial.h"
#include "../cameras/qt-thumbs.h"
#include "qt-edit-image.h"
#include "qt-state.h"
#include "runtime_once_clean.h"
#include "a2_features.h"
#include "zx02_decompress_in_place.h"
#include "zexec.h"

uint8 scrw, scrh;
uint8 camera_connected;
camera_info cam_info;
thumb_info th_info;
uint8 do_debug = 0;
unsigned char exec_pass = 0;

#ifdef __CC65__
  #pragma static-locals(push, on)
#endif

#define WELCOME_STR "Welcome to Quicktake for Apple II - (c) Colin Leroy-Mira, https://colino.net\r\n"

static int8 check_file_existence(char *filename, uint8 silent);
static uint8 print_menu(void);

#pragma code-name(push, "LC")

static void print_header(void) {
  gotoxy(0, 0);
  if (camera_connected) {
    cprintf("%s connected - %d%% battery%s - %02d/%02d/%04d %02d:%02d\r\n"
           "%d photos taken, %d left, %s quality, %s flash - ",
          cam_info.name, cam_info.battery_level, cam_info.charging? " (charging)":"",
          cam_info.date.day, cam_info.date.month, cam_info.date.year,
          cam_info.date.hour, cam_info.date.minute,
          cam_info.num_pics, cam_info.left_pics, cam_get_quality_str(0, cam_info.quality_mode),
          cam_get_flash_str(0, cam_info.flash_mode));
  } else {
    cputs("No camera detected\r\n");
  }
#ifdef __CC65__
  cprintf("Free RAM: %zuB\r\n", _heapmemavail());
#endif
  chline(scrw);
}

#pragma code-name(pop)

static int8 save_picture(uint8 n_pic, char *set_filename) {
  char filename[64];
  struct statvfs sv;
  char *dirname;
  int fd, saved_errno;
  off_t avail_bytes;

  filename[0] = '\0';
#ifdef __CC65__
again:

  if (IS_NULL(set_filename)) {
    clrscr();
    cprintf("Saving and converting picture %d...\r\n\r\n", n_pic);
    dirname = file_select(1, "Select directory");
    if (dirname == NULL) {
      errno = ENOENT;
      return -1;
    }
    gotox(0);

    cam_get_filename(n_pic, dirname, filename);
    free(dirname);
    cputs("Enter filename: ");
    dget_text_single(filename, 60, NULL);

    if (filename[0] == '\0' || filename[strlen(filename) - 1] == '/') {
      errno = ENOENT;
      return -1;
    }
  } else {
    strncpy(filename, set_filename, sizeof(filename)-1);
    cprintf("Saving picture %d to %s...\r\n\r\n", n_pic, filename);
  }
#else
  sprintf(filename, "image%02d%s", n_pic, cam_file_extension[serial_model]);
#endif

  if (check_file_existence(filename, IS_NOT_NULL(set_filename))) {
    errno = EEXIST;
    goto handle_early_err;
  }

#ifdef __CC65__
  if (statvfs(filename, &sv) != 0) {
    goto err_io;
  }
#else
  sv.f_bfree=1024;
  sv.f_bsize=512;
#endif

  avail_bytes = sv.f_bfree * sv.f_bsize;

  /* Special case for /RAM: Don't allow saving there if it's not LARGE,
   * as we'll use it for the 8bits grayscale buffer */
  if (!strncmp(dirname, "/RAM", 4) && avail_bytes < (256UL * 1024UL)) {
    cputs("\r\nNot enough space available.");
    cgetc();
    errno = ENOSPC;
    goto handle_early_err;
  }

  fd = open(filename, O_WRONLY|O_CREAT);
  if (fd <= 0) {
    goto err_io;
  }

  if (cam_get_picture(n_pic, fd, avail_bytes) == 0) {
    uint16 tmp = n_pic;
    close(fd);
    if (IS_NOT_NULL(set_filename)) {
      return 0;
    }
    state_set(STATE_GET, tmp, NULL);
    exec_pass = 1;
    qt_convert_image(filename);
  } else {
    saved_errno = errno;
    close(fd);
    unlink(filename);
    errno = saved_errno;
err_io:
    cputs("  Error saving picture: ");
    cputs(strerror(errno));
    cputs("\r\n");
    cgetc();
    return -1;
  }
  return 0;

handle_early_err:
  if (IS_NOT_NULL(set_filename)) {
    return -1;
  } else {
    goto again;
  }
}

static int8 check_file_existence(char *filename, uint8 silent) {
  int fd = open(filename, O_RDONLY);
  if (fd > 0) {
    char c;
    close(fd);
    if (silent) {
      return 1;
    }
    cputs("File exists. Overwrite? (y/N)\r\n");
    c = tolower(cgetc());
    if (c != 'y') {
      return 1;
    }
    unlink(filename);
  }
  return 0;
}

#pragma code-name(push, "LC")

static uint8 print_menu(void) {
  cputs("Menu\r\n\r\n");
  if (camera_connected) {
    cputs(" G. Get and convert picture from camera\r\n");
    cputs(" M. Get many pictures from camera\r\n");
    if (cam_features & CAM_CAN_GET_THUMBNAIL)
      cputs(" P. Preview pictures on camera\r\n");
    if (cam_features & CAM_CAN_TAKE_PICTURE)
      cputs(" S. Snap a picture\r\n");
    cputs("\r\n");
    if (cam_features & CAM_CAN_DELETE_PICTURES)
      cputs(" D. Delete all pictures from camera\r\n");
    if (cam_features & CAM_CAN_SET_CAMERA_NAME)
      cputs(" N. Set camera name\r\n");
    if (cam_features & CAM_CAN_SET_CAMERA_TIME)
      cputs(" T. Set camera time\r\n");
    if (cam_features & CAM_CAN_SET_QUALITY)
      cprintf(" Q. Set quality to %s\r\n",
              cam_get_quality_str(0, cam_info.quality_mode + 1));
    if (cam_features & CAM_CAN_SET_FLASH)
      cprintf(" F. Set flash to %s\r\n",
              cam_get_flash_str(0, cam_info.flash_mode + 1));
  } else {
    cputs(" M. Modify camera model\r\n");
    cputs(" R. Retry connecting camera\r\n");
  }
  cputs(  "\r\n"
          " C. Convert a raw picture from disk\r\n"
          " V. View a converted picture from disk\r\n");
  if (camera_connected) {
  }
  cputs(   "\r\n"
           " A. About this program\r\n"
           " 0. Exit\r\n\r\n");
  return cgetc();
}

static void many_pic_header(const char *str) {
  clrscr();
  cputs("Get pictures from the camera - ");
  cputs(str);
  cputs("\r\n\r\n");
}

static void get_many_pictures(uint8 num_pics) {
  char buf[5];
  uint8 first_pic, last_pic, i, fi, prefix_len;
  uint8 num_imgs;

  char filename[64];
  char *dirname;

  many_pic_header("Select pictures to download.");

  cputs("First picture? ");

  buf[0] = '1';
  buf[1] = '\0';
  dget_text_single(buf, 4, NULL);

  if (buf[0] == '\0')
    return;
  first_pic = atoi(buf);

  cputs("Last picture? ");

  sprintf(buf, "%d", num_pics);
  dget_text_single(buf, 4, NULL);

  if (buf[0] == '\0')
    return;
  last_pic = atoi(buf);

  if (first_pic < 1 || first_pic > num_pics) {
    cprintf("No image %d in camera.\r\n"
           "Please press a key...", first_pic);
    cgetc();
    return;
  }
  if (last_pic < 1 || last_pic > num_pics) {
    cprintf("No image %d in camera.\r\n"
           "Please press a key...", last_pic);
    cgetc();
    return;
  }

  many_pic_header("Choose where to save pictures.");
  cputs("Image number will be appended to the prefix you choose.\r\n"
        "Existing files will be preserved.\r\n\r\n");

  num_imgs = last_pic - first_pic + 1;
  cprintf("Downloading %d images will require %d to %d kB of storage.\r\n\r\n",
          num_imgs, num_imgs*29, num_imgs*120);

  dirname = file_select(1, "Select directory");
  if (dirname == NULL || dirname[0] == '\0') {
    return;
  }
  gotox(0);
  cputs("Enter filename prefix: ");
  strcpy(filename, dirname);
  strcat(filename, "/IMAGE");
  free(dirname);

  dget_text_single(filename, 60, NULL);
  if (buf[0] == '\0')
    return;

  prefix_len = strlen(filename);


  for (fi = i = first_pic; i <= last_pic; i++, fi++) {
try_again:
    sprintf(buf, "%d", fi);
    filename[prefix_len] = '\0';
    strcat(filename, buf);
    strcat(filename, cam_file_extension[serial_model]);

    many_pic_header("Downloading pictures...");
    if (save_picture(i, filename) != 0) {
      if (errno == EEXIST) {
        fi++;
        goto try_again;
      } else if (errno == EINVAL) {
        continue;
      } else {
        cprintf("\r\nCould not save picture %d. Non-recoverable error: ", i);
        cputs(strerror(errno));
        cgetc();
        return;
      }
    }
  }
}

static void get_one_picture(uint8 num_pics) {
#ifdef __CC65__
  char buf[5];
#else
  char buf[20];
#endif
  uint8 n_pic;
  uint16 tmp;

  clrscr();

  cputs("Get a picture from the camera\r\n\r\n"

        "Picture number? ");

  buf[0] = '\0';

  if (state_load(STATE_GET, &tmp, NULL) == 0) {
    if (tmp < num_pics)
      sprintf(buf, "%u", tmp + 1);
  }
  dget_text_single(buf, 4, NULL);

  if (buf[0] == '\0')
    return;

  n_pic = atoi(buf);
  if (n_pic < 1 || n_pic > num_pics) {
    cprintf("No image %d in camera.\r\n"
           "Please press a key...", n_pic);
    cgetc();
    return;
  }
  save_picture(n_pic, NULL);
}

static void set_camera_name(const char *name) {
  char buf[32];

  if (name == NULL) {
    return;
  }

  clrscr();
  cputs("Camera renaming\r\n\r\n"

        "New camera name: ");

  strncpy(buf, name, 31);
  dget_text_single(buf, 31, NULL);

  cam_set_camera_name(buf);
}

static void set_camera_time(void) {
  char *names[5] = {"Day","Month","Year","Hour","Minute"};
  char buf[5];
  uint8 vals[5];
  uint8 i;

  clrscr();
  cputs("Camera time setting\r\n\r\n"

        "Please enter the current date and time:\r\n");

  for (i = 0; i < 5; i++) {
    buf[0] = '\0';
    cputs(names[i]);
    cputs(": ");
    dget_text_single(buf, 5, NULL);
    vals[i] = (uint8)(atoi(buf) % 100);
  }

  cam_set_camera_time(vals[0], vals[1], vals[2], vals[3], vals[4], 0);
}

#pragma code-name(pop)
#pragma code-name(push, "LC")

static void delete_pictures(void) {
  clrscr();
  cputs("Pictures deletion\r\n\r\n"

        "Delete all pictures on camera? (y/N)\r\n");

  if (tolower(cgetc()) == 'y') {
    cputs("Deleting pictures, please wait...\r\n");
    cam_delete_pictures();
  }
  cputs("Done!...\r\n");
}

static void take_picture(void) {
  clrscr();
  cputs("Taking a picture...\r\n\r\n");
  cam_take_picture();
  cputs("Done!...\r\n");
}
#pragma code-name(pop)

void clear_dhgr(void);

static void show_thumbnails(uint8 num_pics) {
  int8 i = 1;
  uint16 tmp;
  char c = 0;
  char thumb_buf[32];
  int fd;

  if (num_pics == 0) {
    return;
  }

  init_graphics(1, 0);
  hgr_mixon();

  if (state_load(STATE_PREVIEW, &tmp, NULL) == 0) {
    i = tmp;
    if (i > num_pics) {
      i = 0;
    }
  }

  do {
    set_scrollwindow(0, scrh);

    fd = open(THUMBNAIL_NAME, O_WRONLY|O_CREAT);
    if (fd <= 0) {
      goto err_thumb_io;
    }

    clrscr();
    gotoxy(0,20);

    c = cam_get_thumbnail(i, fd);
    close(fd);

    if (c != 0) {
err_thumb_io:
      cputs("\r\nError getting thumbnail.\r\n");
      cgetc();
      break;
    }

    tmp = i;
    state_set(STATE_PREVIEW, tmp, NULL);
    sprintf(thumb_buf, "Thumbnail %d", i);
    clear_dhgr();
    qt_edit_image(thumb_buf, THUMB_WIDTH*2);

    set_scrollwindow(0, scrh);
    clrscr();
    gotoxy(0,20);

    cprintf("%s (%s quality, flash %s, %02d/%02d/%04d %02d:%02d)\r\n"
           "G: get full picture, Esc: exit, N: next thumbnail, P: previous thumbnail",
           thumb_buf, cam_get_quality_str(1, th_info.quality_mode),
           cam_get_flash_str(1, th_info.flash_mode), th_info.date.day, th_info.date.month,
           th_info.date.year, th_info.date.hour, th_info.date.minute);

get_key:
    c = tolower(cgetc());
    switch (c) {
      case 'n':
        i++;
        if (i > num_pics) {
          i = 1;
        }
        break;
      case 'p':
        i--;
        if (i == 0) {
          i = num_pics;
        }
        break;
      case 'g':
      case CH_ESC:
        goto done;
      default:
        goto get_key;
    }
  } while (1);
done:
  unlink(THUMBNAIL_NAME);

  if (c == 'g') {
    init_text();
    set_scrollwindow(0, scrh);
    save_picture(i, NULL);
  }
}

#pragma code-name(push, "LC")

static void print_welcome(void) {
  if (!do_debug) {
    init_graphics(1, 0);
    set_scrollwindow(20, scrh);
    hgr_mixon();
    clrscr();
  }
  cputs(WELCOME_STR);
  if (!do_debug) {
    set_scrollwindow(21, scrh);
  }
}

static void show_about(void) {
  int fd;

  reopen_start_device();
  bzero(buffer, sizeof(buffer));
  zx02_decompress_in_place("ABOUT.ZX", (char *)buffer, (char *)buffer+sizeof(buffer));
  set_scrollwindow(0, scrh);
  clrscr();
  cputs((char *)buffer);
  close(fd);
  cgetc();
}

#pragma code-name(pop)

#ifdef DEBUG_THUMB
uint8 load_driver(char *drv, CamSpeed speed);
#endif

#pragma code-name(push, "RT_ONCE")
static uint8 setup(int argc, char *argv[]) {
  uint16 is_reedit = 0;
  char *reedit_name;

  /* We want the fastest speed possible, let driver figure out
   * what it can do */
  uint8 target_speed = SER_BAUD_115200;

  register_start_device();

#ifdef __CC65__
  try_videomode(VIDEOMODE_80COL);
#endif

// debug helpers
#ifdef DEBUG_THUMB
  #if DEBUG_THUMB==50
  load_driver("DC50.ZX", SER_BAUD_115200);
  serial_model = QT_MODEL_DC50;
  #endif
  #if DEBUG_THUMB==100
  load_driver("QT1X0.ZX", SER_BAUD_115200);
  serial_model = QT_MODEL_100;
  #endif
  #if DEBUG_THUMB==150
  load_driver("QT1X0.ZX", SER_BAUD_115200);
  serial_model = QT_MODEL_150;
  #endif
  #if DEBUG_THUMB==200
  load_driver("FUJI.ZX", SER_BAUD_115200);
  serial_model = QT_MODEL_FUJI;
  #endif
  #if DEBUG_THUMB==3000
  load_driver("DY10C.ZX", SER_BAUD_115200);
  serial_model = QT_MODEL_DY10C;
  #endif
  while (1) {
    clear_dhgr();
    qt_edit_image("/QTTEST/THUMB", THUMB_WIDTH*2);
    cgetc();
  }
#endif
#ifdef DEBUG_HD
  if (argc == 1) {
    exec_pass = 1;
    #if DEBUG_HD==50
    zexec("-RADCCONV /HD/TEST50.KDC 0 0 640 480");
    #endif
    #if DEBUG_HD==100
    zexec("-QKTKCONV /HD/TEST100.QTK 0 0 640 480");
    #endif
    #if DEBUG_HD==150
    zexec("-RADCCONV /HD/TEST150.QTK 0 0 640 480");
    #endif
    #if DEBUG_HD==200
    zexec("-JPEGCONV /HD/TEST200.JPG 0 0 640 480");
    #endif
    #if DEBUG_HD==3000
    zexec("-DCTCONV /HD/TEST3000.DCT 0 0 640 480");
    #endif
    #if DEBUG_HD==4000
    zexec("-TIFFCONV /HD/TEST4000.TIFF 0 0 640 480");
    #endif
  }
#endif
#ifdef DEBUG_FLOPPY
  if (argc == 1) {
    exec_pass = 1;
    #if DEBUG_FLOPPY==50
    zexec("-RADCCONV /QTTEST/TEST50.KDC 0 0 640 480");
    #endif
    #if DEBUG_FLOPPY==100
    zexec("-QKTKCONV /QTTEST/TEST100.QTK 0 0 640 480");
    #endif
    #if DEBUG_FLOPPY==150
    zexec("-RADCCONV /QTTEST/TEST150.QTK 0 0 640 480");
    #endif
    #if DEBUG_FLOPPY==200
    zexec("-JPEGCONV /QTTEST/TEST200.JPG 0 0 640 480");
    #endif
    #if DEBUG_FLOPPY==3000
    zexec("-DCTCONV /QTTEST/TEST3000.DCT 0 0 640 480");
    #endif
    #if DEBUG_FLOPPY==4000
    zexec("-TIFFCONV /QTTEST/TEST4000.TIFF 0 0 640 480");
    #endif
  }
#endif

  screensize(&scrw, &scrh);
  print_welcome();

  serial_model = QT_MODEL_UNKNOWN;
  if (state_load(STATE_EDIT, &is_reedit, &reedit_name) == 0) {
      qt_edit_image(reedit_name, is_reedit);
      state_set(STATE_EDIT, 0, NULL);
      return 0; /* Don't try to connect */
  } else if (argc == 3) {
    is_reedit = atoi(argv[2]);
    if (is_reedit) {
      qt_edit_image(argv[1], is_reedit);
      return 0; /* Don't try to connect */
    }
  }

  /* Remove temporary files */
  unlink(TMP_NAME);

  while (cam_serial_connect(target_speed) != 0) {
    char c;

    cprintf("Please turn the Quicktake off and on. Try again?\r\n");
    if (target_speed != SER_BAUD_9600)
      cputs("Y: retry, 9: try at 9600bps, C: configure, N: don't try (Y/9/c/n)\r\n");
    else
      cputs("Y: retry, C: configure, N: don't try (Y/c/n)\r\n");

    c = tolower(cgetc());
    if (c == 'n')
      return 0;
    print_welcome();
    if(c == '9')
      target_speed = SER_BAUD_9600;
    if(c == 'c') {
      init_text();
      set_scrollwindow(0, scrh);
      clrscr();
      zexec("1"); /* Config, forced */
    }
  }
  return 1;
}

#pragma code-name(pop)

#pragma code-name(push, "LC")

#ifdef __CC65__
extern uint8 auxhgr_keep;
#endif
void unlink_temp_files(void) {
  unlink(TMP_NAME);
  unlink(THUMBNAIL_NAME);

  /* Don't unlink AUXHGR, if exec'ing decoder, as we want *conv to start
   * writing GREY *after* that file. */
  auxhgr_keep = exec_pass;

  if (!exec_pass) {
    state_unlink();
  }
}

#pragma code-name(pop)

int main(int argc, char *argv[])
{
  uint8 choice;

  clrscr();

  zxloader_name = "CONFIG.SYSTEM";

  __asm__("bit $C061");     /* Open-Apple ? */
  __asm__("bpl %g", nodebug);
  do_debug = 1;
nodebug:
  reserve_auxhgr_file();
  atexit(&unlink_temp_files);
  camera_connected = setup(argc, argv);
menu:
  init_text();
  set_scrollwindow(0, scrh);
  clrscr();

  if (camera_connected) {
    cputs("Getting information... ");
    if (cam_get_information() != 0) {
      camera_connected = 0;
    }
  }

  runtime_once_clean();

  print_header();

  set_scrollwindow(4, scrh);
  gotoxy(0, 0);

  choice = tolower(print_menu());

  /* Choices available with or without a connected camera */
  switch(choice) {
    case 'c':
      qt_convert_image(NULL);
      goto menu;
    case 'v':
      qt_view_image(NULL, NULL);
      goto menu;
    case 'a':
      show_about();
      goto menu;
    case '0':
      goto out;
    default:
      break;
  }

  /* Choices available only with a camera connected */
  if (camera_connected) {
    switch(choice) {
      case 'g':
        get_one_picture(cam_info.num_pics);
        break;
      case 'm':
        get_many_pictures(cam_info.num_pics);
        break;
      case 'p':
        if (cam_features & CAM_CAN_GET_THUMBNAIL)
          show_thumbnails(cam_info.num_pics);
        break;
      case 'd':
        if (cam_features & CAM_CAN_DELETE_PICTURES)
          delete_pictures();
        break;
      case 's':
        if (cam_features & CAM_CAN_TAKE_PICTURE)
          take_picture();
        break;
      case 'n':
        if (cam_features & CAM_CAN_SET_CAMERA_NAME)
          set_camera_name(cam_info.name);
        break;
      case 't':
        if (cam_features & CAM_CAN_SET_CAMERA_TIME)
          set_camera_time();
        break;
      case 'q':
        if (cam_features & CAM_CAN_SET_QUALITY)
          cam_set_quality(cam_info.quality_mode + 1);
        break;
      case 'f':
        if (cam_features & CAM_CAN_SET_FLASH)
          cam_set_flash(cam_info.flash_mode + 1);
        break;
      default:
        break;
    }
  } else if (choice == 'r') {
    exec_pass = 1;
    zexec("-SLOWTAKE");
  } else if (choice == 'm') {
    zexec("1"); /* Config, forced */
  }

  goto menu;

out:
  state_unlink();
  return 0;
}

#ifdef __CC65__
  #pragma static-locals(pop)
#endif
