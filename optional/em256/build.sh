#!/bin/sh
# Build LaunchMe for the 3DO with trapexit's 3do-devkit (Norcroft ARM C 4.91 / ARM SDT 2.51, Portfolio 2.5 libs).
#   DEVKIT=/path/to/3do-devkit ./build_3do.sh
# armcc/armlink must be on PATH (on Linux they need 32-bit x86 support; see README).
set -e
cd "$(dirname "$0")/../.."
python3 optional/em256/support/stage_sources.py
cd build/em256/source
DEVKIT=${DEVKIT:-$HOME/3do-devkit}
INC="-I$DEVKIT/include/3do"
LIB="$DEVKIT/lib/3do"
MENU_DATE=${MENU_DATE:-2026-11-18-CONDITIONAL}      # the version shown in About
CFLAGS="-DCROWN_EM256 -DEM256_HANDOFF_PROBE -DEM256_GAMEBOOT -DMENU_DATE=\"$MENU_DATE\" -O2 -zpno_check_stack -bigend -za1 -zi4 -fa -fpu none -arch 3 -apcs 3/32/nofp/swst/wide/softfp -DNDEBUG=1"
B=../menu; mkdir -p $B
OBJS=""
# third/: tinf (zlib license) and picojpeg (public domain), for PNG and JPG pictures; see src/third/README.third
for f in main odeio odecmd dirlist input gfx ui lists saver sound tools em256 gameprobe gameboot crc rampatch artdec jpgprog third/tinflate third/picojpeg; do
    o="$B/$(basename "$f").o"
    rm -f "./$o"
    armcc $INC $CFLAGS -c src/$f.c -o "$o" 2>&1 | tee "$o.log" | grep -v "apcs /wide" || true
    if grep -qE "[1-9][0-9]* (serious )?errors|Serious error" "$o.log" || [ ! -s "$o" ]; then
        echo "compile failed: src/$f.c"; exit 1
    fi
    OBJS="$OBJS $o"
done
armlink -o $B/LaunchMe -match 0x1 -nodebug -noscanlib -nozeropad -remove -aif -reloc -dupok -ro-base 0 \
    $LIB/cstartup.o $OBJS \
    $LIB/exampleslib.lib $LIB/lib3do.lib $LIB/audio.lib $LIB/graphics.lib $LIB/input.lib $LIB/filesystem.lib \
    $LIB/operamath.lib $LIB/clib.lib $LIB/swi.lib
python3 ../../../optional/em256/support/prepare_jp_signed_aif26.py "$B/LaunchMe"
modbin --debug --name=LaunchMe --flags=2 --stack=32768 --sign=3do "$B/LaunchMe" "$B/LaunchMe"
python3 ../../../optional/em256/support/verify_portfolio_signature23.py "$B/LaunchMe"
B=../host; mkdir -p "$B"
armcc $INC $CFLAGS -DGAMEBOOT_HOST -c src/gameboot.c -o "$B/gameboot_host.o" > "$B/compile.log" 2>&1
armlink -o "$B/GameHost" -match 0x1 -nodebug -noscanlib -nozeropad -remove -aif -reloc -dupok -ro-base 0 \
    "$LIB/cstartup.o" "$B/gameboot_host.o" \
    "$LIB/exampleslib.lib" "$LIB/lib3do.lib" "$LIB/graphics.lib" "$LIB/filesystem.lib" \
    "$LIB/operamath.lib" "$LIB/clib.lib" "$LIB/swi.lib"
python3 ../../../optional/em256/support/prepare_jp_signed_aif26.py "$B/GameHost"
modbin --debug --name=GameHost --flags=2 --stack=8192 --sign=3do "$B/GameHost" "$B/GameHost"
python3 ../../../optional/em256/support/verify_portfolio_signature23.py "$B/GameHost"
