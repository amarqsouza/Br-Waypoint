#!/usr/bin/env bash
# Substituto do git nos testes do GitRunner: mostra os argumentos e o ambiente
# que recebeu, ecoa a entrada padrão, demora, sai com um código escolhido.
#
# Se FAKE_GIT_LOG estiver definido, cada chamada anexa seus argumentos
# (separados por NUL) e uma quebra de linha a esse arquivo.

if [[ -n "${FAKE_GIT_LOG:-}" ]]; then
    { printf '%s\0' "$@"; printf '\n'; } >>"$FAKE_GIT_LOG"
fi

# Pula as opções globais que o GitRunner acrescenta.
while [[ $# -gt 0 ]]; do
    case "$1" in
        -C | -c) shift 2 ;;
        *) break ;;
    esac
done

command="${1:-}"
shift || true

case "$command" in
    echo-args)
        printf '%s\0' "$@"
        ;;
    env)
        for name in LC_ALL LANGUAGE GIT_TERMINAL_PROMPT GIT_ASKPASS SSH_ASKPASS SSH_ASKPASS_REQUIRE \
            GIT_OPTIONAL_LOCKS GIT_EDITOR GIT_MERGE_AUTOEDIT GIT_DIR GIT_CONFIG_PARAMETERS GIT_CONFIG_COUNT; do
            if [[ -v $name ]]; then printf '%s=%s\n' "$name" "${!name}"; else printf '%s unset\n' "$name"; fi
        done
        ;;
    cat)
        cat
        ;;
    interval)
        # interval <arquivo> <segundos> <id>: registra início e fim
        printf '%s start %s\n' "$3" "$(date +%s%N)" >>"$1"
        sleep "$2"
        printf '%s end %s\n' "$3" "$(date +%s%N)" >>"$1"
        ;;
    progress)
        printf 'Counting objects: 100%% (3/3), done.\n' >&2
        printf 'Receiving objects:  45%% (45/100)\r' >&2
        sleep 0.2
        printf 'Receiving objects: 100%% (100/100), done.\n' >&2
        ;;
    sleep)
        sleep "$1"
        ;;
    exit)
        exit "$1"
        ;;
    config)
        # Consulta de filtros do P9: FAKE_GIT_FILTERS tem a saída a imitar.
        if [[ -n "${FAKE_GIT_FILTERS:-}" ]]; then
            printf "$FAKE_GIT_FILTERS"
            exit 0
        fi
        exit 1
        ;;
    *)
        exit 0
        ;;
esac
