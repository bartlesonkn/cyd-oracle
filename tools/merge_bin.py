# PlatformIO post-build step: writes .pio/build/cyd/oracle-merged.bin, a single
# image you can flash with esptool at offset 0x0.
Import("env")
import os


def merge_bin(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    app = os.path.join(build_dir, env.subst("${PROGNAME}.bin"))
    out = os.path.join(build_dir, "oracle-merged.bin")
    images = [(off, path) for off, path in env.get("FLASH_EXTRA_IMAGES", [])]
    images.append((env.subst("$ESP32_APP_OFFSET") or "0x10000", app))
    esptool = os.path.join(env.PioPlatform().get_package_dir("tool-esptoolpy"), "esptool.py")
    args = []
    for off, path in images:
        args += [env.subst(off), env.subst(path)]
    cmd = '"%s" "%s" --chip esp32 merge_bin -o "%s" --flash_mode dio --flash_size 4MB %s' % (
        env.subst("$PYTHONEXE"), esptool, out, " ".join('"%s"' % a for a in args))
    print("Merging firmware ->", out)
    env.Execute(cmd)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_bin)
