cd /w/esp-brookesia/examples/system/ab_super
. $IDF_PATH/export.sh >/dev/null
export CCACHE_DIR=/w/ccache CCACHE_MAXSIZE=3G
idf.py -B /w/build-qemu -D IDF_TARGET=esp32s3 -D SDKCONFIG=/w/sdkconfig.qemu \
  -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.esp32s3;sdkconfig.defaults.ab;sdkconfig.defaults.trim;sdkconfig.defaults.qemu" build > /w/buildq-full.log 2>&1
RC=$?
if [ $RC -ne 0 ]; then echo "first pass failed, continuing with ninja -k 0"; ninja -C /w/build-qemu -k 0 > /w/buildq-k.log 2>&1; RC=$?; fi
grep -E 'error:|FAILED' /w/buildq-full.log /w/buildq-k.log 2>/dev/null | head -40
echo BUILD_EXIT=$RC
