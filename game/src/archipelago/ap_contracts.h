/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_contracts.h Contracts: the rounds they are offered in, and the progress made on accepted ones. */

#ifndef ARCHIPELAGO_AP_CONTRACTS_H
#define ARCHIPELAGO_AP_CONTRACTS_H

#include "ap_state.h"
#include "../cargo_type.h"
#include "../company_type.h"
#include "../economy_type.h"
#include "../industry_type.h"
#include "../map_type.h"
#include "../source_type.h"
#include "../town_type.h"
#include "../vehicle_type.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct ApCargoJourney;
struct CommandCost;
struct Industry;
struct Vehicle;
enum class TownAction : uint8_t;

/** Contracts the player has to accept in every round. */
static constexpr size_t AP_CONTRACT_PICKS = 5;

/** A town or industry on the map that a contract names. */
struct ApContractPlace {
	std::string name;
	TileIndex tile;
};

/* -------------------------------------------------------------------------------- */
/* Rounds                                                                            */
/* -------------------------------------------------------------------------------- */

/** Contract tiers completed so far, in every round together. */
int ApContractTiersDone();

/** Contracts whose last tier is completed. */
int ApFinalTiersDone();

/** Contract tiers there are in the whole seed. */
int ApContractTiersTotal();

/** Contract tiers that still have to be completed before a round, counting from 0, opens. */
int ApTiersUntilRound(size_t round);

/** Whether a round's contracts can be looked at and chosen from. */
bool ApIsRoundOpen(size_t round);

/** Whether the player has chosen their contracts for a round. */
bool ApIsRoundAccepted(size_t round);

/**
 * Accept contracts in an open round.
 * @param round The round, counting from 0.
 * @param offers Positions of the chosen contracts in the round's offers; exactly #AP_CONTRACT_PICKS different ones.
 * @return An empty string on success, otherwise why they could not be accepted.
 */
std::string ApAcceptContracts(size_t round, const std::vector<int> &offers);

/** Unlocks found so far, and how many a round is expected to be played with. */
struct ApUnlockCount {
	int found = 0;
	int expected = 0;
};
ApUnlockCount ApRoundUnlocks(size_t round);

/* -------------------------------------------------------------------------------- */
/* Contracts                                                                         */
/* -------------------------------------------------------------------------------- */

/** The contract shown at a position of an open round's offers. */
const ApContract &ApGetOfferedContract(size_t round, size_t offer);

std::string ApContractName(const ApContract &contract);

/** What has to be done for an offered contract, without the amounts and without the places that #ApContractPlaces lists. */
std::string ApContractDescription(size_t round, size_t offer);

/** The towns or industries an offered contract is about; empty for contracts that can be done anywhere. */
std::vector<ApContractPlace> ApContractPlaces(size_t round, size_t offer);

/** An amount of whatever the contract counts, written with its unit. */
std::string ApContractAmountText(const ApContract &contract, int64_t amount);

/** The amount each tier of an offered contract asks for. */
std::array<int64_t, 3> ApContractTargets(size_t round, size_t offer);

/** Names of items the player still has to find to make a contract possible; empty when it can be done now. */
std::vector<std::string> ApContractMissingItems(const ApContract &contract);

/** How far an accepted contract has come, in the same unit as its targets. */
int64_t ApContractProgress(size_t round, size_t pick);

/** Whether a tier, counting from 0, of an accepted contract is completed. */
bool ApIsTierDone(size_t round, size_t pick, size_t tier);

/** Open rounds that became available and check accepted contracts; call when a game starts. */
void ApContractsOnStartGame();

/** Whether an industry is named by a contract that is on offer or being worked on, so it must not close. */
bool ApIsIndustryInContract(IndustryID industry);

/* -------------------------------------------------------------------------------- */
/* Events                                                                            */
/* -------------------------------------------------------------------------------- */

/** Count a delivery the company was paid for. */
void ApContractsOnDelivery(CargoType cargo, uint amount, Source source, VehicleType vehicle_type);

/** Count cargo an industry accepted from the company. */
void ApContractsOnIndustryDelivery(CargoType cargo, uint amount, IndustryID industry);

/* These can be called for any company's vehicles and actions; only the local company's count. */

/** Count the income from one final delivery of a vehicle. */
void ApOnVehicleIncome(const Vehicle *front, uint amount, uint distance, Money income, const ApCargoJourney &journey);
/** Note that a train has passed a signal, in either direction. */
void ApOnTrainPassedSignal(Vehicle *front);
/** Count cargo a vehicle drops at a station for another vehicle to pick up. */
void ApOnCargoTransferred(const Vehicle *front, uint amount);
/** Count a vehicle stopping at a station. */
void ApOnStationStop(const Vehicle *front);
/** Count something the current company paid a town for. */
void ApOnTownAction(TownID town, TownAction action, Money cost);
/** Count land the current company raised or lowered, in corners moved by one level. */
void ApOnTerraformed(uint corners);

#endif /* ARCHIPELAGO_AP_CONTRACTS_H */
