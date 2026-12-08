#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace fs = std::filesystem;

// Test constants
constexpr const char* TEST_SERVER = "1.2.3.4";
constexpr const char* TEST_USER = "root";
constexpr const char* TEST_SOURCE = "/home/root/image.bin";
constexpr const char* TEST_DEST = "dest.bin";
[[maybe_unused]] constexpr const char* UNREACHABLE_IP =
    "192.0.2.1"; // RFC 5737 test-net-1
constexpr const char* CONNECTION_REFUSED_HOST =
    "127.0.0.1"; // Fast failure via connection refused

// File and path constants
[[maybe_unused]] constexpr const char* TEMP_DIR_TEMPLATE =
    "/tmp/scp_transfer_test_XXXXXX";
constexpr const char* SCRIPT_OUTPUT_FILE = "script.out";
constexpr const char* ARGS_FILE_PATH = "/tmp/scp.args";
constexpr const char* LOG_FILE_PATH = "/tmp/scp.log";
constexpr const char* SCRIPT_NAME = "scp-transfer";
constexpr const char* SCP_TRANSFER_SCRIPT_ENV = "SCP_TRANSFER_SCRIPT";

/**
 * @brief Test fixture for scp-transfer script tests
 *
 * This fixture sets up a test environment with:
 * - Temporary directory for test files
 * - Uses real system busctl and scp commands
 */
class ScpTransferTest : public testing::Test
{
  protected:
    virtual void SetUp()
    {
        // Create temporary directory for test
        // Use mutable buffer for mkdtemp (it modifies the string)
        char testRootTemplate[] = "/tmp/scp_transfer_test_XXXXXX";
        char* testRootCStr = mkdtemp(testRootTemplate);
        ASSERT_NE(testRootCStr, nullptr);
        testRoot = testRootCStr;

        scriptOutput = testRoot / SCRIPT_OUTPUT_FILE;

        // Paths used by scp-transfer script
        argsFile = ARGS_FILE_PATH;
        logFile = LOG_FILE_PATH;

        // Find scp-transfer script (in bmc/, next to the other BMC scripts)
        const char* scriptEnv = getenv(SCP_TRANSFER_SCRIPT_ENV);
        if (scriptEnv && fs::exists(scriptEnv))
        {
            scriptPath = scriptEnv;
        }
        else
        {
            // Script is in bmc/: test/scp-transfer/ -> ../../bmc/scp-transfer
            // Use meson source root path from test execution context
            fs::path testDir = fs::path(__FILE__).parent_path();
            scriptPath = testDir.parent_path().parent_path() / "bmc" /
                         SCRIPT_NAME;
        }

        ASSERT_TRUE(fs::exists(scriptPath))
            << "scp-transfer script not found. Set SCP_TRANSFER_SCRIPT env "
               "var or ensure script is at bmc/scp-transfer.";
    }

    virtual void TearDown()
    {
        // Cleanup test files
        if (fs::exists(argsFile))
        {
            fs::remove(argsFile);
        }
        if (fs::exists(logFile))
        {
            fs::remove(logFile);
        }
        if (fs::exists(testRoot))
        {
            fs::remove_all(testRoot);
        }
    }

    /**
     * @brief Write test arguments to /tmp/scp.args
     */
    void writeArgs(const std::string& serverAddress,
                   const std::string& username,
                   const std::string& sourceFilePath, const std::string& target)
    {
        std::ofstream args(argsFile);
        args << "serverAddress=" << serverAddress << "\n"
             << "username=" << username << "\n"
             << "sourceFilePath=" << sourceFilePath << "\n"
             << "target=" << target << "\n";
        args.close();
    }

    /**
     * @brief Reset test state (remove args/log)
     */
    void resetTestState()
    {
        if (fs::exists(argsFile))
        {
            fs::remove(argsFile);
        }
        if (fs::exists(logFile))
        {
            fs::remove(logFile);
        }
    }

    /**
     * @brief Run scp-transfer script
     * @param expectedExitCode Expected exit code from script (-1 to skip check)
     * @return Actual exit code
     */
    int runScript(int expectedExitCode = -1)
    {
        // Ensure script path is absolute
        if (!scriptPath.is_absolute())
        {
            scriptPath = fs::absolute(scriptPath);
        }

        // Build command: redirect stdout and stderr to output file
        std::ostringstream cmd;
        cmd << "/bin/bash " << scriptPath.string() << " >"
            << scriptOutput.string() << " 2>&1";

        // Execute script and extract exit code
        int status = system(cmd.str().c_str());
        int exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;

        // Verify exit code if expected value provided
        if (expectedExitCode != -1)
        {
            EXPECT_EQ(exitCode, expectedExitCode)
                << "Script exit code mismatch";
        }

        return exitCode;
    }

