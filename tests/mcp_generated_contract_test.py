"""Exercise the CLI-only schema and tool-reference generators."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
CLI = Path(sys.argv[1]).resolve()
MCP = Path("docs/api/mcp-2026-07-28.json")
REFERENCE = Path("docs/api/tool-reference-v1.json")
DESKTOP = Path("docs/api/mcp-native-2026-07-28.json")


def generate(script, root, *flags, success=True):
    process = subprocess.run(
        [sys.executable, ROOT / "scripts" / script, "--cli", CLI, "--root", root, *flags],
        capture_output=True, timeout=60, text=True,
    )
    assert (process.returncode == 0) == success, (process.stdout, process.stderr)
    return process


def main(root):
    (root / "docs/api").mkdir(parents=True)
    native_sentinel = b"desktop artifact belongs to the desktop generator\n"
    (root / DESKTOP).write_bytes(native_sentinel)
    api = "generate-api-schemas.py"
    reference = "generate-tool-reference.py"
    generate(api, root, "--cli-only")
    generate(reference, root)
    generate(api, root, "--cli-only", "--check")
    generate(reference, root, "--check")
    assert (root / DESKTOP).read_bytes() == native_sentinel
    for artifact in (MCP, REFERENCE, Path("docs/TOOL_REFERENCE.md")):
        assert (root / artifact).read_bytes() == (ROOT / artifact).read_bytes(), artifact

    mcp = json.loads((root / MCP).read_bytes())
    machine_reference = json.loads((root / REFERENCE).read_bytes())
    assert machine_reference["mcpTools"] == mcp["tools"]
    assert machine_reference["mcpBindingExceptions"] == mcp["bindingExceptions"]

    session = json.loads((root / "docs/api/headless-session-v1.json").read_bytes())
    session_entries = {entry["name"]: entry["parameters"]
                       for entry in session["operations"] + session["inspection"]["queries"]
                       + session["transactions"]["operations"]}
    nested_queries = {
        schema["properties"]["query"]["const"]
        for schema in session_entries["transaction.inspect"]["properties"]["request"]["oneOf"]
    }
    native_tools = {tool["name"] for tool in json.loads((ROOT / DESKTOP).read_bytes())["tools"]}
    for tool in mcp["tools"]:
        name = tool["name"]
        bindings = tool["_meta"]["sketchyup.org/contract"]["bindings"]
        assert ("transaction.inspect" in bindings) == (name in nested_queries), name
        assert ("native-inspection-mcp" in bindings) == (name in native_tools), name
        shared_parameters = {key: value for key, value in tool["inputSchema"].items()
                             if key != "examples"}
        assert shared_parameters == session_entries.pop(name), name
        assert "outputSchema" not in shared_parameters
    assert not session_entries

    # A changed MCP artifact fails check mode without overwriting the drifted bytes.
    mcp["tools"][0]["description"] = "Drifted description"
    drifted = json.dumps(mcp).encode()
    (root / MCP).write_bytes(drifted)
    failure = generate(api, root, "--cli-only", "--check", success=False)
    assert str(MCP) in failure.stderr and (root / MCP).read_bytes() == drifted
    (root / REFERENCE).unlink()
    failure = generate(reference, root, "--check", success=False)
    assert str(REFERENCE) in failure.stderr and not (root / REFERENCE).exists()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="sketchyup-contract-generator-") as temporary:
        main(Path(temporary))
