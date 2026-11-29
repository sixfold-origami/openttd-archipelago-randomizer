/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_items.cpp Effects of items received from the multiworld. */

#include "../stdafx.h"
#include "ap_items.h"
#include "ap_state.h"
#include "../autoreplace_gui.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../economy_func.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../openttd.h"
#include "../rail.h"
#include "../road.h"
#include "../road_func.h"
#include "../strings_func.h"
#include "../window_func.h"
#include "../table/strings.h"

#include <set>

#include "../safeguards.h"

bool ApIsActive()
{
	return _ap_state.active && _game_mode == GM_NORMAL;
}

/** Find the engine an engine reference points to in the loaded game. */
static Engine *FindEngine(const ApEngineRef &ref)
{
	for (Engine *e : Engine::IterateType(ref.type)) {
		if (e->grf_prop.grfid == ref.grfid && e->grf_prop.local_id == ref.local_id) return e;
	}
	return nullptr;
}

/** Collect every engine the received items unlock. */
static std::set<EngineID> UnlockedEngines()
{
	std::set<EngineID> unlocked;
	const ApSlotData &data = _ap_state.slot_data;
	for (const auto &[item, chain] : data.chains) {
		size_t count = std::min<size_t>(ApItemCount(item), chain.size());
		for (size_t i = 0; i < count; i++) {
			if (const Engine *e = FindEngine(chain[i]); e != nullptr) unlocked.insert(e->index);
		}
	}
	for (const auto &[item, ref] : data.engine_items) {
		if (ApItemCount(item) == 0) continue;
		if (const Engine *e = FindEngine(ref); e != nullptr) unlocked.insert(e->index);
	}
	if (data.wagons_free) {
		for (const Engine *e : Engine::IterateType(VEH_TRAIN)) {
			if (e->VehInfo<RailVehicleInfo>().railveh_type == RAILVEH_WAGON) unlocked.insert(e->index);
		}
	}
	return unlocked;
}

bool ApIsEngineUnlocked(EngineID engine)
{
	return UnlockedEngines().contains(engine);
}

void ApRefreshEngineAvailability()
{
	if (!_ap_state.active) return;

	std::set<EngineID> unlocked = UnlockedEngines();
	for (Engine *e : Engine::Iterate()) {
		if (!e->IsEnabled()) continue;
		if (unlocked.contains(e->index)) {
			e->flags.Reset(EngineFlag::ExclusivePreview).Set(EngineFlag::Available);
			e->preview_company = CompanyID::Invalid();
			e->company_avail.Set();
		} else {
			e->flags.Reset({EngineFlag::Available, EngineFlag::ExclusivePreview});
			e->company_avail = CompanyMask{};
		}
	}

	for (Company *c : Company::Iterate()) {
		c->avail_railtypes = GetCompanyRailTypes(c->index);
		c->avail_roadtypes = GetCompanyRoadTypes(c->index);
	}

	for (VehicleType type = VEH_BEGIN; type < VEH_COMPANY_END; type++) AddRemoveEngineFromAutoreplaceAndBuildWindows(type);
	InvalidateWindowData(WC_MAIN_TOOLBAR, 0);
	InvalidateWindowClassesData(WC_BUILD_TOOLBAR);
	InvalidateWindowClassesData(WC_BUILD_VEHICLE);
}

/** Name the engines an item has unlocked since the previous copy, for the arrival message. */
static std::string DescribeNewEngine(int64_t item)
{
	const ApSlotData &data = _ap_state.slot_data;
	const ApEngineRef *ref = nullptr;
	if (auto chain = data.chains.find(item); chain != data.chains.end()) {
		int count = ApItemCount(item);
		if (count >= 1 && static_cast<size_t>(count) <= chain->second.size()) ref = &chain->second[count - 1];
	} else if (auto single = data.engine_items.find(item); single != data.engine_items.end()) {
		ref = &single->second;
	}
	if (ref == nullptr) return {};
	const Engine *e = FindEngine(*ref);
	return e == nullptr ? std::string{} : GetString(STR_ENGINE_NAME, e->index);
}

std::string ApApplyItem(int64_t item)
{
	_ap_state.item_counts[item]++;
	const ApSlotData &data = _ap_state.slot_data;

	if (auto cash = data.cash_items.find(item); cash != data.cash_items.end()) {
		for (Company *c : Company::Iterate()) c->money += cash->second;
		InvalidateWindowClassesData(WC_FINANCES);
		return {};
	}

	if (data.chains.contains(item) || data.engine_items.contains(item)) {
		ApRefreshEngineAvailability();
		std::string engine = DescribeNewEngine(item);
		return engine.empty() ? std::string{} : "unlocked " + engine;
	}
	return {};
}
