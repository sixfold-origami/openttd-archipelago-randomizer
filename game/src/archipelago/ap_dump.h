/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_dump.h Export of game data that the Archipelago world needs at generation time. */

#ifndef ARCHIPELAGO_AP_DUMP_H
#define ARCHIPELAGO_AP_DUMP_H

#include <string>

/**
 * Write the engines and cargoes available in the current game to a JSON file.
 *
 * The output describes the loaded climate and NewGRFs, so it should be run once per configuration of interest.
 * @param path Destination file.
 * @return An empty string on success, otherwise a description of the failure.
 */
std::string ApDumpGameData(const std::string &path);

#endif /* ARCHIPELAGO_AP_DUMP_H */
