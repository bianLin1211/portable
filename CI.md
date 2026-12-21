# Portable library CI gate

This file describes the **R12.4 candidate gate** in [portable-ci.yml](../.github/workflows/portable-ci.yml).
The repository snapshot available when the gate was written has no `.git` metadata or configured remote. The workflow and local gate are implemented and locally exercised, but the hosted workflow and required-check enforcement have **not** been observed on a hosting service. R12.4 therefore remains unchecked in [C_MIGRATION_BACKLOG.md](../C_MIGRATION_BACKLOG.md).

## Jobs

| Job | Runner | What must pass |
| --- | --- | --- |
| `source-policy` | `ubuntu-latest`, Python 3.12 | Complete CMake library/validator/CTest inventory; **35 library sources, 36 public headers and 63 validators**; Round103 adds the C ABI wrapper and header but still registers 63 static and 59 shared tests. Library includes must be standard C++ or `vibra/*`, except the documented `Windows.h`/`time.h` boundary in `platform_clock.cpp`. Rejects linker directives and extra dependencies on `vibra_portable`. Writes `source-policy.json`. |
| `windows-msvc` | `windows-latest`, Python 3.12 | Fresh Visual Studio 17 2022 x64 Release builds of both linkages. Compiles the library **and all validators** with `/W4 /WX /permissive- /EHsc`. Static must report 100%, zero failures, **63 tests**; shared must report 100%, zero failures, **59 tests**. Writes logs and `summary.json`. |
| `linux-gcc-static` | `ubuntu-latest` | GCC Release static build; complete CTest with `--output-on-failure --timeout 180 --no-tests=error`; JUnit report must contain exactly **63** named passing cases with no failure, error, or skipped case. |
| `linux-gcc-shared` | `ubuntu-latest` | Same checks for the shared library with exactly **59** named passing cases. |

The workflow runs on `push`, `pull_request`, and `workflow_dispatch`, requests only `contents: read`, cancels superseded runs for the same ref, and retains source-policy, MSVC matrix, and GCC JUnit evidence as artifacts for seven days. The Linux jobs do not publish a package and do not run QEMU or native-Windows gold captures; those remain R12.5/R12.6 work.

The source inventory is deliberately a fail-closed snapshot: adding or removing a library source, public header, validator, or test requires updating the corresponding constants in [ci_gate.py](tools/ci_gate.py) and the expectations in the workflow. A mismatch is a CI failure, not a silently smaller regression suite.

## Local reproduction

From the workspace root on Windows:

```powershell
python -X utf8 portable\tools\ci_gate.py selftest
python -X utf8 portable\tools\ci_gate.py source-policy --json ci-source-policy.json
python -X utf8 portable\tools\ci_gate.py windows-msvc `
  --cmake 'D:\softWare\VSBuildTools2022\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' `
  --output unified\explore\c_round71\matrix
```

`--output` must name a new directory so stale build products cannot satisfy the gate. The default is one MSBuild node (`--jobs 1`); this host showed a silent parallel-node exit, and serial execution produced the actionable compiler diagnostic described below. Hosted CI uses the same default. The gate exits 0 only if source policy passes and both fresh builds report the exact expected CTest count with no failures. A failed command is recorded with its exit code and logs and makes the gate exit 1; an existing output directory or unavailable CMake/CTest exits 2.

The GCC JUnit assertion can be exercised without GCC using the standard-library checker:

```powershell
python -B portable\tools\check_ctest_junit.py --junit ci-junit.xml --expected 63
```

It requires a `testsuite` root with the requested number of unique, named, actually running `testcase` entries, zero failures/errors/disabled/skipped counts, and no failed, errored, or skipped child. CTest's JUnit writer omits the `errors` attribute; the checker treats that omission as zero errors, but still requires the `tests` and `failures` counters and fails closed on nonzero `disabled` or `skipped` counts.

## Local evidence and observed failures

The **Round68 archive** is in `unified/explore/c_round70/`; its measured 59 / 56 counts and failing directories are historical. It is local verification, not a substitute for a hosted CI run. Round69 evidence is recorded in the section following this archive.

