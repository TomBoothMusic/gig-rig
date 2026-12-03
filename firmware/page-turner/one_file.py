# Joins the program and the three small start-up parts an ESP32 needs into ONE file,
# GigRig-Page-Turner.bin, that is loaded at address 0. So Tom has one file and one number to type.
# PlatformIO runs this after every build (platformio.ini, extra_scripts).
import os

Import("env")  # noqa: F821  (PlatformIO supplies it)


def join(source, target, env):
    build = env.subst("$BUILD_DIR")
    out = os.path.join(build, "GigRig-Page-Turner.bin")
    command = [env.subst("$PYTHONEXE"), "-m", "esptool", "--chip", env.BoardConfig().get("build.mcu", "esp32s3"),
               "merge-bin", "-o", out]

    for offset, image in env.get("FLASH_EXTRA_IMAGES", []):
        command += [str(offset), env.subst(str(image))]

    command += [env.subst("$ESP32_APP_OFFSET"), os.path.join(build, env.subst("${PROGNAME}.bin"))]

    if env.Execute(" ".join('"%s"' % part for part in command)) != 0:
        env.Exit(1)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", join)  # noqa: F821
