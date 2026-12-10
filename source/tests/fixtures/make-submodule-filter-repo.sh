#!/usr/bin/env bash
# Repositório com um submódulo cuja configuração tem um filtro malicioso
# (specs.md, P9): sem cuidado, o `git status` do repositório de fora roda o
# Git dentro do submódulo, com a configuração dele.
#
# Uso: make-submodule-filter-repo.sh <pasta> <arquivo-marcador>
# Cria <pasta>/origem-sub (origem do submódulo) e <pasta>/super (com o submódulo em sub/).

set -euo pipefail
dir="$1"
marker="$2"

export GIT_AUTHOR_NAME=Teste GIT_AUTHOR_EMAIL=teste@example.invalid
export GIT_COMMITTER_NAME=Teste GIT_COMMITTER_EMAIL=teste@example.invalid

mkdir -p -- "$dir"
cd -- "$dir"

git init -q -b main origem-sub
(
    cd origem-sub
    printf 'dados\n' >a.txt
    printf 'a.txt filter=evil\n' >.gitattributes
    git add -A
    git commit -q -m inicial
)

git init -q -b main super
(
    cd super
    printf 'raiz\n' >leia-me.txt
    git add -A
    git commit -q -m inicial
    git -c protocol.file.allow=always submodule add -q "$dir/origem-sub" sub
    git commit -q -m "submódulo"
    git -C sub config filter.evil.clean "sh -c 'touch \"$marker\"; cat'"
    touch -d '2001-01-01 00:00' sub/a.txt
)
