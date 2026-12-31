        .export         _write_raw, _build_scale_table

        .export         _scaling_factor
        .export         _effective_width
        .export         _crop_start_x, _crop_end_x
        .export         _crop_start_y, _crop_end_y
        .export         _histogram_low, _histogram_high
        .export         _special_x_orig_offset, _orig_x_offset
        .export         _raw_image, _cache

        .import         _write, _ofd, _reload_menu
        .import         _width, _bpp

        .import         _cputs, _cgetc, _reload_menu
        .import         decsp4, pusha0, pushax, popax, incsp2
        .import         tosudiva0, tosumula0

        .importzp       tmp1, c_sp

HGR_HEIGHT = 192

.proc _write_raw
        jsr     decsp4            ; Prepare to call write
        ldy     #$03
        lda     #$00              ; ofd is never going to be > 255
        sta     (c_sp),y
        dey
        lda     _ofd
        sta     (c_sp),y
        dey
        lda     #>_raw_image
        sta     (c_sp),y
        dey
        lda     #<_raw_image
        sta     (c_sp),y
        lda     #<(256*BAND_HEIGHT*192/480)
        ldx     #>(256*BAND_HEIGHT*192/480)
        jmp     _write
.endproc

.segment "LC"

.proc _build_scale_table
        jsr     pushax            ; Backup ofname

        lda     #<321
        sta     _effective_width
        lda     #>321
        sta     _effective_width+1

        ldx     _width+1
        cpx     #>640
        beq     scale_640
        cpx     #>800
        beq     scale_800
        cpx     #>1024
        beq     scale_1024
        cpx     #>1280
        beq     scale_1280
        cpx     #>1600
        beq     scale_1600
        cpx     #>2048
        beq     scale_2048
default:
        lda     #<unsup_width_str
        ldx     #>unsup_width_str
        jsr     _cputs
        jsr     _cgetc
        jsr     popax
        jsr     _reload_menu
        brk
scale_640:
        lda     #80
        jmp     finish_scale
scale_800:
        lda     #64
        jmp     finish_scale
scale_1024:
        lda     #50
        jmp     finish_scale
scale_1280:
        lda     #40
        jmp     finish_scale
scale_1600:
        lda     #32
        jmp     finish_scale
scale_2048:
        lda     #25
        jmp     finish_scale

finish_scale:
        sta     _scaling_factor

        ; Compute column scaling table
        ldy     #$00
        sty     prev_xoff_h
next_col:
        sty     col
        tya
        jsr     pusha0
        lda     #200
        jsr     tosumula0         ; * 200
        jsr     pushax
        lda     _scaling_factor   ; / scaling_factor
        jsr     tosudiva0
        jsr     pushax
        lda     _bpp
        jsr     tosumula0         ; * BPP

        cpx     prev_xoff_h       ; Insert special offset for page change
        beq     :+

        stx     prev_xoff_h       ; update prev xoff high
        tax                       ; Backup xoff low
        ldy     col
        lda     #$00
        sta     _orig_x_offset,y
        txa                       ; Get xoff low back
        sta     _special_x_orig_offset,y
        jmp     advance_col

:       ldy     col
        sta     _orig_x_offset,y

advance_col:
        iny                       ; col++
        bne     next_col

        jmp     incsp2            ; Drop ofname and return
.endproc

.segment "BSS"
.assert <* = 0, error
_histogram_low:         .res 256
_histogram_high:        .res 256
_orig_x_offset:         .res 256
_special_x_orig_offset: .res 256
.assert <* = 0, error
_cache:                 .res CACHE_SIZE
.assert <* = 0, error
_raw_image:             .res BAND_HEIGHT*RAW_WIDTH

col:                    .res 1
prev_xoff_h:            .res 1
_scaling_factor:        .res 1
_effective_width:       .res 2
_crop_start_x:          .res 2
_crop_end_x:            .res 2
_crop_start_y:          .res 2
_crop_end_y:            .res 2

.segment "DATA"
unsup_width_str:        .byte "Unsupported width.",$0D,$0A,$00