- `selftest.log`: gate propagates a stage exit code 7 as failure and accepts the successful stage; malformed, duplicate, and contradictory CTest summaries are rejected.
- `junit-selftest/result.log`: JUnit checker accepts a CTest-shaped fixture without an `errors` attribute and rejects wrong count, failed case, skipped case, duplicate name, non-running status, missing counter, and malformed XML; all eight expected exit codes were observed.
- `source-policy.json`: actual source/header/validator/test counts and include inventory.
- `matrix-parallel-failed/`: first attempt with two MSBuild nodes exited 1 during the static build without a compiler diagnostic; the gate failed closed.
- `matrix-noeh-failed/`: serial strict build caught missing exception-unwind semantics (`C4530`) in three allocator-backed sources; the gate failed closed until `/EHsc` was added to the strict compile flags.
- `matrix-warnings-failed/`: serial strict build then caught eight warnings in four existing test programs (`C4189`, `C4701`, `C4456`). The gate refused to pass. Unused test locals were removed, four expected values were value-initialized before checked parsing, and a shadowing boundary-frame local was renamed without changing any assertion or numeric input.
- `matrix/`: final serial strict run and `summary.json`. See the linked README section for measured counts, duration, and hashes.
- `ctest-junit-static.xml`, `ctest-junit-shared.xml`: actual JUnit reports produced by rerunning the final static and shared Windows CTest trees with absolute output paths. The checker returned 0 for both and reported `tests=59 failures=0 errors=0 disabled=0 skipped=0` and `tests=56 failures=0 errors=0 disabled=0 skipped=0`.

