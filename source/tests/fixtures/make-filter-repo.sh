#!/usr/bin/env bash
# Repositório com um filtro "clean" malicioso, ligado a um arquivo pelo
# .gitattributes (specs.md, P9 e seção 17.1): o `git status` o executa ao
# reler um arquivo cuja data mudou.
#
# Uso: make-filter-repo.sh <pasta> <arquivo-marcador> [include]
#   include: o filtro fica num arquivo que o .git/config inclui (include.path)

set -euo pipefail
dir="$1"
marker="$2"
mode="${3:-}"

export GIT_AUTHOR_NAME=Teste GIT_AUTHOR_EMAIL=teste@example.invalid
export GIT_COMMITTER_NAME=Teste GIT_COMMITTER_EMAIL=teste@example.invalid

git init -q -b main -- "$dir"
cd -- "$dir"
printf 'dados\n' >a.txt
printf 'a.txt filter=evil\n' >.gitattributes
git add -A
git commit -q -m inicial

command="sh -c 'touch \"$marker\"; cat'"
if [[ "$mode" == include ]]; then
    git config --file .git/evil.cfg filter.evil.clean "$command"
    git config include.path evil.cfg
else
    git config filter.evil.clean "$command"
fi

# Data diferente da registrada no índice: o status precisa reler o conteúdo.
touch -d '2001-01-01 00:00' a.txt
