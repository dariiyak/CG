#!/bin/bash
cd "$(dirname "$0")" || exit 1
./scripts/run-macos.sh "$@"
LAB_RESULT=$?
if [[ $LAB_RESULT -ne 0 ]]; then
  printf '\nНе удалось запустить лабораторную. Ошибка указана выше.\n'
  read -r -p 'Нажмите Enter, чтобы закрыть окно…' _
fi
exit "$LAB_RESULT"
