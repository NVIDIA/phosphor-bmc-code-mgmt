/*
 * SPDX-FileCopyrightText: Copyright (c) 2023-2024 NVIDIA CORPORATION &
 * AFFILIATES. All rights reserved. SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// oem/nvidia/completeReset_utils.hpp
#pragma once

#include "utils.hpp"

#include <string>

namespace completeReset_utils
{
bool checkAndSetEmmcLoggingErase()
{
    // Check if the service is active
    auto [rc, result] = utils::execute("/bin/systemctl", "is-active",
                                       "nvidia-emmc-logging.service");

    // systemctl prints the state and exits non zero for everything but
    // "active". Any state it reported means the service is not running, so
    // there is nothing to erase. An empty answer means the query itself did
    // not run, and nothing can be said about the partition.
    const std::string state = result.substr(0, result.find_first_of(" \t\r\n"));

    if (rc != 0)
    {
        return !state.empty();
    }

    // If the service is active, set the U-Boot environment variable
    auto [setRc, setOutput] =
        utils::execute("/sbin/fw_setenv", "emmc_secure_erase_partition",
                       "/var/emmc/user-logs");
    // The caller logs and disarms; this header has no logging of its own.
    return setRc == 0;
}
} // namespace completeReset_utils
