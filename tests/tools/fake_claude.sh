#!/bin/bash
# fake_claude.sh: a stand-in for the Claude Code CLI in journey t_mesh_agent (QC_CLAUDE points at it). It checks it was
# called the way Ask Claude calls it (print mode, read-only tools, a JSON schema, the brief written) and answers as the CLI
# does with --output-format json: one change (snappy's layer featureAngle) and one it must refuse.
args="$*"
for need in "-p" "--output-format json" "--json-schema" "--permission-mode dontAsk" "--allowedTools Read Grep Glob" "--no-session-persistence"; do
  case "$args" in *"$need"*) ;; *) echo "fake_claude: missing $need" >&2; exit 2;; esac
done
[ -f mesher/improve/claude/brief.md ] || { echo "fake_claude: no brief" >&2; exit 3; }
env | grep -q '^CLAUDECODE=' && { echo "fake_claude: a Claude Code session's variables leaked in" >&2; exit 4; }
cat <<'JSON'
{"type":"result","subtype":"success","is_error":false,"total_cost_usd":0.31,"result":"{}","structured_output":{"summary":"Stand-in answer: the layer stage's feature angle raised so layers carry round the runner corners.","layersOnly":true,"changes":[{"kind":"override","file":"system/snappyHexMeshDict","path":"addLayersControls/featureAngle","value":"100","why":"layers round the corners"},{"kind":"override","file":"system/controlDict","path":"endTime","value":"5","why":"not a mesh file"}]}}
JSON
