#!/usr/bin/env bash
# Br Waypoint — instalador (specs.md, seção 11.2).
#
# Roda de dentro do dist/, ou de uma cópia dele em qualquer lugar:
#   sudo ./deploy.sh               instala ou atualiza, em duas etapas:
#                                  1. dependências (apt), 2. o programa
#   sudo ./deploy.sh --uninstall   remove tudo o que foi instalado
#
# Depois de instalado, desinstala também sem o dist/:
#   sudo /opt/br-waypoint/deploy.sh --uninstall
#
# Só para testes: com DESTDIR=<pasta>, instala dentro dessa pasta como se ela
# fosse a raiz, sem exigir root e sem instalar dependências.

set -euo pipefail

SELF_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
DESTDIR="${DESTDIR:-}"
DESTDIR="${DESTDIR%/}"

PREFIX="/opt/br-waypoint"
LINK="/usr/local/bin/br-waypoint"
SHAREDIR="/usr/local/share"
MANIFEST="$PREFIX/.installed-files"
APP_ID="com.br_os.waypoint"

# Dependências de tempo de execução (specs.md, seção 4.3). Cada item lista
# alternativas separadas por "|", em ordem de preferência: nomes de pacotes de
# bibliotecas mudam entre o trixie e o forky. Usa-se o primeiro já instalado ou,
# se nenhum estiver, o primeiro que o apt conhece. Levantado no trixie em 10/12/2026.
REQUIRED_PACKAGES=(
    "git"
    "openssh-client"
    "ksshaskpass"
    "kdiff3"          # ferramenta de mesclagem e comparação (specs.md, seção 16, item 3)
    "gettext"         # msgfmt, para traduções em .po (specs.md, seção 10.2)
    "fonts-noto-core" # devanágari (hindi, marati) e bengali (seção 16, item 6)
    "fonts-noto-cjk"  # chinês e japonês
    # Bibliotecas que o binário usa (ldd + dpkg -S no trixie)
    "libqt6core6t64|libqt6core6"
    "libqt6gui6|libqt6gui6t64"
    "libqt6widgets6|libqt6widgets6t64"
    "libkf6colorscheme6|libkf6colorscheme6t64"
    "libkf6configcore6|libkf6configcore6t64"
    "libkf6configwidgets6|libkf6configwidgets6t64"
    "libkf6coreaddons6|libkf6coreaddons6t64"
    "libkf6i18n6|libkf6i18n6t64"
    "libkf6kiocore6|libkf6kiocore6t64"
    "libkf6kiofilewidgets6|libkf6kiofilewidgets6t64"
    "libkf6kiogui6|libkf6kiogui6t64"
    "libkf6kiowidgets6|libkf6kiowidgets6t64"
    "libkf6pty6|libkf6pty6t64"
    "libkf6widgetsaddons6|libkf6widgetsaddons6t64"
    "libkf6xmlgui6|libkf6xmlgui6t64"
    # Carregados em tempo de execução, invisíveis para o ldd
    "kio6"               # workers do KIO: listagem de pastas e Lixeira
    "qt6-svg-plugins"    # ícones SVG do tema
    "qt6-wayland"        # sessão Wayland do Plasma
    "plasma-integration" # esquema de cores, ícones e diálogos do Plasma
)

usage() {
    sed -n '2,13s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"
}

say() { printf '==> %s\n' "$*"; }
warn() { printf 'deploy.sh: aviso: %s\n' "$*" >&2; }
die() { printf 'deploy.sh: %s\n' "$*" >&2; exit 1; }

# Caminho no disco para um caminho do sistema (diferente só com DESTDIR).
on_disk() { printf '%s%s' "$DESTDIR" "$1"; }

# Só estes caminhos podem ser criados ou apagados pelo script.
is_managed_path() {
    case "$1" in
        "$PREFIX" | "$LINK") return 0 ;;
        "$SHAREDIR/applications/$APP_ID.desktop") return 0 ;;
        "$SHAREDIR/icons/hicolor/"*"/apps/$APP_ID."*) return 0 ;;
        "$SHAREDIR/kio/servicemenus/br-waypoint-"*) return 0 ;;
    esac
    return 1
}

