# scp-transfer Unit Tests

C++ gtest suite for `scp-transfer` script using real system `busctl` and `scp` commands.

## Build & Run

**Clean build directory:**
```bash
rm -rf build
```

**Build:**
```bash
meson setup -Dtests=enabled build
ninja -C build test/scp-transfer/scp_transfer_test
```

**Run:**
```bash
meson test -C build scp_transfer_test
```

**Verbose output:**
```bash
meson test -C build scp_transfer_test --verbose
```

**Run specific test:**
```bash
./build/test/scp-transfer/scp_transfer_test --gtest_filter=ScpTransferTest.MissingArgsFileInvalid
```

## Test Coverage

19 tests total:
- **Input validation (12)**: Missing args file, relative paths, invalid filenames, empty fields, directory traversal, control characters
- **Args parsing (1)**: Duplicate keys handling
- **Script flow (1)**: Cleanup behavior on failure
- **Error classification (5)**: Network failures, authentication failures, DNS failures, missing files, generic failures

Each test includes use case descriptions explaining what scenario is being validated.

## How It Works

Tests execute the script with real commands, verify exit codes, file operations, and log contents. Network failure tests use `127.0.0.1` (connection refused) for fast failures instead of unreachable IPs to avoid TCP SYN timeout delays. DNS failure tests use invalid hostnames for quick resolution failures. Test timeout set to 30s.

## Adding Tests

```cpp
/** @brief Test your scenario
 *  Use case: Describe what scenario this test validates
 */
TEST_F(ScpTransferTest, YourTest) {
    resetTestState();
    writeArgs(UNREACHABLE_IP, TEST_USER, TEST_SOURCE, targetPath(TEST_DEST));
    runScript(0);
    EXPECT_TRUE(fs::exists(logFile));
    assertLogContains("connection timed out");
}
```

**Note**: Use test constants (`TEST_SERVER`, `TEST_USER`, `TEST_SOURCE`, `TEST_DEST`, `UNREACHABLE_IP`) and helper methods (`targetPath()`, `testValidationFailure()`, `assertLogContains()`, `assertLogContainsAny()`) for consistency.
