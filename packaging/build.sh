#!/usr/bin/env bash
# Br Waypoint — compila source/ e monta dist/ (specs.md, seção 11.1).
#
# Uso: packaging/build.sh [--clean] [--release] [--update-pot]
#
#   --clean       apaga build/ e dist/ antes de compilar
#   --release     gera também br-waypoint-<versão>-<arquitetura>.tar.gz com o dist/
#   --update-pot  extrai os textos do código para source/po/br-waypoint.pot e
#                 mescla o modelo em cada .po (sem criar entradas fuzzy)
#
# Se algum teste falhar, o script para sem gerar o dist/.

set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$ROOT/source"
BUILD="$ROOT/build"
DIST="$ROOT/dist"

CLEAN=0
RELEASE=0
UPDATE_POT=0

usage() {
    sed -n '2,12s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"
}

for arg in "$@"; do
    case "$arg" in
        --clean) CLEAN=1 ;;
        --release) RELEASE=1 ;;
        --update-pot) UPDATE_POT=1 ;;
        -h | --help) usage; exit 0 ;;
        *) printf 'build.sh: opção desconhecida: %s\n\n' "$arg" >&2; usage >&2; exit 2 ;;
    esac
done

say() { printf '\n==> %s\n' "$*"; }
die() { printf '\nbuild.sh: %s\n' "$*" >&2; exit 1; }

require() {
    local tool
    for tool in "$@"; do
        command -v "$tool" >/dev/null 2>&1 \
            || die "ferramenta ausente: $tool (veja as dependências de compilação no README.md)"
    done
}

VERSION="$(sed -n 's/^project(br-waypoint VERSION \([0-9][0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")"
[[ -n "$VERSION" ]] || die "versão não encontrada em source/CMakeLists.txt"

# specs.md, seção 6.5: nenhuma cor fixa no código. Toda cor vem da paleta
# (QPalette) ou das cores semânticas do KDE (KColorScheme).
check_no_fixed_colors() {
    local pattern hits
    pattern='Qt::(white|black|red|darkRed|green|darkGreen|blue|darkBlue|cyan|darkCyan|magenta|darkMagenta|yellow|darkYellow|gray|darkGray|lightGray)\b'
    pattern+='|QColorConstants::|QColor::from(Rgb|Rgba|Rgba64|Hsv|Hsl|Cmyk|String)\b'
    pattern+='|QColor\s*(\w+\s*)?[({]\s*([0-9"#]|QStringLiteral|u")|#[0-9a-fA-F]{6}\b|#[0-9a-fA-F]{3}\b|rgba?\('
    if hits="$(grep -rnE --include='*.cpp' --include='*.h' --include='*.rc' --include='*.ui' -- "$pattern" "$SRC/app" "$SRC/core")"; then
        printf '%s\n' "$hits" >&2
        die "cor fixa no código (specs.md, seção 6.5): use QPalette ou KColorScheme"
    fi
}

