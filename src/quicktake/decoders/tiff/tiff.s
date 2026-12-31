        .export         _qt_load_raw, _decoder_name
        .export         _read_size, _skip_sequence
        .export         _cache_start
        .import         _histogram_low, _histogram_high
        .import         _special_x_orig_offset, _orig_x_offset
        .import         _raw_image, _cache, _data_offset

        .import         _lseek, _read, _ifd
        .import         decsp4, decsp6

        .importzp       c_sp

        .include        "stdio.inc"

.segment "RODATA"

_decoder_name:    .asciiz "TIFF"
_cache_start:     .addr _cache

.segment "BSS"

_read_size:       .res 2
_skip_sequence:   .res 16
s:                .res 1
row:              .res 1

.segment "CODE"

.proc _qt_load_raw
        .assert <_raw_image = 0, error; Need aligned destination buffer
        lda     #>_raw_image
        sta     store_dest_pixel+2

        lda     #(BAND_HEIGHT*192/480); BAND_HEIGHT is num unscaled lines.
        sta     row

        lda     #0
        sta     s

next_row:
        .assert <_cache = 0, error; Need aligned cache
        lda     #>_cache          ; Each row is read at cache start
        sta     load_source_pixel+2

        jsr     read_line

        ldy     #$00
        ldx     _orig_x_offset    ; Preload the first X offset, and
        jmp     load_source_pixel ; skip the first page increment

; --------------------------------------; Inlined helpers, close enough to branch
inc_orig_y_high:                        ; Increment of source data
        inc     load_source_pixel+2
        ldx     _special_x_orig_offset,y
        jmp     load_source_pixel

inc_histogram_high:                     ; Increment of histogram
        inc     _histogram_high,x
        jmp     check_x
; --------------------------------------; End of inlined helpers, close enough to branch

next_x:
        ldx     _orig_x_offset,y  ; if (*cur_orig_x == 0) cur+=256
        beq     inc_orig_y_high

load_source_pixel:
        lda     _cache,x          ; patched, get current pixel
store_dest_pixel:
        sta     _raw_image,y      ; Store scaled

        tax                       ; update histogram
        inc     _histogram_low,x
        beq     inc_histogram_high

check_x:
        iny
        bne     next_x
        inc     store_dest_pixel+2; Scaled line done. Next output page and next line

        jsr     skip_lines        ; Skip the next lines for vertical scaling

        dec     row               ; On to the next scaled row!
        bne     next_row

        lda     #0
        tax
        rts
.endproc

.proc read_line
        jsr     decsp4            ; Prepare to call read
        ldy     #$03
        lda     #$00              ; ifd is never going to be > 255
        sta     (c_sp),y
        dey
        lda     _ifd
        sta     (c_sp),y
        dey
        lda     #>_cache
        sta     (c_sp),y
        dey
        lda     #<_cache
        sta     (c_sp),y
        lda     _read_size
        ldx     _read_size+1
        jsr     _read

        clc                       ; Update data_offset (+= what we just read)
        adc     _data_offset+0
        sta     _data_offset+0
        txa
        adc     _data_offset+1
        sta     _data_offset+1
        lda     #0
        adc     _data_offset+2
        sta     _data_offset+2
        lda     #0
        adc     _data_offset+3
        sta     _data_offset+3
        rts
.endproc

.proc skip_lines
        jsr     decsp6            ; Prepare to call lseek
        ldy     #$05
        lda     #$00              ; ifd is never going to be > 255
        sta     (c_sp),y
        dey
        lda     _ifd
        sta     (c_sp),y
        dey

        clc                       ; Update data_offset (+= skip_sequence[s])
        ldx     s
        lda     _skip_sequence,x
        adc     _data_offset+0
        sta     _data_offset+0
        lda     _skip_sequence+1,x
        adc     _data_offset+1
        sta     _data_offset+1
        lda     #0
        adc     _data_offset+2
        sta     _data_offset+2
        lda     #0
        adc     _data_offset+3
        sta     _data_offset+3

        sta     (c_sp),y          ; Push it to stack for seek
        dey
        lda     _data_offset+2
        sta     (c_sp),y
        dey

        lda     _data_offset+1
        sta     (c_sp),y
        dey
        lda     _data_offset+0
        sta     (c_sp),y

        inx                       ; Wrap skip_sequence (s++ % 8)
        inx
        cpx     #15
        bcc     :+
        ldx     #0
:       stx     s

        lda     #<SEEK_SET
        ldx     #>SEEK_SET
        jmp     _lseek
.endproc