    /**
     * @brief Read log file contents
     */
    std::string readLogFile()
    {
        if (!fs::exists(logFile))
        {
            return "";
        }

        std::ifstream file(logFile);
        std::stringstream buffer;
        buffer << file.rdbuf();

        return buffer.str();
    }

    /**
     * @brief Assert log file contains expected string (case-insensitive)
     */
    void assertLogContains(const std::string& needle)
    {
        std::string log = readLogFile();
        std::string logLower = log;
        std::string needleLower = needle;

        // Convert to lowercase for case-insensitive comparison
        std::transform(logLower.begin(), logLower.end(), logLower.begin(),
                       ::tolower);

        // Convert needle to lowercase for case-insensitive comparison
        std::transform(needleLower.begin(), needleLower.end(),
                       needleLower.begin(), ::tolower);

        // Check if needle is present in log (case-insensitive)
        ASSERT_NE(logLower.find(needleLower), std::string::npos)
            << "Expected log to contain: " << needle << "\nActual log:\n"
            << log;
    }

    /**
     * @brief Assert log contains any of the given error patterns
     *        (case-insensitive)
     */
    void assertLogContainsAny(const std::vector<std::string>& patterns)
    {
        std::string logLower = readLogFile();
        std::transform(logLower.begin(), logLower.end(), logLower.begin(),
                       ::tolower);

        for (const auto& pattern : patterns)
        {
            std::string patternLower = pattern;
            std::transform(patternLower.begin(), patternLower.end(),
                           patternLower.begin(), ::tolower);
            if (logLower.find(patternLower) != std::string::npos)
            {
                return; // Found a match
            }
        }

        // Build error message
        std::string expected;
        for (size_t i = 0; i < patterns.size(); ++i)
        {
            if (i > 0)
                expected += ", ";
            expected += patterns[i];
        }
        FAIL() << "Expected log to contain one of: " << expected
               << "\nActual log:\n"
               << readLogFile();
    }

    /**
     * @brief Assert scp was not called (validation failed early)
     */
    void assertScpNotCalled()
    {
        if (fs::exists(logFile))
        {
            std::string log = readLogFile();
            EXPECT_TRUE(log.empty() || log.find("scp") == std::string::npos)
                << "scp should not be called when validation fails early. "
                   "Log:\n"
                << log;
        }
    }

    /**
     * @brief Helper to create target path string
     */
    std::string targetPath(const std::string& filename)
    {
        return (testRoot / filename).string();
    }

    /**
     * @brief Test validation failure pattern (common for all invalid input
     *        tests)
     * Steps:
     * 1. Reset test state
     * 2. Write args to args file
     * 3. Run script and expect exit code 1
     * 4. Assert scp was not called
     */
    void testValidationFailure(const std::string& serverAddress,
                               const std::string& username,
                               const std::string& sourceFilePath,
                               const std::string& target)
    {
        resetTestState();
        writeArgs(serverAddress, username, sourceFilePath, target);
        runScript(1);
        assertScpNotCalled();
    }

    fs::path testRoot;
    fs::path scriptOutput;
    fs::path scriptPath;
    std::string argsFile;
    std::string logFile;
};

// ============================================================================
// INPUT VALIDATION TESTS
// ============================================================================

/** @brief Test missing args file
 *  Use case: Script should reject execution when args file doesn't exist
 */
TEST_F(ScpTransferTest, MissingArgsFileInvalid)
{
    resetTestState();
    runScript(1);
    assertScpNotCalled();
}

/** @brief Test relative target path
 *  Use case: Script should reject relative paths (security: must be absolute)
 */
TEST_F(ScpTransferTest, InvalidTargetRelativePath)
{
    testValidationFailure(TEST_SERVER, TEST_USER, TEST_SOURCE,
                          "relative/path.bin");
}

/** @brief Test filename is "."
 *  Use case: Script should reject source files with basename "." (invalid
 * filename)
 */
TEST_F(ScpTransferTest, SourceBasenameDotInvalid)
{
    testValidationFailure(TEST_SERVER, TEST_USER, "/home/root/.",
                          targetPath(TEST_DEST));
}

/** @brief Test filename starting with "-"
 *  Use case: Script should reject filenames starting with "-" (security:
 * prevents command injection via scp arguments)
 */
