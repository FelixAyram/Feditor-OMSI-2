#!/usr/bin/env bash
# Feditor for Android: everything from the source to an installable .apk, with the SDK's own tools (no Gradle).
#   android/build.sh [--abis "arm64-v8a armeabi-v7a"] [--no-sim]      ->  android/out/Feditor-android.apk
# Needs: ANDROID_HOME (platforms, build-tools), its NDK (r27), cmake, ninja, a JDK 17+; for the driving, cargo with the
# targets of rustup (aarch64-linux-android...) and the submodule third_party/openOMSI.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here"); out=$here/out
abis="arm64-v8a armeabi-v7a"; sim=1
while [ $# -gt 0 ]; do
  case $1 in
    --abis) abis=$2; shift 2;;
    --no-sim) sim=0; shift;;
    *) echo "unknown option $1"; exit 2;;
  esac
done
version=$(cat "$here/VERSION"); code=$(echo "$version" | awk -F. '{print $1*10000+$2*100+$3}')
min=21; target=34 # (Android 5)
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}; [ -d "$sdk" ] || { echo "ANDROID_HOME is not set"; exit 1; }
ndk=${ANDROID_NDK_HOME:-$(ls -d "$sdk"/ndk/27.* 2>/dev/null | sort -V | tail -1)}; [ -d "$ndk" ] || { echo "no NDK r27 in $sdk/ndk"; exit 1; }
tools=$(ls -d "$sdk"/build-tools/* | sort -V | tail -1); jar=$(ls "$sdk"/platforms/android-3[5-9]*/android.jar | sort -V | head -1)
tc=$ndk/toolchains/llvm/prebuilt/linux-x86_64
rm -rf "$out/apk" "$out/java"; mkdir -p "$out/apk" "$out/java/gen" "$out/java/classes" "$out/java/dex"

# ---- the vehicle library: a copy of the sources with Feditor's patch, so that the submodule stays as it is ----
if [ $sim = 1 ]; then
  [ -f "$root/third_party/openOMSI/Cargo.toml" ] || { echo "third_party/openOMSI is missing: git submodule update --init"; exit 1; }
  s=$out/sim; stamp=$(cat "$root"/patches/openOMSI-feditor.patch "$root"/patches/openOMSI-1.50-nube.patch <(git -C "$root/third_party/openOMSI" rev-parse HEAD) | sha1sum)
  if [ "$(cat "$s/stamp" 2>/dev/null)" != "$stamp" ]; then
    rm -rf "$s/third_party"; mkdir -p "$s/third_party"
    cp -r "$root/third_party/openOMSI" "$s/third_party/"; rm -rf "$s/third_party/openOMSI/.git"
    (cd "$s/third_party/openOMSI" && patch -s -p1 < "$root/patches/openOMSI-feditor.patch")
    (cd "$s/third_party/openOMSI" && patch -s -p1 < "$root/patches/openOMSI-1.50-nube.patch") # (the same two as build.bat, in its order)
    echo "$stamp" > "$s/stamp"
  fi
  mkdir -p "$s/ffi" "$s/android"
  for d in ffi/omsi_vehicle_ffi android/sim; do # (what cargo built stays)
    mkdir -p "$s/$d"; find "$s/$d" -mindepth 1 -maxdepth 1 ! -name target -exec rm -rf {} +
    tar -C "$root/$d" --exclude ./target -cf - . | tar -C "$s/$d" -xf -
  done
  [ ! -d "$root/include" ] || ln -sfn "$root/include" "$s/include"
  ln -sfn "$root/assets" "$s/assets"
fi

if [ "$abis" = host ]; then # the vehicle library for the checks on this PC
  cargo build --release --manifest-path "$out/sim/android/sim/Cargo.toml"
  ls "$out/sim/android/sim/target/release/"lib*.a; exit
fi

