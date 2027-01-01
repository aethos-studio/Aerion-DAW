#!/bin/bash
# Installs the packages in a folder on a clean Ubuntu or Fedora, looks for missing
# libraries and checks that Aerion starts and stays open. Run as root in a container.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
cd "$1"
if command -v apt-get > /dev/null; then
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -q > /dev/null
  apt-get install -y -q ./*.deb > /dev/null
  apt-get install -y -q xvfb xauth fonts-dejavu-core > /dev/null
else
  dnf install -y -q ./*.rpm xorg-x11-server-Xvfb xorg-x11-xauth dejavu-sans-fonts > /dev/null
fi

# What an update from inside Aerion runs, here without the password window.
update=/opt/aerion-daw/install-update
package="$(ls "$PWD"/AerionDAW-*."$(command -v apt-get > /dev/null && echo deb || echo rpm)")"
suite="$(ls "$PWD"/AetherisSuite-*."${package##*.}")"
sum() { sha256sum < "$1" | cut -d ' ' -f 1; }
test -f /usr/share/polkit-1/actions/studio.aethos.aerion-daw.policy && test -x /usr/bin/pkexec
if "$update" "$(sum "$suite")" "$package" 2> /dev/null; then echo "The updater took a package with the wrong checksum"; exit 1; fi
"$update" "$(sum "$package")" "$package" "$(sum "$suite")" "$suite" > /dev/null

missing=0
while IFS= read -r -d '' f; do
  if ldd "$f" 2>/dev/null | grep 'not found'; then echo "  needed by $f"; missing=1; fi
done < <(find /opt/aerion-daw /usr/lib/vst3 -type f \( -perm -u+x -o -name '*.so' \) -print0)
[ $missing = 0 ] || { echo "Libraries are missing"; exit 1; }

test -f /opt/aerion-daw/Sounds/sounds.json
have="$(find '/usr/lib/vst3/Aetheris Suite' -maxdepth 1 -name '*.vst3' | wc -l)"
want="$(grep -c '^aetheris_plugin(' "$here/../AerionDawCpp/CMake/AetherisPlugins.cmake")"
[ "$have" = "$want" ] || { echo "The package holds $have Aetheris Suite plugins instead of $want"; exit 1; }

code=0
timeout 25 xvfb-run -a -s "-screen 0 1600x1000x24" aerion-daw || code=$?
# 124: still running when the time was up.
if [ $code != 124 ]; then echo "Aerion closed by itself (exit code $code)"; exit 1; fi
echo "Installed, complete and starts."
