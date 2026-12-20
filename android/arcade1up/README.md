# Arcade1Up cabinet build

[Arcade1Up.md](Arcade1Up.md) explains the cabinet build as a whole: controls,
games and their settings, launching, settings and files. This page covers
the build's profile.

`./gradlew assembleRelease -Parcade1up` builds Keisho for the Arcade1Up Ridge
Racer cabinet (MediaTek MT8168, four Cortex-A53s, 32-bit Android 10,
Mali-G52): `armeabi-v7a`, `SM2_ARCADE1UP`, and profile-guided with
`keisho.profdata` here.

The profile is what keeps Daytona USA at full speed in a race on the cabinet
(about 74 fps unthrottled with it, 57 without, against 57.5 needed). It goes
stale as the code changes (clang then ignores the parts it no longer matches),
so record a new one after larger changes:

```sh
./gradlew assembleRelease -Parcade1up -Ppgo=generate
adb install -r app/build/outputs/apk/release/app-release.apk
F=/sdcard/Android/data/io.github.keisho_emu.keisho/files
adb shell "rm -f $F/*.profraw"
# A race (boot, attract, coin, start), then attract mode: each run writes
# keisho-<pid>.profraw when it ends.
adb shell am start -S -n io.github.keisho_emu.keisho/.KeishoActivity \
    --es game daytona --es arguments "'--rom-dir $F/roms --coin-at 600 --duration 150'"
adb shell am start -S -n io.github.keisho_emu.keisho/.KeishoActivity \
    --es game daytona --es arguments "'--rom-dir $F/roms --duration 90'"
adb pull $F/keisho-<race pid>.profraw race.profraw
adb pull $F/keisho-<attract pid>.profraw attract.profraw
$NDK/toolchains/llvm/prebuilt/*/bin/llvm-profdata merge \
    -weighted-input=2,race.profraw -weighted-input=1,attract.profraw -o keisho.profdata
```

## Game settings (free play, USA, difficulty)

`settings/<game>/<difficulty>/` holds the NVRAM each racing game's test menu
writes, set to free play and USA, with attract sound on, one folder per
difficulty the game offers. On the cabinet the same folders are in
`/sdcard/Android/data/io.github.keisho_emu.keisho/files/settings/`, and NORMAL
is installed in `files/saves/`. To change a game's difficulty, stop Keisho and
copy the two files of the difficulty you want over the ones in `files/saves/`:

    adb shell am force-stop io.github.keisho_emu.keisho
    adb shell 'cd /sdcard/Android/data/io.github.keisho_emu.keisho/files && cp settings/daytona/hard/* saves/'

Keisho writes the saves back when it quits, so copy them while it is stopped.
