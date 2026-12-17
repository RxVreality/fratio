#!/bin/sh
# Wide Mode's old launch wrapper name. Games set up before the rename to Fratio still have it in their launch options;
# Fratio's dashboard tab rewrites them the next time their size is changed. Everything is in fratio-run.sh.
exec "$(dirname "$(readlink -f "$0")")/fratio-run.sh" "$@"