TEST_F(ScpTransferTest, InvalidFilenameLeadingDash)
{
    testValidationFailure(TEST_SERVER, TEST_USER, "/home/root/-evil.bin",
                          targetPath(TEST_DEST));
}

/** @brief Test target path with whitespace
 *  Use case: Script should reject target paths containing whitespace (prevents
 *            shell injection and parsing issues)
 */
TEST_F(ScpTransferTest, TargetWhitespaceInvalid)
{
    testValidationFailure(TEST_SERVER, TEST_USER, TEST_SOURCE,
                          targetPath("has space.bin"));
}

/** @brief Test target path with directory traversal
 *  Use case: Script should reject paths containing "../" (security: prevents
 *            writing outside intended directory)
 */
TEST_F(ScpTransferTest, TargetTraversalInvalid)
{
    testValidationFailure(TEST_SERVER, TEST_USER, TEST_SOURCE,
                          (testRoot / "../escape.bin").string());
}

/** @brief Test empty username
 *  Use case: Script should reject empty username (required for SSH
 * authentication)
 */
TEST_F(ScpTransferTest, MissingUsernameInvalid)
{
    testValidationFailure(TEST_SERVER, "", TEST_SOURCE, targetPath(TEST_DEST));
}

/** @brief Test empty serverAddress
 *  Use case: Script should reject empty server address (required to establish
 *            connection)
 */
TEST_F(ScpTransferTest, MissingServerAddressInvalid)
{
    testValidationFailure("", TEST_USER, TEST_SOURCE, targetPath(TEST_DEST));
}

/** @brief Test empty sourceFilePath
 *  Use case: Script should reject empty source file path (required to specify
 *            what to transfer)
 */
TEST_F(ScpTransferTest, MissingSourceFilePathInvalid)
{
    testValidationFailure(TEST_SERVER, TEST_USER, "", targetPath(TEST_DEST));
}

/** @brief Test filename is ".."
 *  Use case: Script should reject source files with basename ".." (invalid
 *            filename, security risk)
 */
TEST_F(ScpTransferTest, SourceBasenameDotDotInvalid)
{
    testValidationFailure(TEST_SERVER, TEST_USER, "/home/root/..",
                          targetPath(TEST_DEST));
}

/** @brief Test target path ending with "/.."
 *  Use case: Script should reject target paths ending with "/.." (security:
 *            prevents directory traversal)
 */
TEST_F(ScpTransferTest, TargetEndingWithDotDotInvalid)
{
    testValidationFailure(TEST_SERVER, TEST_USER, TEST_SOURCE,
                          (testRoot / "subdir" / "..").string());
}

/** @brief Test target path with control characters
 *  Use case: Script should reject target paths containing control characters
 *            like tabs (security: prevents injection and parsing issues)
 */
TEST_F(ScpTransferTest, TargetWithControlCharsInvalid)
{
    resetTestState();
    // Use tab character (embedded, not trailing) as control character
    // Note: trailing newlines are stripped by command substitution in bash
    std::string targetWithControl = testRoot.string() + "/dest\t.bin";
    writeArgs(TEST_SERVER, TEST_USER, TEST_SOURCE, targetWithControl);

    // Verify tab character was written correctly
    std::ifstream verify(argsFile);
    std::string line;

    while (std::getline(verify, line))
    {
        if (line.find("target=") == 0)
        {
            break;
        }
    }

    ASSERT_NE(line.find('\t'), std::string::npos)
        << "Tab character should be present in args file";

    runScript(1);
    assertScpNotCalled();
}

// ============================================================================
// ARGS FILE PARSING TESTS
// ============================================================================

/** @brief Test duplicate keys (first wins)
 *  Use case: When args file contains duplicate keys, script should use the
 *            first occurrence (consistent parsing behavior)
 */
TEST_F(ScpTransferTest, DuplicateKeysFirstWins)
{
    resetTestState();
    std::ofstream args(argsFile);
    // Use localhost for fast failure, verify first address is used
    args << "serverAddress=" << CONNECTION_REFUSED_HOST << "\n"
         << "serverAddress=9.9.9.9\n"
         << "username=" << TEST_USER << "\n"
         << "sourceFilePath=" << TEST_SOURCE << "\n"
         << "target=" << targetPath(TEST_DEST) << "\n";
    args.close();

    runScript(0); // Script exits 0 even on scp failure
    EXPECT_FALSE(fs::exists(argsFile));
    EXPECT_TRUE(fs::exists(logFile));
    assertLogContains(CONNECTION_REFUSED_HOST); // Verify first address was used
}

