#!/bin/zsh
cd -- "${0:A:h}" || exit 1
exec "$PWD/runtime/node_modules/.bin/node-red" --userDir "$PWD/runtime" --port 1880 "$@"
