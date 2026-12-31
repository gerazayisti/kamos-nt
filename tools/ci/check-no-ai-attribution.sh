#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Reject AI author/committer identities and AI attribution trailers (such as
# Co-authored-by: Claude/Copilot/Cursor/bots) in commits and commit messages.
# Human co-authors (including names containing "ai", such as "GERVAIS") and
# Dependabot's automated dependency-bump commits remain allowed.
# Owner: A02.
# Usage:
#   tools/ci/check-no-ai-attribution.sh --selftest
#   tools/ci/check-no-ai-attribution.sh [--hook] --message-file <path>
#   tools/ci/check-no-ai-attribution.sh --range <revspec>
set -uo pipefail

AI_IDENT_RE='(cursoragent@|@cursor\.com|noreply@anthropic\.com|copilot.*@users\.noreply\.github\.com|\[bot\]|(^|[^a-z0-9])bot@|(^|[^a-z0-9])(claude|copilot|cursor[[:space:]]+agent|anthropic|openai|codex|opencode|gemini|antigravity|windsurf|aider|devin|swe-agent)([^a-z0-9]|$))'
TRAILER_KEY_RE='^(co-authored-by|authored-by|assisted-by|generated-by|made-with|signed-off-by|reviewed-by):[[:space:]]*(.*)$'
AI_TRAILER_RE='(cursoragent@|@cursor\.com|noreply@anthropic\.com|copilot|\[bot\]|(^|[^a-z0-9])bot@|(^|[^a-z0-9])(claude|copilot|cursor|anthropic|openai|codex|opencode|gemini|antigravity|windsurf|aider|devin|swe-agent|bot)([^a-z0-9]|$))'

is_allowed_identity() {
    local role="$1" name="$2" email="$3"
    local nl el
    nl="${name,,}"
    el="${email,,}"
    if [ "$nl" = "dependabot[bot]" ] && [ "$el" = "49699333+dependabot[bot]@users.noreply.github.com" ]; then
        return 0
    fi
    if [ "$role" = "committer" ] && [ "$nl" = "github" ] && [ "$el" = "noreply@github.com" ]; then
        return 0
    fi
    return 1
}

check_identity() {
    local ctx="$1" role="$2" name="$3" email="$4"
    local ident="$name <$email>"
    if is_allowed_identity "$role" "$name" "$email"; then
        return 0
    fi
    if printf '%s\n' "$ident" | grep -iqE -- "$AI_IDENT_RE"; then
        echo "forbidden AI $role in $ctx: $ident"
        return 1
    fi
    return 0
}

