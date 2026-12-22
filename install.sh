#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
if (( EUID == 0 )); then echo 'Запусти bash install.sh от обычного пользователя.' >&2; exit 1; fi
missing=()
check() {
  missing=()
  for tool in git g++ pkg-config systemctl journalctl pkexec install; do
    command -v "$tool" >/dev/null || missing+=("$tool")
  done
  pkg-config --exists 'Qt6Widgets >= 6.4' Qt6Network 2>/dev/null || missing+=(Qt6)
  if [[ -n ${WAYLAND_DISPLAY:-} ]] && command -v pkg-config >/dev/null; then
    plugins=$(pkg-config --variable=libdir Qt6Core 2>/dev/null || :)
    [[ -n $plugins && -f "$plugins/qt6/plugins/platforms/libqwayland.so" ]] || missing+=(Wayland)
  fi
}
check
if (( ${#missing[@]} )); then
  echo "Не найдены компоненты: ${missing[*]}"
  if command -v pacman >/dev/null; then
    cmd=(pacman -S --needed git gcc pkgconf qt6-base polkit systemd coreutils)
  elif command -v apt-get >/dev/null; then
    cmd=(apt-get install git g++ pkg-config qt6-base-dev qt6-wayland pkexec systemd coreutils)
  elif command -v dnf >/dev/null; then
    cmd=(dnf install git gcc-c++ pkgconf-pkg-config qt6-qtbase-devel qt6-qtwayland polkit systemd coreutils)
  else
    echo 'Установи недостающие зависимости вручную и повтори запуск.' >&2; exit 1
  fi
  echo "Предлагаемая команда: sudo ${cmd[*]}"
  read -r -p 'Установить зависимости? [y/N] ' answer || exit 1
  [[ $answer =~ ^([yY]|да|Да)$ ]] || exit 1
  sudo "${cmd[@]}"
  check
  if (( ${#missing[@]} )); then echo "Проверь версии и наличие: ${missing[*]}" >&2; exit 1; fi
fi
[[ -d /run/systemd/system ]] || echo 'Для управления службой требуется запущенный systemd.'
command -v kitty >/dev/null || echo 'Kitty понадобится только для установки отсутствующей службы через меню.'
appdir="$HOME/.local/share/zapret-control"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
rcc="$(pkg-config --variable=libexecdir Qt6Core)/rcc"
if [[ ! -x $rcc ]]; then rcc=$(command -v rcc6 || command -v rcc-qt6 || command -v rcc || true); fi
if [[ ! -x $rcc ]]; then echo "Нужен компилятор ресурсов Qt 6 (rcc)." >&2; exit 1; fi
"$rcc" -name fonts fonts.qrc -o "$tmp/fonts.cpp"
g++ -std=c++20 -O2 -fPIC zapret.cpp "$tmp/fonts.cpp" -o "$tmp/zapret-control" $(pkg-config --cflags --libs Qt6Widgets Qt6Network)
install -D --backup=numbered -m755 "$tmp/zapret-control" "${DESTDIR:-}$appdir/zapret-control"
install -D --backup=numbered -m644 zapret.png "${DESTDIR:-}$appdir/zapret.png"
install -Dm644 -t "${DESTDIR:-}$appdir/licenses" fonts/*-OFL.txt
while IFS= read -r line; do
  case $line in
    Exec=*) printf 'Exec="%s/zapret-control"\n' "$appdir" ;;
    Icon=*) printf 'Icon=%s/zapret.png\n' "$appdir" ;;
    *) printf '%s\n' "$line" ;;
  esac
done < zapret-control.desktop.in > "$tmp/zapret-control.desktop"
install -D --backup=numbered -m644 "$tmp/zapret-control.desktop" "${DESTDIR:-}$HOME/.local/share/applications/zapret-control.desktop"
echo "Готово. Открой Zapret в меню приложений."
