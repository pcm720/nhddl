#!/bin/bash
set -e

describe_args=(--tags --abbrev=0 --match 'v*')
if [[ ${GITHUB_REF_TYPE:-} == tag ]]; then
    describe_args+=(--exclude "$GITHUB_REF_NAME")
fi

if latest_tag=$(git describe "${describe_args[@]}" HEAD 2>/dev/null); then
    printf '## Changes since %s\n\n' "$latest_tag"
    range="$latest_tag..HEAD"
else
    printf '## Changes\n\n'
    range=HEAD
fi

git log --no-merges --pretty=format:'- %s (%h)' "$range" --