# ---------------------------------------------------------------- dependências

pkg_installed() {
    [[ "$(dpkg-query -W -f='${Status}' "$1" 2>/dev/null)" == "install ok installed" ]]
}

pkg_available() {
    local candidate
    candidate="$(LC_ALL=C apt-cache policy "$1" 2>/dev/null | awk '/Candidate:/ { print $2; exit }')"
    [[ -n "$candidate" && "$candidate" != "(none)" ]]
}

# "a|b|c" → o primeiro instalado ou, senão, o primeiro disponível no apt.
resolve_package() {
    local alternatives=() name
    IFS='|' read -r -a alternatives <<<"$1"
    for name in "${alternatives[@]}"; do
        if pkg_installed "$name"; then printf '%s' "$name"; return 0; fi
    done
    for name in "${alternatives[@]}"; do
        if pkg_available "$name"; then printf '%s' "$name"; return 0; fi
    done
    return 1
}

APT_UPDATED=0

# Num sistema recém-instalado, a lista de pacotes do apt pode estar vazia ou
# velha. Ela é atualizada uma vez, só quando faz falta.
apt_update_once() {
    (( APT_UPDATED )) && return 0
    APT_UPDATED=1
    say "Atualizando a lista de pacotes (apt-get update)"
    apt-get update || warn "apt-get update falhou; seguindo com a lista atual"
}

