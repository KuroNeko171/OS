#!/bin/sh

# Коды завершения:
#   0   успех
#   1   неверное использование
#   2   исходный файл не найден или не читается
#   3   в файле нет комментария "Output:"
#   4   недопустимое имя результата
#   5   неподдерживаемый тип файла
#   6   не удалось создать временный каталог
#   7   не найден нужный компилятор
#   8   ошибка компиляции / сборки
#   9   не удалось сохранить результат
#   129 HUP, 130 INT, 131 QUIT, 143 TERM (получен сигнал)

KEYWORD='Output:'

E_USAGE=1
E_NOSRC=2
E_NOOUT=3
E_BADNAME=4
E_BADTYPE=5
E_NOTMP=6
E_NOTOOL=7
E_BUILD=8
E_STORE=9

tmp=
child=
partial=

die() {
    code=$1
    shift
    echo "build.sh: $*" >&2
    exit "$code"
}


cleanup() {

    trap '' HUP INT QUIT TERM
    if [ -n "$child" ]; then
        kill "$child" 2>/dev/null
        wait "$child" 2>/dev/null
    fi
    if [ -n "$partial" ]; then
        rm -f -- "$partial"
    fi
    if [ -n "$tmp" ] && [ -d "$tmp" ]; then
        rm -rf -- "$tmp"
    fi
}

trap cleanup EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 131' QUIT
trap 'exit 143' TERM


[ $# -eq 1 ] || die $E_USAGE "использование: $0 ИСХОДНЫЙ_ФАЙЛ"

src=$1
[ -f "$src" ] && [ -r "$src" ] || die $E_NOSRC "файл '$src' не найден или недоступен для чтения"

srcdir=$(cd -- "$(dirname -- "$src")" 2>/dev/null && pwd) || die $E_NOSRC "не удалось определить каталог файла '$src'"
srcname=$(basename -- "$src")
abssrc=$srcdir/$srcname


case $srcname in
    *.c)                     kind=c ;;
    *.cpp|*.cc|*.cxx|*.C)    kind=cxx ;;
    *.tex)                   kind=tex ;;
    *) die $E_BADTYPE "неподдерживаемый тип файла '$srcname' (ожидается .c, .cpp, .cc, .cxx или .tex)" ;;
esac


name=$(sed -n "s/^.*${KEYWORD}[[:space:]]*\\([^[:space:]*]*\\).*\$/\\1/p" "$abssrc" | sed -n '1p')

[ -n "$name" ] || die $E_NOOUT "в '$src' не найден комментарий '${KEYWORD} имя_файла'"


case $name in
    -*|.*|*/*) die $E_BADNAME "недопустимое имя результата '$name'" ;;
esac
case $name in
    *[!A-Za-z0-9._+-]*) die $E_BADNAME "имя результата '$name' содержит недопустимые символы" ;;
esac


case $kind in
    c)   tool=${CC:-cc} ;;
    cxx) tool=${CXX:-c++} ;;
    tex) tool=pdflatex ;;
esac
command -v "$tool" >/dev/null 2>&1 || die $E_NOTOOL "не найден '$tool'"


tmp=$(mktemp -d "${TMPDIR:-/tmp}/build.XXXXXX") || die $E_NOTMP "не удалось создать временный каталог"
[ -d "$tmp" ] || die $E_NOTMP "не удалось создать временный каталог"

log=$tmp/build.log


build() {
    case $kind in
        c|cxx)
            exec "$tool" -Wall -I"$srcdir" -o "$tmp/result" "$abssrc"
            ;;
        tex)
            cp -- "$abssrc" "$tmp/doc.tex" || exit 1
            cd "$tmp" || exit 1
            TEXINPUTS="$srcdir:"
            export TEXINPUTS
            
            "$tool" -interaction=nonstopmode -halt-on-error doc.tex </dev/null || exit 1
            exec "$tool" -interaction=nonstopmode -halt-on-error doc.tex </dev/null
            ;;
    esac
}

build >"$log" 2>&1 </dev/null &
child=$!
wait "$child"
rc=$?
child=

if [ "$rc" -ne 0 ]; then
    cat -- "$log" >&2
    die $E_BUILD "сборка '$src' завершилась с ошибкой (код $rc)"
fi

case $kind in
    tex) built=$tmp/doc.pdf ;;
    *)   built=$tmp/result ;;
esac

[ -f "$built" ] || die $E_BUILD "сборка прошла, но результат не создан"


dest=$srcdir/$name
partial=$dest.tmp.$$
cp -- "$built" "$partial" || die $E_STORE "не удалось записать '$partial'"
mv -f -- "$partial" "$dest" || die $E_STORE "не удалось создать '$dest'"
partial=

echo "build.sh: готово: $dest"
exit 0