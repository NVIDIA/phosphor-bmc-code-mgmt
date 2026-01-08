scp_transfer_test = executable(
    'scp_transfer_test',
    'scp_transfer_test.cpp',
    dependencies: [
        gtest_main,
    ],
)

test(
    'scp_transfer_test',
    scp_transfer_test,
    env: [
        'SCP_TRANSFER_SCRIPT=' + meson.project_source_root() / 'bmc' / 'scp-transfer',
    ],
    timeout: 30,  # Most tests use fast failures (connection refused), DNS failures are quick
)