install_packages() {
    local entry name missing=() unavailable=()
    for entry in "$@"; do
        if ! name="$(resolve_package "$entry")"; then
            apt_update_once
            if ! name="$(resolve_package "$entry")"; then
                unavailable+=("${entry//|/ ou }")
                continue
            fi
        fi
        pkg_installed "$name" || missing+=("$name")
    done
    if (( ${#unavailable[@]} )); then
        die "dependência obrigatória indisponível no apt: ${unavailable[*]}. Confira a rede e as fontes do apt."
    fi
    if (( ${#missing[@]} == 0 )); then
        return 0
    fi
    say "Instalando: ${missing[*]}"
    if ! apt-get install -y "${missing[@]}"; then
        # Lista velha aponta para versões que o servidor já não tem: atualiza e tenta de novo.
        (( APT_UPDATED )) && die "não foi possível instalar: ${missing[*]}"
        apt_update_once
        apt-get install -y "${missing[@]}" || die "não foi possível instalar: ${missing[*]}"
    fi
}

# Bibliotecas que o binário pede e o sistema não tem (pelo ldd).
missing_libraries() {
    LC_ALL=C ldd "$1" 2>/dev/null | awk '/not found/ { print $1 }' | sort -u
}

# Nome do pacote pela regra do Debian: libKF6KIOCore.so.6 → libkf6kiocore6.
package_for_soname() {
    local soname="$1" base version name
    base="${soname%%.so*}"
    version="${soname#*.so.}"
    version="${version%%.*}"
    name="${base,,}"
    name="${name//_/-}"
    if [[ "$name" =~ [0-9]$ ]]; then name+="-$version"; else name+="$version"; fi
    printf '%s|%st64' "$name" "$name"
}

install_dependencies() {
    if [[ -n "$DESTDIR" ]]; then
        warn "DESTDIR definido: dependências não instaladas"
        return 0
    fi
    install_packages "${REQUIRED_PACKAGES[@]}"
}

# Confere, no binário do dist/ e antes de instalá-lo, se o sistema já tem
# todas as bibliotecas que ele pede.
verify_libraries() {
    local binary="$1" missing soname derived=()
    missing="$(missing_libraries "$binary")"
    [[ -z "$missing" ]] && return 0

    if [[ -z "$DESTDIR" ]]; then
        # Segunda tentativa: deduz o pacote pelo nome da biblioteca.
        while IFS= read -r soname; do
            derived+=("$(package_for_soname "$soname")")
        done <<<"$missing"
        # Num subshell: se a dedução falhar, a mensagem abaixo diz quais bibliotecas faltam.
        ( install_packages "${derived[@]}" ) || true
        missing="$(missing_libraries "$binary")"
        [[ -z "$missing" ]] && return 0
    fi

    printf '%s\n' "$missing" | sed 's/^/    /' >&2
    if [[ -n "$DESTDIR" ]]; then
        warn "bibliotecas ausentes (acima)"
    else
        die "o br-waypoint precisa das bibliotecas acima, e não foi possível instalá-las; nada do programa foi instalado"
    fi
}

# ------------------------------------------------------------------- arquivos

compile_translations() {
    local dir="$1" po code
    if ! command -v msgfmt >/dev/null 2>&1; then
        warn "msgfmt ausente: traduções .po em $dir não foram compiladas"
        return 0
    fi
    while IFS= read -r -d '' po; do
        code="$(basename -- "$(dirname -- "$po")")"
        mkdir -p -- "$dir/$code/LC_MESSAGES"
        if ! msgfmt --check-format --output-file="$dir/$code/LC_MESSAGES/br-waypoint.mo" -- "$po"; then
            warn "tradução inválida ignorada: $po"
        fi
    done < <(find "$dir" -mindepth 2 -maxdepth 2 -type f -name 'br-waypoint.po' -print0)
}

update_caches() {
    # Só atualiza caches que já existem: o KDE não precisa deles, e criar um
    # cache novo em /usr/local deixaria um arquivo órfão na desinstalação.
    local applications icons
    applications="$(on_disk "$SHAREDIR/applications")"
    icons="$(on_disk "$SHAREDIR/icons/hicolor")"
    if [[ -f "$applications/mimeinfo.cache" ]] && command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q "$applications" || true
    fi
    if [[ -f "$icons/icon-theme.cache" ]] && command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -q -t -f "$icons" || true
    fi
}

# Apaga pastas vazias de baixo para cima, sem passar de $SHAREDIR.
prune_empty_dirs() {
    local dir="$1"
    while [[ "$dir" == "$SHAREDIR/"* ]]; do
        rmdir -- "$(on_disk "$dir")" 2>/dev/null || break
        dir="$(dirname -- "$dir")"
    done
}

read_manifest() {
    local manifest
    manifest="$(on_disk "$MANIFEST")"
    [[ -f "$manifest" ]] && cat -- "$manifest"
    return 0
}

remove_entry() {
    local entry="$1"
    if [[ "$entry" == "$PREFIX" ]]; then
        return 0
    fi
    if ! is_managed_path "$entry"; then
        warn "ignorado, fora dos caminhos do Br Waypoint: $entry"
        return 0
    fi
    rm -f -- "$(on_disk "$entry")"
    if [[ "$entry" == "$SHAREDIR/"* ]]; then
        prune_empty_dirs "$(dirname -- "$entry")"
    fi
}

# Antes de mexer no sistema: o deploy.sh precisa estar num dist/ completo.
check_source() {
    [[ -x "$SELF_DIR/bin/br-waypoint" ]] \
        || die "bin/br-waypoint não encontrado em $SELF_DIR: rode o deploy.sh de dentro do dist/"
    if [[ "$SELF_DIR" == "$(on_disk "$PREFIX")" ]]; then
        die "para atualizar, rode o deploy.sh de um dist/ novo; daqui ele só desinstala (--uninstall)"
    fi
}

install_files() {
    local prefix staging
    prefix="$(on_disk "$PREFIX")"
    staging="$prefix.new"

    local old_entries=()
    mapfile -t old_entries < <(read_manifest)

    # 1. O prefixo é trocado inteiro, a partir de uma cópia montada ao lado.
    say "Instalando em $PREFIX"
    rm -rf -- "$staging"
    mkdir -p -- "$staging/locales"
    cp -R -- "$SELF_DIR/bin" "$SELF_DIR/share" "$staging/"
    if [[ -d "$SELF_DIR/locales" ]]; then
        cp -R -- "$SELF_DIR/locales/." "$staging/locales/"
    fi
    [[ -f "$SELF_DIR/VERSION" ]] && cp -- "$SELF_DIR/VERSION" "$staging/VERSION"
    cp -- "$SELF_DIR/deploy.sh" "$staging/deploy.sh"
    compile_translations "$staging/locales"
    chmod -R u=rwX,go=rX -- "$staging"
    chmod 0755 -- "$staging/bin/br-waypoint" "$staging/deploy.sh"
    if [[ -z "$DESTDIR" ]]; then
        chown -R 0:0 -- "$staging"
    fi
    rm -rf -- "$prefix.old"
    if [[ -e "$prefix" ]]; then
        mv -- "$prefix" "$prefix.old"
    fi
    mv -- "$staging" "$prefix"
    rm -rf -- "$prefix.old"

    # 2. Fora do prefixo: o link do binário e os arquivos de integração com o KDE.
    local entries=("$PREFIX" "$LINK")
    mkdir -p -- "$(on_disk "$(dirname -- "$LINK")")"
    ln -sfn -- "$PREFIX/bin/br-waypoint" "$(on_disk "$LINK")"

    local file relative target
    while IFS= read -r -d '' file; do
        relative="${file#"$SELF_DIR/share/"}"
        target="$SHAREDIR/$relative"
        is_managed_path "$target" || continue
        # Service menus executáveis: o KIO só confia em service menus fora
        # das pastas do sistema quando são executáveis (seção 7.10).
        case "$relative" in
            kio/servicemenus/*) install -D -m 0755 -- "$file" "$(on_disk "$target")" ;;
            *) install -D -m 0644 -- "$file" "$(on_disk "$target")" ;;
        esac
        entries+=("$target")
    done < <(find "$SELF_DIR/share/applications" "$SELF_DIR/share/icons" "$SELF_DIR/share/kio" -type f -print0 2>/dev/null | sort -z)

    # 3. O que a instalação anterior tinha e esta não tem mais.
    local old keep entry
    for old in "${old_entries[@]}"; do
        keep=0
        for entry in "${entries[@]}"; do
            [[ "$old" == "$entry" ]] && { keep=1; break; }
        done
        (( keep )) || remove_entry "$old"
    done

    # 4. Manifesto, usado pelo --uninstall.
    printf '%s\n' "${entries[@]}" >"$(on_disk "$MANIFEST")"
    chmod 0644 -- "$(on_disk "$MANIFEST")"

    update_caches
}

uninstall() {
    local prefix entry entries=()
    prefix="$(on_disk "$PREFIX")"
    mapfile -t entries < <(read_manifest)
    if (( ${#entries[@]} == 0 )) && [[ ! -e "$prefix" ]]; then
        say "O Br Waypoint não está instalado"
        return 0
    fi

    say "Removendo o Br Waypoint"
    for entry in "${entries[@]}"; do
        remove_entry "$entry"
    done
    rm -rf -- "$prefix" "$prefix.new" "$prefix.old"
    update_caches
    say "Removido"
}

# ----------------------------------------------------------------- principal

main() {
    local action=install arg
    for arg in "$@"; do
        case "$arg" in
            --uninstall) action=uninstall ;;
            -h | --help) usage; exit 0 ;;
            *) printf 'deploy.sh: opção desconhecida: %s\n\n' "$arg" >&2; usage >&2; exit 2 ;;
        esac
    done

    if [[ -z "$DESTDIR" && "$(id -u)" -ne 0 ]]; then
        die "precisa de root: sudo $0 $*"
    fi

    case "$action" in
        install)
            check_source

            # Etapa 1: tudo o que o programa precisa, antes de copiar qualquer
            # arquivo dele. Se algo faltar, o sistema fica como estava.
            say "Etapa 1 de 2: dependências"
            install_dependencies
            verify_libraries "$SELF_DIR/bin/br-waypoint"

            # Etapa 2: o programa. O msgfmt da etapa 1 compila as traduções .po.
            say "Etapa 2 de 2: programa"
            install_files

            say "Instalado: $(grep -m1 '^version=' "$(on_disk "$PREFIX/VERSION")" 2>/dev/null | cut -d= -f2 || true)"
            ;;
        uninstall)
            uninstall
            ;;
    esac
}

# Executado, não carregado com "source" (os testes carregam as funções).
if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    main "$@"
fi
