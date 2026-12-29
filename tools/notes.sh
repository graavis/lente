#!/bin/bash
# Prints what CHANGELOG.md says about one version: tools/notes.sh 2.3.0
awk -v v="$1" '/^## /{on = $2 == v; next} on' "$(dirname "$0")/../CHANGELOG.md" | sed '/./,$!d'
