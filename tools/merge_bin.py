# PlatformIO post-build step: writes .pio/build/<env>/oracle-merged.bin
# (bootloader + partitions + boot_app0 + app), a single image to flash at
# offset 0x0 with esptool or a browser flasher. Works for ESP32 and ESP32-S3.
Import("env")
import os


def merge_bin(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    app = os.path.join(build_dir, env.subst("${PROGNAME}.bin"))
    out = os.path.join(build_dir, "oracle-merged.bin")
    images = [(off, path) for off, path in env.get("FLASH_EXTRA_IMAGES", [])]
    images.append((env.subst("$ESP32_APP_OFFSET") or "0x10000", app))
    esptool = os.path.join(env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py")
    board = env.BoardConfig()
    chip = board.get("build.mcu", "esp32")
    mode = board.get("build.flash_mode", "dio")
    if chip == "esp32":
        mode = "dio"   # what the CYD images have always used
    size = board.get("upload.flash_size", "4MB")
    args = []
    for off, path in images:
        args += [env.subst(off), env.subst(path)]
    cmd = '"%s" "%s" --chip %s merge_bin -o "%s" --flash_mode %s --flash_size %s %s' % (
        env.subst("$PYTHONEXE"), esptool, chip, out, mode, size, " ".join('"%s"' % a for a in args))
    print("Merging firmware ->", out)
    if env.Execute(cmd):
        print("merge_bin FAILED: flash the separate .bin files instead")
        return
    print("Wrote %s (%d bytes): flash it at 0x0" % (out, os.path.getsize(out)))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_bin)
