// SPDX-License-Identifier: Apache-2.0
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0, as ninja is; see third_party/ninja/COPYING.
 */
/**
 * @file jobserver-dos64.cc
 * @brief ninja's jobserver client on DOS64, which has none.
 *
 * DOS64's EXEC runs one command at a time (D119): there are no parallel jobs for a jobserver to share out.
 */

#include "jobserver.h"

// static
std::unique_ptr<Jobserver::Client> Jobserver::Client::Create(const Jobserver::Config &config, std::string *error)
{
    (void)config;
    *error = "Jobservers are not supported on DOS64";

    return std::unique_ptr<Jobserver::Client>();
}