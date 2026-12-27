# Arcade1Up cabinet build

[Arcade1Up.md](Arcade1Up.md) explains the cabinet build as a whole: controls,
games and their settings, launching, settings and files. This page covers
the build's profile.

`./gradlew assembleRelease -Parcade1up` builds Keisho for the Arcade1Up Ridge
Racer cabinet (MediaTek MT8168, four Cortex-A53s, 32-bit Android 10,
Mali-G52): `armeabi-v7a`, `SM2_ARCADE1UP`, and profile-guided with
`keisho.profdata` here.

The profile is what keeps the games at full speed on the cabinet (Daytona USA
about 74 fps unthrottled in a race with it, 57 without, against 57.5 needed).
It is recorded on seven of the games, so each game's code is optimised as hot. It
goes stale as the code changes (clang then ignores the functions it no longer
matches, and those run slower than with no profile), so record a new one after
any change to code that runs every frame:

```sh
./gradlew assembleRelease -Parcade1up -Ppgo=generate
adb install -r app/build/outputs/apk/release/app-release.apk
F=/sdcard/Android/data/io.github.keisho_emu.keisho/files
# One run per game; each writes keisho-<pid>.profraw to $F when it ends.
# --coin-at starts a race where the game allows it.
run() {
    adb shell "rm -f $F/*.profraw"
    adb shell am start -S -n io.github.keisho_emu.keisho/.KeishoActivity --es game $1 \
        --es arguments "'--rom-dir $F/roms --model1-rom-dir $F/roms $3 --duration $2'"
    sleep $(($2 + 25))
    adb pull $(adb shell "ls $F/*.profraw" | tr -d '\r') $4.profraw
}
run daytona 150 "--coin-at 600" daytona_race
run daytona 90 "" daytona_attract
run srallyc 120 "--coin-at 600" srallyc
run indy500 120 "--coin-at 600" indy500
run stcc 120 "--coin-at 600" stcc
run vr 120 "--coin-at 600" vr
$NDK/toolchains/llvm/prebuilt/*/bin/llvm-profdata merge \
    -weighted-input=2,daytona_race.profraw -weighted-input=1,daytona_attract.profraw \
    -weighted-input=2,srallyc.profraw -weighted-input=2,indy500.profraw \
    -weighted-input=2,stcc.profraw -weighted-input=2,vr.profraw -o keisho.profdata
```

A change that touches only some functions needs only the games that run them:
merge the new recordings into the old profile, which keeps its data for
everything unchanged. Super GT 24h and Over Rev were added that way (100 s of
each one's demo, with Daytona USA and STCC for the changed 3D code):

```sh
llvm-profdata merge -weighted-input=1,keisho.profdata \
    -weighted-input=2,overrev.profraw -weighted-input=2,sgt24h.profraw \
    -weighted-input=2,daytona.profraw -weighted-input=2,stcc.profraw -o new.profdata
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
