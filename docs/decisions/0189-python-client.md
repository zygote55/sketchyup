# 0189 — Python client versioning and distribution

**Status. Accepted for R157 and R132.** Applies to the file client for the
compact Inspect and Automate profiles defined in
[ADR 0185](0185-mcp-authorization.md) and [ADR 0186](0186-compact-modeling.md).

## Package and compatibility

The distribution name is `sketchyup-client`, imported as `sketchyup_client`.
The first supported client API is 1.0.0. Its SemVer version is independent of
the SketchyUp CLI release and the MCP protocol date. A client patch fixes
behavior within its declared contract. A client minor adds compatible public
features, including optional support for additive compact operations. A client
major may change its public API or drop a previously supported Python or compact
contract. A breaking compact contract requires a new advertised contract
version. A client can add support in a minor release if it continues to support
its previous contract with the same public behavior.

The initial compatibility target is the SketchyUp 1.10 compact v1 file
interface over MCP `2026-07-28`. Send that protocol and empty client
capabilities in request metadata. Before dispatch, verify `server/discover`,
the complete `tools/list` projection and `model.summary` for the requested
profile and launch grants. When discovery advertises an integer
`compactVersion`, require a supported compact schema major. For compact v1 servers without a
separate version field, require the negotiated protocol and the compact catalog
and summary contract. Check that the selected operations are present before
using them. The CLI build string is diagnostic. Compatibility does not depend
on a matching CLI patch number. Reject an incompatible handshake, incomplete
catalog, wrong profile, or missing required grant or operation. Discovery
adds no authority and cannot switch to another profile or legacy route.
The executable validates tool inputs, target ownership, revisions and publication.

## Runtime and distribution

Support CPython 3.10 and later on Linux with the local SketchyUp CLI. The client
uses only the Python standard library at runtime. Ship the importable package
and runnable example in release source archives and Arch packaging. Put the
package on the interpreter's import path and install the example as a separate
file. The example takes an executable and model as inputs and uses the
installed package. An optional future PyPI release requires maintainer approval
for the namespace, artifacts and publishing credentials. The initial
distribution uses the source archive and Arch package.

Document deprecations in the client release notes. Deprecate public members in
a minor release and retain them through that major line. Document supported CLI
contract and Python combinations with each release. Breaking server behavior
under an existing advertised version is a compatibility defect.

## Offline CI

Run the standard-library test suite on Python 3.10 and the newest supported
stable CPython in the Linux release matrix. Replay against the matching release
CLI from installed files in a temporary prefix outside the checkout. Use a
local fixture, a temporary outcome store and output copy, plus an offline fake
process for version and grant mismatches and injected failures. Import from the
installed package or its explicit import path. The test requires neither a
package index nor a provider or Blender. Verify launch paths containing spaces,
the original source bytes, explicit publication and save, and recovery with the
original durable identity.