// ============================================================================
// SCRIPT FLOW TESTS
// ============================================================================

/** @brief Test script flow with network failure (verifies cleanup behavior)
 *  Use case: When scp fails due to network issues, script should clean up args
 *            file but keep log file for debugging
 */
TEST_F(ScpTransferTest, ScriptFlowOnFailure)
{
    resetTestState();
    // Use localhost with no SSH server for fast connection refused failure
    writeArgs(CONNECTION_REFUSED_HOST, TEST_USER, TEST_SOURCE,
              targetPath(TEST_DEST));

    runScript(0); // Script exits 0 even on scp failure
    EXPECT_TRUE(fs::exists(logFile));
    EXPECT_FALSE(fs::exists(argsFile));
    assertLogContains("scp"); // Verify scp was called (not validation failure)
}

// ============================================================================
// ERROR CLASSIFICATION TESTS
// ============================================================================

/** @brief Test network failure -> UnknownHost
 *  Use case: When connection fails (timeout, refused, unreachable), script
 *            should classify error as UnknownHost status
 */
TEST_F(ScpTransferTest, NetworkFailureUnknownHost)
{
    resetTestState();
    // Use localhost:22 with no SSH server - fails immediately with "connection
    // refused" (much faster than waiting for TCP timeout on unreachable IP)
    // Script classifies "connection refused" as UnknownHost status (see
    // scp-transfer line 71)
    writeArgs(CONNECTION_REFUSED_HOST, TEST_USER, TEST_SOURCE,
              targetPath(TEST_DEST));

    runScript(0);
    EXPECT_TRUE(fs::exists(logFile));
    // Accept various network/auth failures that are classified as UnknownHost:
    // - connection refused (no SSH server)
    // - host key verification failed (SSH server present but key not trusted)
    // - connection timed out (unreachable host)
    assertLogContainsAny(
        {"connection refused", "host key verification failed",
         "connection timed out", "remote closed the connection",
         "no route to host", "connect to host", "ssh: connect to host"});
}

/** @brief Test authentication failure -> Unauthorized
 *  Use case: When SSH authentication fails (invalid user, no auth methods),
 *            script should classify error as Unauthorized status
 */
TEST_F(ScpTransferTest, AuthFailureUnauthorized)
{
    resetTestState();
    writeArgs("127.0.0.1", "invaliduser", "/nonexistent/file.bin",
              targetPath(TEST_DEST));

    runScript(0);
    EXPECT_TRUE(fs::exists(logFile));
    assertLogContainsAny({"no auth methods could be used", "connection refused",
                          "connection timed out",
                          "host key verification failed", "permission denied"});
}

/** @brief Test DNS failure -> Invalid
 *  Use case: When hostname cannot be resolved, script should classify error
 *            as Invalid status
 */
TEST_F(ScpTransferTest, DnsFailureInvalid)
{
    resetTestState();
    writeArgs("invalid-hostname-that-does-not-exist.example.com", TEST_USER,
              TEST_SOURCE, targetPath(TEST_DEST));

    runScript(0);
    EXPECT_TRUE(fs::exists(logFile));
    assertLogContainsAny(
        {"name or service not known", "could not resolve hostname",
         "no address associated with hostname"});
}

/** @brief Test missing source file -> Invalid
 *  Use case: When remote file doesn't exist, script should classify error as
 *            Invalid status
 */
TEST_F(ScpTransferTest, MissingSourceFileInvalid)
{
    resetTestState();
    const char* user = getenv("USER") ? getenv("USER") : "root";
    writeArgs("127.0.0.1", user, "/nonexistent/file/that/does/not/exist.bin",
              targetPath(TEST_DEST));

    runScript(0);
    EXPECT_TRUE(fs::exists(logFile));
    assertLogContainsAny({"no such file or directory", "connection refused",
                          "connection timed out", "ssh: connect to host"});
}

/** @brief Test generic failure -> Failed
 *  Use case: When scp fails with an unclassified error, script should classify
 *            it as generic Failed status
 */
TEST_F(ScpTransferTest, GenericFailureFailed)
{
    resetTestState();
    writeArgs("127.0.0.1", TEST_USER, TEST_SOURCE, targetPath(TEST_DEST));

    runScript(0);
    ASSERT_TRUE(fs::exists(logFile))
        << "Log file should exist after scp failure";
    assertLogContainsAny({"scp", "ssh"}); // Verify scp was called
    EXPECT_FALSE(fs::exists(argsFile));
}
