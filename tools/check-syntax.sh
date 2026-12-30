#!/usr/bin/env bash
# Contrôle syntaxique des sources C des pilotes sous Linux (gcc), sans WDK.
# Utilise des stubs d'en-têtes (tools/gcc-stubs/) fidèles aux layouts MS réels
# — ce n'est PAS un WDK : ça valide la syntaxe/cohérence, pas la liaison.
set -u
cd "$(dirname "$0")/.."
STUBS=tools/gcc-stubs
FAIL=0
for f in drivers/gpu-mali/wddm/mali_pt.c drivers/gpu-mali/wddm/mali_hw.c \
         drivers/gpu-mali/wddm/mali_display.c drivers/gpu-mali/wddm/gpu_mali.c; do
  if gcc -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Wno-multichar \
        -I"$STUBS" -Idrivers/mesa-umd "$f" 2>&1 | grep -E "error|warning" ; then
    echo "ECHEC : $f" ; FAIL=1
  else
    echo "OK    : $f"
  fi
done
for f in drivers/display/kmdf/display.c drivers/monitor/backlight/backlight.c; do
  if gcc -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Wno-multichar \
        -I"$STUBS" "$f" 2>&1 | grep -E "error|warning" ; then
    echo "ECHEC : $f" ; FAIL=1
  else
    echo "OK    : $f"
  fi
done
exit $FAIL