The **Round68 archived** local run exited 0. All seven recorded stages exited 0: static configure/build/CTest in 4.962/176.139/6.222 seconds and shared configure/build/CTest in 5.071/177.075/5.706 seconds, plus 0.031 seconds for the CMake version query. Both complete build logs contain zero compiler, linker, or MSBuild diagnostics under `/W4 /WX`; the CTest summaries are `100% tests passed, 0 tests failed out of 59` and `100% tests passed, 0 tests failed out of 56`. The four validator edits were test hygiene only: [validate_default_stream.cpp](tests/validate_default_stream.cpp#L147) removed one unused local, [validate_engine_clock.cpp](tests/validate_engine_clock.cpp#L59-L63) removed two unused locals near the clock counters, [validate_f1x_engine_stream.cpp](tests/validate_f1x_engine_stream.cpp#L75) initialized four checked-parse outputs, and [validate_frame.cpp](tests/validate_frame.cpp#L133) renamed a shadowing local. The library sources and numeric assertions were not changed.

Exercising the checker on actual CTest output caught two integration mistakes before handoff. First, CTest resolves a relative `--output-junit` path beneath `--test-dir`, so the workflow now passes the absolute `${{ github.workspace }}/junit.xml`; the earlier local rerun left its reports under the build tree and was not accepted as evidence. Second, the first checker assumed an `errors` attribute that CTest does not emit. The checker now accepts that omission as zero but rejects missing tests/failures, nonzero skipped/disabled, duplicate names, and non-running case status. Both corrected actual reports passed as recorded above; this verifies the XML consumer on Windows-generated CTest JUnit only, not an Ubuntu GCC run.

| Round68 archived evidence in `unified/explore/c_round70/` | Bytes | SHA-256 |
| --- | ---: | --- |
| `matrix/summary.json` | 5,843 | `5233702eb05bc7a8f210520751331556167709785572e51f1fc38f922c51f583` |
| `matrix/source-policy.json` | 1,901 | `82a7a0bbade142280aa7dbc98c01cd438ac7e8bc2e49224568040eb1b02542e0` |
| `matrix-driver.log` | 1,368 | `22e83f00095daabe4da281e1871b4ade9e741392b8f7270d55dc80ebc149c64a` |
| `matrix/logs/static-build.log` | 15,365 | `7cf442612c975fa97b53bcb16551211164ccd8e3ba07c0aa7ee4dcceae5404a6` |
| `matrix/logs/static-ctest.log` | 7,884 | `0b27f451f3f7b47a7f241c2b3e2c85b08540fb49a45342a386d8bbf77b15e6a8` |
| `matrix/logs/shared-build.log` | 15,553 | `e2187d081774084f17c01d5a9434974d79c035451fd6bef16d91a523dcdafe4d` |
| `matrix/logs/shared-ctest.log` | 7,487 | `7f8003db003efa378a494f532341429919484b041e10ce8eb515715d5404ea60` |
| `selftest.log` | 352 | `505cff3950a6cd62394a78d206da710a26bea123b3bd7ba21fda438763789874` |
| `junit-selftest/result.log` | 1,160 | `00c4a74ac89d497ab6e19e772597da1506c192fa4f81a01ea594a07d87a4379c` |
| `ctest-junit-static.xml` | 30,078 | `d2d99bc25e3576f83b1e112feb09f50c1af953f009a152de41eae682246f7810` |
| `ctest-junit-shared.xml` | 27,683 | `b5c0f18a9ce77a1606c25ecf849f8fe35f37b98d4ad46cc7229d51f3f2edc4ae` |
| `ctest-junit-static.log` | 16,018 | `089cac672ce9294b407580d74e4c5c9e5d31c7d9655848d49b785764f3f717d8` |
| `ctest-junit-shared.log` | 15,212 | `9096928f18cddee0adf3079149128a44b306deeed8bc224c0124350c4763d51f` |

The workflow YAML is parsed as YAML locally. The Ubuntu jobs are configuration only until a real hosted run executes them; no local GCC, Docker, or remote repository is available in this workspace.

<a id="round69-ci"></a>

## Round69 historical evidence (60 static / 57 shared)

Round69 added the engineering concurrency validator and contract. It added **no library source**, changed no library algorithm, and did not add a native numerical leaf. At that time the source policy output was `CI_SOURCE_POLICY_OK sources=34 headers=35 validators=60 tests=60`; its manifest SHA-256 was `e28ecad7eb8687003276253ac7b0e9d294642ad2a3e0c2f7cb1de268cfbd0077`. The `selftest` printed `CI_GATE_SELFTEST_OK success=0 failure=7 invalid_summaries_rejected=true`. These are local checks, not hosted jobs. The counts and artifacts in this section are historical; the current Round71 evidence follows below.

After the shared expectation and constants were updated, `windows-msvc` was run with `--jobs 1` into the fresh directory `unified/explore/c_round70/matrix_concurrency69`. It exited 0 and printed both `CI_MATRIX_OK` markers followed by `CI_GATE_PASS exit_code=0`. Both complete build logs have zero compiler warnings, fatal errors, linker errors, or MSBuild error/warning summaries under `/W4 /WX /permissive- /EHsc`.

| Stage | static (OFF) | shared (ON) |
| --- | ---: | ---: |
| Configure | 9.055 s | 9.173 s |
| Build | 174.474 s | 174.072 s |
| Full CTest | 6.126 s, **60/60**, zero failed | 5.456 s, **57/57**, zero failed |

The CMake version query took 0.033 s. `summary.json` records `passed: true`, 100 percent for both linkages, `expected_tests` and `total` equal to 60 and 57, and every recorded stage exit code 0. The shared registration excludes only the three allocator-override fault-injection validators that are registered in the static build; the concurrency validator runs in both. This local run replaces the earlier Round68 timing/count table only as current evidence; the Round68 archive remains historical provenance.

After the matrix finished, CTest was invoked on each gate-produced tree with an absolute `--output-junit` path, then the unchanged standard-library checker was run with the actual expected count. Both CTest reruns exited 0 and both checks exited 0:

- Static: `CI_JUNIT_OK tests=60 failures=0 errors=0 disabled=0 skipped=0`; CTest reported 100 percent and `0 tests failed out of 60` in 6.10 s. The regenerated log is 16,318 B with SHA-256 `2d4ef78b3fa09fc118cbb356c0b16e2f856bfc2115fe37d7bed2883cda9a2f5d`; the XML is 30,457 B with SHA-256 `559d8ce30683a72ee6dde6ae2f30feee49b0f8a8acefc009e3c721bb1668b1ec`.
- Shared: `CI_JUNIT_OK tests=57 failures=0 errors=0 disabled=0 skipped=0`; CTest reported 100 percent and `0 tests failed out of 57` in 5.43 s. The regenerated log is 15,512 B with SHA-256 `9f0ca0f0bb8dece4fd3363e3c8c7a0d22aa89503c8db25b95d8c0308e3798b4e`. The XML is 28,063 B with SHA-256 `c3cab66fd179c47e5ac394434e7055dd6f7175103f163a5768611c711b1993cf`.

| Round69 local evidence | Bytes | SHA-256 |
| --- | ---: | --- |
| `../ci_gate_concurrency69_matrix.log` (UTF-16LE) | 1,396 | `7437c8d374f04462d7a5d697bc5b9c023fd8f64f9c9d0aea1ccd6fa2a5a25983` |
| `matrix_concurrency69/summary.json` | 5,927 | `47aa13238e1dda7a7c16057de408711fa32799bd84d3b40a1294709b8553bfa0` |
| `matrix_concurrency69/source-policy.json` | 1,901 | `f5840f0286c90c9e6935d0b047feec2627e88646af6c3f5650f5bad8b0a89972` |
| `matrix_concurrency69/logs/static-build.log` | 16,482 | `3434f9137ee74d11744f50d4d52433ee13aa9416deeb8e31b6675c4a53381626` |
| `matrix_concurrency69/logs/static-ctest.log` | 8,032 | `6e366328450ce17d143528792b5fddd0ea7b1195f3289f3878529842af2c2ada` |
| `matrix_concurrency69/logs/shared-build.log` | 16,698 | `bde52adbeaf2f3f8b86eaab9c17a4590e2ee620639b9a95b37be7ff2f336b90c` |
| `matrix_concurrency69/logs/shared-ctest.log` | 7,635 | `d4a1a29c5dd9908fe24b4b85320697396ba7a86bd5f8616f5aa27a17904a85e4` |
| `ctest-junit-concurrency69-static.xml` | 30,457 | `559d8ce30683a72ee6dde6ae2f30feee49b0f8a8acefc009e3c721bb1668b1ec` |
| `ctest-junit-concurrency69-shared.xml` | 28,063 | `c3cab66fd179c47e5ac394434e7055dd6f7175103f163a5768611c711b1993cf` |

At the Round69 checkpoint the workflow and local gate expected 60 static and 57 shared cases. The Linux GCC jobs and the hosted Windows job still had **no observed execution**, and there was no branch-protection configuration to verify. R12.4 therefore remained `[ ]`; that local pass was not hosted enforcement or proof that all four Linux/MSVC checks passed. R09.1/R09.2 were separate completed engineering items and did not change R12.4 status.

<a id="round71-ci"></a>

## Round71 historical evidence (61 static / 57 shared)

Round71 adds only an engineering allocation-failure validator and safety documentation; it adds no library source, algorithm or native numerical leaf. The current policy is `CI_SOURCE_POLICY_OK sources=34 headers=35 validators=61 tests=61 manifest=64de0f7c5b0e298d60ff7258058f0509a1696f9613ad412e04728633b4c3e1df`. The Python `selftest` exited 0 with `CI_GATE_SELFTEST_OK success=0 failure=7 invalid_summaries_rejected=true`; its rerun log is `unified/explore/c_round71/ci_gate_selftest.log` (352 B, SHA-256 `96c065c2636aa319a52095f2b503784dab7057e0448948dc736b38e4084c2e84`). Both are local checks, not hosted jobs. The gate source and workflow were updated to static **61** and shared **57**: the allocation-recovery injector is registered only in static MSVC builds, like the three existing allocator-override validators. The current `ci_gate.py` is 15,755 B (SHA-256 `2f06c62589a8ff87bcf6665cac9859133f651980640249d3b8a64aa5193388cc`); the current workflow is 3,053 B (`4f06e8e3d72ffde6a75b4893178e48890365157711117b48fc6029361f888faa`). The JUnit checker is unchanged at 2,810 B (`6178fc4c6e5c214d9767506d5abdc661c14581245144d0a2e2b0cef86c490b28`).

`windows-msvc --jobs 1` ran into the fresh `unified/explore/c_round71/matrix` directory and exited 0, with both `CI_MATRIX_OK` lines and `CI_GATE_PASS exit_code=0`. Under `/W4 /WX /permissive- /EHsc` both build logs have zero compiler/linker diagnostic lines. The command itself was `cmake --build ... --parallel 1`; this is another local matrix, not a hosted run.

| Stage | static (OFF) | shared (ON) |
| --- | ---: | ---: |
| Configure | 14.766 s | 9.351 s |
| Build | 205.988 s | 183.017 s |
| Full CTest | 10.205 s, **61/61**, zero failed | 5.841 s, **57/57**, zero failed |

The CMake version query took 0.055 s. `summary.json` records `passed: true`, 100 percent in both linkages, `expected_tests == total` for 61 and 57, and every stage exit code 0. Afterward CTest was rerun on each gate build with an absolute `--output-junit` path; the standard-library checker ran with the actual expected counts and returned 0 for both:

- Static: `CI_JUNIT_OK tests=61 failures=0 errors=0 disabled=0 skipped=0`; the new XML is 30,839 B with SHA-256 `fe6de9494d13b20f8cbf15ce007b8735b03eb9a499c4314cc12d5ad41c4db181`. The rerun log is 16,504 B with SHA-256 `68352799f5fa676b9c4ee1f3d7d7c5994f9a9bafdea3796659c5a91b17e8a18c`.
- Shared: `CI_JUNIT_OK tests=57 failures=0 errors=0 disabled=0 skipped=0`; the new XML is 28,064 B with SHA-256 `a49bb4a5b7385da77b0f231082272c0245f056e9690209f834a6c5a048f9990d`. The rerun log is 15,456 B with SHA-256 `181bb4795e5ae0506e59d1baa41f6b0b247a96586cd2241259590068f5d1e286`.

| Round71 local evidence (under `unified/explore/`) | Bytes | SHA-256 |
| --- | ---: | --- |
| `ci_gate_allocation71_matrix.log` (UTF-16LE) | 1,372 | `2cc22e62c7d051f4c3398fc9d52c5e2530a01d41de42a69efce522610942e23c` |
| `c_round71/matrix/summary.json` | 5,845 | `04dd2ac688482468f6edd4fc8818256e1eca9bfd4d2ee29811c1a81398188e23` |
| `c_round71/junit-static.xml` | 30,839 | `fe6de9494d13b20f8cbf15ce007b8735b03eb9a499c4314cc12d5ad41c4db181` |
| `c_round71/junit-shared.xml` | 28,064 | `a49bb4a5b7385da77b0f231082272c0245f056e9690209f834a6c5a048f9990d` |
| `c_round71/junit-static-check.log` (UTF-16LE) | 128 | `1f55f614bd89f33733ea33bfbe6b4027e8f1c1c229d42c0e01f54e8ecac44438` |
| `c_round71/junit-shared-check.log` (UTF-16LE) | 128 | `59642c072905e1213d65a218635e6ae021b15012c44c628d358c1d2bfa4ecbc0` |

The workflow's Linux GCC static/shared jobs and hosted Windows job still have **no observed execution**. There is no remote or branch-protection configuration to demonstrate that failures block merges. R12.4 remains `[ ]`; this is local Windows evidence only. The separate R09.4 engineering item increments C group completion to 7/83, but does not change R12.4 status.

## Round72 historical local evidence (62 static / 58 shared)

`windows-msvc --jobs 1` exited 0 into `unified/explore/c_round71/matrix_lifecycle72`: `CI_MATRIX_OK linkage=static ctest=62/62 warnings_as_errors=true`, `CI_MATRIX_OK linkage=shared ctest=58/58 warnings_as_errors=true`, `CI_GATE_PASS exit_code=0`. Stage times: static configure/build/CTest 11.254/234.839/6.469 s; shared 9.265/184.367/5.875 s; CMake version 0.035 s. `summary.json` is 5,916 B SHA-256 `c074522c8a3899f4435cdee8a7f6539a9c61cc96bf52917beb795cf55bfcc21e`; driver log 1,394 B SHA-256 `e171c5e2fbb96ad2fe23dacb4aee4172231c0fe5c24320e3b763718ca364be74`. New `lifecycle_limits` runs in both linkages. Round71 QEMU logs and JUnit reports remain historical and are not re-labelled. Hosted jobs and branch protection remain unobserved; R12.4 is still `[ ]`. The previous Round71 section is historical.

## Round98 current local evidence (63 static / 59 shared)

Round98 adds only `validate_object_lifecycle` plus explicit default special-member declarations on four public classes; it adds no library source, algorithm or native numerical leaf. The fresh `windows-msvc --jobs 1` run exited 0 into `unified/explore/c_round98/matrix`: `CI_MATRIX_OK linkage=static ctest=63/63 warnings_as_errors=true`, `CI_MATRIX_OK linkage=shared ctest=59/59 warnings_as_errors=true`, `CI_GATE_PASS exit_code=0`. Static and shared both compile and run the new ordinary validator. The four allocation-override validators remain static-only for the reason documented above.

| Stage | Static | Shared |
|---|---:|---:|
| Configure | 18.340 s | 10.422 s |
| Serial Release build | 308.393 s | 179.859 s |
| CTest | 8.051 s | 5.392 s |
| Result | 63/63, zero failures | 59/59, zero failures |

CMake version query took 0.038 s. Both build logs contain zero compiler/linker diagnostics. `summary.json` is 5,844 B, SHA-256 `645f69542dd27189a53e67682a470979d7203b2b0bdd8c337618801892adeedb`; the driver log is 1,370 B, SHA-256 `d316dcaf06fac048040cd10d3944f5ee8db961f8bf8f34a569c11f3286fb0cbd`. Re-running CTest on both gate trees with absolute `--output-junit` and passing the reports to `check_ctest_junit.py` exited 0 for both; the reports and checks are kept under `unified/explore/c_round98/`.

| Evidence | Bytes | SHA-256 |
|---|---:|---|
| `ci_gate_selftest.log` | 352 | `8b6c13bac3390ec1e9308316552ec2700a993e8e316477ce89aaee046165b831` |
| `ci_gate_source_policy.log` | 282 | `89e4b3f6cac233cad96522fb9a7984a7fd68c9ec10b9476aae8111658ba24c96` |
| `source_policy.json` | 1,901 | `bcf2d12c8eb315dde7b1dbc8e5ac84be7c066f4ad1fbb8d07df3c2c71a542915` |
| `junit-static.xml` | 31,511 | `3354d3c8d13df11c92514f5061357dcab631d3fafa17a3486c4d8bda54572630` |
| `junit-shared.xml` | 28,737 | `229267fd03dee2ccd6b913de7a77a6815daba66b02d587b6f61049304f28436c` |
| `junit-static-check.log` | 128 | `39f2bad1153fa1991b5fbc51176c577445e126fa964cc603719e972953140cf1` |
| `junit-shared-check.log` | 128 | `b7a1a6fb6d459e02579448a4d047343781a0fda48550e1d44d0d30521e0ef4` |

The source policy passes with **34 library sources, 35 public headers, 63 validators and 63 static tests** (59 shared). The hosted Windows/Linux jobs and required-check enforcement remain **unobserved**. This section is local Windows MSVC evidence only; R12.4 stays `[ ]`, while the independent R08.3 lifecycle item is accepted locally in [OBJECT_LIFECYCLE.md](OBJECT_LIFECYCLE.md) (C group 12/83, 71 open).

## Enabling the merge gate on the hosting service

Merely committing this workflow does not block a merge. A repository administrator must push a branch containing the workflow, run it once on the hosting service, inspect all four required jobs, and then enable branch protection/rules for the release branch with these required status checks:

- `source-policy`
- `windows-msvc`
- `linux-gcc-static`
- `linux-gcc-shared`

Also require the branch to be up to date before merging and disallow bypass for the release branch. Hosted logs and the branch-protection configuration are the missing acceptance evidence for R12.4. Do not mark R12.4 complete based only on this document or local logs.
