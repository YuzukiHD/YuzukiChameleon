#!/bin/bash
# Check out each pinned upstream commit and apply patches/<name>/*.patch.
. "$(dirname "$0")/common.sh"

export GIT_COMMITTER_NAME="YuzukiTsuru" GIT_COMMITTER_EMAIL=gloomyghost@gloomyghost.com

fetch_one() {
	local name=$1 url=$2 ref=$3 dir=$SRC/$1
	local patches=("$TOP/patches/$name"/*.patch)
	[ -e "${patches[0]}" ] || patches=()
	local want
	want=$( { echo "$ref"; [ ${#patches[@]} -eq 0 ] || cat "${patches[@]}"; } | sha256sum | cut -d' ' -f1)

	# The stamp records what was applied and the commit it produced.
	local stamp=$dir/.git/chameleon-stamp have="" head=""
	[ ! -f "$stamp" ] || read -r have head < "$stamp"
	[ "$have" != "$want" ] || return 0

	if [ -d "$dir/.git" ]; then
		if [ "${FORCE:-0}" != 1 ]; then
			[ -z "$(git -C "$dir" status --porcelain --untracked-files=no)" ] ||
				die "$dir has local changes; save them, then rerun with FORCE=1"
			[ -z "$head" ] || [ "$(git -C "$dir" rev-parse HEAD)" = "$head" ] ||
				die "$dir has its own commits; export them, then rerun with FORCE=1"
		fi
	else
		git init -q "$dir"
	fi
	if ! git -C "$dir" cat-file -e "$ref^{commit}" 2>/dev/null; then
		msg "Fetching $name $ref"
		git -C "$dir" fetch -q --depth 1 "$url" "$ref"
	fi
	git -C "$dir" am --abort 2>/dev/null || true
	git -C "$dir" checkout -q -f --detach "$ref"
	git -C "$dir" clean -q -fdx
	if [ ${#patches[@]} -gt 0 ]; then
		msg "Applying ${#patches[@]} patches to $name"
		git -C "$dir" am -q "${patches[@]}"
	fi
	if [ "$name" = tf-a ]; then
		# libfdt is a submodule since TF-A 2.16.
		git -C "$dir" submodule update -q --init --depth 1 contrib/dtc
	fi
	echo "$want $(git -C "$dir" rev-parse HEAD)" > "$stamp"
}

for c in "$@"; do
	case $c in
	linux)  fetch_one linux  "$LINUX_URL" "$LINUX_REF" ;;
	u-boot) fetch_one u-boot "$UBOOT_URL" "$UBOOT_REF" ;;
	tf-a)   fetch_one tf-a   "$TFA_URL"   "$TFA_REF" ;;
	*) die "unknown component $c" ;;
	esac
done
