#!/usr/bin/env bash
# Preve quais arquivos conflitam ao aplicar cada commit do Cemu oficial (lista em commits-cemu-oficial.csv)
# sobre o estado ATUAL do repositorio. Cada commit e testado sozinho e desfeito em seguida: o repositorio nao muda.
# Commits que dependem de outros ainda nao aplicados podem aparecer com conflito aqui e sumir na aplicacao em ordem
# (aplicar-cemu.sh). Use este resultado como o pior caso.
#
# Antes: o .gitattributes da raiz precisa ter "* text=auto eol=lf" e os arquivos precisam estar normalizados
# (git add --renormalize . && git commit). Sem isso os arquivos com CRLF conflitam inteiros.
#
# Uso (na raiz do repositorio, arvore limpa):  bash tools/merge-cemu/prever-conflitos.sh [arquivo-de-saida]
set -u
cd "$(git rev-parse --show-toplevel)" || exit 1
CSV="tools/merge-cemu/commits-cemu-oficial.csv"
OUT="${1:-conflitos-previstos.txt}"
REMOTE="${CEMU_REMOTE:-cemu}"
BRANCH="${CEMU_BRANCH:-main}"

if ! grep -q '^\* text=auto' .gitattributes 2>/dev/null; then
  echo "O .gitattributes precisa de uma linha '* text=auto eol=lf' (e os arquivos renormalizados). Veja o topo deste script."
  exit 1
fi
if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
  echo "Ha alteracoes nao commitadas. Faca commit ou git stash antes."
  exit 1
fi

git remote get-url "$REMOTE" >/dev/null 2>&1 || git remote add "$REMOTE" https://github.com/cemu-project/Cemu.git
git fetch "$REMOTE" "$BRANCH" || exit 1
TODOS="$(mktemp)"
git rev-list --reverse --topo-order --no-merges "$REMOTE/$BRANCH" > "$TODOS"

: > "$OUT"
ok=0; conflito=0
while IFS=';' read -r hash data assunto classe obs; do
  [ "$hash" = "hash" ] && continue
  [ "$classe" = "N" ] && continue
  full="$(grep -m1 "^$hash" "$TODOS")"
  if [ -z "$full" ]; then
    echo "NAO ACHADO  $hash $assunto" >> "$OUT"
    continue
  fi
  if git cherry-pick -n -X renormalize "$full" >/dev/null 2>&1; then
    echo "OK         $hash [$classe] $assunto" >> "$OUT"
    ok=$((ok+1))
  else
    echo "CONFLITO   $hash [$classe] $assunto" >> "$OUT"
    git diff --name-only --diff-filter=U | sed 's/^/             /' >> "$OUT"
    conflito=$((conflito+1))
  fi
  git cherry-pick --quit >/dev/null 2>&1
  git reset --hard -q HEAD
done < "$CSV"
rm -f "$TODOS"
echo "Pronto: $OUT  (sem conflito: $ok, com conflito: $conflito)"
