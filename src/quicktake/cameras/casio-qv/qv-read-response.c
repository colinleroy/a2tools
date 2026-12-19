#include <errno.h>
#include "a2_features.h"
#include "platform.h"
#include "extended_conio.h"
#include "progress_bar.h"
#include "simple_serial.h"
#include "qv.h"
#include "qv-read-response.h"
#include "../pc-debug.h"
#include "../qt-serial.h"
#include "../../ui/ui.h"

#pragma code-name(push, "CQV")
#pragma rodata-name(push, "CQV")
#pragma data-name(push, "CQV")
#pragma bss-name(push, "CQV")

static uint8 c;

/* Read a reply from the camera */
int16 casio_qv_read_block(void) {
  uint8 retries = 5;
  uint8 checksum, eop[2];
  int16 block_size, i;

again:
  /* Read STX */
  if (simple_serial_read_no_irq((char *)buffer, 1) == EOF
   || buffer[0] != STX) {
send_nak:
    simple_serial_putc(NAK);
    if (retries--) {
      goto again;
    } else {
      goto io_err;
    }
  }

  /* Read sector size */
  if (simple_serial_read_no_irq((char *)buffer, 2) == EOF) {
io_err:
    errno = EIO;
    return -1;
  }
  i = block_size = (buffer[0] << 8) | buffer[1];
  checksum = buffer[0] + buffer[1];

  /* Get one sector */
  if (simple_serial_read_no_irq((char *)buffer, block_size) == EOF) {
    goto io_err;
  }

  /* Get either ETB or ETX, plus checksum
   * Get it in eop to avoid overwriting buffer
   */
  if (simple_serial_read_no_irq((char *)eop, 2) == EOF) {
    goto io_err;
  }

  /* Compute checksum */
  while (i--) {
    checksum += buffer[i];
  }

  checksum += eop[0];
  checksum = ~checksum;
  if (eop[1] != checksum) {
    goto io_err;
  }

  return eop[0] == ETX ? 0 : block_size;
}
