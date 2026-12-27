#!/bin/sh
# Claude Code hook (PostToolUse, UserPromptSubmit): says when the context nears auto-compact (400k),
# so the session hands off (docs/port/SWITCH_BENCH.md) and the user can /clear. Once per 15k tokens.
WARN=${CONTEXT_GUARD_WARN:-330000}
STOP=${CONTEXT_GUARD_STOP:-370000}
input=$(cat | tr -d '\n')
field() { printf '%s' "$input" | grep -oE "\"$1\" *: *\"[^\"]*\"" | head -1 | sed 's/.*: *"//; s/"$//'; }
transcript=$(field transcript_path)
[ -f "$transcript" ] || exit 0
usage=$(tail -c 3000000 "$transcript" | grep -a '"cache_read_input_tokens"' | grep -av '"isSidechain":true' | tail -1)
[ -n "$usage" ] || exit 0
count() { printf '%s' "$usage" | grep -oE "\"$1\":[0-9]+" | head -1 | grep -oE '[0-9]+$' || echo 0; }
total=$(( $(count input_tokens) + $(count cache_creation_input_tokens) + $(count cache_read_input_tokens) ))
[ "$total" -ge "$WARN" ] || exit 0
state="${TMPDIR:-/tmp}/context-guard-$(field session_id)"
step=$((total / 15000))
[ "$(cat "$state" 2>/dev/null)" = "$step" ] && exit 0
echo "$step" > "$state"
if [ "$total" -ge "$STOP" ]; then
    text="Context is at $total tokens, auto-compact is near. Start nothing new: update docs/port/SWITCH_BENCH_STATUS.md now if you worked on Switch performance, then end the turn and ask the user to /clear."
else
    text="Context is at $total tokens. Finish the current experiment, write its result and the next step into docs/port/SWITCH_BENCH_STATUS.md if you worked on Switch performance, then end the turn and ask the user to /clear. Do not begin another experiment."
fi
printf '{"hookSpecificOutput":{"hookEventName":"%s","additionalContext":"%s"}}\n' "$(field hook_event_name)" "$text"