check_message() {
    local ctx="$1" msg="$2" skip_comments="${3:-0}"
    local bad=0 line key val
    while IFS= read -r line || [ -n "$line" ]; do
        line="${line%$'\r'}"
        if [ "$skip_comments" -eq 1 ] && [[ "$line" == \#* ]]; then
            continue
        fi
        if [[ "${line,,}" =~ $TRAILER_KEY_RE ]]; then
            key="${BASH_REMATCH[1]}"
            val="${BASH_REMATCH[2]}"
            if [ "$key" = "signed-off-by" ] && [ "${val,,}" = "dependabot[bot] <support@github.com>" ]; then
                continue
            fi
            if printf '%s\n' "$val" | grep -iqE -- "$AI_TRAILER_RE"; then
                echo "forbidden AI trailer in $ctx: $line"
                bad=1
            fi
        fi
    done <<<"$msg"
    return $bad
}

parse_git_ident() {
    local raw="$1"
    if [[ "$raw" =~ ^(.*)[[:space:]]\<([^>]+)\>[[:space:]][0-9]+[[:space:]][+-][0-9]{4}$ ]]; then
        printf '%s\n%s\n' "${BASH_REMATCH[1]}" "${BASH_REMATCH[2]}"
        return 0
    fi
    return 1
}

check_range() {
    local range="$1" bad=0 count=0
    local sha an ae cn ce body
    while IFS= read -r -d '' sha \
        && IFS= read -r -d '' an \
        && IFS= read -r -d '' ae \
        && IFS= read -r -d '' cn \
        && IFS= read -r -d '' ce \
        && IFS= read -r -d '' body; do
        count=$((count + 1))
        check_identity "${sha:0:12}" "author" "$an" "$ae" || bad=1
        check_identity "${sha:0:12}" "committer" "$cn" "$ce" || bad=1
        check_message "${sha:0:12}" "$body" 0 || bad=1
    done < <(git log -z --format='%H%x00%an%x00%ae%x00%cn%x00%ce%x00%B' "$range")
    if [ "$bad" -ne 0 ]; then
        return 1
    fi
    echo "check-no-ai-attribution: PASS ($count commit(s) checked)"
    return 0
}

run_selftest() {
    local bad=0

    # Rejected AI trailers
    for sample in \
        $'feat: x\n\nCo-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>' \
        $'feat: x\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>' \
        $'feat: x\n\nCo-authored-by: copilot-swe-agent[bot] <198982749+Copilot@users.noreply.github.com>' \
        $'feat: x\n\nCo-authored-by: Cursor Agent <cursoragent@cursor.com>' \
        $'feat: x\n\nCo-authored-by: OpenCode <opencode@example.com>' \
        $'feat: x\n\nAssisted-by: Gemini <gemini@example.com>' \
        $'feat: x\n\nGenerated-by: Antigravity' \
        $'feat: x\n\nMade-with: Cursor' \
        $'feat: x\n\nSigned-off-by: copilot-swe-agent[bot] <198982749+Copilot@users.noreply.github.com>' \
        $'feat: x\n\nCo-authored-by: dependabot[bot] <49699333+dependabot[bot]@users.noreply.github.com>' \
        $'feat: x\n\nCo-authored-by: My Bot <bot@example.com>\r'; do
        if check_message "selftest" "$sample" 0 >/dev/null; then
            echo "FAIL  expected rejection for trailer sample: $sample"
            bad=1
        fi
    done

    # Allowed messages (human names with "ai", Dependabot Signed-off-by, prose, hook comments)
    for sample in \
        $'feat: x\n\nCo-authored-by: GERVAIS AZANGA AYISSI <gerazayisti@users.noreply.github.com>' \
        $'feat: x\n\nCo-authored-by: ATANGANA ABOGO EMMANUEL  <rishin232348@gmail.com>' \
        $'feat: x\n\nCo-authored-by: Claire Abbott <claire@example.com>' \
        $'build(deps): bump action\n\nSigned-off-by: dependabot[bot] <support@github.com>' \
        $'fix(ui): keep cursor position when mentioning Claude or bots in docs'; do
        if ! check_message "selftest" "$sample" 0 >/dev/null; then
            echo "FAIL  expected acceptance for message sample: $sample"
            bad=1
        fi
    done

    if ! check_message "selftest" $'feat: x\n# Co-authored-by: Claude <noreply@anthropic.com>' 1 >/dev/null; then
        echo "FAIL  commented trailer should be ignored in hook mode"
        bad=1
    fi

    # Rejected AI identities
    check_identity "selftest" "author" "Cursor Agent" "cursoragent@cursor.com" >/dev/null && { echo "FAIL  Cursor Agent author accepted"; bad=1; }
    check_identity "selftest" "committer" "Cursor Agent" "cursoragent@cursor.com" >/dev/null && { echo "FAIL  Cursor Agent committer accepted"; bad=1; }
    check_identity "selftest" "author" "Claude" "noreply@anthropic.com" >/dev/null && { echo "FAIL  Claude author accepted"; bad=1; }
    check_identity "selftest" "author" "copilot-swe-agent[bot]" "198982749+Copilot@users.noreply.github.com" >/dev/null && { echo "FAIL  Copilot author accepted"; bad=1; }

    # Allowed identities
    check_identity "selftest" "author" "GERVAIS AZANGA AYISSI" "113719541+gerazayisti@users.noreply.github.com" >/dev/null || { echo "FAIL  owner author rejected"; bad=1; }
    check_identity "selftest" "author" "gerazayis" "gervais.azanga@facsciences-uy1.cm" >/dev/null || { echo "FAIL  owner legacy author rejected"; bad=1; }
    check_identity "selftest" "committer" "GitHub" "noreply@github.com" >/dev/null || { echo "FAIL  GitHub web merge committer rejected"; bad=1; }
    check_identity "selftest" "author" "dependabot[bot]" "49699333+dependabot[bot]@users.noreply.github.com" >/dev/null || { echo "FAIL  dependabot author rejected"; bad=1; }
    check_identity "selftest" "committer" "dependabot[bot]" "49699333+dependabot[bot]@users.noreply.github.com" >/dev/null || { echo "FAIL  dependabot committer rejected"; bad=1; }

    if [ "$bad" -ne 0 ]; then
        return 1
    fi
    echo "check-no-ai-attribution selftest: PASS"
    return 0
}

mode=""
hook=0
target=""
while [ "$#" -gt 0 ]; do
    case "$1" in
        --selftest) mode="selftest"; shift ;;
        --hook) hook=1; shift ;;
        --message-file) mode="message"; target="${2:-}"; shift 2 ;;
        --range) mode="range"; target="${2:-}"; shift 2 ;;
        *) echo "usage: $0 --selftest | [--hook] --message-file <path> | --range <revspec>" >&2; exit 2 ;;
    esac
done

case "$mode" in
    selftest)
        run_selftest
        ;;
    message)
        if [ -z "$target" ] || [ ! -f "$target" ]; then
            echo "error: missing message file: $target" >&2
            exit 2
        fi
        bad=0
        if [ "$hook" -eq 1 ]; then
            if raw_author=$(git var GIT_AUTHOR_IDENT 2>/dev/null); then
                mapfile -t parsed < <(parse_git_ident "$raw_author")
                if [ "${#parsed[@]}" -eq 2 ]; then
                    check_identity "commit-msg hook" "author" "${parsed[0]}" "${parsed[1]}" || bad=1
                fi
            fi
            if raw_committer=$(git var GIT_COMMITTER_IDENT 2>/dev/null); then
                mapfile -t parsed < <(parse_git_ident "$raw_committer")
                if [ "${#parsed[@]}" -eq 2 ]; then
                    check_identity "commit-msg hook" "committer" "${parsed[0]}" "${parsed[1]}" || bad=1
                fi
            fi
        fi
        msg=$(cat "$target")
        check_message "$target" "$msg" "$hook" || bad=1
        if [ "$bad" -ne 0 ]; then
            echo "Remove AI author/committer identities and AI attribution trailers (e.g. Co-authored-by) before committing." >&2
            exit 1
        fi
        exit 0
        ;;
    range)
        if [ -z "$target" ]; then
            echo "error: --range requires a revision range or ref" >&2
            exit 2
        fi
        check_range "$target"
        ;;
    *)
        echo "usage: $0 --selftest | [--hook] --message-file <path> | --range <revspec>" >&2
        exit 2
        ;;
esac
