#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# resultados.sh TRABAJO CARPETA: en GitHub, deja la carpeta en la rama resultados/RAMA/TRABAJO, para leerla con git.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
S=$2
desde=$(cat "$S/.desde" 2>/dev/null || echo 0)
{
    echo "trabajo $1, ejecución ${GITHUB_RUN_ID:-?} (intento ${GITHUB_RUN_ATTEMPT:-?}), rama ${GITHUB_REF_NAME:-?}, commit $(git rev-parse HEAD), ${ESTADO:-?}"
    [ "$desde" = 0 ] || echo "minutos desde que empezó a compilar: $(( ($(date +%s) - desde + 59) / 60 ))"
} | tee "$S/ESTADO.txt"
export GIT_INDEX_FILE=$PWD/.git/resultados.index
export GIT_AUTHOR_NAME=Kripta-Studios GIT_AUTHOR_EMAIL=alvaromagiaf3@gmail.com GIT_COMMITTER_NAME=Kripta-Studios GIT_COMMITTER_EMAIL=alvaromagiaf3@gmail.com
# el .xcresult va en los artefactos: aquí, solo lo que se lee
git --work-tree="$S" add -A -f -- . ':(exclude,glob)**/*.xcresult/**' ':(exclude).desde' ':(exclude).p'
c=$(git commit-tree "$(git write-tree)" -m "$1: ${ESTADO:-?}, ejecución ${GITHUB_RUN_ID:-?}")
rama=${GITHUB_REF_NAME:-local}
git push -q -f origin "$c:refs/heads/resultados/${rama#ci/}/$1"
