MULT=200
case "$1" in
  640) SCALE=80;;
  800) SCALE=64;;
  1024) SCALE=50;;
  1280) SCALE=40;;
  1600) SCALE=32;;
  2048) SCALE=25;;
esac
LAST_START=0
for i in $(seq 0 191); do
  SH=$((($i * $MULT)/$SCALE))
  PIXELS_START=$(($SH*$1))
  PIXELS_END=$(($PIXELS_START-1+$1))
  SCALED_START=$((256*$i))
  SCALED_END=$(($SCALED_START+255))
  SKIP=$(($PIXELS_START-$LAST_START-$1))
  LAST_START=$PIXELS_START
  echo "line $i (pixels $SCALED_START - $SCALED_END)=> orig line $SH, pixels $PIXELS_START - $PIXELS_END (skip $SKIP)"
done

OFF=0
SW=0
for i in $(seq 0 255); do
  LAST_START=$SW
  SW=$((($i * $MULT)/$SCALE))
  OFF=$(($SW-$LAST_START))
  echo "pixel $i: from $SW (offset $OFF)"
done
# in pixels:
# 640:  read 640, skip 640, read 640, skip 1280, repeat
# 1024: read 1024, skip 3072, repeat
# 1280: read 1280, skip 5120, repeat
# 1600: read 1600, skip 8000, read 1600, skip 8000, read 1600, skip 8000, read 1600, skip 9600, repeat
# 2048: read 2048, skip 14336, repeat

#in bytes: multiply by BPP
