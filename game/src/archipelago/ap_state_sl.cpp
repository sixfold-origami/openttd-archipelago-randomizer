/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_state_sl.cpp Saving and loading of the Archipelago state chunk. */

#include "../stdafx.h"
#include "ap_state.h"
#include "../debug.h"
#include "../saveload/saveload.h"

#include "../safeguards.h"

/** Wrapper so the state can be described to the saveload code as an object with one string. */
struct ApStateBlob {
	std::string json;
};

static const SaveLoad _ap_state_desc[] = {
	SLE_SSTR(ApStateBlob, json, SLE_STR),
};

/** The Archipelago state, stored as one JSON document. */
struct APSTChunkHandler : ChunkHandler {
	APSTChunkHandler() : ChunkHandler('APST', CH_TABLE) {}

	void Save() const override
	{
		SlTableHeader(_ap_state_desc);
		if (!_ap_state.active) return;

		ApStateBlob blob{ApStateToJson()};
		SlSetArrayIndex(0);
		SlObject(&blob, _ap_state_desc);
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlTableHeader(_ap_state_desc);
		ApResetState();

		ApStateBlob blob;
		while (SlIterateArray() != -1) SlObject(&blob, slt);
		std::string error = ApStateFromJson(blob.json);
		if (!error.empty()) SlErrorCorrupt(error);
	}
};

static const APSTChunkHandler APST;
static const ChunkHandlerRef ap_chunk_handlers[] = {
	APST,
};

extern const ChunkHandlerTable _ap_chunk_handlers(ap_chunk_handlers);
