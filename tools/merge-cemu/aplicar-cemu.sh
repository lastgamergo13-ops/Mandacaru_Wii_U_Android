#!/usr/bin/env bash
# Aplica, na ordem do historico do Cemu oficial, os commits de commits-cemu-oficial.csv na branch atual.
# O historico do Mandacaru nao compartilha raiz com o do Cemu, por isso e cherry-pick (nao merge).
# Classes: A = aplicar, O = opcional (so com o argumento AO), N = nao aplicar (interface desktop, CI, mac, docs).
#
# Antes: .gitattributes com "* text=auto eol=lf" e arquivos renormalizados; use uma branch (ex.: merge/cemu-AAAAMMDD).
# Uso:    bash tools/merge-cemu/aplicar-cemu.sh [A|AO]        (padrao: A)
#         AUTO_OURS='Latte/Renderer/(OpenGL|Metal)/' bash tools/merge-cemu/aplicar-cemu.sh A
#         (com AUTO_OURS, conflitos so nesses caminhos sao resolvidos com a sua versao; a lista fica em
#          .git/merge-cemu-ours.log para voce adaptar esses arquivos depois)
# Conflito: o script PARA no commit. Resolva os arquivos, git add, git cherry-pick --continue, e rode de novo:
#           os commits ja aplicados sao reconhecidos (linha "cherry picked from commit") e pulados.
#           Para descartar um commit que nao serve: git cherry-pick --skip (ou --abort) e anote o hash.
set -u
cd "$(git rev-parse --show-toplevel)" || exit 1
CSV="tools/merge-cemu/commits-cemu-oficial.csv"
CLASSES="${1:-A}"
REMOTE="${CEMU_REMOTE:-cemu}"
BRANCH="${CEMU_BRANCH:-main}"

if ! grep -q '^\* text=auto' .gitattributes 2>/dev/null; then
  echo "O .gitattributes precisa de uma linha '* text=auto eol=lf' (e os arquivos renormalizados). Veja o topo deste script."
  exit 1
fi
if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
  echo "Ha alteracoes nao commitadas (ou um cherry-pick em andamento). Resolva antes de continuar."
  exit 1
fi
case "$(git rev-parse --abbrev-ref HEAD)" in
  main|master) echo "Troque para uma branch de trabalho (git checkout -b merge/cemu-AAAAMMDD)."; exit 1 ;;
esac

git remote get-url "$REMOTE" >/dev/null 2>&1 || git remote add "$REMOTE" https://github.com/cemu-project/Cemu.git
git fetch "$REMOTE" "$BRANCH" || exit 1
TODOS="$(mktemp)"
git rev-list --reverse --topo-order --no-merges "$REMOTE/$BRANCH" > "$TODOS"

aplicados=0; pulados=0
while read -r full; do
  linha="$(grep -m1 "^${full:0:8};" "$CSV")" || continue
  IFS=';' read -r hash data assunto classe obs <<< "$linha"
  case "$CLASSES" in
    A)  [ "$classe" = "A" ] || continue ;;
    AO) [ "$classe" = "A" ] || [ "$classe" = "O" ] || continue ;;
    *)  echo "Argumento invalido: use A ou AO"; exit 1 ;;
  esac
  if git log --grep="cherry picked from commit $full" --oneline -1 | grep -q .; then
    pulados=$((pulados+1))
    continue
  fi
  echo ">> $hash $data $assunto"
  if git cherry-pick -x -X renormalize "$full" </dev/null; then
    aplicados=$((aplicados+1))
  else
    conflitos="$(git diff --name-only --diff-filter=U)"
    # AUTO_OURS: expressao regular de caminhos em que a SUA versao sempre vence (ex.: o porte OpenGL para Android).
    # So resolve sozinho quando TODOS os arquivos em conflito do commit casam com a expressao; senao, para.
    if [ -n "${AUTO_OURS:-}" ] && [ -n "$conflitos" ] && ! printf '%s\n' "$conflitos" | grep -Evq "$AUTO_OURS"; then
      echo "   conflito resolvido com a sua versao:"
      printf '%s\n' "$conflitos" | sed 's/^/     /'
      printf '%s\n' "$conflitos" | while read -r f; do
        { git checkout --ours -- "$f" 2>/dev/null && git add -- "$f"; } || git rm -q -- "$f"
      done
      printf '%s %s\n%s\n' "$hash" "$assunto" "$(printf '%s\n' "$conflitos" | sed 's/^/    /')" >> "$(git rev-parse --git-dir)/merge-cemu-ours.log"
      if git diff --cached --quiet; then
        # a sua versao venceu em tudo: o commit ficaria vazio. Registra um commit vazio (com a marca de cherry-pick)
        # para o script nao tentar aplica-lo de novo.
        git commit --allow-empty -q -F <(git log -1 --format=%B "$full"; printf '\n(cherry picked from commit %s)\n(conflito resolvido com a sua versao; sem mudancas)\n' "$full") </dev/null \
          && git cherry-pick --quit >/dev/null 2>&1 \
          && { aplicados=$((aplicados+1)); continue; }
      elif GIT_EDITOR=true git cherry-pick --continue </dev/null >/dev/null; then
        aplicados=$((aplicados+1))
        continue
      fi
    fi
    echo
    echo "CONFLITO em $hash ($assunto). Arquivos:"
    printf '%s\n' "$conflitos" | sed 's/^/   /'
    echo "Resolva, git add, git cherry-pick --continue e rode o script de novo."
    rm -f "$TODOS"
    exit 2
  fi
done < "$TODOS"
rm -f "$TODOS"
echo "Terminado: $aplicados aplicados, $pulados ja aplicados antes."
