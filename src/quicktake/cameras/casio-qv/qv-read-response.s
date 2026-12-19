        .export             _casio_qv_read_block

        .import             _simple_serial_read_no_irq
        .import             _serial_read_byte_no_irq
        .import             _serial_putc_direct

        .import             _buffer

        .import             returnFFFF, pushax

        .importzp           ptr1

        .include            "stdio.inc"
        .include            "qv.inc"

.segment "CQV"

retries:          .byte 5
block_size:       .byte 0, 0

.proc _casio_qv_read_block
        lda       #>_buffer   ; Reset address for read
        sta       store_byte+2

        ; Read STX
        jsr       _serial_read_byte_no_irq
        cmp       #bSTX
        beq       :+
        lda       #bNAK
        jsr       _serial_putc_direct
        jmp       returnFFFF

:       ; Read block size
        jsr       _serial_read_byte_no_irq
        sta       block_size+1
        sta       ptr1        ; Number of pages
        jsr       _serial_read_byte_no_irq
        sta       block_size
        .assert <_buffer = 0, error
        ldy       #$00        ; Set index in buffer
        tax                   ; Number of bytes

next_byte:
        bne       :+
        dec       ptr1
        bmi       done
        jsr       _serial_read_byte_no_irq
store_byte:
        sta       _buffer,y
        iny
        bne       :+
        inc       store_byte+2; Prepare for next page

:       dex
        jmp       next_byte

done:
        ; Read last two bytes, ETX/ETX and checksum
        jsr       _serial_read_byte_no_irq
        sta       eop
        jsr       _serial_read_byte_no_irq

        ; Ignore checksum and return value
        lda       #0
        tax

eop = *+1
        ldy       #$FF
        cpy       #bETX
        beq       :+
        lda       block_size
        ldx       block_size+1
:       rts
.endproc
