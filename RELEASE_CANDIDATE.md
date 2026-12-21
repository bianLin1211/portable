# Round78 release-package candidate (R12.6, not accepted)

Round86 adds the auditable platform/feature summary in
[SUPPORT_MATRIX.md](SUPPORT_MATRIX.md). It is a candidate package input; it
does not supply the missing project license or clean-environment verification.

This is a local Windows x64 static release-package smoke test, not a completed
release or acceptance of R12.6. The archive was made from the installed tree
produced from the current source in Round71; the post-extraction consumer is
the R08.7 example.

## Artifact and replay

- Static archive: `unified/explore/c_round77/vibra_portable-0.1.0-windows-x64-static.zip`
  — **535,387 bytes**, SHA-256
  **`0094c95ec1f525d5c0f37e3775b75a1d6143ed645d2e30c26d2de1716709d62e`**.
  It contains the static Windows x64 installation: public headers, archive,
  and CMake package files for `vibra_portable` version 0.1.0.
- Shared archive (Round80): `unified/explore/c_round77/vibra_portable-0.1.0-windows-x64-shared.zip`
  — **99,929 bytes**, SHA-256
  **`7b1b1779abcfbf938432e059e45192be49503866d25aab7251ca59e11c6f1b6a`**.
  It contains public headers, the Windows DLL and import library, and CMake
  package files from the prior verified shared installation tree.
- Extracted into a new `unified/explore/c_round77/extract` directory. An
  independent CMake consumer configured with that extracted prefix, built in
  `consumer-build/Release`, and ran `vibra_default_stream_example.exe`; the
  configure, build, and run exit codes were all 0. The run ended with
  `DEFAULT_STREAM_EXAMPLE_OK frames=12` and the same spectral sample as the
  installation test.
- Logs under `unified/explore/c_round77/` (SHA-256):
  `configure.log` `050564fa6201611d86ab3e1e2a499fd0c7d150e8833ad9ce952833f75f5d7d1f`;
  `build.log` `bedc3c8366569764bda5c955d525db62e62189feecde972aa6da3470cc44eaa1`;
  `run.log` `e26f7d8dad3af351a4afa2d8443c321fae7defb018da9e93edab28832bd339e8`.

The shared archive was extracted into a separate new
`unified/explore/c_round77/extract_shared` directory. The same external
consumer was configured and built against that extracted prefix, then run
with only the extracted `bin` prepended to `PATH`; configure, build, and run
exit codes were all 0 and the output ended identically with
`DEFAULT_STREAM_EXAMPLE_OK frames=12`. Logs in the same evidence directory:
`shared-configure.log` `3d19ed3fc554e1cfd0f4d5900346336efee2628a6e1cb52ea5265383af25b291`;
`shared-build.log` `099b29304f6c0ad88111456380bda74aa73369b35b85493dff3890eb055a131b`;
`shared-run.log` `e26f7d8dad3af351a4afa2d8443c321fae7defb018da9e93edab28832bd339e8`.

These runs verify that each archive can be extracted and consumed outside
the original installation directory on this host. They do not verify
clean-machine/container isolation, a license notice, a complete version/support
matrix, reproducible archive bytes, or cryptographic signing. The archive
format and timestamps of the original archives are not claimed reproducible.
R12.6 stays `[ ]`; C-group completion remains 11/83 with 72 open items.

## Round81 deterministic archive containers

Two additional candidates wrap the same installed trees with sorted member
paths, fixed 1980-01-01 UTC timestamps, regular-file mode 0644, and no stored
absolute paths. Rebuilding each archive from its tree produced the same hash:

- `vibra_portable-0.1.0-windows-x64-static-reproducible.zip`: **535,291 B**,
  SHA-256 `e8ee922f93ca470e3b165bc42359822ee46edd5b6393817d670b28975646f0d7`.
- `vibra_portable-0.1.0-windows-x64-shared-reproducible.zip`: **99,833 B**,
  SHA-256 `5ff102ab7902f367574f5a36241d00bf09750d1f53f20c6c5a3d2e01de3b0fac`.

Both deterministic archives passed CRC verification, contained no duplicate or
absolute/parent-traversal member names, and extracted into fresh directories
whose regular-file names and byte contents were identical to their source
trees (static: 40 files/1,891,969 B; shared: 41 files/252,463 B).
This demonstrates deterministic ZIP container generation from an unchanged
input tree, not deterministic rebuild/install of the binaries from source in a
clean environment. The original round78/80 archives and their extraction tests
remain separate evidence; R12.6 still needs clean-machine/container
verification, license and complete support-matrix packaging, and protected
release publication.

Round83: `SHA256SUMS.reproducible.txt` in the same evidence directory records
both deterministic archive hashes in checksum-file form. The extracted
`verified_static` and `verified_shared` trees were each used as the sole
`CMAKE_PREFIX_PATH` for a fresh external consumer configure/build and run;
all six steps exited 0 and each output ended `DEFAULT_STREAM_EXAMPLE_OK
frames=12` (shared run used only its extracted `bin` on `PATH`). Thus the
deterministic containers themselves are also smoke-tested after extraction.
This remains same-host Windows verification; no license text, complete
support/compatibility matrix, clean isolation, or hosted release gate is
claimed. Round84 license inventory found third-party/vendor notices under the
native SDK, OpenCV package, Ghidra tooling and unrelated install trees, but no
root or `portable/` license establishing terms for redistributing this
independent portable implementation. Those third-party licenses are not
relabelled as the portable package's license; resolving the project's own
redistribution terms remains an external R12.6 prerequisite.
