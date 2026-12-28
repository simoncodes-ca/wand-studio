#!/bin/sh
set -eu

project_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
cd "$project_dir"

if [ ! -x .venv/bin/python ]; then
    printf '%s\n' 'Set up the Studio environment first:' \
        '  python3 -m venv .venv' \
        '  .venv/bin/pip install -r web/requirements.txt' >&2
    exit 1
fi

if [ "$#" -eq 0 ] && [ -f .local/ha-webhook-url ]; then
    set -- --ha-webhook-file .local/ha-webhook-url
fi

exec .venv/bin/python web/server.py "$@"
