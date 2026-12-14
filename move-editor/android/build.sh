#!/usr/bin/env bash
# Builds the Android app (an .apk) of the move editor: the Rust editor for arm64, 32-bit arm and x86_64 phones and
# emulators, MainActivity's Java, the manifest and icon, then aligned and signed (a key of its own, made on the first
# build: android/build/editor.keystore -- keep it to sign later builds the same, so they install over this one).
#   ANDROID_NDK (default /root/android/android-ndk-r27c), ANDROID_SDK (default /root/android/sdk)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/.."
NDK="${ANDROID_NDK:-/root/android/android-ndk-r27c}"
SDK="${ANDROID_SDK:-/root/android/sdk}"
BT="$SDK/build-tools/35.0.0"   # (34's d8 fails on classes from a JDK 21 javac)
JAR="$SDK/platforms/android-34/android.jar"
API=26
OUT="$HERE/build"
TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
mkdir -p "$OUT"

# the editor, one library per kind of processor
declare -A ABI=( [aarch64-linux-android]=arm64-v8a [armv7-linux-androideabi]=armeabi-v7a [x86_64-linux-android]=x86_64 )
declare -A CLANG=( [aarch64-linux-android]=aarch64-linux-android$API-clang [armv7-linux-androideabi]=armv7a-linux-androideabi$API-clang [x86_64-linux-android]=x86_64-linux-android$API-clang )
rm -rf "$OUT/apk" && mkdir -p "$OUT/apk/lib"
for t in "${!ABI[@]}"; do
    up=$(echo "$t" | tr 'a-z-' 'A-Z_')
    env "CARGO_TARGET_${up}_LINKER=$TC/${CLANG[$t]}" "CC_${t//-/_}=$TC/${CLANG[$t]}" "AR_${t//-/_}=$TC/llvm-ar" \
        cargo build --release --lib -p move-editor --target "$t" --manifest-path "$ROOT/Cargo.toml"
    mkdir -p "$OUT/apk/lib/${ABI[$t]}"
    cp "$ROOT/target/$t/release/libmove_editor.so" "$OUT/apk/lib/${ABI[$t]}/"
done

# the Java activity
rm -rf "$OUT/classes" "$OUT/dex" && mkdir -p "$OUT/classes" "$OUT/dex"
javac -source 8 -target 8 -nowarn -classpath "$JAR" -d "$OUT/classes" $(find "$HERE/java" -name '*.java') 2>&1 | grep -v "bootstrap class path\|^warning\|^1 warning" || true
(cd "$OUT/classes" && jar cf "$OUT/classes.jar" .)
"$BT/d8" --lib "$JAR" --min-api $API --output "$OUT/dex" "$OUT/classes.jar"
cp "$OUT/dex/classes.dex" "$OUT/apk/"

# the manifest and resources, then everything together
rm -rf "$OUT/res" && mkdir -p "$OUT/res"
"$BT/aapt2" compile --dir "$HERE/res" -o "$OUT/res/res.zip"
"$BT/aapt2" link -o "$OUT/base.apk" --manifest "$HERE/AndroidManifest.xml" -I "$JAR" \
    --min-sdk-version $API --target-sdk-version 34 "$OUT/res/res.zip"
cp "$OUT/base.apk" "$OUT/unsigned.apk"
(cd "$OUT/apk" && zip -qr "$OUT/unsigned.apk" classes.dex lib)
"$BT/zipalign" -p -f 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"

# signed
KS="$OUT/editor.keystore"
if [ ! -f "$KS" ]; then
    keytool -genkeypair -keystore "$KS" -storepass unmeditor -keypass unmeditor -alias editor -keyalg RSA -keysize 2048 \
        -validity 10000 -dname "CN=UNM Move Editor" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:unmeditor --key-pass pass:unmeditor --out "$OUT/unm-move-editor.apk" "$OUT/aligned.apk"
"$BT/apksigner" verify "$OUT/unm-move-editor.apk"
ls -la "$OUT/unm-move-editor.apk"