update_pot() {
    require xgettext msgmerge
    say "Atualizando source/po/br-waypoint.pot"
    local files=()
    mapfile -d '' files < <(cd "$SRC" && find app core -type f \( -name '*.cpp' -o -name '*.h' \) -print0 | sort -z)

    # Textos dos menus no .rc (<text context="...">), como o extractrc do KDE:
    # viram chamadas i18nc() num arquivo temporário que o xgettext lê.
    mkdir -p -- "$BUILD"
    local rc_strings="$BUILD/rc-strings.cpp"
    sed -n 's|.*<text context="\([^"]*\)">\([^<]*\)</text>.*|i18nc("\1", "\2");|p' "$SRC"/app/*.rc \
        | sed 's/&amp;/\&/g; s/&lt;/</g; s/&gt;/>/g; s/&quot;/\\"/g' >"$rc_strings"
    files+=("../build/rc-strings.cpp")
    (
        cd "$SRC"
        xgettext --from-code=UTF-8 --language=C++ --kde --add-comments=i18n: \
            -k \
            -ki18n:1 -ki18nc:1c,2 -ki18np:1,2 -ki18ncp:1c,2,3 \
            -kki18n:1 -kki18nc:1c,2 -kki18np:1,2 -kki18ncp:1c,2,3 \
            -kxi18n:1 -kxi18nc:1c,2 -kxi18np:1,2 -kxi18ncp:1c,2,3 \
            -kkxi18n:1 -kkxi18nc:1c,2 -kkxi18np:1,2 -kkxi18ncp:1c,2,3 \
            -kI18N_NOOP:1 -kI18NC_NOOP:1c,2 \
            --package-name=br-waypoint --package-version="$VERSION" \
            --sort-by-file --output="po/br-waypoint.pot" -- "${files[@]}"
    )
    local po
    for po in "$SRC"/po/*/br-waypoint.po; do
        [[ -e "$po" ]] || continue
        # Sem correspondência aproximada: o msgfmt ignora entradas fuzzy (specs.md, seção 10.5).
        msgmerge --quiet --update --backup=none --no-fuzzy-matching -- "$po" "$SRC/po/br-waypoint.pot"
        printf '%s: ' "${po#"$ROOT"/}"
        msgfmt --statistics --output-file=/dev/null -- "$po"
    done
}

compile_translations() {
    local po code
    for po in "$SRC"/po/*/br-waypoint.po; do
        [[ -e "$po" ]] || continue
        code="$(basename -- "$(dirname -- "$po")")"
        if grep -qE '^#,.*\bfuzzy\b' -- "$po"; then
            die "$po tem entradas fuzzy, que o msgfmt ignora (specs.md, seção 10.5)"
        fi
        mkdir -p -- "$DIST/locales/$code/LC_MESSAGES"
        msgfmt --check-format --output-file="$DIST/locales/$code/LC_MESSAGES/br-waypoint.mo" -- "$po"
    done
}

source_commit() {
    if git -C "$ROOT" rev-parse --verify --quiet HEAD >/dev/null 2>&1; then
        local commit
        commit="$(git -C "$ROOT" rev-parse --short=12 HEAD)"
        if [[ -n "$(git -C "$ROOT" status --porcelain -- source packaging)" ]]; then
            commit+="-modificado"
        fi
        printf '%s\n' "$commit"
    else
        printf 'desconhecido\n'
    fi
}

require cmake ninja ctest msgfmt

if (( CLEAN )); then
    say "Apagando build/ e dist/"
    rm -rf -- "$BUILD" "$DIST"
fi

if (( UPDATE_POT )); then
    update_pot
fi

say "Conferindo a regra de nenhuma cor fixa"
check_no_fixed_colors

say "Configurando (CMake, Ninja, Release)"
cmake -S "$SRC" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/opt/br-waypoint \
    -DBUILD_TESTING=ON

say "Compilando"
cmake --build "$BUILD"

say "Rodando os testes"
if ! QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD" --output-on-failure; then
    die "testes falharam; o dist/ não foi gerado"
fi

say "Montando dist/"
rm -rf -- "$DIST"
cmake --install "$BUILD" --prefix "$DIST" >/dev/null
compile_translations
install -m 0755 -- "$ROOT/packaging/deploy.sh" "$DIST/deploy.sh"
{
    printf 'version=%s\n' "$VERSION"
    printf 'date=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    printf 'commit=%s\n' "$(source_commit)"
} >"$DIST/VERSION"

if (( RELEASE )); then
    arch="$(dpkg --print-architecture 2>/dev/null || uname -m)"
    name="br-waypoint-$VERSION-$arch"
    say "Gerando $name.tar.gz"
    tar -C "$ROOT" --owner=0 --group=0 --numeric-owner \
        --transform "s|^dist|$name|" -czf "$ROOT/$name.tar.gz" dist
fi

say "Pronto"
( cd "$DIST" && find . -type f -o -type l | sort | sed 's|^\./|  dist/|' )