for abi in $abis; do
  case $abi in
    arm64-v8a) triple=aarch64-linux-android;;
    x86_64) triple=x86_64-linux-android;;
    armeabi-v7a) triple=armv7-linux-androideabi;;
    *) echo "unknown ABI $abi"; exit 2;;
  esac
  clang=${triple/armv7-/armv7a-}$min
  a=""
  if [ $sim = 1 ]; then
    up=$(echo "$triple" | tr 'a-z-' 'A-Z_'); low=${triple//-/_}
    env "CARGO_TARGET_${up}_LINKER=$tc/bin/$clang-clang" "CC_$low=$tc/bin/$clang-clang" "CXX_$low=$tc/bin/$clang-clang++" "AR_$low=$tc/bin/llvm-ar" \
      cargo build --release --manifest-path "$out/sim/android/sim/Cargo.toml" --target "$triple"
    a=$(ls "$out/sim/android/sim/target/$triple/release/"lib*.a | head -1)
  fi
  cmake -S "$here/native" -B "$out/native-$abi" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-$min -DANDROID_STL=c++_static -DFEDITOR_SIM="$a" > "$out/cmake-$abi.log"
  ninja -C "$out/native-$abi" feditor
  mkdir -p "$out/apk/lib/$abi" "$out/symbols/$abi"
  cp "$out/native-$abi/libfeditor.so" "$out/symbols/$abi/"
  "$tc/bin/llvm-strip" --strip-unneeded -o "$out/apk/lib/$abi/libfeditor.so" "$out/native-$abi/libfeditor.so"
done

# ---- screens ----
mkdir -p "$out/assets"; cp "$root/LICENSE" "$root/NOTICE.md" "$out/assets/"
[ "$out/assets/gen.zip" -nt "$here/assets.py" ] || python3 "$here/assets.py" "$out/assets/gen.zip"
"$tools/aapt2" compile --dir "$here/app/res" -o "$out/java/res.zip"
"$tools/aapt2" link -o "$out/java/base.apk" -0 zip -I "$jar" --manifest "$here/app/AndroidManifest.xml" --java "$out/java/gen" -A "$out/assets" --min-sdk-version $min \
  --target-sdk-version $target --version-code "$code" --version-name "$version" "$out/java/res.zip"
find "$here/app/java" "$out/java/gen" -name '*.java' > "$out/java/sources"
javac -nowarn -encoding UTF-8 --release 11 -classpath "$jar" -d "$out/java/classes" @"$out/java/sources" 2>&1 | { grep -v '^Picked up\|^Note:' || true; }
[ -f "$out/java/classes/io/github/felixayram/feditor/MainActivity.class" ] || exit 1
find "$out/java/classes" -name '*.class' > "$out/java/classlist"
"$tools/d8" --release --min-api $min --lib "$jar" --output "$out/java/dex" @"$out/java/classlist"

# ---- one file, signed with a test key made here the first time (never part of the repository) ----
cp "$out/java/base.apk" "$out/apk/app.zip"
(cd "$out/apk" && cp ../java/dex/classes.dex . && zip -q app.zip classes.dex && zip -q -0 -r app.zip lib)
"$tools/zipalign" -f -P 16 4 "$out/apk/app.zip" "$out/apk/aligned.apk"
# (a release: FEDITOR_KEYSTORE and FEDITOR_KEYPASS are those of the author's own key, which is never here either)
key=${FEDITOR_KEYSTORE:-$out/test.keystore}; export FEDITOR_KEYPASS=${FEDITOR_KEYPASS:-android}
[ -z "${FEDITOR_KEYSTORE:-}" ] || [ -f "$key" ] || { echo "no key at $key"; exit 1; }
[ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias feditor -dname "CN=Feditor test build" -keyalg RSA -keysize 2048 -validity 10000 2>/dev/null
"$tools/apksigner" sign --ks "$key" --ks-pass env:FEDITOR_KEYPASS --key-pass env:FEDITOR_KEYPASS --out "$out/Feditor-android.apk" "$out/apk/aligned.apk"
rm -f "$out/Feditor-android.apk.idsig"
"$tools/apksigner" verify "$out/Feditor-android.apk"
ls -l "$out/Feditor-android.apk"
