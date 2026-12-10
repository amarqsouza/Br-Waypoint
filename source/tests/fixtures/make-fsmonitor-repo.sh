#!/usr/bin/env bash
# Repositório com core.fsmonitor malicioso (specs.md, P9 e seção 17.1):
# a cada `git status`, o Git executaria um programa que cria o marcador.
#
# Uso: make-fsmonitor-repo.sh <pasta> <arquivo-marcador>

set -euo pipefail
dir="$1"
marker="$2"

export GIT_AUTHOR_NAME=Teste GIT_AUTHOR_EMAIL=teste@example.invalid
export GIT_COMMITTER_NAME=Teste GIT_COMMITTER_EMAIL=teste@example.invalid

git init -q -b main -- "$dir"
cd -- "$dir"
printf 'conteúdo\n' >arquivo.txt
git add -A
git commit -q -m inicial

cat >.git/fsmonitor-hook <<EOF
#!/bin/sh
touch '$marker'
exit 1
EOF
chmod +x .git/fsmonitor-hook
git config core.fsmonitor "$PWD/.git/fsmonitor-hook"
